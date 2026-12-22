package main

import (
	"fmt"
	"math"
	"path/filepath"
	"testing"
	"time"
)

func rideForTest(id uint16, x float32, now time.Time) *Player {
	p := &Player{id: id, sess: &Session{ch: newChannel()}, vehicle: "bmx_street", hasPos: true}
	p.sess.player = p
	p.lastPose = now
	w := &W{}
	w.F32(x)
	copy(p.state[:], w.b)
	return p
}

func TestDriveByRound(t *testing.T) {
	now := time.Now()
	a, b, c := rideForTest(1, 0, now), rideForTest(2, 3000, now), rideForTest(3, 1000, now)
	s := &Server{players: map[uint16]*Player{1: a, 2: b, 3: c}}
	for _, p := range []*Player{a, b} {
		s.driveMessage(p, []byte{CDriveBy, 1}, now)
	}
	shot := func(target uint16, angle float32) {
		w := &W{}
		w.U8(CPulse)
		w.U16(target)
		w.F32(angle)
		w.F32(0)
		s.driveMessage(a, w.b, now)
	}
	c.sess.ch.unacked = nil
	shot(2, 0)
	if a.points != 1 || len(c.sess.ch.unacked) != 0 || len(c.sess.ch.unrel) != 0 {
		t.Fatal("opt-in isolation")
	}
	event := b.sess.ch.unacked[len(b.sess.ch.unacked)-1].data
	if len(event) != 14 || event[0] != SPulse || event[1] != 1 || event[3] != 2 || event[5] != 1 {
		t.Fatalf("wire: %v", event)
	}
	shot(2, 0)
	now = now.Add(500 * time.Millisecond)
	shot(2, 0)
	if a.points != 1 {
		t.Fatal("repeat within shield")
	}
	for i := 2; i <= 10; i++ {
		now = now.Add(2 * time.Second)
		a.lastPose = now
		b.lastPose = now
		shot(2, 0)
		if int(a.points) != i%10 {
			t.Fatalf("score %d on tag %d", a.points, i)
		}
	}
	if b.sess.ch.unacked[len(b.sess.ch.unacked)-1].data[5] != 10 {
		t.Fatal("missing win")
	}
	s.driveMessage(b, []byte{CDriveBy, 0}, now)
	if b.drive {
		t.Fatal("leave")
	}
}

func TestRideDamageAndRecovery(t *testing.T) {
	now := time.Now()
	a, b := rideForTest(1, 0, now), rideForTest(2, 2000, now)
	a.drive, b.drive = true, true
	s := &Server{players: map[uint16]*Player{1: a, 2: b}}
	for _, zone := range []byte{2, 2, 2, 2, 2, 2, 1} {
		now = now.Add(2 * time.Second)
		a.lastPose, b.lastPose = now, now
		s.driveMessage(a, []byte{CPulse, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, zone}, now)
	}
	if !b.out || b.damage != 5 {
		t.Fatal("damage and knockout", b.damage, b.out)
	}
	s.handleMsg(b.sess, []byte{0x0E})
	if b.out || b.damage != 0 {
		t.Fatal("reset")
	}
}

func TestDriveByInvalid(t *testing.T) {
	now := time.Now()
	a, b := rideForTest(1, 0, now), rideForTest(2, 3000, now)
	s := &Server{players: map[uint16]*Player{1: a, 2: b}}
	a.drive, b.drive = true, true
	for _, tc := range []struct {
		id         uint16
		angle      float32
		flags      byte
		x          float32
		off, stale bool
	}{
		{2, 180, 0, 3000, false, false}, {2, 0, 2, 3000, false, false}, {2, 0, 0, 6001, false, false},
		{2, 0, 0, 1, true, false}, {2, 0, 0, 3000, false, true}, {2, float32(math.NaN()), 0, 3000, false, false},
		{1, 0, 0, 3000, false, false}, {99, 0, 0, 3000, false, false},
	} {
		now = now.Add(2 * time.Second)
		b = rideForTest(2, tc.x, now)
		s.players[2] = b
		a.lastPose = now
		b.drive = !tc.off
		b.state[30] = tc.flags
		if tc.stale {
			b.lastPose = time.Time{}
		}
		w := &W{}
		w.U8(CPulse)
		w.U16(tc.id)
		w.F32(tc.angle)
		w.F32(0)
		s.driveMessage(a, w.b, now)
		if a.points != 0 {
			t.Fatalf("accepted invalid pulse %+v", tc)
		}
	}
}

