/* Widescreen source for games that build their rooms the way DuckTales does. Included by wide_games.c, which explains how.

   A level is a grid of screens, "floors" of so many screens each; 255 in the grid is no room. A screen is 8x8 blocks of 32x32 pixels (one
   byte each, then 8 bytes with a ninth bit), a block is 2x2 metatiles, a metatile 2x2 tiles from four parallel tables and a palette
   from a fifth. The camera moves sideways along a floor; up and down it only changes to the next floor, 240 pixels away.
   The tables are found by the code that reads them. Everything is then compared with the screen every frame, and the source is off unless nearly all
   agrees. Where the game has changed something (an opened chest, a broken block), video memory differs from the cartridge; that is
   noted, for the columns that video memory holds at the moment, and goes before the cartridge.

   The first half, cr_, is about the level and only reads; it knows the game only through struct CapRooms. The second half, du_, is about DuckTales' things. */
#define CR_NONE 0xFF
#define CR_TOP 3        /* metatile rows hidden by the status bar */
#define CR_ROWS 15
#define CR_BEYOND 8     /* columns of metatiles made up beyond an end */
#define CR_OVER 96
typedef struct {
    int screens, blocks, tiles[4], look;    /* places in the cartridge: screens; and as offsets into the level's own 16K bank: blocks, four tile tables, palettes */
    u8 grid, floors, across, bank, camx, camhi, floor, moving; /* places in console RAM: pointer to the grid, its size, the level's bank, camera, floor, floor is changing */
} CapRooms;
static struct {
    CapRooms m; int found, ready, proven, x, y, floor, was_floor, moved, lost;
    int over_n; struct { short col, row; u8 t[4], pal; } over[CR_OVER]; u8 over_at[CR_ROWS * 32]; /* what the game has changed: number + 1, by row and column & 31 */
    struct { int floor, dir, from, edge; } cut[4]; int cut_n;
    struct { int floor, dir, edge; u8 m[CR_ROWS][CR_BEYOND]; } end[4]; int end_n;
    int anywhere;    /* look at rooms the camera can't get to from here, too */
    u8 like[256]; int like_bank;            /* metatile looks like something solid */
} cr;

static int cr_u8(int a) { return a < 0x800 ? nes.ram[a] : a >= 0x8000 ? prg[nes.page[(a >> 13) & 3] * 0x2000 % prg_size + (a & 0x1FFF)] : 0; }
static int cr_room(int floor, int scr) { /* number of a screen */
    int w = nes.ram[cr.m.across], a = nes.ram[cr.m.grid] | nes.ram[cr.m.grid + 1] << 8; if (scr < 0 || scr >= w || floor < 0 || floor >= nes.ram[cr.m.floors]) return CR_NONE;
    if (nes.ram[0xFB] & 0x80 && !cr.anywhere && (scr != nes.ram[cr.m.camhi] || floor != nes.ram[cr.m.floor])) return CR_NONE; /* a room on its own; the camera can't leave */
    return cr_u8(a + floor * w + scr);
}
static int cr_bank(void) { return nes.ram[cr.m.bank] * 0x4000 % prg_size; }
static int cr_meta(int floor, int col, int row) { /* metatile there, or -1 */
    int s = col < 0 ? CR_NONE : cr_room(floor, col >> 4), p, r = row >> 1, c = (col & 15) >> 1, b; if (s == CR_NONE || row < 0 || row >= CR_ROWS) return -1;
    p = cr.m.screens + s * 72; b = prg[p + r * 8 + c] | (prg[p + 64 + r] >> (7 - c) & 1) << 8;
    return prg[cr_bank() + ((cr.m.blocks + b * 4 + (row & 1) * 2 + (col & 1)) & 0x3FFF)];
}
static int cr_solid(int m) { return m >= 0 && cr.like[m]; }
static void cr_look(int m, u8 *t, u8 *pal) { const u8 *b = prg + cr_bank(); for (int q = 0; q < 4; q++) t[q] = b[cr.m.tiles[q] + m]; *pal = b[cr.m.look + m] & 3; }
static void cr_find_solid(void) { /* solid, or made to look like it: walls that hide a way through are not given away */
    const u8 *b = prg + cr_bank(); int i, j, q; cr.like_bank = cr_bank();
    for (i = 0; i < 256; i++) {
        cr.like[i] = (b[cr.m.look + i] & 0x30) == 0x10;
        for (j = 0; j < 256 && !cr.like[i]; j++) if ((b[cr.m.look + j] & 0x30) == 0x10) { for (q = 0; q < 4 && b[cr.m.tiles[q] + i] == b[cr.m.tiles[q] + j]; q++) ; if (q == 4 && (b[cr.m.look + i] & 3) == (b[cr.m.look + j] & 3)) cr.like[i] = 1; }
    }
}

