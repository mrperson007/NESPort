package main

// A small reference 6502, used only by the fuzzer. It is written from the bit layout of the instruction
// set and shares no code or tables with the translator, so a mistake there can't hide here.

type model struct {
	mem         [0x10000]byte // RAM and cartridge RAM
	prg         []byte
	page        [4]int
	mode1       bool
	mapper      int
	mreg        byte
	a, x, y, s  byte
	n, v, d, i  bool
	z, c        bool
	pc          int
	cyc         int
	cross       int // extra cycles from indexed reads crossing a page
	bad         string
	mark        []int
	markX       []int
	noStackPeek bool
	executed    map[int]bool
	returns     map[int]bool // addresses after a JSR
	jumps       []Seed       // where computed jumps went, as a test run of the real thing would find
}

func (m *model) phys(a int) int { return m.page[a>>13&3]<<13 | a&0x1FFF }
func (m *model) rd(a int) byte {
	a &= 0xFFFF
	switch {
	case a < 0x2000:
		a &= 0x7FF
		if m.noStackPeek && (a >= 0x100 && a <= 0x100+int(m.s) || a >= 0xF0 && a < 0x100) {
			m.bad = "peek"
		}
		return m.mem[a]
	case a >= 0x8000:
		return m.prg[m.phys(a)]
	case a >= 0x6000:
		return m.mem[a]
	}
	m.bad = "hardware"
	return 0
}
func (m *model) wr(a int, v byte) {
	a &= 0xFFFF
	switch {
	case a < 0x2000:
		a &= 0x7FF
		if m.noStackPeek && (a >= 0x100 && a <= 0x100+int(m.s) || a >= 0xF0 && a < 0x100) {
			m.bad = "poke"
		}
		m.mem[a] = v
	case a >= 0x8000:
		n := len(m.prg) >> 13
		switch m.mapper {
		case 2:
			b := int(v) % (n / 2)
			m.page[0], m.page[1] = b*2, b*2+1
		case 4:
			if a&0xE001 == 0x8000 {
				m.mreg = v
				if on := v&0x40 != 0; on != m.mode1 {
					m.mode1 = on
					m.page[0], m.page[2] = m.page[2], m.page[0]
				}
			} else if a&0xE001 == 0x8001 && m.mreg&7 >= 6 {
				w := int(m.mreg&7 - 6)
				if w == 0 && m.mode1 {
					w = 2
				}
				m.page[w] = int(v&63) % n
			} else if a >= 0xC000 {
				m.bad = "irq"
			}
		}
	case a >= 0x6000:
		m.mem[a] = v
	case a == 0x5000:
		m.mark = append(m.mark, -1)
	case a == 0x2000 || a == 0x4017 || a == 0x4015:
	default:
		m.bad = "hardware"
	}
}
func (m *model) push(v byte) { m.mem[0x100+int(m.s)] = v; m.s-- }
func (m *model) pull() byte  { m.s++; return m.mem[0x100+int(m.s)] }
func (m *model) nz(v byte)   { m.n, m.z = v&0x80 != 0, v == 0 }
func (m *model) flags() byte {
	p := byte(0x30)
	for i, b := range []bool{m.c, m.z, m.i, m.d} {
		if b {
			p |= 1 << i
		}
	}
	if m.v {
		p |= 0x40
	}
	if m.n {
		p |= 0x80
	}
	return p
}
func (m *model) setFlags(p byte) {
	m.c, m.z, m.i, m.d, m.v, m.n = p&1 != 0, p&2 != 0, p&4 != 0, p&8 != 0, p&0x40 != 0, p&0x80 != 0
}
func (m *model) add(v byte) {
	r := int(m.a) + int(v)
	if m.c {
		r++
	}
	s := int(int8(m.a)) + int(int8(v))
	if m.c {
		s++
	}
	m.v, m.c = s < -128 || s > 127, r > 255
	m.a = byte(r)
	m.nz(m.a)
}
func (m *model) cmp(r, v byte) { m.c = r >= v; m.nz(r - v) }

// ea works out an operand address. kind: 0 (zp,x) 1 zp 2 imm 3 abs 4 (zp),y 5 zp,x 6 abs,y 7 abs,x
func (m *model) ea(kind int, write, useY bool) (addr int) {
	op := func() int { m.pc++; return int(m.rd(m.pc - 1)) }
	zp := func(a int) int { return int(m.mem[a&255]) }
	cross := func(base int, idx byte) int {
		r := (base + int(idx)) & 0xFFFF
		if write {
			m.cyc++
		} else if base&0xFF00 != r&0xFF00 {
			m.cross++
		}
		return r
	}
	switch kind {
	case 0:
		p := op() + int(m.x)
		m.cyc += 6
		return zp(p) | zp(p+1)<<8
	case 1:
		m.cyc += 3
		return op()
	case 2:
		m.cyc += 2
		m.pc++
		return m.pc - 1
	case 3:
		m.cyc += 4
		l := op()
		return l | op()<<8
	case 4:
		p := op()
		m.cyc += 5
		return cross(zp(p)|zp(p+1)<<8, m.y)
	case 5:
		m.cyc += 4
		if useY {
			return (op() + int(m.y)) & 255
		}
		return (op() + int(m.x)) & 255
	}
	l := op()
	b := l | op()<<8
	m.cyc += 4
	if kind == 6 || useY {
		return cross(b, m.y)
	}
	return cross(b, m.x)
}

