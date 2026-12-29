package main

import (
	"archive/zip"
	"bytes"
	"fmt"
	"io"
	"os"
	"path"
	"strings"
)

const maxRom = 16 << 20

// openRom reads a .nes file, or the one inside a .zip, and explains anything that clearly isn't one.
// It returns the data, the name to title the game after, and warnings to show.
func openRom(file string) (d []byte, name string, warn []string, err error) {
	name = file
	st, err := os.Stat(file)
	if err != nil {
		return nil, "", nil, fmt.Errorf("can't open %s: %w", file, plainErr(err))
	}
	if st.IsDir() {
		return nil, "", nil, fmt.Errorf("%s is a folder. Choose the .nes file inside it", file)
	}
	if st.Size() > 4*maxRom {
		return nil, "", nil, fmt.Errorf("that file is %d MB, which is far too big for a NES game", st.Size()>>20)
	}
	if d, err = os.ReadFile(file); err != nil {
		return nil, "", nil, fmt.Errorf("can't read %s: %w", file, plainErr(err))
	}
	if bytes.HasPrefix(d, []byte("PK\x03\x04")) {
		if d, name, err = unzipRom(d); err != nil {
			return nil, "", nil, err
		}
	}
	has := func(s string) bool { return bytes.HasPrefix(d, []byte(s)) }
	switch {
	case len(d) == 0:
		err = fmt.Errorf("that file is empty")
	case has("7z\xBC\xAF\x27\x1C"), has("Rar!"):
		err = fmt.Errorf("that's a 7-Zip or RAR archive. Extract the .nes file from it first")
	case has("FDS\x1A"), has("\x01*NINTENDO-HVC*"):
		err = fmt.Errorf("that's a Famicom Disk System game. Only cartridge games (.nes) are supported")
	case has("UNIF"):
		err = fmt.Errorf("that's a UNIF file. Only the .nes format is supported")
	case has("NESM\x1A"):
		err = fmt.Errorf("that's an NSF music file, not a game")
	case has("PATCH"), has("BPS1"), has("UPS1"):
		err = fmt.Errorf("that's a patch, not a game. Apply it to the original .nes file first")
	case len(d) < 16 || !has("NES\x1A"):
		if len(d) >= 0x4000 && len(d)%0x2000 == 0 {
			err = fmt.Errorf("this file has no iNES header (the 16 bytes that say what kind of cartridge it is), so it can't be converted. Look for a copy with a header")
		} else {
			err = fmt.Errorf("this isn't a NES game in .nes format")
		}
	}
	if err != nil {
		return nil, "", nil, err
	}
	prg, chr, at := int(d[4])*0x4000, int(d[5])*0x2000, 16
	if d[6]&4 != 0 {
		at += 512
	}
	if d[7]&0x0C == 8 { // NES 2.0
		if d[8]&15 != 0 {
			return nil, "", nil, fmt.Errorf("this game uses cartridge type (mapper) %d, which isn't supported", int(d[6]>>4)|int(d[7]&0xF0)|int(d[8]&15)<<8)
		}
		if d[9] != 0 {
			return nil, "", nil, fmt.Errorf("this NES 2.0 file describes a cartridge size that isn't supported")
		}
		if d[7]&3 != 0 {
			return nil, "", nil, fmt.Errorf("this game is for a different console (Vs. System, PlayChoice or a clone), which isn't supported")
		}
	}
	if prg == 0 {
		return nil, "", nil, fmt.Errorf("the header says this cartridge has no program in it, so the file is probably damaged")
	}
	if len(d) < at+prg {
		return nil, "", nil, fmt.Errorf("this file is cut short: the header promises %d KB of code but only %d KB is there. Get a fresh copy", prg/1024, max(0, len(d)-at)/1024)
	}
	if n := len(d) - at - prg; n < chr {
		warn = append(warn, fmt.Sprintf("Warning: the file is cut short. %d KB of its %d KB of graphics is missing, so the picture will probably be wrong.", (chr-n+1023)/1024, chr/1024))
	}
	if v := int(d[at+prg-4]) | int(d[at+prg-3])<<8; v < 0x8000 {
		warn = append(warn, fmt.Sprintf("Warning: the start address in this file ($%04X) isn't in the cartridge. The file may be damaged.", v))
	}
	return
}

func unzipRom(d []byte) ([]byte, string, error) {
	z, err := zip.NewReader(bytes.NewReader(d), int64(len(d)))
	if err != nil {
		return nil, "", fmt.Errorf("that .zip file is damaged: %w", err)
	}
	var found []*zip.File
	for _, f := range z.File {
		base := path.Base(strings.ReplaceAll(f.Name, "\\", "/"))
		if strings.HasSuffix(strings.ToLower(base), ".nes") && !strings.HasPrefix(base, "._") {
			found = append(found, f)
		}
	}
	if len(found) == 0 {
		return nil, "", fmt.Errorf("there's no .nes file in that .zip")
	}
	if len(found) > 1 {
		return nil, "", fmt.Errorf("that .zip holds %d games. Extract it and choose one of the .nes files", len(found))
	}
	f := found[0]
	if f.Flags&1 != 0 {
		return nil, "", fmt.Errorf("that .zip needs a password. Extract the .nes file first")
	}
	r, err := f.Open()
	if err == nil {
		defer r.Close()
		var b []byte
		if b, err = io.ReadAll(io.LimitReader(r, maxRom+1)); err == nil {
			if len(b) > maxRom {
				return nil, "", fmt.Errorf("the game in that .zip is far too big to be real")
			}
			return b, path.Base(strings.ReplaceAll(f.Name, "\\", "/")), nil
		}
	}
	return nil, "", fmt.Errorf("can't extract the game from that .zip: %w", err)
}

// plainErr drops the operation and path that Go puts in front of system errors.
func plainErr(err error) error {
	if e, ok := err.(*os.PathError); ok {
		return e.Err
	}
	return err
}
