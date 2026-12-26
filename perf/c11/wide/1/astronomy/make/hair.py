"""Her hair, strand by strand, with the light in it worked out: art/strands.npz and art/tail.npz (points in the head's frame, cm).
python3 make/hair.py"""
import sys, numpy as np
from pathlib import Path
here=Path(__file__).parent; sys.path.insert(0,str(here.parent)); import pose
rng=np.random.default_rng(7)
L=pose.Rh.T@pose.MOONLIGHT; eye=pose.Rh.T@(pose.EYE-pose.HEAD)*100; lampdir=pose.Rh.T@(pose.LAMP-pose.HEAD); lampdir/=np.linalg.norm(lampdir); bdir=pose.Rh.T@(pose.BOUNCE-pose.HEAD); bdir/=np.linalg.norm(bdir)
A=((-.2,0,4.5),(9.1,7.35,8.1)); B=((3.0,0,4.6),(6.3,6.1,5.9)); C=((-4.6,0,.4),(4.85,5.15,5.05)) # skull, forehead, nape
TIE=np.array([-9.9,0,5.6])
def smooth(a,b,k): h=np.maximum(k-np.abs(a-b),0)/k; return np.minimum(a,b)-h**3*k/6
def ell(p,e):
    c,r=np.array(e[0]),np.array(e[1]); q=p-c; k0=np.linalg.norm(q/r,axis=-1); k1=np.linalg.norm(q/r/r,axis=-1); return k0*(k0-1)/np.maximum(k1,1e-6)
def skull(p): return smooth(smooth(ell(p,A),ell(p,B),2.),ell(p,C),2.2)
def grad(f,p,e=.05): return np.stack([f(p+d)-f(p-d) for d in np.eye(3)*e],-1)/(2*e)
def onto(p,h):
    for _ in range(6): g=grad(skull,p); p=p-g*((skull(p)-h)/np.maximum((g*g).sum(-1),.3))[...,None]
    return p
G=rng.normal(size=(1024,3)); perm=rng.permutation(1024)
def noise(p):
    i=np.floor(p).astype(int); f=p-i; u=f*f*(3-2*f); t=0
    for k in range(8):
        d=np.array([k&1,k>>1&1,k>>2]); c=i+d; g=G[perm[(perm[(perm[c[...,0]&1023]+c[...,1])&1023]+c[...,2])&1023]]; t=t+np.prod(np.where(d,u,1-u),-1)*((f-d)*g).sum(-1)
    return t
def curl(p,f,s): return np.stack([noise(p*f+s),noise(p*f+s+37),noise(p*f+s+71)],-1)
def hairline(p):
    y,z=np.abs(p[...,1]),p[...,2]; S=lambda a,b,x:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1))
    fr=7.6+(2.9-7.6)*S(9.2,4.,z); fr=fr+(-1.6-fr)*S(3.2,.8,z); fr=fr+(-2.9-fr)*S(-1.5,-4.5,z); return p[...,0]-fr
# -- on the head: from the edge of the hair and from all over it, back to the tie
def scalp(n):
    d=rng.normal(size=(n*4,3)); d/=np.linalg.norm(d,axis=1,keepdims=True); p=onto(np.array([-1.,0,3.5])+d*9,.3); h=hairline(p)
    ok=(h<.25-.8*rng.random(len(p))**2)&(p[:,2]>-5.2); w=np.where(h>-1.3,1.,.33); ok&=rng.random(len(p))<w; ok&=~(((p[:,0]+.9)/2.1)**2+((np.abs(p[:,1])-7.)/2.0)**2+((p[:,2]-.9)/3.3)**2<1); return p[ok][:n]
def combed(n,K=26):
    a=scalp(n); lift=.62+.5*rng.random(len(a))**2; s=np.linspace(0,1,K); out=[]
    p=a.copy(); clump=np.round(np.arctan2(a[:,1],a[:,2]-4)*9+a[:,0]*.35)
    for u in s:
        q=a+(TIE-a)*u; sag=np.sin(np.pi*u); q=q+(q-np.array([-2.,0,3.]))*(.75*sag)[...,None]
        g=curl(np.stack([clump*.71,np.full(len(a),u*2.2),clump*.13],-1),1.,3)*.22*sag+curl(a*.9+u*1.5,1.,11)*.10*sag
        q=q+g; h=lift*np.clip(u/.035,.35,1)+.18*sag; q2=onto(q,h); e=np.clip((u-.82)/.18,0,1)**1.5; out.append(q2*(1-e)+(TIE+(q2-TIE)*.35)*e)
    return np.stack(out,1)
