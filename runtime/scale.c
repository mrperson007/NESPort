/* Enlarging the picture to any size with every pixel looking equally big. Each screen pixel shows exactly the part of the picture it
   covers: nearly all lie inside one game pixel and stay sharp, the ones across a border get the mix of both. Included by win.c. */
typedef struct { int from, w; } Cover; /* first game pixel, and how much of the next one shows (0-255 of 256) */
static u32 *big, *big_row[2]; static Cover *big_x, *big_y; static int big_w, big_h, big_sw, big_sh, big_have[2];
static u32 mix(u32 a, u32 b, u32 w) { u32 v = 256 - w; return ((((a & 0xFF00FF) * v + (b & 0xFF00FF) * w) >> 8) & 0xFF00FF) | ((((a & 0xFF00) * v + (b & 0xFF00) * w) >> 8) & 0xFF00); }
static Cover *covers(int s, int d) {
    Cover *c = malloc((d + 1) * sizeof *c); if (!c) return 0;
    for (int i = 0; i < d; i++) { /* in units of 1/d game pixel, screen pixel i covers i*s up to (i+1)*s */
        int a = (int)((u64)i * s / d), over = (int)((u64)(i + 1) * s - (u64)(a + 1) * d); c[i].from = a; c[i].w = over > 0 ? (int)((u64)over * 256 / s) : 0; if (c[i].w > 255) c[i].w = 255;
    }
    return c;
}
static void widen_row(const u32 *in, u32 *out) {
    Cover *c = big_x; for (int i = 0; i < big_w; i++, c++) { u32 p = in[c->from]; if (c->w) p = mix(p, in[c->from + 1], c->w); out[i] = p; }
}
/* Returns the enlarged picture, or NULL if it isn't to be enlarged or there is no memory for it. */
static u32 *enlarge(const u32 *pic, int sw, int sh, int dw, int dh) {
    if (dw < sw || dh < sh) return 0;
    if (dw != big_w || dh != big_h || sw != big_sw || sh != big_sh) {
        free(big); free(big_row[0]); free(big_row[1]); free(big_x); free(big_y); big_w = big_h = 0;
        big = malloc((size_t)dw * dh * 4); big_row[0] = malloc(dw * 4); big_row[1] = malloc(dw * 4); big_x = covers(sw, dw); big_y = covers(sh, dh);
        if (!big || !big_row[0] || !big_row[1] || !big_x || !big_y) return 0;
        big_w = dw; big_h = dh; big_sw = sw; big_sh = sh;
    }
    big_have[0] = big_have[1] = -1;
    for (int y = 0; y < dh; y++) {
        int a = big_y[y].from, w = big_y[y].w; u32 *out = big + (size_t)y * dw;
        if (y && !w && !big_y[y - 1].w && big_y[y - 1].from == a) { memcpy(out, out - dw, dw * 4); continue; }
        if (big_have[a & 1] != a) widen_row(pic + a * sw, big_row[a & 1]), big_have[a & 1] = a;
        if (!w) { memcpy(out, big_row[a & 1], dw * 4); continue; }
        if (big_have[(a + 1) & 1] != a + 1) widen_row(pic + (a + 1) * sw, big_row[(a + 1) & 1]), big_have[(a + 1) & 1] = a + 1;
        u32 *p = big_row[a & 1], *q = big_row[(a + 1) & 1]; for (int x = 0; x < dw; x++) out[x] = p[x] == q[x] ? p[x] : mix(p[x], q[x], w);
    }
    return big;
}
