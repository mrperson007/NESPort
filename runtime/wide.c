/* NESPort runtime: the widescreen picture. Included by hw.c.
   The console only ever draws 256 pixels. With wide_margin on, every line is also continued to the left and right, with the
   scroll, palette, pattern tables and graphics banks that are in force on that very line. What belongs there comes from, in order:
     1. a reader that understands one game's level data and has checked itself against the screen (wide_games.c),
     2. nametable memory beside the screen, but only cells known to have been written for that place in the level,
     3. cells that were on the screen earlier, remembered by their place in the level,
     4. otherwise the backdrop colour: showing nothing is better than showing something wrong.

   Places in the level ("world" positions) come from watching the scroll. A camera is a group of lines that share one scroll setting;
   it is followed from frame to frame by small changes, which carry it through the wrap of the 8-bit scroll and the nametable bit.
   Bars and other fixed parts have cameras of their own. A camera gets level content only after it has moved sideways, so title
   screens and menus never show what happens to lie beside them. Each camera has a generation number that is part of every
   remembered cell's key; a new generation (new level, scroll jump, dark screen, everything rewritten) forgets the lot at once.

   With only 32 different columns of nametable (horizontal mirroring) the column entering at one edge of the screen takes the
   memory of the one leaving at the other. Those edge columns, and palette blocks shared across the edge, are never trusted.

   None of this is part of the machine: it is not in save states, and loading one simply starts afresh. */
int wide_margin; u32 wide_screen[240 * (256 + 2 * WIDE_MAX)];
typedef struct { u8 tile, pal; } Cell;
static int source_ready(void), source_origin(int h, int v, int mx, int my, int *x, int *y), source_cell_at(int col, int row, Cell *c); static void source_line(u32 *out); /* the plug-in, see wide_games.c */

#define NCAM 96
#define NOCAM 255
#define JUMP 40    /* a bigger change of scroll in one frame is a cut, not a movement */
#define PROVEN 16  /* pixels a camera must have moved sideways before its lines count as a scrolling level */
#define NEVER 0x7FFFFFFF
#define DOUBT 0xFFFFFFFFu /* owner of a nametable byte written near the seam that may be for either edge */
typedef struct {
    int h, vy, mx, my;      /* scroll as the hardware has it (vy: minus the line number), and the size it wraps at */
    int wx, wy, lo, hi;     /* the same in world pixels, and the range wx has covered */
    int vx, vyy;            /* how it moved last */
    int qlo, qhi;           /* range of wx since the game last drew anything off the screen */
    int gen, dir, still, ydir, ystill, from;   /* still, ystill: frames since it last moved sideways or up and down; from: the camera of the last frame it continues */
    int load, x0, y0;       /* a load behind a dark screen came before it: frame that began, and the first position */
    int top, lines, was_top, was_lines, changed, rough[2], was_rough[2]; /* rough: rows whose edge tile can't simply be stretched sideways */
} Cam;
typedef struct { u8 tile, pal, ext, known; } Got;
static int au_is_level(int gen, int line), au_cell(Cam *k, int w, int r, Got *g); static void sp_show(void); static int ag_gen(void), au_ends(Cam *k, int side); static void au_beyond(Cam *k, int w, int r, int side, Got *g); static int au_covers(Cam *k, int w); static void au_check(u32 key, int w, int r, const Got *g); /* wide_auto.c */
typedef struct { u32 key; u8 tile, pal, ext, sure; } Seen;
static Cam cam_a[NCAM], cam_b[NCAM], *now = cam_a, *old = cam_b; static int n_now, n_old, main_cam;
static u8 line_now[240], line_old[240], row_now[60], row_old[60];
static Seen seen[128][512];
static u32 own[4][0x400], own_at[4][64]; /* which world cell each nametable byte was written for: a key, or the frame number while loading, or 0 */
static struct { u32 key, ver; int f; } rec[128];
static int at_when[4][64][2]; /* frames in which a palette byte got its owner and its second half */
static struct { int ctrl, mask, pfx, chr[8]; u8 pal[32], m5[64]; } w_state; /* at the start of the line */
static u32 w_ver = 1; static int w_frame = 1, w_gen, w_dark, w_lit, w_colour, w_flat, w_loading, w_load_from, w_after_load, w_turn, tiles_since_at;
static struct { int run, val, step; u16 at; } w_run;
static int src_on, src_gen, src_mx, src_my, src_off, src_row, src_first = -1; /* src_first: in the first picture after a dark screen, the camera that is in the reader's level; a bar below it is not */
static struct { int frame, w, gen, r, kind, rep; u32 ver; Got c[WIDE_MAX / 8 + 3]; } side_c[2];
static struct { int frame, w, r, gen; u32 ver; Got c[8]; } fix_c;
static int w_strip, w_level; static u8 w_mask0; static int w_h, w_vy, w_raw;

