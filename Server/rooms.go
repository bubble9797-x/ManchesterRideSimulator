package main

import (
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"fmt"
	"sort"
	"strings"
	"time"
)

// Player servers: a rider hosts their own server from the game and it appears in everyone's server list.
// It lives inside this program, so nobody needs a tunnel, an open port or another app. Riders in one
// server see, hear and chat only with each other; friends, private messages and accounts stay shared.
// Nothing is written to disk: a player server closes when it has been empty for a while.
//
// Each other game type also has one place of the server's own, so it can be played without anyone hosting. Those
// have no host or password, never close and do not use up a player server's place.

const (
	RoomBuild    = 17 // first game build that understands these messages
	roomNameMax  = 32
	roomPassMax  = 32
	roomRiders   = 64
	roomPerPage  = 14
	roomIdleTime = 5 * time.Minute

	// client -> server, after CRoom
	roomList  = 0 // -
	roomHost  = 1 // str name  str password  u16 max   u8 mode   (makes yours, or changes it)
	roomJoin  = 2 // u32 id  str password
	roomLeave = 3 // -
	roomKick  = 4 // str rider
	roomEnv   = 5 // i8 weather  f32 hours  (-1 keeps)
	roomClose = 6 // -

	// server -> client, after SRoom
	roomPage   = 0 // u8 flags(1 first, 2 last) u8 n  n x (u32 id  str name  str host  u16 riders  u16 max  u8 mode  u8 flags(1 password, 2 yours, 4 the server's own))
	roomHere   = 1 // u32 id (0 = the main server)  str name  u8 yours  u16 max  u8 mode
	roomAnswer = 2 // u8 ok  str text
)

type Room struct {
	id      uint32
	name    string
	host    string // account key
	hostTag string // account name
	salt    [16]byte
	pass    [32]byte
	locked  bool
	max     int
	mode    uint8 // 0 free roam, 1 Heroes & Villains, 2 Drive By
	own     bool  // the server's, not a rider's
	weather int
	hours   float32
	banned  map[string]bool
	empty   time.Time // when the last rider left
	score   [2]int    // heroes, villains
	wonAt   time.Time
	done    bool  // Drive By: somebody has won
	place   uint8 // Drive By: where it is ridden
}

// openOwnRooms makes the server's own places for the other game types.
func (s *Server) openOwnRooms() {
	if !s.cfg.Bool("game-modes") {
		return
	}
	s.addRoom(&Room{name: "Heroes & Villains", mode: 1, own: true})
	s.addRoom(&Room{name: "Drive By", mode: 2, own: true})
}

func (s *Server) addRoom(r *Room) {
	for s.nextRoom++; s.nextRoom == 0 || s.rooms[s.nextRoom] != nil; s.nextRoom++ {
	}
	if s.rooms == nil {
		s.rooms = map[uint32]*Room{}
	}
	r.id, r.weather, r.hours, r.banned = s.nextRoom, -1, -1, map[string]bool{}
	if r.own {
		r.hostTag, r.max = s.cfg.Str("server-name"), roomRiders
	}
	s.rooms[r.id] = r
}

func modeName(mode uint8) string {
	return [...]string{"free roam", "Heroes & Villains", "Drive By"}[min(mode, 2)]
}

// emptied is called when the last rider has gone: whoever comes next starts a new match.
func (r *Room) emptied(now time.Time) {
	r.empty = now
	r.score, r.wonAt = [2]int{}, time.Time{}
}

func (s *Server) hostedRooms() int {
	n := 0
	for _, r := range s.rooms {
		if !r.own {
			n++
		}
	}
	return n
}

// knows is false for a game too old to play what is played there.
func (p *Player) knows(r *Room) bool { return !r.driveBy() || p.sess.build >= DriveBuild }

func (r *Room) lock(password string) {
	r.locked = password != ""
	rand.Read(r.salt[:])
	r.pass = sha256.Sum256(append(r.salt[:], password...))
}

func (r *Room) opens(password string) bool {
	sum := sha256.Sum256(append(append([]byte{}, r.salt[:]...), password...))
	return !r.locked || subtle.ConstantTimeCompare(sum[:], r.pass[:]) == 1
}

