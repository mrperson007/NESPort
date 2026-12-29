package main

// Differential fuzzer: random 6502 programs are translated to C, compiled and run, and their final registers,
// memory, bank mapping and clock are compared with the reference model in fuzz_model_test.go.
//
//	FUZZ_CC=tcc FUZZ_N=500 FUZZ_SEED=1 go test -run TestFuzz -v

import (
	"context"
	"encoding/hex"
	"fmt"
	"math/rand"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
	"time"
)

type fix struct {
	at    int // index in code
	label string
	rel   bool
	half  int // 0 word, 1 low byte, 2 high byte
	add   int
}
type gen struct {
	*rand.Rand
	rom    []byte
	pc     int // CPU address being written
	page   int // ROM offset of the window that pc sits in, minus its base
	labels map[string]int
	fixes  []fix
	n      int
	fuel   int
	irq    bool
	mapper int
	mode1  bool // MMC3 with its fixed bank at $8000 and switchable ones at $A000 and $C000
	funcs  int
	bad    bool
	calls  []string // functions that may be called from here
	loops  int
	depth  int
}

func (g *gen) off() int { return g.page + g.pc }
func (g *gen) b(v ...int) {
	for _, x := range v {
		if g.off() >= len(g.rom) || g.pc > 0xFFF9 {
			g.bad = true
			return
		}
		g.rom[g.off()] = byte(x)
		g.pc++
	}
}
func (g *gen) label(s string) { g.labels[s] = g.pc }
func (g *gen) new(s string) string {
	g.n++
	return fmt.Sprintf("%s%d", s, g.n)
}
func (g *gen) word(op int, l string) {
	g.b(op)
	g.fixes = append(g.fixes, fix{at: g.off(), label: l})
	g.b(0, 0)
}
func (g *gen) rel(op int, l string) {
	g.b(op)
	g.fixes = append(g.fixes, fix{at: g.off(), label: l, rel: true, add: g.pc + 1})
	g.b(0)
}
func (g *gen) imm(op int, l string, half, add int) {
	g.b(op)
	g.fixes = append(g.fixes, fix{at: g.off(), label: l, half: half, add: add})
	g.b(0)
}
func (g *gen) link() bool {
	for _, f := range g.fixes {
		v, ok := g.labels[f.label]
		if !ok || f.at+1 >= len(g.rom) {
			return false
		}
		switch {
		case f.rel:
			d := v - f.add
			if d < -128 || d > 127 {
				return false
			}
			g.rom[f.at] = byte(d)
		case f.half == 1:
			g.rom[f.at] = byte(v + f.add)
		case f.half == 2:
			g.rom[f.at] = byte((v + f.add) >> 8)
		default:
			g.rom[f.at], g.rom[f.at+1] = byte(v), byte(v>>8)
		}
	}
	return !g.bad
}

const dataAt = 0xF000 // a table of random bytes, in the fixed part of the ROM

var branches = []int{0x10, 0x30, 0x50, 0x70, 0x90, 0xB0, 0xD0, 0xF0}

