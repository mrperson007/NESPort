package main

import (
	"fmt"
	"strings"
)

var ioNames = map[int]string{0x2000: "PPU_CTRL", 0x2001: "PPU_MASK", 0x2002: "PPU_STATUS", 0x2003: "OAM_ADDR", 0x2004: "OAM_DATA", 0x2005: "PPU_SCROLL", 0x2006: "PPU_ADDR", 0x2007: "PPU_DATA",
	0x4000: "SQ1_VOL", 0x4001: "SQ1_SWEEP", 0x4002: "SQ1_LO", 0x4003: "SQ1_HI", 0x4004: "SQ2_VOL", 0x4005: "SQ2_SWEEP", 0x4006: "SQ2_LO", 0x4007: "SQ2_HI", 0x4008: "TRI_LINEAR", 0x400A: "TRI_LO", 0x400B: "TRI_HI",
	0x400C: "NOISE_VOL", 0x400E: "NOISE_LO", 0x400F: "NOISE_HI", 0x4010: "DMC_FREQ", 0x4011: "DMC_RAW", 0x4012: "DMC_START", 0x4013: "DMC_LEN", 0x4014: "OAM_DMA", 0x4015: "SND_CHN", 0x4016: "JOYPAD1", 0x4017: "JOYPAD2"}

// cond is a C test for a flag, plus what must stay unchanged for the test to remain true.
// deps letters: A X Y S registers, M memory, t the scratch variable.
type cond struct{ yes, no, deps string }

type lifter struct {
	p     *Prog
	raw   bool // spare code: no names, all flags stored
	vars  map[int]bool
	arrs  map[int]bool
	datas map[int]int // CPU address -> phys
	last  bool        // this instruction ends its block, so an interrupt check follows it
	dyn   string      // set for RAM routines: where this instruction sits, so operands are read live
	paid  int         // cycles already charged for fetching this instruction (code run from chip registers)
}

func (l *lifter) varName(a int) string {
	a &= 0x7FF
	if l.raw {
		return fmt.Sprintf("ram[0x%02X]", a)
	}
	l.vars[a] = true
	return l.name(a, "var")
}
func (l *lifter) name(a int, pre string) string {
	if n := l.p.Names[fmt.Sprintf("%04X", a)]; n != "" {
		if pre == "arr" {
			return n + "_list"
		}
		return n
	}
	if n := l.p.Auto[a]; n != "" && pre != "data" {
		if table := strings.HasPrefix(n, "sprite_"); table && pre == "var" {
			return n + "_0"
		} else if !table && pre == "arr" {
			return n + "_list"
		}
		return n
	}
	return fmt.Sprintf("%s_%04x", pre, a)
}

