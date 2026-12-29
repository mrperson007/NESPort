/* NESPort runtime: more cartridge boards (MMC1 variants, MMC2, MMC4, CPROM, TxSROM, TQROM, CNROM with a CHR lock).
   Included by hw.c, which provides the bank helpers. */

/* The PPU address line that MMC1 uses to pick between its two CHR registers. */
static int a12_level(void) {
    if (!(nes.mask & 0x18) || (nes.line >= 240 && nes.line < PRE)) return nes.pv >> 12 & 1;
    if (nes.dot >= 257 && nes.dot < 321) return (nes.ctrl & 0x28) != 0;
    return nes.ctrl >> 4 & 1;
}

/* ------------------------------------------------------------------- MMC1 */
static void mmc1_sync(void) {
    static const int mm[4] = {2, 3, 1, 0};
    u8 *r = nes.m_reg; int p = r[3] & 15, outer = prg_size > 0x40000 ? r[1] & 16 : 0; /* 512K: CHR line 4 picks the half */
    nt_set(mm[r[0] & 3]);
    if (!(r[0] & 8)) prg32((outer | p) >> 1);
    else if (r[0] & 4) { prg16(0, outer | p); prg16(1, prg_size > 0x40000 ? outer | 15 : -1); }
    else { prg16(0, outer); prg16(1, outer | p); }
    /* boards with CHR RAM have 8K of it; the upper CHR lines do other jobs there */
    if (r[0] & 16) { chr4(0, chr_size ? r[1] : r[1] & 1); chr4(1, chr_size ? r[2] : r[2] & 1); }
    else chr8(chr_size ? r[1] >> 1 : 0);
}
static void mmc1_write(u16 a, u8 v) {
    u8 *r = nes.m_reg;
    if (v & 0x80) { nes.m_shift = nes.m_count = 0; r[0] |= 12; return; }
    nes.m_shift |= (v & 1) << nes.m_count++;
    if (nes.m_count == 5) { r[(a >> 13) & 3] = nes.m_shift; nes.m_shift = nes.m_count = 0; }
}
/* Offset of the visible 8K of cartridge RAM, or -1 while it is switched off. */
static int wram_base(void) {
    u8 *r = nes.m_reg;
    if (mapper_id != 1) return 0;
    if (r[3] & 16) return -1;
    if (chr_size) return wram_size > 0x2000 ? (r[1] >> 4 & 1) * 0x2000 : 0;                  /* SZROM */
    if (wram_size > 0x2000) return (r[1] >> 2 & 3) * 0x2000 % wram_size;                    /* SOROM, SXROM */
    if (prg_size <= 0x40000 && ((r[1] | r[2]) & 16)) {                                      /* SNROM: CHR line 4 is a second off switch */
        int c = r[1];
        if ((r[0] & 16) && ((r[1] ^ r[2]) & 16)) { hw_sync(); if (a12_level()) c = r[2]; }
        else if (r[0] & 16) c = r[1] & r[2];
        if (c & 16) return -1;
    }
    return 0;
}
u8 wram_read(u16 a) { int b = wram_base(); return b < 0 ? a >> 8 : nes.wram[b + (a & 0x1FFF)]; }
void wram_write(u16 a, u8 v) { int b = wram_base(); if (b >= 0) nes.wram[b + (a & 0x1FFF)] = v; }

/* An instruction like INC writes twice: the old value, then the new one. MMC1 ignores the second of two back-to-back writes. */
void mapper_rmw(u16 a, u8 old, u8 v) { mapper_write(a, old); if (mapper_id != 1) mapper_write(a, v); }

