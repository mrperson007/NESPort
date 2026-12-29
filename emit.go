package main

import (
	"fmt"
	"os"
	"regexp"
	"sort"
	"strings"
)

type region struct {
	a, b   int    // first and last block index
	kind   string // loop, if, else
	inf    bool   // loop closed by an unconditional jump
	owner  int    // if: block whose branch opens it
	noJump bool   // if: the final jump over the else part has been absorbed
	from   int    // if: first block of an "a || b" or "a && b" test, when that is before owner
	and    bool   // that test is an &&
	inv    bool   // if: runs when the branch is taken (its code was moved here from further down)
}

// nesting is one way of nesting a function's blocks. Regions are ranges over the blocks in address order;
// any jump that doesn't fit the nesting stays a goto, so every layout is equivalent to the original.
type nesting struct {
	loops, ifs map[int]*region // keyed by the closing block / the branching block
	all        []*region
	orTest     map[int]int // block whose branch is folded into the test of a later block -> that block
	target     []int       // block a branch or jump goes to inside this function, or -1
	inv        []bool      // branch whose taken side comes next; target is then the other side
	bs         []*Block
	score      int
}

// sealed is true when leaving the braces that end at block i would run a cycle correction meant for
// the path that skips them, so nothing may leave that way.
func (l *nesting) sealed(i int) bool {
	for _, r := range l.all {
		if r.inv && !r.noJump && r.b == i {
			return true
		}
	}
	return false
}

// after says which block runs once block i has finished and the braces ending there have closed.
func (l *nesting) after(i int) int {
	for {
		if l.sealed(i) {
			return -2
		}
		var top *region // outermost then-part with an else that ends here
		for _, r := range l.all {
			if r.b == i && r.noJump && (top == nil || r.a < top.a) {
				top = r
			}
		}
		if top == nil {
			return i + 1
		}
		for _, r := range l.all {
			if r.kind == "else" && r.owner == top.owner {
				i = r.b
				break
			}
		}
	}
}
func (l *nesting) innerLoop(i int) (in *region) {
	for _, r := range l.all {
		if r.kind == "loop" && r.a <= i && i <= r.b && (in == nil || r.b-r.a < in.b-in.a) {
			in = r
		}
	}
	return
}

// structure picks the block order and nesting that leave the fewest gotos.
func structure(f *Func, simple, dup func(b *Block) bool) *nesting {
	bs := f.Blocks
	if os.Getenv("NESPORT_FLAT") != "" { // self-check: every jump stays a goto
		l := &nesting{loops: map[int]*region{}, ifs: map[int]*region{}, orTest: map[int]int{}, bs: bs}
		l.target, l.inv = targets(bs)
		return l
	}
	best := bestNest(bs, simple, dup)
	for tries := 0; len(bs) <= 250 && tries < 120 && best.score > 0; {
		better := false
		for i := 0; i < len(best.bs) && tries < 120; i++ {
			if best.target[i] <= i+1 || best.inv[i] || best.bs[i].Kind != "cond" || best.ifs[i] != nil || best.loops[i] != nil {
				continue
			}
			if o := pullUp(best.bs, i, best.target[i], f.Entry); o != nil {
				tries++
				if l := bestNest(o, simple, dup); l.score < best.score {
					best, better = l, true
				}
			}
		}
		if !better {
			break
		}
	}
	return best
}

func falls(b *Block) bool {
	return b.Kind == "fall" || b.Kind == "cond" || b.Kind == "call" && b.Fall >= 0
}

