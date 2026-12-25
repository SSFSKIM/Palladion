import sys, math; sys.path.insert(0,'python')
import numpy as np, palladion as P
from palladion.water import spectrum as W, afloat
from palladion.core.lighting import _Start
from palladion import expr as X
L=24*170; way=math.atan2(1,-.3); c=W.designed(15,170,way,(0,0),L,way)
kv,(kx,ky)=W.lattice(W.N,L,way); w=W.frequency(np.hypot(kx,ky),1e5); k=np.maximum(np.hypot(kx,ky),1e-9)
def exact(x,y,t):
    v=c*np.exp(1j*(kx*x+ky*y-w*t)); return (-(v.imag)*kx/k).sum(), (-(v.imag)*ky/k).sum(), v.real.sum()
print('waves', (np.abs(c)>0).sum(), 'sum', np.abs(c).sum(), exact(0,0,0))
W1=afloat.Waves.of_tile(L,way,[c],1.0,1e5); W2=W1.carried(afloat.Body())
print(len(W1.rows),len(W2.rows), np.hypot(W2.rows[:,3],W2.rows[:,4]).sum())
for y in range(-60,61,12):
    at=[float(_Start().at_start(v)) for v in afloat.carried([(W2,[(1.0,0.0)])],0.0,float(y))]
    # the sheet: which point comes to (0,y)
    r=np.array([0.,float(y)])
    for _ in range(60):
        d=exact(r[0],r[1],0); r=.5*r+.5*(np.array([0,y])-d[:2])
    print(y, [round(v,2) for v in at], round(exact(r[0],r[1],0)[2],2))
