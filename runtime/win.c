/* NESPort runtime: the Windows side - window, menus, keyboard, gamepads, sound, save files. */
#include <windows.h>
#include "nes.h"
void run_game(void); void explore_note(u32, u16); void explore_setup(int, const char *, const char *, int); void explore_fail(const char *); void explore_frame(void);

/* the small part of winmm.dll that we use */
typedef struct { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize; } WFX;
typedef struct WHDR_ { char *lpData; DWORD dwBufferLength, dwBytesRecorded; DWORD_PTR dwUser; DWORD dwFlags, dwLoops; struct WHDR_ *lpNext; DWORD_PTR reserved; } WHDR_;
DWORD WINAPI waveOutOpen(HANDLE *, UINT, const WFX *, DWORD_PTR, DWORD_PTR, DWORD);
DWORD WINAPI waveOutPrepareHeader(HANDLE, WHDR_ *, UINT); DWORD WINAPI waveOutWrite(HANDLE, WHDR_ *, UINT); DWORD WINAPI waveOutReset(HANDLE); DWORD WINAPI waveOutUnprepareHeader(HANDLE, WHDR_ *, UINT); DWORD WINAPI waveOutClose(HANDLE);
DWORD WINAPI timeBeginPeriod(UINT);

enum { M_RESET = 100, M_SAVE, M_LOAD, M_EXIT, M_PAUSE, M_1X = 110, M_FULL = 120, M_TV, M_MUTE, M_KEYS, M_KEYS2, M_DEFKEYS, M_BACK, M_ABOUT, M_REPORT, M_NOLIMIT, M_STRIPES, M_NOSLOW, M_WIDE = 140 /* and the two after it */ };
#define PATHLEN 1200
static HWND win; static HMENU menu; static WCHAR beside[PATHLEN], roaming[PATHLEN]; static int beside_ok; static WINDOWPLACEMENT place = { sizeof(WINDOWPLACEMENT) };
static int muted, paused, full, tv, background_pause, away, scale = 3, wide /* 0 off, 1 = 16:10, 2 = 16:9 */, asking = -1, toast; static u8 held[256];
static const int default_keys[16] = {'X', 'Z', VK_RSHIFT, VK_RETURN, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 'H', 'G', 'T', 'Y', 'W', 'S', 'A', 'D'};
static int keys[16], keys_before[16]; /* 0 = not assigned */
static const char *names[8] = {"A", "B", "Select", "Start", "Up", "Down", "Left", "Right"};
static LARGE_INTEGER freq; static int shown_w, shown_h; /* size of the picture in the window */
typedef struct { DWORD n; WORD b; BYTE lt, rt; short lx, ly, rx, ry; } XPAD;
static DWORD (WINAPI *xget)(DWORD, XPAD *);

