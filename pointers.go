package main

import "sort"

// Following addresses that the game builds from constants: handlers stored in a pointer, tables passed in
// registers, and routines copied or poked into RAM. All of it is found by reading the code, not running it.

type regPair struct{ lo, hi byte } // registers that carry a pointer into a function

type pointers struct {
	vals  map[int]map[int]*Ins    // RAM address of a pointer -> constant values stored there
	param map[int]map[int]regPair // function (phys) -> RAM address of a pointer -> registers it comes from
	poss  map[int]map[byte]bool   // RAM address -> opcode bytes the game may place there
	calls []callSite
	src   map[int]bool // copy loops already handled
}
type callSite struct {
	in    *Ins
	known map[byte]int
}

func newPointers() pointers {
	return pointers{vals: map[int]map[int]*Ins{}, param: map[int]map[int]regPair{}, poss: map[int]map[byte]bool{}, src: map[int]bool{}}
}
func isRAM(a int) bool { return a < 0x800 || a >= 0x6000 && a < 0x8000 }

func (p *Prog) setPtr(z, v int, in *Ins) bool {
	if p.ptr.vals[z] == nil {
		p.ptr.vals[z] = map[int]*Ins{}
	}
	if p.ptr.vals[z][v] != nil {
		return false
	}
	p.ptr.vals[z][v] = in
	return true
}
func (p *Prog) poke(a int, b byte) {
	if p.ptr.poss[a] == nil {
		p.ptr.poss[a] = map[byte]bool{}
	}
	p.ptr.poss[a][b] = true
}

// flow follows one straight run of code and notes constants on their way into memory or a call.
type flow struct {
	p     *Prog
	start int
	reg   map[byte]int  // constants in registers
	in    map[byte]bool // registers still holding what the caller passed
	mem   map[int]int   // constants stored in RAM
	memIn map[int]byte  // caller's registers stored in RAM
}

func (p *Prog) newFlow(start int) *flow {
	return &flow{p: p, start: start, reg: map[byte]int{}, in: map[byte]bool{'a': true, 'x': true, 'y': true}, mem: map[int]int{}, memIn: map[int]byte{}}
}
func (f *flow) step(in *Ins) {
	n := in.Op.Name
	switch {
	case (n == "sta" || n == "stx" || n == "sty") && (in.Op.Mode == "zp" || in.Op.Mode == "abs" && isRAM(in.Arg)):
		r, a := n[2], in.Arg
		delete(f.mem, a)
		delete(f.memIn, a)
		if v, ok := f.reg[r]; ok {
			f.mem[a] = v
			f.p.poke(a, byte(v))
		} else if f.in[r] {
			f.memIn[a] = r
		}
		for _, z := range []int{a - 1, a} {
			lo, ok1 := f.mem[z]
			hi, ok2 := f.mem[z+1]
			if ok1 && ok2 {
				f.p.setPtr(z, lo|hi<<8, in)
			}
			l, ok1 := f.memIn[z]
			h, ok2 := f.memIn[z+1]
			if ok1 && ok2 && l != h {
				if f.p.ptr.param[f.start] == nil {
					f.p.ptr.param[f.start] = map[int]regPair{}
				}
				f.p.ptr.param[f.start][z] = regPair{l, h}
			}
		}
		return
	case n == "jsr" || n == "jmp" && in.Op.Mode == "abs":
		c := callSite{in, map[byte]int{}}
		for k, v := range f.reg {
			c.known[k] = v
		}
		f.p.ptr.calls = append(f.p.ptr.calls, c)
		if n == "jsr" {
			f.reg, f.in = map[byte]int{}, map[byte]bool{}
			f.mem, f.memIn = map[int]int{}, map[int]byte{}
		}
		return
	}
	f.p.trackConst(in, f.reg)
	switch n {
	case "lda", "txa", "tya", "pla", "and", "ora", "eor", "adc", "sbc":
		delete(f.in, 'a')
	case "ldx", "tax", "tsx", "inx", "dex":
		delete(f.in, 'x')
	case "ldy", "tay", "iny", "dey":
		delete(f.in, 'y')
	case "lax", "asl", "lsr", "rol", "ror":
		delete(f.in, 'a')
	}
}

// codePointers returns the pointers that JMP (z) uses, and those whose target table is read through (z),Y first.
func (p *Prog) codePointers() (direct, tables map[int]bool) {
	direct, tables = map[int]bool{}, map[int]bool{}
	for _, in := range p.Ins {
		if in.Op.Mode == "ind" {
			direct[in.Arg] = true
		}
	}
	for k, in := range p.Ins {
		if in.Op.Name != "lda" || in.Op.Mode != "izy" {
			continue
		}
		got := map[int]bool{} // where the two halves went
		q, last := k, in
		for i := 0; i < 8; i++ {
			q += last.Op.Len
			x := p.Ins[q]
			if x == nil {
				break
			}
			if x.Op.Name == "sta" && last.Op.Mode == "izy" && last.Arg == in.Arg {
				got[x.Arg] = true
			}
			last = x
		}
		for w := range got {
			if got[w+1] && direct[w] {
				tables[in.Arg] = true
			}
		}
	}
	return
}

