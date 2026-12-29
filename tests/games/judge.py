#!/usr/bin/env python3
"""judge.py FILM [OUT.png]: are the sides of a wide picture right? Works for any scrolling game, no knowledge of it needed.
Every place of the level that was ever in the middle of the picture is remembered with the colour it had most often there. Then each
picture's sides are compared with that. Counted per 8x8 cell: right; blank (one plain colour, but there was something); WRONG; unknown (never
in the middle, so it can't be judged). Moving things, animation and palette changes make some honest cells look wrong: look at the pictures too.
Also: hops, cells beside the screen that change from right to blank or back between two pictures (flicker)."""
import sys, numpy as np
from collections import defaultdict
def film(f):
    with open(f, 'rb') as h:
        while True:
            b = h.read(36)
            if len(b) < 36: return
            a = np.frombuffer(b, np.int32); oam = np.frombuffer(h.read(256), np.uint8); yield a, oam, np.frombuffer(h.read(int(a[1])*960), np.uint32).reshape(240, a[1])
def main(f, out=None):
    world = {}; n = 0
    def tiles(a, p, x0, x1):   # -> (generation, column, row), 64 pixels; whole cells between screen x0 and x1
        wx, wy, top, lines, gen = (int(v) for v in a[2:7]); m = (p.shape[1] - 256)//2
        for r in range(-(-(wy + top)//8), (wy + top + lines)//8):
            y = r*8 - wy
            for c in range(-(-(wx + x0)//8), (wx + x1)//8): x = c*8 - wx + m; yield (gen, c, r), p[y:y+8, x:x+8]
    pics = []
    for a, oam, p in film(f):
        if not a[7]: continue
        n += 1; pics.append((a, p[:, :].copy()) if n < 2000 else None)
        for k, t in tiles(a, p, 16, 240): d = world.setdefault(k, {}); b = t.tobytes(); d[b] = d.get(b, 0) + 1
    for k, d in world.items(): world[k] = set(sorted(d, key=d.get)[-6:])    # up to six looks: animation
    tot = defaultdict(int); last = {}; worst = []; hops = 0
    for q in pics:
        if q is None: break
        a, p = q; m = (p.shape[1] - 256)//2; cnt = defaultdict(int); here = {}
        for side in ((-m, 0), (256, 256 + m)):
            for k, t in tiles(a, p, *side):
                w = world.get(k)
                if w is None: v = 'unknown'
                elif t.tobytes() in w: v = 'right'
                elif (t == t[0, 0]).all(): v = 'blank'
                else: v = 'WRONG'
                cnt[v] += 1; here[k] = v
                if k in last and last[k] != v and 'blank' in (v, last[k]): hops += 1
        last = here
        for v in cnt: tot[v] += cnt[v]
        worst.append((cnt['WRONG'], int(a[0]), p))
    s = sum(tot[v] for v in ('right', 'blank', 'WRONG')) or 1
    print(f"{len(pics)} pictures; of cells that can be judged: right {100*tot['right']/s:.1f}%, blank {100*tot['blank']/s:.1f}%, WRONG {100*tot['WRONG']/s:.1f}%; not judged {100*tot['unknown']/(s + tot['unknown']):.0f}%; hops {hops}")
    worst.sort(key=lambda t: -t[0]); print('most wrong cells:', [(b, c) for c, b, _ in worst[:8]])
    if out and worst:
        from PIL import Image
        ims = [Image.fromarray(np.stack([p >> 16 & 255, p >> 8 & 255, p & 255], -1).astype(np.uint8)) for _, _, p in worst[:6]]; W, H = ims[0].size; s = Image.new('RGB', (2*W + 4, 3*H + 8))
        for i, im in enumerate(ims): s.paste(im, (i % 2*(W + 4), i//2*(H + 4)))
        s.save(out)
if __name__ == '__main__': main(*sys.argv[1:3])
