/* Widescreen source for games that keep the whole level in cartridge RAM as 16x16 blocks, the way Super Mario Bros. 3 does.
   Included by wide_games.c, which explains how. The first half is about the level and only reads; the second about its enemies.

   Assumed layout (level pixel x = $12:$FD, y = $FC): block number at $6000 + screen * $1B0 + row * 16 + column, 27 rows of 16 per
   screen, at most 15 screens, last screen number in $22; the block number's top two bits are its palette. Video memory holds the
   16 columns around the screen as a ring, rows 0-14 in the upper nametable and 15-26 in the lower one, above the status bar.
   None of that is taken on trust. Every frame the blocks well inside the screen are compared with the nametable and the attributes,
   and the source is off unless nearly all agree. What a block looks like is learnt from the screen; for blocks not seen yet, the
   cartridge pages are searched for a block table (four times 256 patterns: top left, bottom left, top right, bottom right) that
   agrees with everything learnt, and it is used only as far as all agreeing pages say the same. */
#define SB_ROWS 27
#define SB_SCREEN 0x1B0
#define SB_MAXSCR 15
#define SB_TALL 256 /* rows of the tallest level, and some */
#define SB_SURE 4      /* frames a block has to look the same before it is believed */
static struct {
    u8 pat[256][4];    /* top left, bottom left, top right, bottom right */
    u8 seen[256];      /* frames in a row it looked like that, up to SB_SURE */
    u8 odd[256];       /* frames in a row a believed block looked different everywhere */
    u8 page[256];      /* cartridge pages (8K) that agree with all believed blocks */
    int pages, stale, awful, proven, ready, begun, x, y, xmin, xmax, last, rows, tall, set, was_x, was_y, was_last, ends;
    u8 end[2][SB_TALL][2]; /* what goes on beyond the start and the end of the level, for even and odd columns counted outwards */
    short mend[2][SB_TALL]; /* the block to show in the first and last column itself, where that is only the edge of what goes on; -1: as it is */
} sb;
static int sb_pages = -1; /* where in the cartridge the game says on which page each scenery has its block table; found by smb3_find */

/* The world map */
static struct { int on, a, b, x, moving; const u8 *look; } mp; /* on: 1 its data is on the screen, 2 it isn't (a curtain closes, a dark world); a, b: first and last column of 8 pixels to show, the frame is one further in */
/* Tall levels (shafts to climb) are one screen wide and up to 16 high, 15 rows each, one after the other in memory. */
static int sb_block(int col, int row) { return nes.wram[sb.tall ? row * 16 + col : col / 16 * SB_SCREEN + row * 16 + col % 16]; }
static void sb_forget(void) { memset(&sb, 0, sizeof sb); sb.stale = sb.begun = 1; sb.xmin = 1 << 20; sb.set = nes.ram[0x70A]; mp.on = 0; }
static void sb_screen(int col, int row, u8 *o, int *pal) { /* what video memory shows for this block */
    const u8 *n = nes.vram + nes.nt[row < 15 || sb.tall ? 0 : 2] * 0x400; int r = row % 15, c = col % 16, a = r * 64 + c * 2;
    o[0] = n[a]; o[1] = n[a + 32]; o[2] = n[a + 1]; o[3] = n[a + 33];
    *pal = n[0x3C0 + r / 2 * 8 + c / 2] >> ((r & 1) * 4 + (c & 1) * 2) & 3;
}
static int sb_distinct(void) { /* believed blocks with different looks, counted up to 4 */
    int k = 0, w[4];
    for (int i = 0; i < 256 && k < 4; i++) if (sb.seen[i] >= SB_SURE) { int j = 0; while (j < k && memcmp(sb.pat[w[j]], sb.pat[i], 4)) j++; if (j == k) w[k++] = i; }
    return k;
}
static int sb_agrees(int p) { const u8 *t = prg + p * 0x2000; for (int i = 0; i < 256; i++) if (sb.seen[i] >= SB_SURE) for (int q = 0; q < 4; q++) if (t[q * 256 + i] != sb.pat[i][q]) return 0; return 1; }
static int sb_told(void) { int p = sb_pages >= 0 && sb.set < 32 ? prg[sb_pages + sb.set] : 0; return p && p < prg_size / 0x2000 && p < 256 ? p : 0; } /* the page the game itself uses now */
static void sb_find_pages(void) {
    sb.pages = 0; sb.stale = 0; int p = sb_told(); if (p && sb_agrees(p)) { sb.pages = 1; sb.page[0] = (u8)p; return; }
    if (sb_distinct() < 4) return;
    for (p = 0; p < prg_size / 0x2000 && p < 256; p++) if (sb_agrees(p)) sb.page[sb.pages++] = (u8)p;
}

