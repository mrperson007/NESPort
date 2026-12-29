#!/usr/bin/env python3
"""Builds demo.nes, a small original game to try NESPort with (needs ca65, ld65 and numpy): draws the pictures, lays out the level, assembles demo.s."""
import os, random, subprocess, tempfile
import numpy as np
os.chdir(os.path.dirname(os.path.abspath(__file__))); R = random.Random(7); Z = lambda: np.zeros((16, 16), int); yy, xx = np.mgrid[0:16, 0:16]
tiles = [bytes(16)]; blocks = {}                      # 8x8 patterns; name -> (four patterns, palette)
def chr8(t): return bytes(int(''.join(str(v >> b & 1) for v in row), 2) for b in (0, 1) for row in t)
def pat(t):
    c = chr8(t)
    if c not in tiles: tiles.append(c)
    return tiles.index(c)
def block(name, pal, a): blocks[name] = ([pat(a[y:y+8, x:x+8]) for y in (0, 8) for x in (0, 8)], pal)
block('sky', 0, Z())
def disc(a, x, y, r, v): a[(xx - x)**2 + (yy - y)**2 <= r*r] = v; return a
for n, d in (('cloudL', [(14, 9, 7), (7, 12, 5)]), ('cloudM', [(3, 7, 7), (11, 7, 7)]), ('cloudR', [(1, 9, 7), (8, 12, 5)])):
    a = Z()
    for x, y, r in d: disc(a, x, y + 1, r, 2)
    for x, y, r in d: disc(a, x, y - 1, r, 1)
    a[15] = 0; block(n, 0, a)
a = np.where(xx + yy >= 15, 1, 0); a[xx + yy == 15] = 3; block('hillL', 2, a); block('hillR', 2, a[:, ::-1])
a = Z() + 1; a[4:7, 5] = a[10:13, 11] = 2; block('hill', 2, a)
a = Z() + 2; a[(xx*7 + yy*5) % 23 == 0] = 3; a[(xx*3 + yy*11) % 29 == 0] = 3; block('dirt', 1, a); g = a.copy(); g[:4] = 1; g[4, ::2] = 1; g[5, ::4] = 1; g[0] = 3; block('grass', 1, g)
a = Z(); disc(a, 8, 8, 7, 3); disc(a, 7, 7, 6, 1); a[4:6, 4:6] = 2; a[9:11, 9:11] = 2; block('leaves', 2, a); a = Z(); a[:, 6:10] = 2; a[:, 9] = 3; block('trunk', 1, a)
a = Z(); a[8:, 3] = a[10:, 11] = 1; a[6:9, 2:5] = 3; a[8:11, 10:13] = 3; a[7, 3] = a[9, 11] = 2; block('flowers', 3, a)
a = Z() + 1; a[7] = a[15] = 3; a[:7, 7] = a[8:15, 15] = 3; a[0] = a[8] = 2; block('brick', 3, a)
W = 128; lev = [['sky'] * W for _ in range(15)]; ground = []                             # 16-pixel blocks
h = 12
for x in range(W):
    if x > 10 and x % 9 == 0: h = max(10, min(13, h + R.choice((-1, 1))))
    ground.append(h)
for x in range(3, W - 10, 14):                                                             # hills behind
    n = R.choice((3, 4)); b = min(ground[x:x + 2*n])
    for k in range(n):
        for i in range(k, 2*n - k): lev[b - 1 - k][x + i] = 'hillL' if i == k else 'hillR' if i == 2*n - k - 1 else 'hill'
for x in range(2, W - 6, 9):
    y = R.choice((2, 3, 4)); n = R.choice((1, 2)); lev[y][x] = 'cloudL'; lev[y][x + n + 1] = 'cloudR'
    for i in range(n): lev[y][x + 1 + i] = 'cloudM'
for x in range(12, W - 4, 11):
    if R.random() < .6: lev[ground[x] - 1][x] = lev[ground[x] - 2][x] = 'trunk'; lev[ground[x] - 3][x] = lev[ground[x] - 3][x + 1] = lev[ground[x] - 3][x - 1] = lev[ground[x] - 4][x] = 'leaves'
    else: lev[ground[x] - 1][x] = 'flowers'
for x in range(W):
    for y in range(ground[x], 15): lev[y][x] = 'grass' if y == ground[x] else 'dirt'
cols = b''.join(bytes(blocks[lev[r // 2][c // 2]][0][r % 2 * 2 + c % 2] for r in range(30)) + b'\0\0' for c in range(2 * W))
attr = b''.join(bytes(sum(blocks[lev[min(2*r + j, 14)][2*k + i]][1] << (4*j + 2*i) for j in (0, 1) for i in (0, 1)) for r in range(8)) for k in range(W // 2))
HERO = """
......3333......
.....322223.....
......3333......
..333333333333..
.31111111111113.
.31133111133113.
.31123111123113.
.31111111111113.
.31111333311113.
..333333333333..
.32.31111113.23.
.32.31133113.23.
.33.31111113.33.
....31133113....
...333.33.333...
..3333....3333.."""
SLIME = '\n' + '................\n' * 6 + """.....333333.....
...3311111133...
..311221111113..
..312211111113..
.31133111133113.
.31133111133113.
.31111111111113.
.31111333311113.
.31111111111113.
..333333333333.."""
spr = b''.join(chr8(a[y:y+8, x:x+8]) for s in (HERO, SLIME) for a in [np.array([[0 if q == '.' else int(q) for q in l] for l in s.split()])] for y in (0, 8) for x in (0, 8))
with tempfile.TemporaryDirectory() as t:
    def w(n, d): open(f'{t}/{n}', 'wb').write(d)
    w('cols.bin', cols); w('attr.bin', attr); w('ground.bin', bytes(g*16 for g in ground)); w('chr.bin', b''.join(tiles).ljust(4096, b'\0') + spr.ljust(4096, b'\0'))
    w('slimes.bin', bytes(v for x in range(14, W - 6, 13) for v in ((x*16) & 255, x*16 >> 8)))
    open(f'{t}/cfg', 'w').write('MEMORY { ZP: start=2, size=$FE; HDR: start=0, size=16, fill=yes; PRG: start=$8000, size=$8000, fill=yes, fillval=$FF; CHR: start=0, size=$2000, fill=yes; }\n'
        'SEGMENTS { ZEROPAGE: load=ZP, type=zp; HEADER: load=HDR, type=ro; CODE: load=PRG, type=ro, align=$100; VECTORS: load=PRG, type=ro, start=$FFFA; CHARS: load=CHR, type=ro; }')
    subprocess.run(['ca65', '--bin-include-dir', t, '-o', t + '/o', 'demo.s'], check=True); subprocess.run(['ld65', '-C', t + '/cfg', '-o', 'demo.nes', t + '/o'], check=True)
