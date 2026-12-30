package main

import (
	"math"
	"sort"
	"strings"
	"time"
)

// Friends, blocks and ride-outs.
//
// Everything is decided here, from the logged-in account of the connection: the game only asks. People are identified by
// account (names are unique, ignore case and never change). friends.json sits beside accounts.json and holds account
// names only: no passwords, tokens, addresses or positions. Older servers ignore the file, so rolling back is safe.
//
// Presence goes to accepted friends only. A blocked rider learns nothing beyond "can't take requests right now", the same
// answer a full inbox gives. A ride-out carries the meeting point its host picked, never anyone's live position.

const (
	SocialBuild = 15 // first game build that understands these messages

	maxFriends      = 200
	maxPending      = 50 // waiting requests, each way
	maxBlocks       = 200
	maxRideOut      = 32
	declineCooldown = 24 * time.Hour
	inviteLife      = 10 * time.Minute
	rideGrace       = 3 * time.Minute // to come back after a dropped connection
	quietReturn     = 2 * time.Minute // no "is online" notice after a short drop
)

// client -> server: CSocial u8 action, then
const (
	actAdd      = 1  // str name
	actAccept   = 2  // str name
	actDecline  = 3  // str name
	actCancel   = 4  // str name
	actRemove   = 5  // str name
	actBlock    = 6  // str name
	actUnblock  = 7  // str name
	actMeet     = 8  // f64 x, f64 y, str label: start a ride-out, or move your own meeting point
	actInvite   = 9  // str name ("*" = every friend who is online)
	actAnswer   = 10 // u32 ride-out, u8 accept
	actLeave    = 11 // the host leaving ends it
	actUninvite = 12 // str name: the host removes a rider or takes an invite back
)

// server -> client: SSocial u8 kind, then
const (
	socList   = 0 // u8 flags (1 first page, 2 last page)  u8 n  n x (str name, u8 relation, u8 online)
	socSet    = 1 // str name, u8 relation, u8 online
	socResult = 2 // u8 ok, str text: the answer to what you just did
	socNotice = 3 // u8 what, str name
	socRide   = 4 // u32 id (0 = none)  str host  f64 x  f64 y  str label  u8 n  n x (str name, u8 state)
	socInvite = 5 // u32 id  str host  f64 x  f64 y  str label
	socGone   = 6 // u32 id: that invitation is over
)

const (
	relNone     = 0
	relFriend   = 1
	relIncoming = 2
	relOutgoing = 3
	relBlocked  = 4
)

const (
	noteRequest  = 1
	noteAccepted = 2
	noteOnline   = 3
)

type Friendship struct {
	A     string    `json:"a"`
	B     string    `json:"b"`
	Since time.Time `json:"since"`
}

// Directed is one rider's action towards another: a request, a declined request or a block.
type Directed struct {
	From string    `json:"from"`
	To   string    `json:"to"`
	At   time.Time `json:"at"`
}

type socialFile struct {
	Version  int          `json:"version"`
	Friends  []Friendship `json:"friends"`
	Requests []Directed   `json:"requests"`
	Declined []Directed   `json:"declined"`
	Blocks   []Directed   `json:"blocks"`
}

type links map[string]map[string]time.Time

func (l links) has(a, b string) bool { _, ok := l[a][b]; return ok }
func (l links) add(a, b string, t time.Time) {
	if l[a] == nil {
		l[a] = map[string]time.Time{}
	}
	l[a][b] = t
}
func (l links) del(a, b string) {
	delete(l[a], b)
	if len(l[a]) == 0 {
		delete(l, a)
	}
}

type RideOut struct {
	id      uint32
	host    string
	x, y    float64
	label   string
	members map[string]time.Time // value: when they dropped off the server, zero while online
	invited map[string]time.Time // value: when the invitation runs out
}

// Social holds account keys (lower-case names) throughout.
type Social struct {
	path     string
	friends  links // both ways
	sent     links // from -> to
	inbox    links // to -> from
	declined links // from -> to
	blocks   links // who -> whom
	rides    map[uint32]*RideOut
	nextRide uint32
	acts     map[string][]time.Time // recent actions by account, so reconnecting does not reset the limit
	asked    map[string]time.Time   // "from>to": last request or invitation, against repeat pop-ups
	leftAt   map[string]time.Time
	swept    time.Time
}

func newSocial(path string) *Social {
	return &Social{path: path, friends: links{}, sent: links{}, inbox: links{}, declined: links{}, blocks: links{},
		rides: map[uint32]*RideOut{}, acts: map[string][]time.Time{}, asked: map[string]time.Time{}, leftAt: map[string]time.Time{}}
}

