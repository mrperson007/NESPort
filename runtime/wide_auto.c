/* Widescreen for games without a plug-in: finding out by trying. Included by hw.c.

   A copy of the machine is cheap to run when nothing of its picture and sound is wanted (some 50 microseconds a frame), so a few such
   frames are run between two real ones, and the copy is thrown away afterwards. The real machine never notices. A copy is used as
     a scout   nothing is touched but the buttons: it walks on, jumping now and then. What scrolls onto its screen is the level.
     a push    the camera itself is moved, 8 pixels a frame, so the game's own routines load the columns to come, whatever is in the way.
   The place of a copy's picture is followed line by line from the real one, so every cell gets the same world position the cameras in
   wide.c use. A picture is only believed while nearly all of it agrees with what is known already (the copy may have died or left).

   The camera is found by watching a scout: bytes of RAM that have moved exactly like the scroll for a while, and the bytes that went up
   or down by one just when those wrapped round. Which of them to push together is tried out, and the winner must reproduce what the
   scout saw beyond the screen. Later every pushed cell is compared again when the real screen gets there; if that goes wrong, no more pushing.
   A picture counts as a level only if it can be scrolled sideways by ordinary play, and pushes never go to a side play hasn't gone to. */
typedef struct { u32 key; u8 tile, pal, ext, how; } Ahead; /* how: seen by 1 a scout, 2 a push, 3 a scout, and it changes */
typedef struct { int ok, h, vy, mx, my, wx, wy, gen, x0; } AuLine;
typedef struct { short at, travel; int wraps; u32 hi[64]; } AuByte;
typedef struct { u8 p1[2048], p2[2048]; short travel[2048]; u8 stops[2048]; int have, h; } AuWatch;
enum { AU_NONE, AU_SCOUT, AU_PUSH, AU_TRY, AU_VIEW };
#define AU_BYTES 12
#define AU_BATCH 6    /* pictures of a copy between two real ones */
#define AU_SPEED 8
#ifdef AU_TRACE
#define TR(...) printf(__VA_ARGS__)
#else
#define TR(...) (void)0
#endif
static Ahead ahead[128][512];
static AuLine al[240];                       /* the lines of the copy's picture */
static NES au_st;                            /* the copy, while it waits for its next turn */
static AuWatch au_seen; static AuByte ab[AU_BYTES]; static int n_ab;
static struct { int job, dir, left, x0, last_x, prev_x, px, holes, cut, idle, gen, frames, set_no; } au; /* the copy's present errand */
static struct { int gen, since, x0, lo, hi, wy, wlo, whi, reach[2], tried[2], wait[2], fails[2], ends[2], far0; } ag; /* the level: range the camera covered in ordinary play, how far each side is known, when to try again */
static struct { u16 at[4]; int n; AuByte b[4]; int proven, bad, good, tries, hold, same[8], other[8], pace, paces, next; } ap; /* the bytes to push */
static struct { int w, r; Got g; } an[1200]; static int n_an, au_missed, au_same, au_differ, au_far_same, au_far_differ, au_mid, au_run_n; static u16 au_pc; static u8 au_goes[240]; /* lines that went along when a scout moved the level: a bar may still have the same scroll at the start */
static int au_off, au_beat = 48, au_tall; /* lines of the level's part of the picture */

static struct { int n; AuByte b[4]; int pc, s, page, found, good, bad, tries, hold, runs, set; u32 bad_sets; } sv; /* what to move, and where */
static NES sp_base, sp_there; static u8 sp_ref[256]; static int sp_ref_h;
static struct { int on, set, t, best, at, till, set_best, sum, runs; } sq; /* the search */
typedef struct { int pc, s, page, met, times; } SpPlace; static SpPlace sp_place[48]; static int n_place;
typedef struct { int ok, h[2], f; u8 oam[2][256]; } SpView; static SpView sp_view[2]; /* made for the next picture and the one after */
static int sq_moving, sq_check, sq_wait;
static void au_forget(void) { sq.on = sq_check = 0; sp_view[0].ok = sp_view[1].ok = 0; au.job = AU_NONE; memset(&ag, 0, sizeof ag); memset(au_goes, 0, sizeof au_goes); au_seen.have = 0; }
static void au_reset(int power) { au_forget(); if (power) { char *e = getenv("NESPORT_NOAUTO"); au_off = e && atoi(e); memset(&ap, 0, sizeof ap); memset(&sv, 0, sizeof sv); n_ab = 0; memset(&au_seen, 0, sizeof au_seen); } }
static void au_dma(void) {}
static short au_wrote_at[4][0x400]; /* where the copy's screen was (in cells) when it wrote this nametable byte */
static void au_wrote(u16 a) { if (au.job == AU_VIEW) return; au_wrote_at[nt_page((a >> 10) & 3)][a & 0x3FF] = (short)(al[au_mid].wx >> 3); }
static int au_meant(u32 own_, int at, Cam *k, int w, int r) { return (at && abs(w - at - 16) <= (k->mx == 256 ? 22 : 40)) || is_for(own_, k, w, r); } /* drawn for this place, not left over from something else */