/* Beyond its first and last column a level is nothing, but the wide picture still shows some of that. Each row simply goes on, so that ground
   stays ground, walls stay walls and sky stays sky. What stands right at the edge may be the rim of something (a corner of the ground, the lining
   of a wall) or a piece of scenery (half a hill), which must not be drawn out into a stripe. $7E94 has the number of the first solid block for each palette. */
static int sb_solid(int b) { return b >= nes.wram[0x1E94 + (b >> 6)]; }
static void sb_find_ends(int from, int to) {
    sb.ends = 1; for (int q = 0; q < 4; q++) if (nes.wram[0x1E94 + q] >> 6 != q) sb.ends = 0; /* not such a table */
    for (int e = 0; e < 2 && sb.ends; e++) {
        int side[256] = {0}, all[256] = {0}, bulk[256] = {0}, sky = -1, wall[4] = {-1, -1, -1, -1}, up = -1, m = -1;
#define NEAR(i, r) sb_block(e && !sb.tall ? sb.last * 16 + 15 - (i) : e ? 15 - (i) : (i), r)
        for (int r = from; r < to; r++) for (int i = 0; i < 16; i++) { int b = NEAR(i, r); all[b]++; if (i && b == NEAR(i - 1, r)) { side[b]++; if (r >= from + 2 && b == NEAR(i, r - 1) && b == NEAR(i, r - 2)) bulk[b]++; } }
        for (int b = 0; b < 256; b++) if (sb_solid(b)) { int *w = &wall[b >> 6]; if (bulk[b] >= 8 && (*w < 0 || side[b] > side[*w])) *w = b; } else if (all[b] && (sky < 0 || all[b] > all[sky])) sky = b;
        for (int r = from; r < to; r++) {
            int near[16], a, b, was_m = m; for (int i = 0; i < 16; i++) near[i] = NEAR(i, r);
            a = b = near[0]; m = -1;
            if (near[1] == a && (near[2] == a || sb_solid(a) || sb_solid(near[2]))) ;
            else if (near[2] == a && near[3] == near[1] && (sb_solid(a) ? sb_solid(near[1]) : near[4] == a && near[5] == near[1])) a = near[1]; /* two blocks in turn */
            else if (sb_solid(a) && a == wall[a >> 6]) ;
            else if (sb_solid(a)) {
                if (near[1] == near[2] && sb_solid(near[1])) m = a = b = near[1];    /* the ground ends in a corner piece here */
                else if (was_m >= 0 && near[1] == near[2] && !side[a]) m = a = b = near[1]; /* its side */
                else if (sb.set == 11 && sb_solid(near[1])) a = near[1];             /* giant blocks have two halves */
                else if (!side[a] && wall[a >> 6] >= 0) a = b = wall[a >> 6];        /* the lining of a wall */
                else if (sb_solid(near[1])) { int k; for (k = -2; k < 3; k++) if (k && r + k >= from && r + k < to && NEAR(0, r + k) == a && NEAR(1, r + k) == near[1]) break; for (int d = -1; d < 2 && k == 3; d += 2) if (r + 2 * d >= from && r + 2 * d < to && sb_solid(NEAR(0, r + d)) && NEAR(0, r + d) == NEAR(0, r + 2 * d) && NEAR(1, r + d) == NEAR(1, r + 2 * d)
                        && NEAR(0, r + d) != NEAR(1, r + d) && (r - d < from || r - d >= to || !sb_solid(NEAR(0, r - d)))) k = 0; /* its mouth */
                    if (k < 3) a = near[1]; else if (!side[a] && sky >= 0 && (r == from || NEAR(0, r - 1) != a) && (r + 1 == to || NEAR(0, r + 1) != a)) a = b = up >= 0 ? up : sky; } /* a pipe or a pile of big blocks: more of them */
                else if (!side[a] && sky >= 0 && (r == from || NEAR(0, r - 1) != a) && (r + 1 == to || NEAR(0, r + 1) != a)) a = b = up >= 0 ? up : sky; /* a single thing: nothing of it */
            } else if (was_m >= 0 && a != sky && near[1] != sky && !sb_solid(near[1])) m = a = b = near[1]; /* scenery under such ground */
            else if (a != sky) {
                int best = 0, there = 0; for (int i = 0; i < 16; i++) { int k = 0; if (sb_solid(near[i])) continue; there |= near[i] == up; for (int j = 0; j < 16; j++) k += near[j] == near[i]; if (k > best) best = k, a = b = near[i]; }
                if (there) a = b = up; /* half a hill: what is above it */
            }
            up = a == b && !sb_solid(a) ? a : -1;
            sb.end[e][r][0] = (u8)a; sb.end[e][r][1] = (u8)b; sb.mend[e][r] = (short)m;
        }
        for (int r = from + 1; r + 1 < to; r++) { /* the surface of a floor or ceiling that ends at the wall doesn't go on inside it */
            u8 *v = sb.end[e][r]; int w = wall[v[0] >> 6]; if (sb_solid(v[0]) && v[0] == v[1] && w >= 0 && v[0] != w && v[-2] == w && v[2] == w) v[0] = v[1] = (u8)w, sb.mend[e][r] = (short)w;
        }
    }
}