/* ------------------------------------------------------------------- files */
/* Files live next to the .exe. When that folder can't be written to, they go to %APPDATA%\NESPort instead. */
static void widen(WCHAR *o, const char *s) { while ((*o++ = (u8)*s++)) {} }
static void join(WCHAR *o, const WCHAR *b, const char *ext) { lstrcpynW(o, b, PATHLEN - 20); widen(o + lstrlenW(o), ext); }
static int read_file(const WCHAR *p, void *d, u32 n) { /* only succeeds if the file is exactly n bytes */
    DWORD got = 0; HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return 0;
    int ok = GetFileSize(f, NULL) == n && ReadFile(f, d, n, &got, NULL) && got == n; CloseHandle(f); return ok;
}
static int load_file(const char *ext, void *d, u32 n) {
    WCHAR p[PATHLEN]; join(p, beside_ok ? beside : roaming, ext); if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) return read_file(p, d, n); /* damaged is not the same as missing */
    join(p, beside_ok ? roaming : beside, ext); return read_file(p, d, n);
}
static int save_file(const char *ext, const void *d, u32 n) { /* writes a new file, then swaps it in, so a crash can't leave half a save */
    WCHAR p[PATHLEN], t[PATHLEN]; join(p, beside_ok ? beside : roaming, ext); lstrcpyW(t, p); widen(t + lstrlenW(t), ".new");
    DWORD put = 0; HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (f == INVALID_HANDLE_VALUE) return 0;
    int ok = WriteFile(f, d, n, &put, NULL) && put == n && FlushFileBuffers(f); CloseHandle(f);
    if (ok) ok = MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); if (!ok) DeleteFileW(t); return ok;
}
static void find_folders(void) {
    WCHAR t[PATHLEN], *dot; DWORD n = GetModuleFileNameW(NULL, beside, PATHLEN - 20); beside[n < PATHLEN - 20 ? n : PATHLEN - 21] = 0;
    dot = beside + lstrlenW(beside); while (dot > beside && *dot != '.' && *dot != '\\') dot--; if (*dot == '.') *dot = 0;
    n = GetEnvironmentVariableW(L"APPDATA", roaming, PATHLEN - 300); if (!n || n >= PATHLEN - 300) roaming[0] = 0;
    if (roaming[0]) { widen(roaming + lstrlenW(roaming), "\\NESPort"); CreateDirectoryW(roaming, NULL); widen(roaming + lstrlenW(roaming), "\\"); widen(roaming + lstrlenW(roaming), game_title); }
    join(t, beside, ".new"); HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    beside_ok = f != INVALID_HANDLE_VALUE || !roaming[0]; if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
}
static u32 sum(u32 h, const void *d, u32 n) { const u8 *p = d; while (n--) h = (h ^ *p++) * 16777619u; return h; }

