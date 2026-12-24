# compares raw RGBA dumps: err.py REF W H NAME=FILE... ; per frame RMS in codes and share of pixels off by more than 1, 2, 4 codes
import sys, numpy as np
ref,W,H=sys.argv[1],int(sys.argv[2]),int(sys.argv[3])
def frames(p):
    a=np.memmap(p,np.uint8,'r'); return a.reshape(-1,H,W,4)[...,:3]
r=frames(ref)
for s in sys.argv[4:]:
    n,p=s.split('=',1); a=frames(p); k=min(len(a),len(r)); o=[]
    worst=0; hist=np.zeros(4)
    for i in range(k):
        d=np.abs(a[i].astype(np.int16)-r[i].astype(np.int16)); m=d.max(-1)
        o.append(float((d.astype(np.float64)**2).mean())); worst=max(worst,int(m.max()))
        hist+=[(m>t).mean() for t in (1,2,4,8)]
    hist/=k
    print(f"{n:24s} frames {k} rms {np.sqrt(np.mean(o)):.4f} worst {worst} share >1 {hist[0]:.5%} >2 {hist[1]:.5%} >4 {hist[2]:.5%} >8 {hist[3]:.5%}")
