package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestPushAndGetUpdate(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "updates"), 0755); err != nil {
		t.Fatal(err)
	}
	data := make([]byte, 2345)
	tail := data[len(data)-88:]
	copy(tail, "MRVER001")
	binary.LittleEndian.PutUint32(tail[8:], 4)
	copy(tail[12:], "0.4.0")
	copy(tail[64:], "MRPAYLD2")
	binary.LittleEndian.PutUint64(tail[72:], 100)
	binary.LittleEndian.PutUint64(tail[80:], uint64(len(data)-188))
	path := filepath.Join(dir, "updates", "fixture.exe")
	if err := os.WriteFile(path, data, 0600); err != nil {
		t.Fatal(err)
	}
	older := &Player{id: 1, sess: &Session{build: 3, ch: newChannel()}}
	current := &Player{id: 2, sess: &Session{build: 4, ch: newChannel()}}
	s := &Server{dir: dir, events: make(chan func(), 1), players: map[uint16]*Player{1: older, 2: current}}
	s.runCommand(older, "/update push")
	if s.updBusy || s.update != nil {
		t.Fatal("non-operator could push")
	}
	older.sess.ch = newChannel()
	s.runCommand(nil, "update push")
	select {
	case f := <-s.events:
		f()
	case <-time.After(5 * time.Second):
		t.Fatal("push timeout")
	}
	defer s.update.Close()
	if s.update == nil || len(older.sess.ch.unacked) != 2 || len(current.sess.ch.unacked) != 0 {
		t.Fatal("wrong audience")
	}
	notice := older.sess.ch.unacked[0].data
	if notice[0] != SUpdate || len(notice) >= 50 {
		t.Fatal("announcement should not be an offer")
	}
	s.runCommand(older, "/getupdate")
	q := older.sess.ch.unacked
	r := &R{b: q[len(q)-1].data}
	hash := sha256.Sum256(data)
	if r.U8() != SUpdate || r.Str() != "0.4.0" || r.U32() != 4 || r.U64() != uint64(len(data)) || !bytes.Equal(r.Raw(32), hash[:]) || r.U32() != ChunkSize || r.Bad || len(r.Rest()) != 0 {
		t.Fatal("incorrect offer")
	}
	var got []byte
	for i := uint32(0); i < s.update.Chunks; i++ {
		got = append(got, s.update.Chunk(i, make([]byte, ChunkSize))...)
	}
	if !bytes.Equal(got, data) {
		t.Fatal("download mismatch")
	}
	s.runCommand(current, "/getupdate")
	if current.sess.ch.unacked[0].data[0] == SUpdate {
		t.Fatal("offered same build")
	}
	previous := s.update
	s.applyUpdate(nil, &Update{Build: 4}, nil)
	if s.update != previous {
		t.Fatal("allowed changed content at same build")
	}
	s.runCommand(nil, "update off")
	if s.update != nil {
		t.Fatal("off failed")
	}
	tail[80] = 0
	if err := os.WriteFile(path, data, 0600); err != nil {
		t.Fatal(err)
	}
	if u, err := loadUpdate(path); err == nil {
		u.Close()
		t.Fatal("accepted damaged footer")
	}
}
