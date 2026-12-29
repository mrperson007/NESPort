/* Widescreen for Castlevania. Included by wide_games.c, which explains how.

   LEVEL  $28 stage, $46 upper or lower floor, $2E/$2F camera. The map of a floor is a list of columns of 32 pixels, 6 blocks each, that begins four
   columns before the floor does; a block is a byte of palettes and 4x4 tiles. The game keeps 128 pixels to the left and 96 to the right of the screen up to
   date in video memory, and what is there is believed first (it has the broken walls, the crushers), once the column has been seen to be there.
   Floors that lie side by side in the castle also do so in memory, so the map beside a floor is mostly the next one. Where it is no floor
   of any stage with the same blocks, the map isn't level: there the columns that stand beside such a column elsewhere are shown.

   THINGS  28 slots; tables from $0300 on, 28 bytes each: beside the screen, picture, colour, y, y fraction, x, ... $0434 kind. Slots 4-13 are enemies, 14-19
   candles and what falls out of them, 23-27 platforms. The bit in $0300 makes x a number of 9 bits. The game drops most enemies when they reach
   the edge of the screen; here they are put back until they are out of the wide picture. What the game makes at the edge (ghouls, bats) begins at the wide edge.
   What waits at a place of its own is made when that place gets into the wide picture, by the game's own routine on a copy with the camera moved there. */
#define CV_K 28
#define CV(t, s) nes.ram[(t) + (s)] /* the tables */
#define CV_FULL 0x32                /* kind of what will be gone next time */
static struct {
    int found, bank, maps, looks, flip, last, first, boss; /* numbers in prg[] of the tables, one entry a stage */
    int things, lists, defs; u16 draw, wake, floats, step;
    int ready, gate, stage, floor, cam, map, look, room, lo, hi; /* lo, hi: columns of blocks known to be level around this floor */
    int from[8], to[8], n;          /* every floor with the same blocks: from where to where in the map */
    u8 ext[2][4][6]; u8 drawn[64];  /* made up columns beyond the ends; columns that have been in video memory whole */
} cv;
static struct { int on, room, cam, win; short x[CV_K]; u8 live[CV_K], kind[CV_K], done[256]; int made, kept, moved, lim; } ck;

static int cv_rd(int a) { return a >= 0x8000 && a < 0xC000 ? prg[cv.bank * 0x4000 + (a & 0x3FFF)] : 0; }
static int cv_block(int c, int r) { return cv_rd(cv.map + (c + 4) * 6 + r); }
static void cv_look(int b, int col, int row, Cell *o) { int a = cv.look + b * 17; o->tile = (u8)cv_rd(a + 1 + row * 4 + col); o->pal = (u8)(cv_rd(a) >> ((row & 2) * 2 | (col & 2)) & 3); }
static void cv_vram(int col, int r, Cell *o) { /* level column, row 0-29 */
    const u8 *n = nes.vram + nes.nt[(col >> 5 ^ prg[cv.flip + cv.stage]) & 1] * 0x400; int c = col & 31;
    o->tile = n[r * 32 + c]; o->pal = n[0x3C0 + (r >> 2) * 8 + (c >> 2)] >> ((r & 2) * 2 | (c & 2)) & 3;
}
static int cv_differ(int b, int from, int to) { /* how many of the cells (columns from-to, 0-3) of this column of blocks the screen has otherwise */
    int bad = 0; Cell p, q;
    for (int r = 1; r < 24; r++) for (int c = from; c <= to; c++) { cv_look(cv_block(b, r >> 2), c, r & 3, &p); cv_vram(b * 4 + c, r + 4, &q); bad += p.tile != q.tile || p.pal != q.pal; }
    return bad;
}
static int cv_level(int a) { for (int i = 0; i < cv.n; i++) if (a >= cv.from[i] && a < cv.to[i] && (a - cv.from[i]) % 6 == 0) return 1; return 0; }
static int cv_limit(int table, int stage, int floor) { int v = prg[table + stage]; return floor ? v & 15 : v >> 4; }

