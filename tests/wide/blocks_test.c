/* Checks runtime/wide_smb3.c against an invented level in the layout it expects. No game data: blocks and patterns are made up. */
#include "../../runtime/nes.h"
NES nes; int wide_margin = 85; const int mapper_id = 4, prg_size = 0x10000; static u8 rom[0x10000]; 
#define prg rom
typedef struct { u8 tile, pal; } Cell;
#define LEVEL_ONLY
#include "../../runtime/wide_smb3.c"
static int smb3_wide_origin(int h) { int x, y; return smb3_origin(h, 0, 256, 480, &x, &y) ? x : -1; }
#undef prg
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static const u8 ids[] = {0x80, 0x40, 0x41, 0x05, 0xC3, 0x83, 0x12, 0x99}; /* 0x99 stands only far to the right */
static int screens;
static int style; static u8 look(int b, int q) { return (u8)(style + b * 7 + q * 53 + (b >> 3)); }
static u8 *at(int c, int r) { return nes.wram + c / 16 * 0x1B0 + r * 16 + c % 16; }
static void rom_table(int page) { for (int b = 0; b < 256; b++) for (int q = 0; q < 4; q++) rom[page * 0x2000 + q * 256 + b] = look(b, q); }
static void draw_block(int c, int r) { /* as the game would: one block into the ring */
    u8 *n = nes.vram + (r < 15 ? 0 : 0x400); int b = *at(c, r), rr = r % 15, cc = c % 16, k = rr * 64 + cc * 2, s = (rr & 1) * 4 + (cc & 1) * 2; u8 *a = n + 0x3C0 + rr / 2 * 8 + cc / 2;
    n[k] = look(b, 0); n[k + 32] = look(b, 1); n[k + 1] = look(b, 2); n[k + 33] = look(b, 3); *a = (u8)((*a & ~(3 << s)) | (b >> 6) << s);
}
static void draw(void) { int x = nes.ram[0x12] << 8 | nes.ram[0xFD]; for (int c = x / 16; c < x / 16 + 16 && c < 240; c++) for (int r = 0; r < 27; r++) draw_block(c, r); }
static void scroll(int x) { nes.ram[0x12] = x >> 8; nes.ram[0xFD] = x; x += 100; nes.ram[0x75] = x >> 8; nes.ram[0x90] = x; draw(); }
static void level(int scr, int set) {
    memset(&nes, 0, sizeof nes); memset(nes.wram, 0x41, 0x1950); /* leftovers behind the end */
    nes.nt[2] = nes.nt[3] = 1; screens = scr; nes.ram[0x22] = scr - 1; nes.ram[0x70A] = set; nes.ram[0xFC] = 0xEF;
    memset(nes.vram + 0x400 + 24 * 32, 0xFC, 192);
    unsigned s = 1; for (int c = 0; c < scr * 16; c++) for (int r = 0; r < 27; r++) { s = s * 1103515245 + 12345; int k = s >> 16 & 31; *at(c, r) = r == 26 ? 0x40 : k < 6 ? ids[1 + k] : 0x80; }
    if (scr > 1) *at(17, 20) = 0x99;
    scroll(0);
}
static int frames(int n) { int k = 0; while (n--) k = smb3_ready(); return k; }
static void fresh(void) { memset(&sb, 0, sizeof sb); }
static int right(int col, int row) { Cell c = {0, 0}; int b = *at(col / 2, row / 2); return smb3_cell(col, row, &c) && c.tile == look(b, (col & 1) * 2 + (row & 1)) && c.pal == b >> 6; }
static void all_right(int from, int to, const char *what) { int w = 0; for (int c = from; c < to; c++) for (int r = 0; r < 54; r++) w += !right(c, r); CHECK(!w, "%s: %d wrong or missing cells", what, w); }
int main(void) {
    Cell c;
    /* learning only: the cartridge has no table */
    level(11, 1); fresh(); CHECK(!frames(1), "on after a single frame"); CHECK(frames(8), "a proper level is refused");
    int unknown = 0; for (int x = 0; x < 352; x++) for (int r = 0; r < 54; r++) { if (*at(x / 2, r / 2) == 0x99) { CHECK(!smb3_cell(x, r, &c), "invented a look for an unseen block"); unknown++; } else if (!right(x, r)) CHECK(0, "cell %d,%d", x, r); }
    CHECK(unknown == 4, "test level lacks the unseen block");
    /* edges and the status bar */
    CHECK(!smb3_cell(-1, 40, &c) && !smb3_cell(352, 40, &c) && !smb3_cell(3, 54, &c) && !smb3_cell(3, 59, &c) && !smb3_cell(3, -1, &c), "cells outside the level");
    CHECK(smb3_cell(351, 53, &c), "last cell of the level");
    /* scrolling, including across screens and to the very end; the block becomes known once it has been seen */
    for (int x = 0; x <= 2560; x += 3) { scroll(x); if (!smb3_ready()) { CHECK(0, "off while scrolling at %d", x); break; } }
    scroll(2560); CHECK(frames(1), "off at the end"); all_right(0, 352, "after scrolling");
    CHECK(smb3_wide_origin(0) == 2560 && smb3_wide_origin(250) == 2554 && smb3_wide_origin(5) == 2565 && smb3_wide_origin(100) == -1, "origin");
    for (int x = 2560; x >= 0; x -= 5) { scroll(x); if (!smb3_ready()) { CHECK(0, "off while going back at %d", x); break; } }
    CHECK(smb3_wide_origin(0) == 0 && smb3_wide_origin(250) == -1, "origin at the start");
    /* the columns at both edges may be half redrawn, attributes 32 pixels at a time */
    for (int x = 0; x <= 2560; x += 7) { scroll(x); for (int r = 0; r < 27; r++) for (int k = 14; k < 18; k++) { int cc = (x / 16 + k) % 16; u8 *n = nes.vram + (r < 15 ? 0 : 0x400) + r % 15 * 64 + cc * 2; n[0] ^= 0x55; n[33] ^= 0x55; } if (!smb3_ready()) { CHECK(0, "off because of the edge columns at %d", x); break; } }
    /* a block changes off screen, then on screen */
    scroll(0); frames(1); *at(20, 22) = 0x05; CHECK(right(40, 44), "changed block off screen");
    *at(8, 22) = 0x05; CHECK(frames(1), "one block not redrawn yet must not switch it off"); draw(); CHECK(frames(1) && right(16, 44), "changed block on screen");
    /* cartridge table: one page, then two that disagree about unseen blocks */
    rom_table(3); level(11, 1); fresh(); CHECK(frames(8), "off with a table"); all_right(0, 352, "with a table");
    rom_table(5); rom[5 * 0x2000 + 0x99] ^= 1; fresh(); frames(8); CHECK(!smb3_cell(34, 40, &c) && right(35, 40), "pages that disagree were believed");
    rom[3 * 0x2000 + 0x40] ^= 1; rom[5 * 0x2000 + 0x40] ^= 1; fresh(); CHECK(frames(8) && !sb.pages && !smb3_cell(35, 40, &c), "a table that contradicts the screen was used"); memset(rom, 0, sizeof rom);
    /* things that must switch it off */
#define OFF(what, ...) do { level(11, 1); fresh(); __VA_ARGS__; CHECK(!frames(40), "on although " what); CHECK(!smb3_cell(10, 40, &c) && smb3_wide_origin(0) == -1, "cells while off: " what); } while (0)
    OFF("the attributes do not fit", memset(nes.vram + 0x3C0, 0, 64); memset(nes.vram + 0x7C0, 0, 64));
    OFF("video memory shows something else", for (int i = 0; i < 0x700; i++) if ((i & 0x3FF) < 0x3C0) nes.vram[i] = (u8)(i * 31 >> 2));
    OFF("cartridge RAM is shifted by a column", memmove(nes.wram + 1, nes.wram, 0x1900));
    OFF("cartridge RAM is shifted by a row", memmove(nes.wram + 16, nes.wram, 0x1900));
    OFF("mirroring is vertical", nes.nt[1] = 1; nes.nt[2] = 0);
    OFF("this is the map", nes.ram[0x70A] = 0);
    OFF("the last screen number is absurd", nes.ram[0x22] = 15);
    OFF("the screen is beyond the end", scroll(1024); nes.ram[0x22] = 3);
    OFF("the high scroll byte is not what we think", scroll(1024); nes.ram[0x12] = 0);
    OFF("the player is far from where the screen should be", nes.ram[0x75] = 5);
    OFF("everything is one block", memset(nes.wram, 0x80, 0x1950); draw());
    OFF("memory is blank", memset(nes.wram, 0, 0x1950); memset(nes.vram, 0, 0x800));
    /* a tall level shown from its top: 15 rows per screen fit the first 240 lines by accident */
    level(11, 1); fresh(); nes.ram[0xFC] = 0; for (int i = 0; i < 40; i++) CHECK(!smb3_ready(), "on at the untested top of a level");
    int on = 0; for (int x = 0; x < 200; x += 2) { scroll(x); on = smb3_ready(); } CHECK(on, "still off after scrolling at the top");
    /* tileset change: old looks are dropped at once; new level without one: off, relearnt, right again */
    level(11, 1); fresh(); frames(8); nes.ram[0x70A] = 2; CHECK(!smb3_ready() && !smb3_cell(3, 40, &c), "kept the old tileset"); CHECK(frames(8), "never came back");
    level(11, 1); fresh(); frames(8); for (int i = 0; i < 27 * 16; i++) nes.wram[i] = ids[i * 5 % 7]; CHECK(!smb3_ready(), "on while the next level is loaded"); draw(); CHECK(frames(8), "never came back after loading"); all_right(0, 32, "after loading");
    level(11, 1); fresh(); frames(8); style = 9; draw(); CHECK(!smb3_ready(), "on although every block looks different"); CHECK(frames(12), "did not start learning afresh"); all_right(0, 32, "after learning afresh"); style = 0;
    /* a bonus room of one screen: nothing beside it, though memory holds leftovers */
    level(1, 14); fresh(); CHECK(frames(8), "off in a one-screen room"); CHECK(!smb3_cell(32, 40, &c) && !smb3_cell(-1, 40, &c) && right(31, 40), "one-screen room");
    /* beyond the ends: with the game's table of solid blocks each row goes on */
#define OUT(col, r, b) (smb3_cell((col) * 2, (r) * 2, &c) && c.tile == look(b, 0) && c.pal == (b) >> 6)
    static const u8 solid[4] = {0x25, 0x50, 0xA0, 0xE2}; rom_table(3); level(11, 1); memcpy(nes.wram + 0x1E94, solid, 4);
    for (int k = 0; k < 176; k++) { *at(k, 26) = 0x54; *at(k, 25) = k % 2 ? 0x61 : 0x60; *at(k, 24) = 0x80; *at(k, 23) = 0x80; *at(k, 22) = 0x80; *at(k, 21) = 0x80; *at(k, 20) = 0x80; }
    *at(0, 26) = 0x55; *at(175, 26) = 0x57;                     /* corner pieces of the ground */
    *at(0, 24) = 0x41; *at(175, 24) = 0x42; *at(174, 24) = 0x42; /* pieces of a hill */
    for (int r = 22; r < 24; r++) *at(0, r) = 0x70, *at(175, r) = 0x71; /* a wall */
    *at(0, 20) = 0x72;                                          /* a single block: nothing to go on with */
    scroll(0); fresh(); CHECK(frames(8), "off with ends");
    for (int k = 1; k < 9; k++) for (int e = 0; e < 2; e++) { int x = e ? 175 + k : -k;
        CHECK(OUT(x, 26, 0x54), "ground at %d", x); CHECK(OUT(x, 25, (x & 1 ? 0x61 : 0x60)), "pattern of two at %d", x); CHECK(OUT(x, 24, 0x80), "hill drawn out at %d", x); CHECK(OUT(x, 23, (e ? 0x71 : 0x70)), "wall at %d", x); CHECK(OUT(x, 21, 0x80) && OUT(x, 20, 0x80), "sky at %d", x); }
    CHECK(!smb3_cell(-40, 40, &c), "too far out"); CHECK(smb3_cell(0, 52, &c) == 2 && c.tile == look(0x54, 0), "the corner piece still shows");
    /* a message written across the level must not switch it off, nor be learnt; a different picture still must */
    for (int i = 0; i < 28; i++) nes.vram[0x400 + (4 + i / 14 * 6) * 32 + 9 + i % 14] = (u8)(0xB0 + i); for (int r = 12; r < 18; r++) for (int k = 20; k < 24; k++) nes.vram[0x400 + r * 32 + k] = 0xEE;
    { int bad = 0; u8 before[256][4]; memcpy(before, sb.pat, sizeof before); for (int i = 0; i < 200; i++) bad += !smb3_ready(); CHECK(!bad, "off for %d frames under a message", bad); CHECK(!memcmp(before, sb.pat, sizeof before), "learnt a message"); }
    draw(); CHECK(frames(3), "off after the message"); all_right(2, 350, "after a message");
    for (int i = 0; i < 0x700; i++) if ((i & 0x3FF) < 0x3C0) nes.vram[i] = (u8)(i * 31 >> 2); CHECK(!frames(1), "on although another picture came");
    nes.wram[0x1E95] = 0; draw(); fresh(); frames(8); CHECK(!smb3_cell(-1, 40, &c), "went on without a proper table");
    /* a tall level: one screen wide, 15 rows a screen, read with the help of the game's own list of pages; the line above a screen counts for either */
    memset(&nes, 0, sizeof nes); memset(rom, 0, sizeof rom); rom_table(3); rom[0x9000 + 8] = 3; sb_pages = 0x9000; nes.nt[1] = nes.nt[3] = 1; nes.ram[0x22] = 5; nes.ram[0x70A] = 8; nes.ram[0x90] = 100;
    unsigned q = 7; for (int r = 0; r < 90; r++) for (int k = 0; k < 16; k++) { q = q * 1103515245 + 12345; int z = q >> 16 & 31; nes.wram[r * 16 + k] = z < 6 ? ids[1 + z] : 0x80; if ((!k || k == 15) && r % 9 < 4) nes.wram[r * 16 + k] = 0xF0; } memcpy(nes.wram + 0x1E94, solid, 4); fresh();
    for (int y = 1100; y >= 0; y -= 3) {
        int hi = y / 240, lo = y % 240; if (lo == 239) hi++; nes.ram[0x13] = hi; nes.ram[0xFC] = lo;
        for (int r = y / 16; r < y / 16 + 15 && r < 90; r++) for (int k = 0; k < 16; k++) { u8 *n = nes.vram; int b = nes.wram[r * 16 + k], rr = r % 15, m = rr * 64 + k * 2, z = (rr & 1) * 4 + (k & 1) * 2; u8 *a = n + 0x3C0 + rr / 2 * 8 + k / 2; n[m] = look(b, 0); n[m + 32] = look(b, 1); n[m + 1] = look(b, 2); n[m + 33] = look(b, 3); *a = (u8)((*a & ~(3 << z)) | (b >> 6) << z); }
        int wx, wy; if (!smb3_ready()) { CHECK(0, "tall: off at %d", y); break; } CHECK(smb3_origin(0, lo, 512, 240, &wx, &wy) && !wx && wy == y, "tall: origin at %d is %d", y, wy);
        int r = y / 16 + 5; CHECK(smb3_cell(9, r * 2 + 1, &c) && c.tile == look(nes.wram[r * 16 + 4], 3), "tall: cell in row %d", r); if (nes.wram[r * 16] == 0xF0) CHECK(OUT(-3, r, 0xF0) && OUT(18, r, 0xF0), "tall: wall in row %d", r);
    }
    printf("%d checks, %d failed\n", checks, fails); return fails != 0;
}