func (p *Prog) findPointers() {
	// a register pair handed to a function ends up in that function's pointer
	calls := p.ptr.calls
	for round := 0; round < 3; round++ {
		more := false
		for _, c := range calls {
			t, _ := p.physOf(c.in, c.in.Arg)
			for z, rp := range p.ptr.param[t] {
				lo, ok1 := c.known[rp.lo]
				hi, ok2 := c.known[rp.hi]
				if ok1 && ok2 && p.setPtr(z, lo|hi<<8, c.in) {
					more = true
				}
			}
		}
		if !more {
			break
		}
	}
	direct, tables := p.codePointers()
	for _, z := range sortedKeys(direct) {
		for _, v := range sortedKeys2(p.ptr.vals[z]) {
			if ph, ok := p.goodTarget(p.ptr.vals[z][v], v); ok && !p.insideCode(ph) {
				p.add(ph, v, true, "")
				p.trace()
			}
		}
	}
	for _, z := range sortedKeys(tables) {
		for _, v := range sortedKeys2(p.ptr.vals[z]) {
			from := p.ptr.vals[z][v]
			if ph, _ := p.physOf(from, v); v >= 0x8000 && ph >= 0 && !p.src(ph) {
				p.inlineTable(from, ph)
				p.trace()
			}
		}
	}
	p.findRAM()
}
func (p *Prog) src(ph int) bool { was := p.ptr.src[ph]; p.ptr.src[ph] = true; return was }

// insideCode is true for offsets in the middle of an instruction we already know.
func (p *Prog) insideCode(ph int) bool {
	for d := 1; d < 3; d++ {
		if in := p.Ins[ph-d]; in != nil && in.Op.Len > d && p.Ins[ph] == nil {
			return true
		}
	}
	return false
}

type RamOp struct {
	PC int
	Op byte
}

// findRAM works out routines the game places in RAM: copied from the cartridge by a loop, or written byte by byte.
func (p *Prog) findRAM() {
	targets := map[int]bool{}
	for _, in := range p.Ins {
		if (in.Op.Name == "jmp" || in.Op.Name == "jsr") && in.Op.Mode == "abs" && isRAM(in.Arg) {
			targets[in.Arg] = true
		}
		if in.Op.Mode == "ind" {
			for v := range p.ptr.vals[in.Arg] {
				if isRAM(v) {
					targets[v] = true
				}
			}
		}
	}
	if len(targets) == 0 {
		return
	}
	// copy loops: LDA source,X / STA destination,X, with either side possibly behind a pointer
	for _, k := range sortedIns(p.Ins) {
		in := p.Ins[k]
		if in.Op.Name != "lda" || in.Op.Mode != "abx" && in.Op.Mode != "aby" && in.Op.Mode != "izy" {
			continue
		}
		st, q := (*Ins)(nil), k
		for i := 0; i < 3; i++ {
			q += p.Ins[q].Op.Len
			if p.Ins[q] == nil {
				break
			}
			if p.Ins[q].Op.Name == "sta" {
				st = p.Ins[q]
				break
			}
		}
		if st == nil {
			continue
		}
		ends := func(x *Ins) (out []int) {
			switch x.Op.Mode {
			case "abx", "aby", "zpx":
				return []int{x.Arg}
			case "izy":
				return sortedKeys2(p.ptr.vals[x.Arg])
			}
			return nil
		}
		for _, d := range ends(st) {
			near := false
			for t := range targets {
				near = near || t >= d && t < d+256
			}
			if !near || !isRAM(d) {
				continue
			}
			for _, s := range ends(in) {
				if s < 0x8000 {
					continue
				}
				if ph, _ := p.physOf(in, s); ph >= 0 {
					for i := 0; i < 256 && ph+i < len(p.Rom.Prg); i++ {
						p.poke(d+i, p.Rom.Prg[ph+i])
					}
				}
			}
		}
	}
	// walk from the places the game jumps to
	seen := map[RamOp]bool{}
	for _, x := range p.RamOps {
		seen[x] = true
	}
	work := sortedKeys(targets)
	home := &Ins{Addr: 0xE000, Phys: (p.Rom.Pages - 1) << 13}
	bytesAt := func(a int) (out []byte) {
		if m := p.ptr.poss[a]; len(m) <= 6 { // more than that is a data buffer, not a routine
			for b := range m {
				out = append(out, b)
			}
			sort.Slice(out, func(i, j int) bool { return out[i] < out[j] })
		}
		return
	}
	for len(work) > 0 && len(p.RamOps) < 4000 {
		a := work[len(work)-1]
		work = work[:len(work)-1]
		for _, b := range bytesAt(a) {
			x := RamOp{a, b}
			o := &ops[b]
			if seen[x] || o.Name == "kil" || o.Name == "brk" {
				continue
			}
			seen[x] = true
			p.RamOps = append(p.RamOps, x)
			if o.Name != "rts" && o.Name != "rti" && o.Name != "jmp" {
				work = append(work, a+o.Len)
			}
			if o.Mode == "rel" {
				for _, d := range bytesAt(a + 1) {
					work = append(work, a+2+int(int8(d)))
				}
			}
			if (o.Name == "jmp" || o.Name == "jsr") && o.Mode == "abs" {
				for _, lo := range bytesAt(a + 1) {
					for _, hi := range bytesAt(a + 2) {
						t := int(lo) | int(hi)<<8
						if isRAM(t) {
							work = append(work, t)
						} else if ph, ok := p.goodTarget(home, t); ok && !p.insideCode(ph) {
							p.add(ph, t, true, "")
						}
					}
				}
			}
		}
	}
	p.trace()
}

func sortedKeys(m map[int]bool) (k []int) {
	for a := range m {
		k = append(k, a)
	}
	sort.Ints(k)
	return
}
func sortedKeys2(m map[int]*Ins) (k []int) {
	for a := range m {
		k = append(k, a)
	}
	sort.Ints(k)
	return
}
func sortedIns(m map[int]*Ins) []int { return sortedKeys2(m) }
