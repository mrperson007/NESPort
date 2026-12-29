package main

import (
	"fmt"
	"regexp"
	"sort"
	"strings"
)

// This file finds friendlier names and comments by looking at how the code uses the hardware.
// Nothing here changes what the program does.

// header describes who uses a function.
func (p *Prog) header(f *Func) string {
	var by []string
	for _, c := range p.Callers[f] {
		by = append(by, c.Name)
	}
	what := ""
	switch base := f.Name[strings.LastIndex(f.Name, "_")+1:]; {
	case base == "Reset":
		what = "Runs when the game starts."
	case base == "NMI":
		what = "Runs once per frame, when the screen has finished drawing."
	case base == "IRQ":
		what = "Interrupt handler (cartridge timer or sound)."
	}
	if what == "" && len(by) == 0 {
		what = "Reached through a jump table or a computed address."
	}
	if n := len(by); n > 0 {
		if n > 6 {
			by = append(by[:6], fmt.Sprintf("and %d more", n-6))
		}
		if what != "" {
			what += " "
		}
		what += "Used by: " + strings.Join(by, ", ")
	}
	return "/* " + what + " */\n"
}

func (p *Prog) findCallers() {
	p.Callers = map[*Func][]*Func{}
	for _, f := range p.Funcs {
		seen := map[*Func]bool{}
		for _, b := range f.Blocks {
			for _, t := range []int{b.To, b.Fall} {
				if t < 0 || p.Blocks[t] == nil {
					continue
				}
				if g := p.Blocks[t].Fn; g != nil && g != f && !seen[g] {
					seen[g] = true
					p.Callers[g] = append(p.Callers[g], f)
				}
			}
		}
	}
}

func storesTo(in *Ins, addr int) bool {
	return in.Op.Mode == "abs" && in.Arg == addr && in.Op.Name[:2] == "st"
}

// waits reports a block that loops on itself polling the PPU, and what it waits for.
func waits(b *Block) string {
	if b.Kind != "cond" || b.To != b.Phys || len(b.Ins) > 3 {
		return ""
	}
	in, br := &b.Ins[0], b.Ins[len(b.Ins)-1].Op.Name
	if in.Op.Mode != "abs" || in.Arg&0xE007 != 0x2002 {
		return ""
	}
	if len(b.Ins) == 2 {
		switch br {
		case "bpl":
			return "wait for the screen to finish drawing"
		case "bmi":
			return "wait for the next frame to start"
		case "bvc":
			return "wait until sprite 0 is drawn, to split the screen"
		case "bvs":
			return "wait for the sprite 0 flag to clear"
		}
	} else if and := b.Ins[1]; and.Op.Name == "and" && and.Op.Mode == "imm" && and.Arg == 0x40 {
		return "wait for the sprite 0 flag, to split the screen"
	}
	return ""
}

func (p *Prog) autoNames() {
	p.Auto = map[int]string{}
	votes := map[string]map[int]bool{}
	vote := func(name string, a int) {
		if votes[name] == nil {
			votes[name] = map[int]bool{}
		}
		votes[name][a&0x7FF] = true
	}
	isRAM := func(in *Ins) bool { return in.Op.Mode == "zp" || in.Op.Mode == "abs" && in.Arg < 0x2000 }
	oam := map[int]bool{}
	taken := map[string]bool{}
	for _, f := range p.Funcs {
		taken[f.Name] = true
	}
	for _, f := range p.Funcs {
		joy, vbl := false, false
		for _, b := range f.Blocks {
			loop := b.Kind == "cond" && b.To == b.Phys
			for i := range b.Ins {
				in := &b.Ins[i]
				if in.Op.Name[:2] == "ld" && in.Op.Mode == "abs" && (in.Arg == 0x4016 || in.Arg == 0x4017) {
					joy = joy || loop
					for _, n := range b.Ins[i+1:] {
						if loop && (n.Op.Name == "rol" || n.Op.Name == "ror") && isRAM(&n) {
							vote(fmt.Sprintf("joypad%d", in.Arg-0x4015), n.Arg)
						}
					}
				}
				if i == 0 {
					continue
				}
				pr := &b.Ins[i-1]
				if pr.Op.Name == "lda" && storesTo(in, 0x4014) && pr.Op.Mode == "imm" && pr.Arg < 8 {
					oam[pr.Arg<<8] = true
				}
				for reg, name := range map[int]string{0x2000: "ppu_ctrl_copy", 0x2001: "ppu_mask_copy"} {
					if storesTo(in, reg) && pr.Op.Name[2] == in.Op.Name[2] && (pr.Op.Name[:2] == "ld" || pr.Op.Name[:2] == "st") && isRAM(pr) {
						vote(name, pr.Arg)
					}
				}
			}
			vbl = vbl || waits(b) == "wait for the screen to finish drawing"
		}
		tail := fmt.Sprintf("func_%04x", f.Entry.Addr)
		if strings.HasSuffix(f.Name, tail) {
			n := ""
			if joy {
				n = "read_joypad"
			} else if vbl && len(f.Blocks) <= 3 {
				n = "wait_vblank"
			}
			if n = strings.TrimSuffix(f.Name, tail) + n + tail[4:]; n != strings.TrimSuffix(f.Name, tail)+tail[4:] && !taken[n] {
				taken[n] = true
				f.Name = n
			}
		}
	}
	var names []string
	for n := range votes {
		names = append(names, n)
	}
	sort.Strings(names)
	for _, n := range names {
		for a := range votes[n] {
			if p.Auto[a] != "" || oam[a&0x700] {
				continue
			}
			p.Auto[a] = n
			if len(votes[n]) > 1 {
				p.Auto[a] = fmt.Sprintf("%s_%04x", n, a)
			}
		}
	}
	if len(oam) == 1 {
		for base := range oam {
			for i, n := range []string{"sprite_y", "sprite_tile", "sprite_attr", "sprite_x"} {
				p.Auto[base+i] = n
			}
		}
	}
	used := map[string]bool{}
	for _, n := range p.Names {
		used[n] = true
	}
	for a, n := range p.Auto {
		if used[n] || taken[n] {
			delete(p.Auto, a)
		}
	}
}