// pullUp moves a piece of code that only the branch in block i reaches to just after that branch.
func pullUp(bs []*Block, i, j int, entry *Block) []*Block {
	if falls(bs[j-1]) {
		return nil
	}
	e := j
	for e < len(bs) && falls(bs[e]) {
		if e+1 >= len(bs) || bs[e+1].Phys != bs[e].Fall {
			return nil
		}
		e++
	}
	if e >= len(bs) {
		return nil
	}
	in := map[int]bool{}
	for k := j; k <= e; k++ {
		if bs[k] == entry {
			return nil
		}
		in[bs[k].Phys] = true
	}
	for k, b := range bs {
		if k != i && (k < j || k > e) && (b.Kind == "cond" || b.Kind == "jmp") && in[b.To] {
			return nil
		}
	}
	o := append([]*Block{}, bs[:i+1]...)
	o = append(o, bs[j:e+1]...)
	o = append(o, bs[i+1:j]...)
	return append(o, bs[e+1:]...)
}

func targets(bs []*Block) (target []int, inv []bool) {
	idx := map[int]int{}
	for i, b := range bs {
		idx[b.Phys] = i
	}
	target, inv = make([]int, len(bs)), make([]bool, len(bs))
	for i, b := range bs {
		target[i] = -1
		if (b.Kind == "cond" || b.Kind == "jmp") && b.To >= 0 && b.ToSure {
			if j, ok := idx[b.To]; ok {
				target[i] = j
				if k, ok := idx[b.Fall]; b.Kind == "cond" && ok && j == i+1 && k > i+1 {
					target[i], inv[i] = k, true
				}
			}
		}
	}
	return
}

func bestNest(bs []*Block, simple, dup func(b *Block) bool) (best *nesting) {
	target, inv := targets(bs)
	for v := 0; v < 16; v++ {
		l := nest(bs, target, inv, simple, v&1 != 0, v&2 != 0, v&4 != 0, v&8 != 0)
		for i, b := range bs {
			if falls(b) && l.ifs[i] == nil && !(i+1 < len(bs) && bs[i+1].Phys == b.Fall) {
				l.score++
			}
			j := target[i]
			if j < 0 || l.loops[i] != nil || l.ifs[i] != nil || b.Kind == "jmp" && l.after(i) == j || dup(bs[j]) {
				continue
			}
			if _, ok := l.orTest[i]; ok {
				continue
			}
			if in := l.innerLoop(i); in != nil && (in.inf && in.a == j || in.b+1 == j && !l.sealed(in.b)) {
				continue
			}
			l.score++
		}
		if best == nil || l.score < best.score {
			best = l
		}
	}
	return best
}