/* The world map lies in memory just like a level (rows 16-26, block 2 where there is nothing), but the game shows one screenful in a frame and turns
   the page. The wide picture shows more of it and moves the frame outwards as far as there is map. The parts of worlds 5 and 8 don't lie side by side. */
static int map_ready(void) {
    int x = nes.ram[0x12] << 8 | nes.ram[0xFD], told = sb_told(), n = 0, good = 0, scr = 0; mp.on = 0;
    if (!told || nes.ram[0x100] != 0xC0 || nes.ram[0xFC] != 239 || nes.wram[0x100] != 0x4E || nes.wram[0x10F] != 0x4E) return 0;
    for (int s = 0, any = 1; s < 4 && any; s++) { any = 0; for (int i = 0x110; i < 0x1A0; i++) any |= nes.wram[s * SB_SCREEN + i] != 2; if (any) scr = s + 1; }
    int apart = nes.ram[0x727] == 4 || nes.ram[0x727] >= 7, m = wide_margin; if (!scr || x > scr * 256 - 256) return 0;
    mp.look = prg + told * 0x2000; mp.moving = (x & 7) || x != mp.x; mp.x = x; mp.a = x / 8; mp.b = x / 8 + 31; mp.on = 1; sb.x = x; sb.y = 239; sb.last = scr - 1; sb.rows = 30; sb.ends = 0;
    if (apart) { if (x & 255) mp.on = 2; return sb.ready = 1; }
    for (int r = 17; r < 26; r++) for (int c = (x + 24) / 16; c < (x + 232) / 16; c++) { u8 o[4]; int pal, b = sb_block(c, r); sb_screen(c, r, o, &pal); n++; good += pal == b >> 6 && o[0] == mp.look[b] && o[1] == mp.look[b + 256] && o[2] == mp.look[b + 512] && o[3] == mp.look[b + 768]; }
    if (good * 5 < n * 3) { mp.on = 2; return sb.ready = 1; }
    mp.a = mp.a - m / 8 < 0 ? 0 : mp.a - m / 8; mp.b = mp.b + m / 8 > scr * 32 - 1 ? scr * 32 - 1 : mp.b + m / 8;
    return sb.ready = 1;
}
static int map_cell(int col, int row, Cell *c) {
    int x = sb.x / 8, inside = col >= mp.a && col <= mp.b && mp.on == 1, own = col >= x && col < x + 32 + ((sb.x & 7) > 0), b = 2;
    if (row >= 30 && col == x && (mp.on == 2 || mp.a == x)) own = 0; /* hidden by the game, and the edge of the picture */
    if (row < 30 || (own && (mp.on == 2 || (mp.a == x && mp.b == x + 31)))) return 0;
    if (own && col > x + 1 + ((sb.x & 7) > 0) && col < x + 30) return 0; /* the game's own picture */
    if (inside && !mp.moving && row >= 33 && row <= 53 && (col == mp.a + 1 || col == mp.b - 1)) { int right = col != mp.a + 1; if (own && col == (right ? x + 30 : x + 1)) return 0; c->tile = (u8)(row == 33 ? 0x80 + right : row == 53 ? 0x82 + right : 0xCC); c->pal = 1; return own ? 3 : 1; }
    if (own && !mp.moving && ((col <= x + 1 && mp.a == x) || (col >= x + 30 && mp.b == x + 31))) return 0;
    if (inside && row < SB_ROWS * 2 && (mp.moving || (col != mp.a && col != mp.b))) b = sb_block(col / 2, row / 2);
    c->tile = mp.look[b + ((col & 1) * 2 + (row & 1)) * 256]; c->pal = (u8)(b >> 6); return own ? 3 : 1;
}

