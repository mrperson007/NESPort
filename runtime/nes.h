/* NESPort runtime: shared machine state and services used by the translated game. */
#ifndef NES_H
#define NES_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16;
typedef unsigned int u32; typedef unsigned long long u64;

/* Everything a save state has to capture. */
typedef struct {
    u8 a, x, y, s;          /* 6502 registers */
    u8 zr, ng;              /* last results: Z is (zr == 0), N is (ng & 0x80) */
    u8 c, v, d, i;          /* carry, overflow, decimal, interrupt-disable */
    u16 pc;                 /* only used at calls, returns and jumps */
    u64 cyc, next_event;    /* CPU time, and when the hardware next needs attention */
    u8 ram[0x800], wram[0x8000];
    int page[4];            /* 8K PRG page visible at $8000/$A000/$C000/$E000 */
    int chr[8];             /* 1K CHR page visible at each PPU $0400 step */
    int nt[4];              /* nametable mirroring */
    u8 vram[0x1000], chrram[0x8000], pal[32], oam[256];
    /* PPU */
    u64 dots; int line, dot, odd;
    u16 pv, pt; u8 pfx, pw, ctrl, mask, status, oamaddr, readbuf, bus;
    u64 nmi_at;             /* PPU dot at which the pending frame interrupt was raised */
    u64 r2007;              /* when $2007 was last read */
    u8 vbl_hush, skip_dot;
    int ovf_dot;            /* dot of this line at which sprite evaluation will report overflow, 0 if it won't */
    u64 bus_t[3];           /* when the video chip's leftover bus bits 7-6, 5 and 4-0 were last driven */
    u8 nmi_pending, irq_mapper, irq_frame, irq_dmc;
    /* mapper */
    u8 m_reg[16]; u8 m_shift, m_count, irq_latch, irq_count, irq_reload, irq_on;
    u64 m_last;
    struct { u8 reg[8]; u16 chr[8], count; u8 latch, ictl, ysel, ay[16]; int presc, div, noise, noiset, env, envt; /* mappers_b.c */
        struct { u8 r[4], pos, acc; int t; } s[3]; } b;
    struct { /* MMC5 (mapper 5) */
        u8 prgmode, chrmode, protect[2], exmode, nt, fill, fillat, prg[5], chrhi, lastset, split, splity, splitbank;
        u16 chr[12]; u8 irqline, irqon, pending, inframe, count, mul[2], pcm, pcmread, pcmen, pcmirq; int div;
        struct { u8 on, duty, pos, halt, cvol, vol, env, envdiv, start, len; u16 per, t; } pu[2];
        u8 exram[0x400], wram[0xE000]; /* cartridge RAM banks 1-7; bank 0 is the ordinary wram */
    } m5;
    u8 i_old; u64 i_at, branch_at, hold_at, wrote_at, dma_at, dma_from; u8 dma_irq; /* interrupt fine timing */
    /* input */
    u8 strobe, joy[2], shift[2];
    /* APU */
    u64 apu_cyc; int fr_t, fr_mode, fr_irqoff; int fr_delay, fr_new; /* frame counter: cycles since its last restart, and a pending $4017 write */
    struct { u8 halt_new, load, was, on, duty, pos, halt, cvol, vol, env, envdiv, start, len, sw_on, sw_per, sw_neg, sw_sh, sw_div, sw_rel; u16 per, t; } pu[2];
    struct { u8 halt_new, load, was, on, halt, lin, linrel, reload, len, pos; u16 per, t; } tr;
    struct { u8 halt_new, load, was, on, halt, cvol, vol, env, envdiv, start, len, mode; u16 sh, per, t; } no;
    struct { u8 on, irq, loop, out, buf, full, sh, bits, silent, want, start, stop; u16 per, t, addr, len, cur, left; } dm;
    double samp_acc; int samp_n; double samp_t; double hp;
} NES;
extern NES nes;

/* supplied by the translated game */
extern u8 prg[]; extern const u8 chr_rom[];
extern const int prg_size, chr_size, mapper_id, mirror_mode, has_battery, pal_mode, submapper, wram_size, mmc3a;
extern const char game_title[];
typedef void (*Fn)(void);
typedef struct { u32 phys; u16 pc; Fn fn; } Entry;
extern const Entry entries[]; extern const int n_entries;
extern const Fn spare_pages[];

/* services */
u8 mem_read(u16 a); void mem_write(u16 a, u8 v);
u8 io_read(u16 a); void io_write(u16 a, u8 v);
void mapper_write(u16 a, u8 v); void mapper_rmw(u16 a, u8 old, u8 v);
u8 wram_read(u16 a); void wram_write(u16 a, u8 v);
int interrupt(u16 pc); u16 vector(u16 which);
void dispatch(void);
void hw_reset(int power); void hw_sync(void); void mapper_sync(void);
void fatal(const char *msg);
#define IN_RAM(a) ((a) < 0x2000 || ((a) >= 0x5C00 && (a) < 0x8000) || ((a) >= 0x8000 && nes.page[((a) >> 13) & 3] >= 0x1000)) /* cartridge RAM can be switched in at $8000 */

/* platform */
extern u32 screen[256 * 240]; extern short audio[4096]; extern int audio_n;
extern int want_reset, want_quit, want_save, want_load, exploring, no_sprite_limit, no_slowdown, hide_stripes;
void plat_frame(void);
#define WIDE_MAX 88 /* widescreen: most extra pixels on each side */
extern int wide_margin; /* 0 = off */ extern u32 wide_screen[240 * (256 + 2 * WIDE_MAX)]; /* rows of 256 + 2*wide_margin pixels */
void wide_set(int margin);

static u8 *const ram = nes.ram;
#define push(val) (nes.ram[0x100 + nes.s--] = (val))
#define pop() (nes.ram[0x100 + (u8)++nes.s])
static u16 pop16(void) { u16 l = pop(); return (u16)(l | pop() << 8); }
static u8 get_p(void) { return (u8)((nes.c & 1) | (nes.zr ? 0 : 2) | (nes.i ? 4 : 0) | (nes.d ? 8 : 0) | 0x20 | (nes.v ? 0x40 : 0) | (nes.ng & 0x80)); }
static void set_p(u8 p) { nes.c = p & 1; nes.zr = !(p & 2); nes.i = (p >> 2) & 1; nes.d = (p >> 3) & 1; nes.v = (p >> 6) & 1; nes.ng = p & 0x80; nes.next_event = 0; }
#endif
