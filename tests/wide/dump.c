/* Test harness, not shipped: the ordinary headless program (explore.c + headless.c), which also writes every WIDE_STEP-th
   finished picture to stdout as: frame number, width, then 240 rows of 32-bit colours. */
#include "nes.h"
extern int wide_margin __attribute__((weak)); extern u32 wide_screen[] __attribute__((weak));
void headless_frame(void);
void plat_frame(void) {
    static int n, step; if (!step) { char *e = getenv("WIDE_STEP"); step = e ? atoi(e) : 1; }
    { static FILE *r; char *e = getenv("DUMP_RAM"); if (e && !r) r = fopen(e, "wb"); if (r) { fwrite(nes.ram, 1, 0x800, r); fwrite(nes.wram + 0x1B00, 1, 0x100, r); } }
    if (++n % step == 0) {
        int wide = &wide_margin && wide_screen && wide_margin > 0, head[2] = {n, wide ? 256 + 2*wide_margin : 256};
        fwrite(head, 4, 2, stdout); fwrite(wide ? wide_screen : screen, 4, (size_t)head[1] * 240, stdout);
    }
    headless_frame(); /* may end the program */
}