/* Once per frame, at any fixed point where the screen just drawn (or about to be) is still in video memory. */
static int smb3_ready(void) {
    int was = sb.ready, tall = nes.nt[0] != nes.nt[1]; sb.ready = 0;
    if (mapper_id != 4 || (tall ? nes.nt[0] != nes.nt[2] || nes.nt[1] != nes.nt[3] : nes.nt[2] != nes.nt[3] || nes.nt[0] == nes.nt[2])) return 0;
    if (tall && sb_pages < 0) return 0;                                   /* only in the game itself */
    int x = nes.ram[0x12] << 8 | nes.ram[0xFD], y = nes.ram[0xFC], who = (nes.ram[0x75] << 8 | nes.ram[0x90]) - x;
    if (!sb.begun || sb.set != nes.ram[0x70A] || sb.tall != tall) sb_forget(); /* other scenery (or the very first frame) */
    sb.tall = tall; mp.on = 0; if (!sb.set) return tall ? 0 : map_ready();
    sb.last = nes.ram[0x22]; sb.rows = tall ? (sb.last + 1) * 15 : SB_ROWS;
    if (tall ? sb.last > 15 || x : sb.last >= SB_MAXSCR || x > sb.last * 256) return 0;
    if (tall) {
        y += nes.ram[0x13] * 240; if (nes.ram[0xFC] > 239 || y > sb.rows * 16) return 0;
        if (nes.ram[0xFC] == 239 && y >= 240) { /* the line above the screen: the game counts it as belonging to either one */
            int fit[2] = {0, 0}; for (int k = 0; k < 2; k++) for (int r = (y - k * 240) / 16 + 2, i = 0; i < 160; i++) { u8 o[4]; int pal, q = r + i / 16; if (q < sb.rows) { sb_screen(i % 16, q, o, &pal); fit[k] += pal == sb_block(i % 16, q) >> 6; } }
            if (fit[1] > fit[0]) y -= 240;
        }
    } else if (y > 239) y = 239;
    int c0 = tall ? 0 : (x + 32 + 15) / 16, c1 = tall ? 16 : (x + 224) / 16, r0 = tall ? (y + 39) / 16 : (y + 15) / 16, r1 = (y + (tall ? 176 : 192)) / 16; if (r1 > sb.rows) r1 = sb.rows;
    u8 now[256][4], met[256] = {0}, differs[256] = {0}; int n = 0, bad = 0, most = 0, count[256] = {0};
    for (int r = r0; r < r1; r++) for (int c = c0; c < c1; c++) {
        u8 o[4]; int pal, b = sb_block(c, r), wrong; sb_screen(c, r, o, &pal); n++;
        if (++count[b] > most) most = count[b];
        wrong = pal != b >> 6;
        if (!met[b]) { met[b] = 1; memcpy(now[b], o, 4); } else if (memcmp(now[b], o, 4)) { met[b] = 2; differs[b] = 1; if (sb.seen[b] < SB_SURE) wrong = 1; }
        if (wrong) differs[b] = 1;
        if (sb.seen[b] >= SB_SURE && memcmp(sb.pat[b], o, 4)) wrong = 1;
        bad += wrong;
    }
    int e0 = tall ? (y / 16 > 0 ? y / 16 - 1 : 0) : 0, e1 = tall ? y / 16 + 14 : SB_ROWS; if (e1 > sb.rows) e1 = sb.rows; /* rows that can be seen */
    if (n < 60) return 0;
    /* Still the same place, only something written across it ("course clear"): carry on with what is known, but learn nothing. */
    if (was && bad * 20 > n && bad * 5 <= n * 2 && sb.last == sb.was_last && abs(x - sb.was_x) <= 16 && abs(y - sb.was_y) <= 16) { sb.awful = 0; sb.x = sb.was_x = x; sb.y = sb.was_y = y; sb_find_ends(e0, e1); return sb.ready = 1; }
    if (bad * 5 > n) { if (++sb.awful >= 3) sb_forget(); return 0; }       /* another level, or not this layout at all */
    sb.awful = 0;
    if (bad * 20 > n) return 0;                                           /* being redrawn: learn nothing from it */
    int told = sb_told(), as_told = 0, met_n = 0; const u8 *t = prg + told * 0x2000;
    for (int b = 0; b < 256; b++) if (met[b]) {
        int same = !memcmp(sb.pat[b], now[b], 4), known = told && !differs[b] && now[b][0] == t[b] && now[b][1] == t[b + 256] && now[b][2] == t[b + 512] && now[b][3] == t[b + 768];
        met_n++; as_told += known;
        if (differs[b]) { if (sb.seen[b] < SB_SURE) sb.seen[b] = 0; continue; }
        if (known && sb.seen[b] < SB_SURE) { memcpy(sb.pat[b], now[b], 4); sb.seen[b] = SB_SURE; sb.stale = 1; continue; } /* as the game's own table has it */
        if (sb.seen[b] >= SB_SURE) {
            if (same) sb.odd[b] = 0; else if (++sb.odd[b] >= 30) { sb.odd[b] = 0; memcpy(sb.pat[b], now[b], 4); sb.stale = 1; }
        } else if (sb.seen[b] && same) { if (++sb.seen[b] == SB_SURE) sb.stale = 1; }
        else { memcpy(sb.pat[b], now[b], 4); sb.seen[b] = 1; }
    }
    if (sb.stale) sb_find_pages();
    /* At the very top of a level the lower rows, and without scrolling the next screens' place in memory, are untested, except in the game itself. */
    if (x < sb.xmin) sb.xmin = x;
    if (x > sb.xmax) sb.xmax = x;
    if (!sb.proven && n - most >= 4 && ((as_told == met_n && met_n >= 2) || (sb_distinct() >= 3 && !tall && (r1 >= 18 || sb.xmax - sb.xmin >= 64)))) sb.proven = 1;
    sb.x = sb.was_x = x; sb.y = sb.was_y = y; sb.was_last = sb.last; sb_find_ends(e0, e1);
    /* the player should be near the screen; if that place in memory means something else here, matching all along a longer scroll will do */
    return sb.ready = sb.proven && ((who >= -32 && who <= 288) || sb.xmax - sb.xmin >= 64);
}

