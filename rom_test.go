package main

import "testing"

// The oldest MMC3 revision is only assumed when an NES 2.0 header asks for it.
func TestOldMmc3Header(t *testing.T) {
	for _, c := range []struct {
		flags7, submapper byte
		want              bool
	}{{0, 0x40, false}, {8, 0, false}, {8, 0x40, true}} {
		d := make([]byte, 16+0x8000)
		copy(d, "NES\x1a\x02\x00\x40")
		d[7], d[8] = c.flags7, c.submapper
		r, err := loadRom(d)
		if err != nil {
			t.Fatal(err)
		}
		if r.Mmc3a != c.want {
			t.Errorf("flags7 %#x, submapper byte %#x: old MMC3 = %v, want %v", c.flags7, c.submapper, r.Mmc3a, c.want)
		}
	}
}
