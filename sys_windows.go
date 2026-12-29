//go:build windows

package main

import (
	"context"
	"debug/pe"
	"fmt"
	"os"
	"os/exec"
	"runtime"
	"strings"
	"sync/atomic"
	"syscall"
	"unsafe"
)

func hideWindow(c *exec.Cmd) {
	c.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: 0x08000000}
}

var (
	u32 = syscall.NewLazyDLL("user32.dll")
	k32 = syscall.NewLazyDLL("kernel32.dll")
	g32 = syscall.NewLazyDLL("gdi32.dll")
	cd  = syscall.NewLazyDLL("comdlg32.dll")
	s32 = syscall.NewLazyDLL("shell32.dll")
)

func call(d *syscall.LazyDLL, name string, a ...uintptr) uintptr {
	r, _, _ := d.NewProc(name).Call(a...)
	return r
}

// ws makes a Windows string. Windows only sees a bare address, so recent strings are kept from the garbage collector.
var recent [64]*uint16
var recentN atomic.Uint32

func ws(s string) uintptr {
	p, _ := syscall.UTF16PtrFromString(strings.ReplaceAll(s, "\x00", " "))
	recent[recentN.Add(1)%64] = p
	return uintptr(unsafe.Pointer(p))
}

const (
	idOpen = 1 + iota
	idPlay
	idFolder
	idSpeed
	msgLog  = 0x8001
	msgDone = 0x8002
)

type wndClass struct {
	Size, Style               uint32
	Proc                      uintptr
	ClsExtra, WndExtra        int32
	Inst, Icon, Cursor, Brush uintptr
	Menu, Name                uintptr
	IconSm                    uintptr
}
type winMsg struct {
	Hwnd    uintptr
	Message uint32
	W, L    uintptr
	Time    uint32
	X, Y    int32
	Private uint32
}
type openName struct {
	Size                                 uint32
	Owner, Inst, Filter, CustomFilter    uintptr
	MaxCustom, FilterIndex               uint32
	File                                 uintptr
	MaxFile                              uint32
	FileTitle                            uintptr
	MaxFileTitle                         uint32
	InitialDir, Title                    uintptr
	Flags                                uint32
	FileOffset, FileExt                  uint16
	DefExt, CustData, Hook, Template, Pv uintptr
	Reserved, FlagsEx                    uint32
}

var main_, logBox, bOpen, bPlay, bFolder, speed, bar uintptr
var busy, closing bool
var stop context.CancelFunc
var dpi = 96
var font uintptr

// Handed to Windows by address, so they must not live on a stack that can move.
var (
	class  wndClass
	event  winMsg
	client [4]int32
	choose openName
	icc    = [2]uint32{8, 0x20}
	name   [32768]uint16
)
var last *Result
var logs = make(chan string, 1000)

