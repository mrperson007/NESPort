/* Widescreen plug-ins. Included by hw.c.

   wide.c knows how to continue a scrolling picture from video memory and from what it has seen, and wide_auto.c finds out more by trying; it leaves
   the level or the things alone if a plug-in looks after them. A plug-in knows more: it understands how
   one family of games keeps its level and its enemies. Each is a file wide_<name>.c that ends in a WideGame, listed in wide_games[] below.
   A plug-in is chosen by find(), which recognises pieces of the game's own code or data (never its name or a checksum): 2 = certain, 1 = worth a try, 0 = no. Everything
   it then reads must prove itself against the screen in ready(). Any function may be missing (0).

   LEVEL    ready() once a frame at the start of vertical blank: can the level be read, and does it agree with what is on the screen?
            origin() level pixel (x, y) of the left end of line 0 for a scroll of h (0..mx-1) and v (0..my-1; the picture wraps at mx by my);
                     0 if a part of the picture with that scroll is not the level. Line n is then level line y + n.
            cell()   the 8x8 cell at level column, row (pixels / 8): pattern number and palette; 0 if not known.
   THINGS   The game's sprites have 8-bit positions, so it can't draw beside the screen. So the part of the game that draws its things is
            run on a copy of the machine with the camera pushed aside, once to each side; the sprites made there are noted and the copy
            is thrown away. gh_hook says where in the program that part begins: when the real machine gets there,
            before()  runs first, on the real machine: move the distances at which things wake and sleep.
            copy(px)  runs twice, on the copy: push the camera px pixels to the right (px may be negative) and run the routines with
                      gh_call(). Sprites left in the sprite page are taken: gh_take(px, effect), effect = 1 for those the game places with
                      8 bits only (one on the screen would come round again), 2 if the game
                      leaves out sprites that cross the edge of the screen: then the part of them on the screen is drawn too. Returns 0 if it can't.
            The copy may do anything except wait for an interrupt; video, sound and pads are dead there. */
typedef struct {
    const char *name; int (*find)(void);
    int (*ready)(void); int (*origin)(int h, int v, int mx, int my, int *x, int *y); int (*cell)(int col, int row, Cell *c);
    void (*before)(void); int (*copy)(int px);
    void (*reset)(void);        /* power-up, reset, a state loaded, wide picture on or off: forget, and undo any change to prg[] */
    void (*report)(FILE *f);
    void (*line)(u32 *out);     /* a finished line (out: its pixel 0, the sides from -wide_margin on): repair lines that are not level, like those of a status bar */
} WideGame;
static const WideGame *wg; static int wg_sure; /* a plug-in that is only worth a try leaves the automatic methods (wide_auto.c) at work until it has proved itself */ static struct { int ph; u16 pc; int oam; } gh_hook = {-1, 0, 2}; /* place in the cartridge, address, page of the sprites in RAM */
typedef struct { short x; u8 y, tile, attr, effect; } Ghost; /* effect: 1 see gh_take(), 2 may also be drawn inside the old picture */
static struct { Ghost g[128]; int n; } gh_next, gh_now; static int gh_fresh, gh_ttl, gh_dead, gh_runs, gh_failed; static u64 gh_end;
static NES gh_save;
#define LEN(p) (int)(sizeof p / sizeof *p)
#define W16(i) (prg[i] | prg[(i) + 1] << 8)
static int wide_scan(const short *pat, int n) { /* where these bytes are in the cartridge (-1: any byte); -1 unless there is exactly one such place */
    int at = -1; for (int i = 0; i + n <= prg_size; i++) { int k = 0; while (k < n && (pat[k] < 0 || prg[i + k] == pat[k])) k++; if (k == n) { if (at >= 0) return -1; at = i; } }
    return at;
}
static void gh_call(u16 pc) {
    push(0); push(1); nes.pc = pc; /* returns to $0002 */
    while (!gh_dead && nes.pc != 2) { if (nes.pc < 0x8000) gh_dead = 1; else dispatch(); }
}
/* What stood at the same place of the screen in both runs doesn't belong to the level (a figure in a fixed scene, a sun hanging in the sky): it is on the screen already. */
static struct { u8 o[64][4]; int n; } gh_raw[2];
static int gh_fixed(const Ghost *g, int shift, int other) { u8 x = (u8)(g->x - shift); for (int i = 0; i < gh_raw[other].n; i++) { u8 *o = gh_raw[other].o[i]; if (o[3] == x && o[0] == g->y && o[1] == g->tile && o[2] == g->attr) return 1; } return 0; }
static void gh_take(int shift, int effect) {
    for (int i = 0; i < 64; i++) {
        u8 *o = nes.ram + gh_hook.oam * 256 + i * 4; int x = o[3] + shift, s = shift > 0; if (o[0] >= 0xEF) continue;
        if (gh_raw[s].n < 64) memcpy(gh_raw[s].o[gh_raw[s].n++], o, 4);
        if ((shift > 0 ? x >= (effect == 2 ? 248 : 256) : x < 0) && gh_next.n < 128) { Ghost *g = gh_next.g + gh_next.n++; g->x = (short)x; g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = (u8)effect; }
        o[0] = 0xF8;
    }
}
static int gh_oam_page(void) { return gh_hook.oam; }
static void gh_step(void) { /* the game is about to draw its things; its camera is done for this frame */
    static int was; if (!wide_margin || !src_on) { if (was && wg->reset) wg->reset(); was = 0; return; }
    was = 1;
    if (wg->before) wg->before();
    gh_next.n = gh_raw[0].n = gh_raw[1].n = 0; ghosting = 1; int left = 0; memcpy(&gh_save, &nes, sizeof nes);
    for (int side = 0; side < 2; side++) {
        int shift = side ? wide_margin + 16 : -wide_margin - 16, before = gh_next.n; /* a little further, so things slide out of the picture whole */
        for (int i = 0; i < 256; i += 4) nes.ram[gh_hook.oam * 256 + i] = 0xF8;
        gh_dead = 0; gh_end = nes.next_event = nes.cyc + 150000;
        if (!wg->copy(shift) || gh_dead) gh_next.n = before, gh_failed++;
        memcpy(&nes, &gh_save, sizeof nes); if (!side) left = gh_next.n;
    }
    for (int i = 0; i < gh_next.n; i++) if (gh_fixed(gh_next.g + i, i < left ? -wide_margin - 16 : wide_margin + 16, i < left)) gh_next.g[i].y = 0xF8;
    ghosting = 0; gh_fresh = 1; gh_runs++;
}
static void gh_forget(void) { gh_next.n = gh_now.n = gh_ttl = gh_fresh = 0; if (wg && wg->reset) wg->reset(); }
static void gh_gone(void) { gh_now.n = gh_ttl = 0; } /* the screen went dark */
static void gh_shown(void) { /* the sprites just made go to the video chip now, and so do these */
    if (gh_fresh) { gh_now = gh_next; gh_fresh = 0; gh_ttl = 3; } else if (gh_ttl && !--gh_ttl) gh_now.n = 0;
    for (int i = 0; i < gh_now.n; i++) if (gh_now.g[i].effect == 1) /* small effects are placed with 8 bits only: the same one on the screen wraps round into the copy */
        for (int k = 0; k < 256; k += 4) if (nes.oam[k] == gh_now.g[i].y && nes.oam[k + 1] == gh_now.g[i].tile && nes.oam[k + 3] == (u8)gh_now.g[i].x) { gh_now.g[i].y = 0xF8; break; }
}
static void gh_draw(u32 *out, int skip) { /* onto the finished sides of this line */
    static u8 got[256 + 2*WIDE_MAX + 16]; int h = nes.ctrl & 0x20 ? 16 : 8, m = wide_margin; const u32 *col = colours(); int grey = nes.mask & 1 ? 0x30 : 0x3F; u32 back = col[nes.pal[0] & grey];
    if (!gh_ttl || !gh_now.n) return;
    memset(got, 0, sizeof got); chr_use = USE_SPR;
    for (int i = 0; i < gh_now.n; i++) {
        Ghost *g = gh_now.g + i; int y = nes.line - g->y - 1; if (g->y >= 0xEF || y < 0 || y >= h) continue;
        u8 o[4] = {g->y, g->tile, g->attr, 0}; if (g->attr & 0x80) y = h - 1 - y;
        int adr = sprite_adr(o, y, h), lo = chr_get(adr), hi = chr_get(adr + 8);
        for (int b = 0; b < 8; b++) {
            int x = g->x + b, k = g->attr & 0x40 ? b : 7 - b, c = (lo >> k & 1) | (hi >> k & 1) << 1;
            if (!c || x < -m || x >= 256 + m || (x >= skip && x < 256 && g->effect != 2 && (g->x >= 0 || x > 7)) || got[x + m]) continue; /* the console can't show the rest of a sprite that begins left of the screen */
            got[x + m] = 1; if (!(g->attr & 0x20) || out[x] == back) out[x] = col[nes.pal[0x10 | (g->attr & 3) << 2 | c] & grey];
        }
    }
}

