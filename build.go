package main

import (
	"bufio"
	"context"
	"crypto/sha256"
	"embed"
	"encoding/hex"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"time"
)

//go:embed runtime/*
var runtimeFS embed.FS

type Options struct {
	Rom, Out, Title string
	NoExplore       bool
	Pal, Ntsc       bool // override the detected timing
	Mmc3a           bool // MMC3 cartridge with the oldest version of the chip
	Log             func(string)
	Ctx             context.Context // cancelling it stops the build
}
type Result struct {
	Exe, Dir string
}

func toolPath(name string) string {
	if runtime.GOOS == "windows" {
		name += ".exe"
	}
	self, _ := os.Executable()
	return filepath.Join(filepath.Dir(self), "tools", name)
}
func run(parent context.Context, timeout time.Duration, dir, exe string, args ...string) (string, error) {
	ctx, cancel := context.WithTimeout(parent, timeout)
	defer cancel()
	c := exec.CommandContext(ctx, exe, args...)
	c.Dir = dir
	hideWindow(c)
	c.WaitDelay = 2 * time.Second
	b, err := c.CombinedOutput()
	if stopped(parent) {
		err = errStopped
	} else if ctx.Err() != nil {
		err = fmt.Errorf("it took too long")
	}
	return strings.TrimSpace(string(b)), err
}

// cleanName strips dump tags like (U) [!] and characters Windows doesn't allow.
func cleanName(s string) string {
	s = strings.TrimSuffix(filepath.Base(s), filepath.Ext(s))
	if s == "" {
		return "game"
	}
	for _, p := range []string{"(", "["} {
		if i := strings.Index(s, p); i > 0 {
			s = s[:i]
		}
	}
	return safeTitle(s)
}
func readSeeds(path string) (out []Seed) {
	f, err := os.Open(path)
	if err != nil {
		return
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		w := strings.Fields(sc.Text())
		if len(w) == 2 && len(w[0]) == 6 && len(w[1]) == 4 {
			a, e1 := strconv.ParseInt(w[0], 16, 32)
			b, e2 := strconv.ParseInt(w[1], 16, 32)
			if e1 == nil && e2 == nil && a&0x1FFF == b&0x1FFF && b >= 0x8000 {
				out = append(out, Seed{Phys: int(a), Addr: int(b)})
			}
		}
	}
	return
}
func readRam(path string) (out []RamCode) {
	d, _ := os.ReadFile(path)
	for _, l := range strings.Split(string(d), "\n") {
		w := strings.Fields(l)
		if len(w) == 3 && w[0] == "RAM" {
			a, e1 := strconv.ParseInt(w[1], 16, 32)
			b, e2 := hex.DecodeString(w[2])
			if e1 == nil && e2 == nil && a < 0x10000 {
				out = append(out, RamCode{int(a), b})
			}
		}
	}
	return
}
func readNames(path string) map[string]string {
	m := map[string]string{}
	d, err := os.ReadFile(path)
	if err != nil {
		return m
	}
	for _, l := range strings.Split(strings.TrimPrefix(string(d), "\ufeff"), "\n") {
		w := strings.Fields(l)
		if len(w) != 2 || strings.HasPrefix(w[0], "#") {
			continue
		}
		ok := true
		for i, c := range w[1] {
			if !(c == '_' || c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || i > 0 && c >= '0' && c <= '9') {
				ok = false
			}
		}
		if ok && len(w[1]) > 1 {
			m[strings.ToUpper(strings.TrimLeft(w[0], "$"))] = w[1]
		}
	}
	return m
}

