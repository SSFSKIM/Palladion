"""A room with a black floor under a bright ceiling: what metal of each roughness shows of it."""
import palladion as P
from palladion.core import Light
D = P.DEGREES
s = P.Scene(fps=30, background="#000000")
def box(x, y, z, color, roughness=.9, **k):
    return P.Box(x[1]-x[0], y[1]-y[0], z[1]-z[0], color=color, roughness=roughness, **k).move_to(((x[0]+x[1])/2, (y[0]+y[1])/2, (z[0]+z[1])/2))
L, W, H = 3.0, 2.4, 2.8
s.add(box((-L, L), (-W, W), (-.1, 0), "#17151a"), box((-L, L), (-W, W), (H, H+.1), "#f2efe8"),
      box((-L-.1, -L), (-W, W), (0, H), "#a94436"), box((L, L+.1), (-W, W), (0, H), "#3c6e9e"), box((-L, L), (W, W+.1), (0, H), "#b9b4aa"), box((-L, L), (-W-.1, -W), (0, H), "#b9b4aa"))
s.add(box((-1.1, 1.1), (.3, 1.2), (.72, .78), "#7a4c2c", .6), *[box((x-.03, x+.03), (y-.03, y+.03), (0, .72), "#c9cdd2", .4, metalness=.9) for x in (-1, 1) for y in (.4, 1.1)])
for k, r in enumerate((.15, .3, .5, .8)):
    s.add(P.Sphere(radius=.2, color="#e6e6ea", metalness=1, roughness=r).move_to((-.8 + .53*k, .7, .98)), P.Cylinder(radius=.14, height=.6, color="#e6e6ea", metalness=1, roughness=r).move_to((-1.4 + .9*k, -.5, .3)))
for x in (-1.6, 1.6):
    lamp = Light(kind="rectangle", size=(.5, .5), casts_shadows=True); lamp.color = "#ffe2bd"; lamp.translation = (x, 1.9, 1.9)
    s.add(P.Mobject(lamp.aim((x, 1.2, H), illuminance=30)))
s.add(P.Mobject(Light(kind="fill")))
s.camera.set(look_at=(0, .4, .9), distance=2.6, azimuth=-90*D, elevation=8*D, fov=52*D)
s.play(P.Wait(1))
P.run(s)
