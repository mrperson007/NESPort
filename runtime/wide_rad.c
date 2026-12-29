/* Widescreen for Rad Racer. Included by wide_games.c, which explains how.

   The road is no level that scrolls but a drawing of a straight one, and every line of it gets a scroll of its own. From the top:
     sky and horizon   one name table, 256 pixels that repeat, moved in bends
     far road          the other name table, again 256 pixels with the road in the middle; hills pick which row of it a line shows
     near road         both side by side, 512 pixels, the road's middle at 320
     dashboard         doesn't move: its sides stay as they are
   So the sides are drawn from video memory by each line's own scroll; road drawings end half their width from the middle of the
   road, and from there on the ground goes on (otherwise a second road would come round the corner).
   Cars and what stands beside the road get their place from the same bends, a table of 16-bit numbers per distance ($3B0 low, $4B0 high): for the side views
   the road is moved on a copy of the machine, and the two routines for them do the rest. The game leaves out what is centred beside the screen. */
static struct { int found, on, near_, top; u16 cars, trees; } rr;
static int rad_ready(void) { rr.on = rr.near_ >= 16; rr.near_ = 0; rr.top = 0; return rr.on; } /* the near road was in the last picture; nothing else has such lines */
static int rad_origin(int h, int v, int mx, int my, int *x, int *y) { (void)h; (void)v; (void)mx; (void)my; (void)x; (void)y; return 0; }
static void rad_pixels(u32 *out, int x0, int x1, int u, int half, int mid, int page, int y) { /* u: place in the drawing of pixel 0 of the line, from its middle; half: how far it goes, 0: it repeats */
    const u32 *col = colours(); int grey = nes.mask & 1 ? 0x30 : 0x3F, was = -1, lo = 0, hi = 0, pal = 0;
    for (int x = x0; x < x1; x++) {
        int p = u + x; if (half) p = p < -half ? -half : p > half - 1 ? half - 1 : p;
        p = (p + mid) & 511; int c = p >> 3;
        if (c != was) {
            const u8 *n = nes.vram + (page < 0 ? c >> 5 & 1 : page) * 0x400; Got g; was = c; c &= 31; memset(&g, 0, sizeof g);
            g.tile = n[(y >> 3) * 32 + c]; pal = (n[0x3C0 + (y >> 5) * 8 + (c >> 2)] >> ((y >> 3 & 2) * 2 | (c & 2)) & 3) << 2; pattern(&g, y & 7, &lo, &hi);
        }
        { int k = 7 - (p & 7), v = (lo >> k & 1) | (hi >> k & 1) << 1; out[x] = col[nes.pal[v ? v | pal : 0] & grey]; }
    }
}
static void rad_line(u32 *out) {
    int k = line_now[nes.line], m = wide_margin, y, half = 0, mid = 0, page = 0, u; Cam *c; if (k == NOCAM || !RENDER || !(nes.mask & 8)) return;
    c = now + k; y = modulo(c->vy + nes.line, c->my); if (c->mx == 512 && c->vy > 40 && c->vy < 70) rr.near_++, rr.top = 1; /* (the title and the choice of car are such pictures too, but from the top) */
    if (!rr.on) { u32 back = colours()[nes.pal[0] & 0x3F]; for (u = 0; u < m; u++) out[-1 - u] = out[256 + u] = back; w_level = 0; return; } /* title, choice of car, maps */
    if (c->mx == 256 && rr.top) { u32 black = colours()[0x0F]; for (u = 0; u < m; u++) out[-1 - u] = out[256 + u] = black; return; } /* the dashboard */
    if (c->mx == 512) page = -1, half = 256, mid = 320, u = around(c->h - 192, 512) - 128;
    else if (y >= 240) page = 1, y -= 240, half = mid = 128, u = around(c->h, 256) - 128;
    else u = c->h;
    if (y >= 240) return;
    rad_pixels(out, -m, 0, u, half, mid, page, y); rad_pixels(out, 256, 256 + m, u, half, mid, page, y); w_level = 1; /* things are shown here */
}
static int rad_copy(int px) {
    u8 *z = nes.ram; if (!rr.on) return 0;
    for (int i = 0; i < 0x50; i++) { int v = (z[0x3B0 + i] | z[0x4B0 + i] << 8) + px; z[0x3B0 + i] = (u8)v; z[0x4B0 + i] = (u8)(v >> 8); }
    z[0x40] = 0x24; gh_call(rr.cars); if (!gh_dead && z[0x40]) gh_call(rr.trees); /* $40: next free sprite, 0: all used */
    gh_take(px, 2); return !gh_dead;
}
static int rad_find(void) {
    static const short bend[] = {0xB1,0x4A, 0x79,0xB0,3, 0xA0,0x2D, 0x8C,6,0x20, 0xA0,0, 0x8C,6,0x20, 0x8D,5,0x20, 0x60}, split[] = {0xAD,2,0x20, 0xA5,0x26, 0xF0,-1, 0x85,0x10, 0x20},
        turn[] = {0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA9,0x8B, 0x8D,0,0x20, 0x4C,0,7}, place[] = {0xF9,0xB0,3, 0x85,0x46, 0xA5,0x19, 0xF9,0xB0,4};
    if (mapper_id != 1 || chr_size || wide_scan(bend, LEN(bend)) < 0 || wide_scan(split, LEN(split)) < 0) return 0;
    int t = wide_scan(turn, LEN(turn)), base = prg_size - 0x4000; rr.found = 1; if (t < base || wide_scan(place, LEN(place)) < 0) return 2;
    rr.cars = (u16)W16(t + 4); rr.trees = (u16)W16(t + 10); gh_hook.pc = rr.cars; gh_hook.ph = base + rr.cars - 0xC000; gh_hook.oam = 2; return 2;
}
static void rad_reset(void) { rr.on = rr.near_ = 0; }
static void rad_report(FILE *f) { fprintf(f, "road: on %d\n", rr.on); }
static const WideGame wide_rad = {"rad", rad_find, rad_ready, rad_origin, 0, 0, rad_copy, rad_reset, rad_report, rad_line};