#include "wide_smb3.c"
#include "wide_smb2.c"
#include "wide_noid.c"
#include "wide_duck.c"
#include "wide_castle.c"
#include "wide_smb1.c"
#include "wide_rad.c"
#include "wide_mm2.c"
#include "wide_contra.c"
#include "wide_metroid.c"
#include "wide_zelda.c"
static void source_line(u32 *out) { if (wg && wg->line) wg->line(out); }
static const WideGame *const wide_games[] = {&wide_smb3, &wide_smb2, &wide_noid, &wide_duck, &wide_castle, &wide_smb1, &wide_rad, &wide_mm2, &wide_contra, &wide_metroid, &wide_zelda};
static void wide_find(void) { static int looked; char *off = getenv("NESPORT_NOPLUG"); if (looked++) return; if (off && atoi(off)) { gh_hook.ph = -1; if (atoi(off) == 2) wg = &wide_smb3; return; } /* the variable: to test what works without a plug-in (1), or with one that is only tried (2) */
    for (int sure = 2; sure > 0 && !wg; sure--) for (int i = 0; i < LEN(wide_games) && !wg; i++) { gh_hook.ph = -1; if (wide_games[i]->find() == sure) wg = wide_games[i], wg_sure = sure == 2; }
    if (!wg) gh_hook.ph = -1;
}
static int source_ready(void) { return wg && wg->ready && wg->ready(); }
static int source_origin(int h, int v, int mx, int my, int *x, int *y) { return wg->origin(h, v, mx, my, x, y); }
static int source_cell_at(int col, int row, Cell *c) { return wg->cell(col, row, c); }
static void gh_report(FILE *f) {
    fprintf(f, "things: plug-in %s, runs %d failed %d now %d ttl %d\n", wg ? wg->name : "none", gh_runs, gh_failed, gh_now.n, gh_ttl);
    for (int i = 0; i < gh_now.n; i++) fprintf(f, "%d,%d:%02X/%02X ", gh_now.g[i].x, gh_now.g[i].y, gh_now.g[i].tile, gh_now.g[i].attr); fprintf(f, "\n");
    if (wg && wg->report) wg->report(f);
}
