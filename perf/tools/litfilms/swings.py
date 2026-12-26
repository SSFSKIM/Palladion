"""swings.py EXACT ARM... : folders of NUMBER.png. Means of tiles of 24 pixels, in codes, each arm less the exact:
how far off, how many tiles swing by more than .9 codes RMS about their own mean within 24 frames, and the worst swing."""
import sys, os, zlib, struct
import numpy as np
def png(p):
    b=open(p,'rb').read(); at=8; data=b''
    while at<len(b):
        n,t=struct.unpack(">I4s",b[at:at+8]); d=b[at+8:at+8+n]; at+=12+n
        if t==b'IHDR': w,h=struct.unpack(">II",d[:8])
        if t==b'IDAT': data+=d
    a=np.frombuffer(zlib.decompress(data),np.uint8).reshape(h,1+3*w)
    assert not a[:,0].any()
    return a[:,1:].reshape(h,w,3)
T=24
def tiles(p):
    a=png(p).astype(np.float32); h,w=a.shape[0]//T*T,a.shape[1]//T*T
    return a[:h,:w].reshape(h//T,T,w//T,T,3).mean((1,3))
def load(d,names): return np.stack([tiles(f"{d}/{n}") for n in names])
exact,arms=sys.argv[1],sys.argv[2:]
names=sorted(set.intersection(*[set(n for n in os.listdir(d) if n.endswith(".png")) for d in [exact]+arms]),key=lambda n:int(n[:-4]))
E=load(exact,names)
print(f"{len(names)} frames {names[0]} to {names[-1]}")
print(f"{'arm':10s} {'off':>6s} {'swing>.9':>9s} {'>.34':>5s} {'worst p-p':>10s} {'at tile,frame':>16s} {'median swing':>13s}")
kept={}
for d in arms:
    e=(load(d,names)-E)@np.array([.2126,.7152,.0722],np.float32)
    W=min(24,len(names)); s=np.zeros(e.shape[1:]); pp=np.zeros(e.shape[1:]); at=np.zeros(e.shape[1:],int)
    for k in range(len(names)-W+1):
        x=e[k:k+W]; r=x.std(0); q=x.max(0)-x.min(0); at=np.where(q>pp,k,at); s=np.maximum(s,r); pp=np.maximum(pp,q)
    y,x=np.unravel_index(pp.argmax(),pp.shape); n=os.path.basename(d.rstrip('/'))
    print(f"{n:10s} {np.abs(e).mean():6.3f} {(s>.9).sum():9d} {(s>.34).sum():5d} {pp.max():10.1f} {f'{x},{y} f{names[at[y,x]][:-4]}':>16s} {np.median(s):13.3f}")
    kept[n]=(e,s)
np.savez_compressed(os.path.join(os.path.dirname(os.path.abspath(exact)),"swings.npz"),**{n:v[0] for n,v in kept.items()})
