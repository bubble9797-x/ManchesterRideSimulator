package main

import (
	"fmt"
	"math"
	"time"
)

func (s *Server) riderLimit() int {
	return max(0, min(math.MaxUint16, s.cfg.Int("max-players")))
}
func (s *Server) population() string {
	if n := s.riderLimit(); n > 0 {
		return fmt.Sprintf("%d/%d riders", len(s.players), n)
	}
	return fmt.Sprintf("%d riders (uncapped)", len(s.players))
}

// Drive By is an opt-in arcade tag game. Positions are in Unreal centimetres.
// The relay has no street geometry. The local game checks visibility.
type driveState struct {
	damage                                                  byte
	out                                                     bool
	drive                                                   bool
	points                                                  uint8
	lastPose, nextSwitch, nextPulse, nextFocus, shieldUntil time.Time
}

func (p *Player) readyForTag(now time.Time) bool {
	return p != nil && p.drive && p.vehicle != "" && p.hasPos && p.state[30]&2 == 0 && now.Sub(p.lastPose) < time.Second
}

func (p *Player) deltaTo(o *Player) (x, y, z, d2 float64) {
	a, b := R{b: p.state[:]}, R{b: o.state[:]}
	x = float64(b.F32() - a.F32())
	y = float64(b.F32() - a.F32())
	z = float64(b.F32() - a.F32())
	return x, y, z, x*x + y*y + z*z
}
func (p *Player) canTag(o *Player, yaw, pitch float32, now time.Time) bool {
	if o == p || !o.readyForTag(now) || now.Before(o.shieldUntil) {
		return false
	}
	x, y, z, d2 := p.deltaTo(o)
	if d2 > 6000*6000 || d2 < 1 {
		return false
	}
	sy, cy := math.Sincos(float64(yaw) * math.Pi / 180)
	sp, cp := math.Sincos(float64(pitch) * math.Pi / 180)
	// Allow for interpolation of a moving vehicle on the remote client.
	return (x*cy+y*sy)*cp+z*sp >= math.Sqrt(d2)*0.95
}

func (s *Server) driveMessage(p *Player, m []byte, now time.Time) {
	if p == nil {
		return
	}
	if m[0] == CDriveBy {
		if len(m) != 2 || m[1] > 1 || now.Before(p.nextSwitch) || p.drive == (m[1] == 1) {
			return
		}
		p.nextSwitch = now.Add(500 * time.Millisecond)
		p.drive = m[1] == 1
		p.points = 0
		p.out = false
		p.damage = 0
		s.broadcastReliable(s.playerMsg(p), nil)
		// On rejoin catch up on points earned during free ride.
		if p.drive {
			for _, other := range s.players {
				if other != p && other.drive {
					p.sess.ch.Reliable(s.playerMsg(other))
				}
			}
		}
		return
	}
	if p.out || !p.readyForTag(now) {
		return
	}
	r := R{b: m, p: 1}
	var id uint16
	if m[0] == CPulse {
		id = r.U16()
	}
	yaw, pitch := r.F32(), r.F32()
	var zone byte
	if m[0] == CPulse && len(m) == 12 {
		zone = r.U8()
		if zone < 1 || zone > 2 {
			return
		}
	}
	if r.Bad || r.p != len(m) || !finite(yaw) || !finite(pitch) || yaw < -180 || yaw > 180 || pitch < -90 || pitch > 90 {
		return
	}
	w := &W{}
	if m[0] == CFocus {
		if now.Before(p.nextFocus) {
			return
		}
		p.nextFocus = now.Add(80 * time.Millisecond)
		w.U8(SFocus)
		w.U16(p.id)
	} else {
		if now.Before(p.nextPulse) {
			return
		}
		p.nextPulse = now.Add(350 * time.Millisecond)
		if id != 0 && p.canTag(s.players[id], yaw, pitch, now) {
			victim := s.players[id]
			if victim.out {
				return
			}
			if zone == 1 {
				victim.out = true
			}
			if zone == 2 {
				victim.damage = min(5, victim.damage+1)
			}
			if zone != 0 {
				s.broadcastReliable(s.playerMsg(victim), nil)
			}
			p.points++
			s.players[id].shieldUntil = now.Add(1500 * time.Millisecond)
		} else {
			id = 0
		}
		w.U8(SPulse)
		w.U16(p.id)
		w.U16(id)
		w.U8(p.points)
	}
	w.F32(yaw)
	w.F32(pitch)
	win := p.points >= 10
	for _, o := range s.players {
		if !o.drive {
			continue
		}
		if m[0] == CPulse && id != 0 {
			o.sess.ch.Reliable(w.b)
			if win {
				o.points = 0
			}
		} else if o != p && o.hasPos {
			if _, _, _, d2 := p.deltaTo(o); d2 <= 10000*10000 {
				o.sess.ch.Unreliable(w.b)
			}
		}
	}
}
