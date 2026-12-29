package main

import "testing"

// A wrong guess about which bank a call reaches must not leak into the real code it overlaps.
func TestNoSplicedBlocks(t *testing.T) {
	r := &Rom{Prg: make([]byte, 0x10000), Mapper: 4, Pages: 8, Mirror: 1}
	put := func(at int, b ...byte) { copy(r.Prg[at:], b) }
	put(0xFFFA, 0x00, 0xE1, 0x00, 0xE0, 0x00, 0xE1)
	put(0xE100, 0x40)
	// $E000: switch to the $8000-fixed layout, call $C003 (bank 2), then run the fixed bank at $8000
	put(0xE000, 0xA9, 0x46, 0x8D, 0x00, 0x80, 0xA9, 0x02, 0x8D, 0x01, 0x80, 0x20, 0x04, 0xC0, 0x4C, 0x00, 0x80)
	put(0x4004, 0x60)
	// bank 6: seen from $8000 this is one routine; the guess for $C004 lands inside an instruction and falls into step later
	put(0xC000, 0xE6, 0x10, 0xEA, 0xAD, 0xA5, 0x02, 0xE6, 0x11, 0xE6, 0x12, 0xD0, 0x00, 0x4C, 0x0C, 0x80)
	p := analyze(r, "", []Seed{{Phys: 0xC000, Addr: 0x8000}}, nil)
	n := 0
	for _, b := range p.Blocks {
		for i := range b.Ins {
			in := &b.Ins[i]
			if in.Addr-b.Addr != in.Phys-b.Phys {
				t.Errorf("block $%04X contains an instruction decoded for $%04X", b.Addr, in.Addr)
			}
		}
		if b.Phys >= 0xC000 && b.Phys < 0xC00F && b.Addr&0xE000 == 0x8000 {
			n += len(b.Ins)
		}
	}
	if n != 7 {
		t.Errorf("the real routine at $8000 has %d instructions, want 7", n)
	}
}
