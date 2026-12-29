import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
scene = P.Scene(fps=60, background=GROUND)
scene.add(pot(clay()), wheel(), room(), *lamps())
scene.camera.set(look_at=(0, 0, 5.2), distance=64, azimuth=-90*P.DEGREES, elevation=13*P.DEGREES, fov=20*P.DEGREES)
scene.camera.set(bloom=1, grain=.5)
scene.wait(1)
P.run(scene)
