"""After run.py blocks_blank: every frame, option \"hide lines\" on, must have no stripe above the bar (the first frame after a dark screen excepted)."""
import sys,subprocess,collections,numpy as np
import world as w
name=sys.argv[1]; st=w.frames(w.PROGS[name].path); T=len(st)+12
for m in (0,85,64):
    p=subprocess.Popen([f'/tmp/widetest/{name}/dump','--explore',str(T),'/tmp/rep'],stdout=subprocess.PIPE,env={'WIDE_STEP':'1','NESPORT_WIDE':str(m),'NESPORT_STRIPES':'1'})
    bad=collections.defaultdict(list); tot=0
    while True:
        h=p.stdout.read(8)
        if len(h)<8: break
        n,W=np.frombuffer(h,np.int32); p1=np.frombuffer(p.stdout.read(int(W)*960),np.uint32).reshape(240,W); s=st[n-7] if 0<=n-7<len(st) else None
        if s is None or s=='title': continue
        tot+=1; solid=p1[196,-1]
        for y in range(193,240):
            side=np.r_[p1[y,:m],p1[y,256+m:]]
            if m and (side!=p1[196,255+m]).any(): bad['side',min(y,195)].append((int(n),s))
        for y in (193,194):
            if (p1[y]!=p1[195]).any(): bad['row',y].append((int(n),s))
    print('margin',m,tot,'frames'); [print('  ',k,len(v),v[:6]) for k,v in bad.items()]
