"""Budget from d6f30c9b94's 2x2 diagnostic sheets and unmodified reference pictures.
Use tools/env python3 -I path_budget.py WHERE TRUE. No shader built or run.
"""
import json
from pathlib import Path
import subprocess
import sys
import numpy as np


def image(path):
    with path.open("rb") as f:
        header = f.read(24)
    w,h = (int.from_bytes(header[j:j+4],"big") for j in (16,20))
    data = subprocess.check_output(["ffmpeg","-loglevel","error","-threads","1","-i",str(path),
                                    "-f","rawvideo","-pix_fmt","rgb24","-threads","1","-"])
    return np.frombuffer(data,np.uint8).reshape(h,w,3).astype(float)/255


def metadata(path):
    lines = Path(str(path)+".txt").read_text().splitlines()
    return next(json.loads(line) for line in lines if line.startswith("{") and "light_samples" in line)


def recover(code):
    # Diagnostic output is still graded. Invert film's saturation in
    # display linear, its slope in codes, then its corner falloff. Black
    # channels clipped by saturation are not recoverable; keep them zero.
    def enc(x): return np.where(x<=.0031308,12.92*x,1.055*x**(1/2.4)-.055)
    def dec(x): return np.where(x<=.04045,x/12.92,((x+.055)/1.055)**2.4)
    x=dec(code)
    lum=np.array([.2126,.7152,.0722])
    y=x
    for _ in range(4):
        y=np.where(code>2/255,(x+.075*(y@lum)[...,None])/1.075,0)
    t=np.clip(enc(y),1.e-8,1.)
    q=enc(.214)
    z=1/(1+(((1-t)/t)/(q/(1-q))**.175)**(1/1.175))
    h,w=code.shape[:2]
    d=(2*(np.arange(h)+.5)/h-1)[:,None]**2+(2*(np.arange(w)+.5)/w-1)[None,:]**2
    s=np.clip((d-.35)/1.55,0,1)
    return np.clip(enc(dec(z)/(1-.4*s*s*(3-2*s))[...,None]),0,1)


