package main

import "testing"

// Code that switches out its own bank carries on in another one, which may still test the flags.
func TestFlagsSurviveBankSwitch(t *testing.T) {
	r := &Rom{Prg: make([]byte, 0x10000), Mapper: 4, Pages: 8, Mirror: 1}
	put := func(at int, b ...byte) { copy(r.Prg[at:], b) }
	put(0xFFFA, 0x00, 0xE1, 0x00, 0xE0, 0x00, 0xE1)
	put(0xE100, 0x40)
	put(0xE000, 0x4C, 0x00, 0xA0)
	put(0x2000, 0xE0, 0x05, 0x8D, 0x01, 0x80, 0xF0, 0x01, 0xE8, 0x60) // CPX #5, STA $8001, BEQ
	p := analyze(r, "", []Seed{{Phys: 0x2000, Addr: 0xA000}}, nil)
	b := p.Blocks[0x2005]
	if b == nil || !b.Head || b.LiveIn != p.All {
		t.Fatalf("no settled checkpoint after the bank write: %+v", b)
	}
}
