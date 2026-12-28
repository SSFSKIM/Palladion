# flick: a line of letters and a grid that go faster by 6 % from frame to frame, from 12 to 120 px a frame, on 480x270. Frame k -> flk<k>.txt
import numpy as np, sys
src=open('zoom.py').read(); exec(src[src.index("c=lambda"):src.index("def frame(t)")])
N=64
for k in range(0,40,2):
    v=12*1.06**k
    def frame(t):
        o=v*(t-.5); at=lambda p:p+np.array([o,o*.21])
        out=[(c(60,90,120),[at(q) for q in stroke([(x,-80),(x+20,350)],1.7)]) for x in range(-60,560,37)]
        for j in range(18): out.append((c(235,235,230),[at(q) for q in letter(j,30.3+23*j,100.4+45*(j%3),22+j%5)]))
        return out
    a=frame(.5)
    with open(f't/flk{k}.txt','w') as f:
        print('ground',*(f'{x:.6f}' for x in c(14,16,22)),file=f); print(N,len(a),file=f)
        for col,ps in a:
            w=[0 if i==0 else 1 for p in ps for i in range(len(p))]; print(*(f'{x:.6f}' for x in col),len(w),*w,len(w),file=f)
        for m in range(N):
            for col,ps in frame((m+.5)/N): print(*(f'{x:.3f} {y:.3f}' for p in ps for x,y in p),file=f)