func addLog(s string) {
	s = strings.ReplaceAll(s, "\r\n", "\n")
	s = strings.ReplaceAll(s, "\n", "\r\n") + "\r\n"
	n := call(u32, "GetWindowTextLengthW", logBox)
	call(u32, "SendMessageW", logBox, 0xB1, n, n)
	call(u32, "SendMessageW", logBox, 0xC2, 0, ws(s))
}
func enable(h uintptr, on bool) {
	v := uintptr(0)
	if on {
		v = 1
	}
	call(u32, "EnableWindow", h, v)
}
func start(rom string) {
	if busy {
		return
	}
	busy = true
	mode := call(u32, "SendMessageW", speed, 0x147, 0, 0) // 0 automatic, 1 NTSC, 2 PAL
	var ctx context.Context
	ctx, stop = context.WithCancel(context.Background())
	last = nil
	call(u32, "SetWindowTextW", bOpen, ws("Stop"))
	enable(speed, false)
	call(u32, "ShowWindow", bar, 5)
	call(u32, "SendMessageW", bar, 0x40A, 1, 30)
	enable(bPlay, false)
	enable(bFolder, false)
	call(u32, "SetWindowTextW", logBox, ws(""))
	go func() {
		say := func(s string) { logs <- s; call(u32, "PostMessageW", main_, msgLog, 0, 0) }
		defer func() {
			if e := recover(); e != nil {
				say(fmt.Sprint("Error: something went wrong inside NESPort: ", e))
			}
			call(u32, "PostMessageW", main_, msgDone, 0, 0)
		}()
		r, err := build(Options{Rom: rom, Log: say, Ntsc: mode == 1, Pal: mode == 2, Ctx: ctx})
		if err != nil {
			if err == errStopped {
				say("Stopped.")
			} else {
				say("Error: " + err.Error() + ".")
			}
			return
		}
		last = r
	}()
}
func pick() string {
	name[0] = 0
	flt := syscall.StringToUTF16("NES games (*.nes, *.zip)")
	flt = append(flt, syscall.StringToUTF16("*.nes;*.zip")...)
	flt = append(flt, 0)
	choose = openName{Owner: main_, Filter: uintptr(unsafe.Pointer(&flt[0])), File: uintptr(unsafe.Pointer(&name[0])), MaxFile: uint32(len(name)), Flags: 0x1000 | 0x800 | 0x8 | 0x4 | 0x80000}
	choose.Size = uint32(unsafe.Sizeof(choose))
	ok := call(cd, "GetOpenFileNameW", uintptr(unsafe.Pointer(&choose)))
	runtime.KeepAlive(flt)
	if ok == 0 {
		return ""
	}
	return syscall.UTF16ToString(name[:])
}
func px(n int) int { return n * dpi / 96 }
func getDpi() int {
	if p := u32.NewProc("GetDpiForWindow"); p.Find() == nil {
		if v, _, _ := p.Call(main_); v >= 48 {
			return int(v)
		}
	}
	dc := call(u32, "GetDC", 0)
	v := int(call(g32, "GetDeviceCaps", dc, 88))
	call(u32, "ReleaseDC", 0, dc)
	return max(v, 96)
}
func setFont() {
	old := font
	font = call(g32, "CreateFontW", uintptr(-px(12)), 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 5, 0, ws("Segoe UI"))
	for _, h := range []uintptr{bOpen, bPlay, bFolder, speed, logBox} {
		call(u32, "SendMessageW", h, 0x30, font, 1)
	}
	if old != 0 {
		call(g32, "DeleteObject", old)
	}
}
func layout() {
	call(u32, "GetClientRect", main_, uintptr(unsafe.Pointer(&client)))
	w, h := int(client[2]), int(client[3])
	mv := func(x uintptr, a, b, c, d int) {
		call(u32, "MoveWindow", x, uintptr(a), uintptr(b), uintptr(max(c, 0)), uintptr(max(d, 0)), 1)
	}
	mv(bOpen, px(12), px(12), px(160), px(32))
	mv(bPlay, px(180), px(12), px(90), px(32))
	mv(bFolder, px(278), px(12), px(110), px(32))
	mv(speed, px(400), px(16), px(230), px(200))
	mv(bar, px(12), px(52), w-px(24), px(6))
	mv(logBox, px(12), px(66), w-px(24), h-px(78))
}
func proc(h, m, w, l uintptr) uintptr {
	switch m {
	case 0x05:
		if logBox != 0 {
			layout()
		}
		return 0
	case 0x2E0: // moved to a screen with a different scale
		dpi = int(w & 0xFFFF)
		setFont()
		if l != 0 {
			r := *(*[4]int32)(*(*unsafe.Pointer)(unsafe.Pointer(&l)))
			call(u32, "SetWindowPos", main_, 0, uintptr(r[0]), uintptr(r[1]), uintptr(r[2]-r[0]), uintptr(r[3]-r[1]), 0x14)
		}
		layout()
		return 0
	case 0x10: // closing: let a running build clean up first
		if busy {
			closing = true
			stop()
			call(u32, "ShowWindow", main_, 0)
			return 0
		}
	case 0x11: // Windows is shutting down
		if busy {
			stop()
		}
		return 1
	case 0x02:
		call(u32, "PostQuitMessage", 0)
		return 0
	case 0x111:
		switch w & 0xFFFF {
		case idOpen:
			if busy {
				addLog("Stopping...")
				enable(bOpen, false)
				stop()
			} else if p := pick(); p != "" {
				start(p)
			}
		case idPlay:
			if last != nil {
				c := exec.Command(last.Exe)
				c.Dir = last.Dir
				if err := c.Start(); err != nil {
					addLog("Couldn't start it: " + err.Error())
				} else {
					go c.Wait()
				}
			}
		case idFolder:
			if last != nil {
				call(s32, "ShellExecuteW", 0, ws("open"), ws(last.Dir), 0, 0, 1)
			}
		}
		return 0
	case 0x233: // files dropped on the window
		n := call(s32, "DragQueryFileW", w, 0xFFFFFFFF, 0, 0)
		call(s32, "DragQueryFileW", w, 0, uintptr(unsafe.Pointer(&name[0])), uintptr(len(name)))
		call(s32, "DragFinish", w)
		switch p := syscall.UTF16ToString(name[:]); {
		case busy:
			addLog("One at a time, please: I'm still working on the last game.")
		case n != 1:
			addLog("Drop one game at a time.")
		default:
			start(p)
		}
		return 0
	case msgLog:
		for len(logs) > 0 {
			addLog(<-logs)
		}
		return 0
	case msgDone:
		for len(logs) > 0 {
			addLog(<-logs)
		}
		busy = false
		stop()
		if closing {
			call(u32, "DestroyWindow", main_)
			return 0
		}
		call(u32, "SendMessageW", bar, 0x40A, 0, 0)
		call(u32, "ShowWindow", bar, 0)
		call(u32, "SetWindowTextW", bOpen, ws("Choose a NES game..."))
		enable(bOpen, true)
		enable(speed, true)
		enable(bPlay, last != nil)
		enable(bFolder, last != nil)
		return 0
	}
	return call(u32, "DefWindowProcW", h, m, w, l)
}