// plain writes one straight-line instruction.
func (g *gen) plain() {
	ram := func() int {
		switch g.Intn(8) {
		case 0:
			return 0x0B00 + g.Intn(0x300) // a mirror of RAM
		case 1:
			return 0x6000 + g.Intn(0x1F00)
		}
		return 0x300 + g.Intn(0x4FF)
	}
	abs := func(write bool) int {
		if !write && g.Intn(3) == 0 {
			return dataAt + g.Intn(0x500)
		}
		return ram()
	}
	idx := func(write bool) int {
		if !write && g.Intn(3) == 0 {
			return dataAt + g.Intn(0x4FF)
		}
		return []int{0x300, 0x3F8, 0x500, 0x700, 0x70A, 0x6010, 0x68F0}[g.Intn(7)]
	}
	w16 := func(op, a int) { g.b(op, a&255, a>>8) }
	ptr := func() int { return 0x80 + g.Intn(16)*2 }
	switch k := g.Intn(100); {
	case k < 12:
		g.b([]int{0xA9, 0xA2, 0xA0}[g.Intn(3)], []int{0, 1, 0x7F, 0x80, 0xFF, g.Intn(256), g.Intn(256), g.Intn(256)}[g.Intn(8)])
	case k < 32: // group one: ora and eor adc sta lda cmp sbc
		aaa := g.Intn(8)
		mode := []int{0x05, 0x15, 0x0D, 0x1D, 0x19, 0x01, 0x11, 0x09}[g.Intn(8)]
		wr := aaa == 4
		op := aaa<<5 | mode
		switch mode {
		case 0x05, 0x15:
			g.b(op, g.Intn(0x80))
		case 0x0D:
			w16(op, abs(wr))
		case 0x1D, 0x19:
			w16(op, idx(wr))
		case 0x01:
			g.b(0xA2, g.Intn(8)*2) // ldx #, so that the pointer lands in the table
			g.b(op, 0x80+g.Intn(8)*2)
		case 0x11:
			g.b(op, ptr())
		case 0x09:
			if wr {
				g.b(0x8A)
			} else {
				g.b(op, g.Intn(256))
			}
		}
	case k < 44: // shifts, inc, dec
		aaa := []int{0, 1, 2, 3, 6, 7}[g.Intn(6)]
		switch g.Intn(6) {
		case 0:
			g.b(aaa<<5|0x06, g.Intn(0x80))
		case 1:
			g.b(aaa<<5|0x16, g.Intn(0x80))
		case 2:
			w16(aaa<<5|0x0E, ram())
		case 3:
			w16(aaa<<5|0x1E, idx(true))
		default:
			if aaa < 4 {
				g.b(aaa<<5 | 0x0A)
			} else {
				g.b([]int{0xE8, 0xCA}[aaa-6])
			}
		}
	case k < 52:
		g.b([]int{0x18, 0x38, 0x18, 0x38, 0xB8, 0xD8, 0xF8, 0xEA}[g.Intn(8)])
	case k < 66:
		g.b([]int{0xAA, 0xA8, 0x8A, 0x98, 0xBA, 0xE8, 0xC8, 0xCA, 0x88}[g.Intn(9)])
		if g.irq && g.rom[max(0, g.off()-1)] == 0xBA {
			g.rom[g.off()-1] = 0xEA
		}
	case k < 74: // compares and BIT
		switch g.Intn(8) {
		case 0:
			g.b(0x24, g.Intn(0x80))
		case 1:
			w16(0x2C, abs(false))
		case 2:
			g.b(0xE0, g.Intn(256))
		case 3:
			g.b(0xC0, g.Intn(256))
		case 4:
			g.b(0xE4, g.Intn(0x80))
		case 5:
			g.b(0xC4, g.Intn(0x80))
		case 6:
			w16(0xEC, abs(false))
		case 7:
			w16(0xCC, abs(false))
		}
	case k < 84: // X and Y loads and stores
		switch g.Intn(12) {
		case 0:
			g.b(0xA6, g.Intn(0x80))
		case 1:
			g.b(0xA4, g.Intn(0x80))
		case 2:
			g.b(0xB6, g.Intn(0x80))
		case 3:
			g.b(0xB4, g.Intn(0x80))
		case 4:
			w16(0xAE, abs(false))
		case 5:
			w16(0xAC, abs(false))
		case 6:
			w16(0xBE, idx(false))
		case 7:
			w16(0xBC, idx(false))
		case 8:
			g.b(0x86, g.Intn(0x80))
		case 9:
			g.b(0x96, g.Intn(0x80))
		case 10:
			g.b(0x94, g.Intn(0x80))
		case 11:
			w16([]int{0x8E, 0x8C}[g.Intn(2)], ram())
		}
	case k < 90: // balanced stack use around something
		if g.depth < 2 {
			g.depth++
			p := g.Intn(2)
			g.b([]int{0x48, 0x08}[p])
			for i := g.Intn(3); i >= 0; i-- {
				g.plain()
			}
			g.b([]int{0x68, 0x28}[g.Intn(2)])
			g.depth--
		}
	case k < 97: // unofficial
		switch g.Intn(4) {
		case 0:
			g.b([]int{0x0B, 0x2B, 0x4B, 0x6B, 0xCB, 0xEB}[g.Intn(6)], g.Intn(256))
		case 1:
			aaa := g.Intn(8)
			switch m := []int{0x07, 0x17, 0x0F, 0x1F, 0x1B, 0x03, 0x13}[g.Intn(7)]; {
			case aaa == 4 && m != 0x07 && m != 0x17 && m != 0x0F && m != 0x03, aaa == 5 && (m == 0x1B || m == 0x1F && false):
				g.b(0xA7, g.Intn(0x80))
			case m == 0x07 || m == 0x17:
				g.b(aaa<<5|m, g.Intn(0x80))
			case m == 0x0F:
				w16(aaa<<5|m, ram())
			case m == 0x1F || m == 0x1B:
				w16(aaa<<5|m, idx(true))
			case m == 0x03:
				g.b(0xA2, g.Intn(8)*2)
				g.b(aaa<<5|m, 0x80+g.Intn(8)*2)
			default:
				g.b(aaa<<5|m, ptr())
			}
		case 2:
			g.b(0x04, g.Intn(0x80))
		case 3:
			w16(0x1C, idx(false))
		}
	default:
		if g.irq {
			g.b([]int{0x58, 0x78}[g.Intn(2)])
		} else {
			g.b(0x78)
		}
	}
}

