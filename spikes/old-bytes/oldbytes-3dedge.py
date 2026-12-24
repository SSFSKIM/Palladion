# a 3D frame at 1x and 2x against the same frame drawn 4x larger and averaged as display light: codes of the shown picture
import sys, numpy as np
W,H=1920,1080
dec=np.where(np.arange(256)/255<=.04045,np.arange(256)/255/12.92,((np.arange(256)/255+.055)/1.055)**2.4).astype(np.float32)
enc=lambda v: np.where(v<=.0031308,12.92*v,1.055*np.maximum(v,1e-9)**(1/2.4)-.055)*255
def mean(p,k):
    a=np.memmap(p,np.uint8,'r').reshape(H*k,W*k,4)
    out=np.zeros((H,W,3),np.float32)
    for y in range(k): 
        r=dec[a[y::k,:,:3]]
        for x in range(k): out+=r[:,x::k]
    return out/(k*k)
def meanE(p,k):
    a=np.memmap(p,np.uint8,'r').reshape(H*k,W*k,4); out=np.zeros((H,W,3),np.float32)
    for y in range(k):
        for x in range(k): out+=a[y::k,x::k,:3]
    return out/(k*k)
n=sys.argv[1]; ref=mean(sys.argv[4],4); one=mean(sys.argv[2],1); two=mean(sys.argv[3],2); R=enc(ref); E=meanE(sys.argv[4],4)
g=np.abs(np.diff(R.max(-1),axis=1,prepend=R[:,:1].max(-1)))+np.abs(np.diff(R.max(-1),axis=0,prepend=R[:1].max(-1))); edge=g>12
for k,v in (("4 samples, as today",one),("16 samples, 4 shades",two)):
  for how in ("as light","at least"):
    # a label's edge is a mean of encoded values and not of light, so its pixels differ from R by definition: "at least" takes, for each
    # pixel, the nearer of the two means, which leaves such edges out and also undercounts the 3D ones
    d=np.abs(enc(v)-R); e2=np.abs(enc(v)-E); 
    if how=="at least": near=(e2**2).sum(-1)<(d**2).sum(-1); d=np.where(near[...,None],e2,d)
    m=d.max(-1)
    print(f"{n:15s} {k:21s} {how:8s} rms {np.sqrt((d**2).mean()):.3f} | where the picture changes fast ({edge.mean():.1%} of it) {np.sqrt((d[edge]**2).mean()):.2f}, elsewhere {np.sqrt((d[~edge]**2).mean()):.3f} | worst {m.max():.0f}, >4 {(m>4).mean():.3%} >16 {(m>16).mean():.3%}",flush=True)