// windowed is true for NESPort.exe and false for nesport-cli.exe: the same program, linked for a window or a console.
func windowed() bool {
	self, err := os.Executable()
	if err != nil {
		return false
	}
	f, err := pe.Open(self)
	if err != nil {
		return false
	}
	defer f.Close()
	h, ok := f.OptionalHeader.(*pe.OptionalHeader64)
	return ok && h.Subsystem == 2
}

func gui() {
	runtime.LockOSThread()
	inst := call(k32, "GetModuleHandleW", 0)
	if c := syscall.NewLazyDLL("comctl32.dll"); c.NewProc("InitCommonControlsEx").Find() == nil {
		call(c, "InitCommonControlsEx", uintptr(unsafe.Pointer(&icc)))
	}
	class = wndClass{Proc: syscall.NewCallback(proc), Inst: inst, Cursor: call(u32, "LoadCursorW", 0, 32512), Icon: call(u32, "LoadIconW", inst, 1), Brush: 16, Name: ws("NESPort")}
	class.Size = uint32(unsafe.Sizeof(class))
	call(u32, "RegisterClassExW", uintptr(unsafe.Pointer(&class)))
	def := uintptr(0x80000000)
	main_ = call(u32, "CreateWindowExW", 0x10, ws("NESPort"), ws("NESPort - NES games to Windows programs"), 0x00CF0000, def, def, 680, 440, 0, 0, inst, 0)
	child := func(cls, txt string, style, id uintptr) uintptr {
		return call(u32, "CreateWindowExW", 0, ws(cls), ws(txt), 0x40000000|style, 0, 0, 10, 10, main_, id, inst, 0)
	}
	const vis = 0x10000000
	bOpen = child("BUTTON", "Choose a NES game...", vis|0x10001, idOpen)
	bPlay = child("BUTTON", "Play it", vis|0x10000, idPlay)
	bFolder = child("BUTTON", "Open folder", vis|0x10000, idFolder)
	speed = child("COMBOBOX", "", vis|0x210003, idSpeed)
	for _, t := range []string{"Speed: automatic", "Speed: American/Japanese (60 Hz)", "Speed: European PAL (50 Hz)"} {
		call(u32, "SendMessageW", speed, 0x143, 0, ws(t))
	}
	call(u32, "SendMessageW", speed, 0x14E, 0, 0)
	bar = child("msctls_progress32", "", 0x8, 0)
	logBox = child("EDIT", "", vis|0x00800000|0x200000|0x4|0x800|0x40, 0)
	call(u32, "SendMessageW", logBox, 0xC5, 1<<20, 0)
	enable(bPlay, false)
	enable(bFolder, false)
	dpi = getDpi()
	setFont()
	call(u32, "SetWindowPos", main_, 0, 0, 0, uintptr(px(680)), uintptr(px(440)), 0x16)
	layout()
	addLog("Choose a .nes file, or drag one onto this window. A .zip with one game in it works too.\n\nYou'll get a folder next to it containing the Windows program, the C source and the assembly.")
	call(u32, "ShowWindow", main_, 1)
	if len(os.Args) == 2 {
		start(os.Args[1])
	}
	for int32(call(u32, "GetMessageW", uintptr(unsafe.Pointer(&event)), 0, 0, 0)) > 0 {
		if call(u32, "IsDialogMessageW", main_, uintptr(unsafe.Pointer(&event))) == 0 {
			call(u32, "TranslateMessage", uintptr(unsafe.Pointer(&event)))
			call(u32, "DispatchMessageW", uintptr(unsafe.Pointer(&event)))
		}
	}
}
