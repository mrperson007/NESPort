/* Widescreen plug-in for Mega Man 2 and what is built like it. Included by wide_games.c, which explains how.

   LEVEL. A stage has a 16K bank of its own (its number & 7; the last six share with the first six): at $8500 the screens, 64 bytes each, column by column;
   a byte is a block of 32x32 pixels: at $8000 its four metatiles (top left, bottom left, top right, bottom right), at $8400 their palettes. A metatile is
   four tiles in a row in the pattern table (again column by column), its top two bits what it is made of. The screens stand side by side; $B400 has a byte
   for each room: how many screens more than one, and how it is left at its right end: 20 a door, 40 down, 80 up. What stands beside a room in the cartridge
   is therefore only really beside it if there is a door between them. Elsewhere the picture goes on with something that could have been there.
   Every frame all of this is compared with video memory; unless nearly all agrees nothing is used. What the game has changed in video memory (doors) goes first.

   THINGS. 32 slots: 0 Mega Man, 1 the boss, 2-15 shots, 16-31 the rest. $0420 flags (80 in use, 40 facing right, 20 not drawn, 1 hurts, 2 can be hit), $0400 kind,
   $0440/$0460 x, $04A0 y, $0680/$06A0 animation. The game reckons with 8 bits on the screen, and drops what leaves it. So those beside the screen are kept out of its
   sight (far[] below has them), and have their turn on a copy of the machine whose camera is pushed aside; only the RAM is kept of it. There they behave as on the screen.
   Mega Man's own shots fly on into the sides in the same way; to the game they are gone, so he can shoot as often as ever.
   The stage's lists of enemies and items ($B600.. and $BA00..) are sorted by x; $48/$49 and $4C/$4D are how far they have been gone through at the left and right edge. */
#define MM_NONE -1
#define MM_BEYOND 8     /* columns of metatiles made up beyond an end */
#define MM_OVER 128
#define MM_ROWS 15
static struct {
    int found, ready, proven, x, y, stage, bank, scr, scr2, down, busy, kinds;    /* scr2: on the way up or down, the other screen; down: which way */
    int lo, hi, lo2, hi2;                                                         /* what may be seen from here, in screens */
    int over_n; struct { int col, row; u8 t[4], pal; } over[MM_OVER]; u8 over_at[MM_ROWS * 32]; u32 pictures; int own, from, skip, scene;
    struct { int stage, dir, edge; short m[MM_ROWS][MM_BEYOND]; } end[6]; int end_n;
    int made;                                                                     /* place of the table of what metatiles are made of */
} mm;
static int mm_byte(int a) { return prg[mm.bank + (a & 0x3FFF)]; }
static int mm_meta(int col, int row) { /* metatile there and its palette << 8 */
    int s = col >> 4, b, m; if (col < 0 || s >= 0x30 || row < 0 || row >= MM_ROWS) return MM_NONE;
    b = mm_byte(0x8500 + s * 64 + (col >> 1 & 7) * 8 + (row >> 1)); m = mm_byte(0x8000 + b * 4 + (col & 1) * 2 + (row & 1));
    return m | (mm_byte(0x8400 + b) >> ((row & 1) * 4 + (col & 1) * 2) & 3) << 8;
}
static int mm_solid(int m) { int k = m >> 6 & 3; if (m < 0) return 0; if (k > 1) k = prg[mm.made + mm.stage * 2 + k - 2]; return k == 1 || (k > 2 && k < 8); }

/* ---- beyond an end: every place of the stage is tried; what stands next to it should be what stands at the end, ground stays ground and air stays air at their
   heights, and the plainer the better. Or else its own last columns over and over. */