// piece writes something with control flow.
func (g *gen) piece(marks []string, ret bool) {
	run := func(n int) {
		for i := g.Intn(n*3) + 1; i > 0; i-- {
			g.plain()
		}
	}
	br := func(l string) { g.rel(branches[g.Intn(8)], l) }
	switch g.Intn(20) {
	case 0, 1: // if
		l := g.new("L")
		run(3)
		br(l)
		if g.depth < 3 && g.Intn(2) == 0 {
			g.depth++
			g.piece(marks, ret)
			g.depth--
		}
		run(3)
		g.label(l)
	case 2, 3: // if / else
		l, e := g.new("L"), g.new("L")
		run(2)
		br(l)
		run(3)
		g.word(0x4C, e)
		g.label(l)
		if g.depth < 3 {
			g.depth++
			g.piece(marks, ret)
			g.depth--
		}
		run(2)
		g.label(e)
	case 4, 5: // counted loop, sometimes left early
		if g.loops > 12 {
			return
		}
		g.loops++
		c := 0xA0 + g.loops
		l, e := g.new("L"), g.new("L")
		g.b(0xA9, g.Intn(5)+1, 0x85, c)
		g.label(l)
		run(3)
		if g.Intn(2) == 0 {
			br(e)
		}
		if g.depth < 3 {
			g.depth++
			g.piece(marks, false)
			g.depth--
		}
		g.b(0xC6, c)
		if g.Intn(3) == 0 {
			o := g.new("L")
			g.rel(0xF0, o)
			g.word(0x4C, l)
			g.label(o)
		} else {
			g.rel(0xD0, l)
		}
		if g.Intn(2) == 0 {
			run(1)
		}
		g.label(e)
	case 6, 7, 8: // call, then depend on what comes back
		if len(g.calls) > 0 {
			g.word(0x20, g.calls[g.Intn(len(g.calls))])
			if g.Intn(2) == 0 {
				l := g.new("L")
				br(l)
				run(2)
				g.label(l)
			}
		}
	case 9: // branch to some other place in this function
		if len(marks) > 0 {
			g.b(0xC6, 0xBF) // shared fuel, so this always ends
			o := g.new("L")
			g.rel(0xF0, o)
			run(2)
			br(marks[g.Intn(len(marks))])
			g.label(o)
			g.b(0xE6, 0xBF)
		}
	case 10: // jump by pushing an address and returning
		l := g.new("L")
		g.imm(0xA9, l, 2, -1)
		g.b(0x48)
		g.imm(0xA9, l, 1, -1)
		g.b(0x48, 0x60)
		g.b(g.Intn(256), 2, g.Intn(256))
		g.label(l)
	case 11: // jump through a pointer in RAM
		l := g.new("L")
		g.imm(0xA9, l, 1, 0)
		g.b(0x85, 0xC0)
		g.imm(0xA9, l, 2, 0)
		g.b(0x85, 0xC1)
		run(2)
		g.b(0x6C, 0xC0, 0)
		g.b(2)
		g.label(l)
	case 12: // jump table
		t, e := g.new("T"), g.new("L")
		k := []string{g.new("L"), g.new("L"), g.new("L")}
		g.b(0xA2, g.Intn(3)*2)
		g.b(0xBD)
		g.fixes = append(g.fixes, fix{at: g.off(), label: t + "h"})
		g.b(0, 0, 0x48, 0xBD)
		g.fixes = append(g.fixes, fix{at: g.off(), label: t})
		g.b(0, 0, 0x48, 0x60)
		g.label(t)
		for i, x := range k {
			_ = i
			g.fixes = append(g.fixes, fix{at: g.off(), label: x, half: 1, add: -1})
			g.b(0)
			if i == 0 {
				g.label(t + "h")
			}
			g.fixes = append(g.fixes, fix{at: g.off(), label: x, half: 2, add: -1})
			g.b(0)
		}
		for _, x := range k {
			g.label(x)
			run(2)
			g.word(0x4C, e)
		}
		g.label(e)
	case 13: // hide an instruction inside another
		l := g.new("L")
		br(l)
		g.b(0xA9, g.Intn(256), 0x2C)
		g.label(l)
		g.b(0xA9, 0x60+g.Intn(8)) // read as BIT $6xA9 when it falls in from above
		run(1)
	case 14: // leave the function from the middle, or make the caller return too
		if ret {
			l := g.new("L")
			br(l)
			if g.Intn(3) == 0 {
				g.b(0x68, 0x68)
			}
			run(1)
			g.b(0x60)
			g.label(l)
		}
	case 15: // call with a parameter byte after the JSR
		g.word(0x20, "inline")
		g.b(g.Intn(256))
	case 17, 18, 19: // set flags, change what they were computed from, then branch
		z := g.Intn(2) + 0x70
		set := [][]int{{0xC5, z}, {0xE4, z}, {0xC4, z}, {0x24, z}, {0xC9, g.Intn(256)}, {0xE0, g.Intn(256)}, {0xCD, z, 8}, {0xDD, 0, 3}, {0xD5, z - 1}, {0x69, g.Intn(256)}, {0xC6, z}, {0x0A}}
		change := [][]int{{0xE6, z}, {0xC6, z}, {0x85, z}, {0xA5, z}, {0xA7, z}, {0xE8}, {0xCA}, {0xC8}, {0xAA}, {0x8A}, {0xA8}, {0x98}, {0xA9, g.Intn(256)}, {0xA2, g.Intn(4)}, {0x9D, 0, 3}, {0x95, z - 1}, {0x49, 255}, {0x68, 0x48}, {0x86, z}, {0xFE, 0, 3}}
		g.b(set[g.Intn(len(set))]...)
		for i := g.Intn(3); i >= 0; i-- {
			g.b(change[g.Intn(len(change)-3)]...)
		}
		if g.Intn(3) == 0 {
			g.b(change[len(change)-1-g.Intn(2)]...)
		}
		l := g.new("L")
		br(l)
		g.b(0xEE, g.Intn(256), 3)
		g.label(l)
	case 16: // switch banks
		if g.mapper != 0 {
			g.word(0x20, fmt.Sprintf("far%d", g.Intn(6)))
		}
	}
}
func (g *gen) function(name string, ret bool) {
	g.label(name)
	n := g.Intn(7) + 2
	var marks []string
	for i := 0; i < n; i++ {
		marks = append(marks, g.new("M"))
	}
	for i := 0; i < n; i++ {
		g.label(marks[i])
		if g.Intn(3) == 0 {
			g.plain()
		} else {
			g.piece(marks[max(0, i-3):min(n, i+4)], ret)
		}
	}
}

