package main

import (
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"
)

func cString(s string) string {
	var b strings.Builder
	for _, c := range []byte(s) {
		if c == '"' || c == '\\' || c < 32 || c > 126 {
			fmt.Fprintf(&b, "\\%03o", c)
		} else {
			b.WriteByte(c)
		}
	}
	return b.String()
}
func bytesC(d []byte) string {
	var b strings.Builder
	for i, v := range d {
		if i%32 == 0 && i > 0 {
			b.WriteByte('\n')
		}
		fmt.Fprintf(&b, "%d,", v)
	}
	return b.String()
}

func (p *Prog) writeC(dir, title string) error {
	l := &lifter{p: p, vars: map[int]bool{}, arrs: map[int]bool{}, datas: map[int]int{}}
	p.settleBranches()
	p.autoNames()
	p.findCallers()
	var g strings.Builder
	fmt.Fprintf(&g, "/* %s - translated from 6502 machine code by NESPort.\n   Names like var_0021 are guesses from addresses; put better ones in names.txt and build again. */\n#include \"vars.h\"\n\n", strings.ReplaceAll(title, "*/", ""))
	for _, f := range p.Funcs {
		p.emitFunc(l, f, &g)
	}
	var v strings.Builder
	v.WriteString("/* Memory and data used by the game. var_ = one byte of RAM, arr_ = a RAM table, data_ = a table in the cartridge. */\n#include \"game.h\"\n\n")
	keys := func(m map[int]bool) (k []int) {
		for a := range m {
			k = append(k, a)
		}
		sort.Ints(k)
		return
	}
	for _, a := range keys(l.vars) {
		fmt.Fprintf(&v, "#define %s ram[0x%03X]\n", l.name(a, "var"), a)
	}
	v.WriteByte('\n')
	for _, a := range keys(l.arrs) {
		fmt.Fprintf(&v, "#define %s (ram + 0x%03X)\n", l.name(a, "arr"), a)
	}
	v.WriteByte('\n')
	var ds []int
	for a := range l.datas {
		ds = append(ds, a)
	}
	sort.Ints(ds)
	for _, a := range ds {
		fmt.Fprintf(&v, "#define %s (prg + 0x%05X)\n", l.name(a, "data"), l.datas[a])
	}
	v.WriteByte('\n')
	for _, f := range p.Funcs {
		fmt.Fprintf(&v, "void %s(void);\n", f.Name)
	}

	var d strings.Builder
	r := p.Rom
	fmt.Fprintf(&d, "/* Cartridge data and the table that maps addresses to functions. */\n#include \"nes.h\"\nconst int prg_size = %d, chr_size = %d, mapper_id = %d, mirror_mode = %d, has_battery = %d, pal_mode = %d;\nconst int submapper = %d, wram_size = %d, mmc3a = %d;\nconst char game_title[] = \"%s\";\n", len(r.Prg), len(r.Chr), r.Mapper, r.Mirror, b2i(r.Battery), b2i(r.Pal), r.Submapper, r.Wram, b2i(r.Mmc3a), cString(title))
	fmt.Fprintf(&d, "u8 prg[] = {\n%s};\nconst u8 chr_rom[] = {\n%s0};\n", bytesC(r.Prg), bytesC(r.Chr))
	for _, f := range p.Funcs {
		fmt.Fprintf(&d, "void %s(void);\n", f.Name)
	}
	d.WriteString("const Entry entries[] = {\n")
	n := 0
	for _, f := range p.Funcs {
		for _, b := range f.Blocks {
			if b.Head {
				fmt.Fprintf(&d, "{0x%05X, 0x%04X, %s},\n", b.Phys, b.Addr, f.Name)
				n++
			}
		}
	}
	fmt.Fprintf(&d, "};\nconst int n_entries = %d;\n", n)
	for i := 0; i < r.Pages; i++ {
		fmt.Fprintf(&d, "void spare_%02x(void);\n", i)
	}
	d.WriteString("const Fn spare_pages[] = {")
	for i := 0; i < r.Pages; i++ {
		fmt.Fprintf(&d, "spare_%02x,", i)
	}
	d.WriteString("};\n")
	if err := os.MkdirAll(dir, 0o755); err != nil {
		return err
	}
	for name, s := range map[string]string{"game.c": g.String(), "vars.h": v.String(), "data.c": d.String(), "spare.c": p.spare(), "ramcode.c": p.ramCode()} {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(s), 0o644); err != nil {
			return err
		}
	}
	return nil
}
func b2i(b bool) int {
	if b {
		return 1
	}
	return 0
}

