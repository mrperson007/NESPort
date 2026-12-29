/* NESPort runtime: native replacement for the MMC5 cartridge chip (mapper 5). Included by hw.c. */
#define M5 nes.m5
#define M5_RAM 0x1000 /* added to a page number when the window shows cartridge RAM instead of ROM */

static u8 *mmc5_ram(int bank) { bank &= 7; return bank ? M5.wram + (bank - 1) * 0x2000 : nes.wram; }
static void mmc5_window(int slot, int size, u8 v, int rom) {
    for (int i = 0; i < size; i++) {
        int b = (v & 0x7F & ~(size - 1)) + i;
        if (rom || (v & 0x80)) prg8(slot + i, b); else nes.page[slot + i] = M5_RAM + (b & 7);
    }
}
static void mmc5_sync(void) {
    u8 *p = M5.prg; /* $5113-$5117 */
    switch (M5.prgmode) {
    case 0: mmc5_window(0, 4, p[4], 1); break;
    case 1: mmc5_window(0, 2, p[2], 0); mmc5_window(2, 2, p[4], 1); break;
    case 2: mmc5_window(0, 2, p[2], 0); mmc5_window(2, 1, p[3], 0); mmc5_window(3, 1, p[4], 1); break;
    case 3: for (int i = 0; i < 4; i++) mmc5_window(i, 1, p[i + 1], i == 3); break;
    }
}
static void mmc5_power(void) {
    M5.prgmode = 3; M5.chrmode = 3; M5.prg[4] = 0xFF; M5.prg[1] = M5.prg[2] = M5.prg[3] = 0xFF;
    for (int i = 0; i < 2; i++) M5.pu[i].on = 0;
    M5.nt = mirror_mode == 1 ? 0x44 : 0x50; M5.mul[0] = M5.mul[1] = 0xFF; M5.div = 7457;
}
static u8 mmc5_chr_at(u32 a) { return chr_size ? chr_rom[a % (u32)chr_size] : nes.chrram[a & 0x7FFF]; }
static u8 mmc5_chr(int a) {
    int tall = nes.ctrl & 0x20, b = tall && (chr_use == USE_BG || (chr_use == USE_DATA && M5.lastset)), k = 3 - M5.chrmode;
    int size = 0x400 << k, slot = ((a >> 10) & 7) | ((1 << k) - 1); /* the last register of each group is the one that counts */
    if (b) slot = 8 + (slot & 3);
    return mmc5_chr_at((u32)M5.chr[slot] * size + (a & (size - 1)));
}
static u8 mmc5_nt(u16 a) {
    int o = a & 0x3FF;
    switch ((M5.nt >> ((a >> 10) & 3) * 2) & 3) {
    case 0: return nes.vram[o];
    case 1: return nes.vram[0x400 + o];
    case 2: return M5.exmode < 2 ? M5.exram[o] : 0;
    }
    return o < 0x3C0 ? M5.fill : (u8)(M5.fillat * 0x55);
}
static void mmc5_nt_write(u16 a, u8 v) {
    int o = a & 0x3FF, s = (M5.nt >> ((a >> 10) & 3) * 2) & 3;
    if (s < 2) nes.vram[s * 0x400 + o] = v; else if (s == 2 && M5.exmode < 2) M5.exram[o] = v;
}
/* Fetches the background tile for PPU address v; n is its position among the tiles fetched for this line. */
static void mmc5_tile(int v, int n, int *lo, int *hi, int *at) {
    int col = M5.split & 31; u32 ad;
    if ((M5.split & 0x80) && M5.exmode < 2 && (M5.split & 0x40 ? n >= col : n < col)) {
        int y = M5.splity + nes.line; if (y >= 240) y -= 240;
        int c = n & 31; ad = M5.splitbank * 0x1000 + M5.exram[(y >> 3) * 32 + c] * 16 + (y & 7);
        *at = (M5.exram[0x3C0 + (y >> 5) * 8 + (c >> 2)] >> (((y >> 2) & 4) | (c & 2))) & 3;
        *lo = mmc5_chr_at(ad); *hi = mmc5_chr_at(ad + 8); return;
    }
    int tile = mmc5_nt((u16)(v & 0xFFF)), fy = (v >> 12) & 7;
    if (M5.exmode == 1) {
        u8 e = M5.exram[v & 0x3FF]; ad = (u32)((e & 63) | M5.chrhi << 6) * 0x1000 + tile * 16 + fy;
        *lo = mmc5_chr_at(ad); *hi = mmc5_chr_at(ad + 8); *at = e >> 6; return;
    }
    ad = ((nes.ctrl & 0x10) << 8) + tile * 16 + fy; *lo = mmc5_chr(ad); *hi = mmc5_chr(ad + 8);
    *at = (mmc5_nt((u16)((v & 0xC00) | 0x3C0 | ((v >> 4) & 0x38) | ((v >> 2) & 7))) >> (((v >> 4) & 4) | (v & 2))) & 3;
}
static void mmc5_irq(void) { nes.irq_mapper = (M5.pending && M5.irqon) || (M5.pcmirq && M5.pcmen); }
/* Called once near the start of every line: the chip recognises lines by the PPU's fetch pattern. */
static void mmc5_line(void) {
    if (nes.line >= 240 || !(nes.mask & 0x18)) { M5.inframe = 0; return; }
    if (!M5.inframe) { M5.inframe = 1; M5.count = 0; M5.pending = 0; }
    else if (++M5.count == M5.irqline && M5.irqline) M5.pending = 1;
    mmc5_irq();
}
static int mmc5_dots(void) { /* dots until the line interrupt can happen, 0 if it can't */
    if (!M5.irqon || !M5.irqline || M5.irqline >= 240 || !(nes.mask & 0x18)) return 0;
    if (M5.inframe && nes.line < 240) { int w = (M5.irqline - M5.count) * 341 + 5 - nes.dot; if (nes.dot < 5) w -= 341; if (w > 0) return w; }
    return ((LINES - nes.line + M5.irqline) % LINES) * 341 + 5 - nes.dot > 0 ? ((LINES - nes.line + M5.irqline) % LINES) * 341 + 5 - nes.dot : LINES * 341;
}
/* ---- its two extra square channels and sample output */
static void mmc5_sound(void) {
    if (--M5.div <= 0) {
        M5.div = 7457;
        for (int i = 0; i < 2; i++) { ENV(M5.pu[i]); if (M5.pu[i].len && !M5.pu[i].halt) M5.pu[i].len--; }
    }
    if (nes.apu_cyc & 1) for (int i = 0; i < 2; i++) { if (M5.pu[i].t) M5.pu[i].t--; else { M5.pu[i].t = M5.pu[i].per; M5.pu[i].pos = (M5.pu[i].pos + 1) & 7; } }
}
static double mmc5_mix(void) {
    int p = 0;
    for (int i = 0; i < 2; i++) if (M5.pu[i].len && (duty[M5.pu[i].duty] >> M5.pu[i].pos & 1)) p += M5.pu[i].cvol ? M5.pu[i].vol : M5.pu[i].env;
    return (p ? 95.52 / (8128.0 / p + 100) : 0) + M5.pcm * 0.002;
}
static void mmc5_pcm(u8 v) { if (v) { M5.pcm = v; M5.pcmirq = 0; } else M5.pcmirq = 1; mmc5_irq(); nes.next_event = 0; }

