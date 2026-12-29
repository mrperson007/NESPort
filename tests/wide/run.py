#!/usr/bin/env python3
"""Runs the wide-screen and sprite-limit tests on the source tree this folder is in. See RUN.md."""
import argparse, os, shutil, subprocess, sys
import numpy as np
import world as w, check
HERE = os.path.dirname(os.path.abspath(__file__)); TREE = os.path.dirname(os.path.dirname(HERE)); WINE = os.environ.get('WINE', 'wine')
ap = argparse.ArgumentParser(); ap.add_argument('names', nargs='*'); ap.add_argument('-m', '--margins', default='85,64'); ap.add_argument('-s', '--step', type=int, default=3)
ap.add_argument('-o', '--out', default='/tmp/widetest'); ap.add_argument('-v', action='store_true', help='one line per frame'); ap.add_argument('--off-only', action='store_true', help='only the ordinary picture against the reference emulator')
ap.add_argument('--tree', default=TREE, help='test this source tree instead of the one around this folder'); ap.add_argument('--no-ref', action='store_true'); ap.add_argument('--exe', help='also check this nesport-cli.exe (through wine) at a few frames'); ap.add_argument('--full', action='store_true', help='let the builder do its long automatic test runs'); ap.add_argument('--keep', action='store_true', help="don't rebuild games already in the output folder")
o = ap.parse_args(); OUT = os.path.abspath(o.out); os.makedirs(OUT, exist_ok=True)
names = o.names or [n for n in w.PROGS if n not in ("blocks_things", "blocks_ends")]; margins = [int(x) for x in o.margins.split(',')]; bad_total = []; low = []
def sh(*c, **k):
    r = subprocess.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **k)
    if r.returncode: print(r.stdout.decode(errors='replace')[-3000:]); sys.exit(f'FAILED: {" ".join(c)[:200]}')
    return r.stdout.decode(errors='replace')
def fail(name, what): bad_total.append(f'{name}: {what}'); print('  FAIL', what)
def build(name):
    d = f'{OUT}/{name}'
    if o.keep and os.path.exists(d + '/dump'): return
    shutil.rmtree(d, ignore_errors=True); sh(OUT + '/nesport', *([] if o.full else ['-fast']), '-title', 'x', '-o', d, f'{HERE}/roms/{name}.nes', env=ENV)
    s = d + '/source'; shutil.copy(HERE + '/dump.c', s); sh('gcc', '-w', '-O1', '-Dplat_frame=headless_frame', '-c', 'headless.c', '-o', 'headless.o', cwd=s)
    ram = 'ramcode.c'; sh('gcc', '-w', '-O1', '-o', '../dump', 'game.c', 'spare.c', ram, 'data.c', 'hw.c', 'explore.c', 'dump.c', 'headless.o', '-lm', cwd=s)
ENV = {k: v for k, v in os.environ.items() if not k.startswith('NESPORT_')}
def pictures(name, frames, **env):
    e = dict(ENV, WIDE_STEP=str(o.step), **env); p = subprocess.Popen([f'{OUT}/{name}/dump', '--explore', str(frames), f'{OUT}/{name}/rep'], stdout=subprocess.PIPE, env=e)
    try:
        while True:
            h = p.stdout.read(8)
            if len(h) < 8: break
            n, W = np.frombuffer(h, np.int32); yield int(n), np.frombuffer(p.stdout.read(int(W)*960), np.uint32).reshape(240, W).astype(np.int64)
    except GeneratorExit: p.kill(); p.wait(); raise
    if p.wait(): raise SystemExit(f'{name} stopped with code {p.returncode}')
