package main

import (
	"context"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"testing"
	"time"
)

// Super Mario Bros. 3 arms its status-bar interrupt early in vertical blank and then does nothing but wait.
// The interrupt still has to arrive on its scanline, in every frame.
func TestIdleScanlineInterrupt(t *testing.T) {
	if _, err := exec.LookPath("gcc"); err != nil {
		t.Skip("no C compiler")
	}
	r := &Rom{Prg: make([]byte, 0x8000), Chr: make([]byte, 0x2000), Mapper: 4, Pages: 4, Mirror: 1, Wram: 0x2000}
	put := func(at int, b ...byte) { copy(r.Prg[at:], b) }
	put(0x7FFA, 0x00, 0xE1, 0x00, 0xE0, 0x00, 0xE2)
	put(0x6000, 0x78, 0xA2, 0xFF, 0x9A, 0xA9, 0x40, 0x8D, 0x17, 0x40, 0xA9, 0xA8, 0x8D, 0x00, 0x20, 0x58, 0x4C, 0x0F, 0xE0) // enable NMI, CLI, wait forever
	put(0x6100, 0xA9, 0x18, 0x8D, 0x01, 0x20, 0xA9, 0xC0, 0x8D, 0x00, 0xC0, 0x8D, 0x01, 0xC0, 0x8D, 0x01, 0xE0, 0x40)       // NMI: show the screen, latch 192, arm
	put(0x6200, 0x8D, 0x00, 0xE0, 0x8D, 0x01, 0xE0, 0x8D, 0x00, 0xE0, 0x40)                                                 // IRQ: acknowledge
	p := analyze(r, "", nil, nil)
	d := t.TempDir()
	if err := p.writeC(d, "sched"); err != nil {
		t.Fatal(err)
	}
	fs, _ := filepath.Glob("runtime/*.[ch]")
	for _, f := range fs {
		b, _ := os.ReadFile(f)
		os.WriteFile(filepath.Join(d, filepath.Base(f)), b, 0o644)
	}
	if out, err := run(context.Background(), time.Minute, d, "gcc", "-w", "-o", "x", "game.c", "spare.c", "ramcode.c", "data.c", "hw.c", "explore.c", "headless.c"); err != nil {
		t.Fatal(out)
	}
	os.Setenv("NESPORT_TRACE", filepath.Join(d, "log"))
	c := exec.Command(filepath.Join(d, "x"), "--explore", "60", filepath.Join(d, "rep"))
	c.Env = append(os.Environ(), "NESPORT_LOG_AT_END=1")
	c.Run()
	b, _ := os.ReadFile(filepath.Join(d, "log"))
	hits := 0
	for _, m := range regexp.MustCompile(`(?m)^I .*\|(\d+)\.\d+\|\d+$`).FindAllStringSubmatch(string(b), -1) {
		if hits++; m[1] != "191" && m[1] != "192" {
			t.Errorf("interrupt arrived on line %s, want 191 or 192", m[1])
		}
	}
	if hits < 50 {
		t.Errorf("only %d interrupts in 60 frames", hits)
	}
}
