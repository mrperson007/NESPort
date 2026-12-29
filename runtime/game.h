/* Vocabulary used by the translated C. Each macro is explained in README.txt. */
#ifndef GAME_H
#define GAME_H
#include "nes.h"
#define A nes.a
#define X nes.x
#define Y nes.y
#define S nes.s
#define zr nes.zr
#define ng nes.ng
#define carry nes.c
#define overflow nes.v
enum { PPU_CTRL = 0x2000, PPU_MASK, PPU_STATUS, OAM_ADDR, OAM_DATA, PPU_SCROLL, PPU_ADDR, PPU_DATA,
    SQ1_VOL = 0x4000, SQ1_SWEEP, SQ1_LO, SQ1_HI, SQ2_VOL, SQ2_SWEEP, SQ2_LO, SQ2_HI, TRI_LINEAR, TRI_UNUSED, TRI_LO, TRI_HI,
    NOISE_VOL, NOISE_UNUSED, NOISE_LO, NOISE_HI, DMC_FREQ, DMC_RAW, DMC_START, DMC_LEN, OAM_DMA, SND_CHN, JOYPAD1, JOYPAD2 };
#define BEGIN u8 t = 0; (void)t; switch (nes.pc) {
#define START default:;
#define END }
#define AT(addr, cycles) case addr: if (nes.cyc >= nes.next_event && interrupt(addr)) return; nes.cyc += cycles
#define T(cycles) nes.cyc += cycles
#define PUSH_RET(ret) (push((u8)(((ret) - 1) >> 8)), push((u8)((ret) - 1)))
#define CALL(fn, ret) do { PUSH_RET(ret); nes.pc = 0; fn(); if (nes.pc != (ret)) return; } while (0)
#define CALL_BANKED(fn, addr, ret) do { int pg_ = nes.page[((ret) >> 13) & 3]; PUSH_RET(ret); nes.pc = (addr); dispatch(); if (nes.pc != (ret) || nes.page[((ret) >> 13) & 3] != pg_) return; } while (0)
#define JUMP(addr) do { nes.pc = (addr); return; } while (0)
#define RETURN do { nes.pc = (u16)(pop16() + 1); return; } while (0)
#define RETURN_INT do { set_p(pop()); nes.pc = pop16(); return; } while (0)
#define BRK(addr) do { push((u8)(((addr) + 2) >> 8)); push((u8)((addr) + 2)); push(get_p() | 0x10); nes.i = 1; nes.pc = vector(0xFFFE); return; } while (0)
#define BANK_WRITE(addr, val, next) do { int pg_ = nes.page[((next) >> 13) & 3]; mapper_write((u16)(addr), val); if (nes.page[((next) >> 13) & 3] != pg_) JUMP(next); } while (0)
#define BANK_RMW(addr, old, val, next) do { int pg_ = nes.page[((next) >> 13) & 3]; mapper_rmw((u16)(addr), old, val); if (nes.page[((next) >> 13) & 3] != pg_) JUMP(next); } while (0)
#define PTR(z) (nes.ram[(u8)(z)] | nes.ram[(u8)((z) + 1)] << 8)
#define ZP(z) nes.ram[(u8)(z)]
/* rotate through carry */
static u8 rol_(u8 v, u8 in) { carry = v >> 7; return (u8)(v << 1 | in); }
static u8 ror_(u8 v, u8 in) { carry = v & 1; return (u8)(v >> 1 | in << 7); }
#define ROL(v) v = rol_(v, carry)
#define ROR(v) v = ror_(v, carry)
#define ROL_WITH(v, in) v = rol_(v, in)
#define ROR_WITH(v, in) v = ror_(v, in)
static u16 word_wrapped(u16 p) { return (u16)(mem_read(p) | mem_read((u16)((p & 0xFF00) | (u8)(p + 1))) << 8); }
static u8 adc(u8 a, u8 m, u8 c) { int r = a + m + c; overflow = (~(a ^ m) & (a ^ r) & 0x80) != 0; carry = r > 255; return (u8)r; }
/* Indexed operands: crossing into the next page costs a cycle, and the chip first reads the address it guessed. */
#define PX(low, index) nes.cyc += ((low) + (index)) >> 8
static void idle_read(u16 b, u8 i) { u16 g = (u16)((b & 0xFF00) | (u8)(b + i)); if (g >= 0x2000 && g < 0x4018) { nes.cyc--; io_read(g); nes.cyc++; } }
static u8 read_idx(u16 b, u8 i) { u16 a = (u16)(b + i); if ((a ^ b) & 0xFF00) { nes.cyc++; idle_read(b, i); } return mem_read(a); }
static u8 read_rmw(u16 b, u8 i) { idle_read(b, i); return mem_read((u16)(b + i)); }
static void write_idx(u16 b, u8 i, u8 v) { idle_read(b, i); mem_write((u16)(b + i), v); }
#define WROTE nes.wrote_at = nes.cyc /* the CPU can't be stopped for a sound sample during a write */
#define LATE_I nes.i_old = nes.i, nes.i_at = nes.cyc /* the old setting still counts for one more interrupt check */
static u8 sbc(u8 a, u8 m, u8 c) { return adc(a, (u8)~m, c); }
#endif
