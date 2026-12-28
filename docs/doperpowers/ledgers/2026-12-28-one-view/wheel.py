import math,os
import numpy as np
import palladion as P
from palladion import expr as X
mode=os.environ["SCENE"]
t=X.time()*60
i=X.floor(t)
deg=10+sum(X.where(i>=k,d,0) for k,d in enumerate((20,30,40,50),1))
a=(t-i)*4*deg*P.DEGREES
s=P.Scene(fps=60,background="#0b1019",fill_light=0)
s.camera.set(at=(0,-7,0),look_at=(0,0,0),fov=31*P.DEGREES,roll=a if mode=="camera" else 0)
def thing(n,colour,inner,outer,half):
 v=[]; f=[]
 for k in range(n):
  b=k*math.tau/n
  j=len(v)
  for x,z in ((inner,-half),(outer,-half),(outer,half),(inner,half)):
   v.append((x*math.cos(b)-z*math.sin(b),0,x*math.sin(b)+z*math.cos(b)))
  f.extend([(j,j+1,j+2),(j,j+2,j+3)])
 return P.Mesh(v,f,color=colour,unlit=True,double_sided=True,casts_shadows=False,lights_others=0)
axis=(0,1,0)
if mode=="blades":
 for dx in (-.66,.66):
  rot=a if dx<0 else -a
  s.add(thing(3,"#ffd567" if dx<0 else "#5abbf8",.14,1.38,.14).rotate(rot,axis=axis,about_point=P.ORIGIN).shift((dx,dx*.09,0)))
else:
 wheel=thing(1,"#ffc960",1.1,1.47,.085) if mode=="pivot" else thing(7,"#ffc960",.13,1.33,.065)
 if mode=="copy": wheel=P.Copies(wheel,P.Rows(place=np.zeros((1,3)),turn=lambda r:P.turn(a,axis)))
 elif mode!="camera": wheel.rotate(a,axis=axis,about_point=P.ORIGIN)
 if mode=="slant": wheel.rotate(.95,axis=(0,0,1),about_point=P.ORIGIN)
 if mode=="roll":
  wheel.scale(.56,about_point=P.ORIGIN).shift(((a-deg*P.DEGREES)*.745,0,0))
  s.add(P.Box(15,.4,.06,unlit=True,color="#63646f",casts_shadows=False,lights_others=0).move_to((0,0,-.78)))
 s.add(wheel)
s.wait(1)
P.run(s)