func loadSocial(path string) (*Social, error) {
	so := newSocial(path)
	var f socialFile
	if err := loadJSON(path, &f); err != nil {
		return nil, err
	}
	for _, v := range f.Blocks {
		if a, b := key(v.From), key(v.To); a != b {
			so.blocks.add(a, b, v.At)
		}
	}
	for _, v := range f.Friends {
		if a, b := key(v.A), key(v.B); a != b && !so.blocked(a, b) {
			so.friends.add(a, b, v.Since)
			so.friends.add(b, a, v.Since)
		}
	}
	for _, v := range f.Requests {
		if a, b := key(v.From), key(v.To); a != b && !so.blocked(a, b) && !so.friends.has(a, b) && !so.sent.has(b, a) {
			so.sent.add(a, b, v.At)
			so.inbox.add(b, a, v.At)
		}
	}
	for _, v := range f.Declined {
		so.declined.add(key(v.From), key(v.To), v.At)
	}
	return so, nil
}

func (so *Social) blocked(a, b string) bool { return so.blocks.has(a, b) || so.blocks.has(b, a) }

func (so *Social) save() {
	flat := func(l links) []Directed {
		out := []Directed{}
		for a, m := range l {
			for b, t := range m {
				out = append(out, Directed{a, b, t})
			}
		}
		sort.Slice(out, func(i, j int) bool {
			return out[i].From < out[j].From || (out[i].From == out[j].From && out[i].To < out[j].To)
		})
		return out
	}
	f := socialFile{Version: 1, Friends: []Friendship{}, Requests: flat(so.sent), Declined: flat(so.declined), Blocks: flat(so.blocks)}
	for _, d := range flat(so.friends) {
		if d.From < d.To {
			f.Friends = append(f.Friends, Friendship{d.From, d.To, d.At})
		}
	}
	if err := saveJSON(so.path, f); err != nil {
		Error("Could not save friends.json: %v", err)
	}
}

func (so *Social) dropRequest(from, to string) bool {
	had := so.sent.has(from, to)
	so.sent.del(from, to)
	so.inbox.del(to, from)
	return had
}

// relation is what `me` may know about `other`. A block by the other side is never revealed.
func (so *Social) relation(me, other string) uint8 {
	switch {
	case so.blocks.has(me, other):
		return relBlocked
	case so.friends.has(me, other):
		return relFriend
	case so.inbox.has(me, other):
		return relIncoming
	case so.sent.has(me, other):
		return relOutgoing
	}
	return relNone
}

func (so *Social) allow(who string, now time.Time) bool {
	keep := so.acts[who][:0]
	minute := 0
	for _, t := range so.acts[who] {
		if now.Sub(t) < time.Hour {
			keep = append(keep, t)
			if now.Sub(t) < time.Minute {
				minute++
			}
		}
	}
	so.acts[who] = keep
	if minute >= 20 || len(keep) >= 240 {
		return false
	}
	so.acts[who] = append(keep, now)
	return true
}

// ---------------------------------------------------------------------------
// Sending
// ---------------------------------------------------------------------------

func (s *Server) online(k string) *Player {
	for _, p := range s.players {
		if key(p.name) == k {
			return p
		}
	}
	return nil
}

func (s *Server) nameOf(k string) string {
	if a := s.store.Accounts[k]; a != nil {
		return a.Name
	}
	return k
}

func social(p *Player) bool { return p != nil && p.sess.build >= SocialBuild }

func (s *Server) sendSocial(p *Player, kind uint8, fill func(*W)) {
	if !social(p) {
		return // older games never see these messages
	}
	w := &W{}
	w.U8(SSocial)
	w.U8(kind)
	fill(w)
	p.sess.ch.Reliable(w.b)
}

func (s *Server) answer(p *Player, ok bool, text string) {
	s.sendSocial(p, socResult, func(w *W) { w.U8(b2u(ok)); w.Str(text) })
}

func (s *Server) notice(to string, what uint8, about string) {
	s.sendSocial(s.online(to), socNotice, func(w *W) { w.U8(what); w.Str(s.nameOf(about)) })
}

// tellRelation sends `to` its current relation with `about`.
func (s *Server) tellRelation(to, about string) {
	p := s.online(to)
	if !social(p) {
		return
	}
	rel := s.social.relation(to, about)
	on := rel == relFriend && s.online(about) != nil
	s.sendSocial(p, socSet, func(w *W) { w.Str(s.nameOf(about)); w.U8(rel); w.U8(b2u(on)) })
}

