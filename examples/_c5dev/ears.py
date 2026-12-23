import sys, time, math
import numpy as np
from palladion.three_d import outlines as O
rng=np.random.default_rng(int(sys.argv[1]) if len(sys.argv)>1 else 0)
def star(c, r, n, rough):
    a=np.sort(rng.uniform(0,2*math.pi,n)); a=a[np.r_[True,np.diff(a)>1e-3]]
    rr=r*(1-rough*rng.uniform(0,1,len(a)))
    return c+np.stack([rr*np.cos(a),rr*np.sin(a)],1)
def touching(loops):
    a=np.vstack(loops); b=np.vstack([np.roll(q,-1,0) for q in loops]); d=b-a
    for i,pt in enumerate(a):
        w=pt-a; t=np.clip((w*d).sum(1)/np.maximum((d*d).sum(1),1e-300),0,1)
        near=np.linalg.norm(w-t[:,None]*d,axis=1)<1e-9
        near&=~((a==pt).all(1)&(np.arange(len(a))==i)); near&=~(b==pt).all(1)
        if near.any() or ((a==pt).all(1).sum()>1): return True
    return False
from collections import Counter
C=Counter()
bad=0;t0=time.time();N=0
for k in range(1500):
    loops=[star(np.zeros(2),5,rng.integers(5,60),rng.uniform(0,.5))]
    if O.area(loops[0])<=0 : continue
    for _ in range(rng.integers(0,6)):
        h=star(rng.uniform(-2.5,2.5,2),rng.uniform(.1,.8),rng.integers(4,20),.6)
        if O.area(h)<=0: continue
        t=loops+[h]
        if O.crossing(t) or not all(O.inside(p,loops[0]) for p in h) or any(O.inside(h[0],q) or O.inside(q[0],h) for q in loops[1:]): continue
        loops.append(h)
    rounded=rng.random()<.3
    if rounded: loops=[np.round(q,1) for q in loops]
    if O.crossing(loops): continue
    ls=[O.straight(q,True) for q in loops]
    try: ps=O.nested(ls)
    except Exception as e: bad+=1; print(k,'nest',e); continue
    for pc in ps:
        q=[l.points for l in pc]
        if any(len(x)<3 for x in q): continue
        N+=1
        f=O.triangles(q)
        if not O.covers(q,f):
            bad+=1; C[(bool(rounded),touching(q))]+=1
            if not touching(q): print('bad',k,rounded,[len(x) for x in q], sum(map(O.area,q)))
print(C,N,'bad',bad,time.time()-t0)