// program builds a whole ROM and returns it with the address where it stops.
func program(seed int64) (*Rom, int, *gen) {
	g := &gen{Rand: rand.New(rand.NewSource(seed)), labels: map[string]int{}, mapper: []int{0, 0, 2, 4}[seed&3]}
	g.irq = seed&12 == 0
	g.mode1 = g.mapper == 4 && seed&16 != 0
	cmd := 6
	if g.mode1 {
		cmd = 0x46
	}
	size := 0x8000
	if g.mapper != 0 {
		size = 0x10000
	}
	g.rom = make([]byte, size)
	for i := range g.rom {
		g.rom[i] = 2
	}
	last := size - 0x4000 // the ROM offset of $C000
	fixed := func(pc int) { g.pc, g.page = pc, last-0xC000 }
	fixed(dataAt)
	for i := 0; i < 0x600; i++ {
		g.b(g.Intn(256))
	}
	if g.mode1 { // the console starts in the other layout, so a stub in the last bank changes it
		fixed(0xFF00)
		g.label("boot")
		g.b(0xA9, 0x46, 0x8D, 0, 0x80, 0xA9, 0, 0x8D, 1, 0x80, 0xA9, 0x47, 0x8D, 0, 0x80, 0xA9, 1, 0x8D, 1, 0x80)
		g.b(0xA5, 0x00)
		g.rel(0xF0, "skip") // never falls through, but the calls are visible before the real code is
		for i := 0; i < 6; i += 2 {
			g.word(0x20, fmt.Sprintf("b%d", i))
		}
		g.label("skip")
		g.word(0x4C, "start")
		g.pc, g.page = 0x8000, last-0x8000
	} else {
		fixed(0xC000)
	}
	hidden := g.Intn(4) == 0 // start through a computed jump, so analysis finds little and spare code runs
	g.label("start")
	g.b(0x78, 0xD8, 0xA2, 0xFF, 0x9A)
	g.b(0xA9, 0xC0, 0x8D, 0x17, 0x40) // frame interrupt off
	for i := 0; i < 16; i++ {
		p := []int{0x300 + g.Intn(0x400), 0x6000 + g.Intn(0x1E00), 0x380 + g.Intn(0x300)}[g.Intn(3)]
		g.b(0xA9, p&255, 0x85, 0x80+i*2, 0xA9, p>>8, 0x85, 0x81+i*2)
	}
	g.b(0xA9, 40, 0x85, 0xBF)
	// fill low memory with something
	g.b(0xA2, 0)
	g.label("fill")
	g.b(0xBD, dataAt&255, dataAt>>8, 0x9D, 0, 3, 0x9D, 0, 5, 0xE0, 0x80)
	g.rel(0xB0, "fillskip")
	g.b(0x95, 0)
	g.label("fillskip")
	g.b(0xE8)
	g.rel(0xD0, "fill")
	if g.irq {
		g.b(0xA9, 0, 0x8D, 0x17, 0x40, 0xA9, 0x80, 0x8D, 0, 0x20)
	}
	if hidden {
		g.imm(0xA9, "go", 2, -1)
		g.b(0x48)
		g.imm(0xA9, "go", 1, -1)
		g.b(0x48, 0xBA, 0x8A, 0x60) // TXA in between hides the idiom from the table finder
	}
	g.label("go")
	g.b(0x8D, 0, 0x50)
	g.word(0x4C, "main")
	g.label("inline") // returns past the byte that follows the call, with that byte in A
	g.b(0x68, 0x85, 0xC2, 0x68, 0x85, 0xC3, 0xA0, 1, 0xB1, 0xC2, 0x85, 0xC4, 0x18, 0xA5, 0xC2, 0x69, 1, 0x85, 0xC2, 0xA5, 0xC3, 0x69, 0, 0x48, 0xA5, 0xC2, 0x48, 0xA5, 0xC4, 0x60)
	g.label("nmi")
	g.b(0x48, 0x8A, 0x48, 0x98, 0x48, 0xE6, 0xF0, 0xA9, byte2(g), 0x38, 0x69, 0x7F, 0xA8, 0xBA, 0x18, 0xB8, 0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40)
	g.label("irq")
	g.b(0x48, 0xAD, 0x15, 0x40, 0xE6, 0xF1, 0x38, 0x68, 0x40)
	names := []string{}
	for i := 0; i < 7; i++ {
		names = append(names, fmt.Sprintf("f%d", i))
	}
	if g.mapper != 0 { // far calls: remember the bank, switch, call, switch back
		for i := 0; i < 6; i++ {
			g.label(fmt.Sprintf("far%d", i))
			bank := i % 3
			w := 0x8000
			if g.mapper == 2 {
				g.b(0xA5, 0xC8, 0x48, 0xA9, bank, 0x85, 0xC8, 0x8D, 0, 0x80)
			} else {
				w += (i & 1) * 0x2000
				g.b(0xA5, 0xC8+i&1, 0x48, 0xA9, cmd+i&1, 0x8D, 0, 0x80, 0xA9, bank*2, 0x85, 0xC8+i&1, 0x8D, 1, 0x80)
			}
			g.word(0x20, fmt.Sprintf("b%d", i))
			if g.mapper == 2 {
				g.b(0x68, 0x85, 0xC8, 0x8D, 0, 0x80)
			} else {
				g.b(0xA9, cmd+i&1, 0x8D, 0, 0x80, 0x68, 0x85, 0xC8+i&1, 0x8D, 1, 0x80)
			}
			g.b(0x60)
		}
	}
	g.calls = names
	g.function("main", false)
	g.b(0x08, 0x85, 0xE0, 0x86, 0xE1, 0x84, 0xE2, 0x68, 0x85, 0xE3, 0xBA, 0x86, 0xE4) // save everything
	g.word(0x4C, "fin")
	g.label("fin")
	g.b(0x8D, 0, 0x50)
	g.word(0x4C, "end")
	g.label("end")
	g.word(0x4C, "end")
	for i := range names {
		g.calls = names[i+1:]
		g.function(names[i], true)
		switch {
		case g.Intn(6) == 0 && i+1 < len(names): // fall into the next function
		case g.Intn(5) == 0 && i+1 < len(names):
			g.word(0x4C, names[len(names)-1])
		default:
			g.b(0x60)
		}
	}
	g.b(0x60)
	if g.pc > dataAt || g.mode1 && g.pc > 0xA000 {
		g.bad = true
	}
	if g.mapper != 0 {
		for i := 0; i < 6; i++ {
			bank := i % 3
			if g.mapper == 2 {
				g.pc = 0x8000 + (i/3)*0x1400
				g.page = bank*0x4000 - 0x8000
			} else {
				g.pc = 0x8000 + (i&1)*0x2000
				if g.mode1 && i&1 == 0 {
					g.pc = 0xC000
				}
				start := 0
				if g.mode1 { // land anywhere, so wrong guesses about banks overlap real code
					start = 0x40 + g.Intn(0x300)
				}
				g.page = bank*2*0x2000 - g.pc
				g.pc += start
				if i >= 3 {
					g.pc += 0x1000 // the same 8K may appear in either window
					if g.off()>>13 != bank*2 {
						g.bad = true
					}
				}
			}
			g.calls = names[4:]
			g.function(fmt.Sprintf("b%d", i), true)
			g.b(0x60)
		}
	}
	v := size - 6
	boot := "start"
	if g.mode1 {
		boot = "boot"
	}
	for i, l := range []string{"nmi", boot, "irq"} {
		g.fixes = append(g.fixes, fix{at: v + i*2, label: l})
	}
	if !g.link() {
		return nil, 0, g
	}
	return &Rom{Prg: g.rom, Mapper: g.mapper, Pages: size >> 13, Mirror: 1}, g.labels["end"], g
}
func byte2(g *gen) int { return g.Intn(256) }