func (s *Server) sendSocialList(p *Player) {
	me := key(p.name)
	names := map[string]bool{}
	for _, l := range []links{s.social.friends, s.social.inbox, s.social.sent, s.social.blocks} {
		for k := range l[me] {
			if s.store.Accounts[k] != nil {
				names[k] = true
			}
		}
	}
	order := make([]string, 0, len(names))
	for k := range names {
		order = append(order, k)
	}
	sort.Strings(order)
	const page = 40 // 40 x 20 bytes fits one packet
	for i := 0; i == 0 || i < len(order); i += page {
		part := order[i:min(i+page, len(order))]
		s.sendSocial(p, socList, func(w *W) {
			w.U8(b2u(i == 0) | b2u(i+page >= len(order))<<1)
			w.U8(uint8(len(part)))
			for _, k := range part {
				rel := s.social.relation(me, k)
				w.Str(s.nameOf(k))
				w.U8(rel)
				w.U8(b2u(rel == relFriend && s.online(k) != nil))
			}
		})
	}
}

// ---------------------------------------------------------------------------
// Coming and going
// ---------------------------------------------------------------------------

func (s *Server) socialJoin(p *Player) {
	if s.social == nil {
		return
	}
	me, now := key(p.name), time.Now()
	if social(p) {
		s.sendSocialList(p)
	}
	quiet := now.Sub(s.social.leftAt[me]) < quietReturn
	delete(s.social.leftAt, me)
	for k := range s.social.friends[me] {
		s.tellRelation(k, me)
		if !quiet {
			s.notice(k, noteOnline, me)
		}
	}
	for _, r := range s.social.rides {
		if _, in := r.members[me]; in {
			r.members[me] = time.Time{}
			s.sendRide(r)
		} else if r.invited[me].After(now) {
			s.sendInvite(r, me)
		}
	}
}

func (s *Server) socialLeave(p *Player) {
	if s.social == nil {
		return
	}
	me, now := key(p.name), time.Now()
	s.social.leftAt[me] = now
	for k := range s.social.friends[me] {
		s.tellRelation(k, me)
	}
	for _, r := range s.social.rides {
		if _, in := r.members[me]; in {
			r.members[me] = now
			s.sendRide(r)
		}
	}
}

// socialTick runs from the main tick and does its work once a second.
func (s *Server) socialTick(now time.Time) {
	so := s.social
	if so == nil || now.Sub(so.swept) < time.Second {
		return
	}
	so.swept = now
	for _, r := range so.rides {
		changed := false
		for k, left := range r.members {
			if !left.IsZero() && now.Sub(left) > rideGrace {
				if k == r.host {
					s.endRide(r)
					break
				}
				delete(r.members, k)
				changed = true
			}
		}
		for k, until := range r.invited {
			if now.After(until) {
				s.dropInvite(r, k)
				changed = true
			}
		}
		if changed && so.rides[r.id] == r {
			s.sendRide(r)
		}
	}
	for k, t := range so.asked {
		if now.Sub(t) > time.Hour {
			delete(so.asked, k)
		}
	}
	for k, t := range so.leftAt {
		if now.Sub(t) > time.Hour {
			delete(so.leftAt, k)
		}
	}
	for k, times := range so.acts {
		if len(times) == 0 || now.Sub(times[len(times)-1]) > time.Hour {
			delete(so.acts, k)
		}
	}
}

// socialForget removes every trace of a deleted account, so a new owner of the name inherits nothing.
func (s *Server) socialForget(k string) {
	so := s.social
	if so == nil {
		return
	}
	for _, r := range so.rides {
		if r.host == k {
			s.endRide(r)
		} else if _, in := r.members[k]; in || !r.invited[k].IsZero() {
			delete(r.members, k)
			delete(r.invited, k)
			s.sendRide(r)
		}
	}
	touched := map[string]bool{}
	for _, l := range []links{so.friends, so.sent, so.inbox, so.declined, so.blocks} {
		for other := range l[k] {
			touched[other] = true
		}
		delete(l, k)
		for a := range l {
			if l.has(a, k) {
				touched[a] = true
				l.del(a, k)
			}
		}
	}
	if len(touched) > 0 {
		so.save()
		for other := range touched {
			s.tellRelation(other, k)
		}
	}
}

