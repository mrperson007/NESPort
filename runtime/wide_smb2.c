/* Widescreen plug-in for Super Mario Bros. 2 (USA) and what is built like it. Included by wide_games.c, which explains how.

   LEVEL. The decoded area lies at $6000 as 16x16 blocks: pages of 15 rows by 16 columns, side by side (horizontal areas, $EC = 1) or on top of
   each other (vertical ones, $EC = 0). A block's top two bits are its palette and choose one of four tables in the cartridge with its four
   tiles; the program's own drawing routine says where they are. Jars and subspace ($628 = 1, 2) are single pages at $0700, shown as page 10.
   Every frame the blocks on the screen are compared with video memory; unless nearly all agree nothing of this is used.

   Beyond the area: a horizontal area's rows go on as they are at its edge. A vertical area is one screen wide and really is round: who leaves
   on the right comes back on the left. So where a row is open the sides show what is round the corner, up to the first wall; walls go on
   as walls. Subspace is one screen of the level mirrored, so its sides are the level next to that screen, mirrored the same way.

   THINGS. Their positions have 16 bits, and what is outside the screen is not drawn. So the picture beside it is made by running the game's
   routine for things on a copy with the camera moved. They wake when their column is just outside the screen on the side Mario is moving to;
   that distance is a small table. They go to sleep 48 pixels outside, which is part of the code: here they are put back when that happens within the wide picture. */
#define SM_FAR (((wide_margin + 31) / 16) * 16)
#define SM_LIST 128
static struct {
    int found, quads[4], hard, look, flags, search, swaps; u16 main; u8 look0[4];   /* places in the cartridge */
    int ready, mode, x, y, pages, sub; u8 end[2][15][2];                             /* the level; mode 0 horizontal, 1 vertical, 2 jar, 3 subspace, 4 choosing a player */
    int age, last_x, n, pend_n; u8 raw[256], pend[SM_LIST], was[9]; struct { u8 on, type; short x, d; } put[9]; int back, woken;
} sm;
static int sm_solid(int b) { return b >= prg[sm.hard + (b >> 6)]; }
static int sm_x(void) { return (s8)nes.ram[0x4BE] * 256 + nes.ram[0x4C0]; }
static int sm_map(int col, int row) { return nes.wram[row / 15 * 0xF0 + (sm.mode ? 0 : col / 16 * 0xF0) + row % 15 * 16 + col % 16]; } /* the area proper */
static int sm_tile(int b, int q) { return prg[sm.quads[b >> 6] + (b & 63) * 4 + q]; } /* q: top left, top right, bottom left, bottom right */

