/* Test harness, not shipped: plays a translated game from a script, without a window. Everything comes from environment variables:
   PLAY   "120:S 130: 200:R 260:RA ..."  from that frame on hold these buttons: A B s(elect) S(tart) U D L R
   LOAD / SAVE  a file with the state of the machine; SAVE is written at the last frame. A state fits only the build that made it... of the same nes.h.
   SHOTS  "100,200,300" or "100-400/20": pictures written to OUT_00100.ppm (OUT: a path prefix)
   RAMLOG  a file: every frame 2K of console RAM, then 8K of cartridge RAM    POKE "frame:addr=val,..." (hex) for experiments, more at poke()
   FILM   "file:step": every step-th picture for judge.py: frame, width, 7 numbers of wide_where(), 256 sprite bytes, then the pixels
   NESPORT_WIDE, NESPORT_NOLIMIT, NESPORT_NOSLOW, NESPORT_STRIPES as in explore.c. Usage: play FRAMES */
#include "nes.h"
void run_game(void); void write_history(const char *);
static int n, last, held; static char *play; static const char *out; static FILE *ramlog, *film; static int film_step = 1; void wide_where(int *o);
int ghost_fatal(void);
void fatal(const char *m) { if (ghost_fatal()) return; fprintf(stderr, "frame %d: %s\n", n, m); exit(3); }
int plat_state(int s) { static NES sv; if (s) sv = nes; else nes = sv; return 1; }
void note_missed(u32 p, u16 pc) { fprintf(stderr, "frame %d: code at $%04X (%06X) was not translated ahead\n", n, pc, p); }
void note_ram(u16 pc, const char *h) { static int k; if (k++ < 5) fprintf(stderr, "frame %d: runs code in RAM at $%04X: %s\n", n, pc, h); }
static int wanted(int f) { char *p = getenv("SHOTS"); while (p && *p) { int a = strtol(p, &p, 10), b = a, s = 1; if (*p == '-') b = strtol(p + 1, &p, 10); if (*p == '/') s = strtol(p + 1, &p, 10); if (f >= a && f <= b && (f - a) % s == 0) return 1; if (*p) p++; } return 0; }
static void put(int a, int v) { if (a < 0x800) nes.ram[a] = v; else nes.wram[a & 0x1FFF] = v; }
static void poke(void) { /* one entry: frame[-last][/step]:address[|address for the high byte[%how many a high one is]]=value[+more each time][@address|address: plus what is there], all but the frames in hex */
    char *p = getenv("POKE"); while (p && *p) {
        int f = strtol(p, &p, 10), l = f, s = 1, a, h = -1, v, d = 0, m = 256; if (*p == '-') l = strtol(p + 1, &p, 10); if (*p == '/') s = strtol(p + 1, &p, 10);
        a = strtol(p + 1, &p, 16); if (*p == '|') h = strtol(p + 1, &p, 16); if (*p == '%') m = strtol(p + 1, &p, 16); v = strtol(p + 1, &p, 16); if (*p == '+') d = strtol(p + 1, &p, 16);
        if (*p == '@') { int lo = strtol(p + 1, &p, 16), hi = strtol(p + 1, &p, 16); v += nes.ram[lo & 0x7FF] | nes.ram[hi & 0x7FF] << 8; }
        if (n >= f && n <= l && (n - f) % s == 0) { v += (n - f) / s * d; v &= 0xFFFF; put(a, v % m); if (h >= 0) put(h, v / m & 255); } if (*p) p++; } }
void plat_frame(void) {
    n++;
    if (n == 1 && getenv("LOAD")) want_load = 1;
    if (wanted(n)) { char f[900]; sprintf(f, "%s_%05d.ppm", out, n); FILE *o = fopen(f, "wb"); int w = 256 + 2*wide_margin; u32 *p = wide_margin ? wide_screen : screen; fprintf(o, "P6\n%d 240\n255\n", w); for (int i = 0; i < w*240; i++) { u8 c[3] = {p[i] >> 16, p[i] >> 8, p[i]}; fwrite(c, 1, 3, o); } fclose(o); }
    if (film && wide_margin && n % film_step == 0) { int h[9] = {n, 256 + 2*wide_margin}; wide_where(h + 2); fwrite(h, 4, 9, film); fwrite(nes.oam, 1, 256, film); fwrite(wide_screen, 4, h[1] * 240, film); }
    if (ramlog) { fwrite(nes.ram, 1, 0x800, ramlog); fwrite(nes.wram, 1, 0x2000, ramlog); }
    while (play && *play) { while (*play == ' ') play++; if (!*play) break; char *q; int f = strtol(play, &q, 10); if (f > n) break; held = 0; for (q++; *q && *q != ' '; q++) { char *k = strchr("ABsSUDLR", *q); if (k) held |= 1 << (k - "ABsSUDLR"); } play = q; }
    nes.joy[0] = held; poke();
    if (n >= last) { if (getenv("SAVE")) { FILE *f = fopen(getenv("SAVE"), "wb"); fwrite(&nes, sizeof nes, 1, f); fclose(f); } if (getenv("REPORT")) { FILE *f = fopen(getenv("REPORT"), "w"); extern void write_report(FILE *); write_report(f); fclose(f); } if (ramlog) fclose(ramlog); if (film) fclose(film); exit(0); }
}
void play_loaded(void);
int main(int c, char **v) {
    last = c > 1 ? atoi(v[1]) : 600; play = getenv("PLAY"); out = getenv("OUT"); if (!out) out = "shot"; if (getenv("RAMLOG")) ramlog = fopen(getenv("RAMLOG"), "wb");
    char *e = getenv("FILM"); if (e) { char f[900]; strcpy(f, e); char *q = strrchr(f, ':'); if (q) *q = 0, film_step = atoi(q + 1); film = fopen(f, "wb"); }
    e = getenv("NESPORT_NOSLOW"); no_slowdown = e && atoi(e); e = getenv("NESPORT_NOLIMIT"); no_sprite_limit = e && atoi(e); e = getenv("NESPORT_STRIPES"); hide_stripes = e && atoi(e); e = getenv("NESPORT_WIDE"); if (e) wide_set(atoi(e));
    if (getenv("LOAD")) { static NES keep; FILE *f = fopen(getenv("LOAD"), "rb"); if (!f || fread(&keep, sizeof keep, 1, f) != 1) fatal("no such state"); fclose(f); NES old = nes; nes = keep; plat_state(1); nes = old; }
    run_game(); return 0;
}