static int mm_room(int s, int *lo, int *hi);
static int mm_wall(int col) { int r = 0; while (r < MM_ROWS && mm_solid(mm_meta(col, r))) r++; return r == MM_ROWS; }
static u8 mm_pairs[256 * 32]; static short mm_count[256]; /* which metatile is ever found to the right of which, and how often each is there */
static int mm_id(int m) { return (m & 63) | (m >> 8) << 6; }
static int mm_pair(int dir, int in, int out) { int a = mm_id(dir > 0 ? in : out), b = mm_id(dir > 0 ? out : in); return mm_pairs[a * 32 + (b >> 3)] >> (b & 7) & 1; }
static void mm_find_pairs(void) {
    int s, r, a, b; memset(mm_pairs, 0, sizeof mm_pairs); memset(mm_count, 0, sizeof mm_count);
    for (s = 0; s < 0x30; s = b + 1) { if (mm_room(s, &a, &b) < 0 || b >= 0x30) break; for (r = 0; r < MM_ROWS; r++) for (int c = a * 16; c <= b * 16 + 15; c++) {
        int m = mm_id(mm_meta(c, r)); mm_count[m]++; if (c > a * 16) { int l = mm_id(mm_meta(c - 1, r)); mm_pairs[l * 32 + (m >> 3)] |= 1 << (m & 7); } } }
}
static int mm_follow(int dir, int m) { /* something that may stand next to it, and next to itself if possible */
    int best = -1, at = m; if (m < 0 || (m & 0xC0) || mm_pair(dir, m, m)) return m;
    for (int b = 0; b < 256; b++) for (int q = 0; q < 4; q++) { int n = mm_byte(0x8000 + b * 4 + q) | (mm_byte(0x8400 + b) >> ((q & 1) * 4 + (q & 2)) & 3) << 8, s; if ((n & 0xC0) || !mm_pair(dir, m, n) || !mm_pair(dir, n, n)) continue;
        s = (n >> 8 == m >> 8 ? 100 : 0) + mm_count[mm_id(n)]; if (s > best) best = s, at = n; }
    return at;
}
static void mm_make_end(int k, int dir, int edge, int lo, int hi) { /* lo, hi: screens of the room */
    int r, i, j, best = -(1 << 20), turn = 2, at = -1, n, wall = mm_wall(edge); int e[4][MM_ROWS], air[MM_ROWS];
    mm.end[k].stage = mm.stage; mm.end[k].dir = dir; mm.end[k].edge = edge;
    for (i = 0; i < 4; i++) for (r = 0; r < MM_ROWS; r++) e[i][r] = mm_meta(edge - dir * i, r);
    for (r = 0; r < MM_ROWS; r++) air[r] = !mm_solid(e[0][r]);
    for (j = 1; j <= 4; j *= 2) { /* its own last j columns: how well do they fit onto themselves? */
        int s = 0; for (r = 0; r < MM_ROWS; r++) { for (i = j; i < 4; i++) s += (e[i][r] == e[i - j][r]) * 3; for (i = 0; i < j; i++) s -= mm_solid(e[i][r]) == air[r] ? 12 : 0; } if (j == 4) s -= 20; if (j == 2) s += 12;
        if (s > best) best = s, turn = j;
    }
    best = MM_ROWS * 4; n = wall ? 0 : 0x300; lo = lo * 16; hi = hi * 16 + 15;
    for (i = 0; i < n; i++) { int s = -20, same = 0, a, b; /* column i stands for the first one beyond */
        if ((i & 15) == 0) { if (mm_room(i >> 4, &a, &b) < 0) break; if (b >= 0x30) break; }
        if (i - dir < a * 16 || i - dir > b * 16 + 15 || i + dir * 5 < a * 16 || i + dir * 5 > b * 16 + 15) continue;
        if (i >= lo && i <= hi) s = 0;
        for (r = 0; r < MM_ROWS; r++) if (mm_meta(i - dir, r) == e[0][r]) s += 6, same++;
        if (same < 10) continue;
        for (r = 0; r < MM_ROWS; r++) { if (mm_meta(i - 2 * dir, r) == e[1][r]) s += 3; for (j = 0; j < 6; j++) if (mm_solid(mm_meta(i + dir * j, r)) == air[r]) s -= air[r] ? 6 : 15; }
        if (s > best) best = s, at = i;
    }
    for (r = 0; r < MM_ROWS; r++) {
        for (i = j = 0; i < turn; i++) j += mm_pair(dir, e[turn - 1 - i][r], e[(turn * 2 - 2 - i) % turn][r]); /* does that ever occur? */
        for (i = 0; i < MM_BEYOND; i++) mm.end[k].m[r][i] = (short)(at >= 0 ? (i < 6 ? mm_meta(at + dir * i, r) : mm.end[k].m[r][i - 2]) : j == turn || (e[0][r] & 0xC0) ? mm_meta(edge + dir * (i % turn + 1 - turn), r) : mm_follow(dir, i ? mm.end[k].m[r][i - 1] : e[0][r]));
    }
}
static int mm_seen(int col, int row, int lo, int hi) { /* the metatile to show there, from a room of screens lo..hi */
    int i, dir = col < lo * 16 ? -1 : col > hi * 16 + 15 ? 1 : 0, edge = dir < 0 ? lo * 16 : hi * 16 + 15, n = (col - edge) * dir - 1; if (!dir) return mm_meta(col, row);
    if (n >= MM_BEYOND) return MM_NONE;
    for (i = 0; i < LEN(mm.end); i++) if (mm.end[i].stage == mm.stage && mm.end[i].dir == dir && mm.end[i].edge == edge) return mm.end[i].m[row][n];
    i = mm.end_n++ % LEN(mm.end); mm_make_end(i, dir, edge, lo, hi); return mm.end[i].m[row][n];
}

