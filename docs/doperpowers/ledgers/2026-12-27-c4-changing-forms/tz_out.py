# tangent_zoom, frame 40, 64 moments of its shutter -> t/tz<H>.txt without its letters. argv: tz.json H
import json,sys,numpy as np,collections
import subprocess; d=json.loads(subprocess.run(['zstd','-dcq',sys.argv[1]],capture_output=True).stdout); H=int(sys.argv[2]); W=H*16//9; K=H/8.; st=d['overlay']['steps']
def subs(g):
    v=g['verbs']; p=np.array([(q.get('x',0.),q.get('y',0.)) for q in g['points']]); out=[]; k=0
    for x in v:
        n={0:1,1:1,2:2,3:3}[x]; q=p[k:k+n]; k+=n
        if x==0: out.append([q[0]])
        elif x==1: out[-1].append(q[0])
        else:
            a=out[-1][-1]; t=np.linspace(0,1,5)[1:,None]
            c=(1-t)**2*a+2*t*(1-t)*q[0]+t*t*q[1] if x==2 else (1-t)**3*a+3*t*(1-t)**2*q[0]+3*t*t*(1-t)*q[1]+t**3*q[2]
            out[-1]+=list(c)
    return [np.array(o) for o in out]
def stroke(p,w):
    d=np.diff(p,axis=0); u=d/np.hypot(*d.T)[:,None]; a=np.vstack([u[:1],(u[1:]+u[:-1])/2,u[-1:]]); l=(a**2).sum(1)[:,None]; n=np.stack([-a[:,1],a[:,0]],1)/l
    return np.vstack([p+n*w/2,(p-n*w/2)[::-1]])
P={i:[subs(s['draws'][i]['geometry']) for s in st] for i in (0,1,2,3,4,6,9)}
def key(l): return (round(l[0][0],3),None) if abs(l[0][0]-l[1][0])<1e-6 else (None,round(l[0][1],3))
for i in (0,1):  # a line that leaves the frame meanwhile stays where it was last
    keys=sorted({key(l) for f in P[i] for l in f},key=str); by=[{key(l):l for l in f} for f in P[i]]
    P[i]=[[by[min((m for m in range(len(by)) if k in by[m]),key=lambda m:abs(m-n))][k] for k in keys] for n in range(len(by))]
for f in P[9]:  # what is far outside is cut off, or a pole takes all of the length
    for c in f: c[:,1]=np.clip(c[:,1],-4,4)
def along(p): l=np.r_[0,np.cumsum(np.hypot(*np.diff(p,axis=0).T))]; return l/l[-1]
def at(p,u): l=along(p); return np.stack([np.interp(u,l,p[:,0]),np.interp(u,l,p[:,1])],1)
print([len(f) for f in P[9]][::8],[len(c) for c in P[9][0]])
for c in range(len(P[9][0])):  # cut at each moment anew: the same share of its length each time
    u=along(max((f[c] for f in P[9]),key=len))
    for f in P[9]: f[c]=at(f[c],u)
def frame(n):
    s=st[n]; D=s['draws']; out=[]
    for i in (0,1,2,3,4,6,8,9):
        x=D[i]; m=x['transform']['m']; k=m[0]; c=x['paint']['color']; col=[c.get(j,0)*c.get('w',0) for j in 'xyz']
        ps=[np.array([(-4.8,-4.8),(4.8,4.8)])/k] if i==8 else P[i][n]
        out.append((col,[stroke(p*k+np.array(m[4:]),x['stroke']['width']) for p in ps]))
    a=np.linspace(0,2*np.pi,72,endpoint=False); col=lambda i:[D[i]['paint']['color'][j] for j in 'xyz']; m=D[10]['transform']['m'][4:]
    out.append((col(10),[np.stack([m[0]+.095*np.cos(a),m[1]+.095*np.sin(a)],1)])); m=D[11]['transform']['m'][4:]
    out.append((col(11),[np.array([(-2.2,-.8),(2.2,-.8),(2.2,.8),(-2.2,.8)])+np.array(m)])); return out
F=[frame(n) for n in range(len(st))]; print(collections.Counter(tuple(len(p) for c,ps in f for p in ps).__hash__() for f in F),[s['draws'][0]['transform']['m'][0] for s in (st[0],st[31],st[-1])])
with open(f't/tz{H}.txt','w') as f:
    print('ground 0 0 0',file=f); print(len(F),len(F[0]),file=f)
    for col,ps in F[0]:
        v=[0 if i==0 else 1 for p in ps for i in range(len(p))]; print(*(f'{x:.6f}' for x in col),len(v),*v,len(v),file=f)
    for a in F:
        for col,ps in a: print(*(f'{W/2+x*K:.3f} {H/2-y*K:.3f}' for p in ps for x,y in p),file=f)