/* ---- CPU side */
static u8 mmc5_reg_read(u16 a) {
    u8 v = a >> 8;
    if (a >= 0x5C00) return M5.exmode >= 2 ? M5.exram[a & 0x3FF] : v;
    hw_sync();
    switch (a) {
    case 0x5010: v = M5.pcmirq << 7 | M5.pcmread; M5.pcmirq = 0; mmc5_irq(); nes.next_event = 0; break;
    case 0x5015: v = (M5.pu[0].len > 0) | (M5.pu[1].len > 0) << 1; break;
    case 0x5204: v = M5.pending << 7 | (M5.inframe && nes.line < 240 && (nes.mask & 0x18) ? 0x40 : 0); M5.pending = 0; mmc5_irq(); nes.next_event = 0; break;
    case 0x5205: v = (u8)(M5.mul[0] * M5.mul[1]); break;
    case 0x5206: v = (u8)((M5.mul[0] * M5.mul[1]) >> 8); break;
    }
    return v;
}
static u8 mmc5_read(u16 a) {
    if (a < 0x6000) return mmc5_reg_read(a);
    if (a < 0x8000) return mmc5_ram(M5.prg[0])[a & 0x1FFF];
    int p = nes.page[(a >> 13) & 3]; u8 v = p >= M5_RAM ? mmc5_ram(p - M5_RAM)[a & 0x1FFF] : prg[p * 0x2000 + (a & 0x1FFF)];
    if (M5.pcmread && a < 0xC000) mmc5_pcm(v);
    return v;
}
static void mmc5_write(u16 a, u8 v) {
    if (a >= 0x6000) {
        int p = a < 0x8000 ? M5.prg[0] & 7 : nes.page[(a >> 13) & 3] - M5_RAM;
        if (p >= 0 && M5.protect[0] == 2 && M5.protect[1] == 1) mmc5_ram(p)[a & 0x1FFF] = v;
        return;
    }
    hw_sync_write();
    if (a >= 0x5C00) {
        if (M5.exmode < 2) M5.exram[a & 0x3FF] = M5.inframe && nes.line < 240 && (nes.mask & 0x18) ? v : 0;
        else if (M5.exmode == 2) M5.exram[a & 0x3FF] = v;
        return;
    }
    int i = (a >> 2) & 1;
    if (a >= 0x5113 && a <= 0x5117) { M5.prg[a - 0x5113] = v; mmc5_sync(); }
    else if (a >= 0x5120 && a <= 0x512B) { M5.chr[a & 15] = (u16)(v | M5.chrhi << 8); M5.lastset = a >= 0x5128; }
    else switch (a) {
    case 0x5000: case 0x5004: M5.pu[i].duty = v >> 6; M5.pu[i].halt = v >> 5 & 1; M5.pu[i].cvol = v >> 4 & 1; M5.pu[i].vol = v & 15; break;
    case 0x5002: case 0x5006: M5.pu[i].per = (M5.pu[i].per & 0x700) | v; break;
    case 0x5003: case 0x5007: M5.pu[i].per = (M5.pu[i].per & 0xFF) | (v & 7) << 8; if (M5.pu[i].on) M5.pu[i].len = lens[v >> 3]; M5.pu[i].start = 1; M5.pu[i].pos = 0; break;
    case 0x5010: M5.pcmread = v & 1; M5.pcmen = v >> 7; mmc5_irq(); break;
    case 0x5011: if (!M5.pcmread) mmc5_pcm(v); break;
    case 0x5015: for (i = 0; i < 2; i++) if (!(M5.pu[i].on = v >> i & 1)) M5.pu[i].len = 0; break;
    case 0x5100: M5.prgmode = v & 3; mmc5_sync(); break;
    case 0x5101: M5.chrmode = v & 3; break;
    case 0x5102: case 0x5103: M5.protect[a & 1] = v & 3; break;
    case 0x5104: M5.exmode = v & 3; break;
    case 0x5105: M5.nt = v; break;
    case 0x5106: M5.fill = v; break;
    case 0x5107: M5.fillat = v & 3; break;
    case 0x5130: M5.chrhi = v & 3; break;
    case 0x5200: M5.split = v; break;
    case 0x5201: M5.splity = v; break;
    case 0x5202: M5.splitbank = v; break;
    case 0x5203: M5.irqline = v; break;
    case 0x5204: M5.irqon = v >> 7; mmc5_irq(); break;
    case 0x5205: case 0x5206: M5.mul[a - 0x5205] = v; break;
    }
    nes.next_event = 0;
}
