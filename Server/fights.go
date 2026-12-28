package main

import (
	"encoding/binary"
	"math"
	"time"
)

// Heroes & Villains between riders, only on servers opened in that mode. Each game moves its own fighter
// and decides when it falls; this keeps the score and refuses hits that are too big, too many or too far away.
// Drive By is another game type with its own rules, in drive.go; its messages are numbered from 16.

const (
	fightHeroes  = 10 // cast size; the first five are heroes, the rest villains (Sim/Heroes.h)
	fightWin     = 12
	fightPoseLen = 24
	fightReach   = 9000 // cm: the longest power reaches 70 m, plus some delay
	fightMostHit = 80   // points for one hit
	fightRest    = 9 * time.Second

	// client -> server, after CFight
	fightEnter = 0 // u8 hero
	fightQuit  = 1 // -
	fightPose  = 2 // f32 x y z  u16 yaw  i16 pitch  i16 velocity[3]  u8 flags  u8 health   (unreliable)
	fightPower = 3 // u8 power  f32 x y z  u16 yaw  i16 pitch
	fightHit   = 4 // u16 target  f32 damage  f32 point[3]  f32 push[3]
	fightDown  = 5 // u16 by (0 nobody)

	// server -> client, after SFight
	fightWho    = 0 // u16 rider  u8 hero (255 left)  f32 x y z
	fightPoses  = 1 // u8 n  n x (u16 rider  pose[24])
	fightPowers = 2 // u16 rider  then as sent
	fightHits   = 3 // u16 from  f32 damage  f32 point[3]  f32 push[3]
	fightFell   = 4 // u16 rider  u16 by
	fightScore  = 5 // u8 heroes  u8 villains  u8 1: a new match starts
)

type fightState struct {
	fighting bool
	hero     uint8
	pose     [fightPoseLen]byte
	posed    bool
	moved    bool
	fallen   bool
	hits     int
	powers   int
	countAt  time.Time
}

func (p *Player) fightAt() (x, y, z float64) {
	r := &R{b: p.pose[:]}
	return float64(r.F32()), float64(r.F32()), float64(r.F32())
}

func (p *Player) villain() bool { return p.hero >= fightHeroes/2 }

func fightMsg(kind uint8) *W {
	w := &W{}
	w.U8(SFight)
	w.U8(kind)
	return w
}

func fightWhoMsg(p *Player) []byte {
	w := fightMsg(fightWho)
	w.U16(p.id)
	if p.fighting {
		w.U8(p.hero)
	} else {
		w.U8(255)
	}
	w.Bytes(p.pose[:12])
	return w.b
}

func (s *Server) sendScore(r *Room, fresh bool, to *Player) {
	w := fightMsg(fightScore)
	w.U8(uint8(r.score[0]))
	w.U8(uint8(r.score[1]))
	w.U8(b2u(fresh))
	if to != nil {
		to.sess.ch.Reliable(w.b)
	} else {
		s.broadcastRoom(r, w.b, nil)
	}
}

// showFights tells a rider who has just arrived who is fighting, and the score.
func (s *Server) showFights(p *Player) {
	if p.room == nil || p.room.mode != 1 {
		return
	}
	for _, o := range s.players {
		if o != p && o.room == p.room && o.fighting {
			p.sess.ch.Reliable(fightWhoMsg(o))
		}
	}
	s.sendScore(p.room, false, p)
}

func (s *Server) stopFighting(p *Player) {
	if !p.fighting {
		return
	}
	p.fightState = fightState{}
	s.broadcastRoom(p.room, fightWhoMsg(p), p)
}

func (r *Room) fightOver() bool { return r.score[0] >= fightWin || r.score[1] >= fightWin }

