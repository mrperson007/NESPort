/* Widescreen source for Contra. Included by wide_games.c, which explains how.

   Level: a stage is a row of screens of 8x7 blocks of 32x32 pixels. The camera only goes on, and the game writes 48 columns of tiles ahead of it into a ring of 64,
   so video memory always has 128 pixels to both sides of the screen; only what lies before the first and after the last screen has to be made up. The table of screens
   ($42) ends with the first one again, or where the screens themselves begin. The climb (stage 3) and the bases are one screen wide; their edge goes on.

   Things: 16 slots with 8-bit places on the screen, so nothing can exist beside it. Here such things are kept apart ("far" things): all bytes of a slot and a
   place that may be anywhere. Once a frame they are put into the slots of a copy of the machine with the camera moved over, and the game's own routines
   move and draw them there. A far thing begins as
     - the next one in the stage's list, as soon as its place comes into the wide picture (the game's own routine makes it, on a copy),
     - a thing the game has just dropped because it went off the screen,
     - a soldier the game has just made at the edge of the screen: it starts at the edge of the wide picture instead.
   When it gets to the screen it moves into a real slot, and the game lives with it from then on. The player's shots fly on in the same way and hit far things. */
#define CO_FAR 24
#define CO_PUSH 128    /* how far the camera is moved on the copy */
#define CO_ARRAYS 23
static const u16 co_at[CO_ARRAYS] = {0x33E, 0x30A, 0x324, 0x358, 0x4B8, 0x4C8, 0x4D8, 0x4E8, 0x4F8, 0x508, 0x518, 0x528, 0x538, 0x548, 0x558, 0x568, 0x578, 0x588, 0x598, 0x5A8, 0x5B8, 0x5C8, 0x5D8};
static const u16 co_shot_at[] = {0x3C8, 0x368, 0x378, 0x388, 0x3B8, 0x438, 0x448};
enum { CO_X, CO_SPR, CO_Y, CO_ATTR, CO_ROUT, CO_TYPE = 11 };
typedef struct { int used, x, fresh, key; u8 b[CO_ARRAYS]; } CoFar; /* key: its place in the list, or -1 */
typedef struct { int used, x, y, dx, dy; u8 b[LEN(co_shot_at)]; } CoShot;
static struct { int found, ready, x, screens, kind, first, stage; u16 table; } co; /* kind: 1 goes sideways, 2 climbs, 3 a base; first: column of the picture where nothing moves sideways */
static CoFar co_far[CO_FAR]; static CoShot co_shot[8];
static struct { int have, x, stage; u8 slot[CO_ARRAYS][16], shot[LEN(co_shot_at)][16], shot0[2][16]; } co_was; /* shot0: where the shots were one picture before that */
static struct { int x, n; } co_used[24]; static int co_used_n, co_made, co_in, co_moved, co_hits; static u16 co_draw, co_step, co_make, co_list; static NES co_keep;

static int co_u8(int bank, int a) { return prg[(bank * 0x4000 + (a & 0x3FFF)) % prg_size]; }
static int co_cam(void) { return nes.ram[0x64] << 8 | nes.ram[0x65]; }
static int co_playing(void) { return nes.ram[0x18] == 5 && nes.ram[0x2C] >= 4 && nes.ram[0x2C] <= 10 && nes.ram[0x2C] != 5 && nes.ram[0x2C] != 6 && nes.ram[0x2C] != 7; }

/* ---- level */
static int co_look(void) { /* does the screen show the blocks the game says it does? */
    int at = nes.ram[0x44] | nes.ram[0x45] << 8, c, r, n = 0, good = 0, x = co.x >> 3; if (at < 0x8000 || at >= 0xC000) return 0;
    for (r = 0; r < 28; r++) for (c = 1; c < 32; c++) {
        int w = x + c, q = w >> 5 & 1, s = nes.ram[0x600 + q * 0x40 + (r >> 2) * 8 + (w >> 2 & 7)], v = nes.vram[nes.nt[q] * 0x400 + r * 32 + (w & 31)]; n++; good += v == co_u8(3, at + s * 16 + (r & 3) * 4 + (w & 3));
    }
    return good * 100 >= n * 60;
}
/* The climb: what stands at its edge may not suit itself again and again (the side of a waterfall). Then it goes on with a block that does so elsewhere in the
   stage, and that is found there beside the one at the edge and above and below its new neighbours. */