func runModel(r *Rom, end int, irq bool) *model {
	m := &model{prg: r.Prg, mapper: r.Mapper, s: 0xFD, i: true, z: true, noStackPeek: irq, executed: map[int]bool{}, returns: map[int]bool{}}
	n := r.Pages
	m.page = [4]int{0, 1, n - 2, n - 1}
	m.pc = int(r.Prg[len(r.Prg)-4]) | int(r.Prg[len(r.Prg)-3])<<8
	m.run(end, 400000)
	return m
}

type fuzzer struct{ dir, cc, hw string }

func newFuzzer(t *testing.T) *fuzzer {
	cc := os.Getenv("FUZZ_CC")
	if cc == "" {
		cc = "gcc"
	}
	if _, err := exec.LookPath(cc); err != nil {
		t.Skip("no C compiler")
	}
	f := &fuzzer{t.TempDir(), cc, ""}
	hw, _ := os.ReadFile("runtime/hw.c")
	s := strings.Replace(string(hw), "void mem_write(u16 a, u8 v) {", "u64 mark[2]; int nmark; void mem_write(u16 a, u8 v) {\n    if (a == 0x5000) { if (nmark < 2) mark[nmark++] = nes.cyc; return; }", 1)
	h, _ := os.ReadFile("testing/harness.c")
	nh, _ := os.ReadFile("runtime/nes.h")
	gh, _ := os.ReadFile("runtime/game.h")
	for n, b := range map[string][]byte{"hw.c": []byte(s), "harness.c": h, "nes.h": nh, "game.h": gh} {
		os.WriteFile(filepath.Join(f.dir, n), b, 0o644)
	}
	for _, m := range []string{"mappers_a.c", "mappers_b.c", "mmc5.c", "wide.c", "wide_smb3.c", "wide_noid.c", "wide_duck.c", "wide_castle.c", "wide_smb1.c", "wide_rad.c", "wide_smb2.c", "wide_mm2.c", "wide_contra.c", "wide_metroid.c", "wide_zelda.c", "wide_games.c", "wide_auto.c"} { // included by hw.c
		b, _ := os.ReadFile("runtime/" + m)
		os.WriteFile(filepath.Join(f.dir, m), b, 0o644)
	}
	for _, n := range []string{"hw", "harness"} {
		if out, err := run(context.Background(), 60*time.Second, f.dir, cc, "-w", "-c", n+".c", "-o", n+".o"); err != nil {
			t.Fatal(out)
		}
	}
	return f
}