/* What stands beside a column like the last one (cur) elsewhere? */
static void cv_find_ends(void) {
    for (int e = 0; e < 2; e++) {
        int d = e ? 6 : -6, at = cv.map + ((e ? cv.hi : cv.lo) + 4) * 6; u8 cur[2][6]; for (int r = 0; r < 6; r++) cur[0][r] = (u8)cv_rd(at + r), cur[1][r] = (u8)cv_rd(at - d + r);
        for (int k = 0; k < 4; k++) {
            int best = 0, from = -1, wall = 0;
            for (int i = 0; i < cv.n; i++) for (int a = cv.from[i]; a < cv.to[i]; a += 6) {
                int m = 0; if (!cv_level(a + d)) continue;
                for (int r = 0; r < 6; r++) m += (cv_rd(a + r) == cur[0][r]) * 8 + (cv_rd(a - d + r) == cur[1][r]);
                if (m > best) best = m, from = a;
            }
            int often = 0; for (int r = 0; r < 6; r++) { int m = 0; for (int q = 0; q < 6; q++) m += cur[0][q] == cur[0][r]; if (m > often) often = m, wall = cur[0][r]; }
            for (int r = 0; r < 6; r++) cur[1][r] = cur[0][r];
            if (best >= 40) for (int r = 0; r < 6; r++) if (cv_rd(from + r) == cur[0][r]) cur[0][r] = (u8)cv_rd(from + d + r);
            if (best < 40 && often > 1) for (int r = 0; r < 6; r++) { /* a wall goes on as it is, but not the door in it */
                int m = 0; for (int i = 0; i < cv.n; i++) for (int a = cv.from[i]; a + 6 < cv.to[i]; a += 6) m += cv_rd(a + r) == cur[0][r] && cv_rd(a + 6 + r) == cur[0][r];
                if (!m) cur[0][r] = (u8)wall;
            }
            memcpy(cv.ext[e][k], cur[0], 6);
        }
    }
}
/* The fall into the caves: a shaft in a wall of bricks that repeat every 4 cells */
static int cv_shaft(void) {
    int n = 0; if (nes.ram[0x18] != 14) return 0; cv.stage = 0;
    for (int r = 0; r < 30; r++) for (int c = 0; c < 4; c++) { Cell a, b; cv_vram(c, r, &a); cv_vram(28 + c, r, &b); if (a.tile != b.tile || a.pal != b.pal) return 0; n += a.tile != 0; }
    return n > 60 ? 2 : 0;
}
/* The last picture: sky, a wood on the left, the rock with the castle on the right */
static int cv_last(void) {
    Cell a, b; if (nes.ram[0x18] != 15) return 0; cv.stage = 0;
    for (int r = 0; r < 28; r++) for (int c = 0; c < 2; c++) { cv_vram(c, r, &a); cv_vram(r < 16 ? 30 + c : r < 24 ? c : c + 4, r, &b); if (a.tile != b.tile && !(r > 23 && b.tile)) return 0; if (!a.tile) return 0; }
    return 3;
}
/* The walk to the gate is one still picture. Its two ends fit together: trees, fence and wall go on with those of the other end. */
static int cv_gate(void) {
    Cell a, b; int at[] = {6, 7, 26, 27}; if (nes.ram[0x18] != 4 || nes.ram[0x28] || prg[cv.flip]) return 0; cv.stage = 0;
    for (int i = 0; i < 4; i++) { cv_vram(0, at[i], &a); for (int c = 1; c < 32; c++) { cv_vram(c, at[i], &b); if (a.tile != b.tile || !a.tile) return 0; } }
    cv_vram(0, 21, &a); cv_vram(31, 21, &b); return a.tile == b.tile && a.tile;
}
static int castle_ready(void) {
    const u8 *z = nes.ram; int was = cv.ready, ocam = cv.cam, n = 0, bad = 0, kinds = 0, t, b0; u8 met[32] = {0}; cv.ready = cv.gate = 0;
    if (!cv.found || nes.nt[0] == nes.nt[1] || nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] || (z[0x28] > 18 && z[0x28] != 20) || z[0x46] > 1) return 0; /* 20 is the drawing of the castle shown between two parts of it */
    cv.stage = z[0x28]; cv.floor = z[0x46]; cv.cam = z[0x2F] << 8 | z[0x2E]; if (cv.cam > 0x1000) return 0;
    if ((cv.gate = cv_gate()) || (cv.gate = cv_shaft()) || (cv.gate = cv_last())) { cv.cam = 0; return cv.ready = 1; }
    t = W16(cv.maps + cv.stage * 2) + cv.floor * 2; cv.map = cv_rd(t) | cv_rd(t + 1) << 8; cv.look = W16(cv.looks + cv.stage * 2); if (cv.map < 0x7F00 || cv.look < 0x8000) return 0;
    for (int c = (cv.cam + 7) / 8; c < (cv.cam + 249) / 8; c++) for (int r = 1; r < 24; r++) {
        Cell p, q; cv_look(cv_block(c >> 2, r >> 2), c & 3, r & 3, &p); cv_vram(c, r + 4, &q); n++; bad += p.tile != q.tile || p.pal != q.pal;
        if (!(met[p.tile >> 3] >> (p.tile & 7) & 1)) kinds++, met[p.tile >> 3] |= 1 << (p.tile & 7);
    }
    t = cv.map * 32 + cv.stage;
    if (bad * 8 > n && !(was && cv.room == t && bad * 2 <= n)) return 0;
    if (!was && kinds < 6 && cv.stage != 20) return 0;
    if (cv.room != t || !cv.n) {
        cv.room = t; cv.n = 0;
        if (cv.stage == 20) { /* a sheet on nothing: it ends where the lowest row isn't nothing any more */
            for (b0 = 0; b0 < 40 && cv_block(b0, 5) == cv_block(0, 5); b0++) ;
            cv.n = 1; cv.from[0] = cv.to[0] = 0; cv.lo = 0; cv.hi = b0 - 1; memset(cv.ext, cv_block(0, 5), sizeof cv.ext);
        } else {
        for (int s = 0; s < 19; s++) for (int f = 0; f < 2; f++) if (W16(cv.looks + s * 2) == cv.look && cv.n < 8) {
            int p = W16(cv.maps + s * 2) + f * 2, m = cv_rd(p) | cv_rd(p + 1) << 8, a = (cv_limit(cv.first, s, f) + 1) & 15, b = cv_limit(cv.last, s, f) + 1, g = cv.boss ? prg[cv.boss + s] : 255;
            if (g >> 4 == f && (g & 15) && (g & 15) < b) b = (g & 15) + 1; /* a floor ends where the boss is, whatever the table says */
            if (m >= 0x7F00 && m < 0xC000 && a < b) cv.from[cv.n] = m + 24 + a * 48, cv.to[cv.n++] = m + 24 + b * 48;
        }
        for (b0 = cv.cam / 32 + 4; cv_level(cv.map + (b0 + 3) * 6) && b0 > -8; b0--) ;
        cv.lo = b0; for (b0 = cv.cam / 32 + 4; cv_level(cv.map + (b0 + 5) * 6) && b0 < 160; b0++) ;
        cv.hi = b0; cv_find_ends(); }
    }
    if (!was || abs(cv.cam - ocam) > 16) memset(cv.drawn, 0, sizeof cv.drawn);
    b0 = (cv.cam >> 5) - 5; for (int b = b0; b < b0 + 18; b++) { u8 *d = &cv.drawn[b & 63]; int x = b * 32 - cv.cam; if (x < -128 || x >= 384) *d = 0; else if (!*d && b >= cv.lo && b <= cv.hi) *d = cv_differ(b, 0, 3) <= 12; }
    return cv.ready = 1;
}
static int castle_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (!cv.ready || mx != 512 || my != 240) return 0;
    int d = (h - cv.cam - (prg[cv.flip + cv.stage] << 8)) & 511; if (d > 255) d -= 512;
    *x = cv.cam + d; *y = v; if (cv.gate == 2) return d == 0; return d >= -16 && d <= 16;
}
static int castle_cell(int col, int row, Cell *c) {
    int b = col >> 2, k; if (!cv.ready) return 0;
    if (cv.gate == 2) { cv_vram(col < 0 ? col & 3 : col > 31 ? 28 | (col & 3) : col, modulo(row, 30), c); return 1; }
    if (row < 0 || row > 29) return 0;
    if (cv.gate == 3) { cv_vram(col < 0 ? row < 16 ? col & 1 : col & 7 : col < 32 ? col : row < 22 ? 30 | (col & 1) : col & 7, row, c); return 1; }
    if (cv.gate) { /* without the moon, and without the edges of the gate and the castle */
        k = col & 31; if (row < 6 || col < -11 || col > 42) return 0; if (k == 21 || k == 10) k = row < 20 ? k + (k > 16 ? 1 : -1) : k + (k > 16 ? 4 : -4);
        cv_vram(k, row > 7 && row < 12 && k > 21 && k < 26 ? 7 : row, c); return 1;
    }
    if (row < 6 || row > 27) { cv_vram(cv.cam / 8 + 8, 28, c); return 1; } /* behind the status bar, and below: nothing */
    if (b >= cv.lo && b <= cv.hi) { if (cv.drawn[b & 63]) cv_vram(col, row, c); else cv_look(cv_block(b, (row - 4) >> 2), col & 3, row & 3, c); return 1; }
    k = b < cv.lo ? cv.lo - 1 - b : b - cv.hi - 1; if (k > 3) return 0;
    cv_look(cv.ext[b > cv.hi][k][(row - 4) >> 2], col & 3, row & 3, c); return 1;
}