func (r *Room) hostedBy(p *Player) bool {
	return r != nil && p != nil && !r.own && r.host == key(p.name)
}

func (s *Server) roomCount(r *Room) int {
	n := 0
	for _, p := range s.players {
		if p.room == r {
			n++
		}
	}
	return n
}

func (s *Server) roomOf(host string) *Room {
	for _, r := range s.rooms {
		if r.host == host {
			return r
		}
	}
	return nil
}

func (s *Server) broadcastRoom(room *Room, msg []byte, except *Player) {
	for _, o := range s.players {
		if o != except && o.room == room {
			o.sess.ch.Reliable(msg)
		}
	}
}

func (s *Server) roomReply(p *Player, ok bool, text string) {
	w := &W{}
	w.U8(SRoom)
	w.U8(roomAnswer)
	w.U8(b2u(ok))
	w.Str(text)
	p.sess.ch.Reliable(w.b)
}

func (s *Server) tellRoom(p *Player) {
	if p.sess.build < RoomBuild {
		return
	}
	w := &W{}
	w.U8(SRoom)
	w.U8(roomHere)
	if p.room == nil {
		w.U32(0)
		w.Str(s.cfg.Str("server-name"))
		w.U8(0)
		w.U16(uint16(s.riderLimit()))
		w.U8(0)
	} else {
		w.U32(p.room.id)
		w.Str(p.room.name)
		w.U8(b2u(p.room.hostedBy(p)))
		w.U16(uint16(p.room.max))
		w.U8(p.room.mode)
	}
	p.sess.ch.Reliable(w.b)
}

func (s *Server) sendRooms(p *Player) {
	list := make([]*Room, 0, len(s.rooms))
	for _, r := range s.rooms {
		if p.knows(r) {
			list = append(list, r)
		}
	}
	sort.Slice(list, func(i, j int) bool {
		if list[i].own != list[j].own {
			return list[i].own
		}
		if a, b := s.roomCount(list[i]), s.roomCount(list[j]); a != b {
			return a > b
		}
		return list[i].id < list[j].id
	})
	for first := 0; ; first += roomPerPage {
		n := min(roomPerPage, len(list)-first)
		last := first+n >= len(list)
		w := &W{}
		w.U8(SRoom)
		w.U8(roomPage)
		w.U8(b2u(first == 0) | b2u(last)<<1)
		w.U8(uint8(n))
		for _, r := range list[first : first+n] {
			w.U32(r.id)
			w.Str(r.name)
			w.Str(r.hostTag)
			w.U16(uint16(s.roomCount(r)))
			w.U16(uint16(r.max))
			w.U8(r.mode)
			w.U8(b2u(r.locked) | b2u(r.hostedBy(p))<<1 | b2u(r.own)<<2)
		}
		p.sess.ch.Reliable(w.b)
		if last {
			return
		}
	}
}

func (s *Server) roomEnvMsg(r *Room) []byte {
	if r == nil {
		return s.envMsg()
	}
	// Whatever the host has not chosen follows the main server.
	weather, hours := r.weather, r.hours
	if weather < 0 {
		weather = s.weather
	}
	if hours < 0 {
		hours = s.hours
	}
	w := &W{}
	w.U8(SEnv)
	w.U8(uint8(int8(weather)))
	w.F32(hours)
	return w.b
}

func (s *Server) broadcastEnv() {
	for _, o := range s.players {
		o.sess.ch.Reliable(s.roomEnvMsg(o.room))
	}
}