// muted is true when `to` has blocked `from`: their chat, private messages and voice are not passed on.
func (s *Server) muted(from, to *Player) bool {
	return s.social != nil && from != nil && len(s.social.blocks) > 0 && s.social.blocks.has(key(to.name), key(from.name))
}

// ---------------------------------------------------------------------------
// Requests from the game
// ---------------------------------------------------------------------------

func cleanLabel(t string) string {
	t = strings.TrimSpace(strings.Map(func(c rune) rune {
		if c < 32 || (c >= 0x7f && c < 0xa0) || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) {
			return -1 // control, invisible and text-direction characters
		}
		return c
	}, t))
	if r := []rune(t); len(r) > 40 {
		t = string(r[:40])
	}
	return t
}

func (s *Server) handleSocial(p *Player, r *R, now time.Time) {
	if s.social == nil || !social(p) {
		return
	}
	so, me := s.social, key(p.name)
	act := r.U8()
	if r.Bad {
		return
	}
	if !so.allow(me, now) {
		s.answer(p, false, "You're doing that too fast. Wait a minute.")
		return
	}
	switch act {
	case actMeet:
		x, y, label := r.F64(), r.F64(), cleanLabel(r.Str())
		if r.Bad || math.IsNaN(x) || math.IsNaN(y) || math.Abs(x) > 2e8 || math.Abs(y) > 2e8 {
			return
		}
		s.meet(p, me, x, y, label)
		return
	case actAnswer:
		id, yes := r.U32(), r.U8() != 0
		if !r.Bad {
			s.answerInvite(p, me, id, yes, now)
		}
		return
	case actLeave:
		s.leaveRide(p, me)
		return
	}
	name := strings.TrimSpace(r.Str())
	if r.Bad {
		return
	}
	if act == actInvite && name == "*" {
		s.invite(p, me, "", now)
		return
	}
	if !validName.MatchString(name) {
		s.answer(p, false, "Names are 3 to 16 letters, numbers or _.")
		return
	}
	k := key(name)
	if s.store.Accounts[k] == nil {
		s.answer(p, false, "There is no rider called "+name+".")
		return
	}
	if k == me {
		s.answer(p, false, "That's you.")
		return
	}
	name = s.nameOf(k)

	switch act {
	case actAdd:
		s.addFriend(p, me, k, name, now)
	case actAccept:
		if !so.inbox.has(me, k) {
			s.tellRelation(me, k) // already handled or cancelled: show how things stand
			if !so.friends.has(me, k) {
				s.answer(p, false, name+" has no request waiting.")
			}
			return
		}
		s.befriend(p, me, k, name, now)
	case actDecline:
		if so.dropRequest(k, me) {
			so.declined.add(k, me, now)
			so.save()
			s.tellRelation(k, me) // the request simply disappears for them
		}
		s.tellRelation(me, k)
		s.answer(p, true, "Request declined.")
	case actCancel:
		if so.dropRequest(me, k) {
			so.save()
			s.tellRelation(k, me)
		}
		s.tellRelation(me, k)
		s.answer(p, true, "Request cancelled.")
	case actRemove:
		if so.friends.has(me, k) {
			so.friends.del(me, k)
			so.friends.del(k, me)
			so.save()
			s.uninvite(me, k)
			s.uninvite(k, me)
			s.tellRelation(k, me)
		}
		s.tellRelation(me, k)
		s.answer(p, true, name+" is no longer a friend.")
	case actBlock:
		if !so.blocks.has(me, k) {
			if len(so.blocks[me]) >= maxBlocks {
				s.answer(p, false, "Your block list is full.")
				return
			}
			so.friends.del(me, k)
			so.friends.del(k, me)
			so.dropRequest(me, k)
			so.dropRequest(k, me)
			so.blocks.add(me, k, now)
			so.save()
			s.separate(me, k)
			s.tellRelation(k, me)
		}
		s.tellRelation(me, k)
		s.answer(p, true, name+" is blocked.")
	case actUnblock:
		if so.blocks.has(me, k) {
			so.blocks.del(me, k)
			so.save()
		}
		s.tellRelation(me, k)
		s.answer(p, true, name+" is unblocked. You are not friends until one of you asks again.")
	case actInvite:
		s.invite(p, me, k, now)
	case actUninvite:
		if ride := so.rideOf(me); ride != nil && ride.host == me {
			s.uninvite(me, k)
			s.answer(p, true, name+" is off the ride-out.")
		}
	}
}