type outcome struct {
	mem, note string
	cyc       int
	win       string
}

func (f *fuzzer) translate(p *Prog, end int, sub string) (outcome, error) {
	d := filepath.Join(f.dir, sub)
	if err := p.writeC(d, "fuzz"); err != nil {
		return outcome{}, err
	}
	for _, n := range []string{"nes.h", "game.h"} {
		b, _ := os.ReadFile(filepath.Join(f.dir, n))
		os.WriteFile(filepath.Join(d, n), b, 0o644)
	}
	exe := filepath.Join(d, "x")
	if out, err := run(context.Background(), 60*time.Second, d, f.cc, "-w", "-O0", "-o", exe, "game.c", "spare.c", "ramcode.c", "data.c", "../hw.o", "../harness.o"); err != nil {
		return outcome{}, fmt.Errorf("compile: %s", out)
	}
	out, err := run(context.Background(), 20*time.Second, d, exe, fmt.Sprintf("%X", end))
	if err != nil {
		return outcome{}, fmt.Errorf("run: %v %s", err, first(out, "")[:min(200, len(out))])
	}
	o := outcome{note: strings.SplitN(out, "\n", 2)[0]}
	for _, l := range strings.Split(out, "\n") {
		if strings.HasPrefix(l, "mem ") {
			o.mem = l[4:]
		} else if strings.HasPrefix(l, "win ") {
			o.win = l[4:]
		} else if strings.HasPrefix(l, "cyc ") {
			o.cyc, _ = strconv.Atoi(l[4:])
		}
	}
	return o, nil
}

