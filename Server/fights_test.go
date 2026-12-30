package main

import (
	"math"
	"testing"
	"time"
)

func (s *social3) fight(p *Player, act uint8, fill func(*W)) {
	w := &W{}
	w.U8(CFight)
	w.U8(act)
	if fill != nil {
		fill(w)
	}
	s.handleFight(p, &R{b: w.b, p: 1}, s.now)
}

func (s *social3) stand(p *Player, x float32, health uint8) {
	s.fight(p, fightPose, func(w *W) {
		w.F32(x)
		w.F32(0)
		w.F32(0)
		w.Bytes(make([]byte, 11))
		w.U8(health)
	})
}

func (s *social3) hit(p, target *Player, damage float32) {
	s.fight(p, fightHit, func(w *W) {
		w.U16(target.id)
		w.F32(damage)
		for i := 0; i < 6; i++ {
			w.F32(1)
		}
	})
}

func ofKind(msgs [][]byte, kind uint8) [][]byte {
	var out [][]byte
	for _, m := range msgs {
		if m[1] == kind {
			out = append(out, m)
		}
	}
	return out
}

func TestFights(t *testing.T) {
	s := socialServer(t, t.TempDir(), "Anna", "Ben", "Cat", "Dan")
	a, b, c, d := s.join("Anna", 17), s.join("Ben", 17), s.join("Cat", 17), s.join("Dan", 17)
	s.fight(a, fightEnter, func(w *W) { w.U8(0) })
	if a.fighting {
		t.Fatal("a fight started on the main server")
	}
	s.room(a, roomHost, func(w *W) { w.Str("Free riding"); w.Str(""); w.U16(8); w.U8(0) })
	s.fight(a, fightEnter, func(w *W) { w.U8(0) })
	if a.fighting {
		t.Fatal("a fight started on a free roam server")
	}
	s.room(a, roomHost, func(w *W) { w.Str("Arena"); w.Str(""); w.U16(8); w.U8(1) })
	s.enter(b, a.room.id, "")
	s.enter(c, a.room.id, "")
	s.fight(a, fightEnter, func(w *W) { w.U8(0) })  // hero
	s.fight(c, fightEnter, func(w *W) { w.U8(1) })  // hero
	s.fight(b, fightEnter, func(w *W) { w.U8(10) }) // nobody
	if b.fighting {
		t.Fatal("there is no eleventh fighter")
	}
	took(d, SFight)
	took(a, SFight)
	s.fight(b, fightEnter, func(w *W) { w.U8(6) }) // villain
	if len(ofKind(took(a, SFight), fightWho)) != 1 || len(took(d, SFight)) != 0 {
		t.Fatal("the newcomer was announced to the wrong riders")
	}
	s.stand(a, 0, 100)
	s.stand(b, 1000, 100)
	s.stand(c, 500, 100)
	s.tick()
	if n := len(ofKind(a.sess.ch.unrel, fightPoses)); n != 1 {
		t.Fatal("poses", n)
	}
	for _, p := range []*Player{a, b, c, d} {
		took(p, SFight)
		p.sess.ch.unrel = nil
	}

	// Hits: enemies only, near enough, never more than the biggest power, only finite numbers.
	s.hit(a, c, 20)
	s.hit(a, d, 20)
	s.hit(a, b, float32(math.NaN()))
	s.hit(a, b, -5)
	if len(took(c, SFight))+len(took(d, SFight))+len(took(b, SFight)) != 0 {
		t.Fatal("a hit that should not count was delivered")
	}
	s.hit(a, b, 9999)
	m := ofKind(took(b, SFight), fightHits)
	if len(m) != 1 {
		t.Fatal("a fair hit was lost")
	}
	if r := (&R{b: m[0], p: 4}); r.F32() != fightMostHit {
		t.Fatal("damage was not limited")
	}
	s.stand(b, 20000, 100)
	s.hit(a, b, 20)
	if len(took(b, SFight)) != 0 {
		t.Fatal("hit from 200 metres")
	}
	s.stand(b, 1000, 100)
	s.now = s.now.Add(2 * time.Second)
	for i := 0; i < 500; i++ {
		s.hit(a, b, 20)
	}
	if n := len(took(b, SFight)); n > 60 {
		t.Fatal("hits in one moment:", n)
	}

	// Falling counts once, until they stand again.
	by := func(p *Player) func(*W) { return func(w *W) { w.U16(p.id) } }
	s.fight(b, fightDown, by(a))
	s.fight(b, fightDown, by(a))
	if a.room.score != [2]int{1, 0} {
		t.Fatal("score", a.room.score)
	}
	for i := 0; i < fightWin+3; i++ {
		s.stand(a, 0, 100)
		s.fight(a, fightDown, by(b))
	}
	if a.room.score != [2]int{1, fightWin} {
		t.Fatal("the match should stop at the winning score", a.room.score)
	}
	s.fightTick(a.room, s.now.Add(fightRest+time.Second))
	if a.room.score != [2]int{} {
		t.Fatal("no new match")
	}

	// Leaving, by any road, ends it.
	took(c, SFight)
	s.room(b, roomLeave, nil)
	if b.fighting || len(ofKind(took(c, SFight), fightWho)) != 1 {
		t.Fatal("still fighting after leaving")
	}
	s.host(a, "Arena", "", 8) // back to free roam
	if a.fighting || c.fighting {
		t.Fatal("still fighting on a free roam server")
	}
}