func (s *Server) addFriend(p *Player, me, k, name string, now time.Time) {
	so := s.social
	switch {
	case so.blocks.has(me, k):
		s.answer(p, false, "You have blocked "+name+". Unblock them first.")
		return
	case so.friends.has(me, k):
		s.tellRelation(me, k)
		s.answer(p, false, name+" is already your friend.")
		return
	case so.sent.has(me, k):
		s.tellRelation(me, k) // a retry changes nothing and does not notify again
		s.answer(p, true, "Your request to "+name+" is waiting.")
		return
	case so.inbox.has(me, k): // you both asked: that is a yes
		s.befriend(p, me, k, name, now)
		return
	case len(so.friends[me]) >= maxFriends:
		s.answer(p, false, "Your friends list is full.")
		return
	case len(so.sent[me]) >= maxPending:
		s.answer(p, false, "You have too many requests waiting. Cancel some first.")
		return
	case so.blocks.has(k, me) || len(so.inbox[k]) >= maxPending || now.Sub(so.declined[me][k]) < declineCooldown:
		// One answer for all three, so it gives nothing away.
		s.answer(p, false, name+" can't take requests right now.")
		return
	}
	so.declined.del(me, k)
	so.sent.add(me, k, now)
	so.inbox.add(k, me, now)
	so.save()
	s.tellRelation(me, k)
	s.tellRelation(k, me)
	if now.Sub(so.asked[me+">"+k]) > 10*time.Minute {
		s.notice(k, noteRequest, me)
	}
	so.asked[me+">"+k] = now
	s.answer(p, true, "Friend request sent to "+name+".")
}

func (s *Server) befriend(p *Player, me, k, name string, now time.Time) {
	so := s.social
	if len(so.friends[me]) >= maxFriends || len(so.friends[k]) >= maxFriends {
		s.answer(p, false, "One of you has a full friends list.")
		return
	}
	so.dropRequest(k, me)
	so.dropRequest(me, k)
	so.declined.del(me, k)
	so.declined.del(k, me)
	so.friends.add(me, k, now)
	so.friends.add(k, me, now)
	so.save()
	s.tellRelation(me, k)
	s.tellRelation(k, me)
	s.notice(k, noteAccepted, me)
	s.answer(p, true, "You and "+name+" are now friends.")
}

// ---------------------------------------------------------------------------
// Ride-outs: a meeting point and the friends invited to it. Kept in memory only.
// ---------------------------------------------------------------------------

func (so *Social) rideOf(k string) *RideOut {
	for _, r := range so.rides {
		if _, in := r.members[k]; in {
			return r
		}
	}
	return nil
}

func (s *Server) sendRide(r *RideOut) {
	names := make([]string, 0, len(r.members)+len(r.invited))
	for k := range r.members {
		names = append(names, k)
	}
	for k := range r.invited {
		names = append(names, k)
	}
	sort.Strings(names)
	for k := range r.members {
		s.sendSocial(s.online(k), socRide, func(w *W) {
			w.U32(r.id)
			w.Str(s.nameOf(r.host))
			w.F64(r.x)
			w.F64(r.y)
			w.Str(r.label)
			w.U8(uint8(len(names)))
			for _, n := range names {
				state := uint8(1) // riding
				if left, in := r.members[n]; !in {
					state = 0 // invited
				} else if !left.IsZero() {
					state = 2 // lost connection
				}
				w.Str(s.nameOf(n))
				w.U8(state)
			}
		})
	}
}

func (s *Server) sendNoRide(k string) { s.sendSocial(s.online(k), socRide, func(w *W) { w.U32(0) }) }

func (s *Server) sendInvite(r *RideOut, k string) {
	s.sendSocial(s.online(k), socInvite, func(w *W) {
		w.U32(r.id)
		w.Str(s.nameOf(r.host))
		w.F64(r.x)
		w.F64(r.y)
		w.Str(r.label)
	})
}

func (s *Server) dropInvite(r *RideOut, k string) {
	if _, in := r.invited[k]; in {
		delete(r.invited, k)
		s.sendSocial(s.online(k), socGone, func(w *W) { w.U32(r.id) })
	}
}

func (s *Server) endRide(r *RideOut) {
	delete(s.social.rides, r.id)
	for k := range r.invited {
		s.dropInvite(r, k)
	}
	for k := range r.members {
		s.sendNoRide(k)
		if k != r.host {
			s.answer(s.online(k), true, "The ride-out has ended.")
		}
	}
}

