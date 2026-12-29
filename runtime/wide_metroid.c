/* Widescreen plug-in for Metroid. Included by wide_games.c, which explains how.

   LEVEL. The world is a map of 32 by 32 rooms of one screen each; $7000 in cartridge RAM has the room's number for each place, $FF where there is
   nothing. $4F, $50: the place being shown, $49 the direction the picture scrolls (0 up, 1 down, 2 left, 3 right), $FD how far. A corridor goes on
   sideways until a room has a door on that side (or the map ends); a shaft goes on up and down. A room is a list of structures, made of rows of
   blocks of 2x2 patterns, then its enemies and doors; the tables are in the area's bank. The two rooms the game is using lie decoded at $6000 and
   $6400, just as they go to video memory (with holes shot into them). All others are decoded here in the same way. Every frame the rooms at
   $6000/$6400 are compared with what the map says and with the screen.

   What is behind a closed door isn't shown. While Samus goes through one, the picture opens from the old room to the new one bit by bit.

   THINGS. Those of the two rooms in use are drawn by running the game's routines on a copy with the picture scrolled a little further. The game
   leaves out whatever isn't wholly on the screen; that is added too. Rooms not in use yet are loaded on the copy once, to see what will be there.
   Enemies don't move while they are off the screen, unless a bit in $0405 says so: it is set for those beside the screen. */
