package main

import (
	"fmt"
	"sort"
	"strings"
)

type Rom struct {
	Prg, Chr  []byte
	Mapper    int
	Mirror    int // 0 horizontal, 1 vertical, 4 four-screen
	Battery   bool
	Pal       bool // European timing
	Pages     int
	Submapper int  // -1 for old headers, which can't say
	Wram      int  // bytes of cartridge RAM
	Mmc3a     bool // the oldest MMC3 revision, whose scanline counter raises fewer interrupts
}

var mapperNames = map[int]string{0: "NROM", 1: "MMC1", 2: "UxROM", 3: "CNROM", 4: "MMC3", 5: "MMC5", 7: "AxROM", 9: "MMC2", 10: "MMC4", 13: "CPROM", 11: "Color Dreams", 34: "BNROM", 66: "GxROM", 71: "Camerica", 118: "TxSROM", 119: "TQROM", 185: "CNROM with CHR lock", 206: "DxROM",
	21: "VRC4", 22: "VRC2", 23: "VRC2/VRC4", 24: "VRC6", 25: "VRC4", 26: "VRC6", 28: "Action 53", 69: "FME-7", 79: "NINA-06", 87: "Jaleco", 180: "UNROM-180", 232: "Quattro"}

func loadRom(d []byte) (*Rom, error) {
	if len(d) < 16 || string(d[:4]) != "NES\x1a" {
		return nil, fmt.Errorf("this isn't an iNES .nes file")
	}
	r := &Rom{Mapper: int(d[6]>>4) | int(d[7]&0xF0), Mirror: int(d[6] & 1), Battery: d[6]&2 != 0}
	if d[12]|d[13]|d[14]|d[15] != 0 && d[7]&0x0C != 8 { // old dumps have junk in the header
		r.Mapper &= 15
	}
	if d[7]&0x0C == 8 {
		r.Pal = d[12]&3 == 1
	} else if d[12]|d[13]|d[14]|d[15] == 0 {
		r.Pal = d[9]&1 != 0
	}
	if d[6]&8 != 0 {
		r.Mirror = 4
	}
	p := 16
	if d[6]&4 != 0 {
		p += 512
	}
	n, c := int(d[4])*0x4000, int(d[5])*0x2000
	if n == 0 || p+n > len(d) {
		return nil, fmt.Errorf("the file is shorter than its header says")
	}
	if p+n+c > len(d) {
		c = len(d) - p - n
	}
	r.Prg, r.Chr = d[p:p+n], d[p+n:p+n+c]
	if len(r.Chr)%0x400 != 0 {
		r.Chr = r.Chr[:len(r.Chr)/0x400*0x400]
	}
	r.Pages = n / 0x2000
	if mapperNames[r.Mapper] == "" {
		return nil, fmt.Errorf("this game uses cartridge type (mapper) %d, which isn't supported yet.\nSupported: %s", r.Mapper, supported())
	}
	r.Submapper, r.Wram = -1, 0x2000
	if d[7]&0x0C == 8 {
		r.Submapper = int(d[8] >> 4)
		r.Mmc3a = r.Mapper == 4 && r.Submapper == 4
		size := 0
		for _, k := range []byte{d[10] & 15, d[10] >> 4} {
			if k > 0 {
				size += 64 << k
			}
		}
		r.Wram = size
	} else if d[12]|d[13]|d[14]|d[15] == 0 && d[8] > 1 {
		r.Wram = int(d[8]) * 0x2000
	} else if r.Mapper == 1 && n > 256*1024 {
		r.Wram = 0x8000 // the header doesn't say; boards with less just leave the bank lines alone
	}
	r.Wram = min(max(r.Wram, 0x2000), 0x8000)
	if r.Mapper == 1 && n > 512*1024 {
		return nil, fmt.Errorf("MMC1 cartridges over 512 KB aren't supported")
	}
	return r, nil
}

// unit is the size in 8K pages of the block that is always switched together.
func (r *Rom) unit() int {
	switch r.Mapper {
	case 0, 3, 87, 185:
		return r.Pages
	case 1, 2, 10, 24, 26, 28, 71, 180, 232:
		return 2
	case 4, 5, 9, 21, 22, 23, 25, 69, 118, 119, 206:
		return 1
	}
	return 4
}

// fixed reports the page permanently mapped at a window (0-3), or -1.
// sure is false when it is only the usual arrangement and must be checked at run time.
func (r *Rom) fixed(w int) (page int, sure bool) {
	switch r.Mapper {
	case 0, 3, 87, 185:
		return w % r.Pages, true
	case 180:
		if w < 2 {
			return w, true
		}
	case 21, 22, 23, 24, 25, 26, 69:
		if w == 3 {
			return r.Pages - 1, true
		}
		if w == 2 && r.Mapper == 22 {
			return r.Pages - 2, true
		}
		if w == 2 && r.Mapper < 24 || w == 2 && r.Mapper == 25 {
			return r.Pages - 2, false
		}
	case 28, 232:
	case 9:
		if w >= 1 {
			return r.Pages - 4 + w, true
		}
	case 2, 10, 71:
		if w >= 2 {
			return r.Pages - 4 + w, true
		}
	case 1:
		if w >= 2 {
			return r.Pages - 4 + w, false
		}
	case 4, 118, 119, 206:
		if w == 3 {
			return r.Pages - 1, true
		}
		if w == 2 {
			return r.Pages - 2, false
		}
	case 5: // everything can move, but this is the power-on layout
		if w >= 2 {
			return r.Pages - 4 + w, false
		}
	default:
		if r.Pages <= 4 {
			return w % r.Pages, true
		}
	}
	return -1, false
}

// resolve finds which page a jump from page `from` (seen at window fw) to CPU address `to` lands in.
func (r *Rom) resolve(from, fw, to int) (page int, sure bool) {
	if to < 0x8000 {
		return -1, false
	}
	w := (to >> 13) & 3
	if p, s := r.fixed(w); s {
		return p, true
	}
	switch r.Mapper {
	case 24, 26: // 16K at $8000, 8K at $C000
		if w == 2 && fw != 2 {
			return -1, false
		}
	case 28: // usually one 32K program
		if fw/2 != w/2 {
			return from ^ 2 - fw%2 + w%2, false
		}
	case 232: // $C000 is the last 16K of the current 64K game
		if w >= 2 && fw < 2 {
			return from&^7 + 4 + w, false
		}
	}
	u := r.unit()
	if fw/u == w/u {
		return from - fw%u + w%u, true
	}
	if r.Mapper == 1 && r.Pages > 32 && w >= 2 { // the last bank of whichever 256 KB half is running
		return from&^31 + 28 + w, false
	}
	return r.fixed(w)
}

// supported lists the mapper numbers for error messages.
func supported() string {
	var n []int
	for k := range mapperNames {
		n = append(n, k)
	}
	sort.Ints(n)
	return strings.Trim(strings.ReplaceAll(fmt.Sprint(n), " ", ", "), "[]")
}