/* ----------------------------------------------------------- MMC2 and MMC4 */
/* r[0..3] are CHR banks for (left, tile FD), (left, FE), (right, FD), (right, FE); r[4] PRG; r[5] mirroring; r[6..7] latches */
#define CHR_LATCH (mapper_id == 9 || mapper_id == 10)
static void latch_chr(void) { u8 *r = nes.m_reg; chr4(0, r[r[6]] & 31); chr4(1, r[2 + r[7]] & 31); }
/* Fetching the second half of tile FD or FE makes the cartridge swap that side's graphics for the fetches that follow. */
static void chr_latch(int a) {
    int t = a & 0xFF8, side = a >> 12 & 1;
    if (t != 0xFD8 && t != 0xFE8) return;
    if (mapper_id == 9 && !side && (a & 7)) return; /* MMC2's left side reacts to one address only */
    nes.m_reg[6 + side] = t == 0xFE8; latch_chr();
}
static u8 chr_get(int a);
/* The console fetches a little past the right edge of the screen; those tiles count too. */
static void latch_line_end(void) {
    int v = nes.pv;
    for (int i = 0; i < 2; i++) {
        chr_latch(((nes.ctrl & 0x10) << 8) + nes.vram[nes.nt[(v >> 10) & 3] * 0x400 + (v & 0x3FF)] * 16 + ((v >> 12) & 7) + 8);
        if ((v & 31) == 31) v ^= 0x41F; else v++;
    }
}

/* --------------------------------------------------------------- MMC3 kin */
static void mmc3_sync(void) {
    u8 *r = nes.m_reg; int a = (r[8] & 0x40) ? 2 : 0, x = (r[8] & 0x80) ? 4 : 0, b[8];
    prg8(a, r[6] & 63); prg8(1, r[7] & 63); prg8(2 - a, -2); prg8(3, -1);
    b[0^x] = r[0] & 254; b[1^x] = r[0] | 1; b[2^x] = r[1] & 254; b[3^x] = r[1] | 1;
    for (int i = 0; i < 4; i++) b[(4+i)^x] = r[2+i];
    for (int i = 0; i < 8; i++) {
        if (mapper_id == 119 && (b[i] & 64)) nes.chr[i] = CHR_IN_RAM | (b[i] & 7);      /* TQROM: ROM and RAM side by side */
        else chr1(i, mapper_id == 119 ? b[i] & 63 : mapper_id == 118 ? b[i] & 127 : b[i]);
    }
    if (mapper_id == 118) for (int i = 0; i < 4; i++) nes.nt[i] = b[i] >> 7;            /* TxSROM: CHR line 7 picks the nametable */
}

/* ------------------------------------------------------------------- hooks */
static void mappers_a_sync(void) {
    u8 *r = nes.m_reg;
    switch (mapper_id) {
    case 9: prg8(0, r[4] & 15); prg8(1, -3); prg8(2, -2); prg8(3, -1); latch_chr(); nt_set(!(r[5] & 1)); break;
    case 10: prg16(0, r[4] & 15); prg16(1, -1); latch_chr(); nt_set(!(r[5] & 1)); break;
    case 13: prg32(0); chr4(0, 0); chr4(1, r[0] & 3); break;
    case 118: case 119: mmc3_sync(); break;
    case 185: { /* the "bank" is really a copy-protection key: with the wrong one the graphics chip is off */
        int on = submapper >= 4 && submapper < 8 ? (r[0] & 3) == submapper - 4 : (r[0] & 3) && r[0] != 0x13;
        prg16(0, 0); prg16(1, -1); chr8(0); if (!on) for (int i = 0; i < 8; i++) nes.chr[i] = CHR_OFF;
        break; }
    }
}
static int mappers_a_write(u16 a, u8 v) {
    if (!CHR_LATCH) return 0;
    if (a >= 0xF000) nes.m_reg[5] = v; else if (a >= 0xB000) nes.m_reg[(a >> 12) - 0xB] = v; else if (a >= 0xA000) nes.m_reg[4] = v;
    return 1;
}
static void mappers_a_reset(void) {
    if (CHR_LATCH) { nes.m_reg[6] = nes.m_reg[7] = 1; nes.m_reg[5] = mirror_mode != 1; }
    if (mapper_id == 118 || mapper_id == 119) nes.m_reg[7] = 1;
}