/* ---- where the picture has to stop */
static int cr_wall(int floor, int col) { int r = CR_TOP; while (r < CR_ROWS && cr_solid(cr_meta(floor, col, r))) r++; return r == CR_ROWS; }
static int cr_run(int floor, int col, int dir) { int n = 0; while (n < 16 && cr_wall(floor, col + n * dir)) n++; return n; }
/* The last column to show in this direction. The camera stands still where the grid has no room. A wall of half a screen is an end too: from this
   side the game itself never shows what is behind it, which is another room and often a secret. */
static int cr_edge(int floor, int dir) {
    int from = dir > 0 ? (cr.x + 255) >> 4 : cr.x >> 4, i, c, n;
    for (i = 0; i < 4; i++) if (cr.cut[i].floor == floor && cr.cut[i].dir == dir && cr.cut[i].from == from) return cr.cut[i].edge;
    for (i = 0, c = from; i < CR_BEYOND; i++, c += dir) {
        if (cr_meta(floor, c, CR_TOP) < 0) { c -= dir; break; }
        if (cr_wall(floor, c)) { n = cr_run(floor, c, dir); if (n + cr_run(floor, c, -dir) - 1 >= 8) { c += (n - 1) * dir; break; } i += n - 1; c += (n - 1) * dir; }
    }
    i = cr.cut_n++ & 3; cr.cut[i].floor = floor; cr.cut[i].dir = dir; cr.cut[i].from = from; return cr.cut[i].edge = c;
}
static int cr_hidden(int floor, int col) { int mid = (cr.x + 128) >> 4; return col > mid ? col > cr_edge(floor, 1) : col < cr_edge(floor, -1); }
/* Beyond an end the picture goes on with something that could have been there. Every place in the level is tried: what stands next to it should be what stands at the
   end, or at least something that is found beside it elsewhere; ground should stay ground and air stay air at the height they had; and the plainer the better.
   A wall goes on as a wall: with six columns of wall from somewhere, or with its own last ones over and over. */
