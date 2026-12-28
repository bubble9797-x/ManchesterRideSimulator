package main

import (
	"math"
	"os"
	"regexp"
	"strconv"
	"strings"
	"testing"
	"time"
)

// ride puts a rider somewhere, in metres.
func ride(p *Player, x, y float32) {
	w := &W{}
	w.F32(x * 100)
	w.F32(y * 100)
	w.F32(0)
	copy(p.state[:], w.b)
	p.hasPos = true
}

// shoot fires along the x axis turned by some degrees.
func (s *social3) shoot(p *Player, gun, parts uint8, degrees float64, at ...*Player) {
	w := &W{}
	w.U8(CFight)
	w.U8(driveShot)
	w.U8(gun)
	w.U8(parts)
	w.U16(uint16(int(degrees/360*65536) & 0xFFFF))
	w.U16(0)
	w.U8(uint8(len(at)))
	for _, o := range at {
		w.U16(o.id)
	}
	s.handleFight(p, &R{b: w.b, p: 1}, s.now)
}

func (s *social3) later(d time.Duration) { s.now = s.now.Add(d) }

func driveMatch(t *testing.T) (s *social3, a, b, c, d *Player) {
	s = socialServer(t, t.TempDir(), "Anna", "Ben", "Cat", "Dan")
	a, b, c, d = s.join("Anna", 18), s.join("Ben", 18), s.join("Cat", 18), s.join("Dan", 18)
	s.openOwnRooms()
	var id uint32
	for _, r := range s.rooms {
		if r.driveBy() {
			id = r.id
		}
	}
	for _, p := range []*Player{a, b, c} {
		s.enter(p, id, "")
		if !p.room.driveBy() {
			t.Fatal("could not join Drive By")
		}
	}
	ride(a, 0, 0)
	ride(b, 40, 0)
	ride(c, 0, 40)
	ride(d, 40, 0)
	s.now = time.Now().Add(time.Minute)
	for _, p := range []*Player{a, b, c, d} {
		took(p, SFight)
	}
	return
}

func TestDriveByHits(t *testing.T) {
	s, a, b, c, d := driveMatch(t)
	s.shoot(a, 0, 0, 0, b)
	if b.drive.shield != 91 {
		t.Fatal("a fair hit took", 100-b.drive.shield)
	}
	for _, p := range []*Player{a, b, c} {
		if m := took(p, SFight); len(ofKind(m, driveShots)) != 1 || len(ofKind(m, driveShield)) != 1 {
			t.Fatal("everyone in the match should see the shot and the shield")
		}
	}
	if len(took(d, SFight)) != 0 {
		t.Fatal("a shot reached the main server")
	}
	fair := func(why string) {
		t.Helper()
		if b.drive.shield != 91 || c.drive.shield != 100 || d.drive.shield != 0 {
			t.Fatal(why, b.drive.shield, c.drive.shield, d.drive.shield)
		}
	}
	s.later(time.Second)
	s.shoot(a, 0, 0, 180, b)
	fair("hit somebody behind")
	s.later(time.Second)
	s.shoot(a, 0, 0, 0, b, c)
	fair("one shot of a gun for one hit two")
	s.later(time.Second)
	s.shoot(a, 0, 0, 0, d)
	fair("hit a rider on the main server")
	s.later(time.Second)
	s.shoot(a, 0, 0, 0, a)
	s.shoot(a, 6, 0, 0, b)
	s.shoot(a, 0, 64, 0, b)
	fair("a gun or part that does not exist")
	s.later(time.Second)
	ride(b, 90, 0)
	s.shoot(a, 0, 0, 0, b)
	fair("hit from too far away")
	s.shoot(d, 0, 0, 0, b)
	fair("a rider on the main server shot into the match")
	s.later(3 * time.Second)
	ride(b, 10, 0)
	s.shoot(a, 1, 0, 0, b, b, b)
	if b.drive.shield != 69 {
		t.Fatal("one shot counted more than once", b.drive.shield)
	}
	s.later(3 * time.Second)
	ride(b, float32(math.NaN()), 0)
	s.shoot(a, 5, 0, 0, b)
	if b.drive.shield != 69 {
		t.Fatal("hit a rider who is nowhere")
	}

	// The arc jumps from rider to rider, not across the map.
	s.later(5 * time.Second)
	ride(b, 20, 0)
	ride(c, 20, 20)
	s.shoot(a, 3, 0, 0, b, c)
	if c.drive.shield != 88 || b.drive.shield != 57 {
		t.Fatal("arc", b.drive.shield, c.drive.shield)
	}
	s.later(time.Second)
	ride(c, 20, 60)
	s.shoot(a, 3, 0, 0, b, c)
	if c.drive.shield != 88 {
		t.Fatal("the arc jumped forty metres sideways")
	}
}

