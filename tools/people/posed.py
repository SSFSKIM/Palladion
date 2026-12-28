"""posed.py <out.jpg> <folder> <pose as python dict> <mesh joint,dx,dy,dz@wide@turns@ups> ...: a posed figure from near, colours and parts"""
import sys, copy, json
from pathlib import Path
import numpy as np
from PIL import Image
import palladion as P, seen as S, skin, close
out, folder, says = sys.argv[1], Path(sys.argv[2]), eval(sys.argv[3])
fig=P.Figure(str(folder.resolve())).plain; meshes={k:m for k,m in skin.read(folder)[0].items() if not k.startswith(('cornea','lashes'))}
state=fig.state(says); pts={k:fig.file.skins.points(k,state,'cage')[0] for k in meshes}
j=np.load(folder/'joints.npz',allow_pickle=True); J=dict(zip(map(str,j['names']),j['at'])); tall=max(m.P[:,2].max() for m in meshes.values())
rest={k:m.P.copy() for k,m in meshes.items()}
for k,m in meshes.items(): m.P=np.asarray(pts[k],float)
z=np.load(folder/f'{folder.name}.skin.npz'); of=z['figure/part']
parts=[close.painted(m,{'face':(.6,.4,.3),'head':(.05,.15,.7)}.get(k,(.9,.9,.9))) for k,m in meshes.items() if k!='figure']+[close.painted(meshes['figure'],close.PARTS[i%7],of==i) for i in range(len(json.loads(str(z['meta']))['figure']['parts'])) if (of==i).any()]
rows=[]
for look in sys.argv[4:]:
    where,wide,turns,*up=look.split('@'); joint,*off=where.split(',')
    q=J[joint]; k='face'; d=np.linalg.norm(rest[k]-q,axis=1); i=np.argsort(d)[:200]; at=pts[k][i].mean(0)+np.array([float(x) for x in off] or [0,0,0])*tall
    rows.append(np.concatenate([S.View(ms,at,float(wide)*tall,size=640,turn=float(t),light=l).picture for t in turns.split(',') for ms,l in ((list(meshes.values()),.45),(parts,.7))],1))
w=max(r.shape[1] for r in rows); Image.fromarray(np.concatenate([np.pad(r,((0,0),(0,w-r.shape[1]),(0,0))) for r in rows])).save(out,quality=88)