// nest builds one layout. The flags pick between equally valid choices; the caller keeps the best result.
func nest(bs []*Block, target []int, inv []bool, simpleBlock func(b *Block) bool, bySize, elses, ors, smallLoops bool) *nesting {
	l := &nesting{loops: map[int]*region{}, ifs: map[int]*region{}, orTest: map[int]int{}, target: target, inv: inv, bs: bs}
	simple := func(i int) bool { return simpleBlock(bs[i]) && !inv[i] }
	next := func(i int) bool { return i+1 < len(bs) && bs[i].Fall == bs[i+1].Phys && bs[i].Fall >= 0 }
	clash := func(a, b int) bool {
		for _, r := range l.all {
			if (a < r.a && r.a <= b && b < r.b) || (r.a < a && a <= r.b && r.b < b) {
				return true
			}
		}
		return false
	}
	var cand []*region
	for i := range bs {
		if j := target[i]; j >= 0 && j <= i && !inv[i] {
			cand = append(cand, &region{a: j, b: i, kind: "loop", inf: bs[i].Kind == "jmp"})
		}
	}
	sort.SliceStable(cand, func(i, j int) bool {
		x, y := cand[i].b-cand[i].a, cand[j].b-cand[j].a
		return x > y && !smallLoops || x < y && smallLoops
	})
	for _, r := range cand {
		if !clash(r.a, r.b) {
			l.all = append(l.all, r)
			l.loops[r.b] = r
		}
	}
	// loops that start together must open outermost first
	sort.SliceStable(l.all, func(i, j int) bool { return l.all[i].b-l.all[i].a > l.all[j].b-l.all[j].a })
	type pair struct{ i, j int }
	var ps []pair
	for i := range bs {
		if bs[i].Kind == "cond" && l.loops[i] == nil && (next(i) || inv[i]) && target[i] > i+1 {
			ps = append(ps, pair{i, target[i]})
		}
	}
	if bySize {
		sort.SliceStable(ps, func(a, b int) bool { return ps[a].j-ps[a].i > ps[b].j-ps[b].i })
	}
	fits := func(a, b, owner int) bool {
		if b < a || clash(a, b) {
			return false
		}
		for _, r := range l.all {
			// a block that opens an if must have that whole if inside every range it belongs to
			if r.kind != "loop" && r.a <= owner && owner <= r.b && b > r.b {
				return false
			}
			if r.kind != "loop" && a <= r.owner && r.owner <= b && r.b > b {
				return false
			}
			if r.kind == "loop" {
				if r.b == b && r.a <= owner || r.a <= owner && owner < r.b && b >= r.b {
					return false
				}
			} else if r.b == b && r.noJump && r.a <= a && r.owner == owner {
				return false
			}
			if r.kind == "loop" && r.a == a && r.b > b {
				return false
			}
		}
		return true
	}
	// limit is the last block that an if opened at i can cover
	limit := func(i int) int {
		in, loop := len(bs)-1, false
		for _, r := range l.all {
			if r.a <= i && i <= r.b && (r.b < in || r.b == in && r.kind == "loop") {
				in, loop = r.b, r.kind == "loop"
			}
		}
		if loop {
			return in - 1
		}
		return in
	}
	// end finds where a range opened at i has to stop so that leaving it leads to block j
	end := func(i, j int) int {
		lim := limit(i)
		if j-1 <= lim {
			for _, r := range l.all { // leaving there would skip the else that starts at j
				if (r.noJump || r.inv) && r.b == j-1 && r.a <= i {
					return -1
				}
			}
			return j - 1
		}
		if lim > i && l.after(lim) == j && l.loops[lim] == nil {
			return lim
		}
		return -1
	}
	for _, q := range ps {
		if _, used := l.orTest[q.i]; used || l.ifs[q.i] != nil {
			continue
		}
		b := end(q.i, q.j)
		if b < 0 || !fits(q.i+1, b, q.i) {
			continue
		}
		// if (x || y): x jumps into the body just past the test of y
		if ors && !inv[q.i] {
			m := q.i + 1
			for m < q.j && bs[m].Kind == "cond" && l.loops[m] == nil && simple(m) && next(m) && target[m] == q.j {
				m++
			}
			if m == q.j-1 && bs[m].Kind == "cond" && l.loops[m] == nil && simple(m) && next(m) && target[m] > q.j {
				if e := end(m, target[m]); e >= q.j && fits(q.j, e, m) && fits(q.i+1, e, q.i) {
					r := &region{a: q.j, b: e, kind: "if", owner: m, from: q.i}
					for k := q.i; k < m; k++ {
						l.orTest[k] = m
					}
					l.addIf(bs, r, elses, end, fits)
					continue
				}
			}
		}
		// if (x && y): both tests skip to the same place
		if ors && !inv[q.i] {
			m := q.i
			for m+1 < b && bs[m+1].Kind == "cond" && l.loops[m+1] == nil && simple(m+1) && next(m+1) && target[m+1] == q.j {
				m++
			}
			if m > q.i && fits(m+1, b, m) {
				for k := q.i; k < m; k++ {
					l.orTest[k] = m
				}
				l.addIf(bs, &region{a: m + 1, b: b, kind: "if", owner: m, from: q.i, and: true}, elses, end, fits)
				continue
			}
		}
		l.addIf(bs, &region{a: q.i + 1, b: b, kind: "if", owner: q.i, from: q.i, inv: inv[q.i]}, elses, end, fits)
	}
	return l
}

