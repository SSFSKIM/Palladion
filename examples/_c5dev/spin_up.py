import sys, pathlib, numpy as np, math
import palladion as P
from palladion.animation.tests import golden
pld=str(pathlib.Path("build/release/cpp/ir/pld-ir").resolve())
import tempfile
for make in (lambda: P.Square(key="it").shift(P.RIGHT), lambda: P.Cube(key="it").move_to((1,0,0))):
  for axis in (P.OUT, P.UP):
    try:
        m=make(); m.add_updater(lambda m,dt: m.rotate(dt,axis=axis)); s=P.Scene(fps=10); s.add(m); s.timeline=P.Sequential(P.Wait(1))
        ev=golden.Evaluated(pld,s,pathlib.Path(tempfile.mkdtemp()))
        for f in (0,1,5,9):
            w=np.array([float.fromhex(v) for v in ev.node("it",f)["world"]]).reshape(4,4).T
            print(axis,f,w[:3,0].round(4),w[:3,3].round(4))
    except Exception as e: print(axis,type(e).__name__,str(e)[:400])
