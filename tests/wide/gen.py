#!/usr/bin/env python3
"""Builds roms/*.nes from src/*.s and world.py (needs ca65 and ld65). gen.py [name...]"""
import os, subprocess, sys, tempfile
import numpy as np
import world as w
HERE = os.path.dirname(os.path.abspath(__file__))
BG = [0x21,0x01,0x11,0x30, 0x21,0x06,0x16,0x36, 0x21,0x09,0x19,0x39, 0x21,0x04,0x14,0x34]
BG2 = [0x0C,0x03,0x13,0x33, 0x0C,0x07,0x17,0x37, 0x0C,0x0A,0x1A,0x3A, 0x0C,0x05,0x15,0x35]
SPR = [0x21,0x28,0x27,0x38, 0x21,0x2A,0x29,0x2B, 0x21,0x24,0x23,0x25, 0x21,0x2C,0x22,0x26]
def by(v): v = [int(x) & 255 for x in v]; return ''.join('        .byte ' + ','.join(map(str, v[i:i+32])) + '\n' for i in range(0, len(v), 32))
def chr_(tiles):
    o = bytearray()
    for t in tiles:
        for bit in (1, 2): o += bytes(int(''.join('1' if v & bit else '0' for v in row), 2) for row in t)
    return bytes(o)
def script(path):
    o = []
    for op in path:
        if op[0] == 'load': _, l, x, y, k = op; o += [1, l, x & 255, x >> 8, y, k]
        elif op[0] == 'title': o += [0, 0, 0, op[1], 0, 0]
        else: o += [0, op[1], op[2], op[3], 0, 0]
    return o + [2]
def half_attr(pals):
    """palette bytes for each pair of columns, both halves alike"""
    o = []
    for c in range(0, pals.shape[0], 2):
        for k in range(8):
            r = k*4; bot = int(pals[c, r+2]) if r + 2 < 30 else 0
            o.append(int(pals[c, r])*5 | bot*0x50)
    return o
def build(name):
    p = w.PROGS[name]; w.patch(p); L = [f() for f in p.levels or []]
    d = 'bgpal:\n' + by(BG + BG2) + 'sprpal:\n' + by(SPR) + 'script:\n' + by(script(p.path))
    defs = dict(p.defs); prg = 0x8000; extra = b''
    if p.src == 'horiz':
        defs.setdefault('BAR', 0); defs['WIDTH'] = L[0].w
        d += 'collo: .byte ' + ','.join(f'<cols{i}' for i in range(len(L))) + '\ncolhi: .byte ' + ','.join(f'>cols{i}' for i in range(len(L))) + '\n'
        d += 'attlo: .byte ' + ','.join(f'<att{i}' for i in range(len(L))) + '\natthi: .byte ' + ','.join(f'>att{i}' for i in range(len(L))) + '\n'
        for i, l in enumerate(L):
            d += f'        .align 256\ncols{i}:\n' + by(np.pad(l.tiles, ((0, 0), (0, 2))).ravel()) + f'att{i}:\n' + by(half_attr(l.pals))
    if p.src == 'vert':
        nc = defs['NC']; defs['HEIGHT'] = L[0].h; pal = L[0].pals[:, 0]
        d += 'attrow:\n' + by([(pal[c]*0x11 | pal[c+2]*0x44) for c in range(0, nc, 4)]) + '        .align 256\nrows:\n' + by(L[0].tiles.T.ravel())
    if p.src == 'blocks':
        defs.setdefault('BAR', 0); defs.setdefault('BLANK', 0); defs.setdefault('THINGS', 0); defs.setdefault('ENDS', 0); defs['WIDTH'] = L[0].w; defs['SCREENS'] = w.SCREENS; prg = 0x4000
        lv = b''
        for l in (0, 1):
            B = w.blocks_ends(l) if defs['ENDS'] else w.blocks(l); lv += b''.join(bytes(int(B[s*16+x, r]) for r in range(27) for x in range(16)) for s in range(w.SCREENS)).ljust(0x1000, b'\xFF')
        rng = np.random.RandomState(1)
        extra = lv + b''.join(w.table(t).astype(np.uint8).tobytes() + rng.randint(0, 256, 0x1C00, np.uint8).tobytes() for t in (0, 1)) + rng.randint(0, 256, 0x6000, np.uint8).tobytes()
    if p.src == 'sprites':
        t = w.sprite_bg(); o = w.sprite_list(p.defs['TALL']); oam = [v for s in o for v in (s[1], s[2], s[3], s[0])]
        d += 'oam:\n' + by(oam + [0xF8]*(256 - len(oam))) + 'bg:\n' + by(list(np.where(t.T == 0x100, 0x00, t.T).ravel()) + [0xE4]*64)
    if defs.get('THINGS'):
        d += 'things_list:\n' + by(sum(([k, c, y] for k, c, y in w.THINGS), []) + [255]*(144 - 3*len(w.THINGS)))
        d += 'things_starts:\n' + by([next((i for i, t in enumerate(w.THINGS) if t[1] >> 4 == s), 255) for s in range(16)])
    tiles = w.TILES[0].copy()
    if p.src == 'sprites': tiles[0] = 0       # a blank pattern for the empty part of the picture
    graphics = chr_(tiles) + (chr_(w.TILES[1]) + chr_(w.TILES[2]) if p.mapper == 4 else b'') + chr_(w.SPRITES)
    with tempfile.TemporaryDirectory() as tmp:
        f = lambda n: os.path.join(tmp, n)
        open(f('defs.inc'), 'w').write(''.join(f'{k} = {v}\n' for k, v in defs.items())); open(f('data.inc'), 'w').write(d)
        open(f('c.cfg'), 'w').write('MEMORY{' + ('O:start=$8000,size=$2000,fill=yes,fillval=$FF;' if defs.get('THINGS') else '') + ('M:start=$%X,size=$%X,fill=yes,fillval=$FF;V:start=$FFFA,size=6;}SEGMENTS{CODE:load=M,type=ro,align=256;VECTORS:load=V,type=ro;' % (0x10000 - prg, prg - 6)) + ('OBJ:load=O,type=ro;' if defs.get('THINGS') else '') + '}')
        subprocess.check_call(['ca65', '-I', tmp, '-I', HERE + '/src', HERE + f'/src/{p.src}.s', '-o', f('a.o'), '-l', f('a.lst')]); subprocess.check_call(['ld65', '-C', f('c.cfg'), f('a.o'), '-o', f('a.bin')])
        code = open(f('a.bin'), 'rb').read()
        if os.environ.get('LIST'): open(HERE + f'/../../../t/{name}.lst', 'w').write(open(f('a.lst')).read())
    if defs.get('THINGS'): extra = extra[:3*0x2000] + code[:0x2000] + extra[4*0x2000:]; code = code[0x2000:]
    assert len(code) == prg
    body = extra + code; assert len(body) % 0x4000 == 0 and len(graphics) % 0x2000 == 0
    head = b'NES\x1A' + bytes([len(body)//0x4000, len(graphics)//0x2000, (p.mapper & 15) << 4 | p.mirror, p.mapper & 0xF0] + [0]*8)
    os.makedirs(HERE + '/roms', exist_ok=True)
    open(HERE + f'/roms/{name}.nes', 'wb').write(head + body + graphics); print(name, len(body), 'code,', len(graphics), 'graphics')
if __name__ == '__main__':
    for n in sys.argv[1:] or w.PROGS: build(n)