#define KEY(gen, w, r) ((u32)(gen) << 20 | ((u32)(w) & 1023) << 10 | ((u32)(r) & 1023))
static int around(int d, int m) { d &= 0xFFFF; d %= m; return d >= m / 2 ? d - m : d; } /* only for m = 256 or 512 */
static int modulo(int a, int m) { a %= m; return a < 0 ? a + m : a; }
static int arounds(int d, int m) { d = modulo(d, m); return d >= m / 2 ? d - m : d; }
static int nt_page(int q) { return mapper_id == 5 ? (M5.nt >> q * 2) & 3 : nes.nt[q] & 3; }
static u8 nt_byte(int q, int o) { return mapper_id == 5 ? mmc5_nt((u16)(q << 10 | o)) : nes.vram[nes.nt[q] * 0x400 + o]; }
static int new_gen(void) { if (++w_gen > 4094) { w_gen = 1; memset(seen, 0, sizeof seen); memset(own, 0, sizeof own); memset(own_at, 0, sizeof own_at); } return w_gen; }
static void wide_cut(void) { n_old = 0; memset(line_old, NOCAM, sizeof line_old); memset(row_old, NOCAM, sizeof row_old); src_gen = 0; }
void wide_reset(void) { /* forget everything: power-up, reset, a loaded state, or the option just turned on */
    wide_cut(); n_now = 0; memset(line_now, NOCAM, sizeof line_now); memset(row_now, NOCAM, sizeof row_now);
    memset(own, 0, sizeof own); memset(own_at, 0, sizeof own_at); w_ver++; w_run.run = 0; new_gen();
    w_dark = w_lit = w_colour = w_flat = w_loading = w_after_load = tiles_since_at = src_on = 0;
}
void wide_set(int margin) { /* call it between frames */
    margin = margin < 0 ? 0 : margin > WIDE_MAX ? WIDE_MAX : margin; if (margin == wide_margin) return;
    wide_margin = margin; wide_reset(); memset(wide_screen, 0, sizeof wide_screen);
    for (int y = 0; margin && y < 240; y++) memcpy(wide_screen + y * (256 + 2*margin) + margin, screen + y * 256, 1024);
}

/* ---- cameras */
static int place_source(Cam *c) { /* where in the reader's level is this camera? */
    int x, y; if (!source_origin(c->h, c->vy, c->mx, c->my, &x, &y) || ((x - c->wx) & 7) || ((y - c->wy) & 7)) return 0;
    src_gen = c->gen; src_mx = c->mx; src_my = c->my; src_off = (x - c->wx) >> 3; src_row = (y - c->wy) >> 3; return 1;
}
static int at_seam; /* the last nametable write was near the seam of a picture moving that way (1 or -1) */
static u32 *claim[256]; static int n_claims; /* the bytes written there since the last picture, on the guess that it goes on that way */
static void turned(void) { while (n_claims) { u32 *o = claim[--n_claims]; *o = o >= own_at[0] && o < own_at[4] ? 0 : DOUBT; } } /* it didn't */
static void live(int w, int r, Got *g); static int stretchable(const Got *g); static int repeats(int w, int r, int side);
static void look_rough(Cam *c, int line) { /* a part that is new in the picture: are its edges plain or regular from this line down? (Later on, what the last picture showed is used.) */
    c->was_rough[0] = c->was_rough[1] = 0;
    for (int r = (c->wy + line + 7) >> 3; r <= (c->wy + 239) >> 3; r++) for (int e = 0; e < 2; e++) {
        int strip = !e && !(nes.mask & 2) ? 8 : 0; Got g; live((c->wx + (e ? 255 : strip)) >> 3, r, &g);
        if (!stretchable(&g) && !repeats(e ? (c->wx + 248) >> 3 : (c->wx + 7 + strip) >> 3, r, e)) c->was_rough[e] = 1;
    }
}
static int cam_at(int line, int h, int vy, int mx, int my) { /* the camera behind this line, continued from the last frame's or new */
    int best = NOCAM, cost = 1000, t[4], i, e; Cam *c;
    t[0] = line_old[line]; t[1] = line < 238 ? line_old[line + 2] : NOCAM; t[2] = line > 1 ? line_old[line - 2] : NOCAM; t[3] = line && line_now[line - 1] != NOCAM ? now[line_now[line - 1]].from : NOCAM;
    for (i = 0; i < 4 + n_old; i++) {
        int p = i < 4 ? t[i] : i - 4, dx, dy; if (i == 4 && best != NOCAM) break; if (p == NOCAM) continue;
        c = old + p; if (c->mx != mx || c->my != my) continue;
        dx = around(h - c->h, mx); dy = arounds(vy - c->vy, my); if (dx < -JUMP || dx > JUMP || dy < -JUMP || dy > JUMP) continue;
        e = abs(dx - c->vx) + abs(dy - c->vyy) + (i ? 3 : 0); if (e < cost) cost = e, best = p; /* a level scrolling past the setting of a fixed bar must not be taken for it */
    }
    for (i = 0; i < n_now; i++) if (now[i].from == best && now[i].h == h && now[i].vy == vy && now[i].mx == mx && now[i].my == my) return i;
    if (n_now == NCAM) return NOCAM;
    c = now + n_now;
    if (best != NOCAM || (line && line_now[line - 1] != NOCAM)) {
        Cam *p = best != NOCAM ? old + best : now + line_now[line - 1]; int dx = around(h - p->h, mx), dy = arounds(vy - p->vy, my);
        if (best != NOCAM || (p->mx == mx && p->my == my && dx >= -16 && dx <= 16 && dy >= -1 && dy <= 1)) { /* the second kind: a rippling picture */
            *c = *p; c->from = best; c->h = h; c->vy = vy; c->wx += dx; c->wy += dy; c->vx = dx; c->vyy = dy; c->was_top = p->top; c->was_lines = p->lines; c->top = line; c->lines = 0;
            if (dy) c->ydir = dy > 0 ? 1 : -1, c->ystill = 0; else if (c->ystill < 1000) c->ystill++;
            if (c->wx < c->lo) c->lo = c->wx; if (c->wx > c->hi) c->hi = c->wx; if (c->wx < c->qlo) c->qlo = c->wx; if (c->wx > c->qhi) c->qhi = c->wx;
            if (dx) { if (p->dir * dx < 0) turned(); c->dir = dx > 0 ? 1 : -1; c->still = 0; } else if (c->still < 1000) c->still++;
            c->changed -= (c->changed + 15) / 16; if (best != NOCAM) c->was_rough[0] = p->rough[0], c->was_rough[1] = p->rough[1]; else look_rough(c, line); c->rough[0] = c->rough[1] = 0;
            return n_now++;
        }
    }
    memset(c, 0, sizeof *c); c->from = NOCAM; c->h = h; c->vy = vy; c->mx = mx; c->my = my; c->gen = new_gen(); c->dir = 1; c->still = c->ystill = 1000; c->top = line;
    c->wx = c->lo = c->hi = c->qlo = c->qhi = c->x0 = h + 0x4000; c->wy = c->y0 = vy + 480 * 32; c->load = w_after_load ? w_load_from : NEVER; look_rough(c, line);
    if (src_on && (!src_gen || mx != src_mx || my != src_my) && place_source(c)) src_first = n_now; /* the first picture after a dark screen: the reader has seen it in video memory already. Or the nametables have just been arranged differently, so no camera goes on */
    return n_now++;
}