/* Level pixel at the left edge of a line that was drawn with horizontal scroll 0-255, or -1 if that line did not scroll with the
   level. Going by the line's own scroll makes it irrelevant whether $FD already belongs to the next frame. */
static int smb3_origin(int h, int v, int mx, int my, int *x, int *y) {
    if (!sb.ready || mx != (sb.tall ? 512 : 256)) return 0;
    if (sb.tall) { int d = v - sb.y % 240; if (d > 120) d -= 240; if (d < -120) d += 240; *x = 0; *y = sb.y + d; return my == 240 && !h && d >= -16 && d <= 16; }
    int d = (h - sb.x) & 255; if (d > 127) d -= 256;
    *x = sb.x + d; *y = v; return d >= -16 && d <= 16 && *x >= 0 && (sb_pages < 0 || abs(v - sb.y) <= 16);
}

/* col: level x / 8 from the start of the level. row: 0-29 upper nametable, 30-53 lower one; the status bar from 54 on is not ours. */
static int smb3_cell(int col, int row, Cell *c) {
    if (!sb.ready || row < 0 || row >= sb.rows * 2) return 0;
    if (mp.on) return map_cell(col, row, c);
    int wide = sb.tall ? 32 : (sb.last + 1) * 32, over = col < 0 ? (-1 - col) / 2 : (col - wide) / 2, out = col < 0 || col >= wide; if (out && (!sb.ends || over > 15)) return 0;
    int b = out ? sb.end[col >= 0][row / 2][over & 1] : sb_block(col / 2, row / 2), q = (col & 1) * 2 + (row & 1), t, m = -1;
    if (!out && sb.ends && (col < 2 || col >= wide - 2)) { m = sb.mend[col >= 2][row / 2]; if (m >= 0) b = m; }
    if (sb.seen[b] >= SB_SURE) t = sb.pat[b][q];
    else {
        if (!sb.pages) return 0;
        t = prg[sb.page[0] * 0x2000 + q * 256 + b];
        for (int i = 1; i < sb.pages; i++) if (prg[sb.page[i] * 0x2000 + q * 256 + b] != t) return 0;
    }
    c->tile = (u8)t; c->pal = (u8)(b >> 6); return m >= 0 ? 2 : 1;
}

