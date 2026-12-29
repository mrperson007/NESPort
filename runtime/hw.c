/* NESPort runtime: native replacements for the console's video, sound, cartridge and controller hardware. */
#include "nes.h"
NES nes;
/* American (NTSC) and European (PAL) consoles differ in lines per frame and in dots per CPU cycle */
#define LINES (pal_mode ? 312 : 262)
#define FR_IRQ (pal_mode ? 33252 : 29828)
#define PRE (LINES - 1)
#define DOTS(c) (pal_mode ? (u64)(c) * 16 / 5 : (u64)(c) * 3)
#define CYCLES(d) (pal_mode ? ((d) * 5 + 15) / 16 : ((d) + 2) / 3)
u32 screen[256 * 240]; short audio[4096]; int audio_n;
int want_reset, want_quit, want_save, want_load, exploring;
static int frame_ready; extern int plat_state(int save);
static const u32 palette[64] = {
0x666666,0x002A88,0x1412A7,0x3B00A4,0x5C007E,0x6E0040,0x6C0600,0x561D00,0x333500,0x0B4800,0x005200,0x004F08,0x00404D,0,0,0,
0xADADAD,0x155FD9,0x4240FF,0x7527FE,0xA01ACC,0xB71E7B,0xB53120,0x994E00,0x6B6D00,0x388700,0x0C9300,0x008F32,0x007C8D,0,0,0,
0xFFFEFF,0x64B0FF,0x9290FF,0xC676FF,0xF36AFF,0xFE6ECC,0xFE8170,0xEA9E22,0xBCBE00,0x88D800,0x5CE430,0x45E082,0x48CDDE,0x4F4F4F,0,0,
0xFFFEFF,0xC0DFFF,0xD3D2FF,0xE8C8FF,0xFBC2FF,0xFEC4EA,0xFECCC5,0xF7D8A5,0xE4E594,0xCFEF96,0xBDF4AB,0xB3F3CC,0xB5EBF2,0xB8B8B8,0,0};

/* What the game did lately: jumps (test runs only), writes to the video and cartridge chips, and interrupts, each with the
   place on the screen where it happened. Written out when a test run goes astray or the player asks for a bug report. */
#define HIST 65536
static struct { u64 cyc; u16 pc; short line, dot; u8 what, val, s, pg[4]; } hist[HIST]; static u32 nhist;
static int ghosting; /* running on a copy of the machine that will be thrown away: 1 without video, sound and pads (wide_games.c), 2 complete but unseen and silent (wide_auto.c) */
int ghost_fatal(void) { return ghosting; } /* a copy may go astray; that is no reason to bother anybody */
static void remember(char what, u16 pc, u8 val) {
    if (ghosting) return;
    u32 i = nhist++ % HIST; hist[i].cyc = nes.cyc; hist[i].pc = pc; hist[i].what = what; hist[i].val = val; hist[i].s = nes.s; hist[i].line = nes.line; hist[i].dot = nes.dot;
    for (int k = 0; k < 4; k++) hist[i].pg[k] = (u8)nes.page[k];
}
static void dump_bytes(FILE *f, const char *name, const u8 *p, int n) { fprintf(f, "%s", name); for (int i = 0; i < n; i++) fprintf(f, "%s%02X", i % 32 ? " " : "\n", p[i]); fprintf(f, "\n"); }
void write_log(FILE *f, u32 most) {
    fprintf(f, "kind address value | stack | banks | line.dot | cycle   (J jump, P video write, B cartridge write, N frame interrupt, I other interrupt, R back from one, F new frame)\n");
    for (u32 i = nhist > most ? nhist - most : 0; i < nhist; i++) { u32 k = i % HIST; fprintf(f, "%c %04X %02X|%02X|%02X %02X %02X %02X|%d.%d|%llu\n", hist[k].what, hist[k].pc, hist[k].val, hist[k].s, hist[k].pg[0], hist[k].pg[1], hist[k].pg[2], hist[k].pg[3], hist[k].line, hist[k].dot, hist[k].cyc); }
    dump_bytes(f, "stack", nes.ram + 256, 256);
}
void write_history(const char *why) {
    char *name = getenv("NESPORT_TRACE"); FILE *f = name ? fopen(name, "w") : NULL; if (!f) return;
    fprintf(f, "%s\n", why); write_log(f, 6000); fclose(f);
}
/* a bug report: the last two seconds of pictures, the log, and the state of the video hardware (not the graphics themselves) */
static u32 shots[24][256 * 240]; static int nshots;
void keep_picture(void) { static int n; if (n++ % 5 == 0) memcpy(shots[nshots++ % 24], screen, sizeof screen); }
void wide_report(FILE *f); static void gh_report(FILE *f), au_report(FILE *f);
void write_report(FILE *f) {
    fprintf(f, "NESPort bug report 1\nmapper %d pal %d ctrl %02X mask %02X scroll v%04X t%04X x%d irq latch %d count %d on %d\nchr", mapper_id, pal_mode, nes.ctrl, nes.mask, nes.pv, nes.pt, nes.pfx, nes.irq_latch, nes.irq_count, nes.irq_on);
    for (int i = 0; i < 8; i++) fprintf(f, " %X", nes.chr[i]); fprintf(f, " nametables %d %d %d %d\n", nes.nt[0], nes.nt[1], nes.nt[2], nes.nt[3]);
    dump_bytes(f, "mapper registers", nes.m_reg, 16); dump_bytes(f, "palette", nes.pal, 32); dump_bytes(f, "sprites", nes.oam, 256); dump_bytes(f, "ram", nes.ram, 0x800); dump_bytes(f, "nametable memory", nes.vram, 0x800); gh_report(f);
    write_log(f, HIST);
    for (int i = nshots > 24 ? nshots - 24 : 0; i <= nshots; i++) { /* pictures as runs of "count:colour" */
        u32 *p = i == nshots ? screen : shots[i % 24]; fprintf(f, "picture %d\n", i - nshots);
        for (int y = 0; y < 240; y++) { for (int x = 0; x < 256; ) { int n = 1; while (x + n < 256 && p[y*256 + x + n] == p[y*256 + x]) n++; fprintf(f, "%d:%06X ", n, p[y*256 + x] & 0xFFFFFF); x += n; } fprintf(f, "\n"); }
    }
    if (wide_margin) { wide_report(f); au_report(f); }
}

