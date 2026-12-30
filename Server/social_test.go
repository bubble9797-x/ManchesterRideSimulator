package main

import (
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

type social3 struct {
	*Server
	t   *testing.T
	now time.Time
}

func socialServer(t *testing.T, dir string, names ...string) *social3 {
	cfg, err := loadConfig(filepath.Join(dir, "server.properties"))
	if err != nil {
		t.Fatal(err)
	}
	store := &Store{dir: dir, Accounts: map[string]*Account{}}
	for _, n := range names {
		store.Accounts[key(n)] = &Account{Name: n, Hash: "SECRETHASH", Salt: "SECRETSALT"}
	}
	so, err := loadSocial(dir + "/friends.json")
	if err != nil {
		t.Fatal(err)
	}
	return &social3{&Server{dir: dir, players: map[uint16]*Player{}, sessions: map[uint32]*Session{}, cfg: cfg, store: store, social: so}, t, time.Now()}
}

func (s *social3) join(name string, build uint32) *Player {
	sess := &Session{ch: newChannel(), realAddr: "test", build: build}
	s.finishLogin(sess, s.store.Accounts[key(name)], false)
	if sess.player == nil {
		s.t.Fatalf("%s could not join", name)
	}
	return sess.player
}

// got returns and clears the friends messages waiting for a rider.
func got(p *Player) [][]byte {
	var out [][]byte
	for _, m := range p.sess.ch.unacked {
		if m.data[0] == SSocial {
			out = append(out, m.data)
		}
	}
	p.sess.ch.unacked = nil
	return out
}

func count(msgs [][]byte, kind uint8) int {
	n := 0
	for _, m := range msgs {
		if m[1] == kind {
			n++
		}
	}
	return n
}

// do sends one request the way the game does, two seconds after the last.
func (s *social3) do(p *Player, act uint8, name string) {
	w := &W{}
	w.U8(CSocial)
	w.U8(act)
	w.Str(name)
	s.now = s.now.Add(4 * time.Second)
	s.handleSocial(p, &R{b: w.b, p: 1}, s.now)
}

func (s *social3) rel(a, b string, want uint8) {
	s.t.Helper()
	if r := s.social.relation(key(a), key(b)); r != want {
		s.t.Fatalf("%s sees %s as %d, want %d", a, b, r, want)
	}
}

func TestFriendLifecycle(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat")
	a, b, c := s.join("Anna", 15), s.join("Ben", 15), s.join("Cat", 15)
	got(a)
	got(b)
	got(c)
	s.do(a, actAdd, "bEn") // account names ignore case
	s.rel("Anna", "Ben", relOutgoing)
	s.rel("Ben", "Anna", relIncoming)
	if m := got(b); count(m, socNotice) != 1 || count(m, socSet) != 1 {
		t.Fatal("request not delivered", m)
	}
	s.do(a, actAdd, "Ben")
	if count(got(b), socNotice) != 0 {
		t.Fatal("a retry notified again")
	}
	s.do(c, actAccept, "Anna") // nobody asked Cat
	got(c)                     // the reply to Cat's own request
	s.rel("Cat", "Anna", relNone)
	s.do(a, actAccept, "Ben") // you cannot accept your own request
	s.rel("Anna", "Ben", relOutgoing)
	s.do(b, actAccept, "Anna")
	s.rel("Anna", "Ben", relFriend)
	s.rel("Ben", "Anna", relFriend)
	if m := got(c); count(m, socSet)+count(m, socNotice) != 0 {
		t.Fatal("a third rider saw someone else's friendship")
	}
	s.do(a, actRemove, "Ben")
	s.rel("Ben", "Anna", relNone)

	// Asking each other counts as yes.
	s.do(a, actAdd, "Cat")
	s.do(c, actAdd, "Anna")
	s.rel("Anna", "Cat", relFriend)

	// Declining stops the same person asking again for a day, but not the other way round.
	s.do(b, actAdd, "Cat")
	s.do(c, actDecline, "Ben")
	s.do(b, actAdd, "Cat")
	s.rel("Ben", "Cat", relNone)
	s.do(c, actAdd, "Ben")
	s.rel("Cat", "Ben", relOutgoing)
	s.do(c, actCancel, "Ben")
	s.rel("Ben", "Cat", relNone)

	s.do(a, actAdd, "Anna")
	s.do(a, actAdd, "Nobody99")
	s.do(a, actAdd, "../etc")
	if len(s.social.sent) != 0 {
		t.Fatal("bad names accepted", s.social.sent)
	}
}

func TestBlockHidesAndStops(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat")
	a, b := s.join("Anna", 15), s.join("Ben", 15)
	s.do(a, actAdd, "Ben")
	s.do(b, actAccept, "Anna")
	s.do(a, actMeet, "")
	s.meet(a, "anna", 100, 200, "Shop")
	s.do(a, actInvite, "Ben")
	got(a)
	got(b)
	s.do(b, actBlock, "Anna")
	s.rel("Ben", "Anna", relBlocked)
	s.rel("Anna", "Ben", relNone) // told only that the friendship is gone
	if m := got(b); count(m, socGone) != 1 {
		t.Fatal("invitation survived a block")
	}
	got(a)
	s.do(a, actAdd, "Ben")
	refused := got(a)
	s.rel("Anna", "Ben", relNone)
	if len(got(b)) != 0 {
		t.Fatal("blocked rider reached them")
	}
	if len(refused) != 1 || strings.Contains(strings.ToLower(string(refused[0])), "block") {
		t.Fatal("the answer gives the block away")
	}
	if !s.muted(a, b) || s.muted(b, a) {
		t.Fatal("mute is one way, towards the rider who blocked")
	}
	s.handleMsg(a.sess, append([]byte{CChat, 5, 0}, "hello"...))
	for _, m := range b.sess.ch.unacked {
		if m.data[0] == SChat && bytes.Contains(m.data, []byte("hello")) {
			t.Fatal("chat from a blocked rider was passed on")
		}
	}
	// No presence for the blocked rider.
	got(a)
	s.removePlayer(b, "test")
	s.join("Ben", 15)
	if len(got(a)) != 0 {
		t.Fatal("presence leaked to a blocked rider")
	}
	s.do(s.online("ben"), actUnblock, "Anna")
	s.rel("Ben", "Anna", relNone) // friendship is not restored
	s.rel("Anna", "Ben", relNone)
}

func TestFriendsSurviveRestart(t *testing.T) {
	dir := t.TempDir()
	s := socialServer(t, dir, "Anna", "Ben", "Cat", "Dan")
	a, b := s.join("Anna", 15), s.join("Ben", 15)
	s.do(a, actAdd, "Ben")
	s.do(b, actAccept, "Anna")
	s.do(a, actAdd, "Cat") // Cat is offline: the request waits
	s.do(a, actBlock, "Dan")
	raw, err := os.ReadFile(dir + "/friends.json")
	if err != nil {
		t.Fatal(err)
	}
	if strings.Contains(string(raw), "SECRET") || strings.Contains(string(raw), "test") {
		t.Fatal("friends.json holds more than names")
	}
	s = socialServer(t, dir, "Anna", "Ben", "Cat", "Dan")
	s.rel("Anna", "Ben", relFriend)
	s.rel("Cat", "Anna", relIncoming)
	s.rel("Anna", "Dan", relBlocked)
	c := s.join("Cat", 15)
	m := got(c)
	if count(m, socList) != 1 || !bytes.Contains(m[0], []byte("Anna")) || bytes.Contains(m[0], []byte("SECRET")) {
		t.Fatal("waiting request not shown at login")
	}
	// A deleted account leaves nothing for the next owner of the name.
	s.socialForget("anna")
	s.rel("Ben", "Anna", relNone)
	s.rel("Cat", "Anna", relNone)
	if again, _ := loadSocial(dir + "/friends.json"); len(again.friends)+len(again.sent)+len(again.blocks) != 0 {
		t.Fatal("deleted account still on disk")
	}
	if os.WriteFile(dir+"/friends.json", []byte("{broken"), 0600) != nil {
		t.Fatal("write")
	}
	if _, err := loadSocial(dir + "/friends.json"); err == nil {
		t.Fatal("a damaged file must stop the server, not be replaced with an empty one")
	}
}

func TestPresenceForFriendsOnlyAndOldGames(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat", "Old")
	a, b, c, old := s.join("Anna", 15), s.join("Ben", 15), s.join("Cat", 15), s.join("Old", 14)
	s.do(a, actAdd, "Ben")
	s.do(b, actAccept, "Anna")
	s.do(a, actAdd, "Old")
	if len(got(old)) != 0 {
		t.Fatal("an older game received a friends message")
	}
	s.do(old, actAccept, "Anna")
	s.rel("Old", "Anna", relIncoming) // and cannot use the feature
	got(a)
	got(c)
	s.removePlayer(b, "test")
	m := got(a)
	if count(m, socSet) != 1 || m[0][len(m[0])-1] != 0 {
		t.Fatal("friend not told about going offline")
	}
	b = s.join("Ben", 15)
	m = got(a)
	if count(m, socSet) != 1 || m[0][len(m[0])-1] != 1 || count(m, socNotice) != 0 {
		t.Fatal("quick return should update the list without a pop-up")
	}
	s.removePlayer(b, "test")
	s.social.leftAt["ben"] = time.Now().Add(-time.Hour)
	got(a)
	s.join("Ben", 15)
	if count(got(a), socNotice) != 1 {
		t.Fatal("friend came online without a notice")
	}
	if len(got(c)) != 0 {
		t.Fatal("presence leaked to a stranger")
	}
}

func TestRideOut(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat", "Dan")
	a, b, c, d := s.join("Anna", 15), s.join("Ben", 15), s.join("Cat", 15), s.join("Dan", 15)
	for _, n := range []string{"Ben", "Cat"} {
		s.do(a, actAdd, n)
		s.do(s.online(key(n)), actAccept, "Anna")
	}
	s.do(a, actInvite, "Ben")
	if len(s.social.rides) != 0 {
		t.Fatal("invited without a meeting point")
	}
	s.meet(a, "anna", 500, -700, cleanLabel("  Skate\u202e park\n"))
	s.do(a, actInvite, "Dan") // not a friend
	got(d)
	got(b)
	got(c)
	s.do(a, actInvite, "*")
	if count(got(b), socInvite) != 1 || count(got(c), socInvite) != 1 || len(got(d)) != 0 {
		t.Fatal("wrong riders invited")
	}
	r := s.social.rideOf("anna")
	if r.label != "Skate park" {
		t.Fatalf("label %q", r.label)
	}
	if s.social.rideOf("ben") != nil {
		t.Fatal("joined without agreeing")
	}
	s.answerInvite(d, "dan", r.id, true, s.now) // guessing the number does not get you in
	if s.social.rideOf("dan") != nil {
		t.Fatal("uninvited rider joined")
	}
	s.answerInvite(b, "ben", r.id, true, s.now)
	s.answerInvite(c, "cat", r.id, false, s.now)
	if s.social.rideOf("ben") != r || s.social.rideOf("cat") != nil || len(r.invited) != 0 {
		t.Fatal("answers not applied")
	}
	s.meet(b, "ben", 1, 1, "Mine") // only the host moves the point
	if r.x != 500 {
		t.Fatal("guest moved the meeting point")
	}
	// A short drop keeps your place. A long one does not.
	s.removePlayer(b, "test")
	s.socialTick(time.Now())
	b = s.join("Ben", 15)
	if s.social.rideOf("ben") != r || count(got(b), socRide) != 1 {
		t.Fatal("place lost after a quick reconnect")
	}
	s.removePlayer(a, "test")
	got(b)
	s.socialTick(time.Now().Add(rideGrace + time.Minute))
	if len(s.social.rides) != 0 || count(got(b), socRide) != 1 {
		t.Fatal("ride-out outlived its host")
	}
}

func TestSocialLimits(t *testing.T) {
	names := []string{"Anna", "Zed"}
	for i := 0; i < maxPending+5; i++ {
		names = append(names, fmt.Sprintf("Rider%d", i))
	}
	s := socialServer(t, t.TempDir(), names...)
	a := s.join("Anna", 15)
	for i := 0; i < maxPending+5; i++ {
		s.do(a, actAdd, fmt.Sprintf("Rider%d", i))
	}
	if n := len(s.social.sent["anna"]); n != maxPending {
		t.Fatalf("%d requests waiting", n)
	}
	z := s.join("Zed", 15)
	got(z)
	for i := 0; i < 40; i++ { // a burst, and reconnecting does not reset it
		if i == 20 {
			s.removePlayer(z, "test")
			z = s.join("Zed", 15)
		}
		w := &W{}
		w.U8(actBlock)
		w.Str(fmt.Sprintf("Rider%d", i))
		s.handleSocial(z, &R{b: w.b}, s.now)
	}
	if n := len(s.social.blocks["zed"]); n != 20 {
		t.Fatalf("%d actions in one moment", n)
	}
	// Truncated and odd packets are ignored.
	for _, b := range [][]byte{{}, {actAdd}, {actAdd, 9, 0, 'x'}, {actMeet, 1, 2}, {actAnswer, 1}, {200, 0, 0}} {
		s.now = s.now.Add(time.Hour)
		s.handleSocial(a, &R{b: b}, s.now)
	}
	// Every page of a full list fits one packet.
	s.removePlayer(a, "test")
	for _, m := range got(s.join("Anna", 15)) {
		if len(m) > MaxPacket-11 {
			t.Fatalf("page of %d bytes", len(m))
		}
	}
}