/* ---- what lies where */
/* The world cell a nametable write is meant for. Off the screen that is the side the picture is moving towards. */
static int fresh; /* set by a write that draws something off the screen */
static u32 meant_for(int q, int r, int c, int block) {
    int k = row_old[(q >> 1) * 30 + r], s, t, rel, cw, rm, row, over; Cam *p; if (k == NOCAM) k = main_cam; at_seam = 0;
    if (w_loading || k >= n_old) return (u32)w_frame;
    p = old + k; s = p->wx >> 3; t = (p->wy + p->top) >> 3; cw = p->mx >> 3; rm = p->my >> 3; row = (q >> 1) * 30 + r;
    over = s & 3; if (block) { s &= ~3; t -= modulo(t, 30) & 3; }
    rel = modulo((q & 1) * 32 + c - s, cw);
    if (fresh && (rel < 3 || rel > 28)) p->qlo = p->qhi = p->wx;
    if (cw == 64) { if (rel > 32 && p->dir < 0) rel -= 64; }
    else if (p->dir > 0 ? (block ? !rel || (rel == 4 && over == 3) : rel < 3) : (block ? rel == 28 && !over : rel > 28)) { /* at the seam: for the edge coming in, unless it stands still */
        if (p->still >= 4) return block ? 0 : DOUBT; rel += p->dir * 32; at_seam = p->dir;
    } else if (!block && p->still < 4 && (rel < 3 || rel > 28)) return DOUBT; /* perhaps it is just turning round */
    row = modulo(row - t, rm); if (rm == 60 && row > 45) row -= 60;
    if (rm == 30 && (p->ydir > 0 ? (block ? row < 2 : row < 3) : row > 27)) { if (p->ystill < 4) row += p->ydir * 30; else if (p->ydir) return block ? 0 : DOUBT; } /* the same at the top and bottom */
    return KEY(p->gen, s + rel, t + row);
}
static u32 at_owner(int pg, int b, u32 to, int changed) { /* the same for palettes, which are written half a byte at a time as the picture moves */
    int *t = at_when[pg][b]; if (to != own_at[pg][b] || !(to >> 20) || !at_seam) { t[0] = w_frame; t[1] = 0; return to; }
    if (w_turn == w_frame) return 0; if (!changed || t[0] == w_frame || t[1] == w_frame) return to;
    if (!t[1] && !(changed & (at_seam > 0 ? 0x33 : 0xCC))) { t[1] = w_frame; return to; }
    return 0;
}
static void wide_wrote(u16 a, u8 v) { /* the game writes a nametable byte */
    int q = (a >> 10) & 3, o = a & 0x3FF, pg = nt_page(q); fresh = nt_byte(q, o) != v; if (fresh) w_ver++;
    if (!RENDER && nes.line < 240 && !w_loading) { w_loading = 1; w_load_from = w_frame; }
    if (o >= 0x3C0) { int b = o & 63; own_at[pg][b] = at_owner(pg, b, meant_for(q, (b >> 3) * 4, (b & 7) * 4, 1), nt_byte(q, o) ^ v); tiles_since_at = 0; w_run.run = 0; if (at_seam && n_claims < 256) claim[n_claims++] = &own_at[pg][b]; return; }
    u32 to = meant_for(q, o >> 5, o & 31, 0);
    if (fresh && to == own[pg][o] && to >> 20 && at_seam) to = DOUBT, w_turn = w_frame, own_at[pg][(o >> 7) * 8 | ((o >> 2) & 7)] = 0; /* it had been drawn for that place already, so this is for the other edge: turning round */
    own[pg][o] = to; if (at_seam && n_claims < 256) claim[n_claims++] = &own[pg][o];
    if (tiles_since_at < 100000) tiles_since_at++;
    if (w_run.run && w_run.val == v && a == (u16)(w_run.at + 1)) { /* a long run of one tile is the screen being wiped, not a level */
        if (++w_run.run == 128) { for (int i = 0; i < 128; i++) { u16 b = (u16)(a - i); if ((b & 0x3FF) < 0x3C0) own[nt_page((b >> 10) & 3)][b & 0x3FF] = 0; } }
        else if (w_run.run > 128) own[pg][o] = 0;
    } else w_run.run = 1;
    w_run.val = v; w_run.at = a;
}
static int is_for(u32 o, Cam *k, int w, int r) { /* was a nametable byte with owner o written for this cell? */
    int s = k->x0 >> 3, t = (k->y0 + 0) >> 3;
    if (o == DOUBT) return 0; if (o >> 20) return o == KEY(k->gen, w, r);
    return o && k->load != NEVER && (int)o >= k->load && w >= s - 3 && w < s + (k->mx >> 3) - 3 && r >= t && r < t + (k->my >> 3);
}
static void live(int w, int r, Got *g) { /* the cell the console would show there now */
    int nr = modulo(r, 60), pr = nr % 30, q = ((w >> 5) & 1) | (nr >= 30 ? 2 : 0), o = pr * 32 + (w & 31);
    g->tile = nt_byte(q, o); g->ext = 0; g->known = 1;
    if (mapper_id == 5 && M5.exmode == 1) { g->ext = M5.exram[o]; g->pal = g->ext >> 6; }
    else g->pal = (nt_byte(q, 0x3C0 | (pr >> 2) * 8 | ((w >> 2) & 7)) >> ((pr & 2) * 2 | (w & 2))) & 3;
}
/* A row that is one small piece over and over (water, a chequered floor, a border) goes on like that. s: the first column on the screen, 32 of them.
   With 32 columns in all, the ones at the edges may belong to the other side already. */
