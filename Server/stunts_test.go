package main

import (
	"encoding/binary"
	"math"
	"testing"
	"time"
)

func TestStuntSession(t *testing.T) {
	now := time.Now()
	p := rideForTest(1, 0, now)
	q := rideForTest(2, 0, now)
	s := &Server{players: map[uint16]*Player{1: p, 2: q}}
	p.vehicle = "escooter_commuter"
	for _, id := range []byte{255, 4, 6, 17, 19, 25} {
		s.setStunt(p, id, now)
		if p.stunt != 0 {
			t.Fatal(id)
		}
	}
	p.vehicle = "ebike_hardtail"
	s.setStunt(p, 6, now)
	if p.stunt != 6 {
		t.Fatal("superman")
	}
	s.setStunt(p, 2, now)
	if p.stunt != 6 {
		t.Fatal("rate limit")
	}
	sample := func(i int) {
		now = now.Add(100 * time.Millisecond)
		p.lastPose = now
		binary.LittleEndian.PutUint32(p.state[:], math.Float32bits(float32(50*i)))
		s.checkStunt(p, now)
	}
	for i := 0; i < 10; i++ {
		sample(0)
	}
	if p.style != 0 {
		t.Fatal("stationary")
	}
	binary.LittleEndian.PutUint16(p.state[22:], 500)
	for i := 0; i < 20; i++ {
		sample(i)
	}
	if p.style != 135 {
		t.Fatal(p.style)
	}
	s.setStunt(p, 2, now)
	for i := 20; i < 30; i++ {
		sample(i)
	}
	if p.style != 305 {
		t.Fatal(p.style)
	}
	p.state[30] = 2
	sample(30)
	if p.stunt != 0 || p.multiplier != 0 {
		t.Fatal("crash")
	}
	msg := s.playerMsg(p)
	if binary.LittleEndian.Uint32(msg[len(msg)-4:]) != 305 {
		t.Fatal("late join")
	}
}
