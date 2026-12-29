#!/bin/bash
# smb3_tour.sh PLAY [what] [option=value...]: a tour of every level of SMB3 with PLAY (tests/games/play.c linked with your own translated game), judged by judge.py.
# what: all (default), or parts of names, comma separated: "1Hills", "8", "Ship"... Names are world, kind and place on the map.
# Options: area=2 goes on to each level's second area (behind its pipe or door; "no such area" where there is none), wide=64, step=N (every N-th picture),
# v=3 (pixels a frame), back=1 (and back again), out=DIR (pictures: contact sheets with the worst, default /tmp/smb3_tour), pops=1 (things that appear inside the wide picture).
# It holds nothing of the game: buttons to start, then pokes that put the player on a place of the map and fly him along the level.
exec python3 - "$(cd "$(dirname "$0")" && pwd)" "$@" <<'PY'
import sys, os, re, subprocess
here, play = sys.argv[1:3]; what = sys.argv[3] if len(sys.argv) > 3 and '=' not in sys.argv[3] else 'all'
o = dict(q.split('=', 1) for q in sys.argv[3:] if '=' in q); O = o.get('out', '/tmp/smb3_tour') + '/'; os.makedirs(O, exist_ok=True); W = int(o.get('wide', 85)); play = os.path.abspath(play)
# places on each world's map: row, screen, column (hex) and the kind of scenery
PLACES = {
  1: '200040:Plains 200060:Hills 200080:Hills 2000A0:Plains 400020:HighUp 4000A0:HighUp 4000C0:ToadH 600040:Hills 600060:Fort 8000C0:Fort A00040:Under A00080:HighUp',
  2: '200060:Desert 200080:Hills 4000C0:Desert 600040:Desert 600080:Desert 6000E0:Under 800080:Under A00020:Hills 200120:Desert 400100:Hills 600120:Fort 800100:Desert 800140:Desert',
  3: '200040:Plains 200060:Plains 200080:Plains 400040:HighUp 4000C0:Under 600040:Plains 600080:Fort 800040:Water 800080:Plains 8000A0:Under 8000C0:Water A00040:Under A000A0:Under 200100:HighUp 200140:Plains 400100:Under 400160:Fort 600120:Plains 600140:Under 600160:Under 700180:Hills 800290:Fort 8002D0:Under',
  4: '400020:Giant 4000C0:Plains 600080:Fort 6000E0:Fort 8000C0:Giant 400140:Fort 400180:Giant 4001C0:Giant 800140:Giant 8001C0:Giant',
  5: '200040:Under 200080:Plains 400020:Plains 4000C0:Fort 600040:Fort 800080:Hills 400180:Sky 4001C0:Sky 4001E0:HighUp 600160:Sky 6001A0:Sky 800180:Fort 8001C0:Sky A00120:Fort A00160:Sky A00180:Sky A001E0:Sky',
  6: '400080:Ice 4000A0:Ice 4000C0:Ice 600060:Ice 6000A0:Fort 8000C0:Ice 200160:Under 600100:Under 600140:Ice 600180:Ice 6001C0:Under 800100:Ice 8001C0:Ice A00140:Ice 400200:Ice 600220:Fort 6002C0:Fort 800240:Ice',
  7: '300020:Plains 3000F0:Fort 500020:Plains 5000D0:PipePlant 7000A0:Plains 900030:Desert 9000E0:Hills 300130:Plains 300160:Plains 5001A0:Plains 700100:Plains 700180:Desert 7001C0:Fort 900180:Fort 9001C0:PipePlant',
  8: '300080:Under 700040:Airship 700080:Airship 3001A0:Under 500140:Airship 700160:Giant 700180:Giant 7001A0:Giant 700240:Plains 700280:Fort 900220:Under 700340:Airship 7003C0:Fort',}
GOOD = {1:'200040',2:'600040',3:'200080',4:'4000A0',5:'200040',6:'4000A0',7:'500020',8:'300080'}   # one that can be entered with A; the place is changed right after
def run(n, **e):
    r = subprocess.run([play, str(n)], env=dict(os.environ, NESPORT_STRIPES='1', **e), stderr=subprocess.PIPE, text=True); return r.returncode, [q for q in r.stderr.split('\n') if q and 'not translated ahead' not in q][:1]
def ramlog(n, **e):
    rc, er = run(n, RAMLOG=O + 'ram', **e); d = open(O + 'ram', 'rb').read(); os.remove(O + 'ram'); return rc, er, d