// settleBranches turns branches that always go the same way (an old trick for a shorter jump) into plain jumps.
func (p *Prog) settleBranches() {
	for _, b := range p.Blocks {
		if b.Kind != "cond" || b.To < 0 || !b.ToSure {
			continue
		}
		z, n, c := -1, -1, -1 // flags: 0, 1 or unknown
		bit := func(v bool) int { return b2i(v) }
		for i := range b.Ins {
			in := &b.Ins[i]
			d := flagDef(in)
			if d&fZ != 0 {
				z = -1
			}
			if d&fN != 0 {
				n = -1
			}
			if d&fC != 0 {
				c = -1
			}
			imm := in.Op.Mode == "imm"
			switch in.Op.Name {
			case "lda", "ldx", "ldy":
				if imm {
					z, n = bit(in.Arg == 0), bit(in.Arg >= 0x80)
				}
			case "and":
				if imm && in.Arg < 0x80 {
					n = 0
				}
				if imm && in.Arg == 0 {
					z = 1
				}
			case "ora":
				if imm && in.Arg != 0 {
					z = 0
				}
				if imm && in.Arg >= 0x80 {
					n = 1
				}
			case "lsr":
				n = 0
			case "clc":
				c = 0
			case "sec":
				c = 1
			}
		}
		if t, ok := map[string]bool{"beq": z == 1, "bne": z == 0, "bmi": n == 1, "bpl": n == 0, "bcs": c == 1, "bcc": c == 0}[b.Ins[len(b.Ins)-1].Op.Name]; ok && t {
			b.Kind, b.Fall = "jmp", -1
		}
	}
}

var (
	load16  = regexp.MustCompile(`^A = ([^;]+);$`)
	low16   = regexp.MustCompile(`^(.+?) = A = (adc|sbc)\(A, (.+), ([01])\);$`)
	high16  = regexp.MustCompile(`^(?:(.+?) = )?A = (?:adc|sbc)\(A, (.+), carry\);$`)
	high16b = regexp.MustCompile(`^A [+-]= (.+) \+ !?carry;$`)
	store16 = regexp.MustCompile(`^(.+?) = A;$`)
)

// annotate points out two-byte additions and subtractions, which the 6502 has to do in halves.
func annotate(in []string) (out []string) {
	note := map[int]string{}
	for i := 0; i+3 < len(in); i++ {
		a, b, c := load16.FindStringSubmatch(in[i]), low16.FindStringSubmatch(in[i+1]), load16.FindStringSubmatch(in[i+2])
		if a == nil || b == nil || c == nil || (b[2] == "adc") != (b[4] == "0") {
			continue
		}
		hd, he := "", ""
		if h := high16.FindStringSubmatch(in[i+3]); h != nil {
			hd, he = h[1], h[2]
		} else if h := high16b.FindStringSubmatch(in[i+3]); h != nil {
			he = h[1]
		}
		if he == "" {
			continue
		}
		for k := i + 4; hd == "" && k < i+6 && k < len(in); k++ {
			if s := store16.FindStringSubmatch(in[k]); s != nil && !strings.HasPrefix(s[1], "zr") && !strings.HasPrefix(s[1], "ng") {
				hd = s[1]
			}
		}
		if hd == "" {
			continue
		}
		op := map[string]string{"adc": "+", "sbc": "-"}[b[2]]
		add := he + ":" + b[3]
		if he == "0x00" {
			add = b[3]
		}
		note[i] = fmt.Sprintf("/* 16-bit: %s:%s = %s:%s %s %s */", hd, b[1], c[1], a[1], op, add)
	}
	for i, s := range in {
		if note[i] != "" {
			out = append(out, note[i])
		}
		out = append(out, s)
	}
	return
}
