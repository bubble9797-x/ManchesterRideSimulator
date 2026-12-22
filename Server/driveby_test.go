package main

import (
	"fmt"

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
