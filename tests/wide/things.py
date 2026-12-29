#!/usr/bin/env python3
"""After run.py's build of blocks_things: are the walking things drawn beside the screen exactly where they are, and is nothing else there?
   things.py [-b] : -b builds first. Every frame is checked. The picture of frame n shows what the program had in memory at the end of frame n-1."""
import os, subprocess, sys, shutil, numpy as np
import world as w, check
NAME = 'blocks_things' if 'ends' not in sys.argv[0] else 'blocks_ends'; HERE = os.path.dirname(os.path.abspath(__file__)); OUT = '/tmp/widetest'
def build():
    env = {k: v for k, v in os.environ.items() if not k.startswith('NESPORT_')}; os.makedirs(OUT + '/tools', exist_ok=True); shutil.copy(os.environ.get('RETRODISASM', HERE + '/../../build/linux/tools/retrodisasm'), OUT + '/tools/retrodisasm')
    run = lambda *c, **k: subprocess.run(c, check=True, stdout=subprocess.PIPE, env=env, **k); run('go', 'build', '-o', OUT + '/nesport', '.', cwd=HERE + '/../..')
    d = f'{OUT}/{NAME}'; shutil.rmtree(d, ignore_errors=True); run(OUT + '/nesport', '-fast', '-title', 'x', '-o', d, f'{HERE}/roms/{NAME}.nes'); s = d + '/source'; shutil.copy(HERE + '/dump.c', s)
    run('gcc', '-w', '-O1', '-Dplat_frame=headless_frame', '-c', 'headless.c', '-o', 'headless.o', cwd=s); run('gcc', '-w', '-O1', '-g', *os.environ.get('CF', '').split(), '-o', '../dump', 'game.c', 'spare.c', 'ramcode.c', 'data.c', 'hw.c', 'explore.c', 'dump.c', 'headless.o', '-lm', cwd=s)
def play(m, **env):
    T = len(w.frames(w.PROGS[NAME].path)) + 12
    p = subprocess.Popen([f'{OUT}/{NAME}/dump', '--explore', str(T), '/tmp/rep'], stdout=subprocess.PIPE, env=dict({'NESPORT_WIDE': str(m), 'DUMP_RAM': '/tmp/ram.bin'}, **env)); pics = []
    while True:
        h = p.stdout.read(8)
        if len(h) < 8: break
        n, W = np.frombuffer(h, np.int32); pics.append(np.frombuffer(p.stdout.read(int(W)*960), np.uint32).reshape(240, W).astype(np.int64))
    assert p.wait() == 0; return pics, np.fromfile('/tmp/ram.bin', np.uint8).reshape(-1, 0x900)
def sprite(kind):
    """16x16 colour numbers of a thing: its pattern pair, and the same mirrored"""
    a = np.vstack([w.SPRITES[kind & 254], w.SPRITES[kind | 1]])
    return np.hstack([a, a[:, ::-1]])
def test(m):
    pics, ram = play(m); C = check.Checker(NAME); off = 7; bad = []; shown = 0; late = []; cols = {}; early = []
    base = [p[:, m:m+256] for p in pics]
    for n in range(30, len(pics)):
        st = C.states[n - off] if 0 <= n - off < len(C.states) else None
        if st in (None, 'title'): continue
        r = ram[n - 1]; cam = int(r[0xFD]) | int(r[0x12]) << 8; p = pics[n]; st = (st[0], st[1], cam, st[3]); tab, q, v = C.fit(st, base[n]); idx = C.truth(st, m, v); want = np.where(idx == 255, tab[0], tab[idx]); ys = slice(20, 188)
        sprites = np.zeros(p.shape, bool)
        for k in range(5):
            if not r[0x690 + k]: continue
            x = (int(r[0x680 + k]) | int(r[0x688 + k]) << 8) - cam; y = int(r[0xA3 + k]) + 1; t = sprite(int(r[0x671 + k])); pal = int(r[0x671 + k]) >> 1 & 3
            miss = 0
            for yy in range(16):
                for xx in range(16):
                    X = x + xx + m
                    if 0 <= X < p.shape[1] and t[yy, xx] and not sprites[y + yy, X]:
                        c = p[y + yy, X]; key = (pal, int(t[yy, xx])); sprites[y + yy, X] = 1
                        side = X < m or X >= m + 256
                        if not side and X >= m + 8: cols.setdefault(key, int(c))
                        if side and key in cols and cols[key] != c: miss += 1
            if miss: bad.append((n, k, x, 'thing missing or wrong', miss))
            if x < 0 or x >= 256: shown += 1
        # nothing else beside the screen: level or backdrop only (the column at the seam may be unknown)
        mar = np.ones(p.shape, bool); mar[:, m:m+256] = 0; mar &= ~sprites; mar[:20] = 0; mar[188:] = 0; mar[99:117, m+248:m+264] = 0
        wrong = mar & (p != want) & (p != tab[0])
        if wrong.any(): yy, xx = np.argwhere(wrong)[0]; bad.append((n, 'stray', int(wrong.sum()), int(xx) - m, int(yy)))
        # who should be there but was never woken?
        lst = r[0x841:0x8D1].reshape(-1, 3); aw = r[0x810:0x840]; busy = (r[0x661:0x666] != 0).all() or r[0x561] == 0   # (not started yet)
        for i in range(48):
            if lst[i, 0] == 255: break
            d = int(lst[i, 1])*16 - cam
            if not aw[i] and not busy and -m < d + 16 and d < 256 + m and d >= 256 and r[0x5D] == 0: late.append((n, i, d))
    first = {}; 
    for n, i, d in late: first.setdefault(i, []).append((n, d))
    print(f'margin {m}: {len(pics)} frames, {shown} times a thing beside the screen, {len(bad)} wrong', bad[:6]); print('   asleep though its place is in view, with a slot free:', {i: (len(v), v[:2]) for i, v in first.items()})
    bad += [(i, 'woken late', len(v)) for i, v in first.items() if len(v) > 3]
    return bad
if __name__ == '__main__':
    if '-b' in sys.argv: build()
    r = [test(m) for m in (85, 64)]; sys.exit(any(r))