static struct { int frame, r, s, wide, n, all; u32 ver; Got g[4]; } rep_c;
static int row_repeats(Cam *k, int w, int r, int all, Got *g) { /* all: right to the edges */
    int s = k->wx >> 3; if (rep_c.frame != w_frame || rep_c.all != all || rep_c.r != r || rep_c.s != s || rep_c.wide != k->mx || rep_c.ver != w_ver) {
        Got c[32]; int n = 1, i, i0 = !all ? 4 : (k->wx & 7) || !(nes.mask & 2) ? 1 : 0, i1 = all ? 32 : 28; rep_c.frame = w_frame; rep_c.all = all; rep_c.r = r; rep_c.s = s; rep_c.wide = k->mx; rep_c.ver = w_ver; rep_c.n = 0;
        for (i = i0; i < i1; i++) live(s + i, r, c + i);
        for (; n <= 4 && !rep_c.n; n *= 2) { for (i = i0 + n; i < i1 && c[i].tile == c[i - n].tile && c[i].pal == c[i - n].pal && c[i].ext == c[i - n].ext; i++) ; if (i == i1) rep_c.n = n; }
        for (i = 0; i < 4; i++) rep_c.g[(s + 4 + i) & 3] = c[4 + i], rep_c.g[(s + 4 + i) & 3].known = 1;
    }
    if (rep_c.n) *g = rep_c.g[w & 3]; return rep_c.n;
}
static int source_cell(Cam *k, int w, int r, Got *g) { /* 2: the console shows something else there, but this suits the wide picture better; 3: and it hides the sprites there */
    Cell c; int how; if (!src_on || k->gen != src_gen || !(how = source_cell_at(w + src_off, r + src_row, &c))) return 0;
    g->tile = c.tile; g->pal = c.pal; g->ext = 0; g->known = 1; return how;
}
static int seam_taken(u32 o, Cam *k, int w, int r) { return o == DOUBT || o == KEY(k->gen, w + 32, r) || o == KEY(k->gen, w - 32, r) || (k->my == 240 && (o == KEY(k->gen, w, r + 30) || o == KEY(k->gen, w, r - 30))); }
static void find_cell(Cam *k, int w, int r, int partly, Got *g) { /* partly: the console is showing the rest of this cell right now */
    int nr = modulo(r, 60), pr = nr % 30, pg = nt_page(((w >> 5) & 1) | (nr >= 30 ? 2 : 0)); Seen *m = &seen[r & 127][w & 511];
    if (source_cell(k, w, r, g)) return;
    if (k->qhi - k->qlo > (k->mx == 256 ? 64 : 264)) { live(w, r, g); return; } /* scrolls on without drawing: a picture that repeats */
    if (!(own[pg][pr * 32 + (w & 31)] >> 20) && au_cell(k, w, r, g)) return; /* drawn while loading: only a guess where it belongs */
    if ((own[pg][pr * 32 + (w & 31)] >> 20 || !au_covers(k, w)) && is_for(own[pg][pr * 32 + (w & 31)], k, w, r) && (tiles_since_at > 600 || is_for(own_at[pg][(pr >> 2) * 8 | ((w >> 2) & 7)], k, w & ~3, r - (pr & 3)))) { Got t; live(w, r, g); t.known = 0; if (k->gen == ag_gen() && au_cell(k, w, r, &t) && t.tile == g->tile) g->pal = t.pal; return; } /* the palette may be a moment behind */
    if (m->key == KEY(k->gen, w, r) && m->sure) { g->tile = m->tile; g->pal = m->pal; g->ext = m->ext; g->known = 1; return; }
    if (au_cell(k, w, r, g)) return;
    if (partly && !seam_taken(own[pg][pr * 32 + (w & 31)], k, w, r) && !seam_taken(own_at[pg][(pr >> 2) * 8 | ((w >> 2) & 7)], k, w & ~3, r - (pr & 3))) live(w, r, g); else if (!src_on || k->gen == src_gen || !row_repeats(k, w, r, 0, g)) g->known = 0; /* (the last: a strip across a level that is known) */
}
static void remember_row(Cam *k, int line, int fy) { /* learns a row of cells once it has been drawn */
    int r = (k->wy + line) >> 3, s = k->wx >> 3, f = k->wx & 7, narrow = k->mx == 256, from = narrow && (f || !(nes.mask & 2)) ? 1 : 0, /* what the game hides may be out of date */
        to = narrow || !f ? 31 : 32, pr = modulo(r, 60) % 30, i;
    int inside = (f != 0) | k->was_top << 1 | k->was_lines << 9; u32 key = KEY(k->gen, s, r);
    if (k->my == 240 && (line < fy || fy < 7)) return; /* the same trouble as with the columns, at the top and bottom */
    i = r & 127; if (rec[i].key == key && rec[i].ver == w_ver && rec[i].f == inside) return;
    rec[i].key = key; rec[i].ver = w_ver; rec[i].f = inside;
    for (i = from; i <= to; i++) {
        int w = s + i, pg = nt_page(((w >> 5) & 1) | (modulo(r, 60) >= 30 ? 2 : 0)), sure = 1, o = pr * 32 + (w & 31), b = w & ~3; Seen *m = &seen[r & 127][w & 511]; Got g;
        key = KEY(k->gen, w, r);
        if (((narrow && (i < 3 || i > 29)) || (k->my == 240 && (line < 24 || line > 215))) && seam_taken(own[pg][o], k, w, r)) continue; /* already taken by the other edge */
        if (narrow) {
            sure = (b > s || (b == s && !f)) && b + 3 <= s + 31;
        }
        if (k->my == 240 && ((r - (pr & 3)) * 8 - k->wy < k->was_top || (r - (pr & 3) + (pr > 27 ? 2 : 4)) * 8 - k->wy > k->was_top + k->was_lines)) sure = 0;
        live(w, r, &g); own[pg][o] = key; if (!sure) sure = own_at[pg][(pr >> 2) * 8 | ((w >> 2) & 7)] == KEY(k->gen, b, r - (pr & 3)); /* last written for this place */
        else if (!(w & 3) || i == from) own_at[pg][(pr >> 2) * 8 | ((w >> 2) & 7)] = KEY(k->gen, b, r - (pr & 3));
        if (sure) au_check(key, w, r, &g);
        if (m->key != key) m->key = key, m->pal = g.pal, m->sure = (u8)sure; else { if (m->tile != g.tile) k->changed++; if (sure) m->sure = 1; if (sure || !m->sure) m->pal = g.pal; }
        m->tile = g.tile; m->ext = g.ext;
    }
}
static int pattern(const Got *g, int fy, int *lo, int *hi) {
    u32 ad = ((nes.ctrl & 0x10) << 8) + g->tile * 16 + fy; chr_use = USE_BG;
    if (mapper_id == 5 && M5.exmode == 1) { ad = (u32)((g->ext & 63) | M5.chrhi << 6) * 0x1000 + g->tile * 16 + fy; *lo = mmc5_chr_at(ad); *hi = mmc5_chr_at(ad + 8); }
    else { *lo = chr_get(ad); *hi = chr_get(ad + 8); }
    return *lo | *hi;
}