int ghost_fatal(void);
void fatal(const char *m) { if (ghost_fatal()) return; if (exploring) explore_fail(m); MessageBoxA(win, m, game_title, MB_ICONERROR); }
static void title(void) {
    char b[300];
    if (asking >= 0) wsprintfA(b, "Player %d: press the key for %s (Esc cancels)", asking / 8 + 1, names[asking & 7]); else wsprintfA(b, "%s%s", game_title, paused ? " (paused)" : "");
    toast = 0; SetWindowTextA(win, b);
}
static void say(const char *m) { char b[300]; wsprintfA(b, "%s - %s", game_title, m); SetWindowTextA(win, b); toast = 120; }
void write_report(FILE *f);
static double took[3]; static int slow_n, pic_n; /* milliseconds: whole picture, the game's part, drawing; for the bug report */
static void report(void) { /* F8: saves what the game just did to the screen, for whoever is fixing NESPort */
    WCHAR p[PATHLEN]; join(p, beside_ok ? beside : roaming, " bug.txt"); FILE *f = _wfopen(p, L"w"); if (!f) { say("couldn't save the bug report"); return; }
    { RECT c; GetClientRect(win, &c); write_report(f); fprintf(f, "window %d x %d, picture %d x %d, full %d, tv %d\n", (int)c.right, (int)c.bottom, shown_w, shown_h, full, tv); fprintf(f, "speed: a picture every %.2f ms, game %.2f, drawing %.2f; %d of %d pictures late; no slowdown %d\n", took[0], took[1], took[2], slow_n, pic_n, no_slowdown); } fclose(f); say("bug report saved");
}
typedef struct { u32 tag, size, game, check; NES nes; } StateFile;
int plat_state(int save) {
    static StateFile f; static u32 game; int ok = 0; const u32 tag = 0x3253504E; /* "NPS2" */
    if (!game) game = sum(sum(2166136261u, prg, prg_size), chr_rom, chr_size);
    if (save) { f.tag = tag; f.size = sizeof(NES); f.game = game; f.nes = nes; f.check = sum(2166136261u, &f.nes, sizeof(NES)); ok = save_file(".state", &f, sizeof f); say(ok ? "state saved" : "couldn't save the state"); return ok; }
    if (!load_file(".state", &f, sizeof f)) say("no usable saved state");
    else if (f.tag != tag || f.size != sizeof(NES) || f.game != game || f.check != sum(2166136261u, &f.nes, sizeof(NES))) say("the saved state is from another game or version");
    else { nes = f.nes; ok = 1; say("state loaded"); }
    return ok;
}
static void battery(int save) {
    static u8 last[sizeof nes.wram + sizeof nes.m5.wram], all[sizeof last]; static int failed; if (!has_battery || exploring) return;
    u32 n = mapper_id == 5 ? 0x2000 : wram_size, m = mapper_id == 5 ? sizeof nes.m5.wram : 0; /* MMC5 keeps its extra banks apart */
    if (!save) { if (load_file(".sav", all, n + m)) { memcpy(nes.wram, all, n); memcpy(nes.m5.wram, all + n, m); } }
    memcpy(all, nes.wram, n); memcpy(all + n, nes.m5.wram, m);
    if (!save) { memcpy(last, all, n + m); return; }
    if (!memcmp(last, all, n + m)) return;
    if (save_file(".sav", all, n + m)) { memcpy(last, all, n + m); failed = 0; } else if (!failed) { failed = 1; say("couldn't write the save file"); }
}
static void note(const char *line) {
    WCHAR p[PATHLEN]; DWORD n; if (!roaming[0]) return; join(p, roaming, ".found2.txt");
    HANDLE f = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL); if (f != INVALID_HANDLE_VALUE) { WriteFile(f, line, lstrlenA(line), &n, NULL); CloseHandle(f); }
}
void note_missed(u32 phys, u16 pc) { char b[32]; if (exploring) { explore_note(phys, pc); return; } sprintf(b, "%06X %04X\n", phys, pc); note(b); }
void explore_ram(u16, const char *);
void note_ram(u16 pc, const char *h) { char b[300]; if (exploring) { explore_ram(pc, h); return; } sprintf(b, "RAM %04X %s\n", pc, h); note(b); }
static void setting(int save, const WCHAR *file, const char *sec, const char *key, int *v, int lo, int hi) {
    WCHAR s[24], k[24], b[16]; widen(s, sec); widen(k, key);
    if (save) { wsprintfW(b, L"%d", *v); WritePrivateProfileStringW(s, k, b, file); } else { int x = GetPrivateProfileIntW(s, k, *v, file); if (x >= lo && x <= hi) *v = x; }
}
static void settings(int save) {
    WCHAR p[PATHLEN]; char k[24]; join(p, beside_ok ? beside : roaming, ".ini");
    if (!save && GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) join(p, beside_ok ? roaming : beside, ".ini");
    for (int i = 0; i < 16; i++) { wsprintfA(k, i < 8 ? "Key%s" : "Player2%s", names[i & 7]); setting(save, p, "Controls", k, &keys[i], 0, 254); }
    setting(save, p, "Sound", "Muted", &muted, 0, 1); setting(save, p, "View", "Scale", &scale, 1, 6); setting(save, p, "View", "TvShape", &tv, 0, 1); setting(save, p, "View", "PauseInBackground", &background_pause, 0, 1); setting(save, p, "View", "NoSlowdown", &no_slowdown, 0, 1); setting(save, p, "View", "NoSpriteLimit", &no_sprite_limit, 0, 1); setting(save, p, "View", "HideLines", &hide_stripes, 0, 1); setting(save, p, "View", "Widescreen", &wide, 0, 2);
}

