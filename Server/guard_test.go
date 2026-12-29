package main

import (
	"fmt"
	"math"
	"net"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestGuessingLocksOutOnlyTheGuesser(t *testing.T) {
	var g guard
	now := time.Now()
	for i := 0; i < guessPerHost; i++ {
		if !g.mayTry("anna", "1.1.1.1", now) {
			t.Fatal("stopped after only", i)
		}
		g.wrong("anna", "1.1.1.1", now)
	}
	if g.mayTry("anna", "1.1.1.1", now) {
		t.Fatal("the guesser can go on")
	}
	if !g.mayTry("anna", "2.2.2.2", now) || !g.mayTry("ben", "1.1.1.1", now) {
		t.Fatal("somebody else was locked out")
	}
	// Many addresses together: strangers wait, the owner's own address does not.
	g.right("anna", "2.2.2.2")
	for i := 0; i < guessPerName; i++ {
		g.wrong("anna", fmt.Sprint("3.3.3.", i), now)
	}
	if g.mayTry("anna", "4.4.4.4", now) || !g.mayTry("anna", "2.2.2.2", now) {
		t.Fatal("the limit over all addresses is wrong")
	}
	later := now.Add(guessWindow + time.Second)
	if !g.mayTry("anna", "1.1.1.1", later) {
		t.Fatal("the lock never ends")
	}
	g.tidy(later)
	if len(g.byHost) != 0 || len(g.byName) != 0 {
		t.Fatal("old guesses are kept for ever")
	}
}

func TestNewAccountsPerAddress(t *testing.T) {
	var g guard
	now := time.Now()
	for i := 0; i < newPerHost; i++ {
		if !g.mayRegister("1.1.1.1", now) {
			t.Fatal("stopped after only", i)
		}
		g.registered("1.1.1.1", now)
	}
	if g.mayRegister("1.1.1.1", now) || !g.mayRegister("2.2.2.2", now) || !g.mayRegister("1.1.1.1", now.Add(newWindow)) {
		t.Fatal("the limit on new accounts is wrong")
	}
}

func TestWhereRidersComeFrom(t *testing.T) {
	s := &Server{}
	local, far := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 5000}, &net.UDPAddr{IP: net.IPv4(8, 8, 4, 4), Port: 5000}
	for _, c := range []struct {
		sess Session
		want string
	}{{Session{addr: local, realAddr: "9.9.9.9:77"}, "9.9.9.9"}, {Session{addr: local, realAddr: "[2001:db8::1]:77"}, "2001:db8::1"}, {Session{addr: local}, "127.0.0.1:5000"}, {Session{addr: far}, "8.8.4.4"}} {
		if got := s.hostOf(&c.sess); got != c.want {
			t.Fatal("got", got, "want", c.want)
		}
	}
}

func TestPrivateMessagesStayOutOfTheLog(t *testing.T) {
	for in, want := range map[string]string{"/msg Ben meet me at six": "/msg (private)", "/W ben hi": "/w (private)", "/ tell ben hi": "/tell (private)", "/r see you": "/r (private)", "/r": "/r (private)", "/tp Ben": "/tp Ben", "/msgs": "/msgs"} {
		if got := loggable(in); got != want {
			t.Fatalf("%q is logged as %q", in, got)
		}
	}
}

func TestClockTimes(t *testing.T) {
	for in, want := range map[string]float32{"18:30": 18.5, "7": 7, "7.5": 7.5, "0": 0, "24": 24, "00:15": .25} {
		if got, ok := clockTime(in); !ok || math.Abs(float64(got-want)) > 1e-4 {
			t.Fatal(in, got, ok)
		}
	}
	for _, in := range []string{"nan", "NaN", "inf", "-1", "25", "18:75", "24:00", "-1:30", "x", ""} {
		if got, ok := clockTime(in); ok {
			t.Fatal(in, "was taken as", got)
		}
	}
}