#define MT_ROOMS 6
static struct {
    int found, up, calls[10], setup; /* places in the cartridge */
    int ready, kind, left, row, s, nt, bank, trans, a, b, slot[2], shut[2]; u8 now[2][0x400]; /* kind 1 corridor, 2 shaft; left: the map column at the left edge; a, b: columns that may be shown; slot: map column decoded at $6000 and $6400, or -1; trans: going through a door, 1 right, 2 left */
    struct { int bank, room, used; u8 t[0x400]; } room[MT_ROOMS]; int clock;
    struct { int key, side, n; Ghost g[40]; } ahead[2];
    int woke[6], looked, failed; u8 base[64][4];
} mtr;
static int mtr_b(int a) { return prg[mtr.bank * 0x4000 + (a & 0x3FFF)]; }
static int mtr_w(int a) { return mtr_b(a) | mtr_b(a + 1) << 8; }
static int mtr_map(int x, int y) { return x < 0 || x > 31 || y < 0 || y > 31 ? 0xFF : nes.wram[0x1000 + y * 32 + x]; }
static int mtr_objects(int room) { return mtr_w((nes.ram[0x3B] | nes.ram[0x3C] << 8) + room * 2) + 1; }
static int mtr_doors(int x, int y) { /* 1: a door on the right, 2: on the left */
    int a = mtr_objects(mtr_map(x, y)), d = 0, n = 0, at = mtr_w(0x9598);
    while (mtr_b(a) < 0xFD || mtr_b(a) == 0xFE) { a += mtr_b(a) == 0xFE ? 1 : 3; if (++n > 200) return 3; }
    if (mtr_b(a++) == 0xFD) while (mtr_b(a) != 0xFF && ++n < 200) { int t = mtr_b(a) & 15; if (t == 2) d |= mtr_b(a + 1) & 0x10 ? 2 : 1; a += t == 1 || t == 7 ? 3 : t == 2 || t == 4 ? 2 : 1; }
    for (n = 0; n < 64; n++) { /* a few doors are in the list of special things: rows of the map, places in the row, things there */
        int next = mtr_w(at + 1), k = 0; if (mtr_b(at) > y) break;
        if (mtr_b(at) == y) { for (at += 3; k < 32; k++) {
            if (mtr_b(at) == x) for (int i = at + 2, j = 0; j < 16 && (mtr_b(i) & 15); j++) { static const u8 len[16] = {0,3,3,1,2,2,1,1,1,2,1,1,1,1,1,1}; if ((mtr_b(i) & 15) == 9) d |= mtr_b(i + 1) & 0x10 ? 2 : 1; i += len[mtr_b(i) & 15]; }
            if (mtr_b(at) >= x || mtr_b(at + 1) == 0xFF) break; at += mtr_b(at + 1);
        } break; }
        if (next == 0xFFFF) break; at = next;
    }
    return d;
}
static const u8 *mtr_room(int room) { /* patterns and palettes as in a nametable */
    int k = 0; for (int i = 0; i < MT_ROOMS; i++) { if (mtr.room[i].used && mtr.room[i].bank == mtr.bank && mtr.room[i].room == room) { mtr.room[i].used = ++mtr.clock; return mtr.room[i].t; } if (mtr.room[i].used < mtr.room[k].used) k = i; }
    u8 *t = mtr.room[k].t; int a = mtr_objects(room), structs = nes.ram[0x3D] | nes.ram[0x3E] << 8, macros = nes.ram[0x3F] | nes.ram[0x40] << 8, pal = mtr_b(a - 1) & 3;
    mtr.room[k].bank = mtr.bank; mtr.room[k].room = room; mtr.room[k].used = ++mtr.clock;
    memset(t, 0xFF, 0x3C0); memset(t + 0x3C0, pal * 0x55, 0x40);
    for (int n = 0; n < 100 && mtr_b(a) < 0xFD; n++, a += 3) {
        int p = mtr_w(structs + mtr_b(a + 1) * 2), own = mtr_b(a + 2), line = (mtr_b(a) >> 4) * 64 + (mtr_b(a) & 15) * 2;
        for (int r = 0; r < 16 && mtr_b(p) != 0xFF; r++, line += 64) {
            int wide = mtr_b(p) & 15 ? mtr_b(p) & 15 : 16, o = line + (mtr_b(p) >> 4) * 2;
            for (int i = 0; i < wide && o < 0x3A0; i++) {
                int m = macros + (mtr_b(p + 1 + i) * 4 & 0xFF); t[o] = (u8)mtr_b(m); t[o + 1] = (u8)mtr_b(m + 1); t[o + 32] = (u8)mtr_b(m + 2); t[o + 33] = (u8)mtr_b(m + 3);
                if (own != mtr_b(mtr_objects(room) - 1)) { u8 *q = t + 0x3C0 + (o >> 7) * 8 + (o >> 2 & 7); int sh = (o >> 4 & 4) | (o & 2); *q = (u8)((*q & ~(3 << sh)) | (own & 3) << sh); }
                o += 2; if (!(o & 31)) break;
            }
            p += wide + 1;
        }
    }
    return t;
}
static int mtr_same(const u8 *a, const u8 *b) { int n = 0; for (int i = 0; i < 0x3C0; i++) n += a[i] != b[i]; return n < 0xC0; }
static int mtr_holds(int slot, int x) { return mtr_map(x, mtr.row) != 0xFF && mtr_same(nes.wram + slot * 0x400, mtr_room(mtr_map(x, mtr.row))); }
static int mtr_reach(int x, int step) { /* the last room of the corridor that way */
    while (!(mtr_doors(x, mtr.row) & (step > 0 ? 1 : 2)) && mtr_map(x + step, mtr.row) != 0xFF && !(mtr_doors(x + step, mtr.row) & (step > 0 ? 2 : 1))) x += step;
    return x;
}
static int metroid_ready(void) {
    const u8 *z = nes.ram, *w = nes.wram; int dir = z[0x49], bad = 0, n = 0, door = z[0x56] & 0x7F;
    mtr.ready = 0; if (!mtr.found || z[0x1D] || dir > 3 || z[0x23] < 1 || z[0x23] > 5 || z[0x4F] > 31 || z[0x50] > 31) return 0;
    if (z[0x31] && gh_ttl) gh_ttl = 3; /* paused: nothing is drawn anew */
    mtr.bank = z[0x23]; if (mtr_w(0x959A) != (z[0x3B] | z[0x3C] << 8) || mtr_w(0x959C) != (z[0x3D] | z[0x3E] << 8) || mtr_w(0x959E) != (z[0x3F] | z[0x40] << 8)) return 0;
    mtr.nt = z[0xFF] & 1; mtr.s = z[0xFD]; mtr.row = z[0x4F]; mtr.trans = 0;
    if (dir < 2) {
        if (mtr.s || nes.nt[0] != nes.nt[1] || nes.nt[0] == nes.nt[2] || z[0xFC] > 239) return 0;
        for (int r = z[0xFC] / 8 + 3, e = r + 24; r < e; r++) for (int i = 0; i < 32; i++) { int q = mtr.nt ^ (r > 29), o = r % 30 * 32 + i, v = nes.vram[nes.nt[q ? 3 : 0] * 0x400 + o]; n += v != 0xFF; bad += v != w[q * 0x400 + o]; }
        if (n < 20 || bad > 0x40) return 0;
        mtr.slot[0] = mtr.slot[1] = -1; mtr.kind = 2; memcpy(mtr.now, w, sizeof mtr.now); for (int i = 0; i < 2; i++) { int y = mtr.row - (dir == 1 && z[0xFC]) + i; mtr.shut[mtr.nt ^ i] = mtr_map(z[0x50], y) == 0xFF ? 0 : mtr_doors(z[0x50], y); } return mtr.ready = 1;
    }
    if (nes.nt[0] == nes.nt[1]) return 0;
    mtr.left = z[0x50] - (dir == 3 && mtr.s); if (mtr_map(mtr.left, mtr.row) == 0xFF || (mtr.s && mtr_map(mtr.left + 1, mtr.row) == 0xFF)) return 0;
    if (!mtr_holds(mtr.nt, mtr.left)) return 0;
    mtr.slot[mtr.nt] = mtr.left;
    { int o = mtr.nt ^ 1, r = mtr.left + 1; if (mtr.s) { if (!mtr_holds(o, r)) return 0; } else { r = mtr.left + (dir == 3 ? -1 : 1); if (mtr.slot[o] == mtr.left - 1 || mtr.slot[o] == mtr.left + 1) r = mtr.slot[o]; if (!mtr_holds(o, r)) r = -1; } mtr.slot[o] = r; }
    for (int c = (mtr.s + 7) / 8 + 3, e = c + 26; c < e; c++) for (int r = 2; r < 28; r++) { int q = mtr.nt ^ (c >> 5 & 1), o = r * 32 + (c & 31); bad += nes.vram[nes.nt[q] * 0x400 + o] != w[q * 0x400 + o]; n++; }
    if (bad * 6 > n) return 0;
    mtr.kind = 1; memcpy(mtr.now, w, sizeof mtr.now); /* (a room may be replaced while the picture is still being drawn) */
    if (mtr.s && (door == 1 || door == 2)) {
        int from = door == 1 ? mtr.left : mtr.left + 1, to = door == 1 ? mtr.left + 1 : mtr.left, d = door == 1 ? 1 : -1, a = z[0x57] > 2 ? from : mtr_reach(from, -d), b = !(z[0x58] & 0x20) && z[0x57] < 3 ? to : mtr_reach(to, d);
        mtr.trans = door; mtr.a = d > 0 ? a : b; mtr.b = d > 0 ? b : a;
    } else { mtr.a = mtr_reach(mtr.left, -1); mtr.b = mtr_reach(mtr.left + (mtr.s > 0), 1); }
    return mtr.ready = 1;
}
static int metroid_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (!mtr.ready) return 0;
    if (mtr.kind == 2) { *x = h; *y = v; return mx == 256 && my == 480; }
    if (mx != 512) return 0;
    int dx = arounds(h - (mtr.nt * 256 + mtr.s), 512); *x = mtr.left * 256 + mtr.s + dx; *y = my == 480 ? v % 240 : v; return dx >= -16 && dx <= 16 && *y < 8;
}
/* Solid rock goes on beyond the end of a corridor or the side of a shaft, also behind a door. t: the room at the end, k: how many columns beyond it.
   The blocks at the end are repeated: as many as there are side by side of those that the room's edge is made of. */