/* ------------------------------------------------------------------ window */
#define PIC_W (256 + 2*wide_margin)
static int width(int h) { return tv ? h * PIC_W * 8 / (240 * 7) : h * PIC_W / 240; } /* a TV shows each pixel 8/7 as wide as it is tall */
static void apply_wide(void) { wide_set(!wide ? 0 : tv ? (wide == 1 ? 40 : 59) : (wide == 1 ? 64 : 85)); for (int i = 0; i < 3; i++) CheckMenuItem(menu, M_WIDE + i, i == wide ? MF_CHECKED : MF_UNCHECKED); } /* TV-shaped pixels need fewer of them to fill the same width */
static void set_scale(int k) {
    int w, h; RECT r = {0, 0, 0, 0}, c, o; scale = k;
    if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &o, 0)) while (wide && k > 1 && width(240 * k) > o.right - o.left) k--; /* a wide picture may not fit at the chosen size */
    h = 240 * k; w = width(h); r.right = w; r.bottom = h; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, TRUE);
    if (IsZoomed(win)) ShowWindow(win, SW_RESTORE);
    SetWindowPos(win, 0, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    GetClientRect(win, &c); GetWindowRect(win, &o); /* the frame is larger on high-DPI screens and when the menu wraps */
    if (c.right != w || c.bottom != h) SetWindowPos(win, 0, 0, 0, o.right - o.left + w - c.right, o.bottom - o.top + h - c.bottom, SWP_NOMOVE | SWP_NOZORDER);
}
static void set_full(int on) {
    if (on == full) return; full = on;
    if (on) {
        MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi; GetWindowPlacement(win, &place); GetMonitorInfoA(MonitorFromWindow(win, MONITOR_DEFAULTTONEAREST), &mi);
        SetMenu(win, NULL); SetWindowLongA(win, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(win, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
    } else { SetWindowLongA(win, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE); SetMenu(win, menu); SetWindowPlacement(win, &place); SetWindowPos(win, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED); }
}
#include "scale.c"
static void paint(HDC dc) {
    RECT r; GetClientRect(win, &r); int w = r.right, h = r.bottom, dh = h, dw = width(h); if (w < 1 || h < 1) return;
    if (dw > w) { dw = w; dh = tv ? w * 240 * 7 / (PIC_W * 8) : w * 240 / PIC_W; }
    int x = (w - dw) / 2, y = (h - dh) / 2;
    const u32 *pic = wide_margin ? wide_screen : screen; int even = dw % PIC_W == 0 && dh % 240 == 0; u32 *b = even ? 0 : enlarge(pic, PIC_W, 240, dw, dh); shown_w = dw; shown_h = dh; /* whole multiples need no care */
    BITMAPINFO bi; memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = PIC_W; bi.bmiHeader.biHeight = -240; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    if (b) { bi.bmiHeader.biWidth = dw; bi.bmiHeader.biHeight = -dh; SetDIBitsToDevice(dc, x, y, dw, dh, 0, 0, 0, dh, b, &bi, DIB_RGB_COLORS); }
    else { SetStretchBltMode(dc, COLORONCOLOR); StretchDIBits(dc, x, y, dw, dh, 0, 0, PIC_W, 240, pic, &bi, DIB_RGB_COLORS, SRCCOPY); }
    if (w > dw) { PatBlt(dc, 0, 0, x, h, BLACKNESS); PatBlt(dc, x + dw, 0, w - x - dw, h, BLACKNESS); }
    if (h > dh) { PatBlt(dc, 0, 0, w, y, BLACKNESS); PatBlt(dc, 0, y + dh, w, h - y - dh, BLACKNESS); }
}
static void check(int id, int on) { CheckMenuItem(menu, id, on ? MF_CHECKED : MF_UNCHECKED); }
static int is_game_key(int k) { for (int i = 0; i < 16; i++) if (keys[i] == k) return 1; return 0; }
static void set_pause(int on) { paused = on; check(M_PAUSE, on); title(); }
static void ask(int first) { asking = first; memcpy(keys_before, keys, sizeof keys); memset(held, 0, sizeof held); title(); }
static void key_down(int k) { /* the shortcuts; keys assigned to the game win over letters */
    switch (k) {
    case VK_F2: want_reset = 1; break; case VK_F5: want_save = 1; break; case VK_F9: want_load = 1; break; case VK_F8: report(); break;
    case VK_F11: set_full(!full); break; case VK_ESCAPE: if (full) set_full(0); break;
    case VK_PAUSE: set_pause(!paused); break; case 'P': if (!is_game_key('P')) set_pause(!paused); break; }
}
static LRESULT CALLBACK proc(HWND hw, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(hw, &ps); paint(dc); EndPaint(hw, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: case WM_DESTROY: want_quit = 1; return 0;
    case WM_ENDSESSION: if (w) battery(1); return 0;
    case WM_ACTIVATE: away = LOWORD(w) == WA_INACTIVE || HIWORD(w); memset(held, 0, sizeof held); return 0;
    case WM_ENTERMENULOOP: case WM_ENTERSIZEMOVE: memset(held, 0, sizeof held); return 0;
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: {
        int k = (int)w & 255, dn = m == WM_KEYDOWN || m == WM_SYSKEYDOWN, fresh = dn && !(l & 0x40000000), alt = (l & 0x20000000) != 0;
        if (k == VK_SHIFT) k = ((l >> 16) & 255) == 0x36 ? VK_RSHIFT : VK_LSHIFT;
        if (k == VK_CONTROL) k = (l >> 24) & 1 ? VK_RCONTROL : VK_LCONTROL;
        if (k == VK_MENU || (alt && dn)) { if (fresh && k == VK_RETURN) { set_full(!full); return 0; } break; } /* Alt opens the menu as usual */
        if (asking >= 0) {
            if (!fresh) return 0;
            if (k == VK_ESCAPE) { asking = -1; memcpy(keys, keys_before, sizeof keys); } else {
                for (int i = 0; i < 16; i++) if (keys[i] == k) keys[i] = 0; /* one key, one job */
                keys[asking] = k; if (!(++asking & 7)) { asking = -1; settings(1); } }
            title(); return 0;
        }
        held[k] = (u8)dn; if (fresh) key_down(k);
        return 0; }
    case WM_COMMAND: { int c = LOWORD(w);
        if (c >= M_1X && c < M_1X + 6) { set_scale(c - M_1X + 1); settings(1); }
        else switch (c) {
        case M_RESET: want_reset = 1; break; case M_SAVE: want_save = 1; break; case M_LOAD: want_load = 1; break; case M_EXIT: want_quit = 1; break;
        case M_PAUSE: set_pause(!paused); break; case M_FULL: set_full(1); break;
        case M_REPORT: report(); break;
        case M_MUTE: muted = !muted; check(M_MUTE, muted); settings(1); break;
        case M_TV: tv = !tv; check(M_TV, tv); settings(1); apply_wide(); if (!IsZoomed(hw)) set_scale(scale); InvalidateRect(hw, NULL, FALSE); break;
        case M_WIDE: case M_WIDE + 1: case M_WIDE + 2: wide = c - M_WIDE; settings(1); apply_wide(); if (!IsZoomed(hw)) set_scale(scale); InvalidateRect(hw, NULL, FALSE); break;
        case M_BACK: background_pause = !background_pause; check(M_BACK, background_pause); settings(1); break;
        case M_STRIPES: hide_stripes = !hide_stripes; check(M_STRIPES, hide_stripes); settings(1); break;
        case M_NOSLOW: no_slowdown = !no_slowdown; check(M_NOSLOW, no_slowdown); settings(1); break;
        case M_NOLIMIT: no_sprite_limit = !no_sprite_limit; check(M_NOLIMIT, no_sprite_limit); settings(1); break;
        case M_KEYS: ask(0); break; case M_KEYS2: ask(8); break;
        case M_DEFKEYS: memcpy(keys, default_keys, sizeof keys); settings(1); say("default keys restored"); break;
        case M_ABOUT: { char b[1100]; wsprintfA(b, "%s\n\nDefault keys\nPlayer 1: arrow keys, X = A, Z = B, Enter = Start, right Shift = Select.\nPlayer 2: W A S D, H = A, G = B, Y = Start, T = Select.\nXbox-style gamepads work too: the first one connected is player 1.\n\nTranslated from 6502 machine code to C and compiled for Windows by NESPort.", game_title); MessageBoxA(hw, b, "About", MB_OK); } }
        return 0; }
    }
    return DefWindowProcA(hw, m, w, l);
}
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } }

