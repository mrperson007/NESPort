/* Widescreen plug-in for The Legend of Zelda. Included by wide_games.c, which explains how.

   The world is 16 by 8 rooms of one screen each (32 x 22 patterns under a status bar of 8 rows); so is the sheet that holds several dungeons. $EB is
   the room, $EC the next one while the screen slides ($12 = 7: $11 = 0 it is being prepared, 1 it moves; $98 the way: 1 right, 2 left, 4 down, 8 up).
   Beside the room the wide picture shows the rooms next to it. The game's own routines lay them out, on a copy of the machine that is thrown away
   afterwards (LayOutRoom writes patterns to $6530 column by column, another one palettes to $530), and the result is kept until something changes there.

   In the overworld everything is shown up to the edge of the world; what is hidden there stays hidden, since a room is laid out with what is known of it.
   In a dungeon only rooms Link has been in are shown (bit 5 of the room's flags), of the same dungeon (rooms joined by anything but plain walls, whether
   there is a door or not, so nothing gives away a secret), and no dark ones. Caves, cellars, menus and the title aren't laid out like the room and stay as they are.
   Video memory: the room lies in the first nametable, rows 8-29. While the screen slides down or up the two rooms are rows 8-51; sideways they lie side by side. */
#define ZL_ROOMS 12
static struct {
    int found, lay, attr; /* places in the cartridge */
    struct { int key, used; u8 t[22 * 32], at[48]; } room[ZL_ROOMS]; int clock, want[2], lost[2]; /* lost: couldn't be laid out */
    int ready, side, bad, open, a, b, level; /* side: 1 or -1 while it slides sideways; a: the room in the first nametable, b: the other or -1; open: how far the sides are open */
    int hid, slid, last, mx, s, mode, sub, menu, v; /* as they were at the end of the last picture: $FD, $12, $13, $E1 (menu: 2 there, 1 just gone), and the vertical scroll under the status bar */ u8 same[128]; int same_of, same_level, laid, failed;
} zl;
static int zl_flags(int r) { int a = (nes.wram[0xBAF] | nes.wram[0xBB0] << 8) + r; return a < 0x800 ? nes.ram[a] : a >= 0x6000 && a < 0x8000 ? nes.wram[a - 0x6000] : 0; }
static int zl_key(int r) { return 1 + r + (zl.level << 8) + (zl_flags(r) << 16); }
static int zl_have(int r) { int k = zl_key(r); for (int i = 0; i < ZL_ROOMS; i++) if (zl.room[i].key == k) { zl.room[i].used = ++zl.clock; return i; } return -1; }
static int zl_got(int r) { int k = zl_have(r), b = -1, n = 0; if (k >= 0) return k; for (int i = 0; i < ZL_ROOMS; i++) if (zl.room[i].key && !((zl.room[i].key ^ zl_key(r)) & 0xFFFF) && zl.room[i].used > n) b = i, n = zl.room[i].used; return b; } /* or as it was a moment ago, till it has been laid out anew */
static int zl_next(int r, int d) { return r < 0 || (r & 15) + d < 0 || (r & 15) + d > 15 ? -1 : r + d; }
static int zl_door(int r, int d) { return nes.wram[(d < 2 ? 0x8FE : 0x87E) + r] >> (d & 1 ? 5 : 2) & 7; } /* d: right, left, down, up. 1 is a plain wall */
static void zl_dungeon(int from) { /* which rooms belong to this dungeon? */
    static const signed char dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1}; u8 todo[128]; int n = 0;
    if (zl.same_level == zl.level && zl.same[from]) return;
    memset(zl.same, 0, sizeof zl.same); zl.same_level = zl.level; zl.same[from] = 1; todo[n++] = (u8)from;
    while (n) { int r = todo[--n]; for (int d = 0; d < 4; d++) { int x = (r & 15) + dx[d], y = (r >> 4) + dy[d]; if (x < 0 || x > 15 || y < 0 || y > 7 || zl_door(r, d) == 1) continue; x += y * 16; if (!zl.same[x]) zl.same[x] = 1, todo[n++] = (u8)x; } }
}
static int zl_shown(int r) { return r >= 0 && (!zl.level || (zl.same[r] && (zl_flags(r) & 0x20) && !(nes.wram[0xA7E + r] & 0x80))); }
static int zl_tile(int k, int col, int row) { return zl.room[k].t[col * 22 + row]; }
static void zl_need(int r) { if (r >= 0 && zl_have(r) < 0) { if (zl.want[0] < 0) zl.want[0] = r; else if (zl.want[1] < 0 && zl.want[0] != r) zl.want[1] = r; } }
static int zl_check(void) {
    const u8 *z = nes.ram; int was = zl.ready, wide = nes.nt[0] != nes.nt[1], r = z[0xEB], dir = z[0x98], moves = z[0x12] == 7 && z[0x11], n = 0, bad = 0, ka, kb;
    zl.ready = 0; zl.want[0] = zl.want[1] = -1; if (!zl.found || r > 127 || z[0x10] > 9 || z[0x12] < 3 || z[0x12] > 17) { zl.open = zl.bad = 0; zl.last = -1; return 0; }
    if (zl.level != z[0x10] && z[0x12] != 16) zl.level = z[0x10], zl.last = -1; /* (16: going down stairs, still the old place) */
    if (zl.level) zl_dungeon(r);
    if (z[0x12] == 7 && !moves && zl.last >= 0) r = zl.last; /* $EB is the next room for a moment while that is laid out */
    zl.s = z[0xFD]; zl.mode = z[0x12]; zl.sub = z[0x13]; zl.menu = z[0xE1] ? 2 : zl.menu / 2; zl.side = 0; zl.a = r; zl.b = -1;
    if (moves) {
        int from = zl.last >= 0 ? zl.last : (dir == 1 ? r - 1 : dir == 2 ? r + 1 : dir == 4 ? r - 16 : r + 16) & 127;
        if (dir == 8 && !zl.sub) zl.a = from; else if (dir == 8) zl.b = from; else zl.a = from, zl.b = r;
        if (wide) zl.side = dir == 1 ? 1 : -1;
        if (!zl.slid) { int s = zl_next(from, dir == 1 ? 1 : -1); zl.hid = zl.level && dir < 3 && (s != r || !(zl_flags(r) & 0x20) || !zl_shown(r)); zl.slid = 1; }
    } else zl.last = r, zl.slid = zl.hid = 0;
    zl_need(zl.a); zl_need(zl.b); zl_need(zl_next(zl.a, 1)); zl_need(zl_next(zl.a, -1)); if (zl.b >= 0) { zl_need(zl_next(zl.b, 1)); zl_need(zl_next(zl.b, -1)); }
    if (z[0x12] == 7 && !moves && z[0xEC] < 128) { zl_need(z[0xEC]); zl_need(zl_next(z[0xEC], 1)); zl_need(zl_next(z[0xEC], -1)); }
    if (!was && zl.want[0] >= 0 && zl.lost[0] != zl_key(zl.want[0])) return 0;
    ka = zl_got(zl.a); kb = zl.b < 0 ? -1 : zl_got(zl.b); if (ka < 0) return 0;
    zl.v = 0;
    if (!z[0xE1]) { /* no menu: is it on the screen? */
        int s = z[0xFD] / 8, v = moves && !wide && zl.sub ? ((z[0x58] - 0x20) * 256 + z[0xE2]) / 32 : 8; if (v >= 64) v -= 34; /* $2800 follows $23C0 */
        zl.v = v * 8 - 64;
        for (int y = 2; y < 20; y++) for (int x = 2; x < 30; x++) {
            int col = zl.side && !s && z[0x13] > 3 ? x + 32 * zl.side : zl.side > 0 ? x + s : zl.side && s ? x + s - 32 : x, row = y + v, k = ka, q = 0, o;
            if (zl.side) { if (col < 0 || col > 31) k = kb, q = 1; } else if (row > 29) k = kb, q = 2, row -= 30; else row -= 8;
            if (row < 0 || row > 21 || k < 0) continue;
            o = (zl.side || !q ? row + 8 : row) * 32 + (col & 31); n++; bad += nes.vram[nes.nt[q] * 0x400 + o] != zl_tile(k, col & 31, row);
        }
        if (bad * 5 > n) { if (!was || ++zl.bad > 3) { zl.open = 0; return 0; } } else zl.bad = 0;
    }
    if (!was && !zl.open) zl.open = 1; else if (zl.open < wide_margin) zl.open += 4;
    zl.mx = wide ? 512 : 256; return zl.ready = 1;
}
static int zelda_ready(void) { return zl_check() || zl.want[0] >= 0; } /* (zelda_copy only runs if this says yes; without zl.ready nothing is shown) */
static int zelda_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (!zl.ready) return 0;
    if (mx != zl.mx || (zl.side && zl.sub == 6)) { *x = zl.side * 256; *y = 0; return !h && !v && (zl.side ? zl.sub > 3 : zl.mode == 7); } /* the nametables are rearranged for sliding sideways; in the end the new room is in the first one too, and back */
    *x = mx == 512 && zl.side < 0 && h ? h - 512 : h; *y = v; if (zl.side) return v == 0;
    return !h && (zl.menu || (zl.b < 0 ? !v : abs(v - zl.v) <= 40)); /* sliding up begins with a jump into the second nametable */
}
static int zelda_cell(int col, int row, Cell *c) {
    int x = col >> 5, r, k, side = 0; row = modulo(row, zl.side ? 30 : 60); c->tile = 0x24; c->pal = 0;
    if (row < 8 || row > 51) return 1;
    if (zl.side) { /* along the way: ..., before the old room, the old room, the new one, after it, ... */
        if (x == 0) r = zl.a; else if (x == zl.side) r = zl.b; else side = 1, r = x * zl.side < 0 ? zl_next(zl.a, x) : zl_next(zl.b, x - zl.side);
        row -= 8;
    } else { side = x; r = row < 30 ? zl.a : zl.b; row -= row < 30 ? 8 : 30; if (x) r = zl_next(r, x); else return 0; }
    if (r < 0 || (side && !zl_shown(r)) || (k = zl_got(r)) < 0) return 1;
    col &= 31; c->tile = (u8)zl_tile(k, col, row); c->pal = zl.room[k].at[(row >> 2) * 8 + (col >> 2)] >> ((row & 2) * 2 + (col & 2)) & 3; return 1;
}
static void zelda_line(u32 *out) { /* the sides open bit by bit after a cut, and on the side where the screen slides into a room that wasn't shown */
    int m = wide_margin, l = zl.open, r = zl.open, p; u32 back = colours()[nes.pal[0] & (nes.mask & 1 ? 0x30 : 0x3F)];
    if (!zl.ready && (p = nes.ram[0x12]) > 1 && p != 14 && p != 15) { fill(out - m, m, back); fill(out + 256, m, back); return; } /* caves, cellars, curtains: plain borders. Title and menus: as wide.c makes them */
    if (!zl.ready || !w_level || !src_on) return;
    if (zl.side && zl.hid) { p = zl.side > 0 ? zl.s : (256 - zl.s) & 255; if (!zl.s && zl.sub > 3) p = 256; if (zl.side > 0) { if (p < r) r = p; } else if (p < l) l = p; }
    if (l < m) fill(out - m, m - l, back);
    if (r < m) fill(out + 256 + r, m - r, back);
}
static int zelda_find(void) {
    static const short nmi[] = {0xA9,0, 0x20,-1,-1, 0x20,-1,-1, 0xE6,0x15, 0xA5,0x11, 0xD0}, lay[] = {0x20,-1,-1, 0xA5,0x10, 0xF0,-1, 0xA9,0xF6, 0x85,0x0A, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x4C},
        attr[] = {0xA8, 0xB9,0x7E,0x68, 0x29,3, 0xAA, 0xBD,-1,-1, 0xA2,0x2F, 0x9D,0x30,5};
    if (mapper_id != 1 || chr_size || prg_size != 0x20000) return 0;
    int n = wide_scan(nmi, LEN(nmi)), l = wide_scan(lay, LEN(lay)), a = wide_scan(attr, LEN(attr)), at; if (n < 0x1C000 || l < 0 || a < 0 || l >> 14 != a >> 14) return 0;
    zl.lay = l; zl.attr = a; at = W16(n + 6); if (at < 0x8000 || at >= 0xC000) return 0;
    gh_hook.ph = at & 0x3FFF; gh_hook.pc = (u16)at; zl.found = 1; zl.last = -1; return 2; /* the music, once a frame, whatever goes on; it is in bank 0 */
}
static int zelda_copy(int px) { /* no things here: they never leave the screen. This is where a missing room is laid out */
    int r = zl.want[px > 0], k = 0; u8 *z = nes.ram; if (!zl.found || r < 0 || zl_have(r) >= 0 || zl.lost[px > 0] == zl_key(r)) return 1;
    int key = zl_key(r); for (int i = 1; i < ZL_ROOMS; i++) if (zl.room[i].used < zl.room[k].used) k = i;
    zl.lost[px > 0] = key; z[0x10] = (u8)zl.level; z[0xEB] = (u8)r; z[0xEE] = 0; nes.page[0] = (zl.lay >> 14) * 2; nes.page[1] = nes.page[0] + 1;
    gh_call((u16)(0x8000 | (zl.lay & 0x3FFF))); if (gh_dead) { zl.failed++; return 0; }
    memcpy(zl.room[k].t, nes.wram + 0x530, sizeof zl.room[k].t);
    nes.a = (u8)r; gh_call((u16)(0x8000 | (zl.attr & 0x3FFF))); if (gh_dead) { zl.failed++; return 0; }
    memcpy(zl.room[k].at, z + 0x530, 48); zl.lost[px > 0] = 0; zl.room[k].key = key; zl.room[k].used = ++zl.clock; zl.laid++; return 1;
}
static void zelda_reset(void) { zl.ready = zl.open = zl.slid = zl.hid = 0; zl.last = zl.want[0] = zl.want[1] = -1; zl.same_level = -1; zl.lost[0] = zl.lost[1] = 0; }
static void zelda_report(FILE *f) {
    fprintf(f, "zelda: found %d ready %d level %d room %02X mode %d/%d/%d side %d rooms %d %d open %d hid %d bad %d laid %d failed %d want %d %d\n", zl.found, zl.ready, zl.level, nes.ram[0xEB], nes.ram[0x12], nes.ram[0x11], nes.ram[0x13], zl.side, zl.a, zl.b, zl.open, zl.hid, zl.bad, zl.laid, zl.failed, zl.want[0], zl.want[1]);
}
static const WideGame wide_zelda = {"zelda", zelda_find, zelda_ready, zelda_origin, zelda_cell, 0, zelda_copy, zelda_reset, zelda_report, zelda_line};