static int sp_mid; static struct { int pass, done, h; u8 oam[256]; int single; } sp; /* a side view being made: the second picture from now shows what is drawn next */
/* ---- the copy's picture */
static void au_line(void) { /* start of a visible line on a copy */
    int y = nes.line, h, vy, mx, my, dx, dy, i; AuLine *l = al + y;
    if (au.job == AU_VIEW) { if (y == sp_mid && RENDER && scroll_now(y, &h, &vy, &mx, &my) && ++sp.pass == 2) sp.h = h, memcpy(sp.oam, nes.oam, 256), sp.done = 1, gh_end = 0, nes.next_event = 0; return; }
    if (!RENDER) { if (y == au_mid) l->ok = 0; return; }
    if (!l->ok) return;
    if (!scroll_now(y, &h, &vy, &mx, &my) || mx != l->mx || my != l->my) { l->ok = 0; return; }
    dx = around(h - l->h, au.job == AU_SCOUT ? mx : 256); /* a push doesn't always get the nametable bit right, which some games keep apart; what is drawn where is right all the same */ dy = arounds(vy - l->vy, my); if (abs(dx) > 24 || abs(dy) > 24) { l->ok = 0; return; }
    l->h = h; l->vy = vy; l->wx += dx; l->wy += dy; if (y == au_mid) { if (l->wy < ag.wlo) ag.wlo = l->wy; if (l->wy > ag.whi) ag.whi = l->wy; }
    if (((l->wy + y) & 7) != 7 || y < 7 || l->gen != au.gen || !(nes.mask & 8)) return;
    for (i = 1; i < 8; i++) if (!l[-i].ok || l[-i].wx != l->wx || l[-i].wy != l->wy || l[-i].gen != l->gen) return;
    int r = (l->wy + y) >> 3, s = l->wx >> 3, narrow = mx == 256, nr = modulo(r, 60), pr = nr % 30; Cam *cam = old + main_cam;
    if (my == 240 && ag.whi - ag.wlo + au_tall > 240 && (y < 32 || y > 207)) return; /* top and bottom share video memory */
    for (i = 5; i < 27; i++) { /* not quite up to the edges: tiles and palettes may arrive one after the other */
        int lazy, w = s + i, b = w & ~3, k, pg = nt_page(((w >> 5) & 1) | (nr >= 30 ? 2 : 0)), o = pr * 32 + (w & 31), o2 = 0x3C0 | (pr >> 2) * 8 | ((w >> 2) & 7); Got g; Seen *m = &seen[r & 127][w & 511]; Ahead *a = &ahead[r & 127][w & 511]; u32 key = KEY(l->gen, w, r);
        if (narrow && (b <= s || b + 3 >= s + 31)) continue;
        lazy = 0;
        if (au.job != AU_SCOUT) {
            if (!au_meant(own[pg][o], au_wrote_at[pg][o], cam, w, r)) { au_missed++; continue; }
            if (!au_meant(own_at[pg][o2 & 63], au_wrote_at[pg][o2], cam, b, r - (pr & 3)) && tiles_since_at < 600) { lazy = 1 + (pr >> 2); if (au.job == AU_PUSH && (ap.same[pr >> 2] < 16 || ap.other[pr >> 2])) { au_missed++; continue; } } /* some games leave out palettes that never change */
        }
        live(w, r, &g); if (lazy && au.job == AU_TRY && a->key == key && a->how == 1) { if (a->pal == g.pal) ap.same[lazy - 1]++; else ap.other[lazy - 1]++; }
        if (m->key == key && m->sure) { if (m->tile == g.tile && m->pal == g.pal) au_same++; else au_differ++; continue; }
        if (a->key == key) { k = a->tile == g.tile && a->pal == g.pal; if (k) au_same++; else if (a->how != 3) au_differ++;
            if (a->how == 1) { if (k) au_far_same++; else if (au.job == AU_SCOUT) a->how = 3; else au_far_differ++; }
            if (k || a->how != 2) continue;
        }
        if (n_an < LEN(an)) an[n_an].w = w, an[n_an].r = r, an[n_an++].g = g;
    }
}
static void au_picture(void) { /* a picture of the copy is complete: is it still our level? */
    AuLine *l = al + au_mid; int how = au.job == AU_SCOUT ? 1 : 2, x = l->wx;
    int back = how == 2 && l->mx == 256 && (x - au.prev_x) * au.dir < au.px - 1; au.prev_x = x; /* the game itself goes the other way: with one screen of memory a new column could be meant for either edge */
    if (au.job == AU_PUSH && au_far_differ > 12 && au_far_differ * 25 > au_far_same) au.left = 0, au.holes = 1, n_an = 0, ap.bad += 10; /* a scout saw something else there */
    if (back && au.frames < 2) n_an = 0; /* it takes a moment to set off */
    if (!l->ok || (back && au.frames > 1) || au_differ * 8 > au_same + au_differ || au_same < 60) { au.left = 0; au.cut = 1; n_an = 0; }
    else if (au.job != AU_TRY) {
        for (int i = 0; i < n_an; i++) { Ahead *a = &ahead[an[i].r & 127][an[i].w & 511]; a->key = KEY(au.gen, an[i].w, an[i].r); a->tile = an[i].g.tile; a->pal = an[i].g.pal; a->ext = an[i].g.ext; a->how = (u8)how; }
        if (how == 1) {
            if (x < ag.lo) ag.lo = x; if (x > ag.hi) ag.hi = x;
            if (abs(x - au.x0) >= PROVEN) for (int y = 0; y < 240; y++) if (al[y].ok && al[y].gen == au.gen) au_goes[y] = al[y].wx - al[y].x0 == x - au.x0;
        }
        { int d = au.dir > 0, e = d ? x + 216 : x + 40; if ((d ? e > ag.reach[1] : e < ag.reach[0]) && !au_missed) ag.reach[d] = e, ag.ends[d] = 0; }
    }
    if ((x - au.last_x) * au.dir > 0) au.last_x = x, au.idle = 0; else au.idle++;
    if (au.job == AU_PUSH && au_missed > 100) au.holes = 1, au.left = 0;
    n_an = 0; au_same = au_differ = au_missed = 0;
}

