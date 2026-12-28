import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
"""The gap between the two stacks, 12 slices: rings in their places (left), and slid together into three (right)."""
scene = P.Scene(fps=60, background=GROUND)
N = 12
rings = [(least(k, k + 1), most(k, k + 1), k) for k in range(N)]
TONES = ("#ffd98c", "#e9a94a")
def gap(k, z, **kw):
    a, b, _ = rings[k]
    return ring(a, b, z, z + 1, color=TONES[k % 2], gap=.03, casts_shadows=True, **kw)
places = [gap(k, k) for k in range(N)]
inner = [disc(rings[k][0], k, k + 1) for k in range(N)]
HOME = dict([(k, 19.) for k in range(4)] + [(k, 25.5) for k in range(4, 11)] + [(11, 32.)])
slid = [gap(k, z) for k, z in HOME.items()]
axis = P.Line3D((0, 0, -3), (0, 0, 37), thickness=.04, color=CREAM, casts_shadows=False)
scene.add(*places, *inner, *slid, axis, *lamps(low=.35))
scene.camera.set(look_at=(0, 0, 16.5), distance=130, azimuth=-90*P.DEGREES, elevation=36*P.DEGREES, fov=9.6*P.DEGREES, roll=-90*P.DEGREES, bloom=.4)
scene.wait(1)
P.run(scene)
