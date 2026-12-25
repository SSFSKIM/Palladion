"""Runs on the build host: compiles moon.cpp, makes the moon, shows it as a picture. moon.py N alpha azimuth relief [assets]"""
import subprocess, sys, os, numpy as np
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent)); from png import save
here=Path(__file__).parent; tmp=Path('/tmp/astronomy-make'); tmp.mkdir(exist_ok=True); out=here.parent/'out'; out.mkdir(exist_ok=True)
N=int(sys.argv[1])
subprocess.run(['c++','-O3','-march=native','-ffast-math','-std=c++20',str(here/'moon.cpp'),'-o',str(tmp/'moon'),'-lpthread'],check=True)
subprocess.run(['nice',str(tmp/'moon'),str(N),str(tmp/'m.bin'),*sys.argv[2:5]],check=True)
raw=np.fromfile(tmp/'m.bin',np.uint16).reshape(N,N,4)
a=raw[...,:3].astype(np.float32)/65535
RM=2*np.sin(np.radians(52.5)); S=1080; q=np.linspace(-1.02,1.02,S*2); x,y=np.meshgrid(q,-q); r2=x*x+y*y; z=np.sqrt(np.maximum(0,1-r2))
k=np.sqrt(2/(1+z)); X=((x*k/RM+1)*.5*N-.5); Y=((1-y*k/RM)*.5*N-.5)
i=np.clip(Y.round().astype(int),0,N-1); j=np.clip(X.round().astype(int),0,N-1)
s=a[i,j]; lin=np.where(s<=.04045,s/12.92,((s+.055)/1.055)**2.4)*(r2<1)[...,None]
im=lin.reshape(S,2,S,2,3).mean((1,3)); im=np.where(im<=.0031308,12.92*im,1.055*np.maximum(im,1e-9)**(1/2.4)-.055)
save(str(out/'moon.png'),(np.clip(im,0,1)*255).astype(np.uint8))
if len(sys.argv)>5:
    rng=np.random.default_rng(1); d=rng.uniform(-.5,.5,(N,N,1))
    save(str(out/'moon_light.png'),np.clip(a*255+d+.5,0,255).astype(np.uint8))
    h=raw[...,3].astype(np.float32)/65535; M=2048; h=h.reshape(M,N//M,M,N//M).mean((1,3))
    v=np.clip(h*65535,0,65535).astype(np.uint16); save(str(out/'moon_height.png'),np.dstack([v>>8,v&255,v*0]).astype(np.uint8))
