"""flick.py TODAY ARM...: what flickers in each arm by itself, no reference: the second difference of three frames over blocks of 8 x 8, the three
colours, over sqrt(6): the rms of an error that is new in every frame; of steady movement little is left. Beside today's light, whose share
(edges that pass over a block's side) all have: `more`: what an arm has on top. And of the mean of 6 frames a tenth of a second long; and the
share of blocks that have over 1 and 3 codes more than today's."""
import os,sys,numpy as np
T=8
def b(p):
    with open(p,'rb') as f:
        f.readline(); w,h=map(int,f.readline().split()); f.readline(); a=np.frombuffer(f.read(),np.uint8).reshape(h,w,3).astype(np.float32)
    return a[:h//T*T,:w//T*T].reshape(h//T,T,w//T,T,3).mean((1,3))
A=sys.argv[1:]; N=sorted(set.intersection(*[{n for n in os.listdir(d) if n.endswith('.ppm')} for d in A]),key=lambda n:int(n[:-4])); base=None
for d in A:
    x=np.stack([b(f'{d}/{n}') for n in N]); s=((x[:-2]-2*x[1:-1]+x[2:])**2).mean((0,3))/6
    if base is None: base=s
    more=np.maximum(s-base,0); print('%-16s flickers %.2f, more than today %.2f; blocks with over 1: %.1f %%, over 3: %.2f %%, over 6: %.2f %%'%('.'.join(d.rstrip('/').split('/')[-1:]),np.sqrt(s.mean()),np.sqrt(max((s-base).mean(),0)),100*(more>1).mean(),100*(more>9).mean(),100*(more>36).mean()))
    np.save(d.rstrip('/')+'.flick.npy',np.sqrt(more).astype(np.float16))