// uninvite takes k off the ride-out hosted by host, if there is one.
func (s *Server) uninvite(host, k string) {
	r := s.social.rideOf(host)
	if r == nil || r.host != host || k == host {
		return
	}
	_, in := r.members[k]
	_, asked := r.invited[k]
	if in {
		delete(r.members, k)
		s.sendNoRide(k)
	}
	s.dropInvite(r, k)
	if in || asked {
		s.sendRide(r)
	}
}

// separate makes sure two riders share no ride-out after a block.
func (s *Server) separate(me, other string) {
	s.uninvite(me, other)
	s.uninvite(other, me)
	if r := s.social.rideOf(me); r != nil { // both guests on someone else's: the one who blocked leaves
		if _, in := r.members[other]; in {
			s.uninvite(r.host, me)
		}
	}
}

func (s *Server) meet(p *Player, me string, x, y float64, label string) {
	so := s.social
	if label == "" {
		label = "Meeting point"
	}
	r := so.rideOf(me)
	if r != nil && r.host != me {
		s.answer(p, false, "Only the host can move the meeting point. Leave this ride-out to start your own.")
		return
	}
	if r == nil {
		for so.nextRide++; so.nextRide == 0 || so.rides[so.nextRide] != nil; so.nextRide++ {
		}
		r = &RideOut{id: so.nextRide, host: me, members: map[string]time.Time{me: {}}, invited: map[string]time.Time{}}
		so.rides[r.id] = r
	}
	r.x, r.y, r.label = x, y, label
	s.sendRide(r)
	for k := range r.invited {
		s.sendInvite(r, k)
	}
	s.answer(p, true, "Meeting point shared.")
}

// invite asks one friend, or every online friend when k is empty.
func (s *Server) invite(p *Player, me, k string, now time.Time) {
	so := s.social
	r := so.rideOf(me)
	if r == nil || r.host != me {
		s.answer(p, false, "Set a meeting point first.")
		return
	}
	ask := []string{k}
	if k == "" {
		ask = ask[:0]
		for f := range so.friends[me] {
			ask = append(ask, f)
		}
		sort.Strings(ask)
	}
	sent, why := 0, ""
	for _, f := range ask {
		to := s.online(f)
		_, in := r.members[f]
		switch {
		case !so.friends.has(me, f):
			why = "You can only invite friends."
		case to == nil:
			why = s.nameOf(f) + " is not online."
		case !social(to):
			why = s.nameOf(f) + " needs the latest game to join a ride-out."
		case in:
			why = s.nameOf(f) + " is already coming."
		case r.invited[f].After(now):
			why = s.nameOf(f) + " has already been asked."
		case len(r.members)+len(r.invited) >= maxRideOut:
			why = "The ride-out is full."
		case now.Sub(so.asked[me+">ride>"+f]) < time.Minute:
			why = "Wait a minute before asking " + s.nameOf(f) + " again."
		default:
			so.asked[me+">ride>"+f] = now
			r.invited[f] = now.Add(inviteLife)
			s.sendInvite(r, f)
			sent++
		}
	}
	if sent > 0 {
		s.sendRide(r)
	}
	switch {
	case sent == 1:
		s.answer(p, true, "Invitation sent.")
	case sent > 1:
		s.answer(p, true, "Invitations sent.")
	case k == "" || why == "":
		s.answer(p, false, "No friends to invite right now.")
	default:
		s.answer(p, false, why)
	}
}

func (s *Server) answerInvite(p *Player, me string, id uint32, yes bool, now time.Time) {
	so := s.social
	r := so.rides[id]
	if r == nil || !r.invited[me].After(now) {
		s.sendSocial(p, socGone, func(w *W) { w.U32(id) })
		if yes {
			s.answer(p, false, "That invitation has ended.")
		}
		return
	}
	if yes {
		if old := so.rideOf(me); old != nil {
			s.answer(p, false, "Leave your current ride-out first.")
			return
		}
		r.members[me] = time.Time{}
	}
	s.dropInvite(r, me)
	s.sendRide(r)
	if yes {
		s.answer(p, true, "You're in. The meeting point is on your map.")
		s.answer(s.online(r.host), true, p.name+" is coming.")
	} else {
		s.answer(s.online(r.host), true, p.name+" can't make it.")
	}
}

func (s *Server) leaveRide(p *Player, me string) {
	r := s.social.rideOf(me)
	if r == nil {
		s.sendNoRide(me)
		return
	}
	if r.host == me {
		s.endRide(r)
		s.answer(p, true, "Ride-out ended.")
		return
	}
	delete(r.members, me)
	s.sendNoRide(me)
	s.sendRide(r)
	s.answer(p, true, "You left the ride-out.")
}
