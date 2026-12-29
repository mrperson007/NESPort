/* Widescreen for Yo! Noid and games on the same Capcom engine. Included by wide_games.c, which explains how.

   LEVEL  A room is a map of 32x32 pixel blocks in a 16K bank. A room that scrolls sideways is stored by columns of 7 blocks, one that scrolls
   up and down by rows of 8 (8 rows to a screen, the last one only half used). Each block is 4x4 tiles, row by row, and one attribute byte.
   In memory: $84 block at the top left of the screen, $86 attributes, $88 tiles, $8F their bank, $92:$62 and $93:$63 scroll, $90 last
   screen, $77 bit 7 up and down, $9E nametable. The game keeps 96 pixels on both sides of the screen up to date in video memory, so that is
   believed first (it has the opened doors and broken blocks); the map is for what was never drawn, and for making up what lies beyond
   the ends of a room, out of blocks that stand next to each other elsewhere in it. All of it only while the map
   agrees with the screen.

   THINGS  have a screen position of 8 bits and a state in which bit 6 says "beside the screen" and bit 7 "to the left", so the game knows and moves
   them out to 64 pixels, but it creates them 13 pixels from the edge and can't draw them. Creating is done here, at the wide edge, by the game's
   own routine; the game itself finds an empty list meanwhile. What it drops between 64 pixels and the wide edge is put back.
   For the sides everything is shifted on the copy of the machine and the game's drawing routine run. */
#define CP_FAR 116              /* things live this far from the screen: a little more than the widest margin */
#define CP_HOLE 0x7E00          /* an empty list for the game, in cartridge RAM that it doesn't have; the real list's address is kept behind it */
static struct {
    int found, table; u16 draw, make;  /* routines: draw all things, create what the list has here */
    int ready, tall, bank, map, attr, tiles, cx, cy, last, side, left, room; /* table: the pizza contest, whose cards slide to and fro; map: of the room's first block; side: video memory column of level column 0; left: first column really drawn */
    u8 ext[2][4][7]; int ext_for; /* columns of blocks beyond the first and the last one */
} cp;
static struct { u8 state, kind, b[2]; short col; } cp_was[16]; static struct { int on, room, cx, made, kept, full, waits; u8 in[256]; } ct;

static int cp_rd(int a) { a = a >= 0xC000 ? prg_size - 0x10000 + a : cp.bank * 0x4000 + (a & 0x3FFF); return a >= 0 && a < prg_size ? prg[a] : 0; }
static int cp_ptr(int z) { return nes.ram[z] | nes.ram[z + 1] << 8; }
static int cp_block(int c, int r) { return cp_rd(cp.map + (cp.tall ? r * 8 + c : c * 7 + r)); }
static void cp_look(int b, int col, int row, Cell *o) { /* tile col, row (0-3) of block b */
    o->tile = (u8)cp_rd(cp.tiles + b * 16 + row * 4 + col); o->pal = (u8)(cp_rd(cp.attr + b) >> ((row & 2) * 2 | (col & 2)) & 3);
}
static void cp_vram(int c, int r, Cell *o) { /* column 0-63, row 0-29 */
    const u8 *n = nes.vram + nes.nt[c >> 5 & 1] * 0x400; o->tile = n[r * 32 + (c & 31)]; o->pal = n[0x3C0 + (r >> 2) * 8 + (c >> 2 & 7)] >> ((r & 2) * 2 | (c & 2)) & 3;
}
static int cp_columns(void) { int n = (cp.last + 1) * 8, d = (cp.attr - cp.map) / 7; return d > 8 && d < n ? d : n; } /* the attributes follow the map: some rooms are said to be longer than it */

/* Beyond the ends: more columns are made up block by block, from blocks that stand beside, above and below each other like that somewhere in this
   room. Finds the cheapest such column next to the last one (a path through the seven rows), and again next to that. */