static void castle_line(u32 *out) { if (!RENDER && nes.line < 4) fill(out - wide_margin, wide_margin, out[255]); } /* the game switched the picture off just after this line began */

static int castle_find(void) {
    static const short maps[] = {0xA5,0x28, 0x0A, 0xAA, 0xBD,-1,-1, 0x85,0x00, 0xBD,-1,-1, 0x85,0x01, 0xA5,0x46, 0x0A, 0xA8, 0xB1,0x00, 0x85,0x33},
        looks[] = {0xA5,0x28, 0x0A, 0xAA, 0xBD,-1,-1, 0x85,0x06, 0xBD,-1,-1, 0x85,0x07, 0xA9,0x00, 0x85,0x4F}, flip[] = {0xA6,0x28, 0xBD,-1,-1, 0x45,0x10, 0x29,0x01, 0x0A, 0x0A},
        last[] = {0xA6,0x28, 0xBD,-1,-1, 0xA4,0x46, 0xD0,0x04, 0x4A, 0x4A, 0x4A, 0x4A, 0x29,0x0F, 0x60}, first[] = {0xA6,0x28, 0xBD,-1,-1, 0x20,-1,-1, 0xC9,0x0F, 0xD0,0x02, 0xA9,0xFF},
        bank[] = {0xA0,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA5,0x3C, 0x49,0x03},
        boss[] = {0xA6,0x28, 0xBD,-1,-1, 0x4A, 0x4A, 0x4A, 0x4A, 0xC5,0x46},
        lists[] = {0xA5,0x28, 0x0A, 0xA8, 0xB9,-1,-1, 0x85,0x0A, 0xB9}, defs[] = {0xB1,0x08, 0x0A, 0xA8, 0xB9,-1,-1, 0x85,0x0A}, draw[] = {0xA9,0x00, 0x85,0x05, 0xA9,0x2E, 0x85,0x07, 0xA5,0x78, 0x18, 0x69,0x44},
        wake[] = {0x20,-1,-1, 0xB9,0x60,0x01, 0xF0,0x0B, 0xB9,0x6C,0x01, 0x29,0x80}, floats[] = {0xA5,0x28, 0xC9,0x04, 0xF0,0x08, 0xC9,0x05, 0xF0,0x04, 0xC9,0x0A}, step[] = {0xBD,0x88,0x04, 0x30,-1, 0xF0,0x04, 0xDE,0x88,0x04, 0x60};
    int hi = prg_size - 0x4000, a, b, c, d, e, f, g; if (mapper_id != 2 || prg_size < 0x20000) return 0;
#define CV_FIX(p, at) (hi + (W16((p) + (at)) & 0x3FFF))
    a = wide_scan(maps, LEN(maps)); b = wide_scan(looks, LEN(looks)); c = wide_scan(flip, LEN(flip)); d = wide_scan(last, LEN(last)); e = wide_scan(first, LEN(first)); f = wide_scan(bank, LEN(bank));
    if (a < hi || b < hi || c < hi || d < hi || e < hi) return 0;
    cv.maps = CV_FIX(a, 5); cv.looks = CV_FIX(b, 5); cv.flip = CV_FIX(c, 3); cv.last = CV_FIX(d, 3); cv.first = CV_FIX(e, 3); g = wide_scan(boss, LEN(boss)); cv.boss = g >= 0 ? CV_FIX(g, 3) : 0; cv.bank = f >= hi ? prg[f + 1] : 4; if ((cv.bank + 1) * 0x4000 > hi) return 0;
    cv.found = 1; a = wide_scan(lists, LEN(lists)); b = wide_scan(defs, LEN(defs)); c = wide_scan(draw, LEN(draw)); d = wide_scan(wake, LEN(wake)); e = wide_scan(floats, LEN(floats)); g = wide_scan(step, LEN(step));
    if (a < hi || b < hi || c < 0 || d < hi || e < 0 || g < hi) return 2;
    cv.things = 1; cv.lists = CV_FIX(a, 5); cv.defs = CV_FIX(b, 5); cv.draw = (u16)(0x8000 + (c & 0x3FFF)); cv.wake = (u16)(0xC000 + d - hi); cv.floats = (u16)(0x8000 + (e & 0x3FFF)); cv.step = (u16)(0xC000 + g - hi);
    gh_hook.ph = c; gh_hook.pc = cv.draw; return 2;
}

