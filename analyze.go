package main

import (
	"bufio"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

type Seed struct {
	Phys, Addr int
	Name       string
	Func       bool
	Seen       bool // observed while running, so it overrides guesses
}
type Block struct {
	Addr, Phys int
	Ins        []Ins
	Fall       int // phys of the next block, -1 if none
	FallAddr   int
	To         int // phys of the branch/jump target, -1 if unknown
	ToAddr     int
	ToSure     bool
	Kind       string // fall, cond, jmp, jmpind, call, callx (never returns here), rts, rti, brk, halt
	Fn         *Func
	Idx        int
	Head       bool // needs an AT() checkpoint
	LiveIn     int
}
type Func struct {
	Name   string
	Entry  *Block
	Blocks []*Block
}
type Prog struct {
	Rom     *Rom
	Ins     map[int]*Ins
	Valid   []bool      // could be the start of real code
	Sure    map[int]int // instructions after which a branch a little further on is certain to be taken, and that branch
	Odd4    bool        // the game touches addresses where nothing is normally connected
	Leader  map[int]bool
	Entry   map[int]bool // function entry (phys)
	Name    map[int]string
	NoRet   map[int]bool // JSR sites followed by an inline jump table
	Blocks  map[int]*Block
	Funcs   []*Func
	work    []Seed
	later   []Seed      // targets that depend on a guess about which bank is switched in
	window  map[int]int // 8K page -> CPU address it is known to run at
	Tables  int
	inlineF map[int]int
	Names   map[string]string
	Ram     []RamCode
	RamOps  []RamOp // routines in RAM found by reading the code
	ptr     pointers
	Auto    map[int]string // names guessed from hardware use
	Callers map[*Func][]*Func
	Check   map[int]bool // spots just after interrupts are switched on
	Slow    map[int]bool // branches after which the exact interrupt cycle matters
	Wrote   map[int]bool // stores to RAM whose exact cycle matters
	Joined  map[int]bool // blocks that some branch or jump targets
	All     int          // flags that code elsewhere might look at
}

func (p *Prog) physOf(from *Ins, to int) (int, bool) {
	pg, sure := p.Rom.resolve(from.Phys>>13, (from.Addr>>13)&3, to)
	if pg < 0 && to >= 0x8000 && p.Rom.Pages <= 4 { // small enough that the first bank is the likely one; checked at run time
		pg, sure = (to>>13)&3, false
	}
	if pg < 0 {
		return -1, false
	}
	return pg<<13 | to&0x1FFF, sure
}

// computeValid marks every offset that could be the start of real code: decoding from there has to reach a jump,
// return or BRK using only sensible instructions, and every branch and call on the way has to lead to sensible code
// too. It errs on the side of yes, because the safety net only covers offsets marked here.
func (p *Prog) computeValid() {
	r := p.Rom
	n := len(r.Prg)
	p.Valid = make([]bool, n+4)
	op := make([]*Op, n) // nil: can't be an instruction
	arg := make([]int, n)
	for i := range op {
		in, ok := decode(r.Prg, i, 0x8000|i&0x1FFF)
		if !ok {
			continue
		}
		if in.Op.Len == 3 && in.Arg >= 0x4020 && in.Arg < 0x5000 && !p.Odd4 { // nothing is connected there
			continue
		}
		if (in.Op.Name == "jmp" || in.Op.Name == "jsr") && in.Op.Mode == "abs" && in.Arg >= 0x2000 && in.Arg < 0x5C00 {
			continue
		}
		op[i], arg[i] = in.Op, in.Arg
	}
	// sees reports whether a jump from offset i to CPU address `to` can land on something valid
	sees := func(i, to int) bool {
		if to < 0x8000 {
			return true // RAM
		}
		for pg := 0; pg < r.Pages; pg++ {
			if q := pg<<13 | to&0x1FFF; p.Valid[q] || op[q] != nil && op[q].Name == "brk" {
				if r.unit() < r.Pages || r.Pages == 2 || pg == (to>>13)&3 {
					return true
				}
			}
		}
		return false
	}
	// Branches that are always taken: after its opposite, or after loading a constant or setting the carry (stores in between don't matter).
	// What follows them is often data. sure[i] is the place such a branch goes to when the program comes through i, else -1.
	sure := make([]int, n)
	p.Sure = map[int]int{}
	opposite := map[string]string{"beq": "bne", "bne": "beq", "bcc": "bcs", "bcs": "bcc", "bpl": "bmi", "bmi": "bpl", "bvc": "bvs", "bvs": "bvc"}
	for i := range op {
		sure[i] = -1
		if op[i] == nil {
			continue
		}
		want := map[string]bool{}
		j := i + op[i].Len
		switch o := op[i]; {
		case o.Mode == "rel":
			want[opposite[o.Name]] = true
		case o.Name[:2] == "ld" && o.Mode == "imm":
			want["bne"], want["beq"] = arg[i]&255 != 0, arg[i]&255 == 0
			want["bmi"], want["bpl"] = arg[i]&128 != 0, arg[i]&128 == 0
		case o.Name == "sec":
			want["bcs"] = true
		case o.Name == "clc":
			want["bcc"] = true
		default:
			continue
		}
		for k := 0; k < 4 && op[i].Mode != "rel" && j < n && op[j] != nil && op[j].Name[:2] == "st"; k++ {
			j += op[j].Len
		}
		if j+1 < n && op[j] != nil && op[j].Mode == "rel" && want[op[j].Name] {
			if t := j + 2 + int(int8(r.Prg[j+1])); t >= 0 && t < n {
				sure[i], p.Sure[i] = t, j
			}
		}
	}
	same := 0 // length of the run of equal bytes starting at i
	for i := n - 1; i >= 0; i-- {
		if same++; i+1 < n && r.Prg[i] != r.Prg[i+1] {
			same = 1
		}
		p.Valid[i] = op[i] != nil && (same < 64 || r.Prg[i] == 0xEA) // long runs are filler, unless they are NOPs
	}
	for changed := true; changed; {
		changed = false
		for i := n - 1; i >= 0; i-- {
			if !p.Valid[i] {
				continue
			}
			ok := true
			switch o := op[i]; {
			case o.Name == "rts" || o.Name == "rti" || o.Name == "brk":
			case o.Name == "jmp":
				ok = o.Mode == "ind" || sees(i, arg[i])
			case o.Name == "jsr": // what follows may be data that the called code skips over
				ok = sees(i, arg[i])
			case o.Mode == "rel":
				t := i + 2 + int(int8(r.Prg[i+1]))
				ok = (p.Valid[i+2] || sure[i] >= 0 && p.Valid[sure[i]]) && (t < 0 || t >= n || p.Valid[t])
			default:
				ok = p.Valid[i+o.Len] || sure[i] >= 0 && p.Valid[sure[i]]
			}
			if !ok {
				p.Valid[i], changed = false, true
			}
		}
	}
	// A lone BRK is far more often a filler byte. It is still handled when reached, just not translated by itself.
	for i := range op {
		if p.Valid[i] && op[i].Name == "brk" && p.Ins[i] == nil {
			p.Valid[i] = false
		}
	}
}

func (p *Prog) add(phys, addr int, fn bool, name string) {
	if phys < 0 || phys >= len(p.Rom.Prg) {
		return
	}
	if fn {
		p.Entry[phys] = true
		if name != "" && p.Name[phys] == "" {
			p.Name[phys] = name
		}
	}
	p.Leader[phys] = true
	p.work = append(p.work, Seed{Phys: phys, Addr: addr})
}

// reach queues the target of a jump or call. Guesses wait until everything certain has been followed.
func (p *Prog) reach(from *Ins, fn bool) int {
	t, sure := p.physOf(from, from.Arg)
	if t >= 0 && !sure {
		p.later = append(p.later, Seed{Phys: t, Addr: from.Arg, Func: fn})
	} else {
		p.add(t, from.Arg, fn, "")
	}
	return t
}

// followGuesses traces the waiting guesses, except where the bank turned out to run at another address.
func (p *Prog) followGuesses() {
	for len(p.later) > 0 {
		s := p.later[0]
		p.later = p.later[1:]
		if w, ok := p.window[s.Phys>>13]; !ok || w == s.Addr&0xE000 {
			p.add(s.Phys, s.Addr, s.Func, "")
			p.trace()
		}
	}
}

func (p *Prog) trace() {
	for len(p.work) > 0 {
		s := p.work[len(p.work)-1]
		p.work = p.work[:len(p.work)-1]
		phys, addr := s.Phys, s.Addr
		if w, ok := p.window[phys>>13]; !ok {
			p.window[phys>>13] = addr & 0xE000
		} else if w != addr&0xE000 && !s.Seen {
			continue // this bank runs somewhere else; what doesn't fit is left to the safety net
		}
		split, checks := 0, 0
		nops := 0
		known := map[byte]int{} // registers holding a constant
		fl := p.newFlow(phys)
		always := -1 // a branch ahead that is certain to be taken
		for {
			// interrupts take effect one instruction after they are switched on
			if split > 0 {
				split--
			}
			if split == 0 && checks > 0 {
				checks--
				p.Leader[phys], p.Check[phys] = true, true
			}
			if p.Ins[phys] != nil {
				break
			}
			in, ok := decode(p.Rom.Prg, phys, addr)
			if !ok {
				break
			}
			p.Ins[phys] = &in
			if in.Op.Name != "nop" {
				nops = 0
			} else if nops++; nops > 4 { // a run of NOPs is code waiting for an interrupt to land on it
				p.Leader[phys], p.Check[phys] = true, true
			}
			fl.step(&in)
			next := phys + in.Op.Len
			stop := phys == always && !p.Valid[next] // data behind it
			if j, ok := p.Sure[phys]; ok {
				always = j
			}
			switch in.Op.Name {
			case "jmp":
				stop = true
				if in.Op.Mode == "abs" {
					p.reach(&in, false)
				}
			case "jsr":
				t := p.reach(&in, true)
				if t >= 0 && p.isInlineTable(t, in.Arg) {
					p.NoRet[phys] = true
					p.inlineTable(&in, next)
					stop = true
				} else {
					p.Leader[next] = true
				}
			case "rts", "rti", "brk":
				stop = true
			case "cli", "plp":
				split, checks = 1, 11 // a waiting interrupt can arrive on any of the next few
			case "sta", "stx", "sty":
				if _, sure := p.Rom.fixed((addr >> 13) & 3); !sure && in.Op.Mode == "abs" && in.Arg >= 0x8000 {
					split, checks = 1, 1 // this may switch out the very bank it runs in, so everything must be settled here
				}
				if in.Op.Mode == "abs" && in.Arg&0xE007 == 0x2000 { // PPU_CTRL holds the frame interrupt switch
					split, checks = 2, 1
					if v, ok := known[in.Op.Name[2]]; ok && v&0x80 != 0 {
						checks = 5 // just enabled: the interrupt may come at any moment
					}
				}
			default:
				p.trackConst(&in, known)
				if in.IsBranch() {
					p.reach(&in, false)
					if !stop {
						p.Leader[next] = true
					}
				}
			}
			if stop {
				break
			}
			// crossing an 8K page only makes sense if the next page is the next window
			phys, addr = next, in.Next()
			if phys >= len(p.Rom.Prg) || addr > 0xFFFF {
				break
			}
		}
	}
}

// trackConst follows registers that were loaded with a constant.
func (p *Prog) trackConst(in *Ins, known map[byte]int) {
	switch in.Op.Name {
	case "lda", "ldx", "ldy":
		if in.Op.Mode == "imm" {
			known[in.Op.Name[2]] = in.Arg
		} else {
			delete(known, in.Op.Name[2])
		}
	case "tax", "txa", "tay", "tya", "tsx":
		if v, ok := known[in.Op.Name[1]]; ok {
			known[in.Op.Name[2]] = v
		} else {
			delete(known, in.Op.Name[2])
		}
	case "inx", "dex", "axs":
		delete(known, 'x')
	case "iny", "dey":
		delete(known, 'y')
	case "lax":
		delete(known, 'a')
		delete(known, 'x')
	case "bit", "cmp", "cpx", "cpy", "clc", "sec", "cld", "sed", "sei", "clv", "pha", "php", "txs", "nop", "inc", "dec", "sax", "dcp":
	default:
		if in.Op.Mode == "acc" || !in.IsBranch() && in.Op.Name != "asl" && in.Op.Name != "lsr" && in.Op.Name != "rol" && in.Op.Name != "ror" {
			delete(known, 'a')
		}
	}
}

// isInlineTable spots helpers that pop their return address and jump through a table placed after the JSR.
func (p *Prog) isInlineTable(phys, addr int) bool {
	if v, ok := p.inlineF[phys]; ok {
		return v == 1
	}
	p.inlineF[phys] = 0
	pla := 0
	q, a := phys, addr
	for i := 0; i < 24 && q < len(p.Rom.Prg); i++ {
		in, ok := decode(p.Rom.Prg, q, a)
		if !ok || in.IsBranch() || in.Op.Name == "jsr" || in.Op.Name == "rts" || in.Op.Name == "rti" || in.Op.Name == "pha" {
			return false
		}
		if in.Op.Name == "pla" {
			pla++
		}
		if in.Op.Name == "jmp" {
			if in.Op.Mode == "ind" && pla == 2 {
				p.inlineF[phys] = 1
				return true
			}
			return false
		}
		q += in.Op.Len
		a += in.Op.Len
	}
	return false
}

func (p *Prog) goodTarget(from *Ins, t int) (int, bool) {
	if t < 0x8000 {
		return -1, false
	}
	ph, _ := p.physOf(from, t)
	return ph, ph >= 0 && p.Valid[ph]
}

func (p *Prog) inlineTable(from *Ins, at int) {
	limit := len(p.Rom.Prg)
	for i := 0; i < 128 && at+1 < limit; i++ {
		t := int(p.Rom.Prg[at]) | int(p.Rom.Prg[at+1])<<8
		ph, ok := p.goodTarget(from, t)
		if !ok || p.Ins[at] != nil {
			break
		}
		p.add(ph, t, true, "")
		p.Tables++
		if ph > at && ph < limit {
			limit = ph
		}
		at += 2
	}
}

// findTables looks for the two usual jump-table idioms: push address + RTS, and pointer + JMP (indirect).
func (p *Prog) findTables(done map[int]bool) {
	var keys []int
	for k := range p.Ins {
		keys = append(keys, k)
	}
	sort.Ints(keys)
	for _, k := range keys {
		in := p.Ins[k]
		if done[k] || in.Op.Name[:2] != "ld" || (in.Op.Mode != "abx" && in.Op.Mode != "aby") || in.Arg < 0x8000 {
			continue
		}
		// gather the next few instructions
		var seq []*Ins
		q := k
		for i := 0; i < 8; i++ {
			x := p.Ins[q]
			if x == nil {
				break
			}
			seq = append(seq, x)
			q += x.Op.Len
		}
		if len(seq) < 4 {
			continue
		}
		var second *Ins
		add := 0
		var lo, hi int
		if seq[1].Op.Name == "pha" && seq[2].Op.Mode == in.Op.Mode && seq[2].Op.Name == "lda" && seq[3].Op.Name == "pha" {
			second = seq[2]
			hi, lo, add = in.Arg, second.Arg, 1
		} else if seq[1].Op.Mode == "zp" && seq[1].Op.Name[:2] == "st" {
			for j := 2; j < len(seq)-1; j++ {
				if seq[j].Op.Mode == in.Op.Mode && seq[j].Op.Name == in.Op.Name && seq[j+1].Op.Mode == "zp" && seq[j+1].Op.Name == seq[1].Op.Name {
					d := seq[j+1].Arg - seq[1].Arg
					if d == 1 {
						lo, hi = in.Arg, seq[j].Arg
					} else if d == -1 {
						hi, lo = in.Arg, seq[j].Arg
					} else {
						break
					}
					z := seq[1].Arg
					if d == -1 {
						z--
					}
					if p.indirectVia(z) {
						second = seq[j]
					}
					break
				}
			}
		}
		if second == nil || lo < 0x8000 || hi < 0x8000 {
			continue
		}
		done[k] = true
		step, n := 1, 128
		if d := hi - lo; d == 1 || d == -1 {
			step = 2
		} else {
			if d < 0 {
				d = -d
			}
			if d < n {
				n = d
			}
		}
		pl, _ := p.physOf(in, lo)
		ph, _ := p.physOf(in, hi)
		if pl < 0 || ph < 0 {
			continue
		}
		for i := 0; i < n; i++ {
			a, b := pl+i*step, ph+i*step
			if a >= len(p.Rom.Prg) || b >= len(p.Rom.Prg) || p.Ins[a] != nil || p.Ins[b] != nil {
				break
			}
			t := (int(p.Rom.Prg[a]) | int(p.Rom.Prg[b])<<8) + add
			tp, ok := p.goodTarget(in, t)
			if !ok {
				if i == 0 || t == add { // tables often start with an unused or null slot
					continue
				}
				break
			}
			p.add(tp, t, true, "")
			p.Tables++
			p.trace()
		}
	}
}
func (p *Prog) indirectVia(z int) bool {
	for _, i := range p.Ins {
		if i.Op.Mode == "ind" && i.Arg == z {
			return true
		}
	}
	return false
}

var asmLine = regexp.MustCompile(`; \$([0-9A-F]{4})\s+((?:[0-9A-F]{2} ?)+)\s*$`)

// readDisassembly takes the code locations that retrodisasm found and matches each bank back to its place in the ROM.
func (p *Prog) readDisassembly(path string) (found int) {
	f, err := os.Open(path)
	if err != nil {
		return 0
	}
	defer f.Close()
	type line struct {
		addr  int
		bytes []byte
		lead  bool
	}
	var seg []line
	min := 0x10000
	flush := func() {
		if len(seg) > 0 {
			base := min &^ 0x1FFF
			for pg := 0; pg < p.Rom.Pages; pg++ {
				ok := true
				for _, l := range seg {
					o := pg<<13 + l.addr - base
					if o+len(l.bytes) > len(p.Rom.Prg) || string(p.Rom.Prg[o:o+len(l.bytes)]) != string(l.bytes) {
						ok = false
						break
					}
				}
				if ok {
					for _, l := range seg {
						o := pg<<13 + l.addr - base
						if l.lead && p.Ins[o] == nil {
							p.add(o, l.addr, false, "")
							p.trace()
						}
					}
					found += len(seg)
					break
				}
			}
		}
		seg, min = nil, 0x10000
	}
	sc := bufio.NewScanner(f)
	sc.Buffer(make([]byte, 1<<20), 1<<20)
	prevEnd := -1
	for sc.Scan() {
		t := sc.Text()
		if strings.HasPrefix(t, ".segment") {
			flush()
			prevEnd = -1
			continue
		}
		if !strings.HasPrefix(t, "  ") {
			prevEnd = -1
			continue
		}
		m := asmLine.FindStringSubmatch(t)
		if m == nil {
			continue
		}
		a, _ := strconv.ParseInt(m[1], 16, 32)
		var b []byte
		for _, h := range strings.Fields(m[2]) {
			v, _ := strconv.ParseInt(h, 16, 32)
			b = append(b, byte(v))
		}
		seg = append(seg, line{int(a), b, int(a) != prevEnd})
		prevEnd = int(a) + len(b)
		if int(a) < min {
			min = int(a)
		}
	}
	flush()
	return
}

func analyze(r *Rom, asm string, extra []Seed, names map[string]string) *Prog {
	p := &Prog{Rom: r, Ins: map[int]*Ins{}, Leader: map[int]bool{}, Entry: map[int]bool{}, Name: map[int]string{}, NoRet: map[int]bool{}, Blocks: map[int]*Block{}, Check: map[int]bool{}, Slow: map[int]bool{}, Wrote: map[int]bool{}, window: map[int]int{}, ptr: newPointers(), inlineF: map[int]int{}, Names: names}
	p.computeValid()
	vec := func(page int) {
		for i, n := range []string{"NMI", "Reset", "IRQ"} {
			o := page<<13 + 0x1FFA + i*2
			t := int(r.Prg[o]) | int(r.Prg[o+1])<<8
			from := &Ins{Addr: 0xE000, Phys: page << 13}
			ph, _ := p.physOf(from, t)
			if ph < 0 && t >= 0x8000 { // at power-on the first bank is mapped low
				ph = t & 0x3FFF
			}
			if ph < 0 || t < 0x8000 || (i != 1 && !p.Valid[ph]) {
				continue
			}
			p.add(ph, t, true, n)
		}
	}
	if m := r.Mapper; m == 28 || m == 180 || m == 232 { // any of these 16K banks can hold the vectors
		for pg := 1; pg < r.Pages; pg += 2 {
			if m != 232 || pg%8 == 7 {
				vec(pg)
			}
		}
	} else if r.unit() == 4 && r.Pages > 4 {
		for pg := 3; pg < r.Pages; pg += 4 {
			vec(pg)
		}
	} else {
		vec(r.Pages - 1)
		if r.Pages > 32 && r.Mapper == 1 { // 512 KB MMC1: each half has its own fixed bank
			vec(31)
		}
	}
	p.trace()
	for _, s := range extra {
		if s.Phys < len(r.Prg) {
			p.add(s.Phys, s.Addr, true, s.Name)
			p.work[len(p.work)-1].Seen = true
			p.trace() // in the order they were seen, so the first sighting decides where a bank belongs
		}
	}
	if asm != "" {
		p.readDisassembly(asm)
	}
	done := map[int]bool{}
	for i := 0; i < 8; i++ {
		n := len(p.Ins)
		p.findTables(done)
		p.trace()
		p.findPointers()
		if len(p.Ins) == n {
			break
		}
	}
	p.followGuesses()
	p.findTables(done)
	p.trace()
	p.findPointers()
	p.followGuesses()
	// Games that poke at normally empty addresses may do so in unseen code as well.
	for _, in := range p.Ins {
		p.Odd4 = p.Odd4 || in.Op.Len == 3 && in.Arg >= 0x4020 && in.Arg < 0x5000
	}
	if p.Odd4 {
		p.computeValid()
	}
	p.fineTiming()
	p.buildBlocks()
	p.buildFuncs()
	p.liveness()
	return p
}

// fineTiming adds interrupt checks at the few places where the exact instruction an interrupt lands on is likely to matter:
// around sprite DMA and BRK, after the first instruction of a handler, and on the way into an endless wait loop.
func (p *Prog) fineTiming() {
	prev := map[int][]int{}
	for k, in := range p.Ins {
		n := in.Op.Name
		if n != "jmp" && n != "jsr" && n != "rts" && n != "rti" && n != "brk" {
			prev[k+in.Op.Len] = append(prev[k+in.Op.Len], k)
		}
		if in.IsBranch() || n == "jmp" && in.Op.Mode == "abs" {
			if t, ok := p.physOf(in, in.Arg); ok {
				prev[t] = append(prev[t], k)
			}
		}
	}
	mark := func(k int) {
		if p.Ins[k] != nil {
			p.Leader[k], p.Check[k] = true, true
		}
	}
	var back func(k, n int)
	back = func(k, n int) {
		mark(k)
		for _, q := range prev[k] {
			if n > 0 && q != k {
				if p.Ins[q].IsBranch() {
					p.Slow[q] = true
				}
				back(q, n-1)
			}
		}
	}
	forward := func(k, n int) {
		for in := p.Ins[k]; n > 0 && in != nil; n-- {
			if in.IsBranch() || in.Op.Name[0] == 'j' || in.Op.Name[0] == 'r' && in.Op.Mode == "imp" || in.Op.Name == "brk" {
				return
			}
			k += in.Op.Len
			mark(k)
			in = p.Ins[k]
			// the CPU can't be stopped for a sample byte while it writes
			if in != nil && n > 1 && (in.Op.Name[:2] == "st" && lvalue(in) || in.Op.Name == "pha" || in.Op.Name == "php") {
				p.Wrote[k] = true
			}
		}
	}
	for k, in := range p.Ins {
		switch {
		case in.Op.Name == "brk":
			back(k, 2)
		case in.Op.Name[:2] == "st" && in.Op.Mode == "abs" && in.Arg == 0x4014:
			back(k, 3)
			forward(k, 3)
		case in.Op.Name == "jmp" && in.Op.Mode == "abs" && in.Arg == in.Addr:
			back(k, 5)
		}
		// a register loaded with one constant right after another: the first only matters if an interrupt comes in between
		if n := p.Ins[k+in.Op.Len]; n != nil && n.Op == in.Op && in.Op.Name[:2] == "ld" && in.Op.Mode == "imm" {
			mark(k)
			mark(k + in.Op.Len)
		}
		if n := p.Name[k]; n == "NMI" || n == "IRQ" {
			forward(k, 1)
		}
	}
}

func (p *Prog) buildBlocks() {
	for k := range p.Leader {
		if p.Ins[k] == nil {
			continue
		}
		b := &Block{Addr: p.Ins[k].Addr, Phys: k, Fall: -1, To: -1, ToAddr: -1}
		q := k
		for {
			in := p.Ins[q]
			if in == nil || in.Addr-b.Addr != q-k { // nothing there, or only a reading of it for another address
				b.Kind = "halt"
				b.FallAddr = b.Ins[len(b.Ins)-1].Next()
				break
			}
			b.Ins = append(b.Ins, *in)
			next := q + in.Op.Len
			b.FallAddr = in.Next()
			switch {
			case in.Op.Name == "jmp" && in.Op.Mode == "abs":
				b.Kind, b.ToAddr = "jmp", in.Arg
				b.To, b.ToSure = p.physOf(in, in.Arg)
			case in.Op.Name == "jmp":
				b.Kind = "jmpind"
			case in.Op.Name == "jsr":
				b.Kind, b.ToAddr, b.Fall = "call", in.Arg, next
				if p.NoRet[q] {
					b.Kind, b.Fall = "callx", -1
				}
				b.To, b.ToSure = p.physOf(in, in.Arg)
			case in.Op.Name == "rts" || in.Op.Name == "rti" || in.Op.Name == "brk":
				b.Kind = in.Op.Name
			case in.IsBranch():
				b.Kind, b.ToAddr, b.Fall = "cond", in.Arg, next
				b.To, b.ToSure = p.physOf(in, in.Arg)
			case p.Leader[next]:
				b.Kind, b.Fall = "fall", next
			}
			if b.Kind != "" {
				break
			}
			q = next
		}
		p.Blocks[k] = b
	}
	for _, b := range p.Blocks {
		if b.Fall >= 0 && (p.Blocks[b.Fall] == nil || p.Blocks[b.Fall].Addr != b.FallAddr) {
			b.Fall = -1
		}
		if b.To >= 0 && (p.Blocks[b.To] == nil || p.Blocks[b.To].Addr != b.ToAddr) {
			b.To = -1
		}
	}
}

func (p *Prog) funcName(b *Block) string {
	key := strings.ToUpper(strconv.FormatInt(int64(b.Addr), 16))
	if n := p.Names[key]; n != "" {
		return n
	}
	n := p.Name[b.Phys]
	if n == "" {
		n = "func_" + strings.ToLower(key)
	}
	if _, sure := p.Rom.fixed((b.Addr >> 13) & 3); !sure {
		n = "bank" + hex2(b.Phys>>13) + "_" + n
	}
	return n
}
func hex2(v int) string {
	s := strconv.FormatInt(int64(v), 16)
	return strings.Repeat("0", 2-min(2, len(s))) + s
}

func (p *Prog) buildFuncs() {
	var es []int
	for k := range p.Entry {
		if p.Blocks[k] != nil {
			es = append(es, k)
		}
	}
	sort.Ints(es)
	used := map[string]bool{}
	mk := func(k int) {
		b := p.Blocks[k]
		f := &Func{Name: p.funcName(b), Entry: b}
		for used[f.Name] {
			f.Name += "_"
		}
		used[f.Name] = true
		st := []*Block{b}
		for len(st) > 0 {
			x := st[len(st)-1]
			st = st[:len(st)-1]
			if x.Fn != nil || (x != b && p.Entry[x.Phys]) {
				continue
			}
			// stay inside one 8K page's window mapping so resuming mid-function is unambiguous
			x.Fn = f
			f.Blocks = append(f.Blocks, x)
			if x.Fall >= 0 {
				st = append(st, p.Blocks[x.Fall])
			}
			if x.To >= 0 && x.ToSure && (x.Kind == "cond" || x.Kind == "jmp") {
				st = append(st, p.Blocks[x.To])
			}
		}
		sort.Slice(f.Blocks, func(i, j int) bool { return f.Blocks[i].Addr < f.Blocks[j].Addr })
		for i, x := range f.Blocks {
			x.Idx = i
		}
		p.Funcs = append(p.Funcs, f)
	}
	for _, k := range es {
		mk(k)
	}
	var rest []int
	for k, b := range p.Blocks {
		if b.Fn == nil {
			rest = append(rest, k)
		}
	}
	sort.Ints(rest)
	for _, k := range rest {
		if p.Blocks[k].Fn == nil {
			p.Entry[k] = true
			mk(k)
		}
	}
	p.Joined = map[int]bool{}
	fallsInto := map[int]bool{}
	for _, b := range p.Blocks {
		if b.Fall >= 0 { // overlapping code can fall into the same block twice
			if fallsInto[b.Fall] {
				p.Joined[b.Fall] = true
			}
			fallsInto[b.Fall] = true
		}
		if b.To >= 0 {
			p.Joined[b.To] = true
		}
		if p.Entry[b.Phys] || p.Check[b.Phys] {
			b.Head = true
		}
		if (b.Kind == "call" || b.Kind == "fall" || b.Kind == "cond") && b.Fall >= 0 {
			n := p.Blocks[b.Fall]
			if b.Kind == "call" || n.Fn != b.Fn {
				n.Head = true
			}
		}
		if b.To >= 0 && b.Kind != "call" && b.Kind != "callx" {
			n := p.Blocks[b.To]
			if n.Fn != b.Fn || n.Idx <= b.Idx {
				n.Head = true
			}
		}
	}
}

const (
	fZ = 1
	fN = 2
	fC = 4
	fV = 8
)

// uses/defs of flags per instruction
func flagUse(in *Ins) int {
	switch in.Op.Name {
	case "adc", "sbc", "rol", "ror", "rla", "rra", "isb", "arr", "bcc", "bcs":
		return fC
	case "beq", "bne":
		return fZ
	case "bpl", "bmi":
		return fN
	case "bvc", "bvs":
		return fV
	case "php", "brk", "rts", "jmp":
		return 15
	}
	return 0
}
func flagDef(in *Ins) int {
	switch in.Op.Name {
	case "lda", "ldx", "ldy", "lax", "tax", "tay", "txa", "tya", "tsx", "inx", "iny", "dex", "dey", "inc", "dec", "and", "ora", "eor", "pla", "xaa":
		return fZ | fN
	case "cmp", "cpx", "cpy", "asl", "lsr", "rol", "ror", "dcp", "slo", "rla", "sre", "alr", "anc", "axs":
		return fZ | fN | fC
	case "adc", "sbc", "rra", "isb", "arr", "plp", "rti":
		return 15
	case "bit":
		return fZ | fN | fV
	case "clc", "sec":
		return fC
	case "clv":
		return fV
	}
	return 0
}

func (p *Prog) liveOut(b *Block) int {
	get := func(ph int) int {
		if ph < 0 {
			return p.All
		}
		return p.Blocks[ph].LiveIn
	}
	switch b.Kind {
	case "fall":
		return get(b.Fall)
	case "cond":
		t := get(b.To)
		if !b.ToSure {
			t = p.All
		}
		return get(b.Fall) | t
	case "jmp", "call", "callx":
		if !b.ToSure {
			return p.All
		}
		return get(b.To)
	case "rti":
		return 0
	}
	return p.All
}
func (p *Prog) liveness() {
	p.All = 15 // unknown code may look at any flag, even one that no known code uses
	var bs []*Block
	for _, b := range p.Blocks {
		bs = append(bs, b)
	}
	sort.Slice(bs, func(i, j int) bool { return bs[i].Phys > bs[j].Phys })
	for ch := true; ch; {
		ch = false
		for _, b := range bs {
			l := p.liveOut(b)
			for i := len(b.Ins) - 1; i >= 0; i-- {
				in := &b.Ins[i]
				u := flagUse(in)
				if in.Op.Name == "jmp" {
					u = 0
				}
				l = l&^flagDef(in) | u
			}
			if p.Check[b.Phys] { // an interrupt here pushes the flags where its handler can see them
				l |= p.All
			}
			if l != b.LiveIn {
				b.LiveIn = l
				ch = true
			}
		}
	}
}