func TestDriveByRate(t *testing.T) {
	s, a, b, _, _ := driveMatch(t)
	shots := func(gun uint8, every, last time.Duration) int {
		s.later(20 * time.Second)
		n := 0
		for at := time.Duration(0); at < last; at += every {
			took(b, SFight)
			b.drive.shield = 100
			s.shoot(a, gun, 0, 0, b)
			n += len(ofKind(took(b, SFight), driveShots))
			s.later(every)
		}
		return n
	}
	if n := shots(0, 10*time.Millisecond, 2*time.Second); n > 11 {
		t.Fatal("pulse shots in two seconds:", n)
	}
	if n := shots(0, 230*time.Millisecond, 2*time.Second); n != 9 {
		t.Fatal("honest shots were refused:", n)
	}
	// 100 to start with and 16 a second pay for 100 + 160 + the slack in ten seconds.
	if n := shots(2, 10*time.Millisecond, 10*time.Second); n > 10 {
		t.Fatal("prism ignored its charge:", n)
	}
}

func TestDriveByMatch(t *testing.T) {
	s, a, b, c, _ := driveMatch(t)
	room := a.room
	beat := func() {
		t.Helper()
		for i := 0; i < 10 && !b.drive.down; i++ {
			s.later(3 * time.Second)
			s.shoot(a, 2, 0, 0, b)
		}
		if !b.drive.down {
			t.Fatal("ten good shots did not beat a rider")
		}
	}
	beat()
	if a.drive.beaten != 1 || b.drive.falls != 1 {
		t.Fatal("score", a.drive.beaten, b.drive.falls)
	}
	s.shoot(b, 0, 0, 180, a)
	s.later(2 * time.Second)
	s.shoot(a, 2, 0, 0, b)
	if a.drive.shield != 100 || a.drive.beaten != 1 {
		t.Fatal("a fallen rider still counts")
	}
	s.driveTick(room, s.now)
	if !b.drive.down {
		t.Fatal("back too soon")
	}
	s.later(driveDown)
	s.driveTick(room, s.now)
	if b.drive.down || b.drive.shield != 100 {
		t.Fatal("did not get up")
	}
	s.shoot(a, 2, 0, 0, b)
	if b.drive.shield != 100 {
		t.Fatal("hit while just back")
	}
	s.later(driveSafe + time.Second)
	s.shoot(a, 2, 0, 0, b)
	if b.drive.shield != 64 {
		t.Fatal("protected for too long")
	}
	s.later(time.Second)
	s.driveTick(room, s.now)
	if b.drive.shield != 64 {
		t.Fatal("refilled in the middle of a fight")
	}
	s.later(driveQuiet)
	s.driveTick(room, s.now)
	s.driveTick(room, s.now)
	if b.drive.shield != 72 {
		t.Fatal("refill", b.drive.shield)
	}

	// First to ten. Then nothing counts until the next match, somewhere else.
	for a.drive.beaten < driveWin {
		beat()
		if a.drive.beaten < driveWin {
			s.later(driveDown + time.Second)
			s.driveTick(room, s.now)
		}
	}
	if !room.done {
		t.Fatal("nobody won")
	}
	s.shoot(a, 5, 0, 0, c)
	ride(c, 5, 0)
	s.later(3 * time.Second)
	s.shoot(a, 5, 0, 0, c)
	if c.drive.shield != 100 {
		t.Fatal("hit after the match")
	}
	took(c, SFight)
	s.later(driveRest)
	s.driveTick(room, s.now)
	if room.done || a.drive.beaten != 0 || b.drive.falls != 0 || b.drive.down || room.place != 1 {
		t.Fatal("no new match")
	}
	if m := ofKind(took(c, SFight), driveTable); len(m) != 1 || m[0][2] != 1 || m[0][3] != 1 {
		t.Fatal("the new match was not announced", m)
	}

	// Leaving gives up your score, and the others hear about it.
	a.drive.beaten = 3
	took(c, SFight)
	s.room(a, roomLeave, nil)
	if a.drive.beaten != 0 || len(ofKind(took(c, SFight), driveTable)) != 1 {
		t.Fatal("still in the match after leaving")
	}
}