def tail(n,K=44):
    r=np.sqrt(rng.random(n)); th=rng.random(n)*2*np.pi; ln=(13.5+8*rng.random(n)**.8)*(1-.22*r**3)
    ax=np.array([-.80,.0,.60]); ax/=np.linalg.norm(ax); s1=np.cross(ax,[0,1,0]); s1/=np.linalg.norm(s1); s2=np.cross(ax,s1)
    clump=rng.integers(0,30,n); cr=np.sqrt(rng.random(30)); ct=rng.random(30)*2*np.pi; ro=.35*r+.65*cr[clump]; x=np.cos(th)*.4*r+np.cos(ct[clump])*.75*cr[clump]; y=np.sin(th)*.4*r+np.sin(ct[clump])*.75*cr[clump]
    off=x[:,None]*s1+y[:,None]*s2; p=TIE+off*.8; d=ax+off*.40+rng.normal(size=(n,3))*.035; d/=np.linalg.norm(d,axis=1,keepdims=True); out=[]
    ph=ct[clump]*3+rng.normal(size=n)*.30; am=(.16+.20*cr[clump])*(.8+.4*rng.random(n)); st=ln/(K-1)
    for k in range(K):
        u=k/(K-1); out.append(p.copy())
        d=d+np.array([-.012,0,.030])*(1-2.2*u)-off*(.020*(1-u))+curl(np.concatenate([p[:,:1]*0+clump[:,None]*3.1,p[:,1:2]*0+u*2.4,p[:,2:]*0+1.5],1),1.,50)*.10+curl(p*.5,1.,90)*.035; d/=np.linalg.norm(d,axis=1,keepdims=True)
        wv=(np.cos(ph+u*13)[:,None]*s1+np.sin(ph+u*13)[:,None]*s2)*(am*(.25+1.3*u))[:,None]
        p=p+(d+wv*.8)*st[:,None]
    return np.stack(out,1),clump
def stray(n,K=22):
    a=scalp(n); n=len(a); g=grad(skull,a); g/=np.linalg.norm(g,axis=1,keepdims=True); back=TIE-a; back-=g*(back*g).sum(1,keepdims=True); back/=np.linalg.norm(back,axis=1,keepdims=True)+1e-6
    ln=(1.6+5.5*rng.random(n)**2.2); out=[]; p=onto(a,.6); d=back*1.1+g*(.12+.38*rng.random(n))[:,None]+rng.normal(size=(n,3))*.22; d/=np.linalg.norm(d,axis=1,keepdims=True); turnto=rng.normal(size=(n,3))*.09-g*.075
    for k in range(K): out.append(p.copy()); d=d+turnto*ln[:,None]/5+curl(p*.5,1.,90)*.10; d/=np.linalg.norm(d,axis=1,keepdims=True); p=p+d*(ln/(K-1))[:,None]
    return np.stack(out,1)
def lock(at,to,n,ln,K=30):
    """A loose lock that floats off where she could not reach it."""
    a=np.array(at)+rng.normal(size=(n,3))*.28; d=np.array(to)+rng.normal(size=(n,3))*.09; d/=np.linalg.norm(d,axis=1,keepdims=True); p=a; out=[]; l=ln*(.6+.5*rng.random(n)); ph=rng.random(n)*.8; bend=rng.normal(size=3)*.02
    for k in range(K):
        u=k/(K-1); out.append(p.copy()); d=d+bend+np.stack([np.cos(ph+u*7),0*u+np.sin(ph*2+u*5)*.4,np.sin(ph+u*7)],-1)*.075+curl(p*.35,1.,120)*.05; d/=np.linalg.norm(d,axis=1,keepdims=True); p=p+d*(l/(K-1))[:,None]
    return np.stack(out,1)
def lit(c,shade):
    """What a strand sends to the lens at each of its points: the moonlight through it, and the lamp's shine on it."""
    T=np.gradient(c,axis=1); T/=np.linalg.norm(T,axis=-1,keepdims=True)+1e-9; V=eye-c; V/=np.linalg.norm(V,axis=-1,keepdims=True)
    sl=np.sqrt(np.clip(1-(T@L)**2,0,1)); fwd=np.clip(-(V@L),0,1); tl,tv=T@L,(T*V).sum(-1); cone=np.exp(-((tl+tv)/.42)**2)
    free=np.ones(c.shape[:2])
    for s in np.linspace(.5,22,34): free*=np.where(skull(c+L*s)<.45,0.,1.)*1. if s>1. else 1.
    world=(c.reshape(-1,3)*.01)@pose.Rh.T+pose.HEAD; free=free*pose.window_open(world).reshape(free.shape)*shade
    a=free*sl*(.10+1.25*cone*fwd**2)
    tl2=T@lampdir; sp=np.exp(-((tl2+tv)/.16)**2); n=grad(skull,c.reshape(-1,3)).reshape(c.shape); n/=np.linalg.norm(n,axis=-1,keepdims=True)+1e-6
    b=(.30+1.6*sp)*np.sqrt(np.clip(1-tl2**2,0,1))*np.clip(.35+(n@lampdir),.05,1)
    tl3=T@bdir; a=a+(.035+.30*np.exp(-((tl3+tv)/.22)**2))*np.sqrt(np.clip(1-tl3**2,0,1))*np.clip(.15+(n@bdir),0,1)
    return a,b
