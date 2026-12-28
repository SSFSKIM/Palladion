import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
scene = P.Scene(fps=60, background=GROUND, look="vivid")
N = 12
blue = stack([least(k, k + 1) for k in range(N)], 0, 12)
scene.add(pot(clay(wet=.3), angle=P.PI), blue, *lamps(low=.3))
scene.camera.set(look_at=(-.4, 0, 11.4), distance=110, azimuth=-90*P.DEGREES, elevation=22*P.DEGREES, fov=9.6*P.DEGREES, roll=-90*P.DEGREES, bloom=.6)
scene.wait(1)
P.run(scene)