/* ---------------------------------------------------------------- cartridge */
static void hw_sync_write(void);
static void mmc5_sync(void), mmc5_power(void), mmc5_write(u16 a, u8 v), mmc5_line(void), mmc5_sound(void), mmc5_nt_write(u16 a, u8 v), mmc5_tile(int v, int n, int *lo, int *hi, int *at);
static u8 mmc5_read(u16 a), mmc5_chr(int a), mmc5_nt(u16 a); static double mmc5_mix(void); static int mmc5_dots(void);
enum { USE_SPR, USE_BG, USE_DATA }; static int chr_use = USE_DATA; /* who is reading graphics; the MMC5 banks sprites and background separately */
static void nt_set(int m) { /* 0 horizontal, 1 vertical, 2 low, 3 high, 4 four-screen */
    static const int t[5][4] = {{0,0,1,1},{0,1,0,1},{0,0,0,0},{1,1,1,1},{0,1,2,3}};
    for (int i = 0; i < 4; i++) nes.nt[i] = t[m][i];
}
static void prg16(int slot, int b) { int n = prg_size / 0x4000; b = ((b % n) + n) % n; nes.page[slot*2] = b*2; nes.page[slot*2+1] = b*2+1; }
static void prg8(int slot, int b) { int n = prg_size / 0x2000; nes.page[slot] = ((b % n) + n) % n; }
static void prg32(int b) { prg16(0, b*2); prg16(1, b*2+1); }
static void chr1(int s, int b) { int n = (chr_size ? chr_size : 0x8000) / 0x400; nes.chr[s] = b % n; }
static void chr4(int s, int b) { for (int i = 0; i < 4; i++) chr1(s*4+i, b*4+i); }
static void chr8(int b) { for (int i = 0; i < 8; i++) chr1(i, b*8+i); }
#define MMC3_IRQ (mapper_id == 4 || mapper_id == 118 || mapper_id == 119)
#define CHR_IN_RAM 0x10000 /* marks a CHR page that sits in RAM on a board that also has CHR ROM */
#define CHR_OFF 0x20000    /* marks CHR that the cartridge has switched off */
#include "mappers_a.c"
#include "mappers_b.c"
void mapper_sync(void) {
    if (mapb_on()) { mapb_sync(); return; }
    u8 *r = nes.m_reg;
    switch (mapper_id) {
    case 0: prg16(0, 0); prg16(1, -1); chr8(0); break;
    case 1: mmc1_sync(); break;
    case 2: case 71: prg16(0, r[0]); prg16(1, -1); chr8(0); break;
    case 3: prg16(0, 0); prg16(1, -1); chr8(r[0]); break;
    case 4: case 206: { int a = (r[8] & 0x40) ? 2 : 0;
        prg8(a, r[6] & 63); prg8(1, r[7] & 63); prg8(2 - a, -2); prg8(3, -1);
        int x = (r[8] & 0x80) ? 4 : 0;
        chr1(0^x, r[0] & 254); chr1(1^x, r[0] | 1); chr1(2^x, r[1] & 254); chr1(3^x, r[1] | 1);
        for (int i = 0; i < 4; i++) chr1((4+i)^x, r[2+i]);
        break; }
    case 5: mmc5_sync(); break;
    case 7: prg32(r[0] & 15); chr8(0); nt_set(r[0] & 16 ? 3 : 2); break;
    case 11: prg32(r[0] & 3); chr8(r[0] >> 4); break;
    case 34: prg32(r[0]); chr8(0); break;
    case 66: prg32((r[0] >> 4) & 3); chr8(r[0] & 3); break;
    default: mappers_a_sync();
    }
}
void mapper_write(u16 a, u8 v) {
    remember('B', a, v);
    if (mapper_id == 5) { mmc5_write(a, v); return; }
    hw_sync_write(); u8 *r = nes.m_reg;
    if (mapb_on()) { mapb_write(a, v); mapper_sync(); nes.next_event = 0; return; }
    switch (mapper_id) {
    case 1: mmc1_write(a, v); break;
    case 71: if (a >= 0xC000) r[0] = v; break;
    case 4: case 206: case 118: case 119:
        switch (a & 0xE001) {
        case 0x8000: r[8] = v; break;
        case 0x8001: r[r[8] & 7] = v; break;
        case 0xA000: if (mapper_id != 206 && mapper_id != 118 && mirror_mode != 4) nt_set(v & 1 ? 0 : 1); break;
        case 0xC000: nes.irq_latch = v; break;
        case 0xC001: nes.irq_count = 0; nes.irq_reload = 1; break;
        case 0xE000: nes.irq_on = 0; nes.irq_mapper = 0; break;
        case 0xE001: if (MMC3_IRQ) nes.irq_on = 1; break;
        } break;
    default: if (!mappers_a_write(a, v)) r[0] = v;
    }
    mapper_sync(); nes.next_event = 0;
}
static u8 chr_get(int a) {
    if (mapper_id == 5) return mmc5_chr(a);
    int b = nes.chr[(a >> 10) & 7], o = (b & 0xFFFF) * 0x400 + (a & 0x3FF);
    if (b & CHR_OFF) return (u8)a;
    return chr_size && !(b & CHR_IN_RAM) ? chr_rom[o] : nes.chrram[o];
}

/* -------------------------------------------------------------------- video */
static u8 spr_col[264], spr_flag[264]; static int spr_any; /* the last 8 lie beyond the right edge, for wide.c */
static void wide_begin(void), wide_line(void), wide_frame(void), wide_wrote(u16 a, u8 v);
#define RENDER (nes.mask & 0x18)
#define DRAWING (RENDER && (nes.line < 240 || nes.line == PRE))
static void clear_sprites(void) { if (spr_any) { memset(spr_col, 0, sizeof spr_col); spr_any = 0; } }
/* The "no sprite limit" option. The console draws the first 8 sprites it finds on a line and drops the rest, which is
   why busy games flicker. With the option on, eval_sprites() draws the rest too. Nothing the game can observe changes:
   overflow, $2004, sprite 0, timing and the cartridge all still work from the first 8 alone.
   Some games use the limit as a tool: 8 or more filler sprites early in the list use up a line, so that whatever comes
   later disappears (Zelda's top and bottom doors, the swamps in Castlevania II, the black borders in Ninja Gaiden). Fillers
   contribute nothing to the picture themselves, and that is how they are recognised. A line is masked when at least 8 of its sprites
     - sit at exactly the same place (at most one of them can be seen), or
     - are unseen: every pixel of the whole tile is transparent or has the backdrop's colour, or
     - are the same tile, side by side at one height, all behind the background.
   Sprites listed before the first filler are still drawn, since a filler could never have hidden those.
   Limits: a row of 8 or more identical sprites in front of the background is taken for real objects (a health bar, coins), so
   fillers made that way are missed and what they hid will show; so will leftovers that a game never knew were there because
   the console dropped them. The other way round, sprites really stacked 8 deep on one spot keep the limit on their lines. */
int no_sprite_limit;
static int sprite_adr(const u8 *o, int y, int h) { return h == 16 ? (o[1] & 1) * 0x1000 + (o[1] & 254) * 16 + (y & 7) + (y & 8) * 2 : ((nes.ctrl & 8) ? 0x1000 : 0) + o[1] * 16 + y; }
static int sprite_unseen(const u8 *o, int h) {
    int used = 0; /* bit c: colour c occurs in the tile */
    for (int y = 0; y < h; y++) { int adr = sprite_adr(o, y, h); u8 lo = chr_get(adr), hi = chr_get(adr + 8); used |= (lo & ~hi ? 2 : 0) | (hi & ~lo ? 4 : 0) | (lo & hi ? 8 : 0); }
    for (int c = 1; c < 4; c++) if (used >> c & 1 && palette[nes.pal[0x10 | (o[2] & 3) << 2 | c] & 63] != palette[nes.pal[0] & 63]) return 0;
    return 1;
}
static int extra_sprites(int line, int h) { /* list position at which drawing stops on a line with more than 8 sprites; 0 = after 8 as usual */
    const u8 *on[64]; int n = 0, unseen = 0, first = 64, end = 64;
    if (!no_sprite_limit) return 0;
    for (int i = 0; i < 64; i++) if ((unsigned)(line - nes.oam[i*4] - 1) < (unsigned)h) on[n++] = nes.oam + i*4;
    for (int i = 0; i < n; i++) {
        int spot = 0, row = 0, at = (int)(on[i] - nes.oam) / 4;
        for (int k = i; k < n; k++) if (on[k][0] == on[i][0]) { spot += on[k][3] == on[i][3]; row += on[k][1] == on[i][1] && (on[k][2] & on[i][2] & 0x20); }
        if ((spot >= 8 || row >= 8) && at < end) end = at;
        if (sprite_unseen(on[i], h)) { if (!unseen++) first = at; }
    }
    return unseen >= 8 && first < end ? first : end;
}
static void eval_sprites(int line) { /* builds the sprite layer for screen row `line` */
    int h = nes.ctrl & 0x20 ? 16 : 8, n = 0, end = 0;
    clear_sprites(); chr_use = USE_SPR;
    for (int i = 0; i < 64; i++) {
        u8 *o = nes.oam + i*4; int y = line - o[0] - 1;
        if (y < 0 || y >= h) continue;
        if (++n == 9) end = extra_sprites(line, h);
        if (n > 8 && i >= end) break;
        if (o[2] & 0x80) y = h - 1 - y;
        int adr = sprite_adr(o, y, h);
        u8 lo = chr_get(adr), hi = chr_get(adr + 8); spr_any = 1; if (CHR_LATCH && n <= 8) chr_latch(adr + 8);
        for (int b = 0; b < 8; b++) {
            int x = o[3] + b, k = o[2] & 0x40 ? b : 7 - b, c = ((lo >> k) & 1) | ((hi >> k) & 1) << 1;
            if (!c || spr_col[x]) continue;
            spr_col[x] = (u8)(0x10 | (o[2] & 3) << 2 | c); spr_flag[x] = (u8)((o[2] & 0x20) | (i == 0));
        }
    }
}
/* When does this line's search for the next line's sprites hit a ninth one? The chip spends 8 dots on each sprite
   it keeps and 2 on each it skips; once it has 8 it steps through memory diagonally, so it can miss or misjudge. */
