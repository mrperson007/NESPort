/* NESPort runtime: third-party cartridge boards (included by hw.c).
   28 Action 53, 69 FME-7/5B, 21/22/23/25 VRC2/VRC4, 24/26 VRC6, 79 NINA-06, 87, 180, 232. */
static int mapb_on(void) {
    switch (mapper_id) { case 21: case 22: case 23: case 24: case 25: case 26: case 28: case 69: case 79: case 87: case 180: case 232: return 1; }
    return 0;
}
#define VRC4 (mapper_id == 21 || mapper_id == 22 || mapper_id == 23 || mapper_id == 25)
#define VRC6 (mapper_id == 24 || mapper_id == 26)
#define VRC_IRQ ((VRC4 && mapper_id != 22) || VRC6)
static void mir_b(int m) { static const int t[4] = {1, 0, 2, 3}; if (mirror_mode != 4) nt_set(t[m & 3]); }

/* reg use  28: 0 CHR, 1 inner, 2 mode, 3 outer, 4 selected register
            VRC2/4: 0,1 PRG, 2 swap    VRC6: 0 16K PRG, 1 8K PRG
            69: 0-3 PRG for $6000/$8000/$A000/$C000, 4 selected register    232: 0 outer, 1 inner */
static void mapb_reset(void) {
    if (mapper_id == 28) nes.b.reg[3] = 0xFF;
    if (mapper_id == 69) nes.b.reg[0] = 0x40;
    nes.b.noise = 1; nes.b.presc = 341;
}
static void mapb_sync(void) {
    u8 *r = nes.b.reg; int i;
    switch (mapper_id) {
    case 28: {
        int mode = r[2] >> 2 & 3, mask = (2 << (r[2] >> 4 & 3)) - 1, outer = r[3] * 2;
        for (i = 0; i < 2; i++) { /* 16K windows at $8000 and $C000 */
            int b;
            if (mode >= 2 && i == (mode & 1)) b = outer | i;                      /* fixed to the outer bank */
            else b = (outer & ~mask) | ((mode >= 2 ? r[1] : r[1] * 2 | i) & mask);
            prg16(i, b);
        }
        chr8(r[0] & 3); { static const int t[4] = {2, 3, 1, 0}; nt_set(t[r[2] & 3]); } break; }
    case 21: case 22: case 23: case 25:
        prg8(r[2] & 2 ? 2 : 0, r[0] & 31); prg8(1, r[1] & 31); prg8(r[2] & 2 ? 0 : 2, -2); prg8(3, -1);
        for (i = 0; i < 8; i++) chr1(i, mapper_id == 22 ? nes.b.chr[i] >> 1 : nes.b.chr[i]);
        break;
    case 24: case 26: prg16(0, r[0] & 15); prg8(2, r[1] & 31); prg8(3, -1); for (i = 0; i < 8; i++) chr1(i, nes.b.chr[i]); break;
    case 69: for (i = 0; i < 3; i++) prg8(i, r[i + 1] & 63); prg8(3, -1); for (i = 0; i < 8; i++) chr1(i, nes.b.chr[i]); break;
    case 79: prg32(r[0] >> 3 & 1); chr8(r[0] & 7); break;
    case 87: prg16(0, 0); prg16(1, -1); chr8((r[0] & 1) << 1 | (r[0] >> 1 & 1)); break;
    case 180: prg16(0, 0); prg16(1, r[0] & 7); chr8(0); break;
    case 232: prg16(0, (r[0] & 3) * 4 + (r[1] & 3)); prg16(1, (r[0] & 3) * 4 + 3); chr8(0); break;
    }
}
static void vrc_irq(int r, u8 v) { /* 0 latch, 1 control, 2 acknowledge */
    if (r == 0) { nes.b.latch = v; return; }
    nes.irq_mapper = 0;
    if (r == 2) { nes.b.ictl = (nes.b.ictl & ~2) | (nes.b.ictl & 1) << 1; return; }
    nes.b.ictl = v; if (v & 2) { nes.b.count = nes.b.latch; nes.b.presc = 341; }
}
static void vrc_sound(int ch, int r, u8 v) {
    if (ch == 3) { nes.b.s[ch - 1].r[3] = v; return; }
    nes.b.s[ch].r[r] = v;
    if (r == 2 && !(v & 0x80)) { nes.b.s[ch].pos = 0; nes.b.s[ch].acc = 0; }
}
static void mapb_write(u16 a, u8 v) {
    u8 *r = nes.b.reg; int hi = a >> 12;
    switch (mapper_id) {
    case 28:
        if (a >= 0x5000 && a < 0x6000) r[4] = (v >> 6 & 2) | (v & 1);
        else if (a >= 0x8000) { r[r[4]] = v; if (r[4] < 2 && !(r[2] & 2)) r[2] = (r[2] & ~1) | (v >> 4 & 1); }
        break;
    case 21: case 22: case 23: case 25: {
        int s = 0; if (a < 0x8000) return;
        switch (mapper_id) { /* boards wire different address lines to the chip */
        case 21: s = ((a >> 1 | a >> 6) & 1) | ((a >> 2 | a >> 7) & 1) << 1; break;
        case 22: s = (a >> 1 & 1) | (a & 1) << 1; break;
        case 23: s = ((a | a >> 2) & 1) | ((a >> 1 | a >> 3) & 1) << 1; break;
        case 25: s = ((a >> 1 | a >> 3) & 1) | ((a | a >> 2) & 1) << 1; break; }
        if (hi == 8) r[0] = v;
        else if (hi == 9) { if (mapper_id == 22) mir_b(v & 1); else if (s < 2) mir_b(v); else r[2] = v; }
        else if (hi == 10) r[1] = v;
        else if (hi < 15) { int c = (hi - 11) * 2 + (s >> 1); nes.b.chr[c] = s & 1 ? (nes.b.chr[c] & 15) | (v & 31) << 4 : (nes.b.chr[c] & 0x1F0) | (v & 15); }
        else if (mapper_id != 22) { if (s < 2) vrc_irq(0, s ? (nes.b.latch & 15) | v << 4 : (nes.b.latch & 0xF0) | (v & 15)); else vrc_irq(s - 1, v); }
        break; }
    case 24: case 26: {
        int s = a & 3; if (a < 0x8000) return; if (mapper_id == 26) s = (s >> 1) | (s & 1) << 1;
        if (hi == 8) r[0] = v; else if (hi == 9) vrc_sound(s == 3 ? 3 : 0, s, v); else if (hi == 10) { if (s < 3) vrc_sound(1, s, v); }
        else if (hi == 11) { if (s < 3) vrc_sound(2, s, v); else mir_b(v >> 2); }
        else if (hi == 12) r[1] = v; else if (hi < 15) nes.b.chr[(hi - 13) * 4 + s] = v; else if (s < 3) vrc_irq(s, v);
        break; }
    case 69:
        if (hi == 8 || hi == 9) r[4] = v & 15;
        else if (hi == 10 || hi == 11) {
            int k = r[4];
            if (k < 8) nes.b.chr[k] = v; else if (k < 12) r[k - 8] = v; else if (k == 12) mir_b(v);
            else if (k == 13) { nes.b.ictl = v; nes.irq_mapper = 0; }
            else if (k == 14) nes.b.count = (nes.b.count & 0xFF00) | v; else nes.b.count = (nes.b.count & 0xFF) | v << 8;
        } else if (hi == 12 || hi == 13) nes.b.ysel = v; else if (hi >= 14 && nes.b.ysel < 16) { nes.b.ay[nes.b.ysel] = v; if (nes.b.ysel == 13) { nes.b.env = 0; nes.b.envt = 0; } }
        break;
    case 79: if (a < 0x6000 && (a & 0x4100) == 0x4100) r[0] = v; break;
    case 87: if (a >= 0x6000 && a < 0x8000) r[0] = v; break;
    case 180: if (a >= 0x8000) r[0] = v; break;
    case 232: if (a >= 0xC000) r[1] = v; else if (a >= 0x8000) r[0] = v >> 3; break;
    }
}
/* Boards that answer below $8000. Returns 1 when the write was for the board. */
static int mapb_low(u16 a) {
    return a < 0x6000 ? (mapper_id == 28 || mapper_id == 79) : mapper_id == 87;
}
/* FME-7 can show ROM, RAM or nothing at $6000 */
static int mapb_wram(u16 a, u8 *v) {
    u8 r = nes.b.reg[0]; if (mapper_id != 69) return 1;
    if (!(r & 0x40)) { *v = prg[(r & 63) % (prg_size / 0x2000) * 0x2000 + (a & 0x1FFF)]; return 0; }
    if (!(r & 0x80)) { *v = a >> 8; return 0; }
    return 1;
}

