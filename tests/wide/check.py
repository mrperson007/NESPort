#!/usr/bin/env python3
"""Judges pictures of the test programs. Used by run.py; also works alone on saved pictures:
   check.py PROGRAM BASE.ppm WIDE.ppm FRAME     BASE: margin off, WIDE: same frame with a margin; FRAME: explore frame number
Every 8x8 margin cell gets one verdict:
   correct  what the level really holds there        neutral  the backdrop colour (always allowed: "unknown")
   partial  some of each                              WRONG    anything else, including anything drawn outside the level
WRONG cells are also counted as palette (right pattern, wrong colours) or black (plain black though the backdrop isn't)."""
import sys, os
import numpy as np
import world as w

def rgb(a): return np.stack([a >> 16 & 255, a >> 8 & 255, a & 255], -1).astype(np.uint8)
def read_ppm(f):
    b = open(f, 'rb').read(); p = b.split(None, 4)[:4]; W, H = int(p[1]), int(p[2]); d = np.frombuffer(b[-W*H*3:], np.uint8).reshape(H, W, 3).astype(np.uint32)
    return d[..., 0] << 16 | d[..., 1] << 8 | d[..., 2]
def mode(v):
    u, n = np.unique(v, return_counts=True); return int(u[n.argmax()]), n.max()