def tour(name, world, place, via=0):
    g = GOOD[world]; t0 = 200 if o.get('area') == '2' else 100; v = int(o.get('v', 3))
    p = ','.join(f'{f}:75={q[:2]},{f}:77={q[2:4]},{f}:79={q[4:]}' for f, q in (('1-6', g), ('7-20', place))) + ',60-9999:552=30,60-9999:736=9,60-9999:5EE=9' + (f',1-20:1E={via:X}' if via else '') + (',120:3DE=1' if t0 == 200 else '')
    b = dict(LOAD=O + f'map{world}', PLAY='4:A 10:', NESPORT_WIDE=str(W)); rc, er, d = ramlog(t0 + 120, POKE=p + f',{t0}-{t0+120}:90|75=70@FD|12,{t0}-{t0+120}:A2|87=C0,{t0}-{t0+120}:CF=0', **b)
    if rc or len(d) < (t0 + 120)*0x2800 or not d[(t0 - 2)*0x2800 + 0x70A]: print(f'{name:22s} no such area'); return
    R = d[(t0 - 2)*0x2800:][:0x2800]; cam = [q[0x12]*256 + q[0xFD] for q in (d[(t0 + k)*0x2800:][:0x100] for k in (20, 119))]
    last, tall, kind = R[0x22], R[0x3EF], R[0x70A]; auto = 0xD3 in R[0x2341:0x2371:3] and cam[1] - cam[0] > 8; x = R[0x75]*256 + R[0x90]
    if tall:
        y = R[0x13]*240 + 16; n = t0 + (y - 0x30)//v; p += f',150:542={max(R[0x13] - 1, 0):X},150-{n}:90|75=78,150-{t0-1}:A2|87%F0={y:X},{t0}-{n}:A2|87%F0={y:X}+-{v:X},150-{n}:CF=0'
    elif auto: n = t0 + 2600; p += f',{t0}-{n}:90|75=70@FD|12,{t0}-{n}:A2|87=C0,{t0}-{n}:CF=0'
    else:
        k = max((last*256 + 0xD8 - x)//v, 1); n = t0 + k; e = x + v*k; p += f',{t0}-{n}:90|75={x:X}+{v:X},{n+1}-{n+60}:90|75={e:X}'; n += 60
        if 'back' in o: p += f',{n+1}-{n+k}:90|75={e:X}+-{v:X}'; n += k
        p += f',{t0}-{n}:A2|87=60,{t0}-{n}:CF=0'
    film = O + 'film'; rc, er = run(n, FILM=f'{film}:{o.get("step", max(2, (n - t0)//160))}', POKE=p, **b)
    j = subprocess.run(['python3', here + '/judge.py', film, O + name + '.png'], capture_output=True, text=True).stdout; os.remove(film)
    m = re.search(r'(\d+) pictures.*right (\S+)%, blank (\S+)%, WRONG (\S+)%; not judged (\S+)%; hops (\d+)', j)
    line = f'{name:22s} scenery {kind:2d} screens {last+1:2d}{" tall" if tall else ""}{" scrolls by itself" if auto else ""}: ' + ('%s pictures, right %s%%, blank %s%%, wrong %s%%, not judged %s%%, hops %s' % m.groups() if m else 'no pictures')
    if m and float(m[5]) < 100: total.append([float(q) for q in m.groups()])
    if 'pops' in o and not tall:
        _, _, d = ramlog(n, POKE=p, **b); pops = 0; get = lambda R, i: (R[0x76+i]*256 + R[0x91+i] - R[0x12]*256 - R[0xFD] + 0x8000 & 0xFFFF) - 0x8000
        for f in range(t0 + 2, len(d)//0x2800):
            P, R = d[(f-1)*0x2800:][:0x800], d[f*0x2800:][:0x800]; pops += sum(not P[0x661+i] and R[0x661+i] and R[0x659+i] < 48 and -W + 8 < get(R, i) < 248 + W for i in range(5))
        line += f', things that pop in {pops}'
    print(line + (f'  EXIT {rc} {er}' if rc or er else ''), flush=True)
total = []; everything = [(f'{w}{q.split(":")[1]}_{q[:6]}', w, q[:6], 0) for w in PLACES for q in PLACES[w].split()] + [(f'{w}Ship', w, GOOD[w], 2) for w in PLACES] + [('1CoinShip', 1, GOOD[1], 11)]
wanted = [t for t in everything if what == 'all' or any(q in t[0] for q in what.split(','))]
for w in sorted({t[1] for t in wanted}): run(640, PLAY='150:S 156: 300:S 306: 420:S 426:', POKE=f'160-440/5:727={w-1}', SAVE=O + f'map{w}')
for t in wanted: tour(*t)
if total:
    c = [q[0]*(100 - q[4]) for q in total]; s = sum(c) or 1; print(f'{len(total)} places judged: right %.1f%%, blank %.1f%%, wrong %.1f%%, hops %d' % (*(sum(a*q[k] for a, q in zip(c, total))/s for k in (1, 2, 3)), sum(q[5] for q in total)))
PY