func (m *model) step() {
	at := m.pc
	if at < 0x8000 {
		m.bad = "ran RAM"
		return
	}
	m.executed[m.phys(at)] = true
	op := m.rd(m.pc)
	m.pc++
	sh := func(o int, v byte) byte { // asl rol lsr ror
		var r byte
		switch o {
		case 0, 1:
			r = v << 1
			if o == 1 && m.c {
				r |= 1
			}
			m.c = v&0x80 != 0
		default:
			r = v >> 1
			if o == 3 && m.c {
				r |= 0x80
			}
			m.c = v&1 != 0
		}
		return r
	}
	alu := func(o int, v byte) {
		switch o {
		case 0:
			m.a |= v
			m.nz(m.a)
		case 1:
			m.a &= v
			m.nz(m.a)
		case 2:
			m.a ^= v
			m.nz(m.a)
		case 3:
			m.add(v)
		case 5:
			m.a = v
			m.nz(v)
		case 6:
			m.cmp(m.a, v)
		case 7:
			m.add(^v)
		}
	}
	aaa, bbb, cc := int(op>>5), int(op>>2&7), op&3
	branch := func(take bool) {
		o := int(int8(m.rd(m.pc)))
		m.pc++
		m.cyc += 2
		if take {
			t := m.pc + o
			m.cyc++
			if t&0xFF00 != m.pc&0xFF00 {
				m.cyc++
			}
			m.pc = t
		}
	}
	switch op { // the ones that don't fit the grid
	case 0x20:
		l := int(m.rd(m.pc)) | int(m.rd(m.pc+1))<<8
		m.returns[m.pc+2] = true
		m.push(byte((m.pc + 1) >> 8))
		m.push(byte(m.pc + 1))
		m.pc = l
		m.cyc += 6
		return
	case 0x60:
		l := int(m.pull())
		m.pc = (l | int(m.pull())<<8) + 1
		m.cyc += 6
		if !m.returns[m.pc] {
			m.jumped()
		}
		return
	case 0x4C:
		m.pc = int(m.rd(m.pc)) | int(m.rd(m.pc+1))<<8
		m.cyc += 3
		return
	case 0x6C:
		p := int(m.rd(m.pc)) | int(m.rd(m.pc+1))<<8
		m.pc = int(m.rd(p)) | int(m.rd(p&0xFF00|(p+1)&0xFF))<<8
		m.cyc += 5
		m.jumped()
		return
	case 0x08:
		m.push(m.flags())
		m.cyc += 3
		return
	case 0x28:
		m.setFlags(m.pull())
		m.cyc += 4
		return
	case 0x48:
		m.push(m.a)
		m.cyc += 3
		return
	case 0x68:
		m.a = m.pull()
		m.nz(m.a)
		m.cyc += 4
		return
	case 0x00, 0x40:
		m.bad = "brk/rti"
		return
	}
	imp := true
	switch op {
	case 0x88:
		m.y--
		m.nz(m.y)
	case 0xA8:
		m.y = m.a
		m.nz(m.y)
	case 0xC8:
		m.y++
		m.nz(m.y)
	case 0xE8:
		m.x++
		m.nz(m.x)
	case 0x18, 0x38:
		m.c = op == 0x38
	case 0x58, 0x78:
		m.i = op == 0x78
	case 0x98:
		m.a = m.y
		m.nz(m.a)
	case 0xB8:
		m.v = false
	case 0xD8, 0xF8:
		m.d = op == 0xF8
	case 0x8A:
		m.a = m.x
		m.nz(m.a)
	case 0x9A:
		m.s = m.x
	case 0xAA:
		m.x = m.a
		m.nz(m.x)
	case 0xBA:
		m.x = m.s
		m.nz(m.x)
	case 0xCA:
		m.x--
		m.nz(m.x)
	case 0xEA, 0x1A, 0x3A, 0x5A, 0x7A, 0xDA, 0xFA:
	default:
		imp = false
	}
	if imp {
		m.cyc += 2
		return
	}
	switch {
	case op&0x1F == 0x10:
		f := []bool{m.n, m.v, m.c, m.z}[op>>6]
		branch(f == (op&0x20 != 0))
	case cc == 1 && op != 0x89:
		if aaa == 4 {
			m.wr(m.ea(bbb, true, false), m.a)
		} else {
			alu(aaa, m.rd(m.ea(bbb, false, false)))
		}
	case cc == 2 && bbb == 2 && aaa < 4:
		m.a = sh([]int{0, 1, 2, 3}[aaa], m.a)
		m.nz(m.a)
		m.cyc += 2
	case cc == 2 && (bbb == 1 || bbb == 3 || bbb == 5 || bbb == 7 || op == 0xA2) && op != 0x9E:
		switch aaa {
		case 4:
			m.wr(m.ea(bbb, bbb == 7, true), m.x)
		case 5:
			k := bbb
			if op == 0xA2 {
				k = 2
			}
			m.x = m.rd(m.ea(k, false, true))
			m.nz(m.x)
		default:
			e := m.ea(bbb, true, false)
			m.cyc += 2
			v := m.rd(e)
			if aaa < 4 {
				v = sh(aaa, v)
			} else if aaa == 6 {
				v--
			} else {
				v++
			}
			m.nz(v)
			m.wr(e, v)
		}
	case cc == 0 && (bbb == 1 || bbb == 3 || bbb == 5 || bbb == 7 || bbb == 0 && aaa >= 5):
		k := bbb
		if bbb == 0 {
			k = 2
		}
		switch {
		case aaa == 1 && (bbb == 1 || bbb == 3):
			v := m.rd(m.ea(k, false, false))
			m.z, m.n, m.v = v&m.a == 0, v&0x80 != 0, v&0x40 != 0
		case aaa == 4 && bbb != 7:
			m.wr(m.ea(k, false, false), m.y)
		case aaa == 5:
			m.y = m.rd(m.ea(k, false, false))
			m.nz(m.y)
		case aaa >= 6 && bbb != 5 && bbb != 7:
			r := m.y
			if aaa == 7 {
				r = m.x
			}
			m.cmp(r, m.rd(m.ea(k, false, false)))
		default: // unofficial NOP with an operand
			if op == 0x9C {
				m.bad = "opcode"
			}
			m.rd(m.ea(k, false, false))
		}
	case cc == 3 && bbb != 2:
		switch aaa {
		case 4:
			if bbb == 4 || bbb >= 6 {
				m.bad = "opcode"
				return
			}
			m.wr(m.ea(bbb, false, true), m.a&m.x)
		case 5:
			if op == 0xBB {
				m.bad = "opcode"
				return
			}
			m.a = m.rd(m.ea(bbb, false, true))
			m.x = m.a
			m.nz(m.a)
		default:
			e := m.ea(bbb, true, false)
			m.cyc += 2
			v := m.rd(e)
			if aaa < 4 {
				v = sh(aaa, v)
				alu([]int{0, 1, 2, 3}[aaa], v)
			} else if aaa == 6 {
				v--
				m.cmp(m.a, v)
			} else {
				v++
				m.add(^v)
			}
			m.wr(e, v)
		}
	case cc == 3 && bbb == 2 && op != 0x8B && op != 0xAB:
		v := m.rd(m.pc)
		m.pc++
		m.cyc += 2
		switch op {
		case 0x0B, 0x2B:
			m.a &= v
			m.nz(m.a)
			m.c = m.n
		case 0x4B:
			m.a &= v
			m.c = m.a&1 != 0
			m.a >>= 1
			m.nz(m.a)
		case 0x6B:
			m.a &= v
			m.a >>= 1
			if m.c {
				m.a |= 0x80
			}
			m.nz(m.a)
			m.c = m.a&0x40 != 0
			m.v = (m.a>>6^m.a>>5)&1 != 0
		case 0xCB:
			t := m.a & m.x
			m.c = t >= v
			m.x = t - v
			m.nz(m.x)
		case 0xEB:
			m.add(^v)
		}
	default:
		m.bad = "opcode"
	}
}

func (m *model) jumped() {
	if m.pc >= 0x8000 {
		m.jumps = append(m.jumps, Seed{Phys: m.phys(m.pc), Addr: m.pc})
	}
}

func (m *model) run(end, limit int) bool {
	for m.bad == "" && m.pc != end {
		k := len(m.mark)
		c, x := m.cyc, m.cross
		m.step()
		if len(m.mark) > k { // time is compared from the end of the instruction after the marker
			m.step()
			m.mark[k] = m.cyc
			m.markX = append(m.markX, m.cross)
		}
		_, _ = c, x
		if m.cyc > limit {
			m.bad = "too long"
		}
	}
	return m.bad == ""
}