static void cp_find_ends(void) {
    static u8 beside[7][8192], below[7][8192], any[8192]; static short count[256], cost[7][256]; static u8 from[7][256]; u8 used[256], cur[7]; int n = cp_columns(), m = 0;
    #define CP_SET(t, a, b) t[((a) << 8 | (b)) >> 3] |= 1 << ((b) & 7)
    #define CP_HAS(t, a, b) (t[((a) << 8 | (b)) >> 3] >> ((b) & 7) & 1)
    memset(beside, 0, sizeof beside); memset(below, 0, sizeof below); memset(any, 0, sizeof any); memset(count, 0, sizeof count);
    for (int c = 0; c < n; c++) for (int r = 0; r < 7; r++) {
        int a = cp_block(c, r), b; if (!count[a]++) used[m++] = (u8)a;
        if (c + 1 < n) b = cp_block(c + 1, r), CP_SET(beside[r], a, b), CP_SET(any, a, b);
        if (r < 6) b = cp_block(c, r + 1), CP_SET(below[r], a, b);
    }
    for (int e = 0; e < 2; e++) {
        for (int r = 0; r < 7; r++) cur[r] = (u8)cp_block(e ? n - 1 : 0, r);
        for (int k = 0; k < 4; k++) {
            int best = 0;
            for (int r = 0; r < 7; r++) for (int i = 0; i < m; i++) {
                int b = used[i], x = e ? cur[r] : b, y = e ? b : cur[r], c = CP_HAS(beside[r], x, y) ? 0 : CP_HAS(any, x, y) ? 15 : x == y ? 25 : 60, low = 0;
                c += count[b] < 3 ? 12 : count[b] < 8 ? 5 : 0; /* signs, doors: things there are few of */
                if (r) { low = 1 << 14; for (int j = 0; j < m; j++) { int a = used[j], v = cost[r - 1][a] + (CP_HAS(below[r - 1], a, b) ? 0 : 40); if (v < low) low = v, from[r][b] = (u8)a; } }
                cost[r][b] = (short)(c + low);
            }
            for (int i = 0; i < m; i++) if (!i || cost[6][used[i]] < cost[6][best]) best = used[i];
            for (int r = 6; r >= 0; r--) { cp.ext[e][k][r] = cur[r] = (u8)best; best = r ? from[r][best] : 0; }
        }
    }
}

static int noid_ready(void) {
    const u8 *z = nes.ram; int was = cp.ready, oroom = cp.room, ocx = cp.cx, n = 0, bad = 0, kinds = 0; u8 met[32] = {0}; Cell a, b; cp.ready = cp.table = 0;
    if (!cp.found || nes.nt[0] == nes.nt[1] || nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] || !z[0x6E] || (z[0x8F] + 1) * 0x4000 > prg_size) return 0;
    if (z[0x70] == 10 && z[0x77] & 0x80) return cp.table = 1; /* one picture as wide as both nametables, all of it drawn */
    cp.bank = z[0x8F]; cp.tall = z[0x77] >> 7; cp.attr = cp_ptr(0x86); cp.tiles = cp_ptr(0x88); cp.last = z[cp.tall ? 0x91 : 0x90]; if (cp.tall && !cp.last) return 0; /* a picture, not a room */
    cp.cx = z[0x92] << 8 | z[0x62]; cp.cy = z[0x63]; if (cp.last > 31 || (!cp.tall && z[0x92] > cp.last) || cp.attr < 0x8000 || cp.tiles < 0x8000) return 0;
    cp.map = cp_ptr(0x84) - (cp.tall ? (z[0x93] * 8 + cp.cy / 32) * 8 : cp.cx / 32 * 7); cp.side = ((z[0x9E] & 1) * 32 + z[0x62] / 8) - (cp.tall ? 0 : cp.cx / 8);
    if (cp.map < 0x6000) return 0;
    for (int r = (cp.cy + 7) / 8; r < (cp.cy + 176) / 8; r++) for (int c = (cp.cx + 7) / 8; c < (cp.cx + 249) / 8; c++) {
        cp_look(cp.tall ? cp_block(c / 4, z[0x93] * 8 + r / 30 * 8 + r % 30 / 4) : cp_block(c / 4, r / 4), c & 3, (cp.tall ? r % 30 : r) & 3, &a); cp_vram(c + cp.side, r % 30, &b);
        n++; bad += a.tile != b.tile || a.pal != b.pal; if (!(met[a.tile >> 3] >> (a.tile & 7) & 1)) kinds++, met[a.tile >> 3] |= 1 << (a.tile & 7);
    }
    cp.room = cp.map * 8 + cp.bank;
    if (bad * 5 > n && !(was && cp.room == oroom && bad * 2 <= n)) return 0;
    if (!was && kinds < 6) return 0;
    if (!was) cp.left = cp.cx / 8;
    else if (cp.room != oroom || abs(cp.cx - ocx) > 16) { /* the next room may join on without a break */
        int d = (cp.cx - ocx) & 255; if (d > 127) d -= 256; if (d > 8 || d < -8) cp.left = cp.cx / 8; else cp.left += (cp.cx - ocx - d) / 8;
    }
    if (!cp.tall && cp.ext_for != cp.room * 32 + cp.last) { cp.ext_for = cp.room * 32 + cp.last; cp_find_ends(); }
    return cp.ready = 1;
}
static int noid_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (cp.table && mx == 512) { *x = h; *y = v; return 1; }
    if (!cp.ready || mx != 512 || my != 240) return 0;
    int d = (h - cp.side * 8 - cp.cx) & 511; if (d > 255) d -= 512;
    *x = cp.cx + d; *y = v; return d >= -16 && d <= 16;
}
static int noid_cell(int col, int row, Cell *c) {
    if (cp.table) { cp_vram(col & 63, row % 30, c); return 1; }
    if (!cp.ready || row < 0) return 0;
    if (cp.tall) { cp_vram((col < 0 ? col & 3 : col > 31 ? 28 | (col & 3) : col) + cp.side, row % 30, c); return 1; } /* nothing beside it: its walls go on */
    if (row > 27) return 0;
    int n = cp_columns() * 4, at = cp.cx >> 3;
    if (col < n && col >= cp.left && col >= at - 11 && col <= at + 43) { cp_vram(col + cp.side, row, c); return 1; }
    int k = col < 0 ? (-1 - col) / 4 : (col - n) / 4, in = col >= 0 && col < n; if (!in && k > 3) return 0;
    cp_look(in ? cp_block(col / 4, row / 4) : cp.ext[col >= n][k][row / 4], col & 3, row & 3, c); return 1;
}
/* Lines that don't scroll with the level. The water below the first stage is a strip of its own that repeats; the status bar has four rows at the
   end of the nametable, and as it is drawn a little too high, the top of the level comes round again under it. A TV hid that. */