func build(o Options) (*Result, error) {
	log := o.Log
	if o.Ctx == nil {
		o.Ctx = context.Background()
	}
	ctx := o.Ctx
	d, name, warn, err := openRom(o.Rom)
	if err != nil {
		return nil, err
	}
	r, err := loadRom(d)
	if err != nil {
		return nil, err
	}
	for _, t := range []string{"(E)", "(Europe", "(PAL", "[PAL"} {
		if strings.Contains(strings.ToUpper(filepath.Base(name)), strings.ToUpper(t)) {
			r.Pal = true
		}
	}
	r.Pal = (r.Pal || o.Pal) && !o.Ntsc
	r.Mmc3a = r.Mmc3a || o.Mmc3a
	title := cleanName(name)
	if o.Title != "" {
		title = safeTitle(o.Title)
	}
	if title == "game" { // nothing usable in the name, so tell such games apart by their contents
		title = fmt.Sprintf("game %x", sha256.Sum256(d))[:9]
	}
	own := o.Out == ""
	if own {
		o.Out = filepath.Join(filepath.Dir(o.Rom), title+" - Windows")
	}
	out, err := filepath.Abs(o.Out)
	if err != nil {
		return nil, err
	}
	work, err := makeWorkDir()
	if err != nil {
		return nil, err
	}
	defer removeDir(work)
	cc, err := findTools(work)
	if err != nil {
		return nil, err
	}
	if err := prepareOut(out); err != nil {
		alt := documents()
		if !own || alt == "" {
			return nil, fmt.Errorf("can't write to %s: %w", out, plainErr(err))
		}
		out = filepath.Join(alt, title+" - Windows")
		if err := prepareOut(out); err != nil {
			return nil, fmt.Errorf("can't write to %s: %w", out, plainErr(err))
		}
		log("The game's folder can't be written to, so the result will go to " + out)
	}
	defer os.Remove(out) // only succeeds if the build failed and left it empty
	final := filepath.Join(out, title+".exe")
	if inUse(final) {
		return nil, fmt.Errorf("%s is running or locked. Close it, then try again", filepath.Base(final))
	}
	src := filepath.Join(work, "source")
	if err := os.MkdirAll(src, 0o755); err != nil {
		return nil, err
	}
	for _, w := range warn {
		log(w)
	}
	log(fmt.Sprintf("%s: %d KB code, %d KB graphics, %s cartridge", title, len(r.Prg)/1024, len(r.Chr)/1024, mapperNames[r.Mapper]))

	if r.Pal {
		log("Using European (PAL) timing, 50 frames a second.")
	}
	log("Disassembling with retrodisasm...")
	asm := filepath.Join(work, "game.asm")
	rom := filepath.Join(work, "game.nes")
	if err := os.WriteFile(rom, d, 0o644); err != nil {
		return nil, err
	}
	if _, e := os.Stat(toolPath("retrodisasm")); e != nil {
		log("  retrodisasm is missing from the tools folder, so I'm using only the built-in analyzer.")
		asm = ""
	} else if msg, err := run(ctx, 3*time.Minute, work, toolPath("retrodisasm"), "-o", asm, rom); err == errStopped {
		return nil, err
	} else if err != nil {
		log("  It couldn't handle this ROM, so I'm using only the built-in analyzer.")
		_ = msg
		os.Remove(asm)
		asm = ""
	}
	es, _ := runtimeFS.ReadDir("runtime")
	for _, e := range es {
		if runtime.GOOS == "windows" && e.Name() == "headless.c" {
			continue
		}
		b, _ := runtimeFS.ReadFile("runtime/" + e.Name())
		if err := os.WriteFile(filepath.Join(src, e.Name()), b, 0o644); err != nil {
			return nil, err
		}
	}
	names := readNames(filepath.Join(out, "names.txt"))
	foundFile := filepath.Join(out, "found.txt")
	romLine := fmt.Sprintf("ROM %x v2\n", sha256.Sum256(d)) // v2: earlier versions could record nonsense after going astray
	if b, err := os.ReadFile(foundFile); err == nil && strings.HasPrefix(string(b), "ROM ") && !strings.HasPrefix(string(b), romLine) {
		os.Remove(foundFile) // it belongs to a different version of the game
	}
	seeds := readSeeds(foundFile)
	ram := readRam(foundFile)
	if ad := os.Getenv("APPDATA"); ad != "" {
		ram = append(ram, readRam(filepath.Join(ad, "NESPort", title+".found2.txt"))...)
		seeds = append(seeds, readSeeds(filepath.Join(ad, "NESPort", title+".found2.txt"))...)
	}
	exe := filepath.Join(work, "game.exe")
	have := map[Seed]bool{}
	for _, s := range seeds {
		have[s] = true
	}
	haveRam := map[string]bool{}
	for _, x := range ram {
		haveRam[ramKey(x)] = true
	}
	rep := filepath.Join(work, "explore.tmp")
	probe := filepath.Join(work, "probe.exe")
	cache := &objCache{ctx: ctx, cc: cc, dir: filepath.Join(work, "obj"), sums: map[string]string{}}
	// collect folds a test run's report into what we know and says how much of it is new.
	collect := func() (spots, routines int) {
		for _, s := range readSeeds(rep) {
			if !have[s] {
				have[s] = true
				seeds = append(seeds, s)
				spots++
			}
		}
		for _, x := range readRam(rep) {
			if k := ramKey(x); !haveRam[k] {
				haveRam[k] = true
				ram = append(ram, x)
				routines++
			}
		}
		return
	}
	explore := func(exe string, limit time.Duration) (string, error) {
		os.Remove(rep)
		msg, err := run(ctx, limit, work, exe, "--explore", "7200", rep)
		if _, e := os.Stat(rep); err == nil && e != nil {
			err = e
		}
		return msg, err
	}
	const players = 3 // each one presses different buttons; all have to come back clean
	player := 1
	os.Setenv("NESPORT_SEED", "1")
	const maxPass = 40 // every pass has to turn up something new, so this is only a backstop
	os.Setenv("NESPORT_TRACE", filepath.Join(work, "trace.txt"))
	os.Remove(filepath.Join(out, "trace.txt"))
	astray := false // the last test run ended in an error
	for i := 0; i < maxPass; i++ {
		p := analyze(r, asm, seeds, names)
		p.Ram = ram
		code := 0
		for _, in := range p.Ins {
			code += in.Op.Len
		}
		log(fmt.Sprintf("Pass %d: %d functions, %d bytes of code, %d jump-table entries", i+1, len(p.Funcs), code, p.Tables))
		if err := p.writeC(src, title); err != nil {
			return nil, err
		}
		if err := cache.build(src, exe, "ramcode.c"); err != nil {
			return nil, err
		}
		if o.NoExplore {
			break
		}
		log("  Test run: playing it automatically to look for missed code...")
		msg, err := explore(exe, 120*time.Second)
		if stopped(ctx) {
			return nil, errStopped
		}
		spots, routines := collect()
		for err == nil && spots+routines == 0 && player < players {
			player++
			os.Setenv("NESPORT_SEED", strconv.Itoa(player))
			msg, err = explore(exe, 60*time.Second)
			spots, routines = collect()
		}
		if routines > 0 {
			log("  The game builds code in RAM. Recording all of it with a throwaway test program...")
			file := filepath.Join(src, "probe.c")
			if err := os.WriteFile(file, []byte(p.probeCode()), 0o644); err != nil {
				return nil, err
			}
			err := cache.build(src, probe, "probe.c")
			os.Remove(file)
			if err != nil {
				return nil, err
			}
			msg, err = explore(probe, 180*time.Second)
			if stopped(ctx) {
				return nil, errStopped
			}
			s, n := collect()
			spots, routines = spots+s, routines+n
			if err != nil {
				log("  That run stopped early: " + why(msg, err))
			}
			log(fmt.Sprintf("  Found %d instructions in RAM and %d missed spots; translating them...", routines, spots))
			continue
		}
		astray = err != nil
		if err != nil {
			log("  Test run stopped early: " + why(msg, err))
		}
		if spots == 0 {
			if err == nil {
				log("  Test runs found no missed code.")
			}
			break
		}
		log(fmt.Sprintf("  Test run found %d missed spots; translating them properly...", spots))
	}
	if b, err := os.ReadFile(filepath.Join(work, "trace.txt")); err == nil && astray {
		os.WriteFile(filepath.Join(out, "trace.txt"), b, 0o644)
		log("")
		log("This game went wrong during its test run, so it probably won't play properly.\nThe details are in trace.txt in the output folder. Send that file to whoever is fixing NESPort; it has no game content in it, only addresses and register values.")
	}
	var sb strings.Builder
	for _, s := range seeds {
		fmt.Fprintf(&sb, "%06X %04X\n", s.Phys, s.Addr)
	}
	for _, x := range ram {
		fmt.Fprintf(&sb, "RAM %04X %X\n", x.PC, x.Bytes)
	}
	if _, err := os.Stat(filepath.Join(out, "names.txt")); os.IsNotExist(err) {
		os.WriteFile(filepath.Join(out, "names.txt"), []byte("# Give things better names, then build again. One per line: address, then name.\n# 0021 player_x\n# C32B move_player\n"), 0o644)
	}
	if sb.Len() > 0 {
		os.WriteFile(foundFile, []byte(romLine+sb.String()), 0o644)
	}
	if err := copyTree(src, filepath.Join(out, "source")); err != nil {
		return nil, fmt.Errorf("can't save the source code: %w", plainErr(err))
	}
	if asm != "" {
		if err := copyFile(asm, filepath.Join(out, "game.asm")); err != nil {
			return nil, fmt.Errorf("can't save game.asm: %w", plainErr(err))
		}
	}
	if err := copyFile(exe, final); err != nil {
		if inUse(final) {
			return nil, fmt.Errorf("%s was started while I was building. Close it, then try again", filepath.Base(final))
		}
		return nil, fmt.Errorf("can't save %s: %w", filepath.Base(final), plainErr(err))
	}
	log("Done: " + final)
	return &Result{Exe: final, Dir: out}, nil
}

