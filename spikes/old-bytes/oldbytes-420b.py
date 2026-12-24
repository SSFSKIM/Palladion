# the same luma choice (made for linear centre-sited chroma) shown by three kinds of player
import sys, numpy as np
src=open(sys.path[0]+'/oldbytes-420.py').read().split('for s in sys.argv')[0]; exec(src)
def left(c):  # chroma taken as sited at the left luma column, linear
    p=np.pad(c,((1,1),(0,1)),'edge'); r=np.empty((H,W))
    for j,dy in ((0,-1),(1,1)):
        a=p[1:-1]; b=np.roll(p,-dy,0)[1:-1]; v=(3*a+b)/4
        r[j::2,0::2]=v[:,:-1]; r[j::2,1::2]=(v[:,:-1]+v[:,1:])/2
    return r
near=lambda c:np.repeat(np.repeat(c,2,0),2,1)
enc=lambda v: np.where(v<=.0031308,12.92*v,1.055*np.maximum(v,1e-9)**(1/2.4)-.055)
for s in sys.argv[1:]:
    n,p=s.split('=',1); a=np.memmap(p,np.uint8,'r').reshape(-1,H,W,4)[0,...,:3]/255.
    y=a@np.array([kr,kg,kb]); cb=(a[...,2]-y)/(2*(1-kb)); cr=(a[...,0]-y)/(2*(1-kr))
    m=lambda c:(c[::2,::2]+c[1::2,::2]+c[::2,1::2]+c[1::2,1::2])/4
    Cb,Cr=ic(qc(m(cb))),ic(qc(m(cr))); ub,ur=up(Cb),up(Cr); want=lum(a)
    lo,hi=np.zeros_like(y),np.ones_like(y)
    for _ in range(14):
        mid=(lo+hi)/2; k=lum(rgb(mid,ub,ur))<want; lo=np.where(k,mid,lo); hi=np.where(k,hi,mid)
    f=(lo+hi)/2; half=y+.5*(f-y)
    for k,Y in (("today",y),("chosen",f),("half way",half)):
        o=[]
        for u in (up,near,left):
            b,r=u(Cb),u(Cr); x=np.clip(rgb(iy(qy(Y)),b,r),0,1); l=(enc(lum(x))-enc(want))*255; e=(x-a)*255
            o.append(f"{np.sqrt((l**2).mean()):.3f} (colour {np.sqrt((e**2).mean()):.2f})")
        print(f"{n:14s} {k:9s} brightness rms: centre-sited linear {o[0]} | nearest {o[1]} | left-sited linear {o[2]}",flush=True)
