# what 4:2:0 costs a picture as made today (chroma: mean of the four encoded texels; luma from the texel alone), and with the luma chosen
# so that the decoded texel has the right luminance. 10-bit limited-range codes; the player's chroma is linear between centres.
import sys, numpy as np
W,H=1920,1080; kr,kb=.2126,.0722; kg=1-kr-kb
dec=lambda e: np.where(e<=.04045,e/12.92,((e+.055)/1.055)**2.4)
lum=lambda e: dec(np.clip(e,0,1))@np.array([kr,kg,kb])
def up(c):  # centre sited, linear
    p=np.pad(c,((1,1),(1,1)),'edge')
    r=np.empty((H,W),np.float64); m=p[1:-1,1:-1]
    for j,dy in ((0,-1),(1,1)):
        for i,dx in ((0,-1),(1,1)):
            v=np.roll(p,-dy,0)[1:-1,1:-1]; h=np.roll(p,-dx,1)[1:-1,1:-1]; d=np.roll(np.roll(p,-dy,0),-dx,1)[1:-1,1:-1]
            r[j::2,i::2]=(9*m+3*v+3*h+d)/16
    return r
def rgb(y,cb,cr): return np.stack([y+2*(1-kr)*cr,y-(2*kb*(1-kb)*cb+2*kr*(1-kr)*cr)/kg,y+2*(1-kb)*cb],-1)
qy=lambda y: np.clip(np.floor(y*876+64.5),0,1023); iy=lambda c:(c-64)/876
qc=lambda c: np.clip(np.floor(c*896+512.5),0,1023); ic=lambda c:(c-512)/896
for s in sys.argv[1:]:
    n,p=s.split('=',1); a=np.memmap(p,np.uint8,'r').reshape(-1,H,W,4)[0,...,:3]/255.
    y=a@np.array([kr,kg,kb]); cb=(a[...,2]-y)/(2*(1-kb)); cr=(a[...,0]-y)/(2*(1-kr))
    m=lambda c:(c[::2,::2]+c[1::2,::2]+c[::2,1::2]+c[1::2,1::2])/4
    Cb,Cr=ic(qc(m(cb))),ic(qc(m(cr))); ub,ur=up(Cb),up(Cr); near=lambda c:np.repeat(np.repeat(c,2,0),2,1)
    want=lum(a)
    def fit(b,r):
        lo,hi=np.zeros_like(y),np.ones_like(y)
        for _ in range(14):
            mid=(lo+hi)/2; k=lum(rgb(mid,b,r))<want; lo=np.where(k,mid,lo); hi=np.where(k,hi,mid)
        return (lo+hi)/2
    # where nothing of the block's colour changes the plain luma is right already
    edge=(np.abs(ub-cb)+np.abs(ur-cr))>1/512
    enc=lambda v: np.where(v<=.0031308,12.92*v,1.055*np.maximum(v,1e-9)**(1/2.4)-.055)
    for k,Y in (("today",y),("luma for the player's chroma",fit(ub,ur)),("luma for the block's own chroma",fit(near(Cb),near(Cr)))):
        o=np.clip(rgb(iy(qy(Y)),ub,ur),0,1); e=(o-a)*255; l=(enc(lum(o))-enc(want))*255
        print(f"{n:16s} {k:32s} colour rms {np.sqrt((e**2).mean()):.3f} | brightness rms {np.sqrt((l**2).mean()):.3f}, at coloured edges {np.sqrt((l[edge]**2).mean()) if edge.any() else 0:.2f} (worst {np.abs(l).max():.0f}), {edge.mean():.2%} of the picture",flush=True)
