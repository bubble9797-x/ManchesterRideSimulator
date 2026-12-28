package main

import (
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"
)

// Limits on guessing passwords and making accounts, and the daily copies of the server's records.

const (
	guessWindow   = 10 * time.Minute
	guessPerHost  = 8  // wrong passwords for one account from one address
	guessPerName  = 60 // and from everywhere together, before unknown addresses have to wait
	newPerHost    = 3  // accounts made from one address
	newWindow     = time.Hour
	backupKeep    = 14 // days
	backupEvery   = 24 * time.Hour
	backupPattern = "2006-01-02"
)

// guard counts wrong passwords per account and address. One stranger typing wrong passwords locks out only
// themselves: the owner of the account, somewhere else, can still log in.
type guard struct {
	byHost map[string][]time.Time // account + "|" + address
	byName map[string][]time.Time // account
	made   map[string][]time.Time // address
	known  map[string]bool        // account + "|" + address: has logged in from there since the server started
	tidied time.Time
}

func recent(list []time.Time, now time.Time, within time.Duration) []time.Time {
	keep := list[:0]
	for _, t := range list {
		if now.Sub(t) < within {
			keep = append(keep, t)
		}
	}
	return keep
}

func (g *guard) mayTry(name, host string, now time.Time) bool {
	id := name + "|" + host
	if len(recent(g.byHost[id], now, guessWindow)) >= guessPerHost {
		return false
	}
	return g.known[id] || len(recent(g.byName[name], now, guessWindow)) < guessPerName
}

func (g *guard) wrong(name, host string, now time.Time) {
	if g.byHost == nil {
		g.byHost, g.byName = map[string][]time.Time{}, map[string][]time.Time{}
	}
	id := name + "|" + host
	g.byHost[id] = append(recent(g.byHost[id], now, guessWindow), now)
	g.byName[name] = append(recent(g.byName[name], now, guessWindow), now)
}

func (g *guard) right(name, host string) {
	id := name + "|" + host
	delete(g.byHost, id)
	if g.known == nil || len(g.known) > 20000 {
		g.known = map[string]bool{}
	}
	g.known[id] = true
}

func (g *guard) mayRegister(host string, now time.Time) bool {
	return len(recent(g.made[host], now, newWindow)) < newPerHost
}

func (g *guard) registered(host string, now time.Time) {
	if g.made == nil {
		g.made = map[string][]time.Time{}
	}
	g.made[host] = append(recent(g.made[host], now, newWindow), now)
}

// tidy forgets old entries once a minute, so the lists cannot grow for ever.
func (g *guard) tidy(now time.Time) {
	if now.Sub(g.tidied) < time.Minute {
		return
	}
	g.tidied = now
	for _, m := range []struct {
		list   map[string][]time.Time
		within time.Duration
	}{{g.byHost, guessWindow}, {g.byName, guessWindow}, {g.made, newWindow}} {
		for k, l := range m.list {
			if l = recent(l, now, m.within); len(l) == 0 {
				delete(m.list, k)
			} else {
				m.list[k] = l
			}
		}
	}
}

// loggable is what the log may keep of a command. What riders write to each other in private is not the log's business.
func loggable(text string) string {
	word, _, _ := strings.Cut(strings.TrimSpace(strings.TrimPrefix(text, "/")), " ")
	switch strings.ToLower(word) {
	case "msg", "tell", "w", "whisper", "r":
		return "/" + strings.ToLower(word) + " (private)"
	}
	return text
}

var backupFiles = []string{"accounts.json", "friends.json", "ops.json", "banned-players.json", "whitelist.json", "server.properties", "server-identity.key"}

// backupTick copies the server's records into backups\<date> when the server starts and once a day after that.
func (s *Server) backupTick(now time.Time) {
	if s.dir == "" || now.Sub(s.backedUp) < backupEvery {
		return
	}
	s.backedUp = now
	if err := backup(s.dir, now); err != nil {
		Error("Could not back up the accounts: %v", err)
	}
}

func backup(dir string, now time.Time) error {
	root := filepath.Join(dir, "backups")
	day := filepath.Join(root, now.Format(backupPattern))
	if err := os.MkdirAll(day, 0700); err != nil {
		return err
	}
	for _, name := range backupFiles {
		b, err := os.ReadFile(filepath.Join(dir, name))
		if os.IsNotExist(err) {
			continue
		}
		if err != nil {
			return err
		}
		to := filepath.Join(day, name)
		if err := os.WriteFile(to+".tmp", b, 0600); err != nil {
			return err
		}
		if err := os.Rename(to+".tmp", to); err != nil {
			return err
		}
	}
	// Only folders this made are ever removed: the name has to be a date.
	list, err := os.ReadDir(root)
	if err != nil {
		return err
	}
	var days []string
	for _, e := range list {
		if _, err := time.Parse(backupPattern, e.Name()); err == nil && e.IsDir() {
			days = append(days, e.Name())
		}
	}
	sort.Strings(days)
	for len(days) > backupKeep {
		for _, name := range backupFiles {
			os.Remove(filepath.Join(root, days[0], name))
		}
		os.Remove(filepath.Join(root, days[0])) // stays if anything else was put in it
		days = days[1:]
	}
	return nil
}