// read returns a C expression for the operand, whether it can be evaluated more than once, and its deps.
func (l *lifter) read(in *Ins) (e string, pure bool, deps string) {
	a := in.Arg
	if l.dyn != "" && in.Op.Mode == "imm" {
		return "OP1(" + l.dyn + ")", false, ""
	}
	if l.dyn != "" && indexed(in) {
		b, i := l.base(in)
		return "read_idx(" + b + ", " + i + ")", false, ""
	}
	if l.dyn != "" && in.Op.Mode != "acc" {
		return "mem_read(" + l.dynAddr(in) + ")", false, ""
	}
	idx := func(r string) (string, bool, string) {
		if a <= 0x0700 {
			if l.raw {
				return fmt.Sprintf("ram[0x%03X + %s]", a, r), true, "M" + r
			}
			l.arrs[a] = true
			return fmt.Sprintf("%s[%s]", l.name(a, "arr"), r), true, "M" + r
		}
		if !l.raw && a >= 0x8000 && a+255 <= 0xFFFF {
			if pg, sure := l.p.Rom.fixed((a >> 13) & 3); sure {
				ph := pg<<13 | a&0x1FFF
				if ph+255 < len(l.p.Rom.Prg) {
					l.datas[a] = ph
					return fmt.Sprintf("%s[%s]", l.name(a, "data"), r), true, r
				}
			}
		}
		return fmt.Sprintf("read_idx(0x%04X, %s)", a, r), false, ""
	}
	switch in.Op.Mode {
	case "acc":
		return "A", true, "A"
	case "imm":
		return fmt.Sprintf("0x%02X", a), true, ""
	case "zp":
		return l.varName(a), true, "M"
	case "zpx":
		return fmt.Sprintf("ZP(0x%02X + X)", a), true, "MX"
	case "zpy":
		return fmt.Sprintf("ZP(0x%02X + Y)", a), true, "MY"
	case "abs":
		if a < 0x2000 {
			return l.varName(a), true, "M"
		}
		if a < 0x4018 {
			n := ioNames[a]
			if a < 0x4000 {
				n = ioNames[0x2000|a&7]
			}
			if n == "" {
				n = fmt.Sprintf("0x%04X", a)
			}
			return "io_read(" + n + ")", false, ""
		}
		if a >= 0x8000 && !l.raw {
			if pg, sure := l.p.Rom.fixed((a >> 13) & 3); sure {
				l.datas[a] = pg<<13 | a&0x1FFF
				return l.name(a, "data") + "[0]", true, ""
			}
		}
		return fmt.Sprintf("mem_read(0x%04X)", a), a >= 0x6000, "M"
	case "abx":
		return idx("X")
	case "aby":
		return idx("Y")
	case "izx":
		return fmt.Sprintf("mem_read(PTR(0x%02X + X))", a), false, ""
	case "izy":
		return fmt.Sprintf("read_idx(PTR(0x%02X), Y)", a), false, ""
	}
	return "0", true, ""
}

func (l *lifter) dynAddr(in *Ins) string {
	o1, o2 := "OP1("+l.dyn+")", "OP2("+l.dyn+")"
	switch in.Op.Mode {
	case "zp":
		return o1
	case "zpx":
		return "(u8)(" + o1 + " + X)"
	case "zpy":
		return "(u8)(" + o1 + " + Y)"
	case "abs":
		return o2
	case "abx":
		return "(u16)(" + o2 + " + X)"
	case "aby":
		return "(u16)(" + o2 + " + Y)"
	case "izx":
		return "PTR(" + o1 + " + X)"
	case "izy":
		return "(u16)(PTR(" + o1 + ") + Y)"
	}
	return "0"
}

func indexed(in *Ins) bool { m := in.Op.Mode; return m == "abx" || m == "aby" || m == "izy" }

// base splits an indexed operand into its starting address and index register.
func (l *lifter) base(in *Ins) (string, string) {
	b, i := fmt.Sprintf("0x%04X", in.Arg), "X"
	if l.dyn != "" {
		b = "OP2(" + l.dyn + ")"
	}
	if in.Op.Mode != "abx" {
		i = "Y"
	}
	if in.Op.Mode == "izy" {
		b = fmt.Sprintf("PTR(0x%02X)", in.Arg)
		if l.dyn != "" {
			b = "PTR(OP1(" + l.dyn + "))"
		}
	}
	return b, i
}

// pageCross is the extra cycle an indexed table read takes when it runs into the next page.
// read_idx does this by itself; "" means it can't happen or is already covered.
func (l *lifter) pageCross(in *Ins) string {
	if l.dyn != "" || !(in.Op.Mode == "abx" || in.Op.Mode == "aby") || in.Arg&0xFF == 0 {
		return ""
	}
	switch in.Op.Name {
	case "lda", "ldx", "ldy", "lax", "and", "ora", "eor", "adc", "sbc", "cmp", "nop":
	default:
		return ""
	}
	if e, _, _ := l.read(in); strings.HasPrefix(e, "read_idx") {
		return ""
	}
	_, i := l.base(in)
	return fmt.Sprintf("PX(0x%02X, %s);", in.Arg&0xFF, i)
}