#ifndef LEVEL_ONLY /* (the test program) */
/* ---- enemies, items and shots
   Two problems. The game only wakes a thing when its column comes within 16 pixels of the 256 pixel screen, and puts it back to
   sleep soon after it leaves; and its sprites have 8-bit positions, so it can't draw anything beside that screen at all.

   1. The distances for waking and sleeping are small tables in the cartridge. They are found by the code that reads them, and
      moved outwards while the wide picture is showing. Nothing else about the game changes; it is as if the screen were wider.
   2. To see what is beside the screen, the game's own routine that moves and draws all things is run on a copy of the machine with
      the camera pushed to the left, and again to the right. The sprites it makes there are noted and the copy is thrown away.
      That way everything looks and moves exactly as the game means it to. The real machine never notices.

   Places in memory: scroll $12:$FD, direction from the code, Mario's place on the screen $AB, five slots for things at $0661, and the
   level's list at $7B41, after a byte of something else (kind, column, row; marked at $7B10 once woken). Without all of the code patterns below this stays off. */
#define TH_LIST 48
static struct { int found, look, sleep, dir, page_at, page; u16 step, change, extra[2]; u8 look0[4], sleep0[12]; } th;
static u8 th_done[TH_LIST], th_list[TH_LIST * 3]; static int th_moved, th_age, th_x, th_short; static u8 th_was[TH_LIST];
static struct { int pc, page_at, page, change, far, n; u8 step[32]; } run; /* Mario's run at the end of a level, see run_on() */
static int smb3_find(void) {
    static const short caller[] = {0xA9,-1, 0x8D,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0xA0,-1, 0x8C,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0x20,-1,-1, 0xAD},
        spawner[] = {0xA4,-1, 0xA5,0xFD, 0x18, 0x79,-1,-1, 0x29,0xF0, 0x85,-1, 0xA5,0x12, 0x79,-1,-1, 0x85,-1, 0xC5,0x22},
        sleeper[] = {0x20,0xD0,0x80,0x80,0x40,0xB0, 0x01,0xFF,0x01,0xFF,0x01,0xFF, 0xA9,0x04, 0xD0};
    if (mapper_id != 4) return 0;
    for (int i = 0; i + 13 < prg_size; i++) if (prg[i] == 0xAC && prg[i + 1] == 0x0A && prg[i + 2] == 0x07 && prg[i + 3] == 0xB9 && prg[i + 6] == 0x8D && prg[i + 7] == 0x20 && prg[i + 8] == 0x07 && prg[i + 9] == 0x20 && prg[i + 12] == 0x20) { /* a few times in the game, always for the same table */
        int t = (i & ~0x1FFF) | (W16(i + 4) & 0x1FFF); if (sb_pages >= 0 && sb_pages != t) { sb_pages = -1; break; } sb_pages = t; if (t + 32 > prg_size) sb_pages = -1; }
    int c = wide_scan(caller, LEN(caller)), s = wide_scan(spawner, LEN(spawner)), z = wide_scan(sleeper, LEN(sleeper)); if (c < 0 || s < 0 || z < 0) return 1; /* the level reader proves itself anyway */
    gh_hook.ph = prg[c + 1] * 0x2000 + (W16(c + 9) & 0x1FFF); th.step = W16(c + 9); th.page = prg[c + 12]; th.page_at = W16(c + 14); th.change = W16(c + 17); th.extra[0] = W16(c + 20); th.extra[1] = W16(c + 23);
    static const short player[] = {0xA6,0xEE, 0xBD,-1,-1, 0x85,-1, 0xA4,-1, 0xB9,-1,-1, 0x18, 0x65,-1, 0x8D,-1,-1, 0xA5,0x90, 0x38, 0xE5,0xFD};
    int d = wide_scan(player, LEN(player)); if (d >= 0 && W16(c + 3) < 0x800) { run.pc = 0xC000 | (d & 0x1FFF); run.page = d >> 13; run.page_at = W16(c + 3); run.change = W16(c + 6); }
    int lo = (s & ~0x1FFF) | (W16(s + 6) & 0x1FFF), hi = (s & ~0x1FFF) | (W16(s + 15) & 0x1FFF);
    if (gh_hook.ph >= prg_size || th.page_at >= 0x800 || hi != lo + 2 || prg[lo] != 0x10 || prg[lo + 1] != 0xE0 || prg[hi] != 1 || prg[hi + 1] != 0xFF) { gh_hook.ph = -1; return 1; }
    th.dir = prg[s + 1]; th.look = lo; th.sleep = z; memcpy(th.look0, prg + lo, 4); memcpy(th.sleep0, prg + z, 12); th.found = 1; gh_hook.pc = th.step; return 2;
}
static void smb3_reset(void) { if (th.found) { memcpy(prg + th.look, th.look0, 4); memcpy(prg + th.sleep, th.sleep0, 12); } th_moved = 0; memset(th_done, 0, sizeof th_done); }
/* These only start something when Mario gets there (waves of fish, an automatic camera, what a chest holds), so they keep their old place. */
static int th_switch(int kind) { return (kind >= 0xB4 && kind < 0xBC) || (kind >= 0xD3 && kind <= 0xD6); }
static void th_wake(void) {
    if (nes.nt[0] != nes.nt[1]) { memcpy(prg + th.look, th.look0, 4); memcpy(prg + th.sleep, th.sleep0, 12); return; } /* a tall level: things come from above and below, which is not wider */
    const u8 *list = nes.wram + 0x1B41, *awake = nes.wram + 0x1B10; int x = (s8)nes.ram[0x12] * 256 + nes.ram[0xFD], dir = nes.ram[th.dir] & 1;
    int far = ((wide_margin + 31) / 16) * 16, n = 0, use = -1, best = 1 << 20, room = 0, had = 0, old = (x + (dir ? -0x20 : 0x110)) >> 4;
    if (memcmp(th_list, list, sizeof th_list)) { memcpy(th_list, list, sizeof th_list); memset(th_done, 0, sizeof th_done); th_age = 0; }
    if (abs(x - th_x) > 32) th_age = 0; th_x = x; if (th_age < 1000) th_age++;
    while (n < TH_LIST && list[n * 3] != 0xFF) n++;
    for (int i = 0; i < 5; i++) if (!nes.ram[0x661 + i]) room = 1;
    for (int i = 0; i < n; i++) {
        int d = list[i * 3 + 1] * 16 - x;
        if (d < -0x30 - far || d >= 0x120 + far) th_done[i] = 0; else if (awake[i] & 0x80) th_done[i] = 1; /* once per visit, or a thing that walked away would come back at once */
        else if (th_was[i] && th_short) th_done[i] = 0; /* ... unless it had to make room */
        th_was[i] = awake[i] & 0x80;
        if (list[i * 3 + 1] == old && !(awake[i] & 0x80)) had = 1;
    }
    if (!had) for (int i = 0; i < n; i++) {
        int d = list[i * 3 + 1] * 16 - x, kind = list[i * 3], side = d > 0 ? d - 0x100 : -d; if ((awake[i] & 0x80) || th_done[i] || th_switch(kind)) continue;
        if (!(d > 0x100 && d <= 0x110 + far) && !(d <= -0x20 && d > -0x30 - far)) continue;
        if (th_age > 30 && (d > 0) == dir) continue; /* never behind, except on arrival */
        int shared = 0; for (int j = 0; j < n; j++) if (list[j * 3 + 1] == list[i * 3 + 1] && !(awake[j] & 0x80) && th_switch(list[j * 3])) shared = 1;
        if (!shared && side < best) best = side, use = i;
    }
    th_short = use >= 0 && !room && th_age > 30;
    memcpy(prg + th.look, th.look0, 4); if (use >= 0) { int d = list[use * 3 + 1] * 16 - x; prg[th.look + dir] = (u8)d; prg[th.look + 2 + dir] = (u8)(d >> 8); }
    for (int i = 0; i < 6; i++) { /* with all five places taken and something waiting, what is left behind goes at the usual distance */
        int v = (short)(th.sleep0[i] | th.sleep0[i + 6] << 8), behind = dir ? !(i & 1) : i & 1; if (!(th_short && behind)) v += i & 1 ? -far : far;
        prg[th.sleep + i] = (u8)v; prg[th.sleep + 6 + i] = (u8)(v >> 8);
    }
    th_moved = 1;
}
static void smb3_before(void) {
    if (!nes.ram[0x561]) { /* a level is starting: the game now wakes the first screen in a loop that counts with the same tables */
        memcpy(prg + th.look, th.look0, 4); memcpy(prg + th.sleep, th.sleep0, 12); memset(th_done, 0, sizeof th_done); th_age = 0; return;
    }
    th_wake();
}
/* At the end of a level Mario runs off the old screen and stops 32 pixels beyond it. In the wide picture he runs on to its edge, with the steps he took before. */
static void run_on(int px) {
    if (!run.pc || !nes.ram[0x559] || px < 0) { if (!nes.ram[0x559]) run.n = run.far = 0; return; }
    int x = (nes.ram[0x75] << 8 | nes.ram[0x90]) - (nes.ram[0x12] << 8 | nes.ram[0xFD]) + px, halted = nes.ram[0x556] != 0; /* on the real screen */
    if (!halted) { run.step[run.n++ & 31] = nes.ram[0xEE]; run.far = 0; } else if (x > 256 && run.n >= 32) { run.far++; nes.ram[0xEE] = run.step[(run.n + run.far) & 31]; }
    x += run.far * 5 / 4; if (x < 232 || x > 255 + wide_margin + 16) return;
    int w = x - px + (nes.ram[0x12] << 8 | nes.ram[0xFD]); nes.ram[0x90] = (u8)w; nes.ram[0x75] = (u8)(w >> 8); nes.ram[0x552] = 0;
    nes.ram[run.page_at] = (u8)run.page; gh_call((u16)run.change); if (!gh_dead) gh_call((u16)run.pc); if (!gh_dead) gh_take(px, 0);
}
static int smb3_copy(int px) {
    if (!nes.ram[0x561]) return 0;
    int x = (nes.ram[0x12] << 8 | nes.ram[0xFD]) + px; nes.ram[0xFD] = (u8)x; nes.ram[0x12] = (u8)(x >> 8); nes.ram[0xAB] -= (u8)px;
    for (int i = 0; i < 5; i++) if (nes.ram[0x671 + i] == 0xAF) nes.ram[0x661 + i] = 0; /* the sun keeps to the screen and is drawn with 8 bits */
    gh_call(th.step); if (gh_dead) return 0;
    gh_take(px, 0); nes.ram[th.page_at] = (u8)th.page; gh_call(th.change);
    for (int i = 0; i < 2 && !gh_dead; i++) gh_call(th.extra[i]);
    gh_take(px, 1); if (!gh_dead) run_on(px); return !gh_dead;
}
static void smb3_report(FILE *f) { if (th.found) dump_bytes(f, "level list", nes.wram + 0x1B00, 0x100); fprintf(f, "smb3: found %d moved %d direction %d\n", th.found, th_moved, th.found ? nes.ram[th.dir] : -1); }
static const WideGame wide_smb3 = {"smb3", smb3_find, smb3_ready, smb3_origin, smb3_cell, smb3_before, smb3_copy, smb3_reset, smb3_report};
#endif