func TestOwnRooms(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Old")
	a, b, old := s.join("Anna", 18), s.join("Ben", 18), s.join("Old", 17)
	s.openOwnRooms()
	if len(s.rooms) != 2 || s.hostedRooms() != 0 {
		t.Fatal("places", len(s.rooms))
	}
	s.roomTick(time.Now().Add(24 * time.Hour))
	if len(s.rooms) != 2 {
		t.Fatal("the server closed its own place")
	}
	var drive *Room
	for _, r := range s.rooms {
		if r.driveBy() {
			drive = r
		}
	}
	listed := func(p *Player) int {
		took(p, SRoom)
		s.room(p, roomList, nil)
		return int(ofKind(took(p, SRoom), roomPage)[0][3])
	}
	if n, o := listed(a), listed(old); n != 2 || o != 1 {
		t.Fatal("a build 17 game should not see Drive By:", n, o)
	}
	s.enter(old, drive.id, "")
	if old.room != nil {
		t.Fatal("a build 17 game joined Drive By")
	}
	s.enter(a, drive.id, "")
	s.room(a, roomEnv, func(w *W) { w.U8(3); w.F32(2) })
	s.room(a, roomClose, nil)
	s.kickFromRoom(a, "Ben")
	if a.room != drive || drive.weather != -1 || s.rooms[drive.id] == nil {
		t.Fatal("a rider changed the server's own place")
	}

	// They do not use up a player server's place, and a player server can be the same game.
	s.cfg.Set("player-servers-max", "1")
	s.room(b, roomHost, func(w *W) { w.Str("Ben's rides"); w.Str(""); w.U16(8); w.U8(0) })
	if b.room == nil || b.room.mode != 0 {
		t.Fatal("no room for a player server")
	}
	s.enter(old, b.room.id, "")
	s.room(b, roomHost, func(w *W) { w.Str("Ben's rides"); w.Str("hush"); w.U16(8); w.U8(2) })
	if !b.room.driveBy() || !b.room.locked || b.drive.shield != 100 {
		t.Fatal("a player server could not become Drive By")
	}
	if old.room != nil {
		t.Fatal("a build 17 game was left in a mode it does not know")
	}
	s.room(old, roomHost, func(w *W) { w.Str("Old rides"); w.Str(""); w.U16(8); w.U8(2) })
	if old.room != nil {
		t.Fatal("a build 17 game hosted Drive By")
	}

	s = socialServer(t, t.TempDir(), "Anna")
	s.cfg.Set("game-modes", "false")
	s.openOwnRooms()
	if len(s.rooms) != 0 {
		t.Fatal("game-modes=false was ignored")
	}
}

// The two lists must agree, or honest shots would be refused.
func TestDriveGunsMatchTheGame(t *testing.T) {
	src, err := os.ReadFile("../Source/ManchesterRide/Sim/DriveBy.h")
	if err != nil {
		t.Skip("the game's source is not here")
	}
	number := func(v string) float64 {
		f, err := strconv.ParseFloat(strings.TrimSuffix(strings.TrimSpace(v), "f"), 64)
		if err != nil {
			t.Fatal(err)
		}
		return f
	}
	rows := regexp.MustCompile(`(?m)^\s*\{"\w+",\s*"[^"]*",(\s*[\d.][^}]*)\}`).FindAllSubmatch(src, -1)
	if len(rows) != len(driveGuns) {
		t.Fatal("guns in the game:", len(rows))
	}
	duel := regexp.MustCompile(`DuelDamage\[ToolCount\]=\{([^}]*)\}`).FindSubmatch(src)
	if duel == nil {
		t.Fatal("no DuelDamage")
	}
	damage := strings.Split(string(duel[1]), ",")
	for i, row := range rows {
		f := strings.Split(string(row[1]), ",") // damage wait cost cone range targets chain slow unlock
		g := driveGuns[i]
		for k, v := range []float64{g.damage, g.wait, g.cost, g.cone, g.reach, float64(g.targets), g.chain, g.slow} {
			have := f[k]
			if k == 0 {
				have = damage[i]
			}
			if number(have) != v {
				t.Errorf("gun %d, column %d: %s in the game, %v here", i, k, have, v)
			}
		}
	}
	// No set of parts makes a gun that ends it in two hits or out-shoots everything else by far.
	for i, g := range driveGuns {
		for code := 0; code < 64; code++ {
			f := g.fitted(uint8(code))
			if f.damage > driveMost || f.damage/f.wait > 75 {
				t.Errorf("gun %d with parts %d: %.0f a hit, %.0f a second", i, code, f.damage, f.damage/f.wait)
			}
		}
	}
}