// spare translates every other offset that could be code, one instruction at a time. It is only reached
// when the game jumps somewhere the analysis didn't predict, so the program keeps running natively.
func (p *Prog) spare() string {
	var o strings.Builder
	o.WriteString(`/* Safety net: plain translations of places the analysis could not prove are code.
   Not meant for reading - see game.c for the real thing. */
#include "game.h"
#define GO(off) do { nes.pc = (u16)(w | (off)); if (nes.cyc >= nes.next_event && interrupt(nes.pc)) return; goto L##off; } while (0)

`)
	l := &lifter{p: p, raw: true}
	for pg := 0; pg < p.Rom.Pages; pg++ {
		base := pg << 13
		used := map[int]bool{}
		type item struct {
			off  int
			text []string
		}
		var items []item
		done := map[int]bool{}
		for s := 0; s < 0x2000; s++ {
			if done[s] || !p.Valid[base+s] && p.Ins[base+s] == nil {
				continue
			}
			for q := s; ; {
				if q >= 0x2000 {
					items = append(items, item{-1, []string{fmt.Sprintf("JUMP((u16)(w + 0x%04X));", q)}})
					break
				}
				if done[q] {
					used[q] = true
					items = append(items, item{-1, []string{fmt.Sprintf("goto L0x%04X;", q)}})
					break
				}
				in, ok := decode(p.Rom.Prg, base+q, 0x8000+q)
				if !ok {
					items = append(items, item{-1, []string{fmt.Sprintf("JUMP((u16)(w + 0x%04X));", q)}})
					break
				}
				done[q] = true
				st := state{k: -1}
				t := []string{fmt.Sprintf("T(%d);", in.Op.Cyc)}
				t = append(t, l.lift(&in, 15, &st)...)
				end := true
				next := q + in.Op.Len
				switch in.Op.Name {
				case "jmp":
					if in.Op.Mode == "ind" {
						t = append(t, fmt.Sprintf("JUMP(word_wrapped(0x%04X));", in.Arg))
					} else {
						t = append(t, fmt.Sprintf("JUMP(0x%04X);", in.Arg))
					}
				case "jsr":
					t = append(t, fmt.Sprintf("CALL_BANKED(0, 0x%04X, (u16)(w + 0x%04X));", in.Arg, next))
					end = false
				case "rts":
					t = append(t, "RETURN;")
				case "rti":
					t = append(t, "RETURN_INT;")
				case "brk":
					t = append(t, fmt.Sprintf("BRK((u16)(w + 0x%04X));", q))
				default:
					end = false
					if in.IsBranch() {
						to := q + 2 + int(int8(p.Rom.Prg[base+q+1]))
						y, _ := branchCond(&in, nil)
						if to >= 0 && to < 0x2000 && (p.Valid[base+to] || p.Ins[base+to] != nil) {
							used[to] = true
							t = append(t, fmt.Sprintf("if (%s) { T(1); GO(0x%04X); }", y, to))
						} else {
							t = append(t, fmt.Sprintf("if (%s) { T(1); JUMP((u16)(w + %d)); }", y, to))
						}
					}
				}
				items = append(items, item{q, t})
				if end {
					break
				}
				q = next
			}
		}
		fmt.Fprintf(&o, "void spare_%02x(void)\n{\n    u16 w = nes.pc & 0xE000; u8 t = 0; (void)t;\n    if (nes.cyc >= nes.next_event && interrupt(nes.pc)) return;\n    switch (nes.pc & 0x1FFF) {\n    default: { char m[80]; if (!mem_read(nes.pc)) BRK(nes.pc); sprintf(m, \"The game jumped to $%%04X, which doesn't contain code.\", nes.pc); fatal(m); want_quit = 1; nes.pc = 1; return; }\n", pg)
		for _, it := range items {
			if it.off >= 0 {
				if used[it.off] {
					fmt.Fprintf(&o, "L0x%04X: ", it.off)
				}
				fmt.Fprintf(&o, "case 0x%04X: ", it.off)
			}
			o.WriteString(strings.Join(it.text, " "))
			o.WriteByte('\n')
		}
		o.WriteString("    ;}\n}\n\n")
	}
	return o.String()
}