func compareRun(m *model, o outcome, irq bool) string {
	b, _ := hex.DecodeString(o.mem)
	if len(b) != 0x2800 {
		return "no result: " + o.note
	}
	s := ""
	for i, v := range b {
		a := i
		if i >= 0x800 {
			a = 0x6000 + i - 0x800
		}
		if a >= 0x100 && a < 0x200 && a <= 0x100+int(m.s) || a >= 0xF0 && a < 0x100 {
			continue
		}
		if v != m.mem[a] {
			s += fmt.Sprintf(" $%04X=%02X want %02X", a, v, m.mem[a])
			if len(s) > 200 {
				break
			}
		}
	}
	w := fmt.Sprintf("%d %d %d", m.page[0], m.page[1], m.page[2])
	if !irq && o.win != w {
		s += " banks " + o.win + " want " + w
	}
	return s
}

func fuzzOne(f *fuzzer, seed int64) (used bool, problem string) {
	r, end, g := program(seed)
	if r == nil {
		return false, ""
	}
	return check(f, r, end, g, seed)
}
func check(f *fuzzer, r *Rom, end int, g *gen, seed int64) (used bool, problem string) {
	m := runModel(r, end, g.irq)
	if m.bad != "" {
		return false, m.bad
	}
	modes := []string{"normal"}
	if seed%5 == 0 {
		modes = append(modes, "flat")
	}
	if seed%4 == 0 {
		modes = append(modes, "unseeded") // computed jumps run in the safety net
	}
	for _, mode := range modes {
		os.Unsetenv("NESPORT_FLAT")
		if mode == "flat" {
			os.Setenv("NESPORT_FLAT", "1")
		}
		seeds := m.jumps
		if mode == "unseeded" {
			seeds = nil
		}
		p := analyze(r, "", seeds, map[string]string{})
		o, err := f.translate(p, end, mode)
		os.Unsetenv("NESPORT_FLAT")
		if err != nil {
			return true, mode + ": " + err.Error()
		}
		if s := compareRun(m, o, g.irq); s != "" {
			return true, mode + ":" + s
		}
		all := true // the clock is only promised to be exact where the analysis found the code
		for ph := range m.executed {
			if p.Ins[ph] == nil {
				all = false
			}
		}
		if want := m.mark[1] - m.mark[0]; mode != "unseeded" && !g.irq && all && o.cyc != want && o.cyc != want+m.markX[1]-m.markX[0] {
			return true, fmt.Sprintf("%s: clock %d, want %d (+%d page crossings)", mode, o.cyc, want, m.markX[1]-m.markX[0])
		}
	}
	return true, ""
}

func TestFuzz(t *testing.T) {
	f := newFuzzer(t)
	n, seed := 40, int64(1)
	if v, err := strconv.Atoi(os.Getenv("FUZZ_N")); err == nil {
		n = v
	}
	if v, err := strconv.ParseInt(os.Getenv("FUZZ_SEED"), 10, 64); err == nil {
		seed = v
	}
	done, bad, why := 0, 0, map[string]int{}
	for s := seed; done < n && s < seed+int64(n)*60; s++ {
		used, msg := fuzzOne(f, s)
		if !used {
			why[msg]++
			continue
		}
		done++
		if msg != "" {
			bad++
			t.Errorf("seed %d: %s", s, msg)
			if bad > 12 {
				break
			}
		}
	}
	t.Logf("%d programs compared, %d wrong; discarded %v", done, bad, why)
}

