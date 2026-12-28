package main

import (
	"bytes"
	"testing"
	"time"
)

func (s *social3) room(p *Player, act uint8, fill func(*W)) {
	w := &W{}
	w.U8(CRoom)
	w.U8(act)
	if fill != nil {
		fill(w)
	}
	s.now = s.now.Add(4 * time.Second)
	s.handleRoom(p, &R{b: w.b, p: 1}, s.now)
}

func (s *social3) host(p *Player, name, pass string, most uint16) {
	s.room(p, roomHost, func(w *W) { w.Str(name); w.Str(pass); w.U16(most); w.U8(0) })
}

func (s *social3) enter(p *Player, id uint32, pass string) {
	s.room(p, roomJoin, func(w *W) { w.U32(id); w.Str(pass) })
}

// took returns the waiting messages of one type and forgets everything.
func took(p *Player, kind uint8) [][]byte {
	var out [][]byte
	for _, m := range p.sess.ch.unacked {
		if m.data[0] == kind {
			out = append(out, m.data)
		}
	}
	p.sess.ch.unacked = nil
	return out
}

func TestPlayerServers(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat", "Old")
	a, b, c, old := s.join("Anna", 16), s.join("Ben", 16), s.join("Cat", 16), s.join("Old", 15)
	all := []*Player{a, b, c, old}
	clear := func() {
		for _, p := range all {
			p.sess.ch.unacked = nil
		}
	}
	clear()

	s.host(a, "Anna's server", "hush", 2)
	if len(s.rooms) != 1 || a.room == nil || !a.room.hostedBy(a) {
		t.Fatal("hosting did not open a server")
	}
	id := a.room.id
	if n := len(took(b, SPlayerLeave)); n != 1 {
		t.Fatal("riders left behind should see the host go once, saw", n)
	}
	if n := len(took(a, SPlayerLeave)); n != 3 {
		t.Fatal("the host should lose the three riders on the main server, lost", n)
	}
	clear()

	// The list shows it, with a password, and never the password itself.
	s.room(b, roomList, nil)
	page := took(b, SRoom)
	if len(page) != 1 || !bytes.Contains(page[0], []byte("Anna's server")) || bytes.Contains(page[0], []byte("hush")) {
		t.Fatal("server list is wrong", page)
	}
	s.enter(b, id, "")
	s.enter(b, id, "wrong")
	if b.room != nil {
		t.Fatal("got in without the password")
	}
	s.enter(b, id, "hush")
	if b.room != a.room {
		t.Fatal("the right password did not let Ben in")
	}
	s.enter(c, id, "hush")
	if c.room != nil {
		t.Fatal("a full server took another rider")
	}
	s.room(old, roomJoin, func(w *W) { w.U32(id); w.Str("hush") })
	if old.room != nil {
		t.Fatal("a game that does not know player servers was moved")
	}
	clear()

	// Chat, looks and ride states stay inside.
	chat := &W{}
	chat.U8(CChat)
	chat.Str("only here")
	s.handleMsg(b.sess, chat.b)
	if len(took(a, SChat)) != 1 || len(took(c, SChat)) != 0 || len(took(old, SChat)) != 0 {
		t.Fatal("chat crossed between servers")
	}
	for _, p := range all {
		p.hasPos, p.dirty = true, true
	}
	s.tick() // sessions are not registered here, so nothing goes to a socket
	company := map[*Player]*Player{a: b, b: a, c: old, old: c}
	for _, to := range all {
		states, pings := 0, 0
		for _, m := range to.sess.ch.unrel {
			r := &R{b: m, p: 2}
			switch m[0] {
			case SStates:
				if states = int(m[1]); states != 1 || r.U16() != company[to].id {
					t.Fatal(to.name, "sees riders from another server")
				}
			case SPings:
				pings = int(m[1])
			}
		}
		if states != 1 || pings != 2 {
			t.Fatal(to.name, "got", states, "states and", pings, "pings")
		}
		to.sess.ch.unrel = nil
	}
	clear()

	// Only the host changes the sky, and only for that server.
	sky := func(w *W) { w.U8(4); w.F32(22) }
	s.room(b, roomEnv, sky)
	if len(took(a, SEnv)) != 0 {
		t.Fatal("a guest changed the weather")
	}
	s.room(a, roomEnv, sky)
	if len(took(a, SEnv)) != 1 || len(took(b, SEnv)) != 1 || len(took(c, SEnv)) != 0 || s.weather != 0 && s.weather != -1 {
		t.Fatal("the host's weather went to the wrong riders")
	}

	// Removing somebody keeps them out.
	s.room(b, roomKick, func(w *W) { w.Str("Anna") })
	if a.room == nil {
		t.Fatal("a guest removed the host")
	}
	s.room(a, roomKick, func(w *W) { w.Str("ben") })
	if b.room != nil {
		t.Fatal("Ben is still there")
	}
	s.enter(b, id, "hush")
	if b.room != nil {
		t.Fatal("a removed rider came back")
	}

	// One server each: hosting again changes it. Closing sends everyone home.
	s.host(a, "Night rides", "", 900)
	if len(s.rooms) != 1 || a.room.id != id || a.room.name != "Night rides" || a.room.locked || a.room.max != roomRiders {
		t.Fatal("changing your server went wrong")
	}
	s.host(c, "night RIDES", "", 8)
	if len(s.rooms) != 1 {
		t.Fatal("two servers with one name")
	}
	s.enter(c, id, "")
	if c.room != a.room {
		t.Fatal("an open server refused Cat")
	}
	s.room(c, roomClose, nil)
	if len(s.rooms) != 1 {
		t.Fatal("a guest closed the server")
	}
	s.room(a, roomClose, nil)
	if len(s.rooms) != 0 || a.room != nil || c.room != nil {
		t.Fatal("closing left something behind")
	}
}

