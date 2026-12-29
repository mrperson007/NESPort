package main

import (
	"context"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"time"
	"unicode"
)

// Everything is built in a private temporary folder with a plain ASCII path, because the C compiler can't
// open files whose path has other characters. Finished files are then copied to where the user wants them.

var errStopped = fmt.Errorf("stopped")

func plain(s string) bool {
	for _, c := range s {
		if c > 126 {
			return false
		}
	}
	return true
}

func makeWorkDir() (string, error) {
	var last error
	for _, base := range []string{os.TempDir(), os.Getenv("PUBLIC"), os.Getenv("ProgramData")} {
		if base == "" || !plain(base) {
			continue
		}
		if old, err := filepath.Glob(filepath.Join(base, "nesport-*")); err == nil { // left by a crash
			for _, o := range old {
				if st, err := os.Stat(o); err == nil && st.IsDir() && time.Since(st.ModTime()) > 24*time.Hour {
					os.RemoveAll(o)
				}
			}
		}
		d, err := os.MkdirTemp(base, "nesport-")
		if err == nil {
			return d, nil
		}
		last = err
	}
	if last == nil {
		last = fmt.Errorf("no temporary folder with a plain English path")
	}
	return "", fmt.Errorf("can't make a temporary folder: %w", last)
}

// removeDir retries for a moment: Windows keeps a program's file locked briefly after it exits.
func removeDir(d string) {
	for i := 0; i < 20; i++ {
		if os.RemoveAll(d) == nil {
			return
		}
		time.Sleep(100 * time.Millisecond)
	}
}

func copyFile(from, to string) error {
	in, err := os.Open(from)
	if err != nil {
		return err
	}
	defer in.Close()
	tmp := to + ".new"
	out, err := os.Create(tmp)
	if err != nil {
		return err
	}
	_, err = io.Copy(out, in)
	if e := out.Close(); err == nil {
		err = e
	}
	if err == nil {
		os.Chmod(tmp, 0o755)
		for i := 0; ; i++ {
			if err = os.Rename(tmp, to); err == nil || i == 10 {
				break
			}
			time.Sleep(100 * time.Millisecond) // antivirus scanners hold new files for a moment
		}
	}
	if err != nil {
		os.Remove(tmp)
	}
	return err
}

func copyTree(from, to string) error {
	return filepath.WalkDir(from, func(p string, d os.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, _ := filepath.Rel(from, p)
		if d.IsDir() {
			return os.MkdirAll(filepath.Join(to, rel), 0o755)
		}
		return copyFile(p, filepath.Join(to, rel))
	})
}

// findTools checks the tools folder and returns the compiler to use, copied to dir if its path would confuse it.
func findTools(dir string) (cc string, err error) {
	if runtime.GOOS != "windows" {
		return "gcc", nil
	}
	cc = toolPath("tcc/tcc")
	for _, f := range []string{cc, filepath.Join(filepath.Dir(cc), "lib", "libtcc1.a"), filepath.Join(filepath.Dir(cc), "include", "winapi", "windows.h")} {
		if _, e := os.Stat(f); e == nil {
			continue
		}
		return "", fmt.Errorf("part of the \"tools\" folder is missing (%s).\nUnzip the whole NESPort download and keep \"tools\" next to NESPort.exe. If it's already there, your antivirus may have removed the compiler", filepath.Base(f))
	}
	if plain(cc) {
		return cc, nil
	}
	to := filepath.Join(dir, "tcc")
	if err := copyTree(filepath.Dir(cc), to); err != nil {
		return "", fmt.Errorf("can't copy the compiler: %w", err)
	}
	return filepath.Join(to, "tcc.exe"), nil
}

// inUse reports whether an existing program can't be replaced because it's running.
func inUse(exe string) bool {
	f, err := os.OpenFile(exe, os.O_RDWR, 0)
	if err != nil {
		return !os.IsNotExist(err)
	}
	f.Close()
	return false
}

// prepareOut makes the output folder and proves it's writable.
func prepareOut(out string) error {
	if err := os.MkdirAll(out, 0o755); err != nil {
		return err
	}
	f, err := os.CreateTemp(out, "check-*.tmp")
	if err != nil {
		return err
	}
	f.Close()
	return os.Remove(f.Name())
}

func documents() string {
	h, err := os.UserHomeDir()
	if err != nil {
		return ""
	}
	return filepath.Join(h, "Documents", "NESPort")
}

const accents = "ÀAÁAÂAÃAÄAÅAÇCÈEÉEÊEËEÌIÍIÎIÏIÑNÒOÓOÔOÕOÖOØOÙUÚUÛUÜUÝYàaáaâaãaäaåaçcèeéeêeëeìiíiîiïiñnòoóoôoõoöoøoùuúuûuüuýyÿy’'‘'–-—-ŌOōoŪUūu"

// safeTitle turns any text into something that works as a window title, a file name and a C string.
func safeTitle(s string) string {
	acc := []rune(accents)
	var b strings.Builder
	for _, r := range s {
		for i := 0; i < len(acc); i += 2 {
			if acc[i] == r {
				r = acc[i+1]
				break
			}
		}
		switch {
		case unicode.Is(unicode.Mn, r): // loose accents
		case r < 32 || r > 126 || strings.ContainsRune(`<>:"/\|?*%`, r):
			b.WriteByte('_')
		default:
			b.WriteRune(r)
		}
	}
	t := b.String()
	if len(t) > 80 {
		t = t[:80]
	}
	t = strings.Trim(t, " .")
	if strings.Trim(t, "_ .-") == "" {
		return "game"
	}
	stem, _, _ := strings.Cut(strings.ToUpper(t), ".")
	switch strings.TrimSpace(stem) {
	case "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9":
		t = "_" + t // names Windows keeps for devices
	}
	return t
}

func stopped(ctx context.Context) bool { return ctx.Err() != nil }
