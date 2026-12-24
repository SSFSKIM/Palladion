import sys, numpy as np, os
d,base=sys.argv[1],sys.argv[2]; W,H=1920,1080
def fr(p,w,h): return np.memmap(p,np.uint8,'r').reshape(-1,h,w,4)[...,:3]
big=fr(f"{d}/{base}.big",4*W,4*H); mean=[]
for i in range(len(big)):
    a=np.zeros((H,W,3),np.float32)
    for y in range(4):
        for x in range(4): a+=big[i,y::4,x::4]
    mean.append(a/16)
fine=fr(f"{d}/{base}.0.003",W,H)
for t in ("0.003","0.05","0.1","0.2","0.4","0.8"):
    a=fr(f"{d}/{base}.{t}",W,H); s=[];q=[];w1=w2=0;c1=c4=0
    for i in range(len(a)):
        e=np.abs(a[i]-mean[i]); f=np.abs(a[i].astype(np.int16)-fine[i]).max(-1)
        s.append((e**2).mean()); q.append(((a[i].astype(np.float32)-fine[i])**2).mean()); w1=max(w1,e.max()); w2=max(w2,f.max()); c1+=(f>1).mean(); c4+=(f>4).mean()
    n=len(a); print(f"{base} tol {t:5s} | against 4x: rms {np.sqrt(np.mean(s)):.4f} worst {w1:.1f} | against 0.003 px: rms {np.sqrt(np.mean(q)):.4f} worst {w2} >1 {c1/n:.4%} >4 {c4/n:.4%}",flush=True)
