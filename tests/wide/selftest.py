#!/usr/bin/env python3
"""Tests the checker itself: takes ordinary pictures (made by `run.py --off-only`), adds margins that are right or wrong in
known ways, and makes sure each gets the verdict it deserves. selftest.py [folder used with run.py -o]"""
import subprocess, sys
import numpy as np
import world as w, check
out = sys.argv[1] if len(sys.argv) > 1 else '/tmp/widetest'; M = 85; failed = 0
def shot(name, n):
    p = subprocess.Popen([f'{out}/{name}/dump', '--explore', str(n), '/dev/null'], stdout=subprocess.PIPE, env={'WIDE_STEP': str(n)}); h = np.frombuffer(p.stdout.read(8), np.int32)
    b = np.frombuffer(p.stdout.read(), np.uint32).reshape(240, h[1]).astype(np.int64); p.wait(); return b
def expect(name, what, r, bad, **want):
    global failed
    ok = all((r[k] > 0) == v for k, v in want.items()); failed += not ok
    print('ok  ' if ok else 'BAD ', f'{name}: {what}:', ' '.join(f'{k} {r[k]}' for k in want))
CLEAN = dict(WRONG=False, bar=False, centre=False)
for name, n in dict(h_vert=277, h_bar=277, h_change=257, h_mask=587, h_hmir=327, v_scroll=177, v_wide=147, blocks=227, blocks_decoy=497).items():
    base = shot(name, n); c = check.Checker(name); c.off = 7; st = c.state(n); wide = np.zeros((240, 256 + 2*M), np.int64)
    r, perfect, _ = c.judge(n, base, np.pad(base, ((0, 0), (M, M)))); tab, q, v = c.fit(st, base); back = tab[0]; assert q > 0.9, (name, q)
    perfect = perfect.copy(); perfect[~c.lv] = back; perfect[:, M:M+256] = base; side = np.ones(perfect.shape, bool); side[:, M:M+256] = 0; lv = side & c.lv[:, None]
    t = lambda what, p, **k: expect(name, what, *c.judge(n, base, p)[::2], **k)
    t('the true level', perfect, neutral=False, partial=False, sprite=False, **CLEAN)
    p = perfect.copy(); p[side] = back; t('all backdrop', p, correct=False, partial=False, **CLEAN)
    p = perfect.copy(); p[lv] = 0; t('black', p, WRONG=True, black=True)
    cut = 3 if (st[2] - 3) % 8 else 2; p = perfect.copy(); p[:, :M-cut] = back; t('left half filled to an odd column', p, partial=name != 'v_scroll', **CLEAN)
    p = np.where(lv, np.concatenate([base[:, -M:], base, base[:, :M]], 1), perfect); t('the screen wrapped round', p, WRONG=True)
    p = np.where(lv, np.pad(base, ((0, 0), (M, M)), 'edge'), perfect); t('edge pixels smeared', p, WRONG=True)
    if name != 'v_scroll':
        idx = c.truth(st, M, v); sh = np.roll(perfect, 8, 1); p = np.where(lv & (idx != 255), sh, perfect); t('one column off', p, WRONG=True)
        p = np.where(lv & (idx != 255), np.where(idx % 4 == 0, back, tab[(idx + 4) % 16]), perfect); t('wrong palettes', p, WRONG=True, palette=True)
        other = [x for x in range(len(c.levels)) if x != st[1]]
        if other: i2 = c.truth((0, other[0], *st[2:]), M, v); p = np.where(lv, np.where(i2 == 255, back, tab[i2]), perfect); t('the other level', p, WRONG=True)
        if len(c.pics[st[1]]) > 1: i2 = c.truth(st, M, 1 - v); p = np.where(lv, np.where(i2 == 255, back, tab[i2]), perfect); t('graphics of another moment', p, WRONG=True)
    p = perfect.copy(); p[:, 150] ^= 0x10101; t('middle touched', p, centre=True)
    if c.bar.any(): p = perfect.copy(); y = np.where(c.bar)[0]; p[y[:, None], np.arange(M)] = base[y][:, 40:40+M]; t('level or text beside the status bar', p, bar=True)
for name in ('sprites', 'sprites16'):
    base = shot(name, 80); c = check.Sprites(name)
    def t(what, pic, nolimit, *want):
        global failed
        prob, notes, *_ = c.judge(80, base, pic, nolimit); ok = len(prob) == len(want) and all(any(x in q for q in prob) for x in want); failed += not ok; print('ok  ' if ok else 'BAD ', f'{name}: {what}:', '; '.join(prob) or 'no problems')
    def ideal(m, keep, limit): return c.judge(80, base, np.zeros((240, 256 + 2*m), np.int64), not limit)[2] if keep else None
    for m in (0, M):
        a, b = ideal(m, True, True), ideal(m, True, False); t(f'margin {m}, limit on, right', a, 0); t(f'margin {m}, limit off, right', b, 1)
        t(f'margin {m}, limit on but all drawn', b, 0, 'middle', *(['margins'] if m else [])); t(f'margin {m}, limit off but nothing added', a, 1, 'middle', *(['margins'] if m else []))
    x = ideal(0, True, False).copy(); L, wn, col = c.layers(0, False, False); k = np.isin(wn, [i for i, q in enumerate(L) if q[4].startswith('behind mask')])
    tab = {(p, q): check.mode(x[(np.isin(wn, [i for i, s in enumerate(L) if s[3] == p]) & ~k & (col == q))])[0] for p in (1, 2) for q in (1, 2, 3)}
    for y, X in zip(*np.where(k)): x[y, X] = tab[L[wn[y, X]][3] & 3, col[y, X]]
    t('masks ignored', x, 1, 'mask A: MASK', 'mask B: MASK')
    p = np.pad(base, ((0, 0), (M, M)), constant_values=int(base[120, 128])); p[137:140, 0:4] = p[137:140, M+252:M+256]; t('sprite wrapped to the far side', p, 0, 'margins')
print('CHECKER OK' if not failed else f'{failed} WRONG VERDICTS'); sys.exit(1 if failed else 0)
