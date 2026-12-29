/* Test harness: runs a translated fuzz program and dumps its final state. Not shipped. */
#include "nes.h"
extern u64 mark[2]; extern int nmark;
static int end_pc;
void run_game(void);
void note_missed(u32 p, u16 pc) { (void)p; (void)pc; }
void note_ram(u16 pc, const char *h) { (void)pc; (void)h; }
int plat_state(int s) { (void)s; return 0; }
void fatal(const char *m) { printf("FATAL %s\n", m); exit(0); }
void plat_frame(void) {
    static int n;
    if (nes.pc == end_pc) {
        printf("cyc %llu\nwin %d %d %d\nmem ", mark[1] - mark[0], nes.page[0], nes.page[1], nes.page[2]);
        for (int i = 0; i < 0x800; i++) printf("%02x", nes.ram[i]);
        for (int i = 0; i < 0x2000; i++) printf("%02x", nes.wram[i]);
        printf("\n"); exit(0);
    }
    if (++n > 60) { printf("HANG pc %04X\n", nes.pc); exit(0); }
}
int main(int c, char **v) { (void)c; end_pc = strtol(v[1], 0, 16); run_game(); printf("QUIT\n"); return 0; }
