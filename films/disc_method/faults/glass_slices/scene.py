"""Twelve see-through discs in the opened pot. The daemon goes away while it draws this one frame; with one disc see-through and eleven solid it draws in 20 s."""
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from look import *
scene = P.Scene(fps=60, background=GROUND)
N = 12
d = TOP/N
def least(k):
    return min(fn(k*d + d*j/50) for j in range(51))
discs = [P.Cylinder(radius=least(k), height=d*.93, color=WATER, roughness=.08, opacity=.6).move_to((0, 0, (k + .5)*d)) for k in range(N)]
shell = pot(clay(), angle=P.PI)
scene.add(shell, *discs, wheel(), room(.10), *lamps())
scene.camera.set(look_at=(0, 0, 5.2), distance=64, azimuth=-90*P.DEGREES, elevation=17*P.DEGREES, fov=17*P.DEGREES, bloom=1, grain=.5)
scene.wait(1)
P.run(scene)
