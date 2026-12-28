import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
scene = P.Scene(fps=60, background=GROUND)
N = 12
d = TOP/N
discs = [disc(least(k*d, (k + 1)*d), k*d, (k + 1)*d) for k in range(N)]
shell = pot(clay(), angle=P.PI)
scene.add(shell, *discs, wheel(), room(.16), *lamps(low=.3))
scene.camera.set(look_at=(0, 0, 5.2), distance=64, azimuth=-90*P.DEGREES, elevation=17*P.DEGREES, fov=17*P.DEGREES, bloom=1, grain=.5)
scene.wait(1)
P.run(scene)