#define CO_TALL 12
static u8 co_map[CO_TALL * 64], co_side[2][CO_TALL * 8], co_pair[2][256][32];
static int co_met(int down, int a, int b) { return co_pair[down][a][b >> 3] >> (b & 7) & 1; }
static void co_climb(int table) {
    static short much[256]; int s, i, k, e, n, rows = (co.screens < CO_TALL ? co.screens : CO_TALL) * 8; memset(co_pair, 0, sizeof co_pair); memset(co_map, 0, sizeof co_map); memset(much, 0, sizeof much);
#define CO_AT(r, c) co_map[(rows / 8 - 1 - (r) / 8) * 64 + (r) % 8 * 8 + (c)] /* from the top of the stage down */
    for (s = 0; s < rows / 8; s++) { /* packed: a block; 80+n and a block: n times; F0+n: row n again */
        int a = co_u8(2, table + s * 2) | co_u8(2, table + s * 2 + 1) << 8; u8 *o = co_map + s * 64;
        for (i = 0; i < 64;) { int c = co_u8(2, a++), b; if (c < 0x80) o[i++] = (u8)c; else if (c < 0xF0) { b = co_u8(2, a++); for (c &= 127; c && i < 64; c--) o[i++] = (u8)b; } else for (k = 0, c = (c & 7) * 8; k < 8 && i < 64; k++, i++) o[i] = o[c + k]; }
    }
    for (i = 0; i < rows; i++) for (k = 0; k < 8; k++) { int b = CO_AT(i, k); much[b]++; if (k < 7) co_pair[0][b][CO_AT(i, k + 1) >> 3] |= 1 << (CO_AT(i, k + 1) & 7); if (i < rows - 1) co_pair[1][b][CO_AT(i + 1, k) >> 3] |= 1 << (CO_AT(i + 1, k) & 7); }
    for (e = 0; e < 2; e++) {
        u8 *o = co_side[e]; for (i = 0; i < rows; i++) o[i] = CO_AT(i, e * 7);
        for (n = 0; n < 3; n++) for (i = 0; i < rows; i++) {
            int b = CO_AT(i, e * 7), best = -1, c; if (co_met(0, b, b)) continue;
            for (c = 0; c < 256; c++) { int score; if (!co_met(0, c, c)) continue;
                score = ((e ? co_met(0, b, c) : co_met(0, c, b)) * 3 + (i && co_met(1, o[i - 1], c)) * 2 + (i < rows - 1 && co_met(1, c, o[i + 1])) * 2 + 1) * 600 + much[c];
                if (score > best) best = score, o[i] = (u8)c; }
        }
    }
}
static int contra_ready(void) {
    int was = co.ready, i, t = nes.ram[0x42] | nes.ram[0x43] << 8; co.ready = 0;
    if (!co.found || !co_playing() || nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] || nes.nt[0] == nes.nt[1] || t < 0x8000 || t >= 0xC000) return 0;
    co.x = co_cam(); i = nes.ram[0x40] ? 3 : nes.ram[0x41] ? 2 : 1; if (i != 1) co.x = 0;
    if (t != co.table || nes.ram[0x30] != co.stage || i != co.kind) {
        co.table = (u16)t; co.stage = nes.ram[0x30]; co.kind = i; was = 0;
        int at = 0xC000, p; for (i = 0; i < 32 && t + i * 2 < at; i++) { p = co_u8(2, t + i * 2) | co_u8(2, t + i * 2 + 1) << 8; if (i && p == (co_u8(2, t) | co_u8(2, t + 1) << 8)) break; if (p < at) at = p; } /* the screens come right after the table */
        co.screens = i; if (co.kind == 2) co_climb(t);
    }
    if (co.kind != 1) return co.ready = 1;
    return co.ready = was || co_look();
}
static int contra_origin(int h, int v, int mx, int my, int *x, int *y) {
    int d; if (!co.ready || mx != 512 || my != 240) return 0;
    if (co.kind != 1) { if (h & 255) return 0; co.first = (h & 256) >> 3; *x = h & 256; *y = v; return 1; }
    d = around(h - co.x, 512); if (d < -16 || d > 16) return 0;
    *x = co.x + d; *y = v; return 1;
}
static int contra_cell(int col, int row, Cell *c) {
    int r = modulo(row, 30), w = col, first = 0, last = co.screens * 32 - 1; const u8 *n; Got g; if (!co.ready) return 0;
    if (co.kind != 1) { first = co.first; last = first + 31; }
    if (co.kind == 2 && (w < first || w > last)) {
        int up = nes.ram[0x64] + (row < 30 && nes.ram[0xFC]), i = (co.screens - 1 - up) * 8 + (r >> 2), at = nes.ram[0x44] | nes.ram[0x45] << 8, b;
        if (i >= 0 && i < CO_TALL * 8 && co.screens <= CO_TALL) { b = co_side[w > last][i]; c->tile = (u8)co_u8(3, at + b * 16 + (r & 3) * 4 + (w & 3)); c->pal = (u8)(co_u8(3, (nes.ram[0x46] | nes.ram[0x47] << 8) + b) >> ((r & 2) * 2 | (w & 2)) & 3); return 1; }
    }
    if (w < first || w > last) { /* the block at the end again and again; or only its last tile, if that is water and the like: the block may have something in it that should not be there every time */
        int e = w < first ? first : last, lo, hi; n = nes.vram + nes.nt[e >> 5 & 1] * 0x400; g.tile = n[r * 32 + (e & 31)]; g.ext = 0;
        w = solid(&g) && pattern(&g, 0, &lo, &hi) ? e : (e & ~3) + (w & 3);
    }
    n = nes.vram + nes.nt[w >> 5 & 1] * 0x400; c->tile = n[r * 32 + (w & 31)]; c->pal = n[0x3C0 | (r >> 2) * 8 | (w >> 2 & 7)] >> ((r & 2) * 2 | (w & 2)) & 3; return 1;
}