/* ---- once per frame */
static void mm_forget(void) { for (int i = 0; i < LEN(mm.end); i++) mm.end[i].stage = -1; mm.over_n = 0; memset(mm.over_at, 0, sizeof mm.over_at); mm.ready = mm.proven = mm.busy = 0; mm.stage = -1; mm.own = mm.skip = 0; mm.pictures = 0; }
static int mm_room(int s, int *lo, int *hi) { /* number of the room this screen is in */
    int k, a = 0, n; for (k = 0; k < 0x30; k++, a += n) { if (k == mm.from) a += mm.skip; n = (mm_byte(0xB400 + k) & 0x1F) + 1; if (s < a + n) { *lo = a; *hi = a + n - 1; return k; } } *lo = *hi = s; return -1;
}
static void mm_place(void) { /* between the rooms of a stage and those of the one it shares with there can be a few unused screens */
    int a, b, k = nes.ram[0x38], s = nes.ram[0x14]; if (mm.stage < 8 || mm.skip || k >= 0x30 || nes.ram[0x15] - s != (mm_byte(0xB400 + k) & 0x1F)) return;
    if (mm_room(s, &a, &b) == k && a == s) return; mm.from = k; for (mm.skip = 1; mm.skip < 4 && (mm_room(s, &a, &b) != k || a != s); mm.skip++) ; if (mm.skip == 4) mm.skip = 0; else mm_find_pairs();
}
static void mm_range(int s, int *lo, int *hi) { /* and what can be seen from it: through doors, too */
    int a, b, k = mm_room(s, lo, hi), z = nes.ram[0x14], y = nes.ram[0x15]; if (k < 0) return;
    if (z <= s && y >= s && y - z < 0x20 && (z != *lo || y != *hi)) { *lo = z; *hi = y; return; } /* the game knows better */
    if (mm_byte(0xB400 + k) & 0x20) mm_room(*hi + 1, &a, hi);
    if (k && mm_byte(0xB400 + k - 1) & 0x20) mm_room(*lo - 1, lo, &b);
}
static void mm_shown(int col, int row, u8 *t, u8 *pal) { /* what video memory has for this metatile */
    const u8 *n = nes.vram + nes.nt[col >> 4 & 1] * 0x400; int c = col & 15, a = row * 64 + c * 2; t[0] = n[a]; t[1] = n[a + 1]; t[2] = n[a + 32]; t[3] = n[a + 33];
    *pal = n[0x3C0 + (row >> 1) * 8 + (c >> 1)] >> ((row & 1) * 4 + (c & 1) * 2) & 3;
}
static void mm_tiles(int m, u8 *t) { u8 a = (u8)(m << 2); t[0] = a; t[2] = a + 1; t[1] = a + 2; t[3] = a + 3; }
static int mm_same(int col, int row, u8 *t, u8 *pal) { u8 u[4]; int m = mm_meta(col, row); mm_shown(col, row, t, pal); if (m < 0) return 0; mm_tiles(m, u); return !memcmp(t, u, 4) && *pal == m >> 8; }
static u32 mm_pictures(void) { /* of the background */ const u8 *p = nes.chrram + ((nes.ctrl & 0x10) << 8); u32 s = 0; for (int i = 0; i < 0x1000; i += 4) s = s * 31 + (p[i] | p[i + 1] << 8 | p[i + 2] << 16 | (u32)p[i + 3] << 24); return s; }
static int mm_boss(void) { /* 1: a boss has brought other pictures along, so the room before can't be shown any more; 2: he is part of the background and moves with it, and both halves of video memory are his */
    const u8 *z = nes.ram; if (!z[0xB1]) { mm.pictures = 0; mm.own = 0; return 0; }
    u32 s = mm_pictures(); if (!mm.pictures) mm.pictures = s; if (s != mm.pictures && !mm.own) mm.own = 1; if (z[0xB8] || z[0xB9]) mm.own = 2; return mm.own;
}
/* Pictures that aren't a stage: the city beside the tower at the beginning goes on to the left with a piece of itself, and beside Wily's castle the sky and the night go on as they are at the edges. */
static int mm_at(int c, int r) { const u8 *n = nes.vram + nes.nt[r < 30 ? 0 : 2] * 0x400; r %= 30; return n[r * 32 + c] | (n[0x3C0 + (r >> 2) * 8 + (c >> 2)] >> ((r & 2) * 2 + (c & 2)) & 3) << 8; }
static int mm_colour(int c, int r) { /* the one colour of a cell, or -1 */
    int t = mm_at(c, r), b; const u8 *p = nes.chrram + ((nes.ctrl & 0x10) << 8) + (t & 255) * 16; for (int i = 0; i < 16; i++) if (p[i] != p[i & 8] || (p[i] && p[i] != 255)) return -1; b = (p[0] & 1) | (p[8] & 2); return b ? b | t >> 8 << 2 : 0;
}
static int mm_empty(int r) { int c = 0; while (c < 4 && !mm_colour(c, r)) c++; return c == 4; }
static int mm_scene(void) {
    int r, wall = 0, city = 0, rough = 0; if (nes.ram[0x29] != 13 || nes.nt[0] != nes.nt[1] || nes.nt[2] != nes.nt[3] || nes.nt[0] == nes.nt[2]) return 0;
    if (nes.ram[0x2A] >= 8 && nes.ram[0x2A] < 14) { for (r = 0; r < 60; r++) rough += (mm_colour(0, r) < 0) + (mm_colour(31, r) < 0); return rough > 2 && rough < 60 ? 2 : 0; }
    for (r = 0; r < 60; r++) { int t = mm_colour(31, r); if (t > 0) { wall++; city += !mm_empty(r) && mm_colour(0, r) != t; } }
    return wall > 15 && city > 5 ? 1 : 0;
}
static int mm_ready(void) {
    const u8 *z = nes.ram; int r, c, n = 0, good = 0, was = mm.ready, x = z[0x20] << 8 | z[0x1F], first = -1, kinds = 0; u8 t[4], pal; static u32 ver;
    mm.ready = 0; if (!mm.found) return 0;
    if ((mm.scene = mm_scene())) { mm.stage = -1; return mm.ready = 1; }
    if (nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] || nes.nt[0] == nes.nt[1] || z[0x2A] > 14 || z[0x20] >= 0x30) return 0;
    if (z[0x2A] != mm.stage) { mm_forget(); was = 0; mm.stage = z[0x2A]; mm.bank = (mm.stage & 7) * 0x4000 % prg_size; ver = 0; if (mm.stage > 13) { mm.stage = -1; return 0; } mm_find_pairs(); }
    { int o = mm.own; mm_boss(); if (o != mm.own) ver = 0; } if (mm.own == 2) { mm.x = x & 0x100; mm.y = 0; return mm.ready = 1; }
    if (z[0x22]) { /* on the way up or down: rows are being replaced */
        int s = z[0x440]; if (!was || z[0x1F] || mm.busy > 200) return 0;
        if (!mm.busy) { if (s != z[0x20] + 1 && s != z[0x20] - 1) return 0; mm.scr = z[0x20]; mm.scr2 = s; mm.down = z[0x22] < 0x78; mm.lo2 = mm.lo; mm.hi2 = mm.hi; mm_range(s, &c, &r); if (c <= mm.scr && s <= r) mm_room(s, &c, &r); mm.lo2 = c; mm.hi2 = r; }
        mm.busy++; mm.x = mm.scr << 8; mm.y = z[0x22]; return mm.ready = 1;
    }
    if (mm.busy) { ver = 0; if (mm.busy > 0 && z[0x20] == mm.scr) { mm.x = mm.scr2 << 8; mm.lo = mm.lo2; mm.hi = mm.hi2; mm.busy = -1; mm.over_n = 0; memset(mm.over_at, 0, sizeof mm.over_at); return mm.ready = 1; } mm.busy = 0; } /* it is there, but still counted as the old one */
    mm.y = 0; if (was && ver == w_ver && mm.x == x) return mm.ready = 1;
    for (c = (x + 15) >> 4; c < (x + 256) >> 4; c++) for (r = 0; r < MM_ROWS; r++) { int s = mm_same(c, r, t, &pal), m = mm_meta(c, r); n++; good += s; if (m != first && kinds < 4) kinds++, first = m; }
    if (good * 100 < n * (was ? 65 : 85)) return 0;
    if (kinds >= 3) mm.proven = 1;
    if (!mm.proven) return 0;
    ver = w_ver; mm.x = x; mm_place(); mm_range(x >> 8, &mm.lo, &mm.hi); if (mm.own) mm.lo = mm.hi = x >> 8; mm.over_n = 0; memset(mm.over_at, 0, sizeof mm.over_at);
    for (c = (x - 96) >> 4; c <= (x + 352) >> 4; c++) {
        if (c >> 4 < mm.lo || c >> 4 > mm.hi) continue;
        for (good = r = 0; r < MM_ROWS; r++) good += mm_same(c, r, t, &pal);
        if (good == MM_ROWS || (good < 11 && (c < x >> 4 || c > (x + 255) >> 4))) continue;
        for (r = 0; r < MM_ROWS; r++) if (!mm_same(c, r, t, &pal) && mm.over_n < MM_OVER) { mm.over[mm.over_n].col = c; mm.over[mm.over_n].row = r; memcpy(mm.over[mm.over_n].t, t, 4); mm.over[mm.over_n].pal = pal; mm.over_at[r * 32 + (c & 31)] = (u8)++mm.over_n; }
    }
    return mm.ready = 1;
}
static int mm_origin(int h, int v, int mx, int my, int *x, int *y) {
    int d; if (mm.ready && mm.scene) { *x = h; *y = v; return !h && mx == 256 && my == 480; }
    if (!mm.ready || mx != 512 || my != 240) return 0;
    d = around(h - mm.x, 512); if (mm.own == 2) { *x = 512 + h; *y = v; return 1; } if (mm.busy > 0 && mm.busy < 4 && !mm.down && v < 16) v += 240; /* hasn't begun to move in the picture */
    if (d < -16 || d > 16) return 0;
    if (arounds(v - mm.y, 240) > 16 || arounds(v - mm.y, 240) < -16) return 0;
    *x = mm.x + d; *y = v; return 1;
}
static int mm_cell(int col, int row, Cell *c) {
    int k = col >> 1, r = row >> 1, q = (col & 1) + (row & 1) * 2, m, o; u8 t[4]; if (!mm.ready || row < 0 || row >= (mm.scene ? 120 : 60)) return 0;
    if (mm.scene) { r = row % 60; m = mm_at(col < 0 ? mm.scene == 2 || mm_empty(r) || mm_colour(31, r) <= 0 ? 0 : modulo(col, 18) : col > 31 ? 31 : col, r); c->tile = (u8)m; c->pal = (u8)(m >> 8); return 1; }
    if (mm.own == 2) { mm_shown(k, r % MM_ROWS, t, &c->pal); c->tile = t[q]; return 1; }
    if (mm.busy > 0) { /* two rooms, one above the other; the one it comes from is above on the way down */
        int old = (r < MM_ROWS) == mm.down; if (r >= MM_ROWS) r -= MM_ROWS;
        if (!old) k += (mm.scr2 - mm.scr) * 16;
        m = old ? mm_seen(k, r, mm.lo, mm.hi) : mm_seen(k, r, mm.lo2, mm.hi2);
    } else {
        if (r >= MM_ROWS) return 0;
        o = mm.over_at[r * 32 + (k & 31)]; if (o && mm.over[o - 1].col == k && mm.over[o - 1].row == r) { c->tile = mm.over[o - 1].t[q]; c->pal = mm.over[o - 1].pal; return 1; }
        m = mm_seen(k, r, mm.lo, mm.hi);
    }
    if (m < 0) return 0;
    mm_tiles(m, t); c->tile = t[q]; c->pal = (u8)(m >> 8); return 1;
}
/* ---- things */
#define MM_FAR 40
#define MM_PASS (wide_margin + 16)
static struct {
    int on, spawn, spawn_item, step, shots, solids, draw, draw_shot, draw_still, draw_shot_still, flags, idle, count, turns[2];  /* the game's routines (addresses), its table of flags */
    struct { u8 slot, stamp, d[22]; } far[MM_FAR]; int far_n;
    struct { u8 on, kind, flags, keep[2]; } was[32];
    int hi, lo, ihi, ilo, x, stage, room, age, woken, passes, back, pushed;
} mt;
static NES mt_keep;
static int mt_adr(int slot, int k) { return k < 16 ? (k < 8 ? 0x400 : 0x500) + k * 0x20 + slot : 0xF0 + slot + (k < 20 ? k - 16 : k - 14) * 0x10; } /* the bytes that belong to a slot; from 16 on not for shots */
static void mt_get(int slot, u8 *d) { for (int k = 0; k < (slot < 16 ? 16 : 22); k++) d[k] = nes.ram[mt_adr(slot, k)]; }
static void mt_put(int slot, const u8 *d) { for (int k = 0; k < (slot < 16 ? 16 : 22); k++) nes.ram[mt_adr(slot, k)] = d[k]; }
static void mt_clear(int slot) { nes.ram[0x420 + slot] = 0; if (slot > 15) nes.ram[0xF0 + slot] = nes.ram[0x120 + slot] = 0xFF, nes.ram[0x150 + slot] = 0; }
static int mt_cam(void) { return nes.ram[0x20] << 8 | nes.ram[0x1F]; }
static int mt_x(int slot) { return (nes.ram[0x440 + slot] << 8 | nes.ram[0x460 + slot]) - mt_cam(); }
static int mt_far_x(int i) { return (mt.far[i].d[2] << 8 | mt.far[i].d[3]) - mt_cam(); }
static int mt_free(int slot) { /* this one or another for a shot */
    if (slot > 15 || !(nes.ram[0x420 + slot] & 0x80)) return slot; for (int i = 9; i > 1; i--) if (!(nes.ram[0x420 + i] & 0x80)) return i; return -1;
}
/* A thing beside the screen keeps its slot, for others may refer to it by its number: something that only waits stands there for it. */
static void mt_idle(int s, int stamp) { u8 *z = nes.ram; z[0x400 + s] = (u8)mt.idle; z[0x420 + s] = 0xA0; z[0x4E0 + s] = 0x80; z[0x620 + s] = (u8)stamp; z[0x660 + s] = (u8)~stamp; z[0x680 + s] = z[0x6A0 + s] = z[0x150 + s] = 0; }
static int mt_is_idle(int s) { u8 *z = nes.ram; return z[0x400 + s] == mt.idle && z[0x420 + s] == 0xA0 && z[0x4E0 + s] >= 0x40 && (u8)(z[0x620 + s] ^ z[0x660 + s]) == 0xFF; }
static void mt_store(int s, const u8 *d) { if (mt.far_n == MM_FAR) return; mt.far[mt.far_n].slot = (u8)s; mt.far[mt.far_n].stamp = (u8)++mt.count; memcpy(mt.far[mt.far_n++].d, d, 22); if (s > 15) mt_idle(s, mt.count); }
static void mt_keep_far(int s) { u8 d[22]; mt_get(s, d); mt_store(s, d); if (s < 16) mt_clear(s); }
static void mt_release(int live) { /* back into the game's hands (they are off the screen, so it will drop them); after a state was loaded there may be some left whose real nature isn't known */
    for (int i = 0; live && i < mt.far_n; i++) { int s = mt.far[i].slot; if (s > 15 && mt_is_idle(s) && nes.ram[0x620 + s] == mt.far[i].stamp) mt_put(s, mt.far[i].d); }
    mt.far_n = 0; for (int s = 16; s < 32; s++) if (mt_is_idle(s)) mt_clear(s);
}
static int mt_room_left(void) { int n = 0; for (int s = 16; s < 32; s++) n += !(nes.ram[0x420 + s] & 0x80); return n; }
static int mt_unseen(int kind, int flags) { return flags & 0x20 && (kind < 0x40 || kind > 0x43); } /* it isn't seen but sends others (but these make parts of the scenery rise, and are only not seen yet) */
static void mt_call(u16 pc) { gh_dead = 0; gh_end = nes.next_event = nes.cyc + 150000; gh_call(pc); }
static void mt_shift(int px) { /* the camera, on a copy; Mega Man stays within reach of 8 bits */
    int x = mt_cam() + px, m = nes.ram[0x440] << 8 | nes.ram[0x460]; nes.ram[0x1F] = (u8)x; nes.ram[0x20] = (u8)(x >> 8); m -= x; m = m < 0 ? 0 : m > 255 ? 255 : m; m += x; nes.ram[0x440] = (u8)(m >> 8); nes.ram[0x460] = (u8)m;
}
static void mt_begin(void) { memcpy(&mt_keep, &nes, sizeof nes); ghosting = 1; }
static void mt_end(void) { /* only the RAM of the copy is kept, without what the push did */
    static const u8 zp[] = {0x1B,0x1D,0x1F,0x20,0x27,0x29,0x2B,0x2D,0x2E,0x2F,0x4B,0x4E,0x55,0x69}; ghosting = 0;
    if (!gh_dead) { u8 *o = mt_keep.ram, *n = nes.ram; for (int i = 0; i < LEN(zp); i++) n[zp[i]] = o[zp[i]]; memcpy(n, o, 0x12); memcpy(n + 0x56, o + 0x56, 0x10); n[0x440] = o[0x440]; n[0x460] = o[0x460]; memcpy(o, n, 0x180); memcpy(o + 0x200, n + 0x200, 0x600); }
    memcpy(&nes, &mt_keep, sizeof nes);
}
static void mt_page(int bank) { nes.page[0] = bank * 2; nes.page[1] = bank * 2 + 1; }
static void mt_wake(int i, int item) { u16 pc = (u16)(item ? mt.spawn_item : mt.spawn); mt_begin(); mt_page(mm.stage & 7); nes.y = (u8)i; mt_call(pc); mt_end(); mt.woken++; }
static void mt_pass(int side) { /* those beside the screen on this side have their turn */
    int i, n = 0, any = 0, shots = 0; for (i = 0; i < mt.far_n; i++) if ((mt_far_x(i) > 128) == side) any = 1, shots |= mt.far[i].slot < 16; if (!any) return;
    u8 near[32][22], out[32][22], on[32]; memcpy(&mt_keep, &nes, sizeof nes);
    for (i = 2; i < 32; i++) { mt_get(i, near[i]); if (i < 16) mt_clear(i); else if (nes.ram[0x420 + i] & 0x80) mt_idle(i, 0); }
    for (i = 0; i < mt.far_n; i++) { if ((mt_far_x(i) > 128) != side) mt.far[n++] = mt.far[i]; else { int s = mt_free(mt.far[i].slot); if (s >= 0) mt_put(s, mt.far[i].d); if (s > 15) near[s][1] = 0; } }
    mt.far_n = n; ghosting = 1; mt_shift(side ? MM_PASS : -MM_PASS); if (!nes.ram[0x4B]) nes.ram[0x4B] = 1;
    mt_call((u16)mt.solids); if (shots && !gh_dead) mt_call((u16)mt.shots); if (!gh_dead) mt_page(14), mt_call((u16)mt.step);
    if (gh_dead) { ghosting = 0; memcpy(&nes, &mt_keep, sizeof nes); for (i = 16; i < 32; i++) if (!near[i][1]) mt_clear(i); return; } /* can't be: they are gone */
    for (i = 2; i < 32; i++) { on[i] = nes.ram[0x420 + i] >> 7 && !(i > 15 && mt_is_idle(i)); mt_get(i, out[i]); }
    mt.passes++; mt_end();
    for (i = 2; i < 32; i++) { if (i < 16 || near[i][1] & 0x80) mt_put(i, near[i]); else if (!on[i]) mt_put(i, out[i]); if (on[i]) mt_store(i, out[i]); }
}
static int mt_list(int base, int i) { return mm_byte(base + i) << 8 | mm_byte(base + (base == 0xB600 ? 0x100 : 0x40) + i); }
static void mt_lists(int first) { /* wake what comes into the wide picture */
    int x = mt_cam(), was = first ? x : mt.x, lo = nes.ram[0x14] << 8, hi = (nes.ram[0x15] << 8) + 255, r = x + 255 + wide_margin + 8, l = x - wide_margin - 8, k; if (r > hi) r = hi; if (l < lo) l = lo;
    for (k = 0; k < 2; k++) {
        int base = k ? 0xBA00 : 0xB600, max = k ? 0x40 : 0xFF, a = k ? mt.ilo : mt.lo, b = k ? mt.ihi : mt.hi, t, i; if (first) a = nes.ram[k ? 0x4C : 0x48], b = nes.ram[k ? 0x4D : 0x49];
        for (; b < max && (t = mt_list(base, b)) <= r; b++) { if (mm_byte(base + 0) == 0xFF || t >= 0xFF00) break; if (k ? nes.ram[0x140 + b] != 0 && t > x + 255 : t > x + 255 && !mt_unseen(mm_byte(0xB900 + b), prg[mt.flags + mm_byte(0xB900 + b)])) { if (mt_room_left() < 3) break; mt_wake(b, k); } }
        while (b > 0 && mt_list(base, b - 1) > r + 16) b--;
        for (; a > 0 && (t = mt_list(base, a - 1)) >= l; a--) if (k ? nes.ram[0x140 + a - 1] != 0 && t < x : t < x && !mt_unseen(mm_byte(0xB900 + a - 1), prg[mt.flags + mm_byte(0xB900 + a - 1)])) { if (mt_room_left() < 3) break; mt_wake(a - 1, k); }
        while (a < max && mt_list(base, a) < l - 16) a++;
        if (!k && x != was) for (i = 0; i < max && (t = mt_list(base, i)) < 0xFF00; i++) if (mt_unseen(mm_byte(0xB900 + i), prg[mt.flags + mm_byte(0xB900 + i)]) && ((t > was + 255 && t <= x + 255) || (t < was && t >= x))) mt_wake(i, 0); /* what isn't seen, but sends others: where it always was */
        if (k) mt.ilo = a, mt.ihi = b; else mt.lo = a, mt.hi = b;
        nes.ram[k ? 0x4C : 0x48] = (u8)a; nes.ram[k ? 0x4D : 0x49] = (u8)b; /* so the game finds nothing left to do */
    }
}
static int mt_simple(int kind) { int h = prg[mt.turns[0] + kind] | prg[mt.turns[1] + kind] << 8, p = 0x38000 + (h & 0x3FFF); return prg[p] == 0x20 && prg[p + 3] == 0x60; } /* its turn is one call of the routine that moves things */
static int mt_boss_part(int s) { return nes.ram[0xB1] && s > 15 && mt.was[s].keep[0] == 0xFF && !mt_simple(mt.was[s].kind); } /* moves as the boss does, not by itself */
static int mt_behind_wall(int s) { /* in a boss's room nothing flies on over the walls */
    int x = mt_x(s) + mt_cam(), e = x < mt_cam() + 128 ? mt_cam() : mt_cam() + 255; return nes.ram[0xB1] && nes.ram[0x4A0 + s] < 240 && mm_solid(mm_meta(e >> 4, nes.ram[0x4A0 + s] >> 4));
}
static int mt_dropped(int s) { /* has the game just dropped it because it left the screen? */
    int x = mt_x(s), y = nes.ram[0x4A0 + s]; return mt.was[s].on && nes.ram[0x400 + s] == mt.was[s].kind && (nes.ram[0x420 + s] & 0xC0) == 0x40 && !mt_unseen(mt.was[s].kind, mt.was[s].flags) && y < 0xF0 && ((x < 8 && x > -24) || (x >= 0xF8 && x < 0x118)) && (s > 15 || !(mt.was[s].flags & 2)) && !mt_boss_part(s) && !mt_behind_wall(s);
}
static int mt_playing(void) { /* called from a loop that has just had the things' turn? */
    int r = (nes.ram[0x101 + nes.s] | nes.ram[0x102 + nes.s] << 8) + 1; if (!mt.on || !mm.ready || mm.scene || mm.busy || r < 0x8000) return 0;
    r = nes.page[(r >> 13) & 3] * 0x2000 + (r & 0x1FFF); return prg[r - 6] == 0x20 && W16(r - 5) == mt.step;
}
static void mt_push_out(int s) { /* what was sent in from the edge of the screen comes from the edge of the wide picture */
    int x = mt_x(s), right = nes.ram[0x420 + s] & 0x40, k = nes.ram[0x400 + s], i; if (k == 6 || k >= 0x76 || mt.was[s].on || nes.ram[0x420 + s] & 0x20 || (right ? x < -8 || x > 12 : x < 0xF0 || x > 0x108)) return;
    for (i = 16; i < 32; i++) if (i != s && nes.ram[0x420 + i] & 0x80 && !(nes.ram[0x420 + i] & 0x20) && abs(mt_x(i) - x) < 32 && abs(nes.ram[0x4A0 + i] - nes.ram[0x4A0 + s]) < 32) return; /* no, by someone there */
    for (i = 0; i < mt.far_n; i++) if (abs(mt_far_x(i) - x) < 32 && abs(mt.far[i].d[5] - nes.ram[0x4A0 + s]) < 32) return;
    x += mt_cam() + (right ? -wide_margin - 8 : wide_margin + 8); nes.ram[0x440 + s] = (u8)(x >> 8); nes.ram[0x460 + s] = (u8)x; mt.pushed++;
}
static void mm_before(void) {
    int i, n, x, first; u8 *z = nes.ram;
    if (!mt_playing()) { mt_release(1); mt.age = 0; memset(mt.was, 0, sizeof mt.was); return; }
    x = mt_cam(); first = !mt.age || abs(x - mt.x) > 16 || mt.stage != mm.stage || mt.room != z[0x14]; if (first) { mt_release(1); memset(mt.was, 0, sizeof mt.was); mt.age = 0; }
    for (i = n = 0; i < mt.far_n; i++) if (mt.far[i].slot < 16 || (mt_is_idle(mt.far[i].slot) && z[0x620 + mt.far[i].slot] == mt.far[i].stamp)) mt.far[n++] = mt.far[i]; /* the game cleared the slot */
    mt.far_n = n;
    for (i = 2; i < 32; i++) if (mt_dropped(i)) { /* a rider doesn't live without what it sits on (3D on 3E), nor a bird's egg when the bird has left the screen (38, 3A) */
        n = z[0x110 + i] & 31; if (i > 15 && z[0x400 + i] == 0x3D && n > 15 && n != i && z[0x420 + n] & 0x80 && z[0x400 + n] == 0x3E) mt_keep_far(n);
        if (i > 15 && z[0x400 + i] == 0x38 && !z[0x4E0 + i]) z[0x110 + i] = 0;
        z[0x420 + i] = (u8)(z[0x420 + i] << 1 | (mt.was[i].flags & 1)); if (i > 15) z[0xF0 + i] = mt.was[i].keep[0], z[0x120 + i] = mt.was[i].keep[1]; mt_keep_far(i); mt.back++; }
    if (!first && !z[0xB1]) for (i = 16; i < 32; i++) if (z[0x420 + i] & 0x80) mt_push_out(i);
    mt_pass(0); mt_pass(1); mt_lists(first);
    for (i = 16; i < 32; i++) if (z[0x420 + i] & 0x80 && !mt_unseen(z[0x400 + i], z[0x420 + i])) { int d = mt_x(i); if (z[0xB1] && (z[0xF0 + i] == 0xFF || mt_behind_wall(i))) continue; if ((d < 0 && d > -MM_PASS) || (d > 255 && d < 256 + MM_PASS)) mt_keep_far(i); } /* just woken */
    for (i = n = 0; i < mt.far_n; i++) { /* who comes onto the screen, or is too far away by now, or takes up too much room */
        int d = mt_far_x(i), right = mt.far[i].d[1] & 0x40, s = mt.far[i].slot; if (d >= (right ? 0 : 8) && d < (right ? 0xF8 : 0x100) && (s = mt_free(s)) >= 0) { mt_put(s, mt.far[i].d); continue; }
        if (s < 0) s = mt.far[i].slot; if (d > -MM_PASS - 16 && d < 272 + MM_PASS && (s < 16 || (d > -48 && d < 304) || mt_room_left() > 0)) mt.far[n++] = mt.far[i]; else if (s > 15) mt_clear(s);
    }
    mt.far_n = n; for (i = 0; i < n; i++) if (mt.far[i].slot > 15) mt_idle(mt.far[i].slot, mt.far[i].stamp);
    mt.x = x; mt.stage = mm.stage; mt.room = z[0x14]; mt.age++;
    for (i = 2; i < 32; i++) { mt.was[i].on = z[0x420 + i] >> 7; mt.was[i].kind = z[0x400 + i]; mt.was[i].flags = z[0x420 + i]; if (i > 15) mt.was[i].keep[0] = z[0xF0 + i], mt.was[i].keep[1] = z[0x120 + i]; }
}
static void mt_draw(int slot) {
    int x = mt_x(slot), a = nes.ram[0xAA]; if (!(nes.ram[0x420 + slot] & 0x80) || x < 0 || x > 255 || gh_dead) return;
    nes.ram[0x2B] = (u8)slot; mt_call((u16)(slot < 16 ? (a & (slot ? 2 : 4) ? mt.draw_shot_still : mt.draw_shot) : a ? mt.draw_still : mt.draw));
}
static int mm_copy(int px) {
    int i, k, side = px > 0; if (!mm.ready || mm.scene || !mt.on) return 0;
    mt_page(10); mt_shift(px); nes.ram[0x440] = gh_save.ram[0x440]; nes.ram[0x460] = gh_save.ram[0x460]; nes.ram[6] = nes.ram[3] = 0;
    { u8 near[32][22]; for (i = 2; i < 32; i++) mt_get(i, near[i]);
      for (i = 0; i < mt.far_n; i++) if ((mt_far_x(i) + px > 128) == side) { int s = mt.far[i].slot; mt_put(s, mt.far[i].d); mt_draw(s); if (gh_dead) return 0; mt.far[i].d[12] = nes.ram[0x680 + s]; mt.far[i].d[13] = nes.ram[0x6A0 + s]; }
      for (i = 0; i < 64; i++) { u8 *o = nes.ram + 0x200 + i * 4; if (o[0] < 0xEF && gh_next.n < 128) { Ghost *g = gh_next.g + gh_next.n++; g->x = (short)(o[3] + px); g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = 2; } o[0] = 0xF8; }
      for (i = 2; i < 32; i++) mt_put(i, near[i]); }
    for (i = 0; i < 16; i++) { k = (u8)(gh_save.ram[0x460 + i] - gh_save.ram[0x1F]) + (gh_save.ram[0x20] << 8 | gh_save.ram[0x1F]); nes.ram[0x440 + i] = (u8)(k >> 8); } /* the game looks at the low byte only; on the way to another room the high one is ahead */
    nes.ram[6] = 0; for (i = 0; i < 32; i++) { k = mt_x(i) + px; if (k < 40 || k > 216) mt_draw(i); } /* what sticks out of the screen */
    gh_take(px, 2); return !gh_dead;
}
static void mm_reset(void) { if (!mt.on) return; mm_forget(); mt_release(1); mt.age = 0; memset(mt.was, 0, sizeof mt.was); }
static int mt_find(void) {
    static const short spawn[] = {0x98, 0xA2,15, 0xDD,0,1, 0xF0,-1, 0xCA, 0x10,0xF8, 0x20,-1,-1, 0xB0,-1, 0x98, 0x9D,0,1}, item[] = {0x98, 0xA2,15, 0xDD,0x30,1, 0xF0,-1, 0xCA, 0x10,0xF8, 0x20},
        step[] = {0x38, 0xAD,0x60,4, 0xE5,0x1F, 0x85,0x2D, 0xA5,0xAA, 0xF0,-1, 0xC9,4, 0xD0,-1, 0xA2,0x10}, shots[] = {0xA2,15, 0x86,0x2B, 0xBD,0x20,4, 0x10,-1, 0x29,2}, solids[] = {0xA2,15, 0xA0,0, 0xBD,0x30,4, 0x10,-1, 0x29,0x10},
        draw[] = {0xA9,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA9,0, 0x85,6, 0x85,13, 0x85,12, 0xA5,0xAA, 0xF0,3, 0x4C,-1,-1, 0xA5,0x1C, 0x29,1, 0xD0,-1, 0xA9,0xFF, 0x85,12, 0xA9,0, 0x85,0x2B, 0x20,-1,-1, 0xB0,-1, 0xE6,0x2B, 0xA5,0x2B, 0xC9,0x10, 0xD0,-1, 0x20},
        still[] = {0xA9,0, 0x85,0x2B, 0xA5,0xAA, 0x29,4, 0xF0,-1, 0x20,-1,-1, 0x4C,-1,-1, 0x20}, flags[] = {0xA8, 0x48, 0xB9,-1,-1, 0x9D,0x30,4};
    int a = wide_scan(spawn, LEN(spawn)), b = wide_scan(item, LEN(item)), c = wide_scan(step, LEN(step)), d = wide_scan(shots, LEN(shots)), e = wide_scan(solids, LEN(solids)), f = wide_scan(draw, LEN(draw)), g = wide_scan(still, LEN(still)), h = wide_scan(flags, LEN(flags)), i;
    mt.on = 0; if (a < 0 || b < 0 || c < 0 || d < 0 || e < 0 || f < 0 || g < 0 || h < 0 || prg[f + 1] != 10 || c >> 14 != 14) return 0;
    for (i = g; i < g + 0x60 && !(prg[i] == 0xC9 && prg[i + 1] == 0x10); i++) ; while (i < g + 0x70 && prg[i] != 0x20) i++; /* the other loop: the first call after its first half */
#define MT_AT(p) (((p) & 0x3FFF) + 0xC000)
    mt.spawn = MT_AT(a); mt.spawn_item = MT_AT(b); mt.step = (c & 0x3FFF) + 0x8000; mt.shots = MT_AT(d); mt.solids = MT_AT(e); mt.flags = 0x3C000 + (W16(h + 3) & 0x3FFF);
    mt.draw_shot = W16(f + 38); mt.draw = W16(f + 51); mt.draw_shot_still = W16(g + 11); mt.draw_still = W16(i + 1);
    static const short kinds[] = {0xBC,0,4, 0xB9,-1,-1, 0x85,8, 0xB9,-1,-1, 0x85,9, 0xA9,-1, 0x48, 0xA9,-1, 0x48, 0x6C,8,0, 0xE6,0x2B, 0xA6,0x2B, 0xE0,0x20}; int t = wide_scan(kinds, LEN(kinds)), lo, hi; if (t < 0) return 0;
    for (mt.idle = 0, i = 0x7F; i > 0 && !mt.idle; i--) { lo = 0x38000 + ((W16(t + 4) + i) & 0x3FFF); hi = 0x38000 + ((W16(t + 9) + i) & 0x3FFF); int h = prg[lo] | prg[hi] << 8, p = 0x38000 + (h & 0x3FFF); if (h < 0x8000 || h >= 0xBFF0 || prg[p] != 0xBD || W16(p + 1) != 0x4E0 || prg[p + 3] != 0xD0) continue;
        p += 5 + (s8)prg[p + 4]; if (p >= 0 && p + 4 < prg_size && prg[p] == 0xDE && W16(p + 1) == 0x4E0 && prg[p + 3] == 0x60) mt.idle = i; } /* its turn is: if the counter isn't 0, count down */
    if (!mt.idle) return 0;
    mt.turns[0] = 0x38000 + (W16(t + 4) & 0x3FFF); mt.turns[1] = 0x38000 + (W16(t + 9) & 0x3FFF);
    gh_hook.ph = f; gh_hook.pc = (u16)MT_AT(f); gh_hook.oam = 2; return mt.on = 1;
}
static int mm_find(void) {
    static const short scr[] = {0x4A, 0x66,8, 0x4A, 0x66,8, 0x18, 0x69,0x85, 0x85,9, 0x86,1, 0xA4,0, 0xB1,8},
        made[] = {0x4A, 0xF0,-1, 0xC6,0, 0xC6,0, 0xA5,0x2A, 0x0A, 0x65,0, 0xAA, 0xBD,-1,-1, 0x85,0},
        room[] = {0xA5,0x2A, 0x29,7, 0x20,-1,-1, 0xB9,0x00,0xB4, 0xA8, 0xA9,0x0E, 0x20,-1,-1, 0x60};
    int m = wide_scan(made, LEN(made)); mm.found = 0; if (mapper_id != 1 || prg_size != 0x40000 || m < 0 || wide_scan(scr, LEN(scr)) < 0 || wide_scan(room, LEN(room)) < 0) return 0;
    mm.made = 0x3C000 + (W16(m + 14) & 0x3FFF); mm_forget(); mm.found = 1; mt_find(); return 2;
}
static void mm_report(FILE *f) { fprintf(f, "mm2: found %d ready %d proven %d stage %d at %d,%d screens %d-%d busy %d changed %d; things %d far %d woken %d back %d pushed %d passes %d idle %02X\n", mm.found, mm.ready, mm.proven, mm.stage, mm.x, mm.y, mm.lo, mm.hi, mm.busy, mm.over_n, mt.on, mt.far_n, mt.woken, mt.back, mt.pushed, mt.passes, mt.idle); }
static const WideGame wide_mm2 = {"mm2", mm_find, mm_ready, mm_origin, mm_cell, mm_before, mm_copy, mm_reset, mm_report};
