package main

import (
	"encoding/binary"
	"math"
	"time"
)

type stuntState struct {
	stunt, previous, multiplier               byte
	style                                     uint32
	nextStunt, started, lastScore, lastSample time.Time
	startX, startY                            float64
	credited                                  bool
}

// Wire order matches MRStunts::List. No point values are accepted from clients.
var stylePoints = [...]uint32{0, 40, 65, 60, 110, 150, 135, 120, 100, 155, 145, 75, 75, 85, 85, 95, 105, 120, 155, 105, 150, 35, 55, 65, 90, 105, 40, 85, 60, 95, 70}

func validStunt(p *Player, id byte, now time.Time) bool {
	fit := stuntFit[p.vehicle]
	if id == 0 || int(id) >= len(stylePoints) || fit == "" || !p.hasPos || now.Sub(p.lastPose) > time.Second || p.state[30]&2 != 0 {
		return false
	}
	switch id {
	case 4, 6, 7, 8, 9, 10, 11, 12:
		return fit != "deck"
	case 17, 18:
		return (fit == "light" || fit == "deck") && p.state[30]&1 != 0
	case 19, 20:
		return p.state[30]&1 != 0
	case 24:
		return fit == "deck"
	case 25:
		return fit == "dirt"
	}
	return true
}

func (s *Server) sendStyle(p *Player) {
	w := &W{}
	w.U8(0x90)
	w.U16(p.id)
	w.U8(p.stunt)
	w.U32(p.style)
	s.broadcastRoom(p.room, w.b, nil)
}

func (s *Server) setStunt(p *Player, id byte, now time.Time) {
	if p.stunt == id || (id != 0 && (now.Before(p.nextStunt) || !validStunt(p, id, now))) {
		return
	}
	if id != 0 {
		p.nextStunt = now.Add(100 * time.Millisecond)
	}
	p.stunt = id
	p.credited = false
	p.started = time.Time{}
	s.sendStyle(p)
}

func (s *Server) checkStunt(p *Player, now time.Time) {
	if p.state[30]&2 != 0 {
		p.multiplier = 0
	}
	if p.stunt == 0 {
		return
	}
	if !validStunt(p, p.stunt, now) {
		s.setStunt(p, 0, now)
		return
	}
	if p.credited {
		return
	}
	speed := math.Abs(float64(int16(binary.LittleEndian.Uint16(p.state[22:]))))
	if speed < 200 || speed > 15000 {
		p.started = time.Time{}
		return
	}
	x := float64(math.Float32frombits(binary.LittleEndian.Uint32(p.state[:])))
	y := float64(math.Float32frombits(binary.LittleEndian.Uint32(p.state[4:])))
	if p.started.IsZero() || now.Sub(p.lastSample) > 300*time.Millisecond {
		p.started = now
		p.startX = x
		p.startY = y
	}
	p.lastSample = now
	elapsed := now.Sub(p.started)
	if elapsed < 600*time.Millisecond {
		return
	}
	distance := math.Hypot(x-p.startX, y-p.startY)
	if distance < 90 || distance > elapsed.Seconds()*15000 {
		p.started = time.Time{}
		return
	}
	points := stylePoints[p.stunt]
	if p.multiplier > 0 && p.previous != p.stunt && now.Sub(p.lastScore) < 4*time.Second {
		p.multiplier = min(5, p.multiplier+1)
		points += 20
	} else {
		p.multiplier = 1
	}
	p.style = min(1000000000, p.style+points*uint32(p.multiplier))
	p.lastScore = now
	p.previous = p.stunt
	p.credited = true
	s.sendStyle(p)
}