static int mtr_block(const u8 *t, int o) { return t[o] == 0xFF && t[o + 1] == 0xFF && t[o + 32] == 0xFF && t[o + 33] == 0xFF ? -1 : t[o] | t[o + 1] << 8 | t[o + 32] << 16; }
static void mtr_wall(const u8 *t, int door, int k, int row, int right, Cell *c) {
    static struct { const u8 *t; int row, right, door, frame, n; } was; int o, n = 0;
    if (door && row >= 10 && row < 16) row = 8 + (row & 1);
    o = (row >> 1) * 64 + (right ? 30 : 0); c->tile = 0xFF; c->pal = 0;
    if (was.t == t && was.row == row >> 1 && was.right == right && was.frame == w_frame) n = was.n;
    else {
        for (int e = right ? 30 : 0, d = right ? -2 : 2; n < 4; n++) { int b = mtr_block(t, o + n * d), r = 0; if (b < 0) break; while (r < 15 && mtr_block(t, r * 64 + e) != b) r++; if (r == 15) break; }
        was.t = t; was.row = row >> 1; was.right = right; was.frame = w_frame; was.n = n;
    }
    if (!n) return;
    k %= n * 2; k = right ? 32 - n * 2 + k : n * 2 - 1 - k; c->tile = t[row * 32 + k]; c->pal = t[0x3C0 + (row >> 2) * 8 + (k >> 2)] >> ((row & 2) * 2 + (k & 2)) & 3;
}
static void mtr_beyond(int x, int col, int row, Cell *c) { /* col: from the left end of the map */
    int right = col >= x * 32 + 32; mtr_wall(mtr_room(mtr_map(x, mtr.row)), mtr_doors(x, mtr.row) & (right ? 1 : 2), right ? col - x * 32 - 32 : x * 32 - 1 - col, row, right, c);
}
static int metroid_cell(int col, int row, Cell *c) {
    int x = col >> 5, o; const u8 *t;
    if (mtr.kind == 2) {
        int q; row = modulo(row, 60); q = row > 29; if (col >= 0 && col < 32) return 0;
        mtr_wall(mtr.now[q], mtr.shut[q] & (col < 0 ? 2 : 1), col < 0 ? -1 - col : col - 32, row % 30, col > 0, c); return 1;
    }
    if (row < 0 || row > 29) return 0;
    if (x < mtr.a || x > mtr.b) { mtr_beyond(x < mtr.a ? mtr.a : mtr.b, col, row, c); return 1; }
    col &= 31; o = row * 32 + col; t = mtr_room(mtr_map(x, mtr.row));
    for (int k = 0; k < 2; k++) if (mtr.slot[k] == x) { const u8 *w = mtr.now[k]; if (!(row >= 10 && row < 16 && (col == 2 || col == 29))) t = w; } /* (there the game notes whether a door is open) */
    c->tile = t[o]; c->pal = t[0x3C0 + (row >> 2) * 8 + (col >> 2)] >> ((row & 2) * 2 + (col & 2)) & 3; return 1;
}
static void mtr_open(int *l, int *r) { /* the part of the wide picture that shows more than rock */
    int m = wide_margin, p = mtr.trans == 1 ? mtr.s : 256 - mtr.s; *l = -m; *r = 256 + m; if (!mtr.trans || p >= m) return;
    if (mtr.trans == 1) *l = p - m, *r = 256 + p; else *l = -p, *r = 256 + m - p;
}
static void metroid_line(u32 *out) { /* the picture opens to the new side as far as it has moved, and closes on the old one; outside that is rock */
    int l, r, m = wide_margin, grey = nes.mask & 1 ? 0x30 : 0x3F, x0, y; const u32 *col = colours(); Cam *k;
    if (!mtr.ready || !mtr.trans || !w_level || !src_on || line_now[nes.line] == NOCAM) return;
    k = now + line_now[nes.line]; if (k->gen != src_gen) return;
    x0 = k->wx + src_off * 8; y = k->wy + nes.line + src_row * 8; mtr_open(&l, &r);
    for (int s = 0; s < 2; s++) for (int a = s ? r : -m, b = s ? 256 + m : l, c = (x0 + a) >> 3, x; (x = c * 8 - x0) < b; c++) {
        Cell e; Got g; mtr_beyond(s ? mtr.left : mtr.left + 1, c, y >> 3, &e); g.tile = e.tile; g.pal = e.pal; g.ext = 0; g.known = 1;
        draw_cell(out + x, x < a ? a - x : 0, x + 8 > b ? b - x : 8, &g, y & 7, col, grey);
    }
}

