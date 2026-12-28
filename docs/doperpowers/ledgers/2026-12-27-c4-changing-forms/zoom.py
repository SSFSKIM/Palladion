# zoom: a camera that comes 7 % nearer within the frame, over a flat drawing: a faint grid, two axes, a thick curve, and a panel that stays.
# page: the same camera over a page of 2,300 letters, white on dark. pan: that page, 70 px sideways within the frame.
import numpy as np, sys
what,H=sys.argv[1],int(sys.argv[2]); S=H/1080; N=64
c=lambda *v:[x/255 for x in v]
def stroke(p,w):
    p=np.array(p,float); d=np.gradient(p,axis=0); n=np.stack([-d[:,1],d[:,0]],1); n/=np.hypot(*n.T)[:,None]
    return [np.vstack([p+n*w/2,(p-n*w/2)[::-1]])]
ell=lambda x,y,a,b,m=20,s=1:np.array([(x+a*np.cos(t),y+s*b*np.sin(t)) for t in np.linspace(0,2*np.pi,m,endpoint=False)])
def letter(k,x,y,h):
    if k%4==0: return [ell(x+h*.3,y-h*.33,h*.3,h*.35),ell(x+h*.3,y-h*.33,h*.2,h*.25,20,-1)]
    if k%4==1: return [np.array([(x,y),(x+h*.1,y),(x+h*.1,y-h*.4),(x+h*.3,y-h*.6),(x+h*.4,y-h*.4),(x+h*.4,y),(x+h*.5,y),(x+h*.5,y-h*.45),(x+h*.35,y-h*.7),(x+h*.1,y-h*.6),(x+h*.1,y-h*1.05),(x,y-h*1.05)])]
    if k%4==2: return [np.array([(x+h*.15,y),(x+h*.27,y),(x+h*.27,y-h*.6),(x+h*.45,y-h*.6),(x+h*.45,y-h*.7),(x+h*.27,y-h*.7),(x+h*.27,y-h),(x+h*.15,y-h),(x+h*.15,y-h*.7),(x,y-h*.7),(x,y-h*.6),(x+h*.15,y-h*.6)])]
    a=np.linspace(.3,2*np.pi-.3,18); return [np.vstack([np.stack([x+h*.3+h*.3*np.cos(a),y-h*.33-h*.35*np.sin(a)],1),np.stack([x+h*.3+h*.19*np.cos(a),y-h*.33-h*.24*np.sin(a)],1)[::-1]])]
def frame(t):
    s=1+.073*(t-.5); at=lambda p:np.array([((x*s)+960,540+(y*s)) for x,y in p]); out=[]
    if what=='zoom':
        for i in range(-10,11):
            if i==0: continue
            w=2.2
            out.append((c(20,38,52) if i%2 else c(28,52,70),stroke(at([(i*96,-1200),(i*96,1200)]),w)))
            if abs(i)<7: out.append((c(20,38,52) if i%2 else c(28,52,70),stroke(at([(-1200,i*96),(1200,i*96)]),w)))
        out+=[(c(110,130,145),stroke([(0,540),(1920,540)],2)),(c(110,130,145),stroke([(960,0),(960,1080)],2))]
        x=np.linspace(-1.25,1.25,121)
        for k in (-1,0,1):
            q=[(480*(v+k*np.pi/1.6),-420*np.tan(v)/1.4) for v in x]
            q=[p for p in q if abs(p[1])<900]; out.append((c(255,176,87),stroke(at(q),11)))
        out.append((c(70,190,225),stroke(at([(-900,790),(900,-790)]),14)))
        out.append((c(12,24,33),[np.array([(66,68),(660,68),(660,283),(66,283)])]))
        for k in range(12): out.append((c(245,245,240),letter(k,110+42*k,150+80*(k%2),46)))
    else:
        for r in range(27):
            for k in range(86):
                if (k*7+r*3)%11==0: continue
                p=letter(k+r,-930+22*k,-500+40*r,24)
                if what=='pan': out.append((c(235,235,230),[q+np.array([960+70*(t-.5),540]) for q in p]))
                else: out.append((c(235,235,230),[at(q) for q in p]))
    return out
f=open(f'{what}{H}.txt','w'); print('ground',*(f'{v:.6f}' for v in (c(0,0,0) if what=='zoom' else c(14,16,22))),file=f)
a=frame(.5); print(N,len(a),file=f)
for col,ps in a:
    v=[0 if i==0 else 1 for p in ps for i in range(len(p))]; print(*(f'{x:.6f}' for x in col),len(v),*v,len(v),file=f)
for k in range(N):
    for col,ps in frame((k+.5)/N): print(*(f'{x*S:.3f} {y*S:.3f}' for p in ps for x,y in p),file=f)