static u8 cr_pairs[256 * 32]; /* which metatile is ever found to the right of which */
static void cr_find_pairs(void) {
    memset(cr_pairs, 0, sizeof cr_pairs); cr.anywhere = 1;
    for (int f = 0; f < nes.ram[cr.m.floors]; f++) for (int r = CR_TOP; r < CR_ROWS; r++) { int was = -1; for (int c = 0; c < nes.ram[cr.m.across] * 16; c++) { int m = cr_meta(f, c, r); if (m >= 0 && was >= 0) cr_pairs[was * 32 + (m >> 3)] |= 1 << (m & 7); was = m; } }
    cr.anywhere = 0;
}
static int cr_pair(int dir, int in, int out) { return dir > 0 ? cr_pairs[in * 32 + (out >> 3)] >> (out & 7) & 1 : cr_pairs[out * 32 + (in >> 3)] >> (in & 7) & 1; }
static void cr_make_end(int k, int floor, int dir, int edge) {
    int r, i, j, f, run = cr_run(floor, edge, -dir), w = nes.ram[cr.m.across] * 16, best = -(1 << 20), at = -1, on = floor, turn = 0, good = 0; u8 e[2][CR_ROWS], ground[CR_ROWS], (*out)[CR_BEYOND] = cr.end[k].m;
    const u8 *look = prg + cr_bank() + cr.m.look; cr.end[k].floor = floor; cr.end[k].dir = dir; cr.end[k].edge = edge;
    if (w == 16 && !nes.ram[0xEA]) { for (i = 0; i < CR_BEYOND; i++) for (r = 0; r < CR_ROWS; r++) out[r][i] = (u8)cr_meta(floor, edge - dir * ((i & 1) ^ 1), r); return; } /* a single picture (the choice of a land): its frame goes on */
    for (i = 0; i < 2; i++) for (r = 0; r < CR_ROWS; r++) { int m = cr_meta(floor, edge - dir * i, r); e[i][r] = (u8)(m < 0 ? e[0][r] : m); }
    for (r = 0; r < CR_ROWS; r++) { for (i = j = 0; i < 6; i++) j += cr_solid(cr_meta(floor, edge - dir * i, r)); ground[r] = run || (j > 3 && cr_solid(e[0][r])); } /* not a stump that happens to stand there */
    for (j = 1; j <= 4 && j <= run; j++) { /* its own last j columns, in turn */
        int score = j * 2; for (r = CR_TOP; r < CR_ROWS; r++) score += cr_pair(dir, e[0][r], cr_meta(floor, edge - dir * (j - 1), r)) * 20 - 20;
        if (score > best) best = score, turn = j;
    }
    cr.anywhere = 1;
    for (f = 0; f < nes.ram[cr.m.floors]; f++) for (i = 0; i < w; i++) { /* column i stands for the first one beyond */
        int score = f == floor ? 4 : 0, same = 0; if (cr_meta(f, i, CR_TOP) < 0 || cr_meta(f, i + dir * 5, CR_TOP) < 0) continue;
        for (r = CR_TOP; r < CR_ROWS; r++) { int a = cr_meta(f, i - dir, r), m = cr_meta(f, i, r); score += cr_pair(dir, e[0][r], m) * 20 - 20; if (a == e[0][r]) score += 6, same++; if (score < best - 400) break; }
        if (r < CR_ROWS || (run && cr_run(f, i, dir) < 6)) continue;
        for (r = CR_TOP; r < CR_ROWS; r++) { int b = cr_meta(f, i - dir * 2, r); score += (b == e[1][r]) * 2;
            for (j = 0; j < 6; j++) { int m = cr_meta(f, i + dir * j, r); if (m < 0) { score -= 1000; continue; } if (cr_solid(m) != ground[r]) score -= 6; if (m == e[0][r]) score += 2; if (look[m] & 0x20) score -= 20; }
        }
        if (score > best) best = score, at = i, on = f, turn = 0, good = same >= 8;
    }
    for (r = 0; r < CR_ROWS; r++) for (i = 0; i < CR_BEYOND; i++) {
        int m = turn ? cr_meta(floor, edge + dir * (i % turn + 1 - turn), r) : at < 0 || i > 5 ? -1 : cr_meta(on, at + dir * i, r);
        if (m < 0 || (!turn && !run && ((!good && cr_solid(m) != ground[r]) || (look[m] & 0x20)))) m = i ? out[r][i - 1] : e[0][r];
        if (r < CR_TOP) m = cr_meta(floor, edge - dir * (~i & 1), r); /* only seen on the way to another floor; elsewhere these rows often belong to something else */
        out[r][i] = (u8)m;
    }
    cr.anywhere = 0;
}
static int cr_beyond(int floor, int col, int row, int dir, int edge) {
    int i, n = (col - edge) * dir - 1; if (n < 0 || n >= CR_BEYOND) return -1;
    for (i = 0; i < 4; i++) if (cr.end[i].floor == floor && cr.end[i].dir == dir && cr.end[i].edge == edge) return cr.end[i].m[row][n];
    i = cr.end_n++ & 3; cr_make_end(i, floor, dir, edge); return cr.end[i].m[row][n];
}