static int sm_run(const u8 *near, int n, int odd) { /* how a row goes on beyond its edge; near[] are its blocks counted inwards */
    int a = near[0], best = 0, b = a;
    if (sm_solid(a)) {
        if (near[1] != a && near[1] == near[2] && near[1] == near[3] && near[1] == near[4] && near[1] == near[5] && sm_solid(near[1])) return near[1]; /* the ground ends in a corner piece */
        if (near[1] != a && near[2] == a && near[3] == near[1] && sm_solid(near[1]) && !odd) return near[1];  /* two alternating blocks */
        return a;
    }
    if (near[1] == a) return a;
    while (n > 1 && sm_solid(near[n - 1])) n--;
    for (int i = 0; i < n && !sm_solid(near[i]); i++) { int k = 0; for (int j = 0; j < n && !sm_solid(near[j]); j++) k += near[j] == near[i]; if (k > best) best = k, b = near[i]; }
    return b;
}
static void sm_find_ends(void) {
    int w = sm.mode == 2 ? 16 : (sm.pages + 1) * 16;
    for (int e = 0; e < 2; e++) for (int r = 0; r < 15; r++) {
        u8 near[16]; for (int i = 0; i < 16; i++) { int c = e ? w - 1 - i : i; near[i] = (u8)(sm.mode == 2 ? nes.ram[0x700 + r * 16 + c] : sm_map(c, r)); }
        sm.end[e][r][0] = (u8)sm_run(near, 16, 0); sm.end[e][r][1] = (u8)sm_run(near, 16, 1);
    }
}
static int sm_round(int row, int e, int k) { /* vertical area, k columns beyond the left (e = 0) or right edge */
    u8 b[16]; int in = 0, out = 1; for (int i = 0; i < 16; i++) b[i] = (u8)sm_map(e ? 15 - i : i, row);
    if (sm_solid(b[0])) return sm_run(b, 16, k - 1 & 1);
    while (in < 16 && !sm_solid(b[in])) in++;
    while (out < 16 && !sm_solid(b[16 - out])) out++;
    if (in + out < 8) return b[0];                              /* sky outside a tower */
    return k >= out && out < 16 ? b[16 - out] : b[16 - k];
}
static int sm_open(int x, int y) { /* vertical area: does the picture beside the screen show what is round the corner there? If not, things from there aren't shown either */
    int row = (y + sm.y) >> 4, e = x > 128, k = e ? (x - 256) / 16 + 1 : (15 - x) / 16, out = 0, in = 0; if (row < 0 || row >= (sm.pages + 1) * 15) return 1;
    while (in < 16 && !sm_solid(sm_map(e ? 15 - in : in, row))) in++;
    while (out < 16 && !sm_solid(sm_map(e ? out : 15 - out, row))) out++;
    return in && in + out >= 7 && k <= out;
}
static int sm_swap(int b) { for (int i = sm.swaps - 1; i >= 0; i--) if (prg[sm.search + i] == b) return prg[sm.search + sm.swaps + i]; return b; } /* what a block becomes in subspace */
static int sm_block(int c, int r) { /* c may be up to 6 columns outside; -1: not known */
    int w = sm.mode ? 16 : (sm.pages + 1) * 16;
    if (sm.mode == 1) return c < 0 ? sm_round(r, 0, -c) : c > 15 ? sm_round(r, 1, c - 15) : sm_map(c, r);
    if (sm.mode == 3 && (c < 0 || c > 15)) {
        int s = sm.sub + 15 - c, e = s < 0 ? 0 : 1; w = (sm.pages + 1) * 16;
        return sm_swap(s < 0 || s >= w ? sm.end[e][r][(e ? s - w : -1 - s) & 1] : nes.wram[s / 16 * 0xF0 + r * 16 + s % 16]);
    }
    if (c < 0 || c >= w) return sm.end[c >= 0][r][(c < 0 ? -1 - c : c - w) & 1];
    return sm.mode ? nes.ram[0x700 + r * 16 + c] : sm_map(c, r);
}
/* The screen for choosing a player has a frame of 16x16 blocks in two colours, like a chessboard; the sides go on with it. */
static int sm_at(int c, int r) { const u8 *v = nes.vram + nes.nt[0] * 0x400; return v[r * 32 + c] | (v[0x3C0 + r / 4 * 8 + c / 4] >> ((r & 2) * 2 + (c & 2)) & 3) << 8; }
static int sm_frame(void) {
    if (sm_at(0, 0) == sm_at(0, 2) || sm_at(0, 0) == sm_at(1, 0)) return 0;
    for (int i = 0; i < 32; i++) for (int k = 0; k < 2; k++) {
        if (sm_at(i, k) != sm_at(i & 1, (i & 2) + k) || sm_at(i, 28 + k) != sm_at(i & 1, (i & 2) + k)) return 0;
        if (i < 30 && (sm_at(k, i) != sm_at(k, i & 3) || sm_at(30 + k, i) != sm_at(k, (i & 3) ^ 2))) return 0;
    }
    return 1;
}
static int smb2_ready(void) {
    const u8 *z = nes.ram; int n = 0, bad = 0, most = 0, was = sm.ready, x, y, sub = z[0x628]; u8 count[256];
    sm.ready = 0; if (sm.found && sm_frame()) { sm.mode = 4; return sm.ready = 1; }
    if (!sm.found || z[0xEC] > 1 || z[0x53F] > 9 || sub > 2) return 0;
    x = sm_x(); y = z[0xCA] << 8 | z[0xCB]; sm.pages = z[0x53F]; sm.mode = sub ? sub + 1 : !z[0xEC];
    if (nes.nt[0] == nes.nt[1] ? sm.mode != 1 || nes.nt[0] == nes.nt[2] : sm.mode == 1 || nes.nt[0] != nes.nt[2]) return 0;
    if (sm.mode == 1) x = 0, y &= 0xFFF; else y = 0;
    if (sub) { if (x != 0xA00) return 0; x = 0; sm.sub = ((z[0x514] << 8 | z[0x50A]) + 8) >> 4; }
    if (x < 0 || x > sm.pages * 256 || y > sm.pages * 240 + 16) return 0;
    memset(count, 0, sizeof count);
    for (int r = (y + 23) / 16; r < (y + 216) / 16 && r < (sm.pages + 1) * 15; r++) for (int c = (x + 15) / 16; c < (x + 256) / 16; c++) {
        int page = sm.mode == 1 ? r / 15 : c / 16, rr = r % 15, cc = c % 16, b = sm_block(c, r), a = rr * 64 + cc * 2;
        const u8 *v = nes.vram + nes.nt[page & 1 ? 0 : 3] * 0x400;
        bad += v[a] != sm_tile(b, 0) || v[a + 1] != sm_tile(b, 1) || v[a + 32] != sm_tile(b, 2) || v[a + 33] != sm_tile(b, 3) || (v[0x3C0 + rr / 2 * 8 + cc / 2] >> ((rr & 1) * 4 + (cc & 1) * 2) & 3) != b >> 6;
        n++; if (++count[b] > most) most = count[b];
    }
    if (n < 100 || bad * (was ? 5 : 20) > n || (!was && n - most < 1)) return 0; /* once sure, an effect across part of the screen doesn't matter */
    sm.x = x; sm.y = y; if (sm.mode != 1) { int m = sm.mode; if (m == 3) sm.mode = 0; sm_find_ends(); sm.mode = m; }
    return sm.ready = 1;
}
static int smb2_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (sm.ready && sm.mode == 4) { *x = *y = 0; return !h && !v; }
    if (!sm.ready || (mx == 256) != (sm.mode == 1)) return 0;
    int dx = mx == 512 ? (h + 256 - sm.x) & 511 : h & 255, dy = my == 480 ? modulo(v + 240 - sm.y, 480) : v; if (dx > 255 || (mx == 256 && dx > 127)) dx -= mx; if (dy > my / 2) dy -= my;
    *x = sm.x + dx; *y = my == 480 ? sm.y + dy : dy; return dx >= -16 && dx <= 16 && dy >= -16 && dy <= 16;
}
static int smb2_cell(int col, int row, Cell *c) {
    if (sm.ready && sm.mode == 4) { int t = sm_at(col & 1, (row & 3) ^ (col & 2)); c->tile = (u8)t; c->pal = (u8)(t >> 8); return row >= 0 && row < 30; }
    int b, w = sm.mode ? 16 : (sm.pages + 1) * 16, k = col < 0 ? -(-col + 1) / 2 : col / 2; if (!sm.ready || k < -7 || k > w + 6) return 0;
    if (sm.mode != 1) row = modulo(row, 30); else if (row < 0 || row >= (sm.pages + 1) * 30) return 0; /* (an earthquake shakes the picture up and down) */
    b = sm_block(k, row / 2); c->tile = (u8)sm_tile(b, (row & 1) * 2 + (col & 1)); c->pal = (u8)(b >> 6); return 1;
}

