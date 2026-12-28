import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
scene = P.Scene(fps=60, background=GROUND)
N, OUT = 12, 7
d = TOP/N
discs = [disc(least(k*d, (k + 1)*d), k*d, (k + 1)*d) for k in range(N) if k != OUT]
shell = pot(clay(wet=.3), angle=P.PI)
at, r = 20.5, least(OUT, OUT + 1)
face = at + 1 - .02
one = disc(r, at, at + 1)
radius = P.Line3D((0, 0, face + .06), (-r, 0, face + .06), thickness=.09, color=GOLD, casts_shadows=False)
hub = P.Sphere(radius=.17, color=CREAM, casts_shadows=False).move_to((0, 0, face + .05))
axis = P.Line3D((0, 0, -3.5), (0, 0, 26.5), thickness=.035, color=CREAM, casts_shadows=False)
curve = P.Curve3D(lambda t: (-f(t), -.05, t), t_range=(0, 12), color=GOLD, thickness=.09)
thick = P.Line3D((-r - .55, 0, at), (-r - .55, 0, at + 1), thickness=.09, color=MINT, casts_shadows=False)
ends = [P.Line3D((-r - .15, 0, z), (-r - .95, 0, z), thickness=.05, color=MINT) for z in (at, at + 1)]
scene.add(shell, *discs, one, radius, hub, axis, curve, thick, *ends, *lamps(low=.3))
view = scene.camera
view.set(look_at=(-.4, 0, 11.4), distance=110, azimuth=-90*P.DEGREES, elevation=22*P.DEGREES, fov=9.6*P.DEGREES, roll=-90*P.DEGREES, bloom=.6)
words = P.MathTex(r"\text{one slice}", "=", r"\pi", "r^2", r"\,dx", font_size=60, color=CREAM)
words[3].set_color(GOLD); words[4].set_color(MINT)
words.move_to((3.9, -3.05, 0))
scene.add(view.label(P.MathTex("r", font_size=56, color=GOLD), at=(-r/2, 0, face + .06), side=P.LEFT),
          view.label(P.MathTex("dx", font_size=50, color=MINT), at=(-r - 1.1, 0, at + .5), side=P.UP), words)
scene.wait(1)
P.run(scene)