/* ---- things. Six enemies, 16 bytes apart: state $6AF4, half width $6AF6, name table $6AFB, y $0400, x $0401, flags $0405 */
static void mtr_draw(void) { /* the game's routines for enemies, doors, lifts, items; sprites from the start of the page on */
    nes.ram[0x5B] = 0; for (int i = 0; i < 256; i += 4) nes.ram[0x200 + i] = 0xF8;
    for (int i = 0; i < LEN(mtr.calls) && !gh_dead; i++) gh_call((u16)mtr.calls[i]);
}
static void mtr_again(void) { memcpy(&nes, &gh_save, sizeof nes); nes.next_event = gh_end; }
static void mtr_add(int x, const u8 *o, int effect) {
    int l, r; mtr_open(&l, &r); if (x < l - 7 || x >= r || (mtr.trans && (x < l || x > r - 8)) || gh_next.n >= 128) return;
    Ghost *g = gh_next.g + gh_next.n++; g->x = (short)x; g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = (u8)effect;
}
static int mtr_col(int at) { return at < 0 ? mtr.left - 1 : mtr.left + at / 256; } /* map column, at: pixels from the left end of the leftmost room */
static int mtr_there(int x) { return x >= mtr.a && x <= mtr.b && mtr.slot[mtr.nt ^ (x - mtr.left & 1)] == x; }
static void mtr_look(int side, int x) { /* what will be in room x, which the game hasn't loaded? */
    u8 *z = nes.ram; int key = 1 + x + mtr.row * 32 + mtr.bank * 1024, slot = mtr.nt ^ (x - mtr.left & 1); if (mtr.ahead[side].key == key) return;
    mtr.ahead[side].key = key; mtr.ahead[side].n = 0; mtr_again(); mtr.looked++;
    for (int i = 0; i < 6; i++) nes.wram[0xAF4 + i * 16] = 0;
    for (int i = 0; i < 4; i++) z[0x380 + i * 16] = z[0xB0 + i * 8] = 0;
    z[0x748] = z[0x750] = 0xFF; z[0x320] = z[0x360] = z[0x56] = 0;
    z[0x50] = (u8)x; z[0x49] = 3; z[0x5A] = (u8)mtr_map(x, mtr.row); z[0xFF] = (u8)((z[0xFF] & ~3) | (slot ? 0 : 3)); z[0xFD] = 1; gh_call((u16)mtr.setup);
    z[0xFF] ^= 3; z[0xFD] = 0; for (int i = 0; i < 4 && !gh_dead; i++) { z[0x2D]++; mtr_draw(); }
    if (gh_dead) { gh_dead = 0; mtr.failed++; return; }
    for (int i = 0; i < 256 && mtr.ahead[side].n < 40; i += 4) if (z[0x200 + i] < 0xEF) { Ghost *g = mtr.ahead[side].g + mtr.ahead[side].n++; g->x = z[0x203 + i]; g->y = z[0x200 + i]; g->tile = z[0x201 + i]; g->attr = z[0x202 + i]; }
}
static int metroid_copy(int px) {
    u8 *z = nes.ram; int side = px > 0, s = mtr.s + px, x = side ? mtr_col(mtr.s + 255 + wide_margin) : mtr_col(mtr.s - wide_margin);
    if (!mtr.ready || mtr.kind != 1 || z[0x1E] != 3) return 1;
    if (!side) { mtr_draw(); if (gh_dead) return 0; memcpy(mtr.base, z + 0x200, 256); mtr_again(); } /* what the game itself will show */
    z[0xFD] = (u8)s; if (s < 0 || s > 255) z[0xFF] ^= 3;
    mtr_draw(); if (gh_dead) return 0;
    for (int i = 0; i < 256; i += 4) {
        u8 *o = z + 0x200 + i; int at = o[3] + px, k = 0; if (o[0] >= 0xEF || !mtr_there(mtr_col(mtr.s + at + (px < 0 ? 7 : 0)))) continue;
        if (at >= 0 && at < 256) while (k < 64 && memcmp(mtr.base[k], o, 3) | (mtr.base[k][3] != at)) k++; else k = 64;
        if (k == 64) mtr_add(at, o, at >= 0 && at < 256 ? 2 : 0);
    }
    if (x >= mtr.a && x <= mtr.b && !mtr_there(x)) {
        mtr_look(side, x); for (int i = 0; i < mtr.ahead[side].n; i++) { Ghost *g = mtr.ahead[side].g + i; u8 o[4] = {g->y, g->tile, g->attr, 0}; mtr_add((x - mtr.left) * 256 - mtr.s + g->x, o, 2); }
    }
    return 1;
}
static void metroid_before(void) { /* enemies beside the screen may move. Not when a room is about to be loaded: with this bit they would stay for ever */
    u8 *z = nes.ram, *w = nes.wram + 0xAF4; for (int i = 0; i < 6; i++) if (mtr.woke[i]) z[0x405 + i * 16] &= ~2, mtr.woke[i] = 0;
    if (mtr.ready && mtr.kind == 1 && (z[0xFD] != mtr.s || (z[0xFF] & 1) != mtr.nt)) metroid_ready(); /* moving through a door */
    if (!mtr.ready || mtr.kind != 1 || mtr.trans || mtr.s < 4 || mtr.s > 251 || z[0x1E] != 3) return;
    for (int i = 0; i < 96; i += 16) {
        int x = ((w[i + 7] ^ mtr.nt) & 1) * 256 + z[0x401 + i] - mtr.s, r = w[i + 2]; if (!w[i] || w[i] > 6 || (z[0x405 + i] & 2)) continue;
        if (x > -wide_margin - r && x < 256 + wide_margin + r && (x < r || x + r > 255)) z[0x405 + i] |= 2, mtr.woke[i / 16] = 1;
    }
}
static int metroid_find(void) {
    static const short world[] = {0xA2,0, 0x86,0x5B, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA6,0x5B, 0xA9,0xF4},
        setup[] = {0xA5,0x5A, 0xC9,0xFF, 0xF0,-1, 0xC9,0xFE, 0xF0,-1, 0xC9,0xF0, 0xB0,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA5,0x5A, 0x0A, 0xA8, 0xB1,0x3B};
    static const u8 used[LEN(mtr.calls)] = {0, 3, 4, 5, 6, 7, 8, 9, 11, 17};
    if (mapper_id != 1 || chr_size || prg_size != 0x20000) return 0;
    int w = wide_scan(world, LEN(world)), s = wide_scan(setup, LEN(setup)); if (w < 0x1C000 || s < 0x1C000) return 0;
    for (int i = 0; i < LEN(mtr.calls); i++) mtr.calls[i] = W16(w + 5 + used[i] * 3);
    mtr.up = w; mtr.setup = 0xC000 + (s & 0x3FFF); gh_hook.ph = w; gh_hook.pc = (u16)(0xC000 + (w & 0x3FFF)); gh_hook.oam = 2; mtr.found = 1; return 2;
}
static void metroid_reset(void) { for (int i = 0; i < 6; i++) if (mtr.woke[i]) nes.ram[0x405 + i * 16] &= ~2, mtr.woke[i] = 0; mtr.ready = 0; mtr.slot[0] = mtr.slot[1] = -1; mtr.ahead[0].key = mtr.ahead[1].key = 0; }
static void metroid_report(FILE *f) {
    fprintf(f, "metroid: found %d ready %d kind %d left %d row %d s %d nt %d bank %d door %d shown %d-%d slots %d %d looked %d failed %d\n", mtr.found, mtr.ready, mtr.kind, mtr.left, mtr.row, mtr.s, mtr.nt, mtr.bank, mtr.trans, mtr.a, mtr.b, mtr.slot[0], mtr.slot[1], mtr.looked, mtr.failed);
}
static const WideGame wide_metroid = {"metroid", metroid_find, metroid_ready, metroid_origin, metroid_cell, metroid_before, metroid_copy, metroid_reset, metroid_report, metroid_line};