func TestPlayerServerLimits(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat")
	a, b, c := s.join("Anna", 16), s.join("Ben", 16), s.join("Cat", 16)
	s.host(a, "x", "", 8)
	s.host(a, "this name is far too long to be the name of a server", "", 8)
	if len(s.rooms) != 0 {
		t.Fatal("a bad name was accepted")
	}
	s.cfg.Set("player-servers-max", "1")
	s.host(a, "First", "", 8)
	s.host(b, "Second", "", 8)
	if len(s.rooms) != 1 {
		t.Fatal("more servers than allowed")
	}
	// Blocking works both ways, without saying why.
	s.do(a, actBlock, "Cat")
	s.enter(c, a.room.id, "")
	if c.room != nil {
		t.Fatal("a blocked rider joined")
	}
	// Guessing passwords is slow.
	s.host(a, "First", "secret", 8)
	n := 0
	for i := 0; i < 40; i++ {
		b.sess.ch.unacked = nil
		w := &W{}
		w.U8(CRoom)
		w.U8(roomJoin)
		w.U32(a.room.id)
		w.Str("guess")
		s.handleRoom(b, &R{b: w.b, p: 1}, s.now)
		if m := took(b, SRoom); len(m) == 1 && bytes.Contains(m[0], []byte("Wrong password")) {
			n++
		}
	}
	if n > 10 {
		t.Fatal("guesses allowed:", n)
	}
	// Empty servers close by themselves, busy ones do not.
	r := a.room
	s.roomTick(time.Now().Add(time.Hour))
	if s.rooms[r.id] == nil {
		t.Fatal("closed with a rider inside")
	}
	s.removePlayer(a, "test")
	s.roomTick(time.Now().Add(time.Minute))
	if s.rooms[r.id] == nil {
		t.Fatal("closed too soon for the host to come back")
	}
	s.roomTick(time.Now().Add(roomIdleTime + time.Minute))
	if len(s.rooms) != 0 {
		t.Fatal("an empty server stayed open")
	}
}