class Checker:
    def __init__(s, name):
        s.name, s.p = name, w.PROGS[name]; s.states = w.frames(s.p.path); s.off = None
        w.patch(s.p); s.levels = [f() for f in s.p.levels or []]
        s.pics = [[l.picture(v) for v in ((0, 1) if s.p.mapper == 4 else (0,))] for l in s.levels]
        s.zone = np.empty(240, object)
        for a, b, z in s.p.zones: s.zone[a:b] = z
        s.lv, s.bar, s.loose = [s.zone == z for z in (w.A, w.B, w.X)]
        s.seen_at = s._seen()
    def _seen(s):
        """for every state: which level cells have been on screen since the level was loaded"""
        if s.p.src == 'sprites': return None
        out, seen, last = [], None, None
        ys = np.where(s.lv)[0]
        for st in s.states:
            if st and st != 'title':
                if st[0] != last: seen = np.zeros((s.levels[st[1]].w, s.levels[st[1]].h), bool); last = st[0]
                x0 = (st[2] + 8*s.p.masked) >> 3; x1 = (st[2] + 255) >> 3; new = seen.copy()
                new[max(x0, 0):x1+1, (st[3] + ys[0]) >> 3:((st[3] + ys[-1]) >> 3) + 1] = 1; seen = new
            out.append(seen)
        return out
    def truth(s, st, m, variant):
        """colour numbers for the wide picture, 255 outside the level"""
        pic = s.pics[st[1]][variant]; X = np.arange(-m, 256 + m) + st[2]; Y = np.arange(240) + st[3]
        ok = np.outer((Y >= 0) & (Y < pic.shape[0]), (X >= 0) & (X < pic.shape[1]))
        return np.where(ok, pic[np.clip(Y, 0, pic.shape[0]-1)][:, np.clip(X, 0, pic.shape[1]-1)], 255)
    def colours(s, idx, base):
        """learns which colour each colour number has now from the untouched middle; returns (table, how well it fits)"""
        a = idx[s.lv][:, 8:]; b = base[s.lv][:, 8:]; tab = np.full(256, -1, np.int64); good = 0
        for i in np.unique(a):
            if i != 255: tab[i], n = mode(b[a == i]); good += n
        return tab, good / a.size
    def fit(s, st, base):
        best = max(((*s.colours(s.truth(st, 0, v), base), v) for v in range(len(s.pics[st[1]]))), key=lambda t: t[1]); return best
    def calibrate(s, frames):
        """finds how many frames after power-on the program's own count starts; frames: {number: base picture}"""
        best = (0, 0, 0)         # on a tie 7, which is what the start-up code takes
        for off in range(0, 16):
            q = [s.fit(s.states[n - off], b)[1] for n, b in frames.items() if 0 <= n - off < len(s.states) and s.states[n - off] not in (None, 'title')]
            if q: best = max(best, (round(sum(q)/len(q), 5), off == 7, -off))
        s.off = -best[2]; s.quality = best[0]; return s.off
    def state(s, n): i = n - s.off; return s.states[min(i, len(s.states) - 1)] if i >= 0 else None
    def seen(s, n): return s.seen_at[min(n - s.off, len(s.states) - 1)]

    def judge(s, n, base, wide):
        """-> dict of counts, picture of what was expected, mask of wrong pixels; None while the screen is off"""
        st = s.state(n); m = (wide.shape[1] - 256)//2; mid = wide[:, m:m+256]
        r = dict(correct=0, neutral=0, partial=0, WRONG=0, palette=0, black=0, bar=0, centre=0, outside=0, repaired=0, sprite=0, seen=0, seen_ok=0)
        if st == 'title': return r, base, np.zeros(wide.shape, bool)   # still pictures have no known surroundings; not judged
        if st is None:
            r['centre'] = int((mid != base).sum()); bad = np.zeros(wide.shape, bool)
            side = np.delete(wide, slice(m, m+256), 1); bad[:, :m] = wide[:, :m] != base[0, 0]; bad[:, m+256:] = wide[:, m+256:] != base[0, 0]
            r['bar'] = int(bad.sum()); return r, np.full(wide.shape, base[0, 0]), bad
        tab, q, v = s.fit(st, base); idx = s.truth(st, m, v); back = tab[0]
        want = np.where(idx == 255, back, tab[idx]); level = want.copy()
        spr = np.zeros(wide.shape, bool); sh = 16 if s.p.src == 'blocks' else 8
        for (x, y, pal, behind) in s.p.sprites:
            spr[y:y+sh, m+x:m+x+8] = 1; want[y:y+sh, m+x:m+x+8] = base[y:y+sh, 252:256].flat[0]
        margin = np.ones(wide.shape, bool); margin[:, m:m+256] = 0
        # the middle must not change; a hidden left column may be filled in
        d = mid != base; fixed = d & ~s.bar[:, None] & (mid == want[:, m:m+256]); d &= ~fixed; r['repaired'] = int(fixed.sum())  # colours at the seam put right
        if s.p.masked: d[:, :8] &= (mid[:, :8] != want[:, m:m+8]) & (mid[:, :8] != back) & ~(~s.lv[:, None] & ((mid[:, :8] == base[:, 255:]) | (mid[:, :8] == base[:, 8:9])))
        r['centre'] = int(d.sum())
        bad = np.zeros(wide.shape, bool); bad[:, m:m+256] = d
        # sprite hanging over the edge
        e = spr & margin; miss = e & (wide != want); r['sprite'] = int(miss.sum()); okspr = miss & (wide == level) | miss & (wide == back); bad |= miss & ~okspr
        # status bar: backdrop, black, or the colour at the picture's edge carried on
        for y in np.where(s.bar)[0]:
            for sl, edge in ((slice(0, m), {int(base[y, 0]), int(base[y, 8])}), (slice(m+256, None), {int(base[y, 255])})):
                bad[y, sl] = ~np.isin(wide[y, sl], list(edge | {int(back), 0}))
                if s.p.defs.get('DECOY') == 0 and s.p.defs.get('BAR') and y > 195: bad[y, sl] = wide[y, sl] != int(base[y, 255])   # must be carried on, on both sides
        r['bar'] = int((bad & margin)[s.bar].sum())
        # level cells
        use = margin & s.lv[:, None] & ~spr
        X = (np.arange(-m, 256+m) + st[2]) >> 3; Y = (np.arange(240) + st[3]) >> 3; X0 = X[0]; nx = X[-1] - X0 + 1
        lab = (Y - Y[0])[:, None]*nx + (X - X0)[None]; N = lab.max() + 1
        cnt = lambda c: np.bincount(lab[use & c], minlength=N)
        there = cnt(np.ones(1, bool)) > 0; out = cnt(idx == 255) > 0; t = wide == level; b = wide == back
        wrong = cnt(~t & ~b) > 0; part = cnt(~t) > 0; some = cnt(t & (level != back)) > 0
        empty = there & ~out & (cnt(level != back) == 0)   # a sliver that is backdrop either way says nothing
        right = there & ~out & ~wrong & ~part & ~empty
        r['outside'] = int((out & ~wrong).sum()); r['WRONG'] = int(wrong.sum()); r['correct'] = int(right.sum())
        r['neutral'] = int((part & ~wrong & ~some & ~out).sum()); r['partial'] = int((part & ~wrong & some & ~out).sum())
        if r['WRONG']:
            pal = np.zeros(N, bool)
            for k in range(4):
                alt = np.where(idx == 255, -2, np.where(idx == 0, back, tab[(idx & 3) + 4*k])); pal |= cnt(wide != alt) == 0
            r['palette'] = int((wrong & pal).sum()); r['black'] = int((wrong & (cnt(wide != 0) == 0)).sum()) if back else 0
            bad |= use & wrong[lab] & ~t & ~b
        L = s.levels[st[1]]; cx = np.tile(np.arange(nx) + X0, N//nx); cy = np.repeat(np.arange(N//nx) + Y[0], nx)
        inside = there & ~out & ~empty; known = np.zeros(N, bool); known[inside] = s.seen(n)[cx[inside], cy[inside]]
        r['seen'] = int(known.sum()); r['seen_ok'] = int((known & right).sum())
        return r, np.where(s.loose[:, None] & margin, wide, want), bad

# ---------------------------------------------------------------- the sprite programs
def sprite_layers(tall, m, base, skip_mask, limit):
    """-> winner[line, x] = index into the sprite list or -1, colour number 1-3"""
    L = w.sprite_list(tall); H = 16 if tall else 8; win = np.full((240, 256 + 2*m), -1); col = np.zeros(win.shape, int)
    for y in range(240):
        k = 0
        for i, (x, sy, t, at, grp) in enumerate(L):
            d = y - sy - 1
            if d < 0 or d >= H: continue
            k += 1
            if k > 8 and (limit or skip_mask and grp.startswith('behind mask')): continue
            row = w.SPRITES[((t & 254) + (d >> 3) if tall else t), d & 7]
            for b in range(8):
                X = m + x + b
                if X < win.shape[1] and row[b] and win[y, X] < 0: win[y, X] = i; col[y, X] = row[b]
    return L, win, col
class Sprites:
    """Judges the 'sprites' programs. The base picture itself is checked against the reference emulator by run.py."""
    def __init__(s, name): s.tall = w.PROGS[name].defs['TALL']; s.memo = {}
    def layers(s, m, keep, limit):
        k = (m, keep, limit)
        if k not in s.memo: s.memo[k] = sprite_layers(s.tall, m, None, keep, limit)
        return s.memo[k]
    def judge(s, n, base, pic, nolimit):
        """-> list of problems, notes, expected picture, wrong pixels"""
        m = (pic.shape[1] - 256)//2; L, lw, lc = s.layers(m, True, True); back = int(base[120, 128]); mid = slice(m, m+256)
        tab = {}                                  # sprite colours, learned from the ordinary picture
        for p in range(4):
            for c in (1, 2, 3):
                k = [i for i, q in enumerate(L) if q[3] & 3 == p and not q[3] & 0x20]; a = np.isin(lw[:, mid], k) & (lc[:, mid] == c)
                if a.any(): tab[p, c] = mode(base[a])[0]
        under = np.full(pic.shape, back); under[:, mid] = base
        def draw(win, col):
            o = under.copy()
            for y, x in zip(*np.where(win >= 0)):
                q = L[win[y, x]]
                if not q[3] & 0x20: o[y, x] = tab[q[3] & 3, col[y, x]]
            return o
        kept = draw(*s.layers(m, True, not nolimit)[1:]); shown = draw(*s.layers(m, False, not nolimit)[1:])
        bad = pic != kept; notes, prob = [], []
        behind = [i for i, q in enumerate(L) if q[4] == 'behind level']; _, w2, _ = s.layers(m, True, False); edge = np.isin(w2, behind); edge[:, mid] = 0; bad &= ~edge  # nothing known to be in front of it
        for g in ('behind mask A', 'behind mask B'):
            k = [i for i, q in enumerate(L) if q[4] == g]; _, wn, _ = s.layers(m, False, False); a = np.isin(wn, k)
            if not nolimit: continue
            if not bad[a].any(): notes.append(f'{g}: still hidden')
            elif (pic[a] == shown[a]).all(): prob.append(f'{g}: MASK DEFEATED, sprites the game hid on purpose are visible')
            else: prob.append(f'{g}: partly drawn')
            bad[a] = 0
        base_ok = (draw(lw, lc)[:, mid] == base).all()
        if not base_ok: prob.append('the ordinary picture itself is wrong')
        c = int(bad[:, mid].sum()); e = int(bad.sum()) - c
        if c: prob.append(f'middle: {c} wrong pixels, lines {np.where(bad[:, mid].any(1))[0].min()}-{np.where(bad[:, mid].any(1))[0].max()}')
        if e: q = np.where(bad.any(1))[0]; prob.append(f'margins: {e} wrong pixels, lines {q.min()}-{q.max()}')
        return prob, notes, kept, bad

def save(path, base, want, got, bad):
    """expected above, actual below, wrong pixels in red over a dimmed copy at the bottom"""
    from PIL import Image
    g = rgb(got.astype(np.int64)); r = g//4; r[bad] = (255, 0, 0)
    Image.fromarray(np.concatenate([rgb(want.astype(np.int64)), np.full((4, got.shape[1], 3), 255, np.uint8), g, np.full((4, got.shape[1], 3), 255, np.uint8), r])).save(path)
if __name__ == '__main__':
    name, bf, wf, n = sys.argv[1:5]; n = int(n); base, wide = read_ppm(bf), read_ppm(wf)
    if w.PROGS[name].src == 'sprites':
        prob, notes, want, bad = Sprites(name).judge(n, base, wide, 'nolimit' in sys.argv[5:]); print(*(prob or ['ok']), *notes, sep='\n'); fail = bool(prob)
    else:
        c = Checker(name); c.off = int(os.environ.get('OFFSET', 0)) or c.calibrate({n: base}); r, want, bad = c.judge(n, base, wide)
        print(f'{name} frame {n}, program state (load, level, x, y) {c.state(n)}:', ' '.join(f'{k} {v}' for k, v in r.items())); fail = r['WRONG'] or r['bar'] or r['centre']
    save(f'{name}_{n}.png', base, want, wide, bad); sys.exit(1 if fail else 0)
