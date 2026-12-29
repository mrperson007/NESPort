/* Widescreen for Super Mario Bros. and games made from its program. Included by wide_games.c, which explains how.

   LEVEL  The level is a list of objects that the game turns into columns of 13 blocks (16x16) by a routine that can only go forward, some 100 pixels
   ahead of the camera. Video memory holds the last 32 columns, so what is beside the picture is taken from there. Missing is what the game never
   drew: the part before the place where Mario starts (the middle of a level, the exit of a pipe), and the odd column it is late with. For
   that the game's own routine is run through the whole level on a copy of the machine, once per level. Before its first column a level is
   nothing; there the same routine draws ground and scenery without objects, and walls go on. The copy's columns are only
   used after they have been compared with the screen.
   In the mazes of castles the game takes four screens off its position, and what follows is drawn from there: only the numbers change.

   THINGS  Five slots. The game wakes a thing 48 pixels from the screen, one after the other as they stand in its list, and removes it 72 pixels from it.
   These distances are part of the code. So waking happens here, by the game's own routine on a copy of the machine with the right edge
   of the screen moved, and the slots it filled are taken over. What the game removes at a distance is put back as it was and moved one
   step on such a copy. Everything within the game's own distances is left to the game. */
#define S1_COLS 512
#define S1_X ((s8)nes.ram[0x71A] * 256 + nes.ram[0x71C]) /* a maze can go back to before the start */
static struct {
    int found, parse, step, loop, more[3], n_more, solid, look, play, ending;  /* offsets in the cartridge = addresses - $8000 */
    int ready, x, left, edge, seen, known, n; u16 at;                  /* left, edge: columns that video memory holds; seen: how far it was a frame ago; known: the copy's columns are right */
    u8 map[S1_COLS][13], pre[8][13];
} s1;
static struct { int on, x, woken, kept, dropped; u8 ram[0x800]; } s1t;   /* the slots as they were before the game's turn */

