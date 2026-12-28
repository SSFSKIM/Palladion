import os, sys, math
import palladion as P
from palladion.core import Light, lighting
lighting.DEFAULT_FILL = lighting.DEFAULT_SHADOWS = lighting.DEFAULT_SKY_SHADOWS = True
D = P.DEGREES
s = P.Scene(fps=24, background="#5b6470")
w = "#d8cdbb"
for size, at, c in (((60, 60, .1), (0, 0, -.05), "#b9b2a6"), ((.1, 8, 3), (-4, 0, 1.5), w), ((.1, 8, 3), (4, 0, 1.5), w), ((8, .1, 3), (0, 4, 1.5), w if os.environ.get("SAME") else "#9fb4b0"), ((8, 8, .1), (0, 0, 3.05), "#e8e4da")):
    s.add(P.Box(*size, color=c).move_to(at))
l = Light(kind="directional", casts_shadows=True, angular_size=.05, color=os.environ.get("LAMP", "#ffdcae")); l.translation = (-4, -7, 5); s.add(P.Mobject(l.aim((0, 0, .1), illuminance=9)))
if os.environ.get('NODAY'): s.add(P.Mobject(Light(kind='environment', color='#000000')))
s.camera.set(look_at=(0, .6, 1.2), distance=7.5, azimuth=-75 * D, elevation=6 * D, fov=45 * D)
s.camera.finish = None
s.play(P.Wait(1))
P.run(s)