/* ---- once per frame */
static void cr_forget(void) { for (int i = 0; i < 4; i++) cr.cut[i].floor = cr.end[i].floor = -1; cr.like_bank = -1; cr.over_n = 0; memset(cr.over_at, 0, sizeof cr.over_at); cr.ready = cr.proven = cr.moved = 0; }
static void cr_shown(int col, int row, u8 *t, u8 *pal) { /* what video memory has for this metatile */
    const u8 *n = nes.vram + nes.nt[col >> 4 & 1] * 0x400; int c = col & 15, a = row * 64 + c * 2; t[0] = n[a]; t[1] = n[a + 1]; t[2] = n[a + 32]; t[3] = n[a + 33];
    *pal = n[0x3C0 + (row >> 1) * 8 + (c >> 1)] >> ((row & 1) * 4 + (c & 1) * 2) & 3;
}
static int cr_same(int floor, int col, int row, u8 *t, u8 *pal) {
    u8 u[4], q; int m = cr_meta(floor, col, row); cr_shown(col, row, t, pal); if (m < 0) return -1; cr_look(m, u, &q); return !memcmp(t, u, 4) && *pal == q;
}
static int cr_loaded(int floor, int block) { /* does video memory hold this column of blocks? */
    int good = 0, r, c; u8 t[4], pal; if (block < 0) return 0;
    for (r = CR_TOP; r < CR_ROWS; r++) for (c = 0; c < 2; c++) { int s = cr_same(floor, block * 2 + c, r, t, &pal); if (s < 0) return 0; good += s; }
    return good * 4 >= (CR_ROWS - CR_TOP) * 2 * 3;
}
static int cr_look_at_screen(void) {
    static int grid; int g = nes.ram[cr.m.grid] | nes.ram[cr.m.grid + 1] << 8 | cr_bank() << 12, floor = nes.ram[cr.m.floor], x = nes.ram[cr.m.camhi] << 8 | nes.ram[cr.m.camx], c, r, n = 0, good = 0, kinds = 0, first = -1, was = cr.ready; u8 t[4], pal;
    cr.ready = 0; if (nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] || nes.nt[0] == nes.nt[1] || !nes.ram[cr.m.across] || !nes.ram[cr.m.floors] || nes.ram[cr.m.floors] * nes.ram[cr.m.across] > 128) return 0;
    if (g != grid || cr.like_bank < 0) { cr_forget(); was = 0; grid = g; cr_find_solid(); cr_find_pairs(); }
    static int alone; r = (nes.ram[0xFB] & 0x80) | !nes.ram[0xEA]; if (alone != r) { alone = r; for (c = 0; c < 4; c++) cr.cut[c].floor = cr.end[c].floor = -1; }
    if (nes.ram[cr.m.across] == 1 && !nes.ram[0xEA]) x = 0; /* a single picture; the camera is a leftover */
    if (nes.ram[cr.m.moving]) { /* on the way to the next floor: rows are being replaced */
        if (cr.moved < 250 && was && abs(x - cr.x) < 130) { cr.moved++; cr.floor = floor; cr.x = x; return cr.ready = 1; }
        return 0;
    }
    cr.moved = 0;
    static u32 ver; static int seen[4]; int k0 = (x - 112) >> 5, k1 = (x + 351) >> 5, k2 = (x + 15) >> 4; /* nothing drawn since, and no other column in reach: still true */
    if (was && ver == w_ver && seen[0] == k0 && seen[1] == k1 && seen[2] == k2 && seen[3] == floor && cr.floor == floor) { cr.x = x; cr.y = floor * 240; return cr.ready = 1; }
    ver = w_ver; seen[0] = k0; seen[1] = k1; seen[2] = k2; seen[3] = floor;
    for (r = CR_TOP; r < CR_ROWS; r++) for (c = (x + 15) >> 4; c < (x + 256) >> 4; c++) {
        int s = cr_same(floor, c, r, t, &pal), m = cr_meta(floor, c, r); if (s < 0) continue; n++; good += s; if (m != first && kinds < 4) kinds++, first = m;
    }
    if (n < 100 || good * 100 < n * (was ? 70 : 85)) return 0;
    if (kinds >= 3) cr.proven = 1;
    if (!cr.proven) return 0;
    cr.x = x; cr.floor = cr.was_floor = floor; cr.y = floor * 240; cr.over_n = 0; memset(cr.over_at, 0, sizeof cr.over_at);
    for (c = (x - 112) >> 5; c <= (x + 351) >> 5; c++) if (cr_loaded(floor, c)) for (r = CR_TOP; r < CR_ROWS; r++) for (int k = c * 2; k < c * 2 + 2; k++)
        if (!cr_same(floor, k, r, t, &pal) && cr.over_n < CR_OVER) { cr.over[cr.over_n].col = (short)k; cr.over[cr.over_n].row = (short)(floor * CR_ROWS + r); memcpy(cr.over[cr.over_n].t, t, 4); cr.over[cr.over_n].pal = pal; cr.over_at[r * 32 + (k & 31)] = (u8)++cr.over_n; }
    return cr.ready = 1;
}
static int cr_origin(int h, int v, int mx, int my, int *x, int *y) {
    int d, e; if (!cr.ready || mx != 512 || my != 240) return 0;
    d = around(h - cr.x, 512); if (d < -16 || d > 16) return 0;
    e = arounds(v - cr.y, 240); if (nes.ram[cr.m.moving]) { if (e < -24 || e > 24) return 0; cr.y += e; e = 0; } else if (e < -8 || e > 8) return 0; /* the split can come late for a frame */
    *x = cr.x + d; *y = cr.y + e; return 1;
}
static int cr_cell(int col, int row, Cell *c) {
    int k = col >> 1, r = row >> 1, floor = row < 0 ? -1 : r / CR_ROWS, q = (col & 1) + (row & 1) * 2, m, edge, dir, o; u8 t[4], pal; if (!cr.ready || floor < 0) return 0;
    r -= floor * CR_ROWS;
    if (row == (floor * CR_ROWS + CR_TOP) * 2 - 1 && (cr.x & 511) && k * 16 > cr.x && cr.y % 240 == 0 && nes.ram[0xEA]) r++, q &= 1; /* the split comes in the middle of the line above the room */
    else if (r < CR_TOP && cr.y % 240 == 0 && nes.ram[0xEA]) { const u8 *n = nes.vram + nes.nt[0] * 0x400; int e = k * 16 < cr.x + 128 ? 0 : 31; c->tile = n[(row - floor * CR_ROWS * 2) * 32 + e]; c->pal = n[0x3C0 + (r >> 1) * 8 + e / 4] >> ((r & 1) * 4 + (e & 2)) & 3; return 1; } /* the status bar */
    dir = k > (cr.x + 128) >> 4 ? 1 : -1; edge = cr_edge(floor, dir);
    if ((k - edge) * dir > 0) m = cr_beyond(floor, k, r, dir, edge);
    else {
        o = cr.over_at[r * 32 + (k & 31)]; if (o && cr.over[o - 1].col == k && cr.over[o - 1].row == floor * CR_ROWS + r) { c->tile = cr.over[o - 1].t[q]; c->pal = cr.over[o - 1].pal; return 1; }
        m = cr_meta(floor, k, r);
    }
    if (m < 0) return 0;
    cr_look(m, t, &pal); c->tile = t[q]; c->pal = pal; return 1;
}
static int cr_find(void) { /* the code that takes a screen apart */
    static const short block[] = {0xB1,0x22, 0x3D,-1,-1, 0xF0,0x02, 0xE6,0x01, 0xA4,0x10, 0xB1,0x22, 0x0A, 0x26,0x01, 0x0A, 0x26,0x01, 0x85,0x00, 0xA5,0x01, 0x18, 0x69,-1, 0x85,0x01, 0x60},
        tile[] = {0xBD,-1,-1, 0x99,0xF0,0x03, 0xBD,-1,-1, 0x99,0xF1,0x03, 0xBD,-1,-1, 0x99,0xF4,0x03, 0xBD,-1,-1, 0x99,0xF5,0x03, 0xC6,0x02},
        look[] = {0xB1,0x00, 0xAA, 0xBD,-1,-1, 0x48, 0x4A,0x4A,0x4A,0x4A, 0x29,0x03},
        scr[] = {0xA2,0x00, 0x86,0x00, 0xB1,0x20, 0x0A, 0x26,0x00, 0x0A, 0x26,0x00, 0x0A, 0x26,0x00, 0x85,0x01, 0xA6,0x00, 0x86,0x02, 0x0A, 0x26,0x00, 0x0A, 0x26,0x00, 0x0A, 0x26,0x00, 0x65,0x01, 0x85,0x22, 0xA5,0x00, 0x65,0x02, 0x69,-1, 0x85,0x23, 0x60},
        bank[] = {0xA9,-1, 0x20,-1,-1, 0xA9,0x00, 0x85,0x01, 0xA5,0x10, 0x29,0x07, 0xAA, 0xA5,0x00, 0x29,0x07, 0x18, 0x69,0x40, 0xA8, 0xB1,0x22},
        level[] = {0xBD,-1,-1, 0x85,0x2A, 0xBD,-1,-1, 0x85,0x2B, 0xBD,-1,-1, 0x85,0x20, 0xBD,-1,-1, 0x85,0x21, 0x60},
        scroll[] = {0xA5,0xF2, 0x8D,0x05,0x20, 0xA5,0xF0, 0x8D,0x05,0x20, 0xA5,0xF3, 0x29,0x01, 0x09,0x90, 0x8D,0x00,0x20};
    int b = wide_scan(block, LEN(block)), t = wide_scan(tile, LEN(tile)), l = wide_scan(look, LEN(look)), s = wide_scan(scr, LEN(scr)), k = wide_scan(bank, LEN(bank));
    if (b < 0 || t < 0 || l < 0 || s < 0 || k < 0 || wide_scan(level, LEN(level)) < 0 || wide_scan(scroll, LEN(scroll)) < 0) return 0;
    cr.m.blocks = prg[b + 25] << 8 & 0x3FFF; for (int i = 0; i < 4; i++) cr.m.tiles[i] = W16(t + i * 6 + 1) & 0x3FFF; cr.m.look = W16(l + 4) & 0x3FFF;
    cr.m.screens = prg[k + 1] * 0x4000 + (prg[s + 39] << 8 & 0x3FFF); if (cr.m.screens + 0x4000 > prg_size || cr.m.look > 0x3F00) return 0;
    cr.m.grid = 0x20; cr.m.floors = 0x2A; cr.m.across = 0x2B; cr.m.bank = 0xF7; cr.m.camx = 0xF2; cr.m.camhi = 0xF3; cr.m.floor = 0xF1; cr.m.moving = 0xE9;
    cr_forget(); return cr.found = 1;
}