// readRMW and oldWrite cover read-modify-write instructions, which read early when indexed and write the old value back first.
func (l *lifter) readRMW(in *Ins) string {
	if indexed(in) {
		b, i := l.base(in)
		return "read_rmw(" + b + ", " + i + ")"
	}
	e, _, _ := l.read(in)
	return e
}
func (l *lifter) oldWrite(in *Ins) []string {
	if l.dyn == "" && in.Op.Len == 3 && in.Arg >= 0x8000 { // rmw does both writes
		return nil
	}
	if m := in.Op.Mode; m == "zp" || m == "zpx" || m == "zpy" || l.dyn == "" && m == "abs" && (in.Arg < 0x2000 || in.Arg >= 0x4018 && in.Arg < 0x8000) {
		return nil
	}
	return []string{l.write(in, "t")}
}

// lvalue reports whether the operand is plain RAM (or A) that C can assign to directly.
func lvalue(in *Ins) bool {
	switch in.Op.Mode {
	case "acc", "zp", "zpx", "zpy":
		return true
	case "abs":
		return in.Arg < 0x2000
	case "abx", "aby":
		return in.Arg <= 0x700
	}
	return false
}
func (l *lifter) write(in *Ins, val string) string {
	if indexed(in) && (l.dyn != "" || !lvalue(in)) && (l.dyn != "" || in.Op.Mode == "izy" || in.Arg < 0x8000 || in.Arg+255 > 0xFFFF) {
		b, i := l.base(in)
		if n := in.Op.Name; n[:2] != "st" {
			return "mem_write((u16)(" + b + " + " + i + "), " + val + ");"
		}
		return "write_idx(" + b + ", " + i + ", " + val + ");"
	}
	if l.dyn != "" {
		return "mem_write(" + l.dynAddr(in) + ", " + val + ");"
	}
	if lvalue(in) {
		e, _, _ := l.read(in)
		return e + " = " + val + ";"
	}
	e, _, _ := l.read2(in)
	if m := l.p.Rom.Mapper; in.Op.Len == 3 && (in.Arg >= 0x8000 || m == 79 && in.Arg >= 0x4020 && in.Arg < 0x6000 || m == 5 && in.Arg >= 0x5000 && in.Arg < 0x6000) {
		_, sure := l.p.Rom.fixed((in.Addr >> 13) & 3)
		next := fmt.Sprintf("0x%04X", in.Next())
		if l.raw {
			sure = false
			next = fmt.Sprintf("(u16)(w + 0x%04X)", in.Next()-(in.Addr&0xE000))
		}
		if !sure {
			return fmt.Sprintf("BANK_WRITE(%s, %s, %s);", e, val, next)
		}
		return fmt.Sprintf("mapper_write(%s, %s);", e, val)
	}
	if in.Op.Mode == "abs" && in.Arg < 0x4018 {
		return fmt.Sprintf("io_write(%s, %s);", e, val)
	}
	return fmt.Sprintf("mem_write(%s, %s);", e, val)
}

// rmw writes back the result of a read-modify-write instruction. Cartridges see the old value written first.
func (l *lifter) rmw(in *Ins, val string) string {
	w := l.write(in, val)
	if in.Arg < 0x8000 || in.Op.Len != 3 || l.dyn != "" {
		return w
	}
	addr, _, _ := l.read2(in)
	old := "mem_read(" + addr + ")"
	w = strings.Replace(w, "BANK_WRITE("+addr+", ", "BANK_RMW("+addr+", "+old+", ", 1)
	return strings.Replace(w, "mapper_write("+addr+", ", "mapper_rmw("+addr+", "+old+", ", 1)
}

// read2 returns just the address expression.
func (l *lifter) read2(in *Ins) (string, bool, string) {
	a := in.Arg
	switch in.Op.Mode {
	case "abs":
		n := ioNames[a]
		if a >= 0x2000 && a < 0x4000 {
			n = ioNames[0x2000|a&7]
		}
		if n == "" {
			n = fmt.Sprintf("0x%04X", a)
		}
		return n, true, ""
	case "abx":
		return fmt.Sprintf("(u16)(0x%04X + X)", a), true, ""
	case "aby":
		return fmt.Sprintf("(u16)(0x%04X + Y)", a), true, ""
	case "izx":
		return fmt.Sprintf("PTR(0x%02X + X)", a), true, ""
	case "izy":
		return fmt.Sprintf("(u16)(PTR(0x%02X) + Y)", a), true, ""
	}
	return "0", true, ""
}