/* ---- counters and sound, one CPU cycle at a time */
static const u8 vol5b[32] = {0,0,1,1,1,1,2,2,2,2,3,4,4,5,6,7,8,10,11,13,16,19,22,26,31,37,44,52,62,74,88,105};
static int env_level(void) {
    int sh = nes.b.ay[13], e = nes.b.env, hold;
    if (e < 32) return sh & 4 ? e : 31 - e;
    if (!(sh & 8)) return 0;
    if (sh & 1) { hold = sh & 4 ? 31 : 0; return sh & 2 ? 31 - hold : hold; }
    e &= 63; { int up = (sh & 4) != 0; if ((sh & 2) && e >= 32) up = !up; return up ? e & 31 : 31 - (e & 31); }
}
static void mapb_tick(void) {
    int i;
    if (mapper_id == 69) {
        if ((nes.b.ictl & 0x80) && nes.b.count-- == 0 && (nes.b.ictl & 1)) nes.irq_mapper = 1;
        if (exploring || ++nes.b.div < 16) return;
        nes.b.div = 0;
        for (i = 0; i < 3; i++) { int p = nes.b.ay[i*2] | (nes.b.ay[i*2+1] & 15) << 8; if (++nes.b.s[i].t >= (p ? p : 1)) { nes.b.s[i].t = 0; nes.b.s[i].pos ^= 1; } }
        if (++nes.b.noiset >= 2 * ((nes.b.ay[6] & 31) ? nes.b.ay[6] & 31 : 1)) { nes.b.noiset = 0; nes.b.noise = nes.b.noise >> 1 | ((nes.b.noise ^ nes.b.noise >> 3) & 1) << 16; }
        { int p = nes.b.ay[11] | nes.b.ay[12] << 8; if (++nes.b.envt >= (p ? p : 1)) { nes.b.envt = 0; if (++nes.b.env >= 96) nes.b.env = 32; } }
        return;
    }
    if (VRC_IRQ && (nes.b.ictl & 2)) {
        int clk = 1; if (!(nes.b.ictl & 4)) { nes.b.presc -= 3; clk = nes.b.presc <= 0; if (clk) nes.b.presc += 341; }
        if (clk) { if ((nes.b.count & 255) == 255) { nes.b.count = nes.b.latch; nes.irq_mapper = 1; } else nes.b.count++; }
    }
    if (VRC6 && !exploring) {
        int f = nes.b.s[2].r[3], sh = f & 4 ? 8 : f & 2 ? 4 : 0; if (f & 1) return;
        for (i = 0; i < 3; i++) {
            u8 *q = nes.b.s[i].r; if (!(q[2] & 0x80)) continue;
            if (nes.b.s[i].t) { nes.b.s[i].t--; continue; }
            nes.b.s[i].t = (q[1] | (q[2] & 15) << 8) >> sh;
            if (i < 2) nes.b.s[i].pos = (nes.b.s[i].pos + 1) & 15;
            else { if (++nes.b.s[i].pos >= 14) { nes.b.s[i].pos = 0; nes.b.s[i].acc = 0; } else if (!(nes.b.s[i].pos & 1)) nes.b.s[i].acc += q[0] & 63; }
        }
    }
}
/* CPU cycles until the board could raise its interrupt */
static u64 mapb_irq_in(void) {
    if (mapper_id == 69) return (nes.b.ictl & 0x81) == 0x81 ? (u64)nes.b.count + 1 : ~0ull >> 1;
    if (!VRC_IRQ || !(nes.b.ictl & 2)) return ~0ull >> 1;
    { int n = 255 - (nes.b.count & 255); if (nes.b.ictl & 4) return n + 1; return (nes.b.presc + n * 341 + 2) / 3; }
}
static double mapb_mix(void) {
    int i, sum = 0;
    if (VRC6) {
        for (i = 0; i < 2; i++) { u8 *q = nes.b.s[i].r; if ((q[2] & 0x80) && ((q[0] & 0x80) || nes.b.s[i].pos <= (q[0] >> 4 & 7))) sum += q[0] & 15; }
        if (nes.b.s[2].r[2] & 0x80) sum += nes.b.s[2].acc >> 3;
        return sum * 0.0099;
    }
    if (mapper_id == 69) {
        for (i = 0; i < 3; i++) {
            int m = nes.b.ay[7] >> i, v = nes.b.ay[8 + i];
            if ((nes.b.s[i].pos | (m & 1)) && ((nes.b.noise & 1) | (m >> 3 & 1))) sum += vol5b[v & 16 ? env_level() : (v & 15) ? (v & 15) * 2 + 1 : 0];
        }
        return sum * 0.0018;
    }
    return 0;
}