def reference(name, base):
    """same pictures as cynes? its colours differ, so compare through the best one-to-one colour table"""
    try: from cynes import NES
    except ImportError: print('  reference emulator not installed, skipped'); return
    nes = NES(f'{HERE}/roms/{name}.nes'); last = max(base); ref = {}
    for i in range(1, last + 4): f = nes.step().astype(np.uint32); ref[i] = f[..., 0] << 16 | f[..., 1] << 8 | f[..., 2]; ref.pop(i - 1, None) if not any(i - 1 + k in base for k in range(-3, 4)) else None
    def diff(a, b):
        u, ia = np.unique(a, return_inverse=True); v, ib = np.unique(b, return_inverse=True); t = np.zeros((len(u), len(v)), int); np.add.at(t, (ia.ravel(), ib.ravel()), 1); return a.size - t.max(1).sum()
    if w.PROGS[name].src == 'sprites': # the two $2004 sums: only this chip's exact inner timing decides them, and cynes answers differently
        print('  (the two sums of $2004 readings are left out of the comparison with cynes)'); base = {n: b.copy() for n, b in base.items()}
        for n in base: base[n][208:216, 64:80] = base[n][120, 128]
        for n in ref: ref[n][208:216, 64:80] = ref[n][120, 128]
    some = [n for n in base if n > 40][::max(1, len(base)//12)]; best = min(sorted(range(-3, 4), key=lambda k: abs(k + 1)), key=lambda k: sum(diff(base[n], ref[n+k]) for n in some if n + k in ref))
    d = {n: int(diff(p, ref[n+best])) for n, p in base.items() if n + best in ref and n > 20}; worst = max(d, key=d.get); off = [n for n in d if d[n]]
    print(f'  cynes: {len(d)} pictures compared (shifted {best}), {len(off)} differ' + (f', worst frame {worst}: {d[worst]} pixels' if off else ''))
    if off: check.save(f'{OUT}/{name}_cynes{worst}.png', None, ref[worst+best], base[worst], np.zeros((240, 256), bool))
    if off: low.append(f'{name}: {len(off)} pictures differ from cynes, at most {d[worst]} pixels')
def exe(name, frames, mode, env, want):
    """the shipped Windows program at a few frames must match the Linux build of the same sources"""
    d = f'{OUT}/{name}/win'; wine = ['env', '-i', 'HOME=' + os.environ['HOME'], 'PATH=' + os.environ['PATH'], 'WINEDEBUG=-all', 'WINEPREFIX=' + os.environ.get('WINEPREFIX', os.path.expanduser('~/.wine'))] + [f'{k}={v}' for k, v in env.items()] + [WINE]
    if not (o.keep and os.path.exists(d + '/x.exe')) and not os.path.exists(d + '/x.exe'): sh(*wine[:6], '/usr/lib/wine/wine64', o.exe, '-title', 'x', '-o', d, f'{HERE}/roms/{name}.nes')
    for n in frames:
        sh(*wine, d + '/x.exe', '--explore', str(n + 2), d + '/rep', d + '/shot.ppm', str(n)); g = check.read_ppm(d + '/shot.ppm').astype(np.int64)
        same = g.shape == want[n].shape and (g == want[n]).all(); print(f'  exe {mode} frame {n}: {g.shape[1]}x{g.shape[0]}', 'same as the Linux build' if same else 'DIFFERENT')
        if not same: fail(name, f'exe {mode} frame {n} differs from the Linux build ({g.shape[1]} wide, expected {want[n].shape[1]})')
def main():
    if not (o.keep and os.path.exists(OUT + '/nesport')):
        os.makedirs(OUT + '/tools', exist_ok=True); shutil.copy(os.environ.get('RETRODISASM', TREE + '/build/linux/tools/retrodisasm'), OUT + '/tools/retrodisasm'); sh('go', 'build', '-o', OUT + '/nesport', '.', cwd=o.tree)
    for name in names:
        p = w.PROGS[name]; print(f'== {name}: {p.note}', flush=True); build(name); total = len(w.frames(p.path)) + 12
        base = {n: b.astype(np.uint32) for n, b in pictures(name, total)}; spr = p.src == 'sprites'
        if any(v.shape[1] != 256 for v in base.values()): fail(name, 'the picture is wide although nothing asked for it')
        if not o.no_ref: reference(name, base)
        if spr: C = check.Sprites(name); modes = [(0, 0), (0, 1)] + [(m, l) for m in margins for l in (0, 1)]
        else:
            C = check.Checker(name); off = C.calibrate({n: b.astype(np.int64) for n, b in list(base.items())[10::max(1, len(base)//25)]}); print(f'  level found on screen from frame {off}, {C.quality:.1%} of pixels as they should be')
            if C.quality < 0.9: fail(name, 'the ordinary picture does not show the level'); continue
            modes = [(m, 0) for m in margins]
        if o.off_only: modes = [(0, 0)] if spr else []
        for m, nolimit in modes:
            mode = f'margin {m}' + (', no limit' if nolimit else ''); env = {}
            if m: env['NESPORT_WIDE'] = str(m)
            if nolimit: env['NESPORT_NOLIMIT'] = '1'
            shots = {}; tot = {}; bad = []; k = 0; issues = {}; notes = set(); pick = [sorted(base)[len(base)*i//4] for i in (1, 2, 3)]
            for n, pic in pictures(name, total, **env):
                if pic.shape[1] != 256 + 2*m: fail(name, f'{mode}: the picture is {pic.shape[1]} wide, not {256 + 2*m}: is the option built in?'); break
                if n in pick: shots[n] = pic
                if spr:
                    if n < 60: continue
                    prob, nt, want, b = C.judge(n, base[n].astype(np.int64), pic, nolimit); notes |= set(nt)
                    for q in prob: issues.setdefault(q, []).append(n)
                    if prob and k < 1: k += 1; check.save(f'{OUT}/{name}_m{m}{"_nolimit"*nolimit}_{n}.png', base[n], want, pic, b)
                    continue
                r, want, b = C.judge(n, base[n].astype(np.int64), pic); st = C.state(n); wrong = r['WRONG'] or r['bar'] or r['centre'] or b.any()
                if o.v or wrong and len(bad) < 3: print(f'  frame {n} level/x/y {st[1:] if st and st != 'title' else st or "screen off"}: ' + ' '.join(f'{a} {v}' for a, v in r.items() if v))
                for a, v in r.items(): tot[a] = tot.get(a, 0) + v
                if wrong:
                    bad.append(n)
                    if k < 4 and (k == 0 or n > lastsave + 40): k += 1; lastsave = n; check.save(f'{OUT}/{name}_m{m}_{n}.png', base[n], want, pic, b)
            else:
                if spr:
                    print(f'  {mode}: ' + ('ok' if not issues else 'problems') + ''.join('; ' + x for x in sorted(notes)))
                    for q, f in issues.items(): fail(name, f'{mode}: {q} ({len(f)} pictures, first {f[0]})')
                else:
                    cells = max(1, sum(tot[a] for a in ('correct', 'neutral', 'partial', 'WRONG'))); cov = tot['seen_ok']/max(1, tot['seen'])
                    print(f"  {mode}: correct {tot['correct']/cells:.1%}, neutral {tot['neutral']/cells:.1%}, partial {tot['partial']/cells:.1%}, WRONG {tot['WRONG']} cells (palette only {tot['palette']}, black {tot['black']}); "
                          f"status bar {tot['bar']} px, middle {tot['centre']} px (and {tot['repaired']} px of wrong edge colours put right), edge sprite missing {tot['sprite']} px; {cov:.1%} of the {tot['seen']} cells the player had already seen are filled")
                    if bad: fail(name, f'{mode}: {len(bad)} pictures with something wrong, first {bad[0]}: ' + ', '.join(f'{a} {tot[a]}' for a in ('WRONG', 'bar', 'centre') if tot[a]))
                    if tot['sprite']: low.append(f'{name} {mode}: the sprite across the right edge is cut off in the margin')
                    if cov < 0.8: low.append(f'{name} {mode}: only {cov:.0%} of what the player had already seen is filled in')
                    if name == 'blocks' and tot['correct'] < 0.95*cells: low.append(f"{name} {mode}: only {tot['correct']/cells:.0%} filled although cartridge RAM holds the whole level")
                if o.exe: exe(name, pick, mode, env, shots)
    print('\n' + ('ALL PASSED' if not bad_total else f'{len(bad_total)} FAILURES'));  [print('  FAIL', x) for x in bad_total]
    if low: print('Not wrong, but worth a look:'); [print('  ', x) for x in low]
    print(f'Pictures of failures (expected / actual / wrong pixels in red): {OUT}/*.png'); sys.exit(1 if bad_total else 0)
main()