// touchesHW is true when the instruction talks to a chip, so the clock must be exact there.
func touchesHW(in *Ins) bool {
	if in.Op.Len != 3 || in.Op.Name == "jmp" || in.Op.Name == "jsr" {
		return false
	}
	if in.Arg >= 0x2000 && in.Arg < 0x4018 {
		return true
	}
	if in.Arg >= 0x5000 && in.Arg < 0x6000 { // cartridge chip registers
		return true
	}
	return in.Arg >= 0x4020 && (in.Arg >= 0x8000 || in.Arg < 0x6000) && (in.Op.Name[:2] == "st" || in.Op.Name == "sax" || in.Op.Name == "inc" || in.Op.Name == "dec" ||
		in.Op.Name == "asl" || in.Op.Name == "lsr" || in.Op.Name == "rol" || in.Op.Name == "ror")
}

type state struct {
	fl [4]*cond // Z N C V as testable expressions
	k  int      // known carry: 0, 1 or -1
}

func (s *state) kill(deps string) {
	for i, c := range s.fl {
		if c != nil && strings.ContainsAny(c.deps, deps) {
			s.fl[i] = nil
		}
	}
}
func isZero(e, deps string) *cond { return &cond{e + " == 0", e + " != 0", deps} }
func isNeg(e, deps string) *cond  { return &cond{e + " >= 0x80", e + " < 0x80", deps} }