static int overflow_dot(void) {
    int h = nes.ctrl & 0x20 ? 16 : 8, t = 65, n = 0, m = 0, i = 0, line = nes.line;
    for (; i < 64 && n < 8; i++) if ((unsigned)(line - nes.oam[i*4]) < (unsigned)h) { n++; t += 8; } else t += 2;
    for (; i < 64; i++, m = (m + 1) & 3, t += 2) if ((unsigned)(line - nes.oam[i*4 + m]) < (unsigned)h) return t + 1;
    return 0;
}
/* What the CPU sees in $2004 while the sprite search is using sprite memory */
static u8 oam_busy(void) {
    if (nes.dot < 65) return 0xFF;
    if (nes.dot > 256) { int i = nes.dot < 321 ? nes.dot - 257 : 0, h = nes.ctrl & 0x20 ? 16 : 8, n = 0; /* sprites found for the next line */
        if ((i & 7) > 3) i |= 3;
        for (int k = 0; k < 64; k++) if ((unsigned)(nes.line - nes.oam[k*4]) < (unsigned)h && n++ == i >> 3) return nes.oam[k*4 + (i & 3)];
        return 0xFF; }
    int h = nes.ctrl & 0x20 ? 16 : 8, t = 65, n = 0;
    for (int i = 0; i < 64; i++) { int in = n < 8 && (unsigned)(nes.line - nes.oam[i*4]) < (unsigned)h, w = in ? 8 : 2; if (nes.dot < t + w) return nes.oam[i*4 + (in ? (nes.dot - t) >> 1 : 0)]; t += w; n += in; }
    return nes.oam[0];
}
static const u32 *colours(void) { /* the palette under the current colour-emphasis bits, which darken the other channels */
    static u32 tab[8][64]; static int ready;
    if (!ready) { ready = 1; for (int e = 0; e < 8; e++) for (int i = 0; i < 64; i++) {
        int r = palette[i] >> 16, g = (palette[i] >> 8) & 255, b = palette[i] & 255, red = pal_mode ? 2 : 1, green = pal_mode ? 1 : 2;
        if ((i & 15) < 14) {
            if (e & ~red) r = r * 209 >> 8; if (e & ~green) g = g * 209 >> 8; if (e & 3) b = b * 209 >> 8; }
        tab[e][i] = r << 16 | g << 8 | b; } }
    return tab[nes.mask >> 5];
}
/* Games switch the picture off for a line or two to change graphics in the middle of the screen, above a status bar for instance,
   which leaves a stripe of plain colour. With this option such a stripe takes the picture of the line below it. Only the finished
   picture is touched, never what the game sees. */
int hide_stripes; static u8 blanked[240];
static void cover_stripes(void) {
    for (int y = 0; y < 240; y++) if (blanked[y]) {
        int a = y, i, ok; while (y < 240 && blanked[y]) y++;
        ok = y - a <= 3 && a >= 8 && y <= 232; for (i = 1; ok && i <= 8; i++) if (blanked[a - i] || blanked[y + i - 1]) ok = 0;
        if (ok) for (i = a; i < y; i++) {
            int w = 256 + 2*wide_margin; memcpy(screen + i * 256, screen + y * 256, 1024);
            if (wide_margin) memcpy(wide_screen + i * w, wide_screen + y * w, w * 4);
        }
    }
}
static void render_span(int x, int x1) {
    static u32 unseen[256]; u32 *out = ghosting ? unseen : screen + nes.line * 256; const u32 *col = colours(); u8 *pal = nes.pal;
    int grey = nes.mask & 1 ? 0x30 : 0x3F, mask = nes.mask;
    if (!RENDER) {
        blanked[nes.line] = 1;
        u32 c = col[pal[(nes.pv & 0x3F00) == 0x3F00 ? (nes.pv & 0x1F & ((nes.pv & 3) ? 31 : 15)) : 0] & grey];
        while (x < x1) out[x++] = c;
        return;
    }
    int spr = spr_any && (mask & 16); chr_use = USE_BG;
    while (x < x1) { /* one background tile, or the part of it inside the span, per turn */
        int fine = (x + nes.pfx) & 7, n = 8 - fine, lo = 0, hi = 0, at = 0; if (n > x1 - x) n = x1 - x;
        if ((mask & 8) || CHR_LATCH || mapper_id == 5) {
            int v = nes.pv;
            if (mapper_id == 5) mmc5_tile(v, (x + nes.pfx) >> 3, &lo, &hi, &at);
            else {
                u8 *nt = nes.vram + nes.nt[(v >> 10) & 3] * 0x400; int ad = ((nes.ctrl & 0x10) << 8) + nt[v & 0x3FF] * 16 + ((v >> 12) & 7);
                lo = chr_get(ad); hi = chr_get(ad + 8); if (CHR_LATCH) chr_latch(ad + 8);
                at = (nt[0x3C0 | ((v >> 4) & 0x38) | ((v >> 2) & 7)] >> (((v >> 4) & 4) | (v & 2))) & 3;
            }
            lo <<= fine; hi <<= fine; at <<= 2;
            if (!(mask & 8)) lo = hi = 0;
            if (x < 8 && !(mask & 2)) { int k = 0xFF >> (8 - x); lo &= k; hi &= k; }
        }
        int done = fine + n == 8;
        if (!spr) {
            if (!((lo | hi) & 0xFF)) { u32 c = col[pal[0] & grey]; while (n--) out[x++] = c; }
            else while (n--) { int bg = ((lo >> 7) & 1) | ((hi >> 6) & 2); lo <<= 1; hi <<= 1; out[x++] = col[pal[bg ? bg | at : 0] & grey]; }
        } else while (n--) {
            int bg = ((lo >> 7) & 1) | ((hi >> 6) & 2), s = spr_col[x], c = bg ? bg | at : 0; lo <<= 1; hi <<= 1;
            if (s && (x > 7 || (mask & 4))) {
                if (bg && (spr_flag[x] & 1) && x < 255) nes.status |= 0x40;
                if (!bg || !(spr_flag[x] & 0x20)) c = s;
            }
            out[x++] = col[pal[c] & grey];
        }
        if (done) { if ((nes.pv & 31) == 31) nes.pv ^= 0x41F; else nes.pv++; }
    }
}
static void inc_y(void) {
    if ((nes.pv & 0x7000) != 0x7000) { nes.pv += 0x1000; return; }
    nes.pv &= 0xFFF; int y = nes.pv & 0x3E0;
    if (y == 0x3A0) nes.pv ^= 0xBA0; else if (y == 0x3E0) nes.pv ^= 0x3E0; else nes.pv += 0x20;
}
static void mmc3_line(void) { /* the oldest chips stay quiet when the counter was at 0 already and simply reloads 0 */
    int quiet = mmc3a && !nes.irq_count && !nes.irq_reload;
    if (!nes.irq_count || nes.irq_reload) { nes.irq_count = nes.irq_latch; nes.irq_reload = 0; } else nes.irq_count--;
    if (!nes.irq_count && nes.irq_on && !quiet) nes.irq_mapper = 1;
}
static void a12(u16 was) { if (MMC3_IRQ && (!RENDER || (nes.line >= 240 && nes.line < PRE)) && !(was & 0x1000) && (nes.pv & 0x1000)) mmc3_line(); }
/* PPU dots, relative to the start of line 241/261, that decide the edge cases around vertical blank */
#define NMI_POLL 3      /* an interrupt must be this old when an instruction ends to be taken there */
#define SKIP_DOT 338    /* rendering must be on here for odd frames to be one dot short */
static void raise_nmi(u64 at) { nes.nmi_pending = 1; nes.nmi_at = at; }
/* The counter ticks when the PPU starts fetching patterns from $1000 after a stretch at $0000. Returns the number
   of dots into this line at which that has happened: 261 for sprites at $1000, 325 for background at $1000 (which
   also ticks once early in the pre-render line, after the quiet of vblank), 0 when the line has no such change. */
