package main

import (
	"fmt"
	"math"
)

func (s *Server) riderLimit() int {
	return max(0, min(math.MaxUint16, s.cfg.Int("max-players")))
}
func (s *Server) population() string {
	if n := s.riderLimit(); n > 0 {
		return fmt.Sprintf("%d/%d riders", len(s.players), n)
	}
	return fmt.Sprintf("%d riders (uncapped)", len(s.players))
}

func (p *Player) deltaTo(o *Player) (x, y, z, d2 float64) {
	a, b := R{b: p.state[:]}, R{b: o.state[:]}
	x = float64(b.F32() - a.F32())
	y = float64(b.F32() - a.F32())
	z = float64(b.F32() - a.F32())
	return x, y, z, x*x + y*y + z*z
}