/* ---- which bytes hold the camera */
static void au_watch(int h, int good) { /* once a picture of a scout; h: the level's scroll in it. What the RAM holds now is the next picture's camera, so look at the last change. */
    AuWatch *q = &au_seen; int dh = around(h - q->h, 256), a, k, i; const u8 *v = nes.ram; static u32 z[64], p[64], m[64];
    if (q->have > 1 && good) {
        memset(z, 0, sizeof z); memset(p, 0, sizeof p); memset(m, 0, sizeof m);
        for (a = 0; a < 2048; a++) {
            int d = (u8)(v[a] - q->p1[a]); u32 bit = 1u << (a & 31); if (!d) z[a >> 5] |= bit; else if (d == 1) p[a >> 5] |= bit; else if (d == 255) m[a >> 5] |= bit;
            if ((u8)(q->p1[a] - q->p2[a]) != (u8)dh) { if (q->travel[a] >= 24) for (i = 0; i < n_ab; i++) if (ab[i].at == a) ab[i] = ab[--n_ab]; q->travel[a] = 0; q->stops[a] = 0; }
            else if (dh) { if (q->travel[a] < 30000) q->travel[a] += abs(dh); }
            else if (q->stops[a] < 255) q->stops[a]++;
        }
        for (a = 0; a < 2048 && dh; a++) if (q->travel[a] >= 24 && n_ab < AU_BYTES) { for (i = 0; i < n_ab && ab[i].at != a; i++) ; if (i == n_ab) { ab[n_ab].at = (short)a; ab[n_ab].wraps = 0; memset(ab[n_ab++].hi, 255, 256); } }
        for (i = 0; i < n_ab; i++) { int was = q->p1[ab[i].at], is = v[ab[i].at], d = (s8)(is - was), wrap = is - was != d; u32 *b = wrap ? (d > 0 ? p : m) : z; ab[i].wraps += wrap; ab[i].travel = q->travel[ab[i].at]; for (k = 0; k < 64; k++) ab[i].hi[k] &= b[k]; }
    }
    memcpy(q->p2, q->p1, 2048); memcpy(q->p1, v, 2048); q->h = h; if (q->have < 2) q->have++;
}
static int au_move(AuByte *b, int n, int px) { /* moves the camera; 0 if the bytes that count its screens would have to change and aren't known */
    u32 add[2][64]; int i, k, a; memset(add, 0, sizeof add);
    for (i = 0; i < n; i++) {
        int v = nes.ram[b[i].at] + px, c = v < 0 ? 0 : v > 255 ? 1 : -1; if (c >= 0) { if (!b[i].wraps) return 0; for (k = 0; k < 64; k++) add[c][k] |= b[i].hi[k]; }
        nes.ram[b[i].at] = (u8)v;
    }
    for (k = 0; k < 2; k++) for (a = 0; a < 2048; a++) if (add[k][a >> 5] >> (a & 31) & 1) nes.ram[a] += k ? 1 : 255; /* once each, though two of the bytes may share it */
    return 1;
}
static int au_shift(void) { /* moves the camera on; 0 if it can't be moved any further */
    for (int i = 0; i < ap.n && au.dir < 0; i++) if (nes.ram[ap.b[i].at] < au.px && ap.b[i].wraps) for (int a = 0; a < 2048; a++) if (ap.b[i].hi[a >> 5] >> (a & 31) & 1 && !nes.ram[a]) return 0; /* the very start */
    return au_move(ap.b, ap.n, au.dir * au.px);
}
static u64 sp_until; static int sp_step(u16 pc);
static void au_learnt(AuByte *b, int n) { for (int i = 0; i < n; i++) if (!b[i].wraps) for (int k = 0; k < n_ab; k++) if (ab[k].at == b[i].at) b[i] = ab[k]; }
static int au_choose(void) { /* the next combination of candidates to try; 0 when there are no more */
    int no = ++au.set_no, i, set = no == 1 ? (1 << n_ab) - 1 : no - 1; if (!n_ab || no > 40 || set >= 1 << n_ab) return 0;
    ap.n = 0; for (i = 0; i < n_ab && ap.n < 4; i++) if (set >> i & 1) ap.b[ap.n++] = ab[i];
    return 1;
}