static void noid_line(u32 *out) {
    int line = nes.line, m = wide_margin, k = line_now[line], y; if (!cp.ready || !RENDER || k == NOCAM) return;
    y = modulo(now[k].vy + line, 240);
    if (src_gen && now[k].gen == src_gen && (now[k].wx & 7)) { /* the camera stops a pixel too far at the end of a room; a TV hid the junk there */
        int x = 256 - (now[k].wx & 7), c = ((now[k].wx + 256) >> 3) + src_off; Cell a; Got g;
        if (c >= cp_columns() * 4 && noid_cell(c, y >> 3, &a)) { g.tile = a.tile; g.pal = a.pal; g.ext = 0; g.known = 1; draw_cell(out + x, 0, 256 - x, &g, y & 7, colours(), nes.mask & 1 ? 0x30 : 0x3F); if (spr_any && (nes.mask & 16)) draw_sprites(x, 256); }
    }
    if (line < 160) return;
    if (src_gen && now[k].gen == src_gen) { /* level; but the line in which the status bar is switched on is half of each */
        int h, v, mx, my; if (line > 200 && y < 208 && scroll_now(line, &h, &v, &mx, &my) && modulo(v + line, 240) >= 208) fill(out - m, 256 + 2 * m, colours()[nes.pal[0] & 0x3F]);
        return;
    }
    if (now[k].h & 255) return;
    if (y < 208 && line > 220) { fill(out - m, 256 + 2 * m, colours()[nes.pal[0] & 0x3F]); return; }
    if (y < 208 || now[k].h || !(nes.mask & 8)) return;
    for (int c = -(m + 7) / 8; c < 32 + (m + 7) / 8; c++) {
        Cell a; Got g; int x = c * 8, from = x < -m ? -m - x : 0, to = x + 8 > 256 + m ? 256 + m - x : 8; if (c == 0) { c = 31; continue; }
        cp_vram(c & 31, y / 8, &a); g.tile = a.tile; g.pal = a.pal; g.ext = 0; g.known = 1; draw_cell(out + x, from, to, &g, y & 7, colours(), nes.mask & 1 ? 0x30 : 0x3F);
    }
}