// inIO reports whether a is chip register space, where reading an instruction's bytes has side effects.
func inIO(a int) bool { return a >= 0x2000 && a < 0x5C00 }

// ioHeader starts the function that runs code from chip registers. Each byte of an instruction is read
// exactly once, on its own cycle; like the real CPU it always reads the byte after the opcode too.
const ioHeader = `
#undef OP1
#undef OP2
#define OP1(a) o1
#define OP2(a) (u16)(o1 | o2 << 8)
#define THIRD T(1); o2 = mem_read((u16)(nes.pc + 2)) /* only three-byte instructions get this far */
void io_code(void)
{
    u8 t = 0, op, o1, o2 = 0; char h[8]; (void)t; (void)o2;
    for (;;) {
    if (nes.pc < 0x2000 || nes.pc >= 0x5C00) return;
    if (nes.cyc >= nes.next_event && interrupt(nes.pc)) return;
    T(1); op = mem_read(nes.pc); T(1); o1 = mem_read((u16)(nes.pc + 1));
`

const ioEnd = "    sprintf(h, \"%02X%02X00\", op, o1); io_unknown(h); return;\n    }\n}\n"

// ioIns translates one instruction that sits in chip registers at pc; io_code has read its first two bytes.
func (l *lifter) ioIns(in *Ins, pc, next string) string {
	l.paid = 2
	pre := ""
	if in.Op.Len == 3 {
		l.paid, pre = 3, "THIRD; "
	}
	text, _ := l.ramIns(in, pc, next)
	l.paid = 0
	return pre + text
}

const ramHeader = "#include \"game.h\"\n#define OP1(a) mem_read((a) + 1)\n#define OP2(a) (u16)(mem_read((a) + 1) | mem_read((a) + 2) << 8)\n#define IS(op) (mem_read(nes.pc) == (op))\nextern void ram_unknown(void);\nextern void io_unknown(const char *);\nvoid io_code(void);\n"

type RamCode struct {
	PC    int
	Bytes []byte
}

