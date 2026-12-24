# the luma choice by one or two closed steps from today's luma (no search), centre-sited linear player
import sys, numpy as np
src=open(sys.path[0]+'/oldbytes-420.py').read().split('for s in sys.argv')[0]; exec(src)
K=np.array([kr,kg,kb]); enc=lambda v: np.where(v<=.0031308,12.92*v,1.055*np.maximum(v,1e-9)**(1/2.4)-.055)
slope=lambda e: np.where(e<=.04045,1/12.92,2.4/1.055*((np.maximum(e,0)+.055)/1.055)**1.4)
for s in sys.argv[1:]:
    n,p=s.split('=',1); a=np.memmap(p,np.uint8,'r').reshape(-1,H,W,4)[0,...,:3]/255.
    y=a@K; cb=(a[...,2]-y)/(2*(1-kb)); cr=(a[...,0]-y)/(2*(1-kr))
    m=lambda c:(c[::2,::2]+c[1::2,::2]+c[::2,1::2]+c[1::2,1::2])/4
    ub,ur=up(ic(qc(m(cb)))),up(ic(qc(m(cr)))); want=lum(a); Y=y; o=[]
    for i in range(4):
        l=(enc(lum(rgb(iy(qy(Y)),ub,ur)))-enc(want))*255; o.append(f"{i} steps {np.sqrt((l**2).mean()):.3f} (worst {np.abs(l).max():.0f})")
        x=np.clip(rgb(Y,ub,ur),0,1); Y=np.clip(Y+(want-dec(x)@K)/np.maximum(slope(x)@K,1e-3),0,1)
    print(f"{n:14s} brightness rms "+" | ".join(o),flush=True)