/* ---- things. Slot 0 is the player, 7-15 what the list creates. Tables of 16 from $0600: state, x, y, picture, ..., $0660 number in the list. */
static int noid_find(void) {
    static const short step[] = {0xA2,0x84, 0xA9,0x07, 0x20,-1,-1, 0xA5,0x84, 0x85,0x00, 0xA5,0x85, 0x85,0x01, 0xA2,0x00, 0xA9,0x4D, 0x20}, /* next column of blocks */
        frame[] = {0x20,-1,-1, 0x20,-1,-1, 0xA5,0x6E, 0xD0,0x03, 0x4C}, make[] = {0xA5,0x77, 0x29,0x10, 0xF0,0x01, 0x60, 0xA5,0x06, 0x29,0x03, 0xD0,0x03, 0x4C};
    if (mapper_id != 1 || wide_scan(step, LEN(step)) < 0) return 0;
    int f = wide_scan(frame, LEN(frame)), k = wide_scan(make, LEN(make)), c = -1, base = prg_size - 0x4000; cp.found = 1;
    if (f < base || k < base) return 1;
    { u16 a = (u16)(0xC000 + k - base); short wrap[] = {0x20,-1,-1, 0x20,a & 255,a >> 8, 0x4C}; c = wide_scan(wrap, LEN(wrap)); }
    if (c < base) return 1;
    cp.draw = W16(f + 4); cp.make = (u16)(0xC000 + c - base); if (cp.draw < 0xC000) return 1;
    gh_hook.ph = base + cp.draw - 0xC000; gh_hook.pc = cp.draw; return 2;
}
static int cp_hidden(void) { return cp_ptr(0x8A) == CP_HOLE && wram_read(CP_HOLE + 0x100) == 0xC9; }
static int cp_list(void) { return cp_hidden() ? wram_read(CP_HOLE + 0x101) | wram_read(CP_HOLE + 0x102) << 8 : cp_ptr(0x8A); }
static void cp_give_back(void) { if (cp_hidden()) { int l = cp_list(); nes.ram[0x8A] = (u8)l; nes.ram[0x8B] = (u8)(l >> 8); } ct.on = 0; memset(cp_was, 0, sizeof cp_was); }
static int cp_hide(void) {
    if (cp_hidden()) return 1; int l = cp_ptr(0x8A); if (l < 0x8000) return 0;
    for (int i = 0; i < 256; i++) wram_write((u16)(CP_HOLE + i), 0);
    wram_write(CP_HOLE + 0x100, 0xC9); wram_write(CP_HOLE + 0x101, (u8)l); wram_write(CP_HOLE + 0x102, (u8)(l >> 8));
    if (wram_read(CP_HOLE + 0x100) != 0xC9 || wram_read(CP_HOLE + 5)) return 0;
    nes.ram[0x8A] = CP_HOLE & 255; nes.ram[0x8B] = CP_HOLE >> 8; return 1;
}
static void noid_reset(void) { cp_give_back(); cp.ready = cp.table = 0; }
static int cp_make(int col, int fine, int x, int list) { /* the game's own routine creates it, on a copy, because it may be anywhere in its frame */
    static const u16 more[] = {0x352, 0x390, 0x420}; u8 got[19], z7b; int e = cp_rd(list + col), s, i; u8 *z = nes.ram;
    memcpy(&gh_save, &nes, sizeof nes); ghosting = 1; gh_dead = 0; gh_end = nes.next_event = nes.cyc + 60000;
    z[0x77] &= 0x6F; z[0x82] &= 0x3F; z[0x06] = x > 0 ? 0x41 : 0x42; z[0x97] = z[0x99] = (u8)col; z[0x08] = (u8)(fine * 8); z[0x62] = 0; z[0x8A] = (u8)list; z[0x8B] = (u8)(list >> 8);
    gh_call(cp.make);
    for (s = 7; s < 16; s++) if (!gh_save.ram[0x600 + s] && z[0x600 + s] && z[0x660 + s] == e) break;
    if (s < 16) { for (i = 0; i < 16; i++) got[i] = z[0x600 + i * 16 + s]; for (i = 0; i < 3; i++) got[16 + i] = z[more[i] + s]; } z7b = z[0x7B];
    int dead = gh_dead; memcpy(&nes, &gh_save, sizeof nes); ghosting = 0; if (dead || s == 16) return -1;
    got[0] = (u8)((got[0] & 0x3C) | (x < 0 ? 0xC1 : 0x41)); got[1] = (u8)x;
    for (i = 0; i < 16; i++) z[0x600 + i * 16 + s] = got[i]; for (i = 0; i < 3; i++) z[more[i] + s] = got[16 + i]; z[0x7B] = z7b; return s;
}
static void noid_before(void) {
    u8 *z = nes.ram; int list, i, s, arrive, reach = wide_margin + 24, waits = ct.full, objs = cp_ptr(z[0x706] ? 0x9C : 0x9A), now_x = z[0x92] << 8 | z[0x62];
    if (!cp.ready || (z[0x77] & 0x80) || z[0x92] > z[0x90] || z[0x90] > 31 || cp_ptr(0x84) - now_x / 32 * 7 != cp.map || !cp_hide()) { cp_give_back(); return; }
    list = cp_list(); arrive = !ct.on || ct.room != cp.room || abs(now_x - ct.cx) > 32; if (reach > CP_FAR) reach = CP_FAR;
    if (arrive) memset(ct.in, 0, sizeof ct.in), memset(cp_was, 0, sizeof cp_was);
    ct.on = 1; ct.room = cp.room; ct.cx = now_x;
    for (s = 7; s < 16; s++) if (cp_was[s].state && !z[0x600 + s]) { /* dropped for being too far away? */
        int x = z[0x610 + s] + (cp_was[s].state & 0x80 ? -256 : 256); if (x >= -reach && x < 256 + reach && (x < -56 || x >= 312) && !ct.waits) { z[0x600 + s] = cp_was[s].state; ct.kept++; if (cp_was[s].kind == 0xFF) z[0x7C] = cp_was[s].b[0], z[0x7E] = cp_was[s].b[1]; }
    }
    for (i = now_x / 32 - 5; i < now_x / 32 + 14; i++) {
        if (i < 0 || i > 255) continue;
        int e = i < cp_columns() ? cp_rd(list + i) : 0; if (!e) continue;
        int fine = cp_rd(objs + e * 2) & 3, x = i * 32 + fine * 8 + 13 - now_x, there = 0, room = 0;
        if (x < -reach || x >= 256 + reach) { ct.in[i] = 0; continue; }
        if (ct.in[i]) continue;
        if ((x >= 0 && x < 256) || (arrive && x < 270)) { ct.in[i] = 1; continue; }
        for (s = 7; s < 16; s++) if (!z[0x600 + s]) room = 1; else if (z[0x660 + s] == e) there = cp_was[s].col == i || !cp_was[s].col ? 1 : 2;
        if (there == 1) ct.in[i] = 1;
        if (there) continue;
        if (!room) { ct.full++; continue; } /* until there is; meanwhile nothing is kept longer than the game would */
        s = cp_make(i, fine, x, list); ct.in[i] = 1; ct.made++; if (s >= 0) cp_was[s].col = (short)i;
    }
    ct.waits = ct.full > waits;
    for (s = 7; s < 16; s++) { int v = z[0x600 + s]; cp_was[s].state = (u8)((v & 0x43) == 0x41 ? v : 0); cp_was[s].kind = z[0x640 + s]; cp_was[s].b[0] = z[0x7C]; cp_was[s].b[1] = z[0x7E]; if (!v) cp_was[s].col = 0; }
}
static int noid_copy(int px) {
    u8 *z = nes.ram; if (!cp.ready || (z[0x77] & 0x80)) return 0;
    z[0x600] = 0;
    for (int s = 1; s < 16; s++) {
        int v = z[0x600 + s], x = z[0x610 + s] + (v & 0x40 ? v & 0x80 ? -256 : 256 : 0) - px;
        if (!v || !(v & 0x43) || (v & 0x43) == 1 || (v & 0x43) == 2 || (v & 0x30) || x < 0 || x > 255) { z[0x600 + s] = 0; continue; }
        z[0x600 + s] = (u8)((v & 0x3C) | 3); z[0x610 + s] = (u8)x;
    }
    gh_call(cp.draw); if (gh_dead) return 0;
    z[gh_hook.oam * 256] = 0xF8; gh_take(px, 2); return 1; /* it leaves out all that cross the edge */
}
static void noid_report(FILE *f) {
    fprintf(f, "capcom map: found %d ready %d tall %d bank %d map %04X attributes %04X tiles %04X camera %d,%d last %d left %d; made %d kept %d waited %d\nends", cp.found, cp.ready, cp.tall, cp.bank, cp.map, cp.attr, cp.tiles, cp.cx, cp.cy, cp.last, cp.left, ct.made, ct.kept, ct.full);
    for (int e = 0; e < 2; e++) for (int k = 0; k < 4; k++) for (int r = 0; r < 7; r++) fprintf(f, r ? " %d" : " | %d", cp.ext[e][k][r]); fprintf(f, "\n");
}
static const WideGame wide_noid = {"noid", noid_find, noid_ready, noid_origin, noid_cell, noid_before, noid_copy, noid_reset, noid_report, noid_line};