def decode(path):
    a = recover(image(path))
    h,w = a.shape[0]//2,a.shape[1]//2
    assert h%4==0 and w%4==0
    p = a[:h,:w]
    def tile(x):
        return x.reshape(h//4,4,w//4,4).transpose(0,2,1,3).reshape(h//4,w//4,16)
    raw = tile(2**(12*p[...,0])).mean(-1)
    off = tile(8*p[...,1]).mean(-1)
    n = np.maximum(8,np.rint(raw/4)*4)
    hi = raw > 3800
    meta = metadata(path)
    extra = meta["light_samples"] - n.mean()
    # Log code saturates at 4096. Restore only missing mass; no inference
    # of its distribution beyond allocating it equally among clipped tiles.
    if extra>0 and np.any(hi):
        n[hi] += extra / hi.mean()
    k = np.concatenate([a[:h,w:],a[h:,:w]],axis=2)
    prob = k.sum(-1)
    k /= np.maximum(1e-9,prob[...,None])
    valid = prob>.5
    k *= valid[...,None]
    # A includes emission. B is the ENTIRE mirror-majority first continuation.
    # C is the first matte continuation except paths via a later mirror.
    bands = np.stack([tile(k[...,0]),tile(k[...,1]),tile(k[...,2:5].sum(-1))],axis=-1)
    print("category sum p10/50/90",np.percentile(prob[valid],[10,50,90]))
    ratio = a[h:,w:,1]
    ratio = tile(ratio/np.maximum(1-ratio,1/255))
    return n,off,bands,ratio,meta,extra,hi.mean(),tile(valid)


def line(a):
    q=a[a>1/32]
    if not q.size: return 0.
    j=q.size-1-q.size//1000
    return np.partition(q,j)[j]


def need(sq,target=3):
    return np.maximum(8,4*np.ceil(sq/(4*target**2)))


def score(path):
    n,off,g,ratio,meta,excess,clipped,valid=decode(path)
    base=n*off**2
    print("\n",path.stem,"recorded",meta["light_samples"],"decoded",round(n.mean(),2),
          "clip%",round(100*clipped,3),"extra",round(excess,1),"off=8%",round(100*(off>7.98).mean(),3),
          "line",round(line(off),3),"reported",meta["light_grain"],
          "sum/total percentiles",np.round(np.percentile(ratio[valid],[5,50,95]),2))
    # The unknown fraction r of each term due to seeing different places
    # within a pixel is retained. r=0 is a deliberately infeasible oracle.
    for key,which in {"base":(0,0,0),"A":(1,0,0),"B":(0,1,0),"C":(0,0,1),
                      "AB":(1,1,0),"BC":(0,1,1),"AC":(1,0,1),"ABC":(1,1,1),
                      "halfB":(1,.5,1)}.items():
        remove = np.clip(np.sum(g*np.array(which),axis=-1),0,1)
        q = 1-remove.mean(axis=-1)
        v = base*q
        asks=need(v)
        diag = np.where(valid,np.minimum(1.,(1-remove)*ratio),1.).mean(-1)
        left=asks.copy()
        cap=int((off>1/32).sum())//1000
        if cap: left.flat[np.argpartition(left.ravel(),-cap)[-cap:]]=8
        assert line(np.sqrt(v/asks))<=3.000001
        vals=(asks.mean(),left.mean(),line(np.sqrt(v/n)),need(base*diag).mean(),
              need(base*(1-remove.max(-1))).mean(),need(base*(1-remove.min(-1))).mean(),
              *[need(base*(1-(1-r)*(1-q))).mean() for r in (.1,.25,.5)],
              need(v,2.5).mean(),np.percentile(asks,99.9))
        print(f"{key:8s}"," ".join(f"{x:.2f}" for x in vals))


def luma(v):
    l=np.where(v<=.04045,v/12.92,((v+.055)/1.055)**2.4)@[.2126,.7152,.0722]
    return 255*np.where(l<=.0031308,12.92*l,1.055*l**(1/2.4)-.055)


def reference(folder):
    for file in sorted(folder.glob("*-8192.png")):
        rgb = image(file)
        ref = luma(rgb)
        for setting in (3,64):
            trial=file.with_name(file.name.replace("-8192.png",f"-{setting}.png"))
            trial_luma=luma(image(trial))
            err=(trial_luma-ref)**2
            m,n=np.array(err.shape)//8
            patches=np.sqrt(err[:m*8,:n*8].reshape(m,8,n,8).mean((1,3)))
            meta=metadata(trial)
            # A very generous guide: compare neighbours using the answer
            # itself. This cannot be used in the renderer. Compare a box
            # (blurs textures), and an oracle shading-residual filter.
            den=np.zeros_like(ref)
            sums=np.zeros_like(ref)
            box=np.zeros_like(ref)
            exact=np.zeros_like(ref)
            d=trial_luma-ref
            for i in range(-2,3):
                for j in range(-2,3):
                    other=np.roll(ref,(i,j),(0,1))
                    sample=np.roll(trial_luma,(i,j),(0,1))
                    keep=(np.max(np.abs(rgb-np.roll(rgb,(i,j),(0,1))),axis=-1)<=3/255)&(np.abs(ref-other)<=1)
                    den+=keep
                    sums+=keep*sample
                    box+=sample
                    exact+=sample-other
            crop=np.s_[8:(m-1)*8,8:(n-1)*8]
            # Ignore one patch at each border in all four filter tests.
            def at(diff):
                dif=diff[crop]
                rms=np.sqrt((dif[:(m-2)*8,:(n-2)*8]**2).reshape(m-2,8,n-2,8).mean((1,3)))
                return "/".join(f"{x:.2f}" for x in (np.quantile(rms,.999),np.sqrt(np.mean(dif**2))))
            print("filter",file.stem,setting,at(d),at(box/25-ref),at(sums/den-ref),at(exact/25))
            print("ref",file.stem,setting,meta["light_samples"],meta["light_grain"],
                  round(np.quantile(patches,.999),3),round(np.sqrt(err.mean()),3))


if __name__=="__main__":
    print("ideal spp, trim, original-count line, diagonal, min, max, r=.10/.25/.5, 2.5 codes, p999 spp")
    for p in sorted(Path(sys.argv[1]).glob("*.png")): score(p)
    if len(sys.argv)>2: reference(Path(sys.argv[2]))