/* ---- running it */
static int au_stop(u16 pc) { /* the copy has finished a picture, or used up its time */
    if (au.job == AU_VIEW) {
        frame_ready = 0; if (nes.cyc < gh_end) return 0;
        if (sp.single && !sp.done && nes.cyc < sp_until) { if (!sp_step(pc)) return 0; } /* instruction by instruction */
        gh_dead = 1; au_pc = pc; nes.pc = pc; return 1;
    }
    if (nes.cyc >= gh_end) gh_dead = 1, au.left = 0;
    if (frame_ready) {
        frame_ready = 0; if (au.job == AU_SCOUT) au_watch(al[au_mid].h, al[au_mid].ok);
        au_picture(); au.frames++; if (au.left > 0) au.left--;
        if (au.job == AU_SCOUT) nes.joy[0] = (u8)((au.dir > 0 ? 128 : 64) | (au.frames % au_beat >= au_beat / 2 ? 1 : 0)); else { nes.joy[0] = 0; if (au.left && !au_shift()) au.left = 0, au.cut = 1; }
        if (!--au_run_n || !au.left) gh_dead = 1;
    }
    nes.pc = pc; if (gh_dead) { au_pc = pc; return 1; } return 0;
}
static void au_run(int frames) { /* goes on with the errand for so many pictures */
    int d = depth, q = want_quit; memcpy(&gh_save, &nes, sizeof nes); memcpy(&nes, &au_st, sizeof nes);
    ghosting = 2; gh_dead = 0; au_run_n = frames; gh_end = nes.cyc + (no_slowdown ? 100000 : 40000) * (u64)frames; nes.next_event = 0;
    while (!gh_dead && !want_quit) dispatch();
    if (want_quit) au.left = 0;
    ghosting = 0; frame_ready = 0; clear_sprites(); depth = d; want_quit = q; nes.pc = au_pc; memcpy(&au_st, &nes, sizeof nes); memcpy(&nes, &gh_save, sizeof nes);
}
static void au_start(int job, int dir, int left) {
    Cam *c = old + main_cam; memcpy(&au_st, &nes, sizeof nes); au_st.dm.left = au_st.dm.want = au_st.dm.start = 0; au_st.fr_irqoff = 1; au_st.irq_frame = au_st.irq_dmc = 0;
    int top = -1, last = -1; for (int y = 0; y < 240; y++) { int k = line_old[y]; if (k == NOCAM || k >= n_old) { al[y].ok = 0; continue; } Cam *q = old + k; AuLine l = {1, q->h, q->vy, q->mx, q->my, q->wx, q->wy, q->gen, q->wx}; al[y] = l; if (k == main_cam) { if (top < 0) top = y; last = y; } }
    au_tall = last - top + 1; au_mid = top + (last - top) / 2; if (line_old[au_mid] != main_cam) au_mid = top;
    TR("%d: start %d dir %d left %d, x %d range %d %d reach %d %d\n", w_frame, job, dir, left, c->wx, ag.lo, ag.hi, ag.reach[0], ag.reach[1]);
    au.job = job; au.px = AU_SPEED; au.holes = au.cut = 0; au.dir = dir; au.left = left; au.x0 = au.last_x = au.prev_x = c->wx; au.idle = 0; au.gen = c->gen; au.frames = 0; memset(au_wrote_at, 0, sizeof au_wrote_at); n_an = au_same = au_differ = au_far_same = au_far_differ = 0; if (job == AU_SCOUT) au_seen.have = 0;
}
static int au_is_level(int gen, int line) { return gen == ag.gen && au_goes[line]; }
static int au_cell(Cam *k, int w, int r, Got *g) {
    Ahead *a = &ahead[r & 127][w & 511]; if (a->key != KEY(k->gen, w, r) || (a->how == 2 && !ap.proven)) return 0;
    g->tile = a->tile; g->pal = a->pal; g->ext = a->ext; g->known = 1; return 1;
}
/* Where play can't scroll any further the level most likely ends. Its rows go on past that if they are regular near there: a short
   pattern over and over; the others with the plain cell the picture has most of, usually the sky. Drawing out half a tree would look worse. */
static int ag_gen(void) { return ag.gen; }
static int au_ends(Cam *k, int side) { return k->gen == ag.gen && ag.ends[side]; }
static Got *au_sky(Cam *k) { /* the plain cell this picture has most of */
    static Got best; static int gen, at; int i, r, s = k->wx >> 3, n = 0, most = 40; struct { Got g; int n; } t[16]; if (gen == k->gen && w_frame - at < 120 && w_frame >= at) return &best;
    gen = k->gen; at = w_frame; best.known = 0;
    for (r = (k->wy + k->was_top + 7) >> 3; r * 8 + 8 <= k->wy + k->was_top + k->was_lines; r++) for (i = 2; i < 30; i++) {
        Got g; int j; live(s + i, r, &g); for (j = 0; j < n && (t[j].g.tile != g.tile || t[j].g.pal != g.pal || t[j].g.ext != g.ext); j++) ;
        if (j == n) { if (n == 16 || !solid(&g)) continue; t[n].g = g; t[n++].n = 0; } t[j].n++;
    }
    for (i = 0; i < n; i++) if (t[i].n > most) most = t[i].n, best = t[i].g;
    return &best;
}
static void au_beyond(Cam *k, int w, int r, int side, Got *g) {
    static struct { int frame, r, side, gen, wx, at, p; Got c[16]; } e; int s = k->wx >> 3, i, j, p, d = side ? -1 : 1;
    if (e.frame != w_frame || e.r != r || e.side != side || e.gen != k->gen || e.wx != k->wx) { /* the last 16 cells known in this row */
        e.frame = w_frame; e.r = r; e.side = side; e.gen = k->gen; e.wx = k->wx; e.p = 0; e.at = side ? s + 30 : s + 2;
        for (i = 1; i < WIDE_MAX / 8 + 2; i++) { Got t; t.known = 0; find_cell(k, e.at - d, r, 0, &t); if (!t.known) break; e.at -= d; }
        for (i = 0; i < 16; i++) { int q = e.at + i * d; e.c[i].known = 0; if (q >= s + 2 && q <= s + 30) live(q, r, e.c + i); else find_cell(k, q, r, 0, e.c + i); if (!e.c[i].known) return; }
#define SAME(a, b) (e.c[a].tile == e.c[b].tile && e.c[a].pal == e.c[b].pal)
        for (p = 1; p <= 4; p++) { for (i = 0; i + p < 12 && SAME(i, i + p); i++) ; if (i + p == 12) break; }
        if (p <= 4) e.p = p;
        else { Got *q = au_sky(k); if (q->known) e.c[0] = *q, e.p = 1; }
    }
    if (e.p && (side ? w > e.at : w < e.at)) *g = e.c[modulo((w - e.at) * d, e.p)];
}
static void au_check(u32 key, int w, int r, const Got *g) { /* a cell has come onto the real screen: was it foretold? */
    Ahead *a = &ahead[r & 127][w & 511]; if (a->key != key) return;
    if (a->how == 2) { if (a->tile == g->tile && a->pal == g->pal) ap.good++; else ap.bad++; if (ap.good + ap.bad > 800) ap.good /= 2, ap.bad /= 2; }
    a->key = 0;
}
static int au_covers(Cam *k, int w) { return k->gen == ag.gen && w * 8 >= ag.reach[0] && w * 8 < ag.reach[1] - 8 && ag.hi - ag.lo >= PROVEN; }
/* ---- things beside the screen
   Somewhere in each frame's work the camera is settled and the game goes on to draw its things. If only the camera is moved on a copy
   exactly there, everything that belongs to the level is drawn that much further over, and what was beside the screen is now on it.
   That place is found by trying: from one frozen moment, move each likely byte at many points of the frame, and see what became of the
   sprites. The best is where most of them moved by just that much and none went anywhere else; it is remembered as the place in the program (and
   depth of the stack) nearest the top level. Then every frame the copy is stopped there, moved to each side, and run on. Sprites that did
   not move belong to the screen. Everything is compared with the real picture afterwards, before it is trusted and ever after. */