static int mmc3_dot(int line, int dot) {
    int bg = nes.ctrl & 0x10, sp = nes.ctrl & 0x28; /* 8x16 sprites: unused slots always fetch from $1000 */
    if (!RENDER || (line >= 240 && line != PRE)) return 0;
    if (bg && line == PRE && dot < 5) return 5;
    if (sp && (!bg || (sp & 0x20))) return dot < 261 ? 261 : 0;
    return bg && !sp && dot < 325 ? 325 : 0;
}
/* On a copy the picture only matters where something depends on it: sprite 0 touching the background, and chips that watch the fetches. */
static void ghost_sprites(int line) { if (CHR_LATCH || (!(nes.status & 0x40) && (unsigned)(line - nes.oam[0] - 1) < (nes.ctrl & 0x20 ? 16u : 8u))) eval_sprites(line); else clear_sprites(); }
static void ghost_span(int x, int x1) {
    if (!RENDER) return;
    if (CHR_LATCH || spr_any) { render_span(x, x1); return; }
    x = ((x1 + nes.pfx) >> 3) - ((x + nes.pfx) >> 3) + (nes.pv & 31); nes.pv = (nes.pv & ~31) | (x & 31); if (x & 32) nes.pv ^= 0x400;
}
static void au_line(void), au_wrote(u16 a), au_dma(void), au_frame(void); static int au_stop(u16 pc);
static void ppu_run(u64 target) {
    if (ghosting == 1) return;
    static const int stop[] = {1, 2, 5, 65, 257, 258, 261, 281, 325, SKIP_DOT, SKIP_DOT + 1, 340, 341};
    while (nes.dots < target) {
        int d = nes.dot, k = 0; while (stop[k] <= d) k++;
        int n = stop[k] - d; if (d == 65 && nes.line < 240 && RENDER) nes.ovf_dot = overflow_dot();
        if ((u64)n > target - nes.dots) n = (int)(target - nes.dots);
        if (d < nes.ovf_dot && d + n > nes.ovf_dot) n = nes.ovf_dot - d;
        int vis = nes.line < 240, pre = nes.line == PRE;
        if (!RENDER && !ghosting && (d == 257 || d + n > 321) && nes.line < 239) blanked[nes.line + 1] = 1; /* switched on again too late: the start of the next line was never fetched, and its scroll is a leftover */
        if (wide_margin && vis && d == 1) { if (ghosting) au_line(); else wide_begin(); }
        if (vis && d >= 1 && d < 257) { if (ghosting) ghost_span(d - 1, d - 1 + n); else render_span(d - 1, d - 1 + n); }
        if (wide_margin && !ghosting && vis && d < 257 && d + n == 257) wide_line();
        if (d == 1) {
            if (nes.line == 241) { if (!nes.vbl_hush) { nes.status |= 0x80; if (nes.ctrl & 0x80) raise_nmi(nes.dots); } nes.vbl_hush = 0; frame_ready = 1; if (!ghosting) { if (wide_margin) wide_frame(); if (hide_stripes) cover_stripes(); memset(blanked, 0, sizeof blanked); } }
            else if (pre) nes.status &= 0x1F;
        }
        if ((vis || pre) && RENDER) {
            if (d == nes.ovf_dot && d) { nes.status |= 0x20; nes.ovf_dot = 0; }
            if (d < 257 && d + n == 257) { if (CHR_LATCH) latch_line_end(); inc_y(); }
            if (d == 257) { nes.oamaddr = 0; nes.pv = (nes.pv & ~0x41F) | (nes.pt & 0x41F); if (vis && nes.line < 239) { if (ghosting) ghost_sprites(nes.line + 1); else eval_sprites(nes.line + 1); } else clear_sprites(); }
            if (d < 281 && d + n == 281 && pre) nes.pv = (nes.pv & 0x41F) | (nes.pt & ~0x41F);
        } else if (d == 257) { clear_sprites(); nes.ovf_dot = 0; }
        if (d == SKIP_DOT) nes.skip_dot = pre && !pal_mode && nes.odd && RENDER;
        if (MMC3_IRQ) { int k = mmc3_dot(nes.line, d); if (k && d + n == k) mmc3_line(); }
        if (mapper_id == 5 && d < 5 && d + n == 5) mmc5_line();
        nes.dots += n; nes.dot += n;
        if (nes.dot == 340 && nes.skip_dot) nes.dot = 341, nes.skip_dot = 0;
        if (nes.dot >= 341) { nes.dot = 0; if (++nes.line == LINES) { nes.line = 0; nes.odd ^= 1; } }
    }
}
static u8 *vptr(u16 a) { return nes.vram + nes.nt[(a >> 10) & 3] * 0x400 + (a & 0x3FF); }
/* $2007 normally steps by 1 or 32; while the screen is being drawn it upsets both scroll counters instead */
static void vnext(void) {
    u16 was = nes.pv;
    if (DRAWING) { if ((nes.pv & 31) == 31) nes.pv ^= 0x41F; else nes.pv++; inc_y(); }
    else nes.pv = (nes.pv + (nes.ctrl & 4 ? 32 : 1)) & 0x7FFF;
    a12(was);
}
/* Undriven bits read back as whatever was last on the chip's own bus, fading out after about 0.6 seconds */
static void bus_drive(int which, u8 v) { static const u8 m[8] = {0, 0xC0, 0x20, 0xE0, 0x1F, 0xDF, 0x3F, 0xFF}; nes.bus = (nes.bus & ~m[which]) | (v & m[which]); for (int i = 0; i < 3; i++) if (which >> i & 1) nes.bus_t[i] = nes.cyc; }
static u8 bus_fade(void) { static const u8 m[3] = {0xC0, 0x20, 0x1F}; for (int i = 0; i < 3; i++) if (nes.cyc - nes.bus_t[i] > 1070000) nes.bus &= ~m[i]; return nes.bus; }
static void oam_put(u8 v) { nes.oam[nes.oamaddr] = (nes.oamaddr & 3) == 2 ? v & 0xE3 : v; nes.oamaddr++; }
static u8 vget(u16 a) { a &= 0x3FFF; chr_use = USE_DATA; if (a >= 0x2000) return mapper_id == 5 ? mmc5_nt(a) : *vptr(a); u8 v = chr_get(a); if (CHR_LATCH) chr_latch(a); return v; }