static int s1_solid(int b) { return b >= prg[s1.solid + (b >> 6)]; }
static void s1_look(int b, int q, Cell *c) { int k = b >> 6, a = prg[s1.look + k] | prg[s1.look + 4 + k] << 8; c->tile = prg[(a + (b & 63) * 4 + q) & 0x7FFF]; c->pal = (u8)k; }
static void s1_vram(int col, int row, Cell *c) {
    const u8 *n = nes.vram + nes.nt[col >> 5 & 1] * 0x400; c->tile = n[row * 32 + (col & 31)]; c->pal = n[0x3C0 + (row >> 2) * 8 + (col >> 2 & 7)] >> ((row & 2) * 2 | (col & 2)) & 3;
}
static int s1_same(int c, const u8 *b) { /* how many of a column's 13 blocks video memory shows */
    int n = 0; for (int r = 0; r < 13; r++) { Cell a, o; int ok = 1; for (int q = 0; q < 4 && ok; q++) { s1_look(b[r], q, &a); s1_vram(c * 2 + (q >> 1), 4 + r * 2 + (q & 1), &o); ok = a.tile == o.tile && a.pal == o.pal; } n += ok; }
    return n;
}
static int s1_draw(int page, int objects, u8 (*out)[13], int n) { /* on the copy: columns from the start of this page on. Returns how many. */
    u8 *z = nes.ram; int head = z[0xE7] | z[0xE8] << 8, a, b, end = 0, c; if (head < 0x8002) return 0;
    a = prg[head - 0x8002]; b = prg[head - 0x8001];
    z[0x725] = (u8)page; z[0x726] = z[0x6A0] = z[0x728] = z[0x729] = z[0x72A] = z[0x72B] = z[0x72C] = z[0x745] = 0; z[0x730] = z[0x731] = z[0x732] = 0xFF;
    z[0x741] = (u8)((a & 7) < 4 ? a & 7 : 0); z[0x727] = b & 15; z[0x742] = b >> 4 & 3; z[0x733] = (u8)(b >> 6 == 3 ? 0 : b >> 6); z[0x743] = (u8)(b >> 6 == 3 ? 3 : 0);
    if (!objects) { z[0x140] = 0xFD; z[0xE7] = 0x40; z[0xE8] = 1; }
    for (c = 0; c < n; c++) {
        if (!(c & 7)) gh_dead = 0, gh_end = nes.next_event = nes.cyc + 150000;
        z[8] = 0; gh_call((u16)(0x8000 + s1.parse)); if (gh_dead) return c;
        memcpy(out[c], z + 0x6A1, 13); gh_call((u16)(0x8000 + s1.step)); if (gh_dead) return c;
        if (objects && mem_read((u16)(head + z[0x72C])) == 0xFD && ++end > 48) return c + 1;
    }
    return c;
}
static void s1_read(void) { /* the whole level */
    memcpy(&gh_save, &nes, sizeof nes); ghosting = 1; s1.known = 0; s1.at = (u16)(nes.ram[0xE7] | nes.ram[0xE8] << 8);
    s1.n = s1_draw(0, 1, s1.map, S1_COLS); memcpy(&nes, &gh_save, sizeof nes); u8 sky[16][13]; int m = s1_draw(2, 0, sky, 16);
    memcpy(&nes, &gh_save, sizeof nes); ghosting = 0; gh_dead = 0; if (s1.n < 32 || m < 16) { s1.n = 0; return; }
    for (int r = 0; r < 13; r++) { /* scenery repeats every three screens, so the third one belongs before the first */
        int a = s1.map[0][r], b = s1.map[1][r], bulk = 0; for (int i = 0; i < 13; i++) bulk += s1.map[0][i] == a;
        for (int k = 0; k < 8; k++) { int p = sky[15 - k][r]; s1.pre[k][r] = (u8)(s1_solid(a) ? (p == a || a == b || bulk > 3 ? a : p) : s1_solid(p) ? 0 : p); }
    }
}
static int smb1_ready(void) {
    const u8 *z = nes.ram; int was = s1.ready, x = S1_X, mode = z[0x770], col = (s8)z[0x725] * 16 + z[0x726], d = x - s1.x; s1.ready = 0;
    gh_hook.ph = mode == 2 ? s1.ending : s1.play; gh_hook.pc = (u16)(0x8000 + gh_hook.ph);
    if (nes.nt[0] == nes.nt[1] || nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] || mode > 2 || (mode < 2 && z[0x772] != 3) || z[0x726] > 15) return 0;
    if (z[0x71F] & 7) col = s1.edge > s1.seen ? s1.edge : s1.seen; /* a pair of columns is being made */
    if (was && d < -900) { if (d % 1024 > -900 && d % 1024 < -16) was = 0; else { int k = (d - 512) / 1024 * 64; s1.left += k; s1.edge += k; s1.seen += k; if (z[0x71F] & 7) col += k; } } /* the maze: back, but the picture stays */
    else if (d < -16 || d > 16) was = 0;
    if (was && s1.at != (z[0xE7] | z[0xE8] << 8)) was = 0;
    s1.x = x;
    if (!was) {
        s1_read(); s1.left = x >> 4; s1.edge = s1.seen = col; int n = 0, good = 0;
        for (int c = x < 0 ? 0 : x / 16; c < col - 2 && c < s1.n; c++) n += 13, good += s1_same(c, s1.map[c]);
        s1.known = n && good * 2 > n; if (s1.known) while (s1.left > 0 && s1.left > col - 31 && s1.left <= s1.n && s1_same(s1.left - 1, s1.map[s1.left - 1]) > 9) s1.left--; /* a loaded state */
    } else s1.edge = s1.seen < col ? s1.seen : col, s1.seen = col; /* it takes a frame to get to video memory */
    if (s1.left < s1.edge - 32) s1.left = s1.edge - 32;
    return s1.ready = 1;
}
static int smb1_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (!s1.ready || mx != 512 || my != 240) return 0;
    int d = around(h - s1.x, 512); *x = s1.x + d; *y = v; return !v && d >= -16 && d <= 16;
}
static int smb1_cell(int col, int row, Cell *c) {
    int b = col >> 1, r = (row - 4) >> 1; if (!s1.ready || row < 0 || row > 29) return 0;
    if (row < 4) { s1_vram(0, 0, c); return col < s1.x >> 3 || col > (s1.x >> 3) + 31; } /* the status bar */
    if (b >= s1.left && b < s1.edge) { s1_vram(col, row, c); return 1; }
    if (!s1.known || b < -8 || b >= s1.n) return 0;
    s1_look(b < 0 ? s1.pre[-1 - b][r] : s1.map[b][r], (col & 1) * 2 + (row & 1), c); return 1;
}