static void au_middle(void) { int top = -1, last = -1; for (int y = 0; y < 240; y++) if (line_old[y] == main_cam) { if (top < 0) top = y; last = y; } sp_mid = top + (last - top) / 2; if (line_old[sp_mid] != main_cam) sp_mid = top; }
static int sp_step(u16 pc) {
    if (sp.single == 1) return pc == sv.pc && nes.s == sv.s && (pc < 0x8000 || nes.page[(pc >> 13) & 3] == sv.page);
    int page = pc < 0x8000 ? 0 : nes.page[(pc >> 13) & 3], i, low = 0; SpPlace *q = sp_place;
    for (i = 0; i < n_place; i++) if (q[i].pc == pc && q[i].s == nes.s && q[i].page == page) { q[i].met |= 1; return 0; }
    if (sp.single == 3) return 0; /* only looking which of them it comes by */
    if (n_place < LEN(sp_place)) i = n_place++; else { for (i = 1; i < n_place; i++) if (q[i].s < q[low].s) low = i; if (q[low].s >= nes.s) return 0; memmove(q + low, q + low + 1, (n_place - low - 1) * sizeof *q); i = n_place - 1; }
    q[i].pc = pc; q[i].s = nes.s; q[i].page = page; q[i].met = 0; q[i].times = 0; return 0; /* in the order it comes by; those of the highest level are kept */
}
static int sp_go(int single, u64 from, u64 till) { /* runs what is in nes up to a moment, a place, or the picture */
    int d = depth, q = want_quit, ok; ghosting = 2; gh_dead = 0; sp.single = single; gh_end = from; sp_until = till; nes.next_event = 0;
    while (!gh_dead && !want_quit) dispatch();
    ok = !want_quit; ghosting = 0; frame_ready = 0; clear_sprites(); depth = d; want_quit = q; if (ok) nes.pc = au_pc; return ok;
}
static void sp_ready(void) { nes.dm.left = nes.dm.want = nes.dm.start = 0; nes.fr_irqoff = 1; nes.irq_frame = nes.irq_dmc = 0; sp.pass = sp.done = 0; }
static int sp_finish(void) { return sp_go(0, nes.cyc + 90000, 0) && sp.done; }
static int sp_same(const u8 *a, const u8 *b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; }
static int sp_compare(const u8 *ref, const u8 *v, int px, int *lost) { /* sprites that moved along; lost: that did something else */
    int moved = 0, i, k; *lost = 0;
    for (i = 0; i < 256; i += 4) if (ref[i] < 0xEF) {
        int m = 0, f = 0, x = ref[i + 3] - px; for (k = 0; k < 256; k += 4) if (sp_same(ref + i, v + k)) { if (v[k + 3] == ref[i + 3]) f = 1; if (v[k + 3] == x) m = 1; }
        if (m) moved++; else if (!f && x >= 0 && x < 249) ++*lost;
    }
    return moved;
}
static int sp_set(int no) { /* all of them, one byte, pairs */
    int i, k; sv.n = 0; if (!no--) { for (i = 0; i < n_ab && i < 4; i++) sv.b[sv.n++] = ab[i]; return n_ab > 0; }
    if (no < n_ab) { sv.b[sv.n++] = ab[no]; return 1; } no -= n_ab;
    for (i = 0; i < n_ab; i++) for (k = i + 1; k < n_ab; k++) if (!no--) { sv.b[0] = ab[i]; sv.b[1] = ab[k]; sv.n = 2; return 1; }
    return 0;
}
static int sp_score(int t, int single) { /* from the frozen moment: how good is it to move the camera at this time or place? */
    int sum = 0, side, lost;
    for (side = 1; side >= 0; side--) {
        int px = side ? wide_margin + 16 : -wide_margin - 16; memcpy(&nes, &sp_base, sizeof nes); sp_ready();
        if (!sp_go(single, nes.cyc + (single ? 0 : t), nes.cyc + 29000) || sp.done || !au_move(sv.b, sv.n, px)) continue;
        if (!sp_finish() || around(sp.h - sp_ref_h, 256) != px) { if (side) return 0; continue; }
        sum += sp_compare(sp_ref, sp.oam, px, &lost) * 4 - lost * 6;
    }
    return sum;
}
static void sp_search(void) { /* a part of the search */
    enum { STEP = 700, RUNS = 5 }; int i, n; memcpy(&gh_save, &nes, sizeof nes);
    if (!sq.on) {
        for (i = n = 0; i < 256; i += 4) n += nes.oam[i] < 0xE0 && nes.oam[i + 3] < 0xF8;
        if ((old + main_cam)->still) sq_moving = 0; else sq_moving++;
        int wraps = 0, h = (old + main_cam)->h & 255; for (i = 0; i < n_ab; i++) wraps += ab[i].wraps > 0;
        if (n < 6 || sq_moving < 8 || (++sq_wait < 1500 && (!wraps || (h < 156 && (h > 100 || (old + main_cam)->wx - ag.lo < 200))))) return; /* ... and one of the two moves should go through a change of the high byte */
        sq_wait = 0;
        TR("%d: search at %d:", w_frame, h); for (i = 0; i < n_ab; i++) { TR(" %03X(%d:", ab[i].at, ab[i].wraps); for (int a = 0; a < 2048 && ab[i].wraps; a++) if (ab[i].hi[a >> 5] >> (a & 31) & 1) TR(" %03X", a); TR(")"); } TR("\n"); /* with the camera standing still there's no telling when it is settled */
        memset(&sq, 0, sizeof sq); sq.on = 1; while (sv.bad_sets >> sq.set & 1) sq.set++; memcpy(&sp_base, &nes, sizeof nes); sp_ready();
        if (!sp_finish()) sq.on = 0; else { sp_ref_h = sp.h; memcpy(sp_ref, sp.oam, 256); if (!sp_set(sq.set)) sq.on = 0; }
        memcpy(&nes, &gh_save, sizeof nes); if (!sq.on) sv.hold = w_frame + 60; return;
    }
    for (i = 0; i < RUNS && sq.on; i++) {
        n = sp_score(sq.t, 0); if (n > sq.best) sq.best = n, sq.at = sq.till = sq.t, sq.set_best = sq.set; else if (n == sq.best && sq.set == sq.set_best && sq.till == sq.t - STEP) sq.till = sq.t;
        sq.t += STEP; if (sq.t > 27000) { sq.t = 0; do sq.set++; while (sq.set <= 24 && sv.bad_sets >> sq.set & 1); if (sq.set > 24 || !sp_set(sq.set)) sq.on = 0; }
    }
    if (!sq.on) { /* all tried */
        sv.found = 0; sv.tries++; sv.hold = w_frame + 200; TR("%d: views: best %d with set %d at %d..%d\n", w_frame, sq.best, sq.set_best, sq.at, sq.till);
        if (sq.best >= 16) {
            sp_set(sq.set_best); sv.set = sq.set_best; memcpy(&nes, &sp_base, sizeof nes); sp_ready(); n_place = 0; sq_check = 8; sp_go(2, nes.cyc + sq.at, nes.cyc + sq.at + (sq.till > sq.at ? sq.till - sq.at : 200));
        }
    }
    memcpy(&nes, &gh_save, sizeof nes);
}
static void sp_choose(void) { /* of the places found, take the first that every frame comes by */
    int i, n; memcpy(&gh_save, &nes, sizeof nes); for (i = 0; i < n_place; i++) sp_place[i].met = 0;
    sp_ready(); sp_go(3, nes.cyc, nes.cyc + 29000); for (i = 0; i < n_place; i++) sp_place[i].times += sp_place[i].met;
    if (!--sq_check) for (n = 8; n > 6 && !sv.found; n--) for (i = 0; i < n_place && !sv.found; i++) if (sp_place[i].times == n) {
        sv.pc = sp_place[i].pc; sv.s = sp_place[i].s; sv.page = sp_place[i].page; int k = sp_score(0, 1); TR("  at %04X stack %02X page %d: %d of %d\n", sv.pc, sv.s, sv.page, k, sq.best);
        if (k >= sq.best - 4) sv.found = 1, sv.good = sv.bad = 0;
    }
    memcpy(&nes, &gh_save, sizeof nes);
}
static int sp_trusted(void) { return sv.found && sv.good >= 6 && sv.bad * 4 < sv.good; }
static void sp_make(void) { /* both side views of the picture after the next */
    SpView *v = sp_view + ((w_frame + 1) & 1); memcpy(&gh_save, &nes, sizeof nes); v->ok = 0; v->f = w_frame + 1; sp_ready();
    if (!sp_go(1, nes.cyc, nes.cyc + 29000) || nes.cyc >= sp_until || sp.done) TR("%d: place not reached, pass %d\n", w_frame, sp.pass); else
    {
        int pass = sp.pass; memcpy(&sp_there, &nes, sizeof nes);
        for (int side = 0; side < 2; side++) {
            if (side) memcpy(&nes, &sp_there, sizeof nes); sp.pass = pass; sp.done = 0; sv.runs++;
            if (au_move(sv.b, sv.n, side ? wide_margin + 16 : -wide_margin - 16) && sp_finish()) v->ok |= 1 << side, v->h[side] = sp.h, memcpy(v->oam[side], sp.oam, 256);
        }
    }
    memcpy(&nes, &gh_save, sizeof nes);
}
static void sp_show(void) { /* the first line of a real picture: its own sprites are known now */
    SpView *v = sp_view + (w_frame & 1); int side, i, k, lost; if (!sv.found || (wg && wg_sure && wg->copy)) return;
    if (!v->ok || v->f != w_frame) return;
    gh_now.n = 0; gh_ttl = 3;
    for (side = 0; side < 2; side++) if (v->ok >> side & 1) {
        int px = side ? wide_margin + 16 : -wide_margin - 16, moved = sp_compare(nes.oam, v->oam[side], px, &lost); if (lost > moved && lost > 1) { sv.bad++; TR("%d: side %d bad: moved %d lost %d\n real", w_frame, side, moved, lost); for (i = 0; i < 256; i += 4) if (nes.oam[i] < 0xEF) TR(" %d,%d:%02X/%02X", nes.oam[i + 3], nes.oam[i], nes.oam[i + 1], nes.oam[i + 2]); TR("\n view"); for (i = 0; i < 256; i += 4) if (v->oam[side][i] < 0xEF) TR(" %d,%d:%02X/%02X", v->oam[side][i + 3], v->oam[side][i], v->oam[side][i + 1], v->oam[side][i + 2]); TR("\n"); continue; } if (moved) sv.good++;
        for (i = 0; i < 256; i += 4) {
            u8 *o = v->oam[side] + i; int x = o[3] + px, odd = 0; if (o[0] >= 0xEF || (side ? x < 232 : x >= 24)) continue; /* also just inside: of a thing across the old edge the game leaves out the parts it can't place */
            for (k = 0; k < 256 && !odd; k += 4) if (sp_same(o, nes.oam + k)) { /* one just like it is on the screen: did that move as it should? */
                int j, r = nes.oam[k + 3], ok = 0; if (r == o[3] || r == (u8)x) odd = 1; else { for (j = 0; j < 256; j += 4) if (sp_same(o, v->oam[side] + j) && v->oam[side][j + 3] == r - px) ok = 1; if (!ok && r - px >= 0 && r - px < 249) odd = 1; }
            }
            if (!odd && gh_now.n < 128) { Ghost *g = gh_now.g + gh_now.n++; g->x = (short)x; g->y = o[0]; g->tile = o[1]; g->attr = o[2]; g->effect = x > -8 && x < 256 ? 2 : 0; }
        }
    }
    if (sv.good + sv.bad > 2000) sv.good /= 2, sv.bad /= 2;
    TR("%d: view ok %d good %d bad %d n %d\n", w_frame, v->ok, sv.good, sv.bad, gh_now.n);
    if (!sp_trusted()) gh_now.n = 0;
    if (sv.bad > 12 && sv.bad * 3 > sv.good) TR("%d: views went wrong %d/%d\n", w_frame, sv.bad, sv.good), sv.found = 0, sv.bad_sets |= 1u << sv.set, sv.hold = w_frame + 30;
}
static void sp_frame(void) { /* between two pictures of a level */
    int job = au.job; if ((wg && wg_sure && wg->copy) || ag.hi - ag.lo < PROVEN) return;
    au_middle(); au.job = AU_VIEW;
    if (sv.found) sp_make(); else if (sq_check) sp_choose(); else if (n_ab || sq.on) { if (sq.on || (sv.tries < 8 && w_frame > sv.hold)) sp_search(); }
    au.job = job;
}
static int au_pace(int own_speed) { /* pixels a frame, one that has been tried; its own movement comes on top. ap.pace: how many of them to pass over */
    int p, skip = ap.pace, best = AU_SPEED; for (p = AU_SPEED; p > 3; p--) if (ap.paces >> p & 1 && (p + own_speed <= AU_SPEED || p == AU_SPEED)) { best = p; if (p + own_speed <= AU_SPEED && !skip--) break; }
    return best;
}
static int au_may_push(int d) { return ap.proven && w_frame > ag.wait[d] && (d ? ag.hi - ag.x0 : ag.x0 - ag.lo) >= 64; }
static void au_decide(void) { /* what is worth finding out now? */
    Cam *c = old + main_cam; int dirs[2] = {c->dir > 0, c->dir <= 0}, i, d, n;
    if (ap.proven && ap.bad > 100 && ap.bad * 6 > ap.good) { ap.proven = 0; ap.good = ap.bad = 0; ap.tries++; ap.hold = w_frame + 600; }
    if (!ap.proven && n_ab && ap.tries < 4 && w_frame > ap.hold && ag.hi >= c->wx + 64) { au.set_no = 0; ap.next = AU_SPEED; ap.paces = ap.pace = 0; if (au_choose()) { au_start(AU_TRY, 1, 20); return; } }
    for (i = 0; i < 2; i++) {
        d = dirs[i]; int s = d ? 1 : -1, edge = d ? c->wx + 256 : c->wx, have = (ag.reach[d] - edge) * s, need = wide_margin + 16; if (have >= need) continue;
        if (au_may_push(d)) { ag.wait[d] = w_frame + 6; n = c->vx * s; if (n < 0) n = 0; if (n > 4) n = 4; au_start(AU_PUSH, s, 24); au.px = au_pace(n); au.left = (need + 96) / au.px + 3; return; }
        if (w_frame > ag.tried[d]) { static const u8 beat[] = {48, 90, 30, 64}; ag.tried[d] = w_frame + (20 << (ag.fails[d] < 3 ? ag.fails[d] : 3)); au_beat = beat[ag.fails[d] & 3]; ag.fails[d]++; ag.far0 = ag.reach[d]; au_start(AU_SCOUT, s, 400); return; }
    }
}
static void sp_frame(void);
static void au_frame(void) { /* between two real pictures, just before vertical blank */
    Cam *c; if (au_off || (wg && wg->ready && (wg_sure || src_on)) || w_loading || w_flat || w_dark || main_cam >= n_old) { if (w_loading || w_dark) au.job = AU_NONE, memset(ag.fails, 0, sizeof ag.fails), memset(ag.tried, 0, sizeof ag.tried); return; }
    c = old + main_cam;
    if (ag.gen != c->gen) { au_forget(); ag.gen = c->gen; ag.since = w_frame; ag.x0 = ag.lo = ag.hi = c->wx; ag.wy = ag.wlo = ag.whi = c->wy; ag.reach[0] = c->wx; ag.reach[1] = c->wx + 256; }
    if (c->wy < ag.wlo) ag.wlo = c->wy; if (c->wy > ag.whi) ag.whi = c->wy;
    if (w_frame - ag.since < 6) return;
    sp_frame();
    if (c->wx < ag.lo) ag.lo = c->wx; if (c->wx > ag.hi) ag.hi = c->wx;
    if (abs(c->wy - ag.wy) > 12) { ag.wy = c->wy; ag.reach[0] = c->wx; ag.reach[1] = c->wx + 256; ag.wait[0] = ag.wait[1] = 0; if (au.job == AU_PUSH) au.job = AU_NONE; }
    if (au.job == AU_SCOUT) for (int d = 0; d < 2; d++) if (c->still < 4 && (c->dir > 0) == d && (d ? ag.reach[1] - c->wx - 256 : c->wx - ag.reach[0]) < wide_margin + 8 && au_may_push(d)) au.job = AU_NONE; /* no time to walk */
    if (!au.job) { au_decide(); if (!au.job) return; }
    au_run(w_frame - ag.since < 60 ? 16 : AU_BATCH);
    if (au.job == AU_SCOUT) { if (au.left && au.idle > 100 && ag.reach[au.dir > 0] == ag.far0) ag.ends[au.dir > 0] = 1; if (au.idle > (ag.hi - ag.lo < PROVEN ? 240 : 160) || abs(au.last_x - au.x0) > 600) au.left = 0; }
    if (!au.left) {
        if (au.job == AU_SCOUT) {
            if (ag.reach[au.dir > 0] != ag.far0) ag.fails[au.dir > 0] = 0;
            au_learnt(ap.b, ap.n); au_learnt(sv.b, sv.n);
        }
        TR("%d: end %d frames %d x %d..%d ok %d far %d/%d\n", w_frame, au.job, au.frames, au.x0, al[au_mid].wx, al[au_mid].ok, au_far_same, au_far_differ);
        if (au.job == AU_TRY) {
            int moved = (al[au_mid].wx - au.x0) * au.dir;
            int good = !au.cut && al[au_mid].ok && moved >= 100 && moved < 200 && au_far_same > 1000 && au_far_differ * 40 < au_far_same;
            if (good) ap.proven = 1, ap.paces |= 1 << au.px, ag.wait[0] = ag.wait[1] = 0;
            if (ap.proven) { if (--ap.next >= 4) { au_start(AU_TRY, 1, 160 / ap.next); au.px = ap.next; return; } } /* the right bytes; which other paces does the game put up with? */
            else if (au_choose()) { int n = au.set_no; au_start(AU_TRY, 1, 20); au.set_no = n; return; }
            else ap.tries++, ap.hold = w_frame + 300;
        }
        else if (au.job == AU_PUSH && au.holes) { ap.pace = (ap.pace + 1) % 4; if (ap.pace) ag.wait[au.dir > 0] = 0; } /* the game left out columns: it wants another pace */
        au.job = AU_NONE;
    }
}
static void au_report(FILE *f) {
    fprintf(f, "auto: job %d dir %d left %d; level %d range %d-%d-%d known %d-%d; push proven %d tries %d good %d bad %d:", au.job, au.dir, au.left, ag.gen, ag.lo, ag.x0, ag.hi, ag.reach[0], ag.reach[1], ap.proven, ap.tries, ap.good, ap.bad);
    for (int i = 0; i < ap.n; i++) fprintf(f, " %03X", ap.b[i].at); fprintf(f, "; candidates"); for (int i = 0; i < n_ab; i++) fprintf(f, " %03X(%d,%d)", ab[i].at, ab[i].travel, ab[i].wraps); fprintf(f, "\nviews: found %d at %04X/%02X good %d bad %d tries %d runs %d now %d:", sv.found, sv.pc, sv.s, sv.good, sv.bad, sv.tries, sv.runs, gh_now.n); for (int i = 0; i < sv.n; i++) fprintf(f, " %03X", sv.b[i].at); fprintf(f, "\n");
}