/* -------------------------------------------------------------------- sound */
static const u8 lens[32] = {10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30};
static const u16 noise_per[16] = {4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068};
static const u16 dmc_per[16] = {428,380,340,320,286,254,226,214,190,160,142,128,106,84,72,54};
static const u16 noise_pal[16] = {4,8,14,30,60,88,118,148,188,236,354,472,708,944,1890,3778};
static const u16 dmc_pal[16] = {398,354,316,298,276,236,210,198,176,148,132,118,98,78,66,50};
static const u8 duty[4] = {0x02, 0x06, 0x1E, 0xF9};
#define ENV(q) do { if (q.start) { q.start = 0; q.env = 15; q.envdiv = q.vol; } else if (q.envdiv) q.envdiv--; else { q.envdiv = q.vol; if (q.env) q.env--; else if (q.halt) q.env = 15; } } while (0)
static int sweep_to(int i) { int d = nes.pu[i].per >> nes.pu[i].sw_sh; return nes.pu[i].sw_neg ? nes.pu[i].per - d - (i == 0) : nes.pu[i].per + d; }
static void quarter(void) {
    ENV(nes.pu[0]); ENV(nes.pu[1]); ENV(nes.no);
    if (nes.tr.linrel) nes.tr.lin = nes.tr.reload; else if (nes.tr.lin) nes.tr.lin--;
    if (!nes.tr.halt) nes.tr.linrel = 0;
}
static void half(void) {
    for (int i = 0; i < 2; i++) {
        if (nes.pu[i].len && !nes.pu[i].halt) nes.pu[i].len--;
        if (!nes.pu[i].sw_div && nes.pu[i].sw_on && nes.pu[i].sw_sh && nes.pu[i].per >= 8) { int t = sweep_to(i); if (t >= 0 && t < 0x800) nes.pu[i].per = (u16)t; }
        if (!nes.pu[i].sw_div || nes.pu[i].sw_rel) { nes.pu[i].sw_div = nes.pu[i].sw_per; nes.pu[i].sw_rel = 0; } else nes.pu[i].sw_div--;
    }
    if (nes.tr.len && !nes.tr.halt) nes.tr.len--;
    if (nes.no.len && !nes.no.halt) nes.no.len--;
}
/* Length counters see a new halt bit or a reload only after this cycle's clocking, and a clock wins over a reload. */
#define SET_LEN(q, v) do { if (q.on) { q.load = lens[(v) >> 3]; q.was = q.len; } } while (0)
#define LATE_LEN(q) do { if (q.load) { if (q.len == q.was) q.len = q.load; q.load = 0; } q.halt = q.halt_new; } while (0)
/* Sample bytes are fetched by stopping the CPU. dm.want counts down through that: 3 the CPU has yet to stop, 2 one more
   idle cycle is needed, 1 ready to read on the next odd cycle, 0 nothing to do. */
static void dmc_want(void) { if (!nes.dm.full && nes.dm.left && !nes.dm.want) nes.dm.want = 3; }
static void dmc_fetch(void) {
    nes.dm.want = 0; if (!nes.dm.left) return;
    nes.dm.buf = mem_read(nes.dm.cur); nes.dm.full = 1;
    nes.dm.cur = nes.dm.cur == 0xFFFF ? 0x8000 : nes.dm.cur + 1;
    if (!--nes.dm.left) { if (nes.dm.loop) { nes.dm.cur = nes.dm.addr; nes.dm.left = nes.dm.len; } else if (nes.dm.irq) nes.irq_dmc = 1; }
}
static double mix(void) {
    int p = 0;
    for (int i = 0; i < 2; i++) if (nes.pu[i].len && nes.pu[i].per >= 8 && (nes.pu[i].sw_neg || sweep_to(i) < 0x800) && (duty[nes.pu[i].duty] >> nes.pu[i].pos & 1)) p += nes.pu[i].cvol ? nes.pu[i].vol : nes.pu[i].env;
    int t = nes.tr.pos < 16 ? 15 - nes.tr.pos : nes.tr.pos - 16;
    int n = nes.no.len && !(nes.no.sh & 1) ? (nes.no.cvol ? nes.no.vol : nes.no.env) : 0;
    static double pt[31], tt[203]; if (!pt[1]) { for (int i = 1; i < 31; i++) pt[i] = 95.52 / (8128.0 / i + 100); for (int i = 1; i < 203; i++) tt[i] = 163.67 / (24329.0 / i + 100); }
    return pt[p] + tt[3*t + 2*n + nes.dm.out];
}
/* One CPU cycle of the frame counter. The IRQ flag is raised on three cycles in a row at the end of mode 0. */
static void frame_counter(void) {
    int t = ++nes.fr_t, end = pal_mode ? (nes.fr_mode ? 41565 : 33253) : (nes.fr_mode ? 37281 : 29829);
    if (t == (pal_mode ? 8313 : 7457) || t == (pal_mode ? 24939 : 22371)) quarter();
    else if (t == (pal_mode ? 16627 : 14913) || t == end) { quarter(); half(); }
    if (!nes.fr_mode && t >= end - 1 && !nes.fr_irqoff) nes.irq_frame = 1;
    if (t == end + 1) nes.fr_t = 0;
    if (nes.fr_delay && !--nes.fr_delay) { nes.fr_t = 0; nes.fr_mode = nes.fr_new; if (nes.fr_mode) { quarter(); half(); } }
}
static void apu_tick(void) {
        int board = mapb_on();
        nes.apu_cyc++;
        frame_counter(); LATE_LEN(nes.pu[0]); LATE_LEN(nes.pu[1]); LATE_LEN(nes.tr); LATE_LEN(nes.no);
        if (nes.dm.stop && !--nes.dm.stop) nes.dm.left = nes.dm.want = 0;
        if (nes.dm.start && !--nes.dm.start) dmc_want();
        if (mapper_id == 5) mmc5_sound(); if (board) mapb_tick();
        if (nes.tr.t) nes.tr.t--; else { nes.tr.t = nes.tr.per; if (nes.tr.len && nes.tr.lin && nes.tr.per > 1) nes.tr.pos = (nes.tr.pos + 1) & 31; }
        if (nes.no.t) nes.no.t--; else { nes.no.t = nes.no.per - 1; int f = (nes.no.sh ^ (nes.no.sh >> (nes.no.mode ? 6 : 1))) & 1; nes.no.sh = (u16)(nes.no.sh >> 1 | f << 14); }
        if (nes.dm.t) nes.dm.t--; else {
            nes.dm.t = nes.dm.per - 1;
            if (!nes.dm.silent) { if (nes.dm.sh & 1) { if (nes.dm.out <= 125) nes.dm.out += 2; } else if (nes.dm.out >= 2) nes.dm.out -= 2; nes.dm.sh >>= 1; }
            if (nes.dm.bits <= 1) { nes.dm.bits = 8; if (nes.dm.full) { nes.dm.silent = 0; nes.dm.sh = nes.dm.buf; nes.dm.full = 0; dmc_want(); } else nes.dm.silent = 1; } else nes.dm.bits--;
        }
        if (nes.apu_cyc & 1) for (int i = 0; i < 2; i++) { if (nes.pu[i].t) nes.pu[i].t--; else { nes.pu[i].t = nes.pu[i].per; nes.pu[i].pos = (nes.pu[i].pos + 1) & 7; } }
        if (exploring) return;
        if (!(nes.apu_cyc & 3)) { nes.samp_acc += mix() + (board ? mapb_mix() : mapper_id == 5 ? mmc5_mix() : 0); nes.samp_n++; }
        nes.samp_t += (44100.0 / (pal_mode ? 1662607.0 : 1789772.7));
        if (nes.samp_t >= 1) {
            nes.samp_t -= 1; double v = nes.samp_n ? nes.samp_acc / nes.samp_n : 0; nes.samp_acc = 0; nes.samp_n = 0;
            nes.hp += (v - nes.hp) * 0.005; v = (v - nes.hp) * 30000; if (v > 32000) v = 32000; if (v < -32000) v = -32000;
            if (audio_n < 4096) audio[audio_n++] = (short)v;
        }
}
static void dma(int page, int addr);
/* Brings the sound chip to the given number of cycles before the CPU's present one. Stops for sample fetches on the way
   move nes.cyc itself. A stop can't begin while the CPU writes, so `write` puts one due on this very cycle off. */
