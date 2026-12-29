"""The true contents of every test level. gen.py turns this into data for the NES programs and check.py into the
picture that ought to be there, so both always agree. Nothing here comes from a real game."""
import numpy as np
HEXROWS = {'0':(7,5,5,5,7),'1':(2,6,2,2,7),'2':(7,1,7,4,7),'3':(7,1,7,1,7),'4':(5,5,7,1,1),'5':(7,4,7,1,7),'6':(7,4,7,5,7),'7':(7,1,1,2,2),
 '8':(7,5,7,5,7),'9':(7,5,7,1,7),'A':(2,5,7,5,5),'B':(6,5,6,5,6),'C':(7,4,4,4,7),'D':(6,5,5,5,6),'E':(7,4,6,4,7),'F':(7,4,6,4,4)}
SOLID = 0xFF
def glyph(n):
    g = np.zeros((8, 8), bool)
    for k, ch in enumerate('%02X' % n):
        for y, bits in enumerate(HEXROWS[ch]):
            for x in range(3):
                if bits >> (2 - x) & 1: g[2 + y, 1 + 4*k + x] = 1
    return g
def tile(n, variant=0):
    """8x8 colour numbers 0-3. Row 0 is backdrop, column 0 a coloured edge, the rest a solid ground with the number n on it."""
    if n == SOLID: return np.ones((8, 8), np.uint8)
    t = np.ones((8, 8), np.uint8); t[:, 0] = 2; t[glyph(n)] = 3; t[0] = 0
    if variant == 1: t = np.array([0, 3, 2, 1], np.uint8)[t]
    if variant == 2: t = np.array([0, 2, 1, 3], np.uint8)[t]
    return t
def sprite_tile(n):
    t = np.zeros((8, 8), np.uint8)
    if n < 2: return t                       # blank, used for masks
    if n >= 0xFE: return t + 1
    t[glyph(n)] = 3; t[7] = 1; t[0] = 2
    return t
TILES = [np.array([tile(n, v) for n in range(256)]) for v in range(3)]
SPRITES = np.array([sprite_tile(n) for n in range(256)])
def fix(t): return 0xFE if t == SOLID else t

class Level:
    """tiles[col, row], pals[col, row] in 8-pixel cells"""
    def __init__(s, cols, rows): s.tiles = np.zeros((cols, rows), int); s.pals = np.zeros((cols, rows), int); s.w, s.h = cols, rows
    def picture(s, variant=0):
        p = TILES[variant][s.tiles]                                    # col,row,8,8
        p = np.where(p > 0, p + 4*s.pals[:, :, None, None], 0)
        return p.transpose(1, 2, 0, 3).reshape(s.h*8, s.w*8).astype(np.uint8)