// addIf accepts an if, with an else when its body ends in a forward jump over what follows.
func (l *nesting) addIf(bs []*Block, r *region, elses bool, end func(i, j int) int, fits func(a, b, owner int) bool) {
	l.ifs[r.owner] = r
	if k := l.target[r.b]; elses && bs[r.b].Kind == "jmp" && k > r.b+1 && l.target[r.owner] == r.b+1 && l.loops[r.b] == nil {
		ok := true
		for _, o := range l.all {
			if o.b == r.b {
				ok = false
			}
		}
		if ok {
			if e := end(r.owner, k); e > r.b && fits(r.b+1, e, r.owner) {
				r.noJump = true
				l.all = append(l.all, r, &region{a: r.b + 1, b: e, kind: "else", owner: r.owner})
				return
			}
		}
	}
	l.all = append(l.all, r)
}

func (p *Prog) emitFunc(l *lifter, f *Func, w *strings.Builder) {
	bs := f.Blocks
	flat := os.Getenv("NESPORT_FLAT") != ""
	labels := map[int]bool{}
	type part struct {
		lines   []string
		first   int
		yes, no string
	}
	made := map[*Block]*part{}
	for _, b := range bs {
		ls, c, y, n := l.body(p, b)
		if !flat {
			ls = tidy(ls)
		}
		made[b] = &part{ls, c, y, n}
	}
	// a test that can move inside another block's condition: nothing else leads here and it is all expressions
	simple := func(b *Block) bool {
		if b.Head || p.Joined[b.Phys] || b == f.Entry || len(made[b].lines) > 4 {
			return false
		}
		return asExpr(made[b].lines) != nil
	}
	// a short ending that is clearer repeated than jumped to
	dup := func(b *Block) bool {
		return !flat && b.Kind == "rts" && !b.Head && len(made[b].lines) <= 3
	}
	lay := structure(f, simple, dup)
	bs = lay.bs
	idx := map[int]int{}
	parts := make([]*part, len(bs))
	for i, b := range bs {
		idx[b.Phys] = i
		parts[i] = made[b]
	}
	// Not taking a branch is quicker. Fold that into the next block when nothing else leads there.
	giveBack := map[int]int{}
	into := map[int]int{}
	for _, b := range bs {
		if falls(b) {
			into[b.Fall]++
		}
	}
	for i, b := range bs {
		if b.Kind != "cond" {
			continue
		}
		c := takenCost(&b.Ins[len(b.Ins)-1])
		if k, ok := idx[b.Fall]; ok && into[b.Fall] == 1 && !bs[k].Head && !p.Joined[b.Fall] && parts[k].first > c {
			parts[k].first -= c
		} else {
			giveBack[i] = c
		}
	}
	loops, ifs, all := lay.loops, lay.ifs, lay.all
	elseAt := map[int]*region{} // then-part end -> else region
	for _, r := range all {
		if r.kind == "else" {
			elseAt[ifs[r.owner].b] = r
		}
	}
	// jump text for a target seen from block i
	jump := func(i int, phys, addr int, sure bool) string {
		if j, ok := idx[phys]; ok && sure && phys >= 0 {
			in := lay.innerLoop(i)
			if in != nil && in.inf && in.a == j {
				return "continue;"
			}
			if in != nil && j == in.b+1 && loops[i] != in && !lay.sealed(in.b) {
				// only if nothing but the give-back is emitted between the loop's end and the next block
				if in.inf {
					return "break;"
				}
				if bs[in.b].Fall == bs[j].Phys {
					if c := giveBack[in.b]; c > 0 {
						return fmt.Sprintf("{ T(%d); break; }", c)
					}
					return "break;"
				}
			}
			if dup(bs[j]) {
				return fmt.Sprintf("{ T(%d); %s }", parts[j].first, strings.Join(append(append([]string{}, parts[j].lines...), "RETURN;"), " "))
			}
			labels[j] = true
			return fmt.Sprintf("goto L_%04x;", addr)
		}
		return fmt.Sprintf("JUMP(0x%04X);", addr)
	}
	render := func() string {
		var o strings.Builder
		ind := 1
		put := func(s string) {
			o.WriteString(strings.Repeat("    ", ind))
			o.WriteString(s)
			o.WriteString("\n")
		}
		test := "" // conditions carried into the next block's if
		for i, b := range bs {
			if _, folded := lay.orTest[i-1]; folded {
				e := append([]string{fmt.Sprintf("T(%d)", parts[i].first)}, asExpr(parts[i].lines)...)
				if ifs[lay.orTest[i-1]].and {
					test += " && (" + strings.Join(e, ", ") + ", " + parts[i].no + ")"
					if _, more := lay.orTest[i]; more {
						continue
					}
					put("if (" + test + ") {")
					ind++
					if c := giveBack[i]; c > 0 {
						put(fmt.Sprintf("T(-%d);", c))
					}
					continue
				}
				if _, more := lay.orTest[i]; more {
					test += " || (" + strings.Join(e, ", ") + ", " + parts[i].yes + ")"
					continue
				}
				no := parts[i].no
				if c := giveBack[i]; c > 0 {
					no = fmt.Sprintf("%s && (T(-%d))", no, c)
				}
				put("if (" + test + " || (" + strings.Join(e, ", ") + ", " + no + ")) {")
				test = ""
				ind++
				continue
			}
			for j := 0; j < len(all); j++ {
				r := all[j]
				if r.kind == "loop" && r.a == i {
					if r.inf {
						put("for (;;) {")
					} else {
						put("do {")
					}
					ind++
				}
			}
			if labels[i] {
				o.WriteString(fmt.Sprintf("L_%04x:\n", b.Addr))
			}
			if b == f.Entry {
				put("START")
			}
			if b.Head {
				put(fmt.Sprintf("AT(0x%04X, %d);", b.Addr, parts[i].first))
			} else {
				put(fmt.Sprintf("T(%d); /* %04X */", parts[i].first, b.Addr))
			}
			if s := waits(b); s != "" {
				put("/* " + s + " */")
			}
			for _, s := range annotate(parts[i].lines) {
				put(s)
			}
			if m, folded := lay.orTest[i]; folded {
				test = parts[i].yes
				if ifs[m].and {
					test = parts[i].no
				}
				continue
			}
			switch b.Kind {
			case "cond":
				if loops[i] != nil {
					ind--
					put("} while (" + parts[i].yes + ");")
				} else if ifs[i] != nil {
					if ifs[i].inv {
						put("if (" + parts[i].yes + ") {")
					} else {
						put("if (" + parts[i].no + ") {")
					}
					ind++
				} else {
					put("if (" + parts[i].yes + ") " + jump(i, b.To, b.ToAddr, b.ToSure))
				}
			case "jmp":
				if loops[i] != nil {
					ind--
					put("}")
				} else if elseAt[i] == nil && (flat || b.To < 0 || !b.ToSure || lay.target[i] < 0 || lay.after(i) != lay.target[i]) {
					put(jump(i, b.To, b.ToAddr, b.ToSure))
				}
			case "jmpind":
				put(fmt.Sprintf("JUMP(word_wrapped(0x%04X));", b.Ins[len(b.Ins)-1].Arg))
			case "call", "callx":
				in := &b.Ins[len(b.Ins)-1]
				_, own := p.Rom.fixed((in.Addr >> 13) & 3)
				t := p.Blocks[b.To]
				if t != nil && b.ToSure && own {
					put(fmt.Sprintf("CALL(%s, 0x%04X);", t.Fn.Name, in.Next()))
				} else {
					n := "unknown_bank"
					if t != nil {
						n = t.Fn.Name
					}
					put(fmt.Sprintf("CALL_BANKED(%s, 0x%04X, 0x%04X);", n, in.Arg, in.Next()))
				}
				if b.Fall < 0 {
					put("return;")
				}
			case "rts":
				put("RETURN;")
			case "rti":
				put("RETURN_INT;")
			case "brk":
				put(fmt.Sprintf("BRK(0x%04X);", b.Ins[len(b.Ins)-1].Addr))
			case "halt":
				put(fmt.Sprintf("JUMP(0x%04X);", b.FallAddr))
			}
			inverted := ifs[i] != nil && ifs[i].inv
			if c := giveBack[i]; c > 0 && !inverted {
				put(fmt.Sprintf("T(-%d);", c))
			}
			if falls(b) && !inverted && !(i+1 < len(bs) && bs[i+1].Phys == b.Fall) {
				put(jump(i, b.Fall, b.FallAddr, true))
			}
			// close ifs, innermost first
			var cl []*region
			for _, r := range all {
				if r.kind != "loop" && r.b == i {
					cl = append(cl, r)
				}
			}
			sort.SliceStable(cl, func(x, y int) bool { return cl[x].b-cl[x].a < cl[y].b-cl[y].a })
			for _, r := range cl {
				ind--
				if r.noJump {
					put("} else {")
					ind++
				} else {
					put("}")
				}
				if c := giveBack[r.owner]; c > 0 && r.inv {
					put(fmt.Sprintf("T(-%d);", c))
				}
			}
		}
		return o.String()
	}
	render() // first pass discovers which labels are used
	body := render()
	w.WriteString(p.header(f))
	fmt.Fprintf(w, "void %s(void)\n{\n    BEGIN\n%s    END\n}\n\n", f.Name, body)
}

