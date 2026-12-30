package main

import (
	"encoding/binary"
	"math"
	"time"
)

// Drive By between riders: a game type of its own, on the server's Drive By place or on a player server opened as one.
// Everyone stays on their bike and plays for themselves. The game says where it aimed and whom that reached; this
// decides whether the gun could have done it, takes it off the other rider's shield and keeps the score. The main
// server and free roam servers never accept a shot. The solo mode in the game does not use any of this.

const (
	DriveBuild  = 18 // first game build with it
	driveWin    = 10
	drivePlaces = 4 // meeting points, same list as Core/MRDriveOnline.cpp
	driveRest   = 9 * time.Second
	driveDown   = 5 * time.Second // from falling to riding again
	driveSafe   = 3 * time.Second // after arriving or getting up; ends with your own first shot
	driveQuiet  = 6 * time.Second // without being hit before the shield refills
	driveRefill = 8.              // charge and shield are out of 100
	driveCharge = 16.             // per second
	driveMost   = 45.             // most one hit can take
	driveLate   = 250 * time.Millisecond

	// client -> server, after CFight
	driveShot = 16 // u8 gun  u8 parts  u16 yaw  i16 pitch(1/300 deg)  u8 n  n x u16 rider

	// server -> client, after SFight
	driveShots  = 16 // u16 rider  then as sent, with only the hits that counted
	driveShield = 17 // u16 rider  u8 shield  u8 slowed (tenths of a second)  u16 by
	driveFell   = 18 // u16 rider  u16 by
	driveTable  = 19 // u8 flags(1 a new match, 2 it is over)  u8 place  u8 n  n x (u16 rider  u8 beaten  u8 falls)
)

type driveGun struct {
	damage, wait, cost, cone, reach float64 // damage to a shield; cone is a half angle in degrees, reach is metres
	targets                         int
	chain, slow                     float64
}

// The guns of Sim/DriveBy.h. TestDriveGunsMatchTheGame compares the two.
var driveGuns = [...]driveGun{
	{9, .22, 5, 2.2, 70, 1, 0, 0},
	{22, .70, 14, 13, 26, 6, 0, 0},
	{36, 1.1, 20, 1, 140, 1, 0, 0},
	{12, .55, 13, 3, 45, 4, 14, 0},
	{8, .40, 9, 5, 45, 3, 0, 3.5},
	{40, 2.6, 45, 180, 24, 12, 0, 0},
}

// fitted is MRDrive::Fit: every part gives something and costs something.
func (g driveGun) fitted(code uint8) driveGun {
	switch code & 3 {
	case 1:
		g.reach *= 1.3
		g.cone *= .8
	case 2:
		g.cone *= 1.45
		g.reach *= .78
	case 3:
		g.damage *= 1.4
		g.wait *= 1.3
	}
	switch code >> 2 & 3 {
	case 1:
		g.cost *= .7
		g.damage *= .88
	case 2:
		g.damage *= 1.3
		g.cost *= 1.4
	case 3:
		g.wait *= .72
		g.cost *= 1.2
	}
	switch code >> 4 & 3 {
	case 1:
		g.targets++
		g.damage *= .85
	case 2:
		g.damage *= 1.15
		g.reach *= 1.1
		g.cone *= .7
	case 3:
		g.slow += 2
		g.wait *= 1.15
	}
	g.cost = min(g.cost, 100)
	g.damage = min(g.damage, driveMost)
	return g
}

type driveState struct {
	shield, charge float64
	chargedAt      time.Time
	ready          time.Time // when the gun has cooled down
	hitAt, fillAt  time.Time
	safeUntil      time.Time
	down           bool
	upAt           time.Time
	beaten, falls  uint8
}

func (d *driveState) reset(now time.Time) {
	beaten, falls := d.beaten, d.falls
	*d = driveState{shield: 100, charge: 100, chargedAt: now, safeUntil: now.Add(driveSafe), beaten: beaten, falls: falls}
}

func (r *Room) driveBy() bool { return r != nil && r.mode == 2 }

func driveShieldMsg(p *Player, slow float64, by uint16) []byte {
	w := fightMsg(driveShield)
	w.U16(p.id)
	w.U8(uint8(math.Ceil(p.drive.shield)))
	w.U8(uint8(min(255, slow*10)))
	w.U16(by)
	return w.b
}

func (s *Server) sendDriveTable(r *Room, fresh bool) {
	w := fightMsg(driveTable)
	w.U8(b2u(fresh) | b2u(r.done)<<1)
	w.U8(r.place)
	w.U8(0)
	n := 0
	for _, p := range s.players {
		if p.room == r && n < 255 {
			w.U16(p.id)
			w.U8(p.drive.beaten)
			w.U8(p.drive.falls)
			n++
		}
	}
	w.b[4] = uint8(n)
	s.broadcastRoom(r, w.b, nil)
}

// startDrive puts a rider who has just arrived into the match.
func (s *Server) startDrive(p *Player, now time.Time) {
	p.drive = driveState{}
	if !p.room.driveBy() {
		return
	}
	p.drive.reset(now)
	for _, o := range s.players {
		if o != p && o.room == p.room {
			p.sess.ch.Reliable(driveShieldMsg(o, 0, 0))
		}
	}
	s.broadcastRoom(p.room, driveShieldMsg(p, 0, 0), nil)
	s.sendDriveTable(p.room, false)
}

