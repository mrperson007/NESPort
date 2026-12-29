/* NESPort runtime: headless mode the builder uses to find code that static analysis missed.
   --explore FRAMES OUTFILE [SHOT.ppm FRAME]  presses pseudo-random buttons as fast as possible.
   The environment variable NESPORT_RESET_AT=300,900 presses the Reset button at those frames.
   NESPORT_NOLIMIT=1 turns the "no sprite limit" option on, NESPORT_STRIPES=1 "hide lines".
   NESPORT_WIDE=85 turns on widescreen with that many extra pixels on each side. */
#include "nes.h"
static char *ex_ram; static int ex_rn, ex_rcap;
void explore_ram(u16 pc, const char *h) { /* one line for each routine or instruction seen in RAM */
    if (ex_rn + 300 > ex_rcap) { ex_rcap = ex_rcap * 2 + 4096; ex_ram = realloc(ex_ram, ex_rcap); }
    ex_rn += sprintf(ex_ram + ex_rn, "RAM %04X %s\n", pc, h);
}
static const char *ex_out, *ex_shot; static int ex_frames, ex_shot_at, ex_n; static u32 ex_rng = 12345; static u32 ex_hash = 2166136261u;
static struct { u32 phys; u16 pc; } ex_miss[8192]; static int ex_nm;
void explore_note(u32 phys, u16 pc) { if (ex_nm < 8192) { ex_miss[ex_nm].phys = phys; ex_miss[ex_nm++].pc = pc; } }
void explore_setup(int frames, const char *out, const char *shot, int at) { exploring = 1; ex_frames = frames; ex_out = out; ex_shot = shot; ex_shot_at = at; char *e = getenv("NESPORT_NOSLOW"); no_slowdown = e && atoi(e); e = getenv("NESPORT_NOLIMIT"); no_sprite_limit = e && atoi(e); e = getenv("NESPORT_STRIPES"); hide_stripes = e && atoi(e);  char *w = getenv("NESPORT_WIDE"); if (w) wide_set(atoi(w)); }
static void explore_write(int done) {
    FILE *f = fopen(ex_out, "w"); if (!f) return;
    fprintf(f, "frames %d done %d hash %08x\n", ex_n, done, ex_hash);
    for (int i = 0; i < ex_nm; i++) fprintf(f, "%06X %04X\n", ex_miss[i].phys, ex_miss[i].pc);
    if (ex_ram) fputs(ex_ram, f); fclose(f);
}
void write_history(const char *why);
void explore_fail(const char *m) { explore_write(0); write_history(m); fprintf(stderr, "%s\n", m); exit(3); }
static u32 ex_rand(u32 n) { ex_rng = ex_rng * 1103515245u + 12345u; return (ex_rng >> 16) % n; }
/* Plays the way an impatient person would: get past the title, then spend a while in each of a few styles.
   The environment variable NESPORT_SEED picks a different player. */
static u8 explore_play(void) {
    enum { PA = 1, PB = 2, SELECT = 4, START = 8, UP = 16, DOWN = 32, LEFT = 64, RIGHT = 128 };
    static int style, style_left, hold, tap, unpause; static u8 dir, btn;
    if (ex_n < 2) { char *e = getenv("NESPORT_SEED"); if (e) ex_rng += (u32)atoi(e) * 7919u; }
    if (ex_n < 90) return 0;
    if (unpause && !--unpause) { btn = START; tap = 5; } /* a second Start, in case the first one paused the game */
    if (style_left-- <= 0) { style = ex_n < 700 ? 0 : (int)ex_rand(4); style_left = ex_n < 700 ? 700 - ex_n : 500 + (int)ex_rand(900); hold = 0; }
    if (hold-- <= 0) {
        static const u8 ways[8] = {RIGHT, LEFT, UP, DOWN, RIGHT | UP, RIGHT | DOWN, LEFT | UP, LEFT | DOWN};
        hold = 15 + (int)ex_rand(75);
        switch (style) {
        case 0: dir = ex_rand(3) ? 0 : ways[ex_rand(4)]; hold = 8 + (int)ex_rand(12); break; /* menus */
        case 1: dir = ex_rand(8) ? RIGHT : LEFT; break;                                       /* run to the right */
        default: dir = ex_rand(6) ? ways[ex_rand(8)] : 0;                                     /* wander about */
        }
    }
    if (tap > 0) { if (--tap) return dir | btn; btn = 0; return dir; }
    if (!ex_rand(style == 0 ? 24 : 14)) {
        u32 r = ex_rand(100);
        tap = 3 + (int)ex_rand(style == 1 ? 30 : 12);
        if (style == 0) btn = r < 50 ? START : r < 85 ? PA : r < 93 ? PB : SELECT;
        else { btn = r < 60 ? PA : r < 88 ? PB : r < 96 ? PA | PB : r < 98 ? SELECT : START; if (btn == START) { tap = 5; unpause = 50; } }
    }
    return (u8)(style == 1 && (ex_n & 512) ? dir | PB : dir); /* many games run while B is held */
}
static void explore_reset(void) { char *p = getenv("NESPORT_RESET_AT"), *q; while (p && *p) { if (strtol(p, &q, 10) == ex_n && q != p) want_reset = 1; if (*q != ',') break; p = q + 1; } }
void explore_frame(void) {
    ex_n++; explore_reset();
    if (ex_n % 60 == 0) for (int i = 0; i < 61440; i += 1) ex_hash = (ex_hash ^ screen[i]) * 16777619u;
    if (ex_shot && ex_n == ex_shot_at) {
        FILE *f = fopen(ex_shot, "wb"); int w = 256 + 2*wide_margin; u32 *p = wide_margin ? wide_screen : screen; fprintf(f, "P6\n%d 240\n255\n", w);
        for (int i = 0; i < w * 240; i++) { u8 c[3] = {(u8)(p[i] >> 16), (u8)(p[i] >> 8), (u8)p[i]}; fwrite(c, 1, 3, f); }
        fclose(f);
    }
    nes.joy[0] = explore_play();
    if (ex_n >= ex_frames) { explore_write(1); if (getenv("NESPORT_LOG_AT_END")) write_history("finished"); exit(0); }
}