// moveTo takes a rider out of one server and into another. nil is the main server.
func (s *Server) moveTo(p *Player, to *Room, how string) {
	from := p.room
	if from == to {
		return
	}
	s.setStunt(p, 0, time.Now())
	s.stopFighting(p)
	gone := func(id uint16) []byte {
		w := &W{}
		w.U8(SPlayerLeave)
		w.U16(id)
		return w.b
	}
	for _, o := range s.players {
		if o != p && o.room == from {
			o.sess.ch.Reliable(gone(p.id))
			p.sess.ch.Reliable(gone(o.id))
		}
	}
	p.room = to
	s.tellRoom(p) // before the new roster, so the game starts a fresh list
	for _, o := range s.players {
		if o != p && o.room == to {
			p.sess.ch.Reliable(s.playerMsg(o))
			o.sess.ch.Reliable(s.playerMsg(p))
		}
	}
	p.dirty = p.hasPos
	for _, o := range s.players {
		if o.room == to && o.hasPos {
			o.dirty = true // everyone's place, even if they are standing still
		}
	}
	p.sess.ch.Reliable(s.roomEnvMsg(to))
	s.showFights(p)
	s.startDrive(p, time.Now())
	if from.driveBy() {
		s.sendDriveTable(from, false)
	}
	s.broadcastRoom(from, chatMsg(ChatSystem, "", p.name+how), nil)
	s.broadcastRoom(to, chatMsg(ChatSystem, "", p.name+" joined"), nil)
	if from != nil && s.roomCount(from) == 0 {
		from.emptied(time.Now())
	}
}

func (s *Server) closeRoom(r *Room, why string) {
	delete(s.rooms, r.id)
	for _, p := range s.players {
		if p.room == r {
			s.moveTo(p, nil, " left")
			s.roomReply(p, true, why)
		}
	}
	Info("Player server closed: %s (%s)", r.name, r.hostTag)
}

func (s *Server) roomTick(now time.Time) {
	for _, r := range s.rooms {
		switch r.mode {
		case 1:
			s.fightTick(r, now)
		case 2:
			s.driveTick(r, now)
		}
		if !r.own && s.roomCount(r) == 0 && now.Sub(r.empty) > roomIdleTime {
			s.closeRoom(r, "")
		}
	}
}

// roomAllow slows down password guessing and flooding: ten requests that change something in 30 seconds.
func (p *Player) roomAllow(now time.Time) bool {
	keep := p.roomLog[:0]
	for _, t := range p.roomLog {
		if now.Sub(t) < 30*time.Second {
			keep = append(keep, t)
		}
	}
	p.roomLog = keep
	if len(p.roomLog) >= 10 {
		return false
	}
	p.roomLog = append(p.roomLog, now)
	return true
}