// ramCode translates routines the game copies into RAM. The opcodes are fixed at build time and checked
// before running; operands are read live because games like to patch them.
func (p *Prog) ramCode() string {
	var o strings.Builder
	o.WriteString("/* Routines the game builds in RAM while it runs, as found in the code or seen during test runs. */\n" + ramHeader + "\nvoid ram_code(void)\n{\n    u8 t = 0; (void)t;\n    for (;;) {\n    if (nes.pc >= 0x2000 && !IN_RAM(nes.pc)) { io_code(); return; }\n    if (nes.cyc >= nes.next_event && interrupt(nes.pc)) return;\n    switch (nes.pc) {\n")
	l := &lifter{p: p, raw: true}
	at := map[int]map[byte]string{}
	for _, r := range p.Ram {
		work := []int{r.PC}
		seen := map[int]bool{}
		for len(work) > 0 {
			a := work[len(work)-1]
			work = work[:len(work)-1]
			for a >= r.PC && a+3 <= r.PC+len(r.Bytes) && !seen[a] {
				seen[a] = true
				b := r.Bytes[a-r.PC:]
				in, ok := decode(append([]byte{}, b[:3]...), 0, a)
				if !ok {
					break
				}
				next := a + in.Op.Len
				if inIO(a) { // these bytes came off the bus one by one, so only this instruction is known
					if at[a] == nil {
						at[a] = map[byte]string{}
					}
					at[a][b[0]] = l.ioIns(&in, fmt.Sprintf("0x%04X", a), fmt.Sprintf("0x%04X", next))
					if a&^1 == 0x4016 { // the lowest bit is whatever button is held
						if in, ok = decode([]byte{b[0] ^ 1, b[1], b[2]}, 0, a); ok {
							at[a][b[0]^1] = l.ioIns(&in, fmt.Sprintf("0x%04X", a), fmt.Sprintf("0x%04X", in.Next()))
						}
					}
					break
				}
				text, end := l.ramIns(&in, fmt.Sprintf("0x%04X", a), fmt.Sprintf("0x%04X", next))
				if in.Op.Name == "jmp" && in.Op.Mode == "abs" || in.IsBranch() {
					work = append(work, in.Arg)
				}
				if at[a] == nil {
					at[a] = map[byte]string{}
				}
				at[a][b[0]] = text
				if end {
					break
				}
				a = next
			}
		}
	}
	for _, x := range append(append([]RamOp{}, p.RamOps...), p.ramBlocks()...) {
		if at[x.PC] == nil {
			at[x.PC] = map[byte]string{}
		}
		if at[x.PC][x.Op] == "" {
			in := Ins{Op: &ops[x.Op], Addr: x.PC}
			at[x.PC][x.Op], _ = l.ramIns(&in, fmt.Sprintf("0x%04X", x.PC), fmt.Sprintf("0x%04X", in.Next()))
		}
	}
	var as []int
	for a := range at {
		as = append(as, a)
	}
	sort.Ints(as)
	var io strings.Builder
	io.WriteString("\n/* The same for code run from chip registers. */" + ioHeader + "    switch (nes.pc) {\n")
	for _, a := range as {
		o, test := &o, "IS(0x%02X)"
		if inIO(a) {
			o, test = &io, "op == 0x%02X"
		}
		fmt.Fprintf(o, "    case 0x%04X:\n", a)
		var ks []int
		for k := range at[a] {
			ks = append(ks, int(k))
		}
		sort.Ints(ks)
		for _, k := range ks {
			fmt.Fprintf(o, "        if ("+test+") { %s }\n", k, at[a][byte(k)])
		}
		o.WriteString("        break;\n")
	}
	o.WriteString("    }\n    ram_unknown(); return;\n    }\n}\n")
	io.WriteString("    }\n" + ioEnd)
	o.WriteString(io.String())
	return o.String()
}

// ramBlocks: when most of the routines seen in RAM stand in the cartridge at one and the same distance, the game has copied a
// whole block of code at once (The Legend of Zelda: 5K, most enemies among it). A test run meets only part of that, so all of the
// block is translated, starting at every byte; ramCode checks the opcode before running anything, so wrong guesses do no harm.
func (p *Prog) ramBlocks() []RamOp {
	votes := map[int]int{}
	for _, r := range p.Ram {
		if len(r.Bytes) < 3 || inIO(r.PC) {
			continue
		}
		for i := 0; ; i++ {
			j := bytes.Index(p.Rom.Prg[i:], r.Bytes)
			if j < 0 {
				break
			}
			i += j
			votes[i-r.PC]++
		}
	}
	best := 0
	for d, n := range votes {
		if n > votes[best] || n == votes[best] && d < best {
			best = d
		}
	}
	if votes[best] < 32 || votes[best]*3 < len(p.Ram)*2 {
		return nil
	}
	lo, hi := 0x10000, 0
	for _, r := range p.Ram {
		if i := r.PC + best; len(r.Bytes) >= 3 && i >= 0 && i+len(r.Bytes) <= len(p.Rom.Prg) && bytes.Equal(p.Rom.Prg[i:i+len(r.Bytes)], r.Bytes) {
			lo, hi = min(lo, r.PC), max(hi, r.PC+len(r.Bytes))
		}
	}
	if hi-lo >= 0x400 { // that big: to the end of the 8K page
		hi = lo | 0x1FFF
		if lo < 0x800 {
			hi = 0x7FF
		}
	}
	var out []RamOp
	for a := lo; a <= hi && a+best < len(p.Rom.Prg); a++ {
		if op := p.Rom.Prg[a+best]; !ops[op].Unofficial && ops[op].Name != "kil" && ops[op].Name != "brk" {
			out = append(out, RamOp{a, op})
		}
	}
	return out
}