func (s *Server) driveTick(r *Room, now time.Time) {
	fresh := r.done && now.Sub(r.wonAt) > driveRest
	if fresh {
		r.done = false
		r.place = (r.place + 1) % drivePlaces
	}
	for _, p := range s.players {
		if p.room != r {
			continue
		}
		d := &p.drive
		switch {
		case fresh:
			*d = driveState{}
			d.reset(now)
		case d.down && now.After(d.upAt):
			d.reset(now)
		case !d.down && d.shield < 100 && now.Sub(d.hitAt) > driveQuiet && now.Sub(d.fillAt) >= time.Second:
			d.shield, d.fillAt = min(100, d.shield+driveRefill), now
		default:
			continue
		}
		s.broadcastRoom(r, driveShieldMsg(p, 0, 0), nil)
	}
	if fresh {
		s.sendDriveTable(r, true)
	}
}

// reaches says whether a gun held by p and pointed along aim could touch o. Both places are a moment old and the
// camera sits behind the bike, so a rider counts as eight metres wide. Walls are only known to the game.
func (p *Player) reaches(o *Player, aim [3]float64, g driveGun) bool {
	x, y, z, d2 := p.deltaTo(o)
	d := math.Sqrt(d2) / 100
	if !(d <= g.reach+15) { // also false for NaN
		return false
	}
	if g.cone >= 90 || d < 1 {
		return true
	}
	cos := (x*aim[0] + y*aim[1] + z*aim[2]) / (d * 100)
	off := math.Acos(max(-1, min(1, cos))) * 180 / math.Pi
	return off <= g.cone+5+math.Atan2(8, d)*180/math.Pi
}

func (s *Server) handleDrive(p *Player, r *R, now time.Time) {
	if r.U8() != driveShot {
		return
	}
	head := r.Raw(6)
	n := int(r.U8())
	if r.Bad || int(head[0]) >= len(driveGuns) || head[1] > 63 {
		return
	}
	g, d := driveGuns[head[0]].fitted(head[1]), &p.drive
	if n > g.targets || !p.hasPos || d.down {
		return
	}
	ids := make([]uint16, n)
	for i := range ids {
		ids[i] = r.U16()
	}
	if r.Bad {
		return
	}
	// The gun has to be cool and charged. A little slack covers messages that arrive in a bunch.
	d.charge = min(100, d.charge+now.Sub(d.chargedAt).Seconds()*driveCharge)
	d.chargedAt = now
	if d.ready.After(now.Add(driveLate)) || d.charge < g.cost-8 {
		return
	}
	d.charge -= g.cost
	if d.ready.Before(now) {
		d.ready = now
	}
	d.ready = d.ready.Add(time.Duration(g.wait * float64(time.Second)))
	d.safeUntil = time.Time{}

	yaw := float64(binary.LittleEndian.Uint16(head[2:])) * 2 * math.Pi / 65536
	pitch := float64(int16(binary.LittleEndian.Uint16(head[4:]))) / 300 * math.Pi / 180
	aim := [3]float64{math.Cos(yaw) * math.Cos(pitch), math.Sin(yaw) * math.Cos(pitch), math.Sin(pitch)}
	var hit []*Player
	for _, id := range ids {
		o := s.players[id]
		if o == nil || o == p || o.room != p.room || !o.hasPos || o.drive.down || now.Before(o.drive.safeUntil) || p.room.done {
			continue
		}
		again := false
		for _, h := range hit {
			again = again || h == o
		}
		if again {
			continue
		}
		ok := p.reaches(o, aim, g)
		if g.chain > 0 && len(hit) > 0 { // it jumps from the last one instead
			_, _, _, far := hit[len(hit)-1].deltaTo(o)
			ok = math.Sqrt(far)/100 <= g.chain+12
		}
		if ok {
			hit = append(hit, o)
		}
	}
	w := fightMsg(driveShots)
	w.U16(p.id)
	w.Bytes(head)
	w.U8(uint8(len(hit)))
	for _, o := range hit {
		w.U16(o.id)
	}
	s.broadcastRoom(p.room, w.b, nil) // the shooter too: it says which hits counted
	for _, o := range hit {
		s.driveHurt(p, o, g, now)
	}
}

func (s *Server) driveHurt(p, o *Player, g driveGun, now time.Time) {
	room := p.room
	if room.done {
		return // the shot that won it reached someone else first
	}
	o.drive.shield, o.drive.hitAt = max(0, o.drive.shield-g.damage), now
	s.broadcastRoom(room, driveShieldMsg(o, g.slow, p.id), nil)
	if o.drive.shield > 0 {
		return
	}
	o.drive.down, o.drive.upAt = true, now.Add(driveDown)
	o.drive.falls = uint8(min(255, int(o.drive.falls)+1))
	p.drive.beaten++
	w := fightMsg(driveFell)
	w.U16(o.id)
	w.U16(p.id)
	s.broadcastRoom(room, w.b, nil)
	if p.drive.beaten >= driveWin {
		room.done, room.wonAt = true, now
	}
	s.sendDriveTable(room, false)
}
