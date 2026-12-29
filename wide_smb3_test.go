package main

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// The widescreen source for SMB3-style levels, checked on an invented level (tests/wide/blocks_test.c).
func TestWideSMB3(t *testing.T) {
	cc, err := exec.LookPath("cc")
	if err != nil {
		t.Skip("no C compiler")
	}
	exe := filepath.Join(t.TempDir(), "smb3_test")
	if out, err := exec.Command(cc, "-std=gnu11", "-O1", "-Wall", "-Wno-unused", "-fsanitize=address,undefined", "-o", exe, "tests/wide/blocks_test.c").CombinedOutput(); err != nil {
		t.Fatalf("%v\n%s", err, out)
	}
	if out, err := exec.Command(exe).CombinedOutput(); err != nil {
		t.Fatalf("%v\n%s", err, out)
	}
}
