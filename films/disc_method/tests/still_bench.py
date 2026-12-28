import sys, os; sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from look import *
s = P.Scene(fps=60, background=GROUND, look="vivid")
half = laid(shell(P.PI, skin(wet=.3)))
rs = [least(k, k + 1) for k in range(12)]
plates = laid(stack(rs, 0, 12))
curve = laid(P.Curve3D(lambda t: (-f(t), -.05, t), t_range=(0, 12), color=GOLD, thickness=.09, casts_shadows=False))
s.add(half, plates, curve, bench(), room(.1), *evening())
v = s.camera
v.set(look_at=(0, 0, 7.4), distance=70, azimuth=-68*D, elevation=11*D, fov=16.5*D, bloom=.6)
s.add(P.MathTex(r"V=\int_0^{12}\pi\,f(x)^2\,dx", font_size=64, color=CREAM).move_to((0, 3.1, 0)))
s.wait(1)
v.set(look_at=(0, 0, 7.4), azimuth=-90*D, elevation=2*D)
s.wait(1)
P.run(s)
