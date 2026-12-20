package main

import (
	"bytes"
	"testing"
	"time"
)

// Simulate two authenticated riders and inspect the outgoing state before encryption.
func TestRideFlags(t *testing.T) {
	a := &Player{id: 1, sess: &Session{ch: newChannel()}}
	b := &Player{id: 2, sess: &Session{ch: newChannel()}}
	a.sess.player, b.sess.player = a, b
	s := &Server{players: map[uint16]*Player{1: a, 2: b}, lastPings: time.Now()}
	for _, flags := range []byte{0x48, 0x9c, 0x0c} {
		m := make([]byte, 1+StateSize)
		m[0] = CState
		m[1+30] = flags // After steering, both compression bytes and RPM.
		s.handleMsg(a.sess, m)
		s.tick()
		got := b.sess.ch.unrel
		if len(got) != 1 || !bytes.Equal(got[0], append([]byte{SStates, 1, 1, 0}, m[1:]...)) || len(a.sess.ch.unrel) != 0 {
			t.Fatalf("incorrect state relay for flags %02x", flags)
		}
		b.sess.ch.unrel = nil
	}
}