static void apu_run(int before, int write) {
    if (ghosting) return;
    while (nes.apu_cyc + before < nes.cyc) {
        u64 k = nes.apu_cyc + 1; if (nes.dm.want && !(write && k == nes.cyc) && k != nes.wrote_at) dma(-1, -1); else apu_tick();
    }
}
static void apu_write(u16 a, u8 v) {
    int i = (a >> 2) & 1;
    switch (a) {
    case 0x4000: case 0x4004: nes.pu[i].duty = v >> 6; nes.pu[i].halt_new = v >> 5 & 1; nes.pu[i].cvol = v >> 4 & 1; nes.pu[i].vol = v & 15; break;
    case 0x4001: case 0x4005: nes.pu[i].sw_on = v >> 7; nes.pu[i].sw_per = v >> 4 & 7; nes.pu[i].sw_neg = v >> 3 & 1; nes.pu[i].sw_sh = v & 7; nes.pu[i].sw_rel = 1; break;
    case 0x4002: case 0x4006: nes.pu[i].per = (nes.pu[i].per & 0x700) | v; break;
    case 0x4003: case 0x4007: nes.pu[i].per = (nes.pu[i].per & 0xFF) | (v & 7) << 8; SET_LEN(nes.pu[i], v); nes.pu[i].start = 1; nes.pu[i].pos = 0; break;
    case 0x4008: nes.tr.halt_new = v >> 7; nes.tr.reload = v & 127; break;
    case 0x400A: nes.tr.per = (nes.tr.per & 0x700) | v; break;
    case 0x400B: nes.tr.per = (nes.tr.per & 0xFF) | (v & 7) << 8; SET_LEN(nes.tr, v); nes.tr.linrel = 1; break;
    case 0x400C: nes.no.halt_new = v >> 5 & 1; nes.no.cvol = v >> 4 & 1; nes.no.vol = v & 15; break;
    case 0x400E: nes.no.mode = v >> 7; nes.no.per = (pal_mode ? noise_pal : noise_per)[v & 15]; break;
    case 0x400F: SET_LEN(nes.no, v); nes.no.start = 1; break;
    case 0x4010: nes.dm.irq = v >> 7; nes.dm.loop = v >> 6 & 1; nes.dm.per = (pal_mode ? dmc_pal : dmc_per)[v & 15]; if (!nes.dm.irq) nes.irq_dmc = 0; break;
    case 0x4011: nes.dm.out = v & 127; break;
    case 0x4012: nes.dm.addr = 0xC000 + v * 64; break;
    case 0x4013: nes.dm.len = v * 16 + 1; break;
    case 0x4015:
        nes.irq_dmc = 0;
        if (!(nes.pu[0].on = v & 1)) nes.pu[0].len = 0;
        if (!(nes.pu[1].on = v >> 1 & 1)) nes.pu[1].len = 0;
        if (!(nes.tr.on = v >> 2 & 1)) nes.tr.len = 0;
        if (!(nes.no.on = v >> 3 & 1)) nes.no.len = 0;
        if (!(v & 16)) nes.dm.stop = 2 + (nes.cyc & 1); /* both take a sound-chip cycle to get going */
        else if (!nes.dm.left) { nes.dm.cur = nes.dm.addr; nes.dm.left = nes.dm.len; nes.dm.start = 2 + (nes.cyc & 1); }
        break;
    case 0x4017: /* the restart lands on an APU cycle, so it takes 3 or 4 CPU cycles */
        nes.fr_new = v >> 7; nes.fr_irqoff = v >> 6 & 1; if (nes.fr_irqoff) nes.irq_frame = 0;
        nes.fr_delay = 3 + (int)(nes.cyc & 1); break;
    }
}

#include "mmc5.c"
static int gh_oam_page(void); static void gh_gone(void), gh_shown(void), gh_draw(u32 *out, int skip);
#include "wide.c"

/* ------------------------------------------------------------------ the bus */
void hw_sync(void) { apu_run(0, 0); ppu_run(DOTS(nes.cyc)); }
static void hw_sync_write(void) { apu_run(0, 1); ppu_run(DOTS(nes.cyc)); }
static u8 chip_read(u16 a) {
    u8 v = nes.bus;
    if (a < 0x4000) {
        int drv = 0; ppu_run(DOTS(nes.cyc)); v = bus_fade();
        switch (a & 7) {
        case 2:
            if (nes.line == 241) { /* reading just as the flag goes up hides it, the interrupt, or both */
                if (nes.dot == 1) nes.vbl_hush = 1;
                else if (nes.dot <= 3) nes.nmi_pending = 0;
            }
            v = (nes.status & 0xE0) | (nes.bus & 31); nes.status &= 0x7F; nes.pw = 0; drv = 3; break;
        case 4: v = RENDER && nes.line < 240 ? oam_busy() : nes.oam[nes.oamaddr]; drv = 7; break;
        case 7: { u16 p = nes.pv & 0x3FFF;
            if (nes.cyc - nes.r2007 == 1) break; /* the chip misses the second of two reads on neighbouring cycles */
            nes.r2007 = nes.cyc;
            if (p >= 0x3F00) { v = (v & 0xC0) | (nes.pal[p & 31 & ((p & 3) ? 31 : 15)] & (nes.mask & 1 ? 0x30 : 0x3F)); drv = 6; } else { v = nes.readbuf; drv = 7; }
            nes.readbuf = vget(p); vnext(); break; }
        }
        if (frame_ready || nes.nmi_pending) nes.next_event = 0;
        if (drv) bus_drive(drv, v);
        return v;
    }
    if (a == 0x4015) { ppu_run(DOTS(nes.cyc)); v = (nes.pu[0].len > 0) | (nes.pu[1].len > 0) << 1 | (nes.tr.len > 0) << 2 | (nes.no.len > 0) << 3 | (nes.dm.left > 0) << 4 | nes.irq_frame << 6 | nes.irq_dmc << 7; nes.irq_frame = 0; nes.next_event = 0; return v; }
    if (a == 0x4016 || a == 0x4017) { int i = a & 1; if (nes.strobe) nes.shift[i] = nes.joy[i]; v = 0x40 | (nes.shift[i] & 1); nes.shift[i] = nes.shift[i] >> 1 | 0x80; return v; }
    return a >> 8;
}
/* Everything that stops the CPU: sprite copying from `page` (-1 for none), sample fetches, and the two overlapping. Reads
   can only happen on odd cycles. While it is stopped the CPU repeats the read it was in the middle of, at `addr` (-1 for
   one without side effects); a controller sees neighbouring repeats as a single long one. */