// asExpr rewrites statements as expressions for use with the comma operator, or returns nil if one can't be.
func asExpr(lines []string) []string {
	out := []string{}
	for _, s := range lines {
		if strings.ContainsAny(s, "{}") || strings.HasPrefix(s, "BANK_WRITE") || strings.Contains(s, "/*") {
			return nil
		}
		for _, x := range strings.Split(strings.TrimSuffix(s, ";"), "; ") {
			out = append(out, x)
		}
	}
	return out
}

var loadLine = regexp.MustCompile(`^([AXY]) = ([^;]+);$`)
var storeLine = regexp.MustCompile(`^([a-z][A-Za-z0-9_]*(?:\[[^=]*\])?|ZP\([^=]*\)) = ([AXY]);$`)
var ioLine = regexp.MustCompile(`^io_write\(([A-Z0-9_x]+), ([AXY])\);(.*)$`)

// tidy joins a register load with the store right after it, so "A = 5; x = A;" reads "x = A = 5;".
func tidy(in []string) (out []string) {
	for i := 0; i < len(in); i++ {
		m := loadLine.FindStringSubmatch(in[i])
		if m == nil || i+1 >= len(in) {
			out = append(out, in[i])
			continue
		}
		if s := storeLine.FindStringSubmatch(in[i+1]); s != nil && s[2] == m[1] && !strings.Contains(s[1], m[1]) {
			out = append(out, fmt.Sprintf("%s = %s = %s;", s[1], m[1], m[2]))
			i++
			continue
		}
		j := i + 1
		if strings.HasPrefix(in[j], "T(") && j+1 < len(in) && !strings.Contains(m[2], "_read") && !strings.Contains(m[2], "pop") {
			j++ // a plain load doesn't care when it happens
		}
		if s := ioLine.FindStringSubmatch(in[j]); s != nil && s[2] == m[1] {
			if j > i+1 {
				out = append(out, in[i+1])
			}
			out = append(out, fmt.Sprintf("io_write(%s, %s = %s);%s", s[1], m[1], m[2], s[3]))
			i = j
			continue
		}
		out = append(out, in[i])
	}
	for i, s := range out {
		if strings.HasPrefix(s, "io_write(OAM_DMA,") {
			out[i] = s + " /* send the sprite list to the PPU */"
		}
	}
	return
}