func TestUncappedRiders(t *testing.T) {
	dir := t.TempDir()
	cfg, err := loadConfig(filepath.Join(dir, "server.properties"))
	if err != nil {
		t.Fatal(err)
	}
	s := &Server{players: map[uint16]*Player{}, cfg: cfg, store: &Store{dir: dir, Accounts: map[string]*Account{}}}
	join := func(i int) *Session {
		sess := &Session{ch: newChannel(), realAddr: "test"}
		s.finishLogin(sess, &Account{Name: fmt.Sprintf("Rider%d", i)}, false)
		return sess
	}
	for i := 1; i <= 32; i++ {
		if join(i).player == nil {
			t.Fatalf("blocked rider %d", i)
		}
	}
	cfg.vals["max-players"] = "32"
	if join(33).player != nil {
		t.Fatal("explicit cap ignored")
	}
	cfg.vals["max-players"] = "0"
	for i := 33; i <= 512; i++ {
		s.players[uint16(i)] = rideForTest(uint16(i), 0, time.Now())
	}
	s.tick()
	seen := map[uint16]bool{}
	for _, m := range s.players[1].sess.ch.unrel {
		if len(m) > MaxPacket-7 || m[0] != SPings {
			t.Fatal("invalid ping page")
		}
		r := R{b: m, p: 2}
		for i := 0; i < int(m[1]); i++ {
			id := r.U16()
			seen[id] = true
			r.U16()
		}
		if r.Bad {
			t.Fatal("short ping page")
		}
	}
	if len(seen) != 512 {
		t.Fatalf("ping count %d", len(seen))
	}
}

func TestBusyServerKeepsNearbyMovement(t *testing.T) {
	now := time.Now()
	s := &Server{players: map[uint16]*Player{}, lastPings: now}
	for i := 1; i <= 40; i++ {
		s.players[uint16(i)] = rideForTest(uint16(i), float32(i*100), now)
	}
	far := rideForTest(41, 140000, now)
	s.players[41] = far
	for i := 0; i < 30; i++ {
		s.players[1].dirty = true
		s.tick()
	}
	if got := len(s.players[2].sess.ch.unrel); got != 30 {
		t.Fatalf("near updates %d", got)
	}
	if got := len(far.sess.ch.unrel); got != 2 {
		t.Fatalf("distant updates %d", got)
	}
}

func TestDriveByOptOutAndCooldown(t *testing.T) {
	now := time.Now()
	a, b, c := rideForTest(1, 0, now), rideForTest(2, 1000, now), rideForTest(3, 1200, now)
	s := &Server{players: map[uint16]*Player{1: a, 2: b, 3: c}}
	a.drive, b.drive, c.drive = true, true, true
	pulse := func(id byte) {
		s.driveMessage(a, []byte{CPulse, id, 0, 0, 0, 0, 0, 0, 0, 0, 0}, now)
	}
	pulse(2)
	pulse(3)
	if a.points != 1 {
		t.Fatal("cooldown did not apply to a different vehicle")
	}
	now = now.Add(400 * time.Millisecond)
	pulse(3)
	if a.points != 2 {
		t.Fatal("cooldown failed to recover")
	}
	s.driveMessage(a, []byte{CDriveBy, 0}, now)
	if a.drive || a.points != 0 {
		t.Fatal("did not clear score")
	}
	now = now.Add(500 * time.Millisecond)
	pulse(3)
	if a.points != 0 {
		t.Fatal("free rider scored")
	}
}