static void dma(int page, int addr) {
    u64 was = nes.cyc, left = was - nes.apu_cyc; int first = 1, have = 0, i = page < 0 ? 256 : 0; u8 b = 0;
    if (pal_mode) addr = -1;
    while (first || i < 256 || nes.dm.want) {
        int get = !(nes.apu_cyc & 1), fetch = get && nes.dm.want == 1;
        if (nes.dm.want > 1) nes.dm.want--;
        apu_tick(); nes.cyc = nes.apu_cyc;
        if (fetch) dmc_fetch();
        else if (!first && get && i < 256) { u16 from = (u16)(page << 8 | i); b = from >= 0x2000 && from < 0x4018 ? chip_read(from) : mem_read(from); have = 1; }
        else if (!get && have) { oam_put(b); have = 0; i++; }
        else if (addr >= 0 && (first || addr < 0x4016)) chip_read((u16)addr);
        first = 0;
    }
    nes.cyc = nes.apu_cyc + left;
    if (nes.i_at == was) nes.i_at = nes.cyc;
    if (nes.hold_at == was) nes.hold_at = nes.cyc;
    if (nes.branch_at == was) nes.branch_at = nes.cyc;
    if (nes.wrote_at == was) nes.wrote_at = nes.cyc;
    if (nes.dma_at == was) nes.dma_at = nes.cyc;
}
u8 io_read(u16 a) {
    if (ghosting) return ghosting == 1 ? 0 : chip_read(a);
    apu_run(1, 0); if (nes.dm.want && nes.apu_cyc < nes.cyc) dma(-1, a);
    apu_run(0, 0); return chip_read(a);
}
void io_write(u16 a, u8 v) {
    if (ghosting && (ghosting == 1 || (a >= 0x4000 && a != 0x4016))) {
        if (ghosting == 2 && a == 0x4014) { ppu_run(DOTS(nes.cyc)); for (int i = 0; i < 256; i++) oam_put(mem_read((u16)(v << 8 | i))); nes.cyc += 513 + (nes.cyc & 1); nes.next_event = 0; au_dma(); }
        return;
    }
    if (a < 0x4000) {
        hw_sync_write(); remember('P', a, v); bus_drive(7, v);
        switch (a & 7) {
        case 0:
            if (!(nes.ctrl & 0x80) && (v & 0x80) && (nes.status & 0x80) && !(nes.line == PRE && nes.dot == 1)) raise_nmi(DOTS(nes.cyc));
            else if (!(v & 0x80) && nes.line == 241 && nes.dot <= 3) nes.nmi_pending = 0;
            { int size = (nes.ctrl ^ v) & 0x20; nes.ctrl = v; if (size && nes.ovf_dot > nes.dot) nes.ovf_dot = overflow_dot(); }
            nes.pt = (nes.pt & 0x73FF) | (v & 3) << 10; break;
        case 1: nes.mask = v; break;
        case 3: nes.oamaddr = v; break;
        case 4: if (DRAWING) nes.oamaddr = (nes.oamaddr + 4) & 0xFC; else oam_put(v); break;
        case 5: if (!nes.pw) { nes.pt = (nes.pt & 0x7FE0) | v >> 3; nes.pfx = v & 7; } else nes.pt = (nes.pt & 0x0C1F) | (v & 7) << 12 | (v & 0xF8) << 2; nes.pw ^= 1; break;
        case 6: if (!nes.pw) nes.pt = (nes.pt & 0xFF) | (v & 0x3F) << 8; else { u16 was = nes.pv; nes.pv = nes.pt = (nes.pt & 0x7F00) | v; a12(was); } nes.pw ^= 1; break;
        case 7: { u16 p = nes.pv & 0x3FFF;
            if (p >= 0x3F00) { nes.pal[p & 31] = v & 63; if (!(p & 3)) nes.pal[(p & 31) ^ 16] = v & 63; }
            else if (p >= 0x2000) { if (wide_margin) { if (ghosting) au_wrote(p); else wide_wrote(p, v); } if (mapper_id == 5) mmc5_nt_write(p, v); else *vptr(p) = v; } else if (!chr_size || (nes.chr[p >> 10] & CHR_IN_RAM)) nes.chrram[(nes.chr[p >> 10] & 0xFFFF) * 0x400 + (p & 0x3FF)] = v;
            vnext(); break; }
        }
        nes.next_event = 0; return;
    }
    if (a == 0x4014) { /* interrupts are looked for before the copy starts, then not until one instruction after it */
        apu_run(1, 0); ppu_run(DOTS(nes.cyc - 1)); nes.dma_irq = nes.irq_mapper | nes.irq_frame | nes.irq_dmc; hw_sync_write(); nes.dma_from = nes.cyc;
        dma(v, -1); nes.dma_at = nes.cyc; if (wide_margin && v == gh_oam_page()) gh_shown(); return; }
    if (a == 0x4016) { nes.strobe = v & 1; if (nes.strobe) { nes.shift[0] = nes.joy[0]; nes.shift[1] = nes.joy[1]; } return; }
    if (a < 0x4018) { apu_run(0, 1); apu_write(a, v); nes.next_event = 0; }
}
u8 mem_read(u16 a) {
    if (a < 0x2000) return nes.ram[a & 0x7FF];
    if (mapper_id == 5 && a >= 0x5000) return mmc5_read(a);
    if (a >= 0x8000) return prg[nes.page[(a >> 13) & 3] * 0x2000 + (a & 0x1FFF)];
    if (a >= 0x6000) { u8 v; return mapb_wram(a, &v) ? wram_read(a) : v; }
    return a < 0x4018 ? io_read(a) : a >> 8;
}
void mem_write(u16 a, u8 v) {
    if (a < 0x2000) nes.ram[a & 0x7FF] = v;
    else if (a >= 0x8000 || (mapper_id == 5 && a >= 0x5000)) mapper_write(a, v);
    else if (a >= 0x4020 && mapb_low(a)) mapper_write(a, v);
    else if (a >= 0x6000) { if (mapper_id != 69 || (nes.b.reg[0] & 0xC0) == 0xC0) wram_write(a, v); }
    else if (a < 0x4018) io_write(a, v);
}

/* ------------------------------------------- interrupts and code addressing */
/* End of an interrupt sequence. An NMI that shows up while the sequence is under way takes it over. */
#define TAKEOVER 9
u16 vector(u16 which) {
    hw_sync();
    if (nes.nmi_pending && DOTS(nes.cyc) >= nes.nmi_at + TAKEOVER) { nes.nmi_pending = 0; which = 0xFFFA; }
    nes.hold_at = nes.cyc; nes.next_event = 0; /* the handler's first instruction always runs */
    return (u16)(mem_read(which) | mem_read(which + 1) << 8);
}
static int depth;
#include "wide_games.c"
#include "wide_auto.c"
/* Extra time. A game that has more to do than an NES could do in one picture skips the next one, and everything moves at half speed.
   So between the last line of the picture and the start of the vertical blank, where games don't count time, the picture and sound
   hardware is put ahead: it does nothing until the program has caught up. That is a pause for the hardware and more time for the
   program, and all timing on the screen stays as it was. Even and a multiple of 5, so both clocks keep their step (PAL too). */
