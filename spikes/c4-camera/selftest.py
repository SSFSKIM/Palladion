import numpy as np, time, math
from lens import *
# flat colours up to white pass the finish's screen step unchanged; white on a highlight-free picture stays white
x=np.random.default_rng(0).random((64,64,3)).astype(np.float32)
assert np.array_equal(screen(x,1.0),x) and np.array_equal(screen(x,4.93),x)
# a layer blurred alone against accumulated lens samples
W,H=480,270
img=np.zeros((600,1000,4),np.float32); img[200:400,300:500]=[.2,.4,.1,1]; img[290:296,700:706]=[20,18,12,1]
L=Layer('a',4.0,.004,(500,300),mips(img)); cam=Cam(focus=9,stop=1.4,focal=.05)
a,i=draw_layer(L,lambda t:cam,0,0,0,W,H); print(i, 'energy', a[...,0].sum())
acc=np.zeros((H,W,4),np.float32); n=0
R=.5*cam.focal/cam.stop
for k in range(1500):
    r=R*math.sqrt((k+.5)/1500); th=k*2.399963
    # a lens point sees the focus plane unmoved: shift = lens offset * (1/d - 1/s)
    off=(r*math.cos(th),r*math.sin(th)); c2=replace(cam)
    m=_m=None
    from lens import _matrix,_warp
    base=_matrix(L,cam,0,W,H,0,1,0); px=cam.focal/SENSOR*W
    sx,sy=[o*(1/4-1/9)*px for o in off]; base[2]+=base[0]*sx; base[5]+=base[4]*sy
    _warp(L.levels[0],acc,base,1/1500)
print('accumulated energy',acc[...,0].sum(),'rms diff',float(np.sqrt(((a-acc)[...,:3]**2).mean())),'max',float(abs(a-acc)[...,1].max()))
t=time.time(); y=finish(np.random.default_rng(1).random((1080,1920,3)).astype(np.float32)*3,Finish(),1); print('finish 1080p',time.time()-t)