#ifndef LEVEL_ONLY
/* ---- DuckTales' enemies, chests and gems
   16 slots: $0700 in use (bit 7), placed in the level (bit 5); $0600 on the screen (bit 7); $0610 and $0630 the animation; $0620 the picture; $0640 y;
   $0720/$0730 x; $07F0 number in the floor's list. The list is sorted by x: screens at ($60), x at ($62); $4E is its first entry for this floor, $4C and $4D
   how far things have been woken to the right and to the left; $0120 marks what is gone for good.
   Waking: the game's own routine for one entry is run (on a copy, of which only the RAM is kept) as soon as its place comes into the wide picture, and the two marks are
   moved on, so the game doesn't wake it again in plain sight.
   Drawing also counts the animation on, notes who is off the screen, and drops who is 64 pixels off. Who is in the wide picture gets back what the drawing on the copy made of it, so it
   lives on just as on the screen. Its picture number is 5A while the real drawing runs, which the game never drops. */
static struct { int found, wake, back, bee; u8 bee0[4]; } du;
static struct { int slot; u8 sprite, r[6], got; } du_far[16]; static int du_far_n, du_woke, du_runs; static NES du_keep;
static const short du_reg[6] = {0x600, 0x610, 0x630, 0x700, 0x7F0, 0x680};
static struct { int first, x, floor, age; u8 in[256]; } du_list;
#define DU_WAKE 96  /* pixels beside the screen; video memory is complete up to there, which chests need: they are drawn into it */
static int duck_find(void) {
    static const short place[] = {0xBD,0x00,0x07, 0x29,0x20, 0xF0,-1, 0xBD,0x20,0x07, 0x38, 0xE5,0xF2, 0x9D,0x50,0x06, 0xBD,0x30,0x07, 0xE5,0xF3, 0xF0,-1, 0xBD,0x20,0x06, 0xC9,0x5A, 0xF0},
        wake[] = {0x98, 0x48, 0x29,0x07, 0xAA, 0xBD,-1,-1, 0x85,0x10, 0x68, 0x4A,0x4A,0x4A, 0xAA, 0xBD,0x20,0x01, 0x25,0x10, 0xD0},
        loop[] = {0xE6,0x98, 0x20,-1,-1, 0xA9,-1, 0x20,-1,-1, 0x20,0x00,0x80, 0xC6,0x98, 0xA5,0xAC, 0xD0},
        bee[] = {0xA5,0xF2, 0x18, 0x7D,-1,-1, 0x85,0x02, 0xA5,0xF3, 0x7D,-1,-1, 0x85,0x03, 0xB9};
    int p, w, l, b; if (!cr_find()) return 0;
    p = wide_scan(place, LEN(place)); w = wide_scan(wake, LEN(wake)); l = wide_scan(loop, LEN(loop)); b = wide_scan(bee, LEN(bee)); du.found = 0;
    if (p < 0 || w < 0 || l < 0 || b < 0 || prg[l + 6] != p >> 14) return 2;
    du.wake = w; du.back = (l & 0x3FFF) + 0xC000 + 12; du.bee = (b & ~0x3FFF) | (W16(b + 4) & 0x3FFF); if (prg[du.bee] != 0xF8 || prg[du.bee + 1] || prg[du.bee + 2] != 8 || prg[du.bee + 3]) return 2;
    memcpy(du.bee0, prg + du.bee, 4); gh_hook.ph = p & ~0x3FFF; gh_hook.pc = 0x8000; du.found = 1; return 2;
}
static int du_x(int i) { return (short)((nes.ram[0x730 + i] << 8 | nes.ram[0x720 + i]) - (nes.ram[0xF3] << 8 | nes.ram[0xF2])); } /* beside the left edge of the screen */
static void du_restore(void) {
    while (du_far_n) { int s = du_far[--du_far_n].slot, i; if (!(nes.ram[0x700 + s] & 0x80) || nes.ram[0x620 + s] != 0x5A) continue;
        nes.ram[0x620 + s] = du_far[du_far_n].sprite; if (du_far[du_far_n].got) for (i = 0; i < 6; i++) nes.ram[du_reg[i] + s] = du_far[du_far_n].r[i];
        if (nes.ram[0x700 + s] & 0x80) nes.ram[0x600 + s] |= 0x80; }
}
static int duck_ready(void) { if (!nes.ram[0x98]) du_restore(); return cr_look_at_screen(); }
static int du_list_x(int i) { return mem_read((u16)((nes.ram[0x60] | nes.ram[0x61] << 8) + i)) << 8 | mem_read((u16)((nes.ram[0x62] | nes.ram[0x63] << 8) + i)); }
static int du_wake(int i, int x) {
    memcpy(&du_keep, &nes, sizeof nes); ghosting = 1; gh_dead = 0; gh_end = nes.next_event = nes.cyc + 60000;
    nes.page[0] = du.wake >> 14 << 1; nes.page[1] = nes.page[0] + 1; nes.y = (u8)i; x -= DU_WAKE; if (x < 0) x = 0; nes.ram[0] = (u8)x; nes.ram[1] = (u8)(x >> 8);
    gh_call((u16)(0x8000 | (du.wake & 0x3FFF))); ghosting = 0;
    if (!gh_dead) { nes.ram[0xE7] = du_keep.ram[0xE7]; memcpy(du_keep.ram, nes.ram, 0x100); memcpy(du_keep.ram + 0x120, nes.ram + 0x120, 0x20); memcpy(du_keep.ram + 0x400, nes.ram + 0x400, 0x400); }
    memcpy(&nes, &du_keep, sizeof nes); for (int s = 1; s < 16; s++) if (nes.ram[0x7F0 + s] == i && nes.ram[0x700 + s] & 0x80) return 1;
    return 0;
}
static int du_make_room(void) { /* a closed chest beside the screen stands in video memory and needs no slot; the game wakes it again when it comes onto the screen */
    int i, best = 8, at = 0; for (i = 1; i < 16; i++) { int x = du_x(i), d = x < 0 ? -x : x - 255, k = nes.ram[0x710 + i]; if (nes.ram[0x700 + i] & 0x80 && (k == 8 || k == 10) && nes.ram[0x700 + i] & 0x10 && nes.ram[0x7F0 + i] != 0xFF && d > best) best = d, at = i; }
    if (!at) return 0;
    du_list.in[nes.ram[0x7F0 + at]] = 2; nes.ram[0x700 + at] = nes.ram[0x600 + at] = 0; nes.ram[0x7F0 + at] = 0xFF; return 1;
}
static void du_wake_all(void) {
    int bank[2] = {nes.page[0], nes.page[1]}, x = nes.ram[0xF3] << 8 | nes.ram[0xF2], first = nes.ram[0x4E], i, n, lo, hi, woke = 0, room = 0;
    nes.page[0] = du.wake >> 14 << 1; nes.page[1] = nes.page[0] + 1; /* the lists are there too */
    if (first != du_list.first || nes.ram[0xF1] != du_list.floor || x - du_list.x > 32 || du_list.x - x > 32) { memset(du_list.in, 0, sizeof du_list.in); du_list.first = first; du_list.floor = nes.ram[0xF1]; du_list.age = 0; }
    du_list.x = x; if (du_list.age < 1000) du_list.age++;
    for (n = first; n < 255 && (n == first || du_list_x(n) >= du_list_x(n - 1)) && du_list_x(n) < 0x8000; n++) ; /* the floor ends where the screens begin again */
    for (i = 1; i < 16; i++) if (!(nes.ram[0x700 + i] & 0x80)) room++;
    for (lo = first; lo < n && du_list_x(lo) < x - DU_WAKE; lo++) du_list.in[lo] = 0;
    for (hi = lo; hi < n && du_list_x(hi) <= x + 255 + DU_WAKE; hi++) {
        int d = du_list_x(hi) - x, col = du_list_x(hi) >> 4; if (du_list.in[hi]) continue;
        if (d >= 0 && d < 256) { du_list.in[hi] = 1; continue; } /* the game did that */
        if (cr_hidden(cr.floor, col) || woke >= 2 || !cr_loaded(cr.floor, col >> 1)) continue; /* later; as long as it stays beside the screen */
        if (room < 3 && !(room += du_make_room())) continue;
        du_wake(hi, x); du_list.in[hi] = 1; woke++; du_woke++; room--;
    }
    for (i = hi; i < n; i++) du_list.in[i] = 0;
    for (i = lo; i < hi && (du_list.in[i] == 1 || du_list_x(i) < x + 256); i++) ; /* the marks: up to here everything has had its turn */
    nes.ram[0x4C] = (u8)i;
    for (i = hi; i > lo && (du_list.in[i - 1] == 1 || du_list_x(i - 1) >= x); i--) ;
    nes.ram[0x4D] = (u8)i;
    nes.page[0] = bank[0]; nes.page[1] = bank[1];
}
static void du_bees(int on) { /* what comes flying in from the edge of the screen; not where it comes from both sides, which is reckoned within one screen */
    memcpy(prg + du.bee, du.bee0, 4); if (on) { int r = 0xF8 + wide_margin, l = 8 - wide_margin; prg[du.bee] = (u8)r; prg[du.bee + 1] = (u8)(r >> 8); prg[du.bee + 2] = (u8)l; prg[du.bee + 3] = (u8)(l >> 8); }
}
static void duck_reset(void) { if (!du.found) return; memcpy(prg + du.bee, du.bee0, 4); du_restore(); memset(&du_list, 0, sizeof du_list); du_list.first = -1; }
static int du_playing(void) { return cr.ready && !nes.ram[0xE9]; }
static void duck_before(void) {
    int i, s = nes.ram[0x101 + nes.s] | nes.ram[0x102 + nes.s] << 8; du_restore(); du_bees(du_playing()); if (!du_playing()) return;
    if (s == du.back) du_wake_all();
    for (i = 1; i < 16; i++) { /* these are in the wide picture only */
        int x = du_x(i); if (!(nes.ram[0x700 + i] & 0x80) || !(nes.ram[0x700 + i] & 0x20) || nes.ram[0x600 + i] == 0xFF || nes.ram[0x620 + i] == 0x5A || (x >= 0 && x < 256) || x < -wide_margin - 16 || x >= 272 + wide_margin) continue;
        du_far[du_far_n].slot = i; du_far[du_far_n].got = 0; du_far[du_far_n++].sprite = nes.ram[0x620 + i]; nes.ram[0x620 + i] = 0x5A;
    }
}
static int duck_copy(int px) { /* twice: those the real drawing leaves out, with all their sprites; then what sticks out of the screen of the others */
    int i, k, pass, x = (nes.ram[0xF3] << 8 | nes.ram[0xF2]) + px; u8 far[16] = {0}, keep[16]; if (!du_playing()) return 0;
    for (i = 0; i < 16; i++) {
        int at = du_x(i); if (!(nes.ram[0x700 + i] & 0x20)) nes.ram[0x700 + i] = 0;
        if ((at < 0 || at > 255) && cr_hidden(cr.floor, (at + x - px) >> 4)) nes.ram[0x700 + i] = 0;
    }
    for (i = 0; i < du_far_n; i++) { int s = du_far[i].slot; nes.ram[0x620 + s] = du_far[i].sprite; far[s] = (du_x(s) > 0) == (px > 0) ? 1 : 2; }
    nes.ram[0x7F] = 0; /* no status bar */ nes.ram[0xF2] = (u8)x; nes.ram[0xF3] = (u8)(x >> 8); memcpy(keep, nes.ram + 0x700, 16);
    for (pass = 1; pass >= 0; pass--) {
        for (i = 0; i < 16; i++) nes.ram[0x700 + i] = far[i] == pass ? keep[i] : 0;
        gh_call(0x8000); if (gh_dead) return 0;
        if (!pass) { gh_take(px, 0); break; }
        for (i = 0; i < du_far_n; i++) if (far[du_far[i].slot] == 1 && keep[du_far[i].slot]) { du_far[i].got = 1; for (k = 0; k < 6; k++) du_far[i].r[k] = nes.ram[du_reg[k] + du_far[i].slot]; }
        for (i = 0; i < 64; i++) { u8 *o = nes.ram + 0x200 + i * 4; if (o[0] < 0xEF && gh_next.n < 128) { Ghost *g = gh_next.g + gh_next.n++; g->x = (short)(o[3] + px); g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = 2; } o[0] = 0xF8; }
    }
    return 1;
}
static void duck_report(FILE *f) { fprintf(f, "duck: room %d proven %d at %d floor %d changed %d; things %d woken %d\n", cr.ready, cr.proven, cr.x, cr.floor, cr.over_n, du.found, du_woke); }
static const WideGame wide_duck = {"duck", duck_find, duck_ready, cr_origin, cr_cell, duck_before, duck_copy, duck_reset, duck_report};
#endif