/* ---- drawing */
static void fill(u32 *p, int n, u32 c) { while (n--) *p++ = c; }
static void draw_cell(u32 *p, int from, int to, const Got *g, int fy, const u32 *col, int grey) { /* pixels from..to-1 of the cell; p is where its pixel 0 goes */
    int lo, hi, at = g->pal << 2; u8 *pal = nes.pal; u32 back = col[pal[0] & grey];
    if (!pattern(g, fy, &lo, &hi)) { fill(p + from, to - from, back); return; }
    lo <<= from; hi <<= from;
    for (; from < to; from++) { int c = ((lo >> 7) & 1) | ((hi >> 6) & 2); p[from] = c ? col[pal[c | at] & grey] : back; lo <<= 1; hi <<= 1; }
}
/* A row of a fixed picture that is the same few cells over and over near this edge (water, bricks, a curtain) simply goes on. Returns how many, or 0. */
static int repeats(int w, int r, int side) {
    Got g[16]; int i, p, n; for (i = 0; i < 16; i++) live(side ? w - i : w + i, r, g + i);
    for (p = 1; p <= 8; p++) { n = p == 1 ? 4 : p == 2 ? 6 : 16; for (i = 0; i + p < n && g[i].tile == g[i + p].tile && g[i].pal == g[i + p].pal && g[i].ext == g[i + p].ext; i++) ; if (i + p == n) return p; }
    return 0;
}
static int solid(const Got *g) { int lo, hi, was = 0; for (int y = 0; y < 8; y++) { pattern(g, y, &lo, &hi); if ((lo && lo != 255) || (hi && hi != 255) || (y && was != (lo | hi << 8))) return 0; was = lo | hi << 8; } return 1; } /* one colour */
static int stretchable(const Got *g) { int lo, hi; for (int y = 0; y < 8; y++) { pattern(g, y, &lo, &hi); if ((lo && lo != 255) || (hi && hi != 255)) return 0; } return 1; }
/* Draws pixels x0..x1-1 of the current line, which must lie beside the screen (or be masked by the game). Returns 1 if it is level content. */
static int draw_side(int side, int k, int x0, int x1, int strip) {
    u32 *out = wide_screen + nes.line * (256 + 2*wide_margin) + wide_margin; const u32 *col = colours(); int grey = nes.mask & 1 ? 0x30 : 0x3F, i, x, r, w, fy, level; Cam *c;
    if (!RENDER) { fill(out + x0, x1 - x0, col[nes.pal[(nes.pv & 0x3F00) == 0x3F00 ? (nes.pv & 0x1F & ((nes.pv & 3) ? 31 : 15)) : 0] & grey]); return 0; }
    if (k == NOCAM || !(nes.mask & 8) || w_flat >= 8) { fill(out + x0, x1 - x0, col[nes.pal[0] & grey]); return 0; }
    c = now + k; r = (c->wy + nes.line) >> 3; fy = (c->wy + nes.line) & 7;
    level = (c->hi - c->lo >= PROVEN || au_is_level(c->gen, nes.line) || (src_on && c->gen == src_gen && (c->from == main_cam || (c->from == NOCAM && k == src_first)))) && !(mapper_id == 5 && (M5.split & 0x80));
    w = level ? (c->wx + x0) >> 3 : (c->wx + (side ? 255 : strip ? 8 : 0)) >> 3;
    if (side_c[side].frame != w_frame || side_c[side].w != w || side_c[side].r != r || side_c[side].gen != c->gen || side_c[side].ver != w_ver || side_c[side].kind != level) {
        side_c[side].frame = w_frame; side_c[side].w = w; side_c[side].r = r; side_c[side].gen = c->gen; side_c[side].ver = w_ver; side_c[side].kind = level;
        if (level) { int s = c->wx >> 3; side_c[side].rep = 0; for (i = 0; (w + i) * 8 < c->wx + x1; i++) find_cell(c, w + i, r, (c->wx & 7) && (side ? w + i == s + 32 : w + i == s && !strip), side_c[side].c + i);
            for (i = 0; au_ends(c, side) && (w + i) * 8 < c->wx + x1; i++) if (!side_c[side].c[i].known) au_beyond(c, w + i, r, side, side_c[side].c + i); }
        else {
            live(w, r, side_c[side].c); side_c[side].rep = 0;
            if (!stretchable(side_c[side].c)) { /* its edge isn't plain: perhaps it repeats */
                int e = side ? (c->wx + 248) >> 3 : (c->wx + 7 + (strip ? 8 : 0)) >> 3, p = repeats(e, r, side), x, n = 0; /* whole cells only */
                side_c[side].rep = p; if (!p) c->rough[side]++, side_c[side].c[0].known = 0;
                else for (x = (c->wx + x0) >> 3; x * 8 < c->wx + x1; x++) live(side ? e - p + 1 + modulo(x - e - 1, p) : e + modulo(x - e, p), r, side_c[side].c + n++);
            }
        }
    }
    if (!level) { /* a fixed part may be regular */
        Got g; int at = c->wx, n = 0; for (i = (at + x0) >> 3; (x = i * 8 - at) < x1; i++) {
            int a = x < x0 ? x0 - x : 0, b = x + 8 > x1 ? x1 - x : 8; if (!row_repeats(c, i, r, 1, &g)) break; draw_cell(out + x, a, b, &g, fy, col, grey); n++; }
        if (n) return 0;
    }
    if (!level) { /* a fixed part: stretch its edge if that is plain all the way down, else leave the backdrop */
        int lo, hi, b = 0; Got *g = side_c[side].c;
        if (side_c[side].rep && !c->was_rough[side]) {
            for (w = (c->wx + x0) >> 3; (x = w * 8 - c->wx) < x1; w++, g++) draw_cell(out + x, x < x0 ? x0 - x : 0, x + 8 > x1 ? x1 - x : 8, g, fy, col, grey);
            return 0;
        }
        if (g->known && !c->was_rough[side]) { pattern(g, fy, &lo, &hi); b = (lo & 1) | (hi & 1) << 1; if (b) b |= g->pal << 2; }
        else if (c->was_rough[side] && !c->was_rough[!side]) { /* a border right at this edge, but the other one is plain: the same colour goes round on this side */
            Got o; live((c->wx + (side ? (w_strip ? 8 : 0) : 255)) >> 3, r, &o); if (o.known && stretchable(&o)) { pattern(&o, fy, &lo, &hi); b = (lo & 1) | (hi & 1) << 1; if (b) b |= o.pal << 2; }
        }
        fill(out + x0, x1 - x0, col[nes.pal[b] & grey]); return 0;
    }
    for (i = 0; (x = (w + i) * 8 - c->wx) < x1; i++) {
        Got *g = side_c[side].c + i; int a = x < x0 ? x0 - x : 0, b = x + 8 > x1 ? x1 - x : 8;
        if (g->known) draw_cell(out + x, a, b, g, fy, col, grey); else fill(out + x + a, b - a, col[nes.pal[0] & grey]);
    }
    return 1;
}
static void draw_sprites(int x, int x1) { /* sprite pixels the console clipped; "behind" is judged by the colour, which is nearly always right */
    u32 *out = wide_screen + nes.line * (256 + 2*wide_margin) + wide_margin; const u32 *col = colours(); int grey = nes.mask & 1 ? 0x30 : 0x3F; u32 back = col[nes.pal[0] & grey];
    for (; x < x1; x++) if (spr_col[x] && (!(spr_flag[x] & 0x20) || out[x] == back)) out[x] = col[nes.pal[spr_col[x]] & grey];
}
/* With horizontal mirroring the palette block at the seam belongs to both edges, so one edge has wrong colours. A TV hid that; here it
   would sit well inside the picture, as would a sliver of a column that already belongs to the other edge. Redraw those cells when their real palette is known. */