def ribbons(c,width,a,b,tint):
    n,K=c.shape[:2]; T=np.gradient(c,axis=1); V=eye-c; side=np.cross(T,V); side/=np.linalg.norm(side,axis=-1,keepdims=True)+1e-9
    taper=np.sin(np.clip(np.linspace(.12,1.,K)[::-1]*np.pi*.62,0,np.pi/2))**.7; w=(width[:,None]*taper*np.clip(np.linspace(0,1,K)/.10,.15,1))[...,None]*.5
    v=np.stack([c-side*w,c+side*w],2).reshape(-1,3); nrm=np.repeat(V/np.linalg.norm(V,axis=-1,keepdims=True),2,axis=1).reshape(-1,3)
    i=(np.arange(n)[:,None]*K+np.arange(K-1)).ravel()*2; f=np.concatenate([np.stack([i,i+1,i+3],1),np.stack([i,i+3,i+2],1)])
    uv=np.stack([np.repeat(a,2,axis=1).ravel(),np.repeat(b,2,axis=1).ravel()],1)
    return v,nrm,f,uv
def save(name,sets):
    V,N,F,U,k=[],[],[],[],0
    for c,w,sh in sets:
        a,b=lit(c,sh); a=np.clip(a/2,0,1); b=(name!='lashes')*np.clip(b*rng.uniform(.55,1.25,(len(c),1))/2,0,1); v,n,f,u=ribbons(c,w,a,b,None); V.append(v);N.append(n);F.append(f+k);U.append(u);k+=len(v)
    V,N,F,U=map(np.concatenate,(V,N,F,U)); np.savez_compressed(here.parent/'art'/f'{name}.npz',v=V.astype(np.float32),n=np.round(N*127).astype(np.int8),f=F.astype(np.uint32),u=np.round(U*65535).astype(np.uint16)); print(name,len(V),len(F))
q=float(sys.argv[1]) if len(sys.argv)>1 else 1
c=combed(int(5200*q)); s=stray(int(190*q)); env=1.02
depth=lambda c:np.exp(-np.clip(env-skull(c),0,None)*5.)*rng.uniform(.35,1.15,(len(c),1))
l1=lock((6.9,-2.2,8.9),(.55,-.35,.62),9,5.5); l3=lock((-6.5,-2.5,-3.8),(-.8,-.1,-.45),22,7.5)
save('strands',[(c,rng.uniform(.045,.075,len(c)),depth(c)),(s,rng.uniform(.016,.028,len(s)),.55),*((l,rng.uniform(.020,.036,len(l)),.7) for l in (l1,l3))])
t,clump=tail(int(3000*q)); mid=np.stack([t[:,k].mean(0) for k in range(t.shape[1])]); rad=np.array([np.sqrt(((t[:,k]-mid[k])**2).sum(1).mean()) for k in range(t.shape[1])]); print('tail radius',rad.round(1)[::6])
rel=(t-mid)/np.maximum(rad,.6)[None,:,None]; thick=np.sqrt(np.clip(3.0-((rel-(rel@L)[...,None]*L)**2).sum(-1),0,None))-(rel@L)
sh=np.exp(-np.clip(thick,0,None)*1.25*np.clip(2.4/np.maximum(rad,.6),.4,2.)[None,:])*rng.uniform(.4,1.2,(len(t),1))
for i in range(3): m=clump%3==i; save(f'tail{i}',[(t[m],rng.uniform(.030,.052,m.sum()),sh[m])])
# lashes
def lash(y,n=34):
    e=np.array([7.55,y,1.65]); a=np.linspace(-.95,.95,n)+rng.normal(size=n)*.03; r=np.stack([np.cos(a)*1.38,np.sin(a)*1.38,.44-.22*a*a],-1); p=e+r; d=np.stack([np.cos(a),np.sin(a),np.full(n,.12)],-1); out=[]
    for k in range(10): out.append(p.copy()); d=d+np.array([0,0,.085]); d/=np.linalg.norm(d,axis=1,keepdims=True); p=p+d*.105
    return np.stack(out,1)
save('lashes',[(lash(-3.15),np.full(34,.028),.10),(lash(3.15),np.full(34,.028),.10)])