/* ---- things. Flag $0F, kind $16, state $1E, place $6E:$87, height $B6:$CF; the sixth slot is for mushrooms and flags. List at $E9, how far it has been
   read $739, screen $73A, $73B: that has been counted. An entry is two bytes: column and row, and kind; row 14 is three bytes about where pipes lead, row 15 sets the screen. */
static const u16 s1_slot[] = {0x0F, 0x16, 0x1E, 0x34, 0x3C, 0x46, 0x58, 0x6E, 0x87, 0xA0, 0xB6, 0xCF, 0x110, 0x117, 0x11E, 0x125, 0x12C, 0x388, 0x3A2, 0x3C5, 0x3D8, 0x401, 0x417, 0x434, 0x491, 0x49A, 0x78A, 0x796},
    s1_boss[] = {0x363, 0x364, 0x365, 0x366, 0x367, 0x368, 0x369, 0x36A, 0x483, 0x6CF, 0x790};
static void s1_put(const u8 *from, int i) { for (int k = 0; k < LEN(s1_slot); k++) nes.ram[s1_slot[k] + i] = from[s1_slot[k] + i]; for (int k = 0; k < 4; k++) nes.ram[0x4B0 + i * 4 + k] = from[0x4B0 + i * 4 + k]; }
static int s1_at(const u8 *z, int i) { return (s8)z[0x6E + i] * 256 + z[0x87 + i]; }
static void s1_edge(int a, int x) { nes.ram[a] = (u8)(x >> 8); nes.ram[a + 2] = (u8)x; }
static int s1_begin(void) { memcpy(&gh_save, &nes, sizeof nes); ghosting = 1; gh_dead = 0; gh_end = nes.next_event = nes.cyc + 60000; return S1_X; }
static int s1_end(u8 *res) { int ok = !gh_dead; memcpy(res, nes.ram, 0x800); memcpy(&nes, &gh_save, sizeof nes); ghosting = 0; gh_dead = 0; return ok; }
static void s1_turn(int i) { nes.x = nes.ram[8] = (u8)i; gh_call((u16)(0x8000 + s1.loop)); }
static int s1_next(int *kind) { /* the next thing in the list that may be woken early: its place, or -1 */
    const u8 *z = nes.ram; int l = z[0xE9] | z[0xEA] << 8, o = z[0x739], page = z[0x73A], counted = z[0x73B];
    for (int k = 0; k < 8; k++) {
        int a = mem_read((u16)(l + (u8)o)), b = mem_read((u16)(l + (u8)(o + 1))); if (a == 0xFF) return -1;
        if (b & 0x80 && !counted) page++, counted = 1;
        if ((a & 15) == 15 && !counted) { page = b & 63; counted = 1; o += 2; continue; }
        if ((a & 15) == 14) return -1;
        b &= 63; *kind = b; if (b > 0x11 && b < 0x37 && !(b >= 0x1B && b <= 0x1F) && !(b >= 0x24 && b <= 0x2D) && b != 0x35) return -1; /* swarms begin and end where they always did */
        return page * 256 + (a & 0xF0);
    }
    return -1;
}
static void smb1_before(void) {
    static u8 res[0x800]; u8 *z = nes.ram, *was = s1t.ram; int x = S1_X, far = wide_margin + 20, room = 0, kind = 0, at, i;
    if (!s1.ready || (z[0x770] != 2 && (z[0x770] != 1 || z[0x772] != 3))) { s1t.on = 0; return; }
    if (abs(x - s1t.x) > 32) s1t.on = 0; /* (in a maze the game removes them all) */
    s1t.x = x; int parsed = ((s8)z[0x725] * 16 + z[0x726]) * 16 - (z[0x71F] & 7 ? 16 : 0);
    if (s1t.on && z[0x0E] && z[0x0E] != 6) for (i = 0; i < 5; i++) {
        int p = s1_at(was, i) - x, k = was[0x16 + i], on, shot = k == 0x33 && !was[0x1E + i]; /* what leaves a cannon that isn't on the old screen is lost at once */
        if (!was[0x0F + i] || z[0x0F + i] || (p > (shot ? 0 : k == 5 || k == 0x0D ? -12 : -60) && p < (shot ? 240 : 316)) || p < -far || p > 256 + 160 || was[0xB6 + i] != 1 || k == 0x14) continue;
        for (int j = 0; j < 2; j++) { u8 *t = was + (j ? 0x796 : 0x78A) + i; if (*t && (!j || z[0x77F] == 0x14)) --*t; }
        if (was[0x0F + i] & 0x80) { s1_put(was, i); continue; } /* the other half of the one before */
        if (p + x + 24 < parsed) {
            s1_begin(); s1_put(was, i); s1_edge(0x71A, x - 160); s1_edge(0x71B, x + 255 + 200); s1_turn(i); on = s1_end(res);
            if (on && !res[0x0F + i]) continue; /* it is really gone */
            s1_put(on ? res : was, i);
        } else s1_put(was, i); /* no ground there yet: it waits */
        s1t.kept++;
    }
    for (i = 0; i < 5; i++) { /* what comes flying in from the edge of the old screen */
        int k = z[0x16 + i], p = s1_at(z, i) - x; if (!s1t.on || !z[0x0F + i] || was[0x0F + i] || p < 0x118 || p > 0x120) continue;
        if (k == 8 || k == 0x0A || k == 0x0B || k == 0x11 || k == 0x15) { p += x + wide_margin - 8; z[0x6E + i] = (u8)(p >> 8); z[0x87 + i] = (u8)p; }
    }
    for (i = 0; i < 5; i++) room += !z[0x0F + i];
    at = s1_next(&kind);
    if (at >= 0 && at >= x + 255 && (z[0x770] == 1 || (kind == 0x35 && !z[0x0F]))) { /* (once a castle is won only the first slot is used, for who waits there) */
        int many = kind >= 0x37, need = many ? 2 + ((kind - 0x37) & 1) : kind == 0x2D ? 2 : 1, near = at <= ((x + 255 + 0x30) & ~15);
        if (room < need && at - (many ? 0x30 : 0) <= x + 256 + wide_margin + 12) for (i = 0; i < 5; i++) if (z[0x0F + i] && s1_at(z, i) < x - 72) z[0x0F + i] = z[0x16 + i] = z[0x1E + i] = 0, s1t.dropped++, room++; /* all places taken: what is left behind makes room */
        if (!near && room >= need && at - (many ? 0x30 : 0) <= x + 256 + wide_margin + 12 && !z[0x6CD] && (z[0x71F] & 7) != 7) {
            for (i = 0; z[0x0F + i]; i++) ;
            s1_begin(); nes.ram[0x745] = nes.ram[0x6CB] = 0; s1_edge(0x71B, at - 0x30); s1_turn(i);
            if (s1_end(res) && res[0x739] != z[0x739]) {
                for (i = 0; i < 5; i++) if (!z[0x0F + i] && res[0x0F + i]) s1_put(res, i), s1t.woken++;
                z[0x739] = res[0x739]; z[0x73A] = res[0x73A]; z[0x73B] = res[0x73B]; z[0x3A0] = res[0x3A0]; z[0x6D3] = res[0x6D3]; z[0x6D1] = res[0x6D1];
                if (kind == 0x2D) for (i = 0; i < LEN(s1_boss); i++) z[s1_boss[i]] = res[s1_boss[i]];
            }
        }
    }
    memcpy(was, z, 0x800); s1t.on = 1;
}
static int smb1_copy(int px) {
    u8 *z = nes.ram; int x = S1_X + px, end = z[0x770] == 2; if (!s1.ready) return 0;
    s1_edge(0x71A, x); s1_edge(0x71B, x + 255); z[0x745] = 0;
    for (int i = 0; i < (end ? 1 : 6) && !gh_dead; i++) if (z[0x0F + i]) s1_turn(i);
    gh_take(px, 0); if (end) return !gh_dead;
    for (int k = 0; k < s1.n_more && !gh_dead; k++) for (int i = k ? 0 : 1; i >= 0 && !gh_dead; i--) { nes.x = z[8] = (u8)i; gh_call((u16)(0x8000 + s1.more[k])); }
    gh_take(px, 0); return !gh_dead;
}
static void smb1_reset(void) { s1.ready = 0; s1t.on = 0; }
static int smb1_find(void) {
    static const short parse[] = {0xAD,0x28,7, 0xF0,3, 0x20,-1,-1, 0xA2,0x0C, 0xA9,0, 0x9D,0xA1,6, 0xCA, 0x10,0xFA},
        step[] = {0xEE,0x26,7, 0xAD,0x26,7, 0x29,0x0F, 0xD0,6, 0x8D,0x26,7, 0xEE,0x25,7, 0xEE,0xA0,6},
        solid[] = {0xBD,0xA1,6, 0xD9,-1,-1, 0xB0,2, 0xA9,0}, look[] = {0xB9,-1,-1, 0x85,6, 0xB9,-1,-1, 0x85,7, 0xBD,0xA1,6, 0x0A, 0x0A, 0x85,2},
        loop[] = {0xB5,0x0F, 0x48, 0x0A, 0xB0,-1, 0x68, 0xF0,3, 0x4C}, wake[] = {0xAD,0x1D,7, 0x18, 0x69,0x30, 0x29,0xF0, 0x85,7, 0xAD,0x1B,7, 0x69,0},
        play[] = {0xAE,0x53,7, 0xBD,0xFC,6, 0x8D,0xFC,6, 0x20,-1,-1, 0xAD,0x72,7, 0xC9,3, 0xB0,1, 0x60, 0x20,-1,-1, 0xA2,0, 0x86,8, 0x20,-1,-1},
        more[] = {0xA2,1, 0x86,8, 0x20,-1,-1, 0xCA, 0x86,8, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1},
        ending[] = {0x20,-1,-1, 0xAD,0x72,7, 0xF0,7, 0xA2,0, 0x86,8, 0x20,-1,-1, 0x20};
    if (mapper_id || prg_size != 0x8000) return 0;
    int p = wide_scan(parse, LEN(parse)), s = wide_scan(step, LEN(step)), o = wide_scan(solid, LEN(solid)), l = wide_scan(look, LEN(look)), t = wide_scan(loop, LEN(loop)), g = wide_scan(play, LEN(play)), m = wide_scan(more, LEN(more)), e = wide_scan(ending, LEN(ending));
    if (p < 0 || s < 0 || o < 0 || l < 0 || t < 0 || g < 0 || m < 0 || e < 0 || wide_scan(wake, LEN(wake)) < 0 || W16(g + 28) != 0x8000 + t) return 0;
    s1.parse = p; s1.step = s; s1.loop = t; s1.solid = W16(o + 4) & 0x7FFF; s1.look = W16(l + 1) & 0x7FFF; if (W16(l + 6) != W16(l + 1) + 4) return 0;
    s1.more[0] = W16(m + 5) & 0x7FFF; s1.more[1] = W16(m + 14) & 0x7FFF; s1.more[2] = W16(m + 23) & 0x7FFF; s1.n_more = 3; /* broken blocks; hammers and coins; the flag */
    s1.play = g + 12; s1.ending = e + 3; s1.found = 1; gh_hook.ph = s1.play; gh_hook.pc = (u16)(0x8000 + s1.play); gh_hook.oam = 2; return 2;
}
static void smb1_report(FILE *f) {
    fprintf(f, "smb1: ready %d known %d x %d columns %d-%d of %d, level at %04X; woken %d kept %d dropped %d\n", s1.ready, s1.known, s1.x, s1.left, s1.edge, s1.n, s1.at, s1t.woken, s1t.kept, s1t.dropped);
    for (int i = 0; i < 6; i++) fprintf(f, "%02X:%02X at %d,%d ", nes.ram[0x0F + i], nes.ram[0x16 + i], s1_at(nes.ram, i) - S1_X, nes.ram[0xCF + i]); fprintf(f, "\n");
}
static const WideGame wide_smb1 = {"smb1", smb1_find, smb1_ready, smb1_origin, smb1_cell, smb1_before, smb1_copy, smb1_reset, smb1_report};