/* ---- things. State $51, x $15:$29, y $1F:$33, kind $90, being carried $A8, place in the list $441; nine of them, the area's own only in the first five.
   The list, copied to $7B00: per page of the area its length, then kind (bit 7: awake) and column * 16 + row. */
static int sm_place(int i) { return (s8)nes.ram[0x15 + i] * 256 + nes.ram[0x29 + i] - sm_x(); }
static int sm_keeps(int t) { return t == 0x17 || t == 0x41 || t == 0x43 || t == 0x2D; } /* never put to sleep by distance */
static int smb2_fixed(int w) { return prg_size - 0x4000 + (w & 0x3FFF); }
static int smb2_find(void) {
    static const short main[] = {0xA9,1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA2,3, 0xB5,0x82, 0xF0,2, 0xD6,0x82},
        look[] = {0xA4,0x6E, 0xAD,0xC0,4, 0x18, 0x79,-1,-1, 0x29,0xF0, 0x85,5, 0xAD,0xBE,4, 0x79,-1,-1, 0x85,6, 0xC9,0x0A},
        sleep[] = {0xB5,0x29, 0xC5,3, 0xB4,0x15, 0xC8, 0x98, 0xE5,2, 0x30,-1, 0xB4,0x90, 0xB9,-1,-1, 0x29,8, 0xD0,-1, 0xB5,0xA8, 0xD0,-1, 0xBC,0x41,4},
        draw[] = {0xB9,-1,-1, 0x85,0, 0xB9,-1,-1, 0x85,1, 0xA4,0xD7, 0xB1,0xE9, 0x0A, 0x0A, 0xA8, 0xA5,0xD5, 0xF0,1, 0xC8, 0xB1,0},
        hard[] = {1,0x43,0x80,0xC0, 0x12,0x60,0x91,0xCA, 0x18,0x69,0x98,0xD5},
        swap[] = {0x84,8, 0x86,7, 0xA2,-1, 0xDD,-1,-1, 0xF0,-1, 0xCA, 0x10,0xF8, 0xC9};
    if (mapper_id != 4 || prg_size < 0x20000) return 0;
    int m = wide_scan(main, LEN(main)), l = wide_scan(look, LEN(look)), s = wide_scan(sleep, LEN(sleep)), d = wide_scan(draw, LEN(draw)), h = wide_scan(hard, LEN(hard)), p = wide_scan(swap, LEN(swap));
    if (m < 0 || l < 0 || s < 0 || d < 0 || h < 0 || p < 0) return 0;
    for (int i = 0; i < 4; i++) sm.quads[i] = smb2_fixed(prg[smb2_fixed(W16(d + 1)) + i] | prg[smb2_fixed(W16(d + 6)) + i] << 8);
    sm.hard = h + 8; sm.flags = smb2_fixed(W16(s + 15)); sm.search = (p & ~0x3FFF) | (W16(p + 7) & 0x3FFF); sm.swaps = prg[p + 5] + 1;
    sm.look = (l & ~0x3FFF) | (W16(l + 7) + 1 & 0x3FFF); memcpy(sm.look0, prg + sm.look, 4); sm.main = (u16)W16(m + 6);
    if (sm.swaps > 32 || W16(l + 17) != W16(l + 7) + 2 || sm.look0[0] != 0x18 || sm.look0[1] != 0xE0 || sm.look0[2] != 1 || sm.look0[3] != 0xFF || sm.main < 0x8000 || sm.main >= 0xC000) return 0;
    gh_hook.ph = 0x4000 + (sm.main & 0x3FFF); gh_hook.pc = sm.main; gh_hook.oam = 2; sm.found = 1; return 2;
}
static void smb2_reset(void) { if (sm.found) memcpy(prg + sm.look, sm.look0, 4); sm.age = sm.n = 0; memset(sm.put, 0, sizeof sm.put); }
static int sm_read_list(short *at, u8 *col, int *pos) { /* -> number of things; pos: where each is in the list */
    const u8 *raw = nes.wram + 0x1B00; int o = 0, n = 0;
    for (int p = 0; p < 10 && raw[o] && o + raw[o] < 256; o += raw[o], p++) for (int i = 1; i + 1 < raw[o] && n < SM_LIST; i += 2) { pos[n] = o + i; at[n] = (short)(p * 256 + (raw[o + i + 1] & 0xF0)); col[n] = raw[o + i]; n++; }
    return n;
}
static void smb2_before(void) {
    u8 *z = nes.ram, *raw = nes.wram + 0x1B00, kind[SM_LIST]; short at[SM_LIST]; int pos[SM_LIST], x = sm_x(), far = SM_FAR, right = z[0x6E] == 1, n, use = -1, best = 1 << 20, room = 0, old, had = 0;
    if (!z[0x4AE] || z[0xEC] != 1 || z[0x628]) { smb2_reset(); return; } /* an area begins (its first things are placed without the table), a vertical area, a jar */
    memcpy(prg + sm.look, sm.look0, 4); n = sm_read_list(at, kind, pos);
    if (sm.age && (abs(x - sm.last_x) > 24 || n != sm.n)) sm.age = 0;
    if (!sm.age) memset(sm.put, 0, sizeof sm.put);
    /* 1. what the game has just put to sleep, though it was still within the wide picture, goes on */
    sm.back = 0;
    for (int i = 0; i < 9; i++) if (sm.put[i].on) {
        int t = z[0x90 + i], link = z[0x441 + i]; if (t != sm.put[i].type || abs(z[0x15 + i] * 256 + z[0x29 + i] - sm.put[i].x) > 8) continue;
        if (!z[0x51 + i]) { z[0x51 + i] = 1; sm.back++; }
        if (link < 0x80 && link != 0xFF) raw[link] |= 0x80;
    }
    /* and what begins its flight at the very edge of the old screen begins it further out: albatrosses beside the picture, diving beezos above it */
    for (int i = 0; i < 9; i++) {
        int t = z[0x90 + i], d = sm_place(i), away = d < 0 ? -wide_margin - 8 : wide_margin + 8, y = z[0x1F + i] << 8 | z[0x33 + i];
        if (sm.age && !sm.was[i] && z[0x51 + i] == 1 && ((d >= -24 && d <= 4) || (d >= 0xF0 && d <= 0x108))) {
            if (t == 0x0F) { d = x + d - (s8)z[0x3D + i] / 2; y -= ((s8)z[0x47 + i] + 2) / 2; z[0x1F + i] = (u8)(y >> 8); z[0x33 + i] = (u8)y; z[0x15 + i] = (u8)(d >> 8); z[0x29 + i] = (u8)d; }
            else if (t >= 0x0A && t <= 0x0C && (d < 0) == !(z[0x3D + i] & 0x80)) { d += x + away; z[0x15 + i] = (u8)(d >> 8); z[0x29 + i] = (u8)d; }
        }
        sm.was[i] = z[0x51 + i];
    }
    /* 2. which will it put to sleep this time? */
    room = 0; for (int i = 0; i < 5; i++) if (!z[0x51 + i]) room = 1;
    for (int i = 0; i < 9; i++) {
        int d = sm_place(i); sm.put[i].on = z[0x51 + i] == 1 && !sm_keeps(z[0x90 + i]) && ((d < -0x2E && d >= -0x30 - far) || (d >= 0x12E && d < 0x130 + far));
        sm.put[i].type = z[0x90 + i]; sm.put[i].x = (short)(z[0x15 + i] * 256 + z[0x29 + i]); sm.put[i].d = (short)d;
    }
    /* 3. what is asleep and comes within the wide picture is woken, one a frame. Only once per visit, or something beaten would be back at once. */
    old = (x + (right ? 0x118 : -0x20)) & ~15;
    for (int i = 0; i < n; i++) {
        int d = at[i] - x, was = at[i] - (sm.age ? sm.last_x : x), t = kind[i] & 0x7F, in = d > -0x30 - far && d <= 0x118 + far;
        if (kind[i] & 0x80) sm.pend[i] = 0; else if (!in) sm.pend[i] = 0;
        else if (!sm.age) sm.pend[i] = d < -0x30 || d > 0x140; else if (was <= -0x30 - far || was > 0x118 + far) sm.pend[i] = 1;
        if (at[i] == old && !(kind[i] & 0x80) && t >= 0x47 && t < 0x5C) had = 1; /* swarms begin and end where they always did */
        if (!sm.pend[i] || (t >= 0x47 && t < 0x5C)) continue;
        if (d >= -0x20 && d <= 0x108) { sm.pend[i] = 0; continue; }   /* too late: it would appear in full view */
        if (sm.age > 30 && (d > 0x80) != right) continue;             /* had to wait for a place, and is left behind now */
        { int side = d > 0 ? d - 0x100 : -d; if (side < best) best = side, use = i; }
    }
    sm.n = n; sm.last_x = x; if (sm.age < 1000) sm.age++;
    if (had) return;
    if (use >= 0 && !room) for (int i = 0; i < 5; i++) if (sm.put[i].on && (sm.put[i].d < 0) == right) sm.put[i].on = 0; /* all places taken: what is left behind goes at the usual distance */
    { int d = use < 0 ? 0x4000 : at[use] - x, k = right ? 0 : 1; if (use >= 0) sm.woken++; if (z[0x6E] != 1 && z[0x6E] != 2) return; prg[sm.look + k] = (u8)d; prg[sm.look + k + 2] = (u8)(d >> 8); }
}
static int smb2_copy(int px) {
    u8 *z = nes.ram, keep[0x47], *f = prg + sm.flags, look[4]; int x = sm_x() + px, up = !z[0xEC] && !z[0x628];
    if (!z[0x4AE] || z[0x627] || !sm.ready) return 0;
    if (up) for (int i = 0; i < 9; i++) if (!z[0x15 + i]) { if (px > 0 && z[0x29 + i] < 128) z[0x15 + i] = 1; if (px < 0 && z[0x29 + i] >= 128) z[0x15 + i] = 0xFF; } /* round the corner */
    z[0x4C0] = (u8)x; z[0x4BE] = (u8)(x >> 8); z[0x428] -= (u8)px; z[0x4B9] = 0; /* no swarm */
    memcpy(look, prg + sm.look, 4); prg[sm.look + 2] = prg[sm.look + 3] = 0x40; memcpy(keep, f, sizeof keep); for (int i = 0; i < 0x47; i++) f[i] |= 8; /* here nothing wakes or goes to sleep */
    gh_call(sm.main); memcpy(prg + sm.look, look, 4); memcpy(f, keep, sizeof keep); if (gh_dead) return 0;
    gh_take(px, 0);
    if (up) for (int i = 0; i < 256; i += 4) { /* so is Mario, who has been drawn already */
        const u8 *o = gh_save.ram + 0x200 + i; int at = o[3] + (px > 0 ? 256 : -256); if (o[0] >= 0xEF || (px > 0 ? at >= 256 + px : at < px - 8) || gh_next.n >= 128) continue;
        { Ghost *g = gh_next.g + gh_next.n++; g->x = (short)at; g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = 0; }
    }
    if (up) { int n = 0; for (int i = 0; i < gh_next.n; i++) { Ghost *g = gh_next.g + i; if (g->x < 0 == px > 0 || (g->x > -24 && g->x < 272 && sm_open(g->x + 4, g->y + 9))) gh_next.g[n++] = *g; /* what is just going round the corner, but no second Mario and no second enemies */ } gh_next.n = n; }
    return 1;
}
static void smb2_report(FILE *f) {
    int at[2] = {sm_x(), nes.ram[0xCA] << 8 | nes.ram[0xCB]};
    fprintf(f, "smb2: found %d ready %d mode %d pages %d x %d y %d level %d-%d age %d list %d back %d woken %d\n", sm.found, sm.ready, sm.mode, sm.pages, at[0], at[1], nes.ram[0x531], nes.ram[0x532], sm.age, sm.n, sm.back, sm.woken);
    for (int i = 0; i < 9; i++) fprintf(f, "%d:%02X at %d ", nes.ram[0x51 + i], nes.ram[0x90 + i], sm_place(i)); fprintf(f, "\n");
}
static const WideGame wide_smb2 = {"smb2", smb2_find, smb2_ready, smb2_origin, smb2_cell, smb2_before, smb2_copy, smb2_reset, smb2_report};