/* ------------------------------------------------------- sound and frame rate */
/* The high-resolution clock paces the frames, which keeps motion even. The sound card has its own clock, so the
   frame length is trimmed by up to 1% to hold the queue near QUEUE frames of sound: never empty, never growing. */
#define NB 8
#define QUEUE 3.5
static HANDLE wo; static WHDR_ hdr[NB]; static short bufs[NB][4096]; static int cur;
static double pace_avg = QUEUE;
static double pace_trim(int queued) { /* how much longer than normal this frame should last */
    pace_avg += (queued - pace_avg) / 32; double t = (pace_avg - QUEUE) * 0.01;
    static int dry; dry = queued <= 1 ? dry + 1 : 0;
    if (dry && dry <= 8) return -0.5; /* nearly empty: refill quickly, but don't chase a device that never fills */
    return t > 0.01 ? 0.01 : t < -0.01 ? -0.01 : t;
}
static void sound_close(void) { if (!wo) return; waveOutReset(wo); for (int i = 0; i < NB; i++) waveOutUnprepareHeader(wo, &hdr[i], sizeof hdr[i]); waveOutClose(wo); wo = 0; }
static void sound_open(void) {
    WFX f = {1, 1, 44100, 88200, 2, 16, 0}; if (waveOutOpen(&wo, 0xFFFFFFFF, &f, 0, 0, 0)) { wo = 0; return; }
    memset(hdr, 0, sizeof hdr); cur = 0; pace_avg = QUEUE;
    for (int i = 0; i < NB; i++) { hdr[i].lpData = (char *)bufs[i]; hdr[i].dwBufferLength = sizeof bufs[i]; if (waveOutPrepareHeader(wo, &hdr[i], sizeof hdr[i])) { sound_close(); return; } }
}
static int queued(void) { int q = 0; for (int i = 0; i < NB; i++) if (hdr[i].dwFlags & 16) q++; return q; }
static void sound(void) {
    static LONGLONG due; static int retry; LARGE_INTEGER n; double len = freq.QuadPart / (pal_mode ? 50.0070 : 60.0988);
    if (!wo && ++retry >= 180) { retry = 0; sound_open(); } /* headphones plugged in later, device changed... */
    if (wo) {
        int q = queued(); len *= 1 + pace_trim(q);
        if (q < NB && audio_n > 0) { /* a full queue means the device has stalled; drop this bit rather than wait for it */
            WHDR_ *h = &hdr[cur]; if (muted) memset(audio, 0, audio_n * 2); memcpy(bufs[cur], audio, audio_n * 2); h->dwBufferLength = audio_n * 2; h->dwFlags &= ~1u;
            if (waveOutWrite(wo, h, sizeof *h)) sound_close(); else cur = (cur + 1) % NB;
        }
    }
    QueryPerformanceCounter(&n); due += (LONGLONG)len;
    if (n.QuadPart > due + freq.QuadPart / 20) due = n.QuadPart; /* fell behind (window dragged, computer busy): don't race to catch up */
    while (n.QuadPart < due) { Sleep(1); QueryPerformanceCounter(&n); }
}