/* ---- things */
static int ck_rd(int a) { return a >= 0xC000 ? prg[prg_size - 0x10000 + a] : 0; }
static int ck_list(int seg, int what) { /* what the list has for this stretch of 64 pixels: 0 an enemy, 1 a candle. Returns the address of its description, or 0 */
    int p = W16(cv.lists + cv.stage * 2) + cv.floor * 2, l = ck_rd(p) | ck_rd(p + 1) << 8, n, t; if (seg < 0 || seg > (cv_limit(cv.last, cv.stage, cv.floor) + 1) * 4 + 1) return 0;
    n = ck_rd(l + seg * 2 + what); if (!n || (!what && n > 127)) return 0;
    t = (0xC000 | (cv.defs & 0x3FFF)) + n * 2; t = ck_rd(t) | ck_rd(t + 1) << 8; return t && ck_rd(t) ? t : 0;
}
static void castle_reset(void) { cv.ready = 0; cv.n = 0; ck.on = 0; }
static int ck_solid(int x, int y) { /* the game's own notes about walls and floors: 2 bits for each 8x8 cell of 512 pixels */
    int r = (y & 0xF8) - 0x30, w = cv.cam + x; if (r < 0 || r >= 0xB0 || w < 0) return 1;
    return CV(0x5A0 + ((((w >> 8) + prg[cv.flip + cv.stage]) & 1) ? 0xB0 : 0), r + (w >> 5 & 7)) >> (6 - (w >> 3 & 3) * 2) & 3;
}
static void ck_put(int s, int x) { ck.x[s] = (short)x; CV(0x38C, s) = (u8)x; CV(0x300, s) = (u8)(x < 0 || x > 255); }
static int ck_wake(int seg, int d, int x) { /* on a copy: the camera goes there and the game's routine looks at this stretch alone. Returns by how much the camera moved */
    u8 *z = nes.ram; int k = seg % 6, shift = x - (x > 128 ? 0xE8 : 0x18), c = cv.cam + shift, p = z[0x38C] - shift;
    if (c < 0) c = 0; z[0x2E] = (u8)c; z[0x2F] = (u8)(c >> 8); z[0x3C] = 0; z[0x49] = 0; z[0x38C] = (u8)(p < 0 ? 0 : p > 255 ? 255 : p);
    for (int i = 0; i < 6; i++) if (i != k) z[0x166 + i] = 0;
    z[0x166 + k] = (u8)ck_rd(d); z[0x160 + k] = 0; z[0x172 + k] = (u8)(x - shift); z[0x17E + k] = (u8)ck_rd(d + 2); if (seg < ck.win || seg >= ck.win + 6) z[0x16C + k] = z[0x184 + k] = z[0x18A + k] = 0;
    nes.page[0] = prg_size / 0x2000 - 4; nes.page[1] = nes.page[0] + 1; nes.y = (u8)k; gh_call(cv.wake); return shift;
}
static int ck_make(int seg, int d, int x) { /* 1 made, 0 not now, -1 not here (it comes over the edge, or is a boss, whose moment stays what it was) */
    int k = seg % 6, shift, res = 0, loaded = seg >= ck.win && seg < ck.win + 6; u8 got[24][10], mask[10] = {0}, keep[3], *z = nes.ram;
    memcpy(&gh_save, &nes, sizeof nes); ghosting = 1; gh_dead = 0; gh_end = nes.next_event = nes.cyc + 60000; shift = ck_wake(seg, d, x);
    for (int s = 4; s < 14 && !gh_dead; s++) if (!gh_save.ram[0x434 + s] && z[0x434 + s] && z[0x434 + s] != CV_FULL) {
        int t = z[0x434 + s], off = z[0x38C + s] - (x - shift); if ((t >= 0x18 && t < 0x1E) || off < -14 || off > 14) { res = -1; break; }
        for (int i = 0; i < 24; i++) got[i][s - 4] = z[0x300 + i * CV_K + s];
        mask[s - 4] = 1; res = 1;
    }
    keep[0] = z[0x16C + k]; keep[1] = z[0x184 + k]; keep[2] = z[0x18A + k];
    memcpy(&nes, &gh_save, sizeof nes); ghosting = 0; if (res < 1) return res;
    for (int s = 4; s < 14; s++) if (mask[s - 4]) {
        for (int i = 0; i < 24; i++) z[0x300 + i * CV_K + s] = got[i][s - 4];
        ck_put(s, got[5][s - 4] + shift); ck.live[s] = 1; ck.kind[s] = got[11][s - 4];
    }
    if (loaded) z[0x16C + k] = keep[0], z[0x184 + k] = keep[1], z[0x18A + k] = keep[2];
    return 1;
}
static void castle_before(void) {
    u8 *z = nes.ram; int cam = z[0x2F] << 8 | z[0x2E], room, boss = 0, arrive, lim = wide_margin + 24, s, k;
    room = z[0x28] * 2 + z[0x46]; if (!cv.things || !cv.ready || z[0x18] != 5 || room != cv.stage * 2 + cv.floor || abs(cam - cv.cam) > 16) { ck.on = 0; return; }
    cv.cam = cam; arrive = !ck.on || ck.room != room || abs(cam - ck.cam) > 16; ck.lim = lim;
    if (arrive) { memset(ck.live, 0, sizeof ck.live); memset(ck.done, 0, sizeof ck.done); ck.win = cam >> 6; }
    if (!(cam & 63)) ck.win = cam >> 6;
    for (k = 0; k < 6; k++) if ((z[0x434 + 14 + k] | 15) == 0x2F && (z[0x434 + 14 + k] == 0x27 || z[0x434 + 14 + k] == 0x28)) { int g = z[0x4DC + 14 + k]; if (g % 6 == k && (g < ck.win || g > ck.win + 5)) { ck.win = cam >> 6; break; } }
    ck.on = 1; ck.room = room; ck.cam = cam;
    for (s = 4; s < 14; s++) if (!ck.live[s] && z[0x434 + s] >= 0x18 && z[0x434 + s] < 0x1E) boss = 1;
    for (s = 4; s < 20; s++) {
        int t = z[0x434 + s], x = z[0x38C + s], n; if (!t || t & 0x80 || (t == CV_FULL && (!ck.live[s] || s > 13))) { ck.live[s] = 0; continue; }
        if (ck.live[s]) { n = ck.x[s] + (signed char)(x - ck.x[s]); }
        else {
            n = z[0x300 + s] & 1 ? x < 128 ? x + 256 : x - 256 : x;
            if (s < 14 && !arrive && ((t < 3 || t == 6) ? x == 0xF8 || x == 8 : t == 0x12 && (x == 0xEE || x == 0x12))) { /* made at the edge of the screen: from the edge of the picture then */
                int far = wide_margin + 8, d = x > 128 ? 8 : -8, w = x > 128 ? 256 + far : -far; if (t == 1) while (w != x && (x > 128 ? w > x : w < x) && !ck_solid(w, z[0x354 + s] + 0x14)) w -= d; if (x > 128 ? w > x : w < x) n = w, ck.moved++;
            } else if (s < 14 && !arrive && t < 0x28) for (k = 4; k < 14; k++) /* thrown or dropped by one beside the screen */
                if (k != s && ck.live[k] && (ck.x[k] < 0 || ck.x[k] > 255) && abs((u8)ck.x[k] - x) < 20 && abs(z[0x354 + k] - z[0x354 + s]) < 48) { n = x + (ck.x[k] < 0 ? -256 : 256); break; }
        }
        if (t == CV_FULL) { /* dropped, because of the edge? */
            int y = z[0x354 + s], in = ck.kind[s] == 0x12 || ck.kind[s] == 0x1E ? 0x10 : 8; if (boss || (n >= in && n < 0x101 - in) || n < -lim || n >= 256 + lim || y < 8 || y >= 0xF8 || ck.kind[s] >= 0x28) { ck.live[s] = 0; continue; }
            t = z[0x434 + s] = ck.kind[s]; ck.kept++; k = z[0x530 + s]; if (k < 6) z[0x16C + k] |= 0x80;
        }
        if (s < 14 && t < 0x28 && (t < 0x18 || t > 0x1D) && (n < -lim - 8 || n > 264 + lim)) { z[0x434 + s] = CV_FULL; ck.live[s] = 0; continue; }
        if (s < 14 && t < 0x18) z[0x300 + s] = n < 0 || n > 255 ? 1 : n < 8 || n >= 0xF9 ? 0x80 : 0; /* 80: half on the screen, where the game can't draw it */
        else if (s < 14 && t < 0x28 && (n < 0 || n > 255) != (z[0x300 + s] & 1)) z[0x300 + s] = (u8)(n < 0 || n > 255);
        if (n < 0 || n > 255 || !ck.live[s] || s < 14) z[0x38C + s] = (u8)n;
        ck.x[s] = (short)n; ck.live[s] = 1; ck.kind[s] = (u8)t;
    }
    if (z[0x560] || z[0x22]) return;
    for (int seg = (cam >> 6) - 2; seg < (cam >> 6) + 8; seg++) {
        int d = seg >= 0 && seg < 256 ? ck_list(seg, 0) : 0, x, w = seg >= ck.win && seg < ck.win + 6; if (!d) continue;
        k = seg % 6; x = seg * 64 - 64 + ck_rd(d + 1) - cam;
        if (x < -wide_margin - 12 || x >= 256 + wide_margin + 12) { ck.done[seg] = 0; continue; }
        if (w && z[0x166 + k] == ck_rd(d) && z[0x16C + k] & 0x80 && ck.done[seg] != 2) ck.done[seg] = 1;
        if (ck.done[seg] == 1 && w && z[0x166 + k]) z[0x16C + k] |= 0x80;
        if (ck.done[seg] || (x >= 8 && x < 0xF9)) continue;
        k = ck_make(seg, d, x); if (k) ck.done[seg] = k > 0 ? 1 : 2; if (k > 0) ck.made++;
        if (k > 0 && w && z[0x166 + seg % 6]) z[0x16C + seg % 6] |= 0x80;
    }
}
static void ck_take(int px, int all) { /* all: those the game hides at the edge, so what of them is on the screen is missing there too */
    if (all) for (int i = 0; i < 64; i++) { u8 *o = nes.ram + gh_hook.oam * 256 + i * 4; int x = o[3] + px; if (o[0] >= 0xEF || (px > 0 ? x < 232 : x >= 24) || gh_next.n >= 128) continue; Ghost *g = gh_next.g + gh_next.n++; g->x = (short)x; g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = 2; o[0] = 0xF8; }
    gh_take(px, 2);
}
static int castle_copy(int px) {
    u8 *z = nes.ram, kind[CV_K], hid[CV_K]; short at[CV_K]; int s, cam = ck.cam + px, b0 = nes.page[0], b1 = nes.page[1], any = 0; if (!ck.on) return 0;
    for (s = 0; s < CV_K; s++) { kind[s] = z[0x434 + s]; at[s] = 9999; hid[s] = 0; }
    for (s = 4; s < 20; s++) if (ck.live[s]) { at[s] = ck.x[s]; hid[s] = z[0x300 + s] >> 7; }
    for (int seg = (cam >> 6) - 1; seg < (cam >> 6) + 7; seg++) { /* candles of stretches that the game hasn't loaded */
        int d, f = 0x27, x; if (seg < 0 || (seg >= ck.win && seg < ck.win + 6) || (z[0x190 + seg] & (cv.floor ? 0x0F : 0xF0)) || !(d = ck_list(seg, 1))) continue;
        if (ck_rd(d) == 0xFF) d += 2; if (ck_rd(d) == 0xFE) d++, f = 0x28;
        x = seg * 64 - 64 + ck_rd(d) - ck.cam; if (px > 0 ? x < 256 : x >= 0) continue;
        for (s = 4; s < 20 && at[s] != 9999; s++) ; if (s == 20) break;
        z[0x300 + s] = 0; z[0x338 + s] = z[0x4A4 + s] = z[0x488 + s] = z[0x450 + s] = 0; z[0x4C0 + s] = (u8)f; z[0x354 + s] = (u8)ck_rd(d + 1); at[s] = (short)x; z[0x434 + s] = f; 
        int m; for (m = 14; m < 20; m++) if (ck.live[m] && kind[m] == 0x28 && gh_save.ram[0x4C0 + m] == f) break;
        if (m < 20) z[0x31C + s] = gh_save.ram[0x31C + m], z[0x338 + s] = gh_save.ram[0x338 + m]; else nes.x = (u8)s, gh_call(cv.step);
    }
    if (cam >= 0) { /* platforms know their place in the level */
        for (s = 23; s < CV_K; s++) if (kind[s] == 1) any = 1, z[0x370 + s] = 0;
        if (any) { z[0x2E] = (u8)cam; z[0x2F] = (u8)(cam >> 8); nes.page[0] = prg_size / 0x2000 - 4; nes.page[1] = nes.page[0] + 1; gh_call(cv.floats); nes.page[0] = b0; nes.page[1] = b1; for (s = 23; s < CV_K; s++) if (kind[s] == 1) at[s] = (short)(z[0x38C + s] + px); }
    }
    for (int turn = 0; turn < 2; turn++) {
        for (s = any = 0; s < CV_K; s++) { int x = at[s] - px, on = at[s] != 9999 && hid[s] == !turn && x >= 0 && x < 256 && (px > 0 ? at[s] > 224 : at[s] < 32); z[0x300 + s] = !on; if (on) z[0x38C + s] = (u8)x, any = 1; }
        if (!any) continue;
        gh_call(cv.draw); if (gh_dead) return 0;
        ck_take(px, !turn);
    }
    for (int seg = (cam >> 6) - 1; seg < (cam >> 6) + 6; seg++) { /* what waits there but can't be made yet: a boss, or too many are about */
        int d = seg >= 0 && ck.done[seg & 255] != 1 ? ck_list(seg, 0) : 0, x, off; if (!d) continue;
        x = seg * 64 - 64 + ck_rd(d + 1) - ck.cam; if (px > 0 ? x < 0xF9 || x > 256 + px : x >= 8 || x < px) continue;
        for (s = 0; s < CV_K; s++) z[0x434 + s] = s > 3 && s < 14 ? 0 : gh_save.ram[0x434 + s], z[0x300 + s] = 1, z[0x31C + s] = 0;
        z[0x38C] = gh_save.ram[0x38C]; for (int i = 0; i < 30; i++) z[0x166 + i] = gh_save.ram[0x166 + i];
        off = ck_wake(seg, d, x); if (gh_dead) return 0;
        for (s = 4, any = 0; s < 14; s++) if (z[0x434 + s] && z[0x434 + s] != CV_FULL) {
            int o = z[0x38C + s] - (x - off); if (o < -14 || o > 14) { any = 0; break; }
            z[0x300 + s] = 0; z[0x38C + s] = (u8)(x + o - px); nes.x = (u8)s; gh_call(cv.step); any = 1; }
        nes.page[0] = b0; nes.page[1] = b1; if (any) { gh_call(cv.draw); if (gh_dead) return 0; ck_take(px, 1); }
    }
    return 1;
}
static void castle_report(FILE *f) {
    fprintf(f, "castle: found %d things %d ready %d stage %d floor %d camera %d map %04X looks %04X columns %d-%d; made %d kept %d moved %d window %d\n", cv.found, cv.things, cv.ready, cv.stage, cv.floor, cv.cam, cv.map, cv.look, cv.lo, cv.hi, ck.made, ck.kept, ck.moved, ck.win);
    for (int s = 0; s < CV_K; s++) if (CV(0x434, s)) fprintf(f, "%d:%02X/%d,%d%s ", s, CV(0x434, s), ck.live[s] ? ck.x[s] : CV(0x38C, s), CV(0x354, s), CV(0x300, s) ? "*" : ""); fprintf(f, "\n");
}
static const WideGame wide_castle = {"castle", castle_find, castle_ready, castle_origin, castle_cell, castle_before, castle_copy, castle_reset, castle_report, castle_line};
