#!/usr/bin/env python3
"""ends.py -b: does the picture go on beyond both ends of blocks_ends as it should? Every frame, every pixel beside the screen (-b builds first)."""
import sys, numpy as np
import world as w, check, things as t
def test(m):
    pics, ram = t.play(m); C = check.Checker(t.NAME); pad = 8; pic = [w.blocky(0, w.blocks_ends(0, pad)).picture(v) for v in (0, 1)]; bad = []; plain = 0; n1 = 0; total = 480*8 // 8
    for n in range(48, len(pics)):
        st = C.states[n - 7] if n - 7 < len(C.states) else None
        if st in (None, 'title'): continue
        r = ram[n - 1]; cam = int(r[0xFD]) | int(r[0x12]) << 8; st = (st[0], st[1], cam, st[3]); p = pics[n]; tab, q, v = C.fit(st, p[:, m:m+256]); want = tab[pic[v][239:239+189, cam + pad*16 - m:cam + pad*16 + 256 + m]]
        side = np.ones(want.shape, bool); side[:, m:m+256] = 0; side[99:117, m+248:m+264] = 0; X = np.arange(-m, 256 + m) + cam; out = side & ((X < 0) | (X >= w.SCREENS*256)); wrong = side & (p[:189] != want) & (want != -1)   # -1: a colour the middle does not show
        if out.any(): n1 += 1
        if wrong.any(): y, x = np.argwhere(wrong)[0]; bad.append((n, cam, int(wrong.sum()), int(x) - m, int(y)))
    assert max(int(r[0xFD]) | int(r[0x12]) << 8 for r in ram) == w.SCREENS*256 - 256, 'never got to the end'
    print(f'margin {m}: {len(pics)} frames, {n1} with an end of the level in view, {len(bad)} wrong', bad[:6]); return bad
if __name__ == '__main__':
    if '-b' in sys.argv: t.build()
    r = [test(m) for m in (85, 64)]; sys.exit(any(r))