/* ---------------------------------------------------------------- controllers */
static int pad(int slot, u8 *r) {
    XPAD p; if (!xget || xget(slot, &p)) return 0; *r = 0;
    if (p.b & 0x1000) *r |= 1; if (p.b & 0x6000) *r |= 2; if (p.b & 0x20) *r |= 4; if (p.b & 0x10) *r |= 8;
    if ((p.b & 1) || p.ly > 12000) *r |= 16; if ((p.b & 2) || p.ly < -12000) *r |= 32; if ((p.b & 4) || p.lx < -12000) *r |= 64; if ((p.b & 8) || p.lx > 12000) *r |= 128;
    return 1;
}
static u8 no_opposites(u8 b) { if ((b & 0x30) == 0x30) b &= ~0x30; if ((b & 0xC0) == 0xC0) b &= ~0xC0; return b; }
static void read_input(void) {
    static int slot[2] = {-1, -1}, n; u8 j[2] = {0, 0}, b;
    if (n++ % 180 == 0) for (int s = 0; s < 4; s++) { /* asking about empty slots is slow, so only look now and then */
        if (s == slot[0] || s == slot[1] || !pad(s, &b)) continue;
        if (slot[0] < 0) slot[0] = s; else if (slot[1] < 0) slot[1] = s;
    }
    for (int i = 0; i < 16; i++) if (held[keys[i] & 255]) j[i >> 3] |= 1 << (i & 7);
    for (int i = 0; i < 2; i++) if (slot[i] >= 0) { if (!pad(slot[i], &b)) slot[i] = -1; else if (!away) j[i] |= b; }
    for (int i = 0; i < 2; i++) nes.joy[i] = asking >= 0 ? 0 : no_opposites(j[i]);
}
void plat_frame(void) {
    static int n; if (exploring) { explore_frame(); return; }
    static LARGE_INTEGER t0; LARGE_INTEGER a, b, c; QueryPerformanceCounter(&a); HDC dc = GetDC(win); paint(dc); ReleaseDC(win, dc); QueryPerformanceCounter(&b); pump(); sound(); QueryPerformanceCounter(&c);
    if (t0.QuadPart) { double k = 1000.0 / freq.QuadPart, g = (a.QuadPart - t0.QuadPart) * k, d = (b.QuadPart - a.QuadPart) * k; took[0] += ((c.QuadPart - t0.QuadPart) * k - took[0]) / 60; took[1] += (g - took[1]) / 60; took[2] += (d - took[2]) / 60; pic_n++; if (g + d > 16.6) slow_n++; }
    t0 = c;
    if (toast && !--toast) title();
    if ((paused || asking >= 0 || (away && background_pause)) && !want_quit) {
        battery(1); SetThreadExecutionState(ES_CONTINUOUS);
        /* a save, load or reset asked for while paused is carried out, then the game pauses again a frame later */
        while ((paused || asking >= 0 || (away && background_pause)) && !want_quit && !want_save && !want_load && !want_reset) { MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT); pump(); if (toast && (toast -= 3) <= 0) title(); }
    }
    if (n % 1800 == 0) SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED); /* gamepad play doesn't count as activity */
    read_input(); if (++n % 300 == 0) battery(1);
}
static void high_dpi(void) { /* draw real pixels instead of being blurred up by Windows */
    HMODULE u = GetModuleHandleA("user32.dll"); BOOL (WINAPI *ctx)(HANDLE) = (void *)GetProcAddress(u, "SetProcessDpiAwarenessContext"); BOOL (WINAPI *old)(void) = (void *)GetProcAddress(u, "SetProcessDPIAware");
    if (ctx && ctx((HANDLE)-4)) return; if (old) old();
}
int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    int ac = __argc; char **av = __argv;
    if (ac >= 4 && !strcmp(av[1], "--explore")) { explore_setup(atoi(av[2]), av[3], ac > 5 ? av[4] : NULL, ac > 5 ? atoi(av[5]) : 0); run_game(); return 0; }
    high_dpi(); find_folders(); memcpy(keys, default_keys, sizeof keys);
    { RECT a; if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &a, 0)) { scale = (a.bottom - a.top) / 330; if (scale < 1) scale = 1; if (scale > 6) scale = 6; } } /* a comfortable first size on any screen */
    hide_stripes = no_slowdown = 1; settings(0);
    WNDCLASSA wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = "NESPortGame"; wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW); wc.hIcon = LoadIconA(inst, (LPCSTR)1);
    RegisterClassA(&wc);
    menu = CreateMenu(); HMENU g = CreatePopupMenu(), v = CreatePopupMenu(), o = CreatePopupMenu();
    AppendMenuA(g, 0, M_PAUSE, is_game_key('P') ? "&Pause\tPause" : "&Pause\tP"); AppendMenuA(g, 0, M_RESET, "&Reset\tF2"); AppendMenuA(g, MF_SEPARATOR, 0, 0); AppendMenuA(g, 0, M_SAVE, "&Save state\tF5"); AppendMenuA(g, 0, M_LOAD, "&Load state\tF9"); AppendMenuA(g, MF_SEPARATOR, 0, 0); AppendMenuA(g, 0, M_EXIT, "E&xit");
    for (int i = 0; i < 6; i++) { char b[8]; wsprintfA(b, "&%dx", i + 1); AppendMenuA(v, 0, M_1X + i, b); } AppendMenuA(v, MF_SEPARATOR, 0, 0); AppendMenuA(v, 0, M_TV, "&TV shape (wider pixels)"); HMENU ws = CreatePopupMenu(); AppendMenuA(ws, 0, M_WIDE, "&Off"); AppendMenuA(ws, 0, M_WIDE + 1, "16:1&0"); AppendMenuA(ws, 0, M_WIDE + 2, "16:&9"); AppendMenuA(v, MF_POPUP, (UINT_PTR)ws, "&Widescreen"); AppendMenuA(v, 0, M_FULL, "&Full screen\tF11");
    AppendMenuA(o, 0, M_KEYS, "Set player &1 keys..."); AppendMenuA(o, 0, M_KEYS2, "Set player &2 keys..."); AppendMenuA(o, 0, M_DEFKEYS, "&Default keys"); AppendMenuA(o, MF_SEPARATOR, 0, 0);
    AppendMenuA(o, 0, M_MUTE, "&Mute sound"); AppendMenuA(o, 0, M_BACK, "Pause in &background"); AppendMenuA(o, 0, M_NOSLOW, "No s&lowdown when much is going on"); AppendMenuA(o, 0, M_NOLIMIT, "&No sprite limit (less flicker)"); AppendMenuA(o, 0, M_STRIPES, "&Hide stray lines above status bars"); AppendMenuA(o, MF_SEPARATOR, 0, 0); AppendMenuA(o, 0, M_REPORT, "Save bug &report\tF8"); AppendMenuA(o, 0, M_ABOUT, "&About");
    AppendMenuA(menu, MF_POPUP, (UINT_PTR)g, "&Game"); AppendMenuA(menu, MF_POPUP, (UINT_PTR)v, "&View"); AppendMenuA(menu, MF_POPUP, (UINT_PTR)o, "&Options");
    win = CreateWindowExA(0, "NESPortGame", game_title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 400, 400, NULL, menu, inst, NULL);
    check(M_MUTE, muted); check(M_TV, tv); check(M_BACK, background_pause); check(M_NOSLOW, no_slowdown); check(M_NOLIMIT, no_sprite_limit); check(M_STRIPES, hide_stripes); apply_wide(); set_scale(scale); title(); ShowWindow(win, SW_SHOW); SetForegroundWindow(win);
    QueryPerformanceFrequency(&freq); timeBeginPeriod(1); sound_open();
    { HMODULE x = LoadLibraryA("xinput1_4.dll"); if (!x) x = LoadLibraryA("xinput9_1_0.dll"); if (x) xget = (void *)GetProcAddress(x, "XInputGetState"); }
    hw_reset(1); battery(0); while (!want_quit) dispatch();
    battery(1); sound_close(); return 0;
}