// ramIns translates one instruction that sits in RAM at pc. It reports whether straight-line flow ends there.
func (l *lifter) ramIns(in *Ins, pc, next string) (string, bool) {
	l.dyn, l.last = pc, true // interrupts are checked between RAM instructions
	st := state{k: -1}
	t := append([]string{fmt.Sprintf("T(%d);", in.Op.Cyc-l.paid)}, l.lift(in, 15, &st)...)
	end := true
	switch in.Op.Name {
	case "jmp":
		if in.Op.Mode == "ind" {
			t = append(t, "JUMP(word_wrapped(OP2("+pc+")));")
		} else {
			t = append(t, "JUMP(OP2("+pc+"));")
		}
	case "jsr":
		t = append(t, fmt.Sprintf("{ u16 to = OP2(%s); PUSH_RET(%s); JUMP(to); }", pc, next))
		end = false
	case "rts":
		t = append(t, "RETURN;")
	case "rti":
		t = append(t, "RETURN_INT;")
	case "brk":
		t = append(t, "BRK("+pc+");")
	default:
		end = false
		if in.IsBranch() {
			y, _ := branchCond(in, nil)
			t = append(t, fmt.Sprintf("if (%s) { u16 to = (u16)(%s + (s8)OP1(%s)); T(1); if ((to ^ (%s)) & 0xFF00) T(1); else nes.branch_at = nes.cyc; nes.pc = to; continue; }", y, next, pc, next))
		}
		t = append(t, fmt.Sprintf("nes.pc = (u16)(%s); continue;", next))
	}
	return strings.Join(t, " "), end
}

// probeCode is used only by the builder, in a throwaway test program that is deleted after it runs. It steps
// through whatever the game puts in RAM and writes down each instruction, so all of it can be translated ahead
// of time in one go. It is never compiled into the finished game.
func (p *Prog) probeCode() string {
	var o strings.Builder
	o.WriteString("/* BUILD TOOL ONLY - never part of a finished game. */\n" + ramHeader)
	o.WriteString(`extern void explore_ram(u16, const char *);
static u8 seen[0x10000][32];
void ram_code(void)
{
    u8 t = 0; (void)t;
    for (;;) {
    if (nes.pc >= 0x2000 && !IN_RAM(nes.pc)) { io_code(); return; }
    if (nes.cyc >= nes.next_event && interrupt(nes.pc)) return;
    { u8 op = mem_read(nes.pc); if (!(seen[nes.pc][op >> 3] & 1 << (op & 7))) {
        char h[16]; seen[nes.pc][op >> 3] |= 1 << (op & 7);
        sprintf(h, "%02X%02X%02X", op, mem_read((u16)(nes.pc + 1)), mem_read((u16)(nes.pc + 2))); explore_ram(nes.pc, h); }
    switch (op) {
`)
	l := &lifter{p: p, raw: true}
	all := func(ins func(*Ins, string, string) string) {
		for i := range ops {
			if ops[i].Name != "kil" {
				in := Ins{Op: &ops[i]}
				fmt.Fprintf(&o, "    case 0x%02X: %s\n", i, ins(&in, "nes.pc", fmt.Sprintf("nes.pc + %d", in.Op.Len)))
			}
		}
	}
	all(func(in *Ins, pc, next string) string { s, _ := l.ramIns(in, pc, next); return s })
	o.WriteString("    } }\n    ram_unknown(); return;\n    }\n}\n" + ioHeader + `    if (!(seen[nes.pc][op >> 3] & 1 << (op & 7))) {
        seen[nes.pc][op >> 3] |= 1 << (op & 7); sprintf(h, "%02X%02X00", op, o1); explore_ram(nes.pc, h); }
    switch (op) {
`)
	all(l.ioIns)
	o.WriteString("    }\n" + ioEnd)
	return o.String()
}