// Bugs the fuzzer has found, kept as small fixed programs so they stay fixed if the generator changes.
func TestFuzzRegressions(t *testing.T) {
	f := newFuzzer(t)
	for name, body := range map[string]func(g *gen){
		// Known code sets V and jumps, by a route analysis can't follow, to code that tests it.
		"overflow flag reaches undiscovered code": func(g *gen) {
			g.b(0xA9, 0x40, 0x85, 0x10, 0x24, 0x10)
			g.imm(0xA2, "far", 2, 0)
			g.b(0x86, 0xC1)
			g.imm(0xA2, "far", 1, 0)
			g.b(0x86, 0xC0, 0x6C, 0xC0, 0, 2)
			g.label("far")
			g.b(0xA9, 1)
			g.rel(0x50, "no")
			g.b(0xA9, 2)
			g.label("no")
			g.b(0x85, 0x11)
		},
		// Two overlapping instruction streams share a branch; its untaken refund must count once.
		"shared branch keeps exact time": func(g *gen) {
			g.b(0xA9, 0, 0xAA)
			g.label("again")
			g.b(0xE0, 1)
			g.rel(0xF0, "mid")
			g.b(0xA9, 5, 0x2C)
			g.label("mid")
			g.b(0xA9, 0x60, 0xA0, 1)
			g.rel(0xF0, "out")
			g.b(0xE6, 0x12)
			g.label("out")
			g.b(0xE8, 0xE0, 2)
			g.rel(0xD0, "again")
		},
	} {
		g := &gen{Rand: rand.New(rand.NewSource(1)), labels: map[string]int{}, rom: make([]byte, 0x8000), page: -0x8000, pc: 0xC000}
		for i := range g.rom {
			g.rom[i] = 2
		}
		g.b(0x78, 0xA2, 0xFF, 0x9A, 0xA9, 0xC0, 0x8D, 0x17, 0x40)
		g.word(0x4C, "go")
		g.label("go")
		g.b(0x8D, 0, 0x50)
		g.word(0x4C, "body")
		g.label("body")
		body(g)
		g.word(0x4C, "fin")
		g.label("fin")
		g.b(0x8D, 0, 0x50)
		g.word(0x4C, "end")
		g.label("end")
		g.word(0x4C, "end")
		if !g.link() {
			t.Fatal(name, ": doesn't assemble")
		}
		g.rom[0x7FFC], g.rom[0x7FFD] = 0, 0xC0
		used, msg := check(f, &Rom{Prg: g.rom, Pages: 4, Mirror: 1}, g.labels["end"], g, 20) // 20: every mode
		if !used || msg != "" {
			t.Errorf("%s: used %v %s", name, used, msg)
		}
	}
}

// Every way to set flags, followed by every way to change what they came from, followed by every branch.
func TestStaleFlags(t *testing.T) {
	f := newFuzzer(t)
	const z = 0x70
	set := [][]int{{0xC5, z}, {0xE4, z}, {0xC4, z}, {0x24, z}, {0xC9, 0x80}, {0xE0, 0x80}, {0xC0, 0x80}, {0xCD, z, 8}, {0xD5, 0xF0}, {0xDD, 0x80, 2}, {0x69, 0x40}, {0xE9, 1}, {0xC6, z}, {0xE6, z}, {0x0A}, {0x46, z}, {0xA5, z}, {0xA6, z}, {0xA7, z}, {0x29, 0xC0}, {0xE8}, {0x88}, {0xAA}, {0x68}}
	change := [][]int{{0xE6, z}, {0xC6, z}, {0x85, z}, {0x84, z}, {0x86, z}, {0xA5, 0x71}, {0xA7, 0x71}, {0xE8}, {0xCA}, {0xC8}, {0x88}, {0xAA}, {0x8A}, {0xA8}, {0x98}, {0xA9, 1}, {0xA2, 1}, {0xA0, 1}, {0x49, 255}, {0x68}, {0x9A}, {0xBA}, {0x95, 0xF0}, {0x87, z}, {0x9D, 0x80, 2}, {0xB8}, {0xEA}}
	for _, br := range branches {
		for _, v := range []int{0x80, 0x7F} {
			g := &gen{Rand: rand.New(rand.NewSource(1)), labels: map[string]int{}, rom: make([]byte, 0x8000), page: -0x8000, pc: 0x8000}
			for i := range g.rom {
				g.rom[i] = 2
			}
			g.b(0x78, 0xD8, 0xA2, 0xFF, 0x9A, 0xA9, 0xC0, 0x8D, 0x17, 0x40)
			g.word(0x4C, "go")
			g.label("go")
			g.b(0x8D, 0, 0x50)
			g.word(0x4C, "body")
			g.label("body")
			n := 0
			for _, s := range set {
				for _, c := range change {
					l := g.new("L")
					g.b(0xA2, 0xF0, 0x9A, 0xA9, v, 0x85, z, 0x85, 0x71, 0x48, 0x48, 0xE6, 0x71, 0xAA, 0xA8, 0x18)
					g.b(s...)
					g.b(c...)
					g.rel(br, l)
					g.b(0xEE, n&255, 0x60+n>>8)
					g.label(l)
					n++
				}
			}
			g.word(0x4C, "fin")
			g.label("fin")
			g.b(0xA2, 0xF0, 0x9A, 0x8D, 0, 0x50)
			g.word(0x4C, "end")
			g.label("end")
			g.word(0x4C, "end")
			if !g.link() {
				t.Fatal("doesn't assemble")
			}
			g.rom[0x7FFC], g.rom[0x7FFD] = 0, 0x80
			if used, msg := check(f, &Rom{Prg: g.rom, Pages: 4, Mirror: 1}, g.labels["end"], g, 1); !used || msg != "" {
				t.Errorf("branch %02X value %02X: used %v %s", br, v, used, msg)
			}
		}
	}
}

func first(a, b string) string {
	if a != "" {
		return a
	}
	return b
}