#define EXTRA 60000 /* about two more pictures' worth */
int no_slowdown;
static void extra_time(void) {
    static u64 given; if (!no_slowdown || !(nes.line == 240 || (nes.line == 239 && nes.dot > 256)) || nes.nmi_pending || nes.dots - given < 3 * 341 || nes.apu_cyc != nes.cyc) return;
    nes.dots += DOTS(EXTRA); nes.apu_cyc += EXTRA; given = nes.dots;
}
int interrupt(u16 pc) {
    if (ghosting == 1) { if (nes.cyc < gh_end) { nes.next_event = gh_end; return 0; } gh_dead = 1; nes.pc = 3; return 1; }
    for (;;) {
        /* the CPU samples the IRQ line one cycle before an instruction ends */
        int slow = nes.branch_at == nes.cyc; /* a taken branch looks a cycle earlier still */
        apu_run(1 + slow, 0); ppu_run(DOTS(nes.cyc - 1 - slow)); int seen = nes.irq_mapper | nes.irq_frame | nes.irq_dmc;
        u64 before = nes.cyc; hw_sync(); u64 polled = nes.cyc; if (polled != before) seen = nes.irq_mapper | nes.irq_frame | nes.irq_dmc; /* it was stopped in its last cycle */
        if (nes.dma_at == nes.cyc) seen = nes.dma_irq, polled = nes.dma_from;
        if (ghosting) { if ((frame_ready || nes.cyc >= gh_end) && au_stop(pc)) { nes.pc = 3; return 1; } }
        else if (frame_ready) {
            frame_ready = 0; nes.pc = pc; remember('F', pc, 0); if (!exploring) keep_picture(); plat_frame(); audio_n = 0;
            if (want_quit) { nes.pc = 1; return 1; }
            if (want_save) { want_save = 0; plat_state(1); }
            if (want_load) { want_load = 0; if (plat_state(0)) { wide_reset(); gh_forget(); au_reset(0); nes.next_event = 0; return 1; } }
            if (want_reset) { want_reset = 0; hw_reset(0); return 1; }
            if (wide_margin) au_frame();
        }
        int line = nes.irq_mapper | nes.irq_frame | nes.irq_dmc, irq = line && seen && !(nes.i_at == nes.cyc ? nes.i_old : nes.i);
        int nmi = nes.nmi_pending && DOTS(polled) >= nes.nmi_at + NMI_POLL + slow * 3;
        if (nes.hold_at == nes.cyc) nmi = irq = 0;
        if (nmi || irq) {
            u16 vec = nmi ? 0xFFFA : 0xFFFE; int pg[4]; memcpy(pg, nes.page, sizeof pg);
            if (nmi) nes.nmi_pending = 0;
            push(pc >> 8); push((u8)pc); push(get_p()); nes.i = 1; nes.cyc += 7;
            nes.pc = vector(vec);
            if (depth > 40) return 1;
            remember(nmi ? 'N' : 'I', pc, 0);
            depth++; dispatch(); depth--;
            remember('R', nes.pc, 0);
            if (nes.pc != pc || memcmp(pg, nes.page, sizeof pg)) return 1;
            if (nes.cyc < nes.next_event) return 0;
            continue;
        }
        extra_time(); u64 ahead = nes.apu_cyc > nes.cyc ? nes.apu_cyc - nes.cyc : 0;
        int l = nes.line, dots = ((241 - l + LINES) % LINES) * 341 + 2 - nes.dot; if (dots <= 0) dots += LINES * 341;
        if (no_slowdown && l != 240 && dots > 341 + 84) dots -= 341 + 84; /* stop for the extra time as soon as the last line is drawn: the program may not look again for more than a line's time */
        nes.next_event = nes.cyc + CYCLES(dots);
        if (MMC3_IRQ && nes.irq_on && RENDER) { /* next scanline counter tick */
            int k = mmc3_dot(l, nes.dot), w = 0;
            for (int i = 0; !k && i < LINES; i++) { l = (l + 1) % LINES; w += 341; k = mmc3_dot(l, 0); }
            if (k) { w += k - nes.dot; if (nes.next_event > nes.cyc + CYCLES(w)) nes.next_event = nes.cyc + CYCLES(w); }
        }
        if (mapb_on()) { u64 k = mapb_irq_in(); if (nes.next_event > nes.cyc + k) nes.next_event = nes.cyc + k; }
        if (mapper_id == 5) { int w = mmc5_dots(); if (w && nes.next_event > nes.cyc + CYCLES(w)) nes.next_event = nes.cyc + CYCLES(w); }
        if (nes.nmi_pending) nes.next_event = nes.cyc + 1;
        if (!nes.fr_irqoff && (nes.fr_delay || !nes.fr_mode)) {
            int left = nes.fr_delay ? nes.fr_delay : nes.fr_t < FR_IRQ ? FR_IRQ - nes.fr_t : 1;
            if (nes.next_event > nes.cyc + left) nes.next_event = nes.cyc + left;
        }
        if (nes.dm.left) { int k = nes.dm.want || nes.dm.start ? 1 : nes.dm.t + 1 + (nes.dm.bits > 1 ? nes.dm.bits - 1 : 0) * nes.dm.per; if (nes.next_event > nes.cyc + k) nes.next_event = nes.cyc + k; } /* fetches use up CPU time */
        nes.next_event += ahead; if (ghosting && nes.next_event > gh_end) nes.next_event = gh_end;
        if ((line && !nes.i) || nes.hold_at == nes.cyc) nes.next_event = 0; /* arrived too late for this instruction, due after the next */
        return 0;
    }
}
static int *lookup; static u8 *missed; int n_missed;
extern void note_missed(u32 phys, u16 pc);
extern void ram_code(void); void io_unknown(const char *hex); extern void note_ram(u16 pc, const char *hex);
void ram_unknown(void) { /* the game wrote a routine into RAM that no test run has seen */
    static char h[260]; if (ghosting) { want_quit = 1; nes.pc = 1; return; }
    if (mem_read(nes.pc) == 0x4C) { /* only a jump, which games use as a changeable pointer: follow it */
        nes.cyc += 3; nes.pc = mem_read((u16)(nes.pc + 1)) | mem_read((u16)(nes.pc + 2)) << 8; return;
    }
    for (int i = 0; i < 120; i++) sprintf(h + i*2, "%02X", mem_read((u16)(nes.pc + i)));
    io_unknown(h);
}
void io_unknown(const char *h) { /* the same for code run from chip registers, which must not be read twice */
    char b[240]; u16 pc = nes.pc; if (ghosting) { want_quit = 1; nes.pc = 1; return; } note_ram(pc, h);
    sprintf(b, "The game built a new routine in memory at $%04X that hasn't been translated yet.\n\nIt has been noted. Build the game again with NESPort and it will be included.", pc); fatal(b);
    want_quit = 1; nes.pc = 1;
}
void dispatch(void) {
    u16 pc = nes.pc;
    if (exploring && !ghosting) remember('J', pc, nes.a);
    if ((pc == 1 && want_quit) || (ghosting && pc < 8)) { if (ghosting == 2 && !gh_dead) want_quit = 1; return; } /* a copy that has gone astray ends here, or it would stay for ever */
    if (pc < 0x8000 || IN_RAM(pc)) { ram_code(); return; }
    u32 ph = nes.page[(pc >> 13) & 3] * 0x2000 + (pc & 0x1FFF);
    if ((int)ph == gh_hook.ph && !ghosting && pc == gh_hook.pc) gh_step();
    int e = lookup[ph];
    if (e && entries[e - 1].pc == pc) { entries[e - 1].fn(); return; }
    if (!missed[ph] && !ghosting) { missed[ph] = 1; n_missed++; note_missed(ph, pc); }
    spare_pages[ph >> 13]();
}
void hw_reset(int power) {
    wide_reset(); wide_find(); gh_forget(); au_reset(1);
    if (power) {
        memset(&nes, 0, sizeof nes);
        lookup = calloc(prg_size, sizeof(int)); missed = calloc(prg_size, 1);
        for (int i = 0; i < n_entries; i++) lookup[entries[i].phys] = i + 1;
        nes.no.sh = 1; nes.no.per = 4; nes.dm.per = 428; nes.dm.bits = 8; nes.dm.silent = 1; nes.s = 0; nes.zr = 1;
        { static const u8 on[32] = {9,1,0,1,0,2,2,13,8,16,8,36,0,0,4,44,9,1,52,3,0,4,0,20,8,58,0,2,0,32,44,8}; memcpy(nes.pal, on, 32); } /* as measured on a console at power-up */
        nt_set(mirror_mode); nes.m_reg[0] = mapper_id == 1 ? 12 : 0; if (mapper_id == 4 || mapper_id == 206) nes.m_reg[7] = 1;
        mappers_a_reset();
        if (mapper_id == 34) nes.m_reg[0] = 0;
        mapb_reset();
        if (mapper_id == 5) mmc5_power();
    }
    mapper_sync(); io_write(0x4015, 0); nes.ctrl = nes.mask = nes.pw = 0; nes.nmi_pending = nes.irq_mapper = nes.irq_frame = nes.irq_dmc = 0; nes.irq_on = 0;
    nes.pt = nes.pfx = nes.readbuf = 0; nes.tr.pos = 0; nes.dm.out &= 1;
    nes.fr_mode = nes.fr_new; nes.fr_delay = nes.fr_t = 0; /* the last $4017 setting takes effect again, which restarts the frame counter */
    nes.s -= 3; nes.i = 1; nes.cyc += 7; nes.next_event = 0;
    nes.pc = mem_read(0xFFFC) | mem_read(0xFFFD) << 8;
}
void run_game(void) { hw_reset(1); while (!want_quit) dispatch(); }
