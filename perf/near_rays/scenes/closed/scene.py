import palladion as P
from palladion.core import Light, lighting
lighting.DEFAULT_FILL = lighting.DEFAULT_SHADOWS = lighting.DEFAULT_SKY_SHADOWS = True
D = P.DEGREES
s = P.Scene(fps=24, background="#000000")
w = "#ddd8cc"
# A closed room: a red wall at the left, a green one at the right, a blue far one, one lamp under the ceiling.
for size, at, c in (((8, 10, .1), (0, 0, -.05), "#a89c8a"), ((.1, 10, 3), (-4, 0, 1.5), "#b5382a"), ((.1, 10, 3), (4, 0, 1.5), "#3f8f4a"), ((8, .1, 3), (0, 5, 1.5), "#4a6fb0"), ((8, .1, 3), (0, -5, 1.5), w), ((8, 10, .1), (0, 0, 3.05), "#e8e4da"), ((1.4, 1.4, 1.2), (-1.6, 1.6, .6), w), ((1, 1, 2), (1.7, 2.6, 1), w)):
    s.add(P.Box(*size, color=c).move_to(at))
l = Light(kind="rectangle", size=(1.6, 1), casts_shadows=True, color="#ffe2b8"); l.translation = (.6, -1, 2.95); s.add(P.Mobject(l.aim((.6, -1, 0), illuminance=4)))
s.camera.set(look_at=(0, 1.5, 1.3), distance=6.2, azimuth=-90 * D, elevation=3 * D, fov=60 * D)
s.camera.finish = None
s.play(P.Wait(1))
P.run(s)
