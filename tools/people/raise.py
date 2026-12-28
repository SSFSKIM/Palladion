"""An arm straight up, seen from the front and from its side: FIG=... raise.py --out x --build; frames 24 and 48 (from the side)."""
import os, runpy
from pathlib import Path
import numpy as np
import palladion as P
D=P.DEGREES; fig=P.Figure(os.environ["FIG"]); pts=fig._points(); tall=float(np.ptp(pts[:,2])); k=tall/1.64
scene=P.Scene(fps=24,look="film",background="#39424f",camera=P.Camera(look_at=(-.12*k,0,1.45*k),distance=2.3*k,azimuth=-90*D,elevation=0,fov=24*D,near=.02))
scene.add(fig,*runpy.run_path(str(Path(__file__).parent/"lamps.py"))["lamps"](tall))
scene.play(P.Act(fig,{0:{},.8:{"right hand":{"at":(-.35*k,-.25*k,1.9*k)}}},run_time=1.2))
scene.wait(.3)
scene.camera.set(look_at=(-.12*k,0,1.4*k),distance=2.3*k,azimuth=(-90+55)*D,elevation=0)
scene.wait(.5)
scene.camera.set(look_at=(-.12*k,0,1.4*k),distance=2.3*k,azimuth=(-90-60)*D,elevation=0)
scene.wait(.5)
if __name__=="__main__": P.run(scene)