func (s *Server) fightTick(r *Room, now time.Time) {
	if r.fightOver() && now.Sub(r.wonAt) > fightRest {
		r.score = [2]int{}
		s.sendScore(r, true, nil)
	}
	var moved []*Player
	for _, p := range s.players {
		if p.room == r && p.moved {
			p.moved = false
			moved = append(moved, p)
		}
	}
	if len(moved) == 0 {
		return
	}
	for _, to := range s.players {
		if to.room != r {
			continue
		}
		for first := 0; first < len(moved); {
			w := fightMsg(fightPoses)
			w.U8(0)
			n := 0
			for ; first < len(moved) && n < 40; first++ {
				if p := moved[first]; p != to {
					w.U16(p.id)
					w.Bytes(p.pose[:])
					n++
				}
			}
			if w.b[2] = uint8(n); n > 0 {
				to.sess.ch.Unreliable(w.b)
			}
		}
	}
}

func finitePose(b []byte) bool {
	for i := 0; i < 3; i++ {
		f := math.Float32frombits(binary.LittleEndian.Uint32(b[i*4:]))
		if !finite(f) || math.Abs(float64(f)) > 2e8 {
			return false
		}
	}
	return true
}

func (s *Server) handleFight(p *Player, r *R, now time.Time) {
	if p.room.driveBy() {
		s.handleDrive(p, r, now)
		return
	}
	if p.room == nil || p.room.mode != 1 {
		return
	}
	act := r.U8()
	if r.Bad {
		return
	}
	if act == fightEnter {
		hero := r.U8()
		if r.Bad || hero >= fightHeroes || p.fighting && p.hero == hero {
			return
		}
		p.fightState = fightState{fighting: true, hero: hero}
		copy(p.pose[:12], p.state[:12]) // where their bike is, until the first pose
		s.broadcastRoom(p.room, fightWhoMsg(p), p)
		return
	}
	if !p.fighting {
		return
	}
	if now.Sub(p.countAt) > time.Second {
		p.countAt, p.hits, p.powers = now, 0, 0
	}
	switch act {
	case fightQuit:
		s.stopFighting(p)
	case fightPose:
		b := r.Raw(fightPoseLen)
		if r.Bad || !finitePose(b) {
			return
		}
		copy(p.pose[:], b)
		p.posed, p.moved = true, true
		if b[23] > 0 {
			p.fallen = false
		}
	case fightPower:
		b := r.Raw(17)
		if p.powers++; r.Bad || b[0] > 2 || p.powers > 14 || p.fallen || !finitePose(b[1:]) {
			return
		}
		w := fightMsg(fightPowers)
		w.U16(p.id)
		w.Bytes(b)
		s.broadcastRoom(p.room, w.b, p)
	case fightHit:
		target := s.players[r.U16()]
		damage := r.F32()
		rest := r.Raw(24)
		if r.Bad || target == nil || target == p || target.room != p.room || !target.fighting || target.fallen || p.fallen || p.room.fightOver() {
			return
		}
		if p.hits++; p.hits > 60 || target.villain() == p.villain() || !finite(damage) || damage <= 0 || !finitePose(rest) || !finitePose(rest[12:]) {
			return
		}
		ax, ay, az := p.fightAt()
		bx, by, bz := target.fightAt()
		if (ax-bx)*(ax-bx)+(ay-by)*(ay-by)+(az-bz)*(az-bz) > fightReach*fightReach {
			return
		}
		w := fightMsg(fightHits)
		w.U16(p.id)
		w.F32(min(damage, fightMostHit))
		w.Bytes(rest)
		target.sess.ch.Reliable(w.b)
	case fightDown:
		by := r.U16()
		if r.Bad || p.fallen {
			return
		}
		p.fallen = true
		if o := s.players[by]; o == nil || o == p || o.room != p.room || !o.fighting {
			by = 0
		}
		w := fightMsg(fightFell)
		w.U16(p.id)
		w.U16(by)
		s.broadcastRoom(p.room, w.b, nil)
		if room := p.room; !room.fightOver() {
			if p.villain() {
				room.score[0]++
			} else {
				room.score[1]++
			}
			if room.fightOver() {
				room.wonAt = now
			}
			s.sendScore(room, false, nil)
		}
	}
}