// why explains a failed test run: the game's own message if it gave one, otherwise what happened to it.
func why(msg string, err error) string {
	if msg != "" {
		return msg
	}
	if err != nil {
		return err.Error()
	}
	return "it gave no report"
}

func ramKey(x RamCode) string { return fmt.Sprintf("%04X %X", x.PC, x.Bytes) }

// objCache keeps compiled objects between passes so only the files that changed are compiled again.
type objCache struct {
	ctx  context.Context
	cc   string
	dir  string
	sums map[string]string
}

func (c *objCache) build(src, exe, ramFile string) error {
	win := runtime.GOOS == "windows"
	cc, flags := c.cc, []string{"-O0", "-w"}
	files := []string{"game.c", "spare.c", ramFile, "data.c", "hw.c", "explore.c", "headless.c"}
	if win {
		flags = []string{"-B" + filepath.Dir(cc)}
		files[len(files)-1] = "win.c"
	}
	if err := os.MkdirAll(c.dir, 0o755); err != nil {
		return err
	}
	fail := func(msg string, err error) error {
		if err == errStopped {
			return err
		}
		return fmt.Errorf("compiling failed: %v\n%s", err, msg)
	}
	common := ""
	for _, h := range []string{"nes.h", "game.h"} {
		b, _ := os.ReadFile(filepath.Join(src, h))
		common += string(b)
	}
	vars, _ := os.ReadFile(filepath.Join(src, "vars.h"))
	link := append(append([]string{}, flags...), "-o", exe)
	if win {
		link = append(link, "-Wl,-subsystem=windows", "-Wl,-stack=8388608")
	}
	for _, f := range files {
		b, err := os.ReadFile(filepath.Join(src, f))
		if err != nil {
			return err
		}
		if f == "game.c" {
			b = append(b, vars...)
		}
		sum := fmt.Sprintf("%x", sha256.Sum256(append(b, common...)))
		obj := filepath.Join(c.dir, f+".o")
		if c.sums[f] != sum {
			if msg, err := run(c.ctx, 5*time.Minute, src, cc, append(append([]string{}, flags...), "-c", f, "-o", obj)...); err != nil {
				return fail(msg, err)
			}
			c.sums[f] = sum
		}
		link = append(link, obj)
	}
	if win {
		link = append(link, "icon.o", "-lgdi32", "-luser32", "-lkernel32", "-lwinmm")
	}
	if msg, err := run(c.ctx, 5*time.Minute, src, cc, link...); err != nil {
		return fail(msg, err)
	}
	return nil
}