func (s *Server) handleRoom(p *Player, r *R, now time.Time) {
	if p.sess.build < RoomBuild {
		return
	}
	act := r.U8()
	if r.Bad {
		return
	}
	if act == roomList {
		if now.Sub(p.roomSeen) > 500*time.Millisecond {
			p.roomSeen = now
			s.sendRooms(p)
		}
		return
	}
	if !p.roomAllow(now) {
		s.roomReply(p, false, "Slow down. Try again in half a minute.")
		return
	}
	switch act {
	case roomHost:
		name, pass, limit, mode := cleanLabel(r.Str()), r.Str(), int(r.U16()), r.U8()
		if r.Bad || mode > 2 || mode == 2 && p.sess.build < DriveBuild {
			return
		}
		if !s.cfg.Bool("player-servers") {
			s.roomReply(p, false, "This server isn't taking player servers.")
			return
		}
		if n := len([]rune(name)); n < 3 || n > roomNameMax {
			s.roomReply(p, false, fmt.Sprintf("Server names are 3 to %d characters.", roomNameMax))
			return
		}
		if len([]rune(pass)) > roomPassMax {
			s.roomReply(p, false, fmt.Sprintf("Passwords can have up to %d characters.", roomPassMax))
			return
		}
		limit = max(2, min(limit, roomRiders))
		mine := s.roomOf(key(p.name))
		for _, o := range s.rooms {
			if o != mine && strings.EqualFold(o.name, name) {
				s.roomReply(p, false, "Another server already has that name.")
				return
			}
		}
		if mine == nil {
			if most := s.cfg.Int("player-servers-max"); s.hostedRooms() >= most {
				s.roomReply(p, false, "Every place for a player server is taken. Try again later.")
				return
			}
			mine = &Room{host: key(p.name), hostTag: p.name}
			s.addRoom(mine)
			Info("Player server opened: %s (%s, up to %d riders)", name, p.name, limit)
		}
		changed := mine.mode != mode
		if changed {
			for _, o := range s.players {
				if o.room == mine {
					s.stopFighting(o)
				}
			}
			mine.score, mine.done, mine.place = [2]int{}, false, 0
		}
		mine.name, mine.max, mine.mode = name, limit, mode
		mine.lock(pass)
		if p.room != mine {
			s.moveTo(p, mine, " left")
		}
		for _, o := range s.players {
			if o.room == mine && !o.knows(mine) {
				s.moveTo(o, nil, " left")
				s.roomReply(o, false, "The host started Drive By. Update the game to play it.")
			}
		}
		for _, o := range s.players {
			if o.room == mine {
				s.tellRoom(o)
			}
		}
		if changed {
			for _, o := range s.players {
				if o.room == mine {
					s.startDrive(o, now)
				}
			}
		}
		s.roomReply(p, true, "Your server is open. Anyone can find it in the server list.")
	case roomJoin:
		id, pass := r.U32(), r.Str()
		if r.Bad {
			return
		}
		to := s.rooms[id]
		switch {
		case to == nil:
			s.roomReply(p, false, "That server has closed.")
		case !p.knows(to):
			s.roomReply(p, false, "Update the game to play Drive By.")
		case to == p.room:
			s.roomReply(p, true, "You are already there.")
		case to.banned[key(p.name)] && !p.op, s.social != nil && s.social.blocked(key(p.name), to.host):
			s.roomReply(p, false, "You can't join that server.")
		case !to.opens(pass) && !to.hostedBy(p):
			if pass == "" {
				s.roomReply(p, false, "That server needs a password.")
			} else {
				s.roomReply(p, false, "Wrong password.")
			}
		case s.roomCount(to) >= to.max && !to.hostedBy(p) && !p.op:
			s.roomReply(p, false, "That server is full.")
		default:
			s.moveTo(p, to, " left")
			s.roomReply(p, true, "Joined "+to.name+".")
		}
	case roomLeave:
		if p.room != nil {
			s.moveTo(p, nil, " left")
			s.roomReply(p, true, "Back on the main server.")
		}
	case roomKick:
		name := r.Str()
		if !r.Bad {
			s.kickFromRoom(p, name)
		}
	case roomEnv:
		weather, hours := int(int8(r.U8())), r.F32()
		if !r.Bad && p.room.hostedBy(p) {
			s.setRoomSky(p.room, weather, hours)
		}
	case roomClose:
		if mine := s.roomOf(key(p.name)); mine != nil {
			s.closeRoom(mine, "The server has closed. You are back on the main one.")
		}
	}
}

func (s *Server) kickFromRoom(p *Player, name string) {
	if !p.room.hostedBy(p) {
		s.roomReply(p, false, "Only the host can remove riders.")
		return
	}
	for _, o := range s.players {
		if o.room != p.room || !strings.EqualFold(o.name, name) {
			continue
		}
		if o == p {
			break
		}
		p.room.banned[key(o.name)] = true
		room := p.room.name
		s.moveTo(o, nil, " was removed")
		s.roomReply(o, false, "The host removed you from "+room+".")
		s.roomReply(p, true, o.name+" was removed and can't come back.")
		return
	}
	s.roomReply(p, false, name+" is not on your server.")
}

func (s *Server) setRoomSky(r *Room, weather int, hours float32) {
	if weather >= 0 && weather <= 5 {
		r.weather = weather
	}
	if hours >= 0 && hours < 24 { // false for NaN
		r.hours = hours
	}
	s.broadcastRoom(r, s.roomEnvMsg(r), nil)
}

// roomCommand lets a host who is not an operator use /kick on their own server.
func (s *Server) roomCommand(p *Player, cmd string, args []string, rest func(int) string) bool {
	if !p.room.hostedBy(p) || cmd != "kick" || len(args) == 0 {
		return false
	}
	s.kickFromRoom(p, args[0])
	return true
}