// lift translates one instruction. need says which flags must be left in the real flag variables.
func (l *lifter) lift(in *Ins, need int, s *state) (out []string) {
	emit := func(f string, a ...any) { out = append(out, fmt.Sprintf(f, a...)) }
	zn := func(e string) {
		switch need & 3 {
		case 3:
			emit("zr = ng = %s;", e)
		case fZ:
			emit("zr = %s;", e)
		case fN:
			emit("ng = %s;", e)
		}
	}
	setZN := func(e, deps string) { s.fl[0], s.fl[1] = isZero(e, deps), isNeg(e, deps) }
	carry := "carry"
	if s.k >= 0 {
		carry = fmt.Sprint(s.k)
	}
	name := in.Op.Name
	reg := ""
	switch name {
	case "lda", "sta", "cmp":
		reg = "A"
	case "ldx", "stx", "cpx", "inx", "dex":
		reg = "X"
	case "ldy", "sty", "cpy", "iny", "dey":
		reg = "Y"
	}
	defer func() {
		if x := l.pageCross(in); x != "" {
			if len(out) > 0 {
				out[len(out)-1] += " " + x
			} else {
				out = []string{x}
			}
		}
		if flagDef(in)&fC != 0 && name != "clc" && name != "sec" {
			s.k = -1
		}
	}()
	// stable gives an operand expression that is safe to mention more than once
	stable := func() (string, string) {
		e, pure, d := l.read(in)
		if pure {
			return e, d
		}
		emit("t = %s;", e)
		s.kill("t")
		return "t", "t"
	}
	ud := in.Op.Unofficial && name != "nop" && name != "lax" && name != "sax" && name != "sbc" && name != "shx" && name != "shy" && name != "ahx" && name != "tas"
	if ud {
		need = 15
	}
	switch name {
	case "lda", "ldx", "ldy":
		e, _, _ := l.read(in)
		emit("%s = %s;", reg, e)
		s.kill(reg)
		setZN(reg, reg)
		zn(reg)
	case "lax":
		e, _, _ := l.read(in)
		emit("A = X = %s;", e)
		s.kill("AX")
		setZN("A", "A")
		zn("A")
	case "sta", "stx", "sty":
		out = append(out, l.write(in, reg))
		s.kill("M")
	case "sax":
		out = append(out, l.write(in, "(A & X)"))
		s.kill("M")
	case "tax", "tay", "txa", "tya", "tsx":
		d, r := strings.ToUpper(name[2:3]), strings.ToUpper(name[1:2])
		emit("%s = %s;", d, r)
		s.kill(d)
		setZN(d, d)
		zn(d)
	case "txs":
		emit("S = X;")
	case "inx", "iny", "dex", "dey":
		emit("%s%s;", reg, map[byte]string{'i': "++", 'd': "--"}[name[0]])
		s.kill(reg)
		setZN(reg, reg)
		zn(reg)
	case "inc", "dec":
		if lvalue(in) && l.dyn == "" {
			e, _, d := l.read(in)
			emit("%s%s;", e, map[byte]string{'i': "++", 'd': "--"}[name[0]])
			s.kill("M")
			setZN(e, d)
			zn(e)
		} else {
			e, old := l.readRMW(in), l.oldWrite(in)
			if old == nil {
				emit("t = %s %s 1;", e, map[byte]string{'i': "+", 'd': "-"}[name[0]])
			} else {
				emit("t = %s;", e)
				out = append(out, old...)
				emit("t%s;", map[byte]string{'i': "++", 'd': "--"}[name[0]])
			}
			zn("t") // before the write, which may switch banks and leave
			out = append(out, l.rmw(in, "t"))
			s.kill("Mt")
			setZN("t", "t")
		}
	case "asl", "lsr", "rol", "ror":
		e, _, d := l.read(in)
		lv := lvalue(in) && (l.dyn == "" || in.Op.Mode == "acc")
		if !lv {
			emit("t = %s;", l.readRMW(in))
			out = append(out, l.oldWrite(in)...)
			e, d = "t", "t"
		}
		c := need&fC != 0
		left := name == "asl" || name == "rol"
		bit := e + " & 1"
		if left {
			bit = e + " >> 7"
		}
		switch name {
		case "asl", "lsr":
			if c {
				emit("carry = %s;", bit)
			}
			emit("%s %s= 1;", e, map[bool]string{true: "<<", false: ">>"}[left])
		default:
			sh := fmt.Sprintf("%s = (u8)(%s << 1 | %s);", e, e, carry)
			if !left {
				sh = fmt.Sprintf("%s = (u8)(%s >> 1 | %s << 7);", e, e, carry)
			}
			if c && s.k < 0 {
				emit("%s(%s);", strings.ToUpper(name), e)
			} else if c {
				emit("%s_WITH(%s, %s);", strings.ToUpper(name), e, carry)
			} else {
				emit("%s", sh)
			}
		}
		if !lv {
			zn(e)
			out = append(out, l.rmw(in, "t"))
			s.kill("Mt")
		} else if in.Op.Mode == "acc" {
			s.kill("A")
		} else {
			s.kill("M")
		}
		s.fl[2] = nil
		setZN(e, d)
		if lv {
			zn(e)
		}
	case "and", "ora", "eor":
		e, _, _ := l.read(in)
		emit("A %s= %s;", map[string]string{"and": "&", "ora": "|", "eor": "^"}[name], e)
		s.kill("A")
		setZN("A", "A")
		zn("A")
	case "adc", "sbc":
		e, _, _ := l.read(in)
		if need&(fC|fV) != 0 {
			emit("A = %s(A, %s, %s);", name, e, carry)
		} else if name == "adc" {
			emit("A += %s%s;", e, map[int]string{0: "", 1: " + 1", -1: " + carry"}[s.k])
		} else {
			emit("A -= %s%s;", e, map[int]string{1: "", 0: " + 1", -1: " + !carry"}[s.k])
		}
		s.kill("A")
		s.fl[2], s.fl[3] = nil, nil
		setZN("A", "A")
		zn("A")
	case "cmp", "cpx", "cpy":
		e, d := stable()
		s.fl[0] = &cond{reg + " == " + e, reg + " != " + e, reg + d}
		s.fl[1] = &cond{"(u8)(" + reg + " - " + e + ") >= 0x80", "(u8)(" + reg + " - " + e + ") < 0x80", reg + d}
		s.fl[2] = &cond{reg + " >= " + e, reg + " < " + e, reg + d}
		if need&fC != 0 {
			emit("carry = %s >= %s;", reg, e)
		}
		zn("(u8)(" + reg + " - " + e + ")")
	case "bit":
		e, d := stable()
		s.fl[0] = &cond{"(A & " + e + ") == 0", "(A & " + e + ") != 0", "A" + d}
		s.fl[1] = isNeg(e, d)
		s.fl[3] = &cond{e + " & 0x40", "!(" + e + " & 0x40)", d}
		if need&fV != 0 {
			emit("overflow = (%s >> 6) & 1;", e)
		}
		if need&fN != 0 {
			emit("ng = %s;", e)
		}
		if need&fZ != 0 {
			emit("zr = A & %s;", e)
		}
	case "clc", "sec":
		s.k = map[string]int{"clc": 0, "sec": 1}[name]
		s.fl[2] = nil
		if need&fC != 0 {
			emit("carry = %d;", s.k)
		}
	case "clv":
		s.fl[3] = nil
		if need&fV != 0 {
			emit("overflow = 0;")
		}
	case "cld", "sed":
		emit("nes.d = %d;", map[string]int{"cld": 0, "sed": 1}[name])
	case "sei":
		if l.last {
			emit("LATE_I; nes.i = 1;")
		} else {
			emit("nes.i = 1;")
		}
	case "cli":
		if l.last {
			emit("LATE_I;")
		}
		emit("nes.i = 0; nes.next_event = 0;")
	case "pha":
		emit("push(A);")
		s.kill("M")
	case "pla":
		emit("A = pop();")
		s.kill("A")
		setZN("A", "A")
		zn("A")
	case "php":
		emit("push(get_p() | 0x10);")
		s.kill("M")
	case "plp":
		if l.last {
			emit("LATE_I;")
		}
		emit("set_p(pop());")
		s.fl = [4]*cond{}
	case "nop":
		if e, pure, _ := l.read(in); !pure && in.Op.Len == 3 {
			emit("%s;", e)
		}
	case "dcp", "isb", "slo", "rla", "sre", "rra":
		if e, _, _ := l.read(in); lvalue(in) && l.dyn == "" {
			emit("t = %s;", e)
		} else {
			emit("t = %s;", l.readRMW(in))
			out = append(out, l.oldWrite(in)...)
		}
		switch name {
		case "dcp":
			emit("t--; carry = A >= t; zr = ng = (u8)(A - t);")
		case "isb":
			emit("t++; A = sbc(A, t, carry); zr = ng = A;")
		case "slo":
			emit("carry = t >> 7; t <<= 1; A |= t; zr = ng = A;")
		case "rla":
			emit("{ u8 out = t >> 7; t = (u8)(t << 1 | carry); carry = out; A &= t; zr = ng = A; }")
		case "sre":
			emit("carry = t & 1; t >>= 1; A ^= t; zr = ng = A;")
		case "rra":
			emit("{ u8 out = t & 1; t = (u8)(t >> 1 | carry << 7); A = adc(A, t, out); zr = ng = A; }")
		}
		out = append(out, l.write(in, "t"))
		s.fl = [4]*cond{}
	case "anc", "alr", "arr", "axs", "xaa":
		e, _, _ := l.read(in) // live when the instruction sits in RAM
		switch name {
		case "anc":
			emit("A &= %s; carry = A >> 7; zr = ng = A;", e)
		case "alr":
			emit("A &= %s; carry = A & 1; A >>= 1; zr = ng = A;", e)
		case "arr":
			emit("A = (u8)((A & %s) >> 1 | carry << 7); carry = (A >> 6) & 1; overflow = ((A >> 6) ^ (A >> 5)) & 1; zr = ng = A;", e)
		case "axs":
			emit("t = %s; carry = (A & X) >= t; X = (u8)((A & X) - t); zr = ng = X;", e)
		case "xaa": // unstable on the real chip; this is what most of them do
			emit("A = (u8)((A | 0xEE) & X & %s); zr = ng = A;", e)
		}
		s.fl = [4]*cond{}
	case "shx", "shy", "ahx", "tas": // the chip ANDs the value with the address's high byte + 1
		b, i := l.base(in)
		r := map[string]string{"shx": "X", "shy": "Y", "ahx": "(A & X)", "tas": "(A & X)"}[name]
		if name == "tas" {
			emit("S = A & X;")
		}
		emit("{ u16 b = %s, to = (u16)(b + %s); t = %s & (u8)((b >> 8) + 1); idle_read(b, %s); if ((b ^ to) & 0xFF00) to = (u16)(t << 8 | (to & 0xFF)); mem_write(to, t); }", b, i, r, i)
		s.kill("Mt")
	case "las":
		e, _, _ := l.read(in)
		emit("A = X = S = %s & S; zr = ng = A;", e)
		s.fl = [4]*cond{}
	}
	return
}