/* ---- things */
static void co_forget(void) { memset(co_far, 0, sizeof co_far); memset(co_shot, 0, sizeof co_shot); co_was.have = co_used_n = 0; }
static int co_ground(int x, int y) { /* the game's own map of what is solid, 16 pixels a cell: 0 nothing, 1 floor, 2 water, 3 wall */
    if (co.kind == 2) x = x < 0 ? 0 : x > 255 ? 255 : x; int p = (nes.ram[0xFD] | (nes.ram[0xFF] & 1) << 8) + x, v = y + nes.ram[0xFC]; if (y < 0 || y >= 0xE0) return 0; v %= 240;
    return nes.ram[0x680 + ((p & 256) >> 2 | (v >> 2 & 0x3C) | (p >> 6 & 3))] >> (6 - (p >> 4 & 3) * 2) & 3;
}
static CoFar *co_new(int x, int key) { for (int i = 0; i < CO_FAR; i++) if (!co_far[i].used) { CoFar *f = co_far + i; memset(f, 0, sizeof *f); f->used = 1; f->x = x; f->key = key; return f; } return 0; }
static void co_get(u8 *b, int s) { for (int k = 0; k < CO_ARRAYS; k++) b[k] = nes.ram[co_at[k] + s]; }
static void co_put(const u8 *b, int s) { for (int k = 0; k < CO_ARRAYS; k++) nes.ram[co_at[k] + s] = b[k]; }
static void co_drop(int s) { nes.ram[co_at[CO_ROUT] + s] = nes.ram[co_at[CO_SPR] + s] = 0; }
static int co_is_used(int key) { for (int i = 0; i < co_used_n; i++) if (co_used[i].x == key) return i + 1; return 0; }
static int co_early(int type) { /* what may live before it is on the old screen: not what is part of the background or of a boss, or begins somewhere else */
    static const u8 own[8] = {0, 0, 0, 0, 0, 0x20, 0x10, 0}; int l = nes.ram[0x30] & 7; if (type >= 0x10) return type < 0x18 && own[l] >> (type - 0x10) & 1;
    return type == 3 || type == 5 || type == 6 || type == 0xC || type == 0xE;
}
/* The stage's list: for each screen (place / 2 * 2, repeats << 6 | kind, height and more for each), sorted, up to an FF. It is due when the camera is at screen * 256 + place, and then stands at 240. */
static void co_ahead(void) {
    int l = co_u8(2, co_list + nes.ram[0x30] * 2) | co_u8(2, co_list + nes.ram[0x30] * 2 + 1) << 8, s0 = nes.ram[0x64], s, a, o, i, made = 0;
    for (s = s0; s < s0 + 2 && s < co.screens; s++) {
        a = co_u8(2, l + s * 2) | co_u8(2, l + s * 2 + 1) << 8; if (a < 0x8000 || a >= 0xC000) return;
        for (o = s == s0 ? nes.ram[0x82] : 0; o < 250;) {
            int p = co_u8(2, a + o), at = s * 256 + (p & 0xFE), type = co_u8(2, a + o + 1), n = (type >> 6) + 1, key = s * 256 + o; if (p == 0xFF || at > co.x + wide_margin + 28) break;
            type &= 0x3F;
            if (at > co.x && co_early(type) && !co_is_used(key) && co_used_n < LEN(co_used) && made < 2) {
                co_used[co_used_n].x = key; co_used[co_used_n++].n = n; made++;
                memcpy(&co_keep, &nes, sizeof nes); ghosting = 1; gh_dead = 0; gh_end = nes.next_event = nes.cyc + 30000;
                for (i = 0; i < 16; i++) co_drop(i);
                nes.ram[0x64] = (u8)s; nes.ram[0x65] = (u8)(p & 0xFE); nes.ram[0x82] = (u8)o; gh_call(co_make); ghosting = 0;
                if (!gh_dead) for (i = 15; i >= 0; i--) if (nes.ram[co_at[CO_ROUT] + i]) { CoFar *f = co_new(type == 3 ? -wide_margin - 12 : at + 240 - co.x, key); if (f) co_get(f->b, i), f->fresh = 1, co_made++; }
                memcpy(&nes, &co_keep, sizeof nes);
            }
            o += 2 + n;
        }
    }
}
static int co_free(void) { int i, b = -1; for (i = 15; i >= 0; i--) { if (!nes.ram[co_at[CO_ROUT] + i]) return i; if (nes.ram[co_at[CO_TYPE] + i] == 1) b = i; } return b; }
static void co_enter(void) { /* far things that have come to the screen */
    for (int i = 0; i < CO_FAR; i++) { CoFar *f = co_far + i; int s; if (!f->used || f->fresh || f->x < 12 || f->x >= 248) continue;
        if (f->b[CO_TYPE] == 1 || (s = co_free()) < 0) { f->used = 0; continue; }
        f->b[CO_X] = (u8)f->x; co_put(f->b, s); co_was.slot[CO_ROUT][s] = 1; f->used = 0; co_in++; }
}
static void co_leave(int dx) { /* what the game has let go at the edge of the screen since the last picture */
    for (int i = 0; i < 16; i++) {
        int rout = nes.ram[co_at[CO_ROUT] + i], x = co_was.slot[CO_X][i], v = (s8)co_was.slot[9][i], next = x + v - dx; CoFar *f;
        if (!rout && co_was.slot[CO_ROUT][i] && co_was.slot[CO_SPR][i] > 1 && (next < 9 ? x < 40 : next > 254) && (f = co_new(x, -1))) for (int k = 0; k < CO_ARRAYS; k++) f->b[k] = co_was.slot[k][i];
        if (rout && !co_was.slot[CO_ROUT][i]) { /* a new one */
            int type = nes.ram[co_at[CO_TYPE] + i], at = nes.ram[co_at[CO_X] + i], y = nes.ram[co_at[CO_Y] + i], k, to; if (at >= 0xEE && at <= 0xF2) {
                for (k = 0; k < co_used_n; k++) if (co_used[k].n && co_used[k].x >> 8 == nes.ram[0x64] && (co_used[k].x & 255) < nes.ram[0x82]) break; /* made already when it came into the wide picture */
                if (k < co_used_n && co_early(type)) { co_used[k].n--; co_drop(i); co_was.slot[CO_ROUT][i] = 0; continue; } }
            if (type == 5 && rout == 1 && (at >= 0xF8 || at <= 0x0C)) {
                to = at >= 0xF8 ? at + wide_margin + 14 : at - wide_margin - 18; if (co.kind == 1 && to + co.x < 8) continue;
                for (k = 0; k <= 48; k = k > 0 ? -k : 16 - k) if (co_ground(to, y + 16 + k) == 1 && co_ground(to, y + k) != 3) break;
                if (k <= 48 && (f = co_new(to, -1))) co_get(f->b, i), f->b[CO_Y] = (u8)(y + k), f->fresh = 1, co_drop(i), co_moved++;
            }
        }
    }
}
static void co_shots(void) { /* the player's shots that the game has dropped at the edge fly on as they flew */
    int i, k, j; for (i = 0; i < LEN(co_shot); i++) { CoShot *s = co_shot + i; if (!s->used) continue; s->x += s->dx; s->y += s->dy; if (s->x < -wide_margin - 16 || s->x > 272 + wide_margin || s->y < 8 || s->y > 232) s->used = 0; }
    for (i = 0; i < 16; i++) {
        int x = co_was.shot[0][i], y = co_was.shot[4][i], dx = (s8)(x - co_was.shot0[0][i]), dy = (s8)(y - co_was.shot0[1][i]);
        if (nes.ram[0x388 + i] || !co_was.shot[3][i] || !co_was.shot[1][i] || !co_was.shot0[1][i] || co_was.shot[5][i] != 1 || abs(dx) < 2 || abs(dx) > 14 || abs(dy) > 14 || (dx > 0 ? x + 2 * dx < 250 : x + 2 * dx > 6)) continue;
        for (j = 0; j < LEN(co_shot) && co_shot[j].used; j++) ; if (j == LEN(co_shot)) break;
        co_shot[j].used = 1; co_shot[j].x = x + dx; co_shot[j].y = y + dy; co_shot[j].dx = dx; co_shot[j].dy = dy; for (k = 0; k < LEN(co_shot_at); k++) co_shot[j].b[k] = co_was.shot[k][i];
    }
}
static void contra_before(void) {
    int i, k, dx = 0, on = co_playing() && co.kind < 3 && co.ready && !nes.ram[0x25]; co.x = co.kind == 1 ? co_cam() : 0;
    if (!on) { if (!nes.ram[0x25] || !co_playing()) co_forget(); return; }
    if (co_was.have) { dx = co.x - co_was.x; if (dx < 0 || dx > 12 || co_was.stage != nes.ram[0x30]) co_forget(), dx = 0; }
    for (i = k = 0; i < co_used_n; i++) if (co_used[i].x >> 8 >= nes.ram[0x64]) co_used[k++] = co_used[i]; co_used_n = k;
    if (co_was.have) co_leave(dx), co_shots();
    memcpy(co_was.shot0[0], co_was.shot[0], 16); memcpy(co_was.shot0[1], co_was.shot[4], 16); if (!co_was.have) memset(co_was.shot0, 0, sizeof co_was.shot0);
    for (k = 0; k < LEN(co_shot_at); k++) memcpy(co_was.shot[k], nes.ram + co_shot_at[k], 16);
    co_enter(); if (co.kind == 1) co_ahead();
    for (k = 0; k < CO_ARRAYS; k++) memcpy(co_was.slot[k], nes.ram + co_at[k], 16);
    co_was.have = 1; co_was.x = co.x; co_was.stage = nes.ram[0x30];
}
static void co_take(int px, int all) { for (int i = 0; i < 64; i++) { u8 *o = nes.ram + 0x200 + i * 4; int x = o[3] + px; if (o[0] < 0xEF && gh_next.n < 128 && (all || x < 0 || x > 255)) { Ghost *g = gh_next.g + gh_next.n++; g->x = (short)x; g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = all ? 2 : 0; } o[0] = 0xF8; } }
static int contra_copy(int side) {
    int i, k, n = 0, shots = 0, px = side > 0 ? CO_PUSH : -CO_PUSH, p, page[2] = {nes.page[0], nes.page[1]}; u8 keep[0x68]; CoFar *who[16]; if (!co_was.have) return 0;
    memcpy(keep, nes.ram + 0x300, 0x68); nes.ram[0x6A] = 0; /* no lives */
    for (i = 0; i < 26; i++) { int x = nes.ram[0x334 + i] - px; if (x < 0 || x > 255) nes.ram[0x300 + i] = 0; nes.ram[0x334 + i] = (u8)x; } /* what sticks out of the screen */
    gh_call(co_draw); if (gh_dead) return 0; co_take(px, 0); memcpy(nes.ram + 0x300, keep, 0x68);
    for (i = 0; i < CO_FAR && n < 16; i++) if (co_far[i].used && (co_far[i].x > 128) == (side > 0)) who[n++] = co_far + i;
    for (i = 0; i < LEN(co_shot); i++) shots += co_shot[i].used && (co_shot[i].x > 128) == (side > 0);
    if (!n && !shots) return 1;
    for (i = 0; i < 16; i++) co_drop(i);
    for (i = 0; i < 10; i++) nes.ram[0x300 + i] = 0; for (i = 0; i < 16; i++) nes.ram[0x388 + i] = nes.ram[0x368 + i] = 0;
    for (i = 0; i < n; i++) { who[i]->b[CO_X] = (u8)(who[i]->x - px); co_put(who[i]->b, i); }
    for (i = 0; i < 2; i++) { p = nes.ram[0x334 + i] - px; nes.ram[0x334 + i] = (u8)(p < 0 ? 0 : p > 255 ? 255 : p); nes.ram[0x90 + i] = 0; }
    p = nes.ram[0xFD] + ((nes.ram[0xFF] & 1) << 8) + px; nes.ram[0xFD] = (u8)p; nes.ram[0xFF] = (u8)((nes.ram[0xFF] & 0xFE) | (p >> 8 & 1));
    for (i = 0; i < 64; i += 4) { /* the floors go on beside the climb and before the start of a stage */
        u8 *m = nes.ram + 0x680 + i; if (co.kind == 2) m[0x40] = m[0x41] = (m[3] & 3) * 0x55; if (co.kind == 2 || (px < 0 && co.x < 128)) m[0x42] = m[0x43] = (m[0] >> 6) * 0x55; }
    for (i = 0; i < n; i++) if (who[i]->fresh) nes.ram[co_at[CO_ROUT] + i] = 0;
    for (i = 0; i < LEN(co_shot); i++) if (co_shot[i].used && (co_shot[i].x > 128) == (side > 0)) {
        for (k = 1; k < LEN(co_shot_at); k++) nes.ram[co_shot_at[k] + i] = co_shot[i].b[k]; nes.ram[0x3C8 + i] = (u8)(co_shot[i].x - px); nes.ram[0x3B8 + i] = (u8)co_shot[i].y; }
    gh_call(co_step); if (gh_dead) { for (i = 0; i < n; i++) who[i]->used = 0; return 0; }
    for (i = 0; i < 16; i++) {
        if (i >= n) { CoFar *f; if (shots && nes.ram[co_at[CO_ROUT] + i] && !nes.ram[co_at[CO_TYPE] + i] && (f = co_new(nes.ram[co_at[CO_X] + i] + px, -1))) co_get(f->b, i); else co_drop(i); continue; } /* (what somebody hit there leaves behind) */
        if (who[i]->fresh) { who[i]->fresh = 0; co_put(who[i]->b, i); continue; }
        if (!nes.ram[co_at[CO_ROUT] + i]) { who[i]->used = 0; co_drop(i); continue; }
        k = nes.ram[co_at[CO_X] + i]; if (who[i]->b[CO_TYPE] != 3 || who[i]->b[CO_ROUT] != 1) who[i]->x += (s8)(k - who[i]->b[CO_X]); /* (a capsule puts itself at the left edge when it begins) */ co_get(who[i]->b, i);
        if (who[i]->x < -wide_margin - 24 || who[i]->x > 256 + wide_margin + 32) who[i]->used = 0;
    }
    for (i = 0; i < LEN(co_shot); i++) if (co_shot[i].used && (co_shot[i].x > 128) == (side > 0)) {
        if (nes.ram[0x438 + i] != 1) { co_shot[i].used = 0; co_hits++; continue; }
        nes.ram[0x302 + i] = nes.ram[0x368 + i]; nes.ram[0x350 + i] = nes.ram[0x378 + i]; nes.ram[0x31C + i] = nes.ram[0x3B8 + i]; nes.ram[0x336 + i] = nes.ram[0x3C8 + i]; }
    if (shots) memcpy(gh_save.ram + 0x7E0, nes.ram + 0x7E0, 6), memcpy(gh_save.ram + 0x32, nes.ram + 0x32, 2), memcpy(gh_save.ram + 0x3C, nes.ram + 0x3C, 4); /* points, and lives for them */
    nes.page[0] = page[0]; nes.page[1] = page[1]; gh_call(co_draw); if (gh_dead) return 0; co_take(px, 1); return 1;
}
static void contra_reset(void) { co_forget(); co.ready = 0; }
static int contra_find(void) {
    static const short draw[] = {0xA5,0x35, 0x18, 0x69,0x4C, 0x85,0x35, 0x85,0x04, 0xA0,0x3F, 0x84,0x07, 0xA5,0x6A, 0xF0,0x03, 0x20,-1,-1, 0xA2,0x19},
        step[] = {0xA0,0x00, 0x20,-1,-1, 0x4C,-1,-1, 0xA0,0x02, 0x20,-1,-1, 0x4C,-1,-1, 0xA0,0x00, 0x20,-1,-1, 0x4C,-1,-1, 0xA0,0x02, 0x20,-1,-1, 0x4C,-1,-1, 0xA0,0x03},
        each[] = {0xA2,0x0F, 0xBD,0xB8,0x04, 0xF0,-1, 0x86,0x83, 0x0A, 0x85,0x04, 0x20,-1,-1, 0xBD,0x0A,0x03},
        list[] = {0xA5,0x30, 0x0A, 0xA8, 0xB9,-1,-1, 0x85,0x08, 0xB9,-1,-1, 0x85,0x09, 0xA5,0x64, 0x0A, 0xA8, 0xB1,0x08, 0x85,0x0A},
        column[] = {0xE6,0x65, 0xD0,-1, 0xE6,0x64, 0xA5,0x64, 0xC5,0x48},
        cell[] = {0xB9,0x00,0x06, 0x0A, 0x0A, 0x26,0x08, 0x0A, 0x26,0x08, 0x0A, 0x26,0x08, 0x65,0x44, 0x85,0x00, 0xA5,0x08, 0x65,0x45, 0x85,0x01, 0xA4,0x02, 0xB1,0x00, 0x9D,0x00,0x07, 0x20,-1,-1, 0xE8, 0xC8, 0xC8};
    int d, s, l; co.found = 0; if (mapper_id != 2 || prg_size != 0x20000) return 0;
    d = wide_scan(draw, LEN(draw)); s = wide_scan(step, LEN(step)); l = wide_scan(list, LEN(list));
    if (d < 0 || s < 0 || l < 0 || wide_scan(each, LEN(each)) < 0 || wide_scan(column, LEN(column)) < 0 || wide_scan(cell, LEN(cell)) < 0 || d >> 14 != 1 || s >> 14 != 7 || l >> 14 != 2) return 0;
    co_draw = (u16)(0x8000 | (d & 0x3FFF)); co_step = (u16)(0xC000 | (s & 0x3FFF)); co_make = co_step + 8; co_list = (u16)W16(l + 5);
    gh_hook.ph = d; gh_hook.pc = co_draw; co_forget(); co.stage = -1; return co.found = 2;
}
static void contra_report(FILE *f) { int n = 0; for (int i = 0; i < CO_FAR; i++) n += co_far[i].used; fprintf(f, "contra: ready %d kind %d at %d of %d screens; far things %d, made %d, moved out %d, came in %d, hit %d\n", co.ready, co.kind, co.x, co.screens, n, co_made, co_moved, co_in, co_hits); }
static const WideGame wide_contra = {"contra", contra_find, contra_ready, contra_origin, contra_cell, contra_before, contra_copy, contra_reset, contra_report};