def plain(lvl, cols=96, rows=30, colpal=False):
    L = Level(cols, rows)
    for c in range(cols):
        for r in range(rows):
            L.tiles[c, r] = fix((c + 96*lvl) & 255 if r % 2 == 0 else (r*7 + c*3 + 128*lvl + 5) & 255)
            L.pals[c, r] = (c//2*5 + (0 if colpal else r//2*3) + c//8 + lvl) & 3
    return L
def table(ts):
    """tile set ts: block number -> upper left, lower left, upper right, lower right pattern"""
    b = np.arange(256)
    if ts == 0: t = [b, b*3 + 1, b ^ 0x55, b*5 + 7]
    else: t = [b ^ 0xC3, b*5 + 9, b + 0x40, b*3 + 0x81]
    return np.array([[fix(int(v) & 255) for v in q] for q in t])
SCREENS = 6
def blocks(lvl):
    B = np.zeros((SCREENS*16, 27), int)
    for x in range(SCREENS*16):
        for r in range(27): B[x, r] = (x + 128*lvl + 5 if r % 2 == 0 else x*37 + r*29 + (x*r >> 2) + 77*lvl) & 255
    return B
def blocks_ends(lvl, pad=0):
    """the same in the middle, with things at both ends; pad: with that many columns beyond, as they should look"""
    B = blocks(lvl); n = B.shape[0]
    for k in list(range(18)) + list(range(n - 18, n)):
        B[k] = 0x80 + 128*0; B[k, 25] = B[k, 26] = 0x54; B[k, 24] = 0x60 + k % 2; B[k, 13] = 0xA8 if k % 3 else 0x81; B[k, 14] = 0x81
    for e, c in ((0, 0x55), (n - 1, 0x57)): B[e, 25] = B[e, 26] = c; B[e, 16:20] = 0x71; B[e, 20:23] = 0x41; B[e, 12] = 0x42
    if pad:
        B[0, 25:27] = B[n - 1, 25:27] = 0x54 # the corner pieces give way to the ground that goes on
        out = np.full((pad, 27), 0x80); out[:, 25] = out[:, 26] = 0x54; out[:, 16:20] = 0x71; out[:, 14] = 0x81; out[:, 24] = 0x60 + np.arange(pad) % 2
        # row 13: a solid block or not, depending on where the row of three stops
        l, r = out.copy(), out.copy(); l[:, 13] = 0x81; r[:, 13] = 0xA8; B = np.vstack([l, B, r])
    return B
def blocky(lvl, B=None):
    B, T = blocks(lvl) if B is None else B, table(lvl); L = Level(B.shape[0]*2, 54)
    for q, (dx, dy) in enumerate([(0, 0), (0, 1), (1, 0), (1, 1)]):
        L.tiles[dx::2, dy::2] = T[q][B]; L.pals[dx::2, dy::2] = B >> 6
    return L

# every program first shows a 'title' of junk, which it leaves behind in video memory.
# paths: ('load', level, camx, camy, frames with the screen off) and ('move', dx, dy, frames)
GO = [('title',25),('load',0,0,0,12),('move',0,0,20),('move',2,0,120),('move',1,0,37),('move',3,0,60),('move',2,0,25),('move',0,0,10),
      ('move',-3,0,70),('move',4,0,20),('move',-1,0,30),('move',-4,0,82),('move',0,0,12),('move',5,0,60),('move',0,0,10)]
CHANGE = [('title',25),('load',0,0,0,12),('move',2,0,128),('move',0,0,6),('load',1,256,0,12),('move',0,0,10),('move',1,0,30),('move',2,0,60),
      ('move',-3,0,60),('load',0,226,0,6),('move',0,0,10),('move',-2,0,50),('move',2,0,40),('load',1,0,0,6),('move',0,0,10),('move',4,0,64)]
UPDOWN = [('title',25),('load',0,0,0,12),('move',0,0,10),('move',0,2,120),('move',0,1,23),('move',0,3,150),('move',0,-4,90),('move',0,2,40),('move',0,-1,40)]
STEPS = [('title',25),('load',0,128,0,12),('move',0,0,10)] + [('move',0,8,1),('move',0,0,3)]*50 + [('move',0,-8,1),('move',0,0,2)]*30
BOTH = [('title',25),('load',0,0,239,12),('move',0,0,20),('move',2,0,120),('move',1,-1,60),('move',3,1,60),('move',2,-2,60),('move',-3,0,60),('move',0,1,60),
      ('move',-4,2,20),('load',1,512,239,12),('move',0,0,10),('move',2,0,60),('move',-3,-3,60),('move',-4,1,60),('load',0,0,100,6),('move',0,0,20),('move',3,1,100)]
STILL = [('title',25),('load',0,0,0,12),('move',0,0,60)]
A, B, X = 'level', 'bar', 'loose'
WHOLE = [(0, 240, A)]
SPR = [(252, 100, 0, 0)]                      # x, top line, palette, behind: a solid sprite across the right edge
class P:
    def __init__(s, src, defs, path, mirror=1, mapper=0, zones=WHOLE, levels=None, masked=0, sprites=SPR, note=''): s.__dict__.update(locals()); del s.__dict__['s']
FLAT = [lambda: plain(0), lambda: plain(1)]
SMB = [lambda: blocky(0), lambda: blocky(1)]
BAR4 = [(0, 26, B), (26, 34, X), (34, 240, A)]
BAR192 = [(0, 189, A), (189, 195, X), (195, 240, B)]
# kind (its pattern and colours), block column, line on the screen; sorted by column
THINGS = [(0x11, 5, 40), (0x13, 14, 24), (0x15, 17, 160), (0x17, 20, 40), (0x19, 21, 40), (0x1B, 22, 40), (0x1D, 23, 120), (0x1F, 24, 120), (0x21, 25, 136), (0x23, 33, 24),
          (0x25, 39, 40), (0x27, 40, 136), (0x29, 55, 144), (0x2B, 62, 160), (0x2D, 70, 40), (0x2F, 71, 24), (0x31, 80, 160)]
WALK = [('title',25),('load',0,0,239,12),('move',0,0,40),('move',2,0,150),('move',0,0,60),('move',1,0,120),('move',4,0,90),('move',-3,0,140),('move',2,0,100),('move',0,0,90),('move',-1,0,120),
        ('load',0,400,239,12),('move',0,0,40),('move',2,0,60),('load',0,32,239,12),('move',0,0,30),('move',3,0,60)]   # starting again elsewhere, after the picture has been wide for a while
ENDS = [('title',25),('load',0,0,239,12),('move',0,0,40),('move',2,0,60),('move',-3,0,40),('move',0,0,20),('move',4,0,160),('move',4,0,160),('move',0,0,40),('move',-2,0,60),('move',5,0,24),('move',0,0,20)]
PROGS = {
 'h_vert':     P('horiz', dict(NC=64, AHEAD=4, MASK=0x1E), GO, levels=FLAT, note='vertical mirroring, loads 4 columns ahead, junk beyond them'),
 'h_bar':      P('horiz', dict(NC=64, AHEAD=4, MASK=0x1E, BAR=4), GO, levels=FLAT, zones=BAR4, note='the same under a fixed status bar split by sprite 0'),
 'h_change':   P('horiz', dict(NC=64, AHEAD=4, MASK=0x1E), CHANGE, levels=FLAT, note='sudden level changes while the screen is off'),
 'h_mask':     P('horiz', dict(NC=64, AHEAD=4, MASK=0x18), GO, levels=FLAT, masked=1, note='left column hidden by the game'),
 'h_hmir':     P('horiz', dict(NC=32, AHEAD=0, MASK=0x18), CHANGE, levels=FLAT, mirror=0, masked=1, note='horizontal mirroring: nothing but memory can fill the margins'),
 'v_scroll':   P('vert', dict(NC=32, STEP=2), UPDOWN, levels=[lambda: plain(0, 32, 120, True)], mirror=0, note='vertical scrolling, nothing exists beside the screen'),
 'v_wide':     P('vert', dict(NC=64, STEP=8), STEPS, levels=[lambda: plain(0, 64, 120, True)], note='vertical scrolling with real columns on both sides'),
 'blocks':       P('blocks', dict(DECOY=0), BOTH, levels=SMB, mirror=0, mapper=4, zones=BAR192, masked=1, note='SMB3 memory layout, MMC3 interrupt status bar'),
 'blocks_decoy': P('blocks', dict(DECOY=1), BOTH, levels=SMB, mirror=0, mapper=4, zones=BAR192, masked=1, note='the same, but $6000 holds a different level than the one drawn'),
 'blocks_bar':   P('blocks', dict(DECOY=0, BAR=1), BOTH, levels=SMB, mirror=0, mapper=4, zones=BAR192, masked=1, note='the bar is plain at the right edge only; both sides must carry that on'),
 'blocks_blank': P('blocks', dict(DECOY=0, BAR=1, BLANK=1), BOTH, levels=SMB, mirror=0, mapper=4, zones=BAR192, masked=1, note='picture off for a line above the bar, as in the real game: "hide lines" must leave no stripe'),
 'blocks_ends':  P('blocks', dict(DECOY=0, ENDS=1), ENDS, levels=[lambda: blocky(0, blocks_ends(0)), lambda: blocky(1, blocks_ends(1))], mirror=0, mapper=4, zones=BAR192, masked=1, note='ground, walls and hills at both ends (checked by ends.py)'),
 'blocks_things': P('blocks', dict(DECOY=0, THINGS=1), WALK, levels=SMB, mirror=0, mapper=4, zones=BAR192, masked=1, note='walking things in SMB3-like memory (checked by things.py)'),
 'sprites':    P('sprites', dict(TALL=0), STILL, mirror=0, note='12 on a line, masks, screen edge'),
 'sprites16':  P('sprites', dict(TALL=1), STILL, mirror=0, note='the same with 8x16 sprites'),
}
def patch(p):
    """the solid tile of a bar that is plain at one edge, in the bar's own table"""
    for v in (2,): TILES[v][0x9F] = 1 if p.src == 'blocks' and p.defs.get('BAR') else tile(0x9F, v)
def frames(path):
    """What is on screen after each vertical blank: None while the screen is off, 'title', or (load number, level, camx, camy)"""
    out, n = [], -1; l = x = y = 0
    for op in path:
        if op[0] == 'load': n += 1; _, l, x, y, k = op; out += [None]*k + [(n, l, x, y)]
        elif op[0] == 'title': out += ['title']*op[1]
        else:
            for _ in range(op[3]): x += op[1]; y += op[2]; out.append((n, l, x, y))
    return out
# sprites test: (x, OAM y, tile number, attributes, group) in OAM order; groups say what each one is for
def sprite_list(tall):
    o = [(40, 15, 0xFF, 0x20, 'zero')]
    odd = lambda n: n*2 + 1 if tall else n
    o += [(12 + i*19, 40, odd(0x11 + i), i & 3, 'twelve') for i in range(12)]
    o += [(8, 72, tall, 0, 'mask')]*8 + [(60 + i*30, 72, odd(0x21 + i), 1, 'behind mask A') for i in range(4)]
    o += [(20 + i*24, 104, tall, 0, 'mask') for i in range(8)] + [(60 + i*30, 104, odd(0x31 + i), 2, 'behind mask B') for i in range(4)]
    o += [(10 + i*20, 136, odd(0x41 + i), 3, 'edge') for i in range(7)] + [(252, 136, odd(0x48), 0, 'edge'), (200, 136, odd(0x49), 1, 'edge'), (250, 136, odd(0x4A), 2, 'edge')]
    o += [(251, 165, odd(0x51), 0x21, 'behind level')]
    return o
def sprite_bg():
    """number rows at the top and at the right, plain backdrop elsewhere; tile 0x100 = blank"""
    t = np.full((32, 30), 0x100); t[:, 2:4] = np.arange(32)[:, None] + 0x60; t[28:, 20:24] = np.arange(4)[:, None] + 0xA0
    return t
if __name__ == '__main__':
    for n, p in PROGS.items(): print(n, len(frames(p.path)), p.note)