func TestTeleportRules(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat")
	a, b, c := s.join("Anna", DriveBuild), s.join("Ben", DriveBuild), s.join("Cat", DriveBuild)
	for i, p := range []*Player{a, b, c} {
		ride(p, float32(i*1000), 0)
	}
	moved := func(p *Player, line string) bool {
		p.sess.ch.unacked = nil
		s.runCommand(p, line)
		return len(took(p, STeleport)) == 1
	}
	if !moved(a, "tp Ben") || !moved(a, "tp 53.48 -2.24") {
		t.Fatal("teleporting in free roam stopped working")
	}
	// The game's fast travel sends the same command, so the owner's setting covers both.
	s.cfg.vals["allow-player-teleport"] = "false"
	if moved(a, "tp 53.4785000 -2.2550000") {
		t.Fatal("teleported with teleporting switched off")
	}
	s.cfg.vals["allow-player-teleport"] = "true"
	for _, bad := range []string{"tp nan nan", "tp 53.48 nan", "tp inf 0", "tp 53.48 -2.9"} {
		if moved(a, bad) {
			t.Fatal(bad, "moved a rider")
		}
	}
	// Blocked, either way round. Friends of neither are not affected, and operators still can.
	s.do(b, actBlock, "Anna")
	if moved(a, "tp Ben") || moved(b, "tp Anna") {
		t.Fatal("teleported to a rider they have blocked, or who blocked them")
	}
	if !moved(c, "tp Ben") {
		t.Fatal("Cat was stopped too")
	}
	a.op = true
	if !moved(a, "tp Ben") {
		t.Fatal("an operator was stopped")
	}
	a.op = false
	// Not in a match.
	for _, mode := range []uint8{1, 2} {
		r := &Room{name: "Match", mode: mode, own: true}
		s.addRoom(r)
		s.moveTo(a, r, "")
		s.moveTo(c, r, "")
		if moved(a, "tp Cat") || moved(a, "tp 53.48 -2.24") {
			t.Fatal("teleported during", modeName(mode))
		}
	}
}

func TestScoreGoesWhenEveryoneLeaves(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben")
	a, b := s.join("Anna", DriveBuild), s.join("Ben", DriveBuild)
	r := &Room{name: "Heroes & Villains", mode: 1, own: true}
	s.addRoom(r)
	s.moveTo(a, r, "")
	s.moveTo(b, r, "")
	r.score = [2]int{4, 7}
	s.moveTo(a, nil, "")
	if r.score != [2]int{4, 7} {
		t.Fatal("the score went while Ben was still there")
	}
	s.removePlayer(b, "test")
	if r.score != [2]int{} {
		t.Fatal("an empty server kept its score")
	}
}

func TestKickedConnectionIsFinished(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna")
	a := s.join("Anna", DriveBuild)
	sess := a.sess
	sess.addr = &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 5000}
	sess.closing = true
	s.removePlayer(a, "kicked")
	w := &W{}
	w.U8(CLogin)
	w.U8(2)
	w.Str("Anna")
	w.Str("token")
	w.U32(DriveBuild)
	w.Str("1")
	sess.ch.unacked = nil
	s.handleMsg(sess, w.b)
	if len(sess.ch.unacked) != 0 || len(s.players) != 0 {
		t.Fatal("a kicked connection could log in again")
	}
}

func TestOperatorNewsStaysOnItsServer(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat")
	a, b, c := s.join("Anna", DriveBuild), s.join("Ben", DriveBuild), s.join("Cat", DriveBuild)
	s.host(a, "Anna's server", "", 8)
	s.enter(b, a.room.id, "")
	for _, p := range []*Player{a, b, c} {
		p.sess.ch.unacked = nil
	}
	s.runCommand(nil, "op Ben")
	if len(took(a, SPlayer)) != 1 || len(took(c, SPlayer)) != 0 {
		t.Fatal("riders on another server were told, or those on this one were not")
	}
}

func TestBackups(t *testing.T) {
	dir := t.TempDir()
	os.WriteFile(filepath.Join(dir, "accounts.json"), []byte("[1]"), 0600)
	mine := filepath.Join(dir, "backups", "my own folder")
	os.MkdirAll(mine, 0700)
	day := time.Date(2026, 3, 1, 12, 0, 0, 0, time.Local)
	for i := 0; i < backupKeep+5; i++ {
		if err := backup(dir, day.AddDate(0, 0, i)); err != nil {
			t.Fatal(err)
		}
	}
	list, _ := os.ReadDir(filepath.Join(dir, "backups"))
	if len(list) != backupKeep+1 {
		t.Fatal("kept", len(list))
	}
	if _, err := os.Stat(mine); err != nil {
		t.Fatal("removed a folder it did not make")
	}
	last := filepath.Join(dir, "backups", day.AddDate(0, 0, backupKeep+4).Format(backupPattern), "accounts.json")
	if b, _ := os.ReadFile(last); string(b) != "[1]" {
		t.Fatal("the copy is wrong")
	}
	// Once a day, starting straight away.
	s := &Server{dir: dir}
	s.backupTick(day)
	if s.backedUp != day {
		t.Fatal("no backup at the start")
	}
	s.backupTick(day.Add(time.Hour))
	if s.backedUp != day {
		t.Fatal("backed up again within the day")
	}
}
