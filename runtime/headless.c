#include "nes.h"
void run_game(void); void explore_note(u32, u16); void explore_setup(int, const char *, const char *, int); void explore_fail(const char *); void explore_frame(void);
int ghost_fatal(void);
void fatal(const char *m) { if (ghost_fatal()) return; explore_fail(m); }
int plat_state(int s) { static NES sv; if (s) sv = nes; else nes = sv; return 1; }
void note_missed(u32 p, u16 pc) { explore_note(p, pc); }
void explore_ram(u16, const char *); void note_ram(u16 pc, const char *h) { explore_ram(pc, h); }
void plat_frame(void) { explore_frame(); if (getenv("PAD")) { static int n; n++; char *p = getenv("PAD"); nes.joy[0] = 0; while (p && *p) { int f = strtol(p, &p, 10), b = strtol(p + 1, &p, 10); if (n >= f && n < f + 6) nes.joy[0] = b; if (*p == 44) p++; } } }
int main(int c, char **v) { explore_setup(atoi(v[2]), v[3], c > 5 ? v[4] : 0, c > 5 ? atoi(v[5]) : 0); run_game(); return 0; }