var flagIdx = map[string]int{"beq": 0, "bne": 0, "bmi": 1, "bpl": 1, "bcs": 2, "bcc": 2, "bvs": 3, "bvc": 3}
var storedFlag = [4]cond{{"zr == 0", "zr != 0", ""}, {"ng >= 0x80", "ng < 0x80", ""}, {"carry", "!carry", ""}, {"overflow", "!overflow", ""}}

func branchCond(in *Ins, s *state) (yes, no string) {
	i := flagIdx[in.Op.Name]
	c := &storedFlag[i]
	if s != nil && s.fl[i] != nil {
		c = s.fl[i]
	}
	switch in.Op.Name {
	case "beq", "bmi", "bcs", "bvs":
		return c.yes, c.no
	}
	return c.no, c.yes
}

func takenCost(in *Ins) int {
	if (in.Arg^in.Next())&0xFF00 != 0 {
		return 2
	}
	return 1
}

// body turns a block's straight-line part into C and returns the branch test, if it ends in one.
func (l *lifter) body(p *Prog, b *Block) (lines []string, first int, yes, no string) {
	n := len(b.Ins)
	scratch := *l
	scratch.vars, scratch.arrs, scratch.datas = map[int]bool{}, map[int]bool{}, map[int]int{}
	st := state{k: -1}
	known := make([]int, n)
	for i := range b.Ins {
		known[i] = st.k
		scratch.lift(&b.Ins[i], 0, &st)
	}
	live := p.liveOut(b)
	last := &b.Ins[n-1]
	if last.IsBranch() && st.fl[flagIdx[last.Op.Name]] == nil {
		live |= 1 << flagIdx[last.Op.Name]
	}
	need := make([]int, n)
	for i := n - 1; i >= 0; i-- {
		in := &b.Ins[i]
		if in.IsBranch() || in.Op.Name == "jmp" || in.Op.Name == "jsr" {
			continue
		}
		need[i] = live & flagDef(in)
		u := flagUse(in)
		if u == fC && known[i] >= 0 && !(in.Op.Unofficial && in.Op.Name != "sbc") {
			u = 0
		}
		live = live&^flagDef(in) | u
	}
	st = state{k: -1}
	acc := 0 // cycles not yet charged; the clock has to be exact whenever a chip is touched
	first = -1
	charge := func() {
		if first < 0 {
			first = acc
		} else if acc > 0 {
			lines = append(lines, fmt.Sprintf("T(%d);", acc))
		}
		acc = 0
	}
	for i := range b.Ins {
		in := &b.Ins[i]
		acc += in.Op.Cyc
		if in.IsBranch() { // charged as taken; the path that falls through gives the extra back
			acc += takenCost(in)
		}
		if touchesHW(in) {
			charge()
		}
		l.last = i == n-1
		lines = append(lines, l.lift(in, need[i], &st)...)
		l.last = false
		if p.Wrote[in.Phys] {
			charge()
			lines = append(lines, "WROTE;")
		}
		if in.IsBranch() && p.Slow[in.Phys] && takenCost(in) == 1 {
			lines = append(lines, "nes.branch_at = nes.cyc;")
		}
	}
	charge()
	if last.IsBranch() {
		yes, no = branchCond(last, &st)
	}
	return
}