static void fix_seam(Cam *c) {
    if (w_state.ctrl != nes.ctrl || w_state.mask != nes.mask || w_state.pfx != nes.pfx || memcmp(w_state.chr, nes.chr, sizeof nes.chr) || memcmp(w_state.pal, nes.pal, 32) || (mapper_id == 5 && memcmp(w_state.m5, &nes.m5, 64))) return; /* the game changed something in mid-line */
    int s = c->wx >> 3, f = c->wx & 7, y = c->wy + nes.line, r = y >> 3, i, n; const u32 *col = colours(); u32 *out = wide_screen + nes.line * (256 + 2*wide_margin) + wide_margin;
    if (fix_c.frame != w_frame || fix_c.w != s || fix_c.r != r || fix_c.gen != c->gen || fix_c.ver != w_ver) {
        fix_c.frame = w_frame; fix_c.w = s; fix_c.r = r; fix_c.gen = c->gen; fix_c.ver = w_ver;
        for (i = 0; i < 8; i++) {
            int w = i < 4 ? s + i : s + 25 + i, seam = i < 4 ? (w & ~3) <= s : (w & ~3) + 3 > s + 31; Got *g = fix_c.c + i, l; Seen *m = &seen[r & 127][w & 511]; g->known = 0;
            if (!seam || (!f && (w == s + 32 || !(s & 3)))) continue;
            int nr = modulo(r, 60), pr = nr % 30, pg = nt_page(((w >> 5) & 1) | (nr >= 30 ? 2 : 0)), sure = source_cell(c, w, r, g), old_tile = seam_taken(own[pg][pr * 32 + (w & 31)], c, w, r), old_pal = seam_taken(own_at[pg][(pr >> 2) * 8 | ((w >> 2) & 7)], c, w & ~3, r - (pr & 3));
            live(w, r, &l); if (!sure && m->key == KEY(c->gen, w, r) && m->sure) g->tile = m->tile, g->pal = m->pal, g->ext = m->ext, g->known = 1;
            else if (!sure && au_cell(c, w, r, g)) { if (g->tile == l.tile) sure = 1; else g->known = 0; }
            if (g->tile == l.tile ? g->pal == l.pal || !(sure || old_pal) : !old_tile) g->known = 0; /* only what is known to belong to the other edge */
        }
    }
    for (i = 0; i < 8; i++) if (fix_c.c[i].known) {
        int x = (i < 4 ? i : i + 25) * 8 - f, a = x < 0 ? -x : 0, b = x + 8 > 256 ? 256 - x : 8; if (!(w_mask0 & 2) && x + a < 8) a = 8 - x; if (a >= b) continue;
        draw_cell(out + x, a, b, fix_c.c + i, y & 7, col, nes.mask & 1 ? 0x30 : 0x3F);
        if (spr_any && (nes.mask & 16)) for (n = x + a; n < x + b; n++) if (spr_col[n] && (n > 7 || (nes.mask & 4))) { draw_sprites(n, n + 1); }
    }
}
/* Cells on the screen that the plug-in wants to look different (the rim of the ground at the start of a level, where the wide picture shows the ground going on). */
static struct { int frame, w, r, gen, any; u32 ver; Got c[33]; } mend_c;
static void mend(Cam *c) {
    int s = c->wx >> 3, f = c->wx & 7, y = c->wy + nes.line, r = y >> 3, i, n; u32 *out = wide_screen + nes.line * (256 + 2*wide_margin) + wide_margin;
    if (mend_c.frame != w_frame || mend_c.w != s || mend_c.r != r || mend_c.gen != c->gen || mend_c.ver != w_ver) {
        mend_c.frame = w_frame; mend_c.w = s; mend_c.r = r; mend_c.gen = c->gen; mend_c.ver = w_ver; mend_c.any = 0;
        for (i = 0; i < 33; i++) { int how = source_cell(c, s + i, r, mend_c.c + i); mend_c.any |= mend_c.c[i].known = how > 1 ? how : 0; }
    }
    if (mend_c.any) for (i = 0; i < 33; i++) if (mend_c.c[i].known) {
        int x = i * 8 - f, a = x < 0 ? -x : 0, b = x + 8 > 256 ? 256 - x : 8; if (a >= b) continue;
        draw_cell(out + x, a, b, mend_c.c + i, y & 7, colours(), nes.mask & 1 ? 0x30 : 0x3F);
        if (spr_any && (nes.mask & 16) && mend_c.c[i].known < 3) for (n = x + a; n < x + b; n++) if (spr_col[n] && (n > 7 || (nes.mask & 4))) draw_sprites(n, n + 1);
    }
}
static int scroll_now(int line, int *h, int *vy, int *mx, int *my) { /* reads the scroll off the video chip's address counter; 0 if it is somewhere odd */
    int v = nes.pv, cy = (v >> 5) & 31, p0 = nt_page(0), p1 = nt_page(1), p2 = nt_page(2), p3 = nt_page(3);
    *mx = p0 == p1 && p2 == p3 ? 256 : 512; *my = p0 == p2 && p1 == p3 ? 240 : 480;
    *h = ((v & 31) * 8 + (v >> 2 & 256) + nes.pfx) & (*mx - 1); *vy = modulo(cy * 8 + (v >> 12 & 7) + (v >> 11 & 1) * 240 - line, *my);
    return cy < 30;
}
static void wide_begin(void) { /* first dot of a visible line */
    int line = nes.line, h, vy, mx, my, k = NOCAM, raw;
    w_mask0 = nes.mask;
    if (RENDER) {
        w_lit = 1; if ((line & 15) == 8) for (int i = 1; i < 16 && !w_colour; i++) if ((i & 3) && palette[nes.pal[i] & 63] != palette[nes.pal[0] & 63]) w_colour = 1;
        if (w_flat < 8 && scroll_now(line, &h, &vy, &mx, &my)) {
            raw = mx | my << 10; k = line ? line_now[line - 1] : NOCAM;
            if (k == NOCAM || h != w_h || vy != w_vy || raw != w_raw || line_old[line] != line_old[line - 1]) k = cam_at(line, h, vy, mx, my);
            w_h = h; w_vy = vy; w_raw = raw;
        }
    }
    line_now[line] = (u8)k; if (!line) sp_show();
    if (k != NOCAM) {
        Cam *c = now + k; int y = c->wy + line; c->lines++;
        if (!(y & 7) || !line || line_now[line - 1] != k) row_now[modulo(y >> 3, 60)] = (u8)k;
        if (((y & 7) == 7 || line == 239) && (line > 3 ? c->lines > 3 && line_now[line - 3] == k : c->lines == line + 1) && (nes.mask & 8)) remember_row(c, line, y & 7); /* not where a split left a line or two of something else */
    }
    w_strip = RENDER && (nes.mask & 8) && !(nes.mask & 2); w_level = draw_side(0, k, -wide_margin, w_strip ? 8 : 0, w_strip);
    if (w_strip && k == NOCAM) w_strip = 0;
    if (w_level && now[k].mx == 256) { w_state.ctrl = nes.ctrl; w_state.mask = nes.mask; w_state.pfx = nes.pfx; memcpy(w_state.chr, nes.chr, sizeof nes.chr); memcpy(w_state.pal, nes.pal, 32); if (mapper_id == 5) memcpy(w_state.m5, &nes.m5, 64); }
}
static void wide_line(void) { /* the last visible dot has been drawn; the address counter is still 32 columns on */
    int line = nes.line, skip = w_strip ? 8 : 0, h, vy, mx, my, k = line_now[line]; u32 *out = wide_screen + line * (256 + 2*wide_margin) + wide_margin;
    memcpy(out + skip, screen + line * 256 + skip, (256 - skip) * 4);
    if (RENDER && k != NOCAM && scroll_now(line, &h, &vy, &mx, &my)) { /* a split in mid-line: the right side already belongs to what follows */
        int d; h = (h + 256) & (mx - 1); d = around(h - now[k].h, now[k].mx); if (d >= 8 || d <= -8 || mx != now[k].mx || my != now[k].my) k = cam_at(line < 239 ? line + 1 : line, h, vy, mx, my);
    }
    draw_side(1, k, 256, 256 + wide_margin, 0);
    if (RENDER && !w_level && line && (line_now[line] == NOCAM || k == NOCAM || k != line_now[line])) { /* the odd line at a split: if it is one plain colour, so are its sides */
        int x = 9; while (x < 256 && out[x] == out[8]) x++;
        if (x == 256) { fill(out - wide_margin, wide_margin + ((nes.mask & 2) ? 0 : 8), out[8]); fill(out + 256, wide_margin, out[8]); }
    }
    if (w_level && now[line_now[line]].mx == 256 && RENDER) fix_seam(now + line_now[line]);
    source_line(out);
    if (w_level && RENDER && src_on && now[line_now[line]].gen == src_gen) mend(now + line_now[line]);
    if (w_level && RENDER && (nes.mask & 16)) gh_draw(out, skip);
    if (spr_any && (nes.mask & 16)) { if (w_level && !(w_mask0 & 4)) draw_sprites(0, 8); draw_sprites(256, wide_margin < 8 ? 256 + wide_margin : 264); }
}
static void check_source(void) { src_first = -1; /* If the main camera isn't in the reader's level, another may be: a strip of water that moves by itself can look more like a level than the level at rest */
    src_gen = 0; if (!src_on) return; if (main_cam < n_old && place_source(old + main_cam)) return;
    for (int k = 0; k < n_old; k++) if (old[k].lines >= 40 && place_source(old + k)) { main_cam = k; return; }
}
static void wide_frame(void) { /* line 241: the picture is complete */
    int i, most = 0; Cam *t;
    w_flat = !w_lit ? w_flat : w_colour ? 0 : w_flat + 1;
    if (w_flat == 8) { wide_cut(); if (!w_loading) w_loading = 1, w_load_from = w_frame; } /* faded to a single colour: as good as switched off */
    if (!w_lit) { if (++w_dark == 3) wide_cut(), gh_gone(); }
    if (w_dark >= 3 || w_flat >= 8) w_after_load = 1;
    if (w_lit && w_flat < 8) {
        t = old; old = now; now = t; n_old = n_now; memcpy(line_old, line_now, 240); memcpy(row_old, row_now, 60); main_cam = NOCAM;
        for (i = 0; i < n_old; i++) {
            Cam *c = old + i; int score = c->lines * (c->hi - c->lo >= PROVEN ? 5 : 1); /* what scrolls, but not a strip of water swaying to and fro */ if (score > most) most = score, main_cam = i;
            if (c->still > 60 && c->hi - c->lo >= PROVEN) for (int j = 0; j < n_old; j++) if (old[j].gen == c->gen && old[j].still < 20) { c->lo = c->hi = c->wx; break; } /* a bar that appeared on a moving picture */
            if (c->changed > 100 && c->changed > c->lines * 4 / 3) { c->gen = new_gen(); c->lo = c->hi = c->wx; c->changed = 0; c->load = NEVER; c->from = NOCAM; } /* a third of it rewritten within moments */
        }
        w_dark = 0; w_after_load = 0; if (line_now[239] != NOCAM || line_now[200] != NOCAM) w_loading = 0;
    }
    n_claims = n_now = 0; memset(line_now, NOCAM, 240); memset(row_now, NOCAM, 60); w_lit = w_colour = 0; if (++w_frame >= 1 << 20) w_frame = 1;
    src_on = source_ready(); check_source();
}
void wide_where(int *o) { /* for the tests: place of the main camera in the last picture, its first line and number of lines, generation, whether it is known to scroll, and the reader */
    Cam *c = main_cam < n_old ? old + main_cam : 0; int top = 0, last = -1; for (int y = 0; c && y < 240; y++) if (line_old[y] == main_cam) { if (last < 0) top = y; last = y; }
    o[0] = c ? c->wx : 0; o[1] = c ? c->wy : 0; o[2] = top; o[3] = last - top + 1; o[4] = c ? c->gen : 0; o[5] = c && (c->hi - c->lo >= PROVEN || src_gen == c->gen || au_is_level(c->gen, top + (last - top) / 2)); o[6] = src_on && src_gen;
}
static void wide_cams(FILE *f) {
    fprintf(f, "reader %d %d %d,%d, loading %d dark %d flat %d\n", src_on, src_gen, src_off, src_row, w_loading, w_dark, w_flat);
    for (int i = 0; i < n_old; i++) fprintf(f, "camera %d: lines %d+%d scroll %d,%d of %d,%d world %d,%d moved %d-%d since drawing %d-%d still %d dir %d generation %d load %d changed %d\n", i, old[i].top, old[i].lines, old[i].h, old[i].vy, old[i].mx, old[i].my, old[i].wx, old[i].wy, old[i].lo, old[i].hi, old[i].qlo, old[i].qhi, old[i].still, old[i].dir, old[i].gen, old[i].load, old[i].changed);
}
void wide_report(FILE *f) { /* for the bug report */
    int w = 256 + 2*wide_margin; fprintf(f, "wide picture, %d more on each side; ", wide_margin); wide_cams(f);
    for (int y = 0; y < 240; y++) { u32 *p = wide_screen + y * w; for (int x = 0; x < w; ) { int n = 1; while (x + n < w && p[x + n] == p[x]) n++; fprintf(f, "%d:%06X ", n, p[x] & 0xFFFFFF); x += n; } fprintf(f, "\n"); }
}
