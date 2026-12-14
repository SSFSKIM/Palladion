"""Q3(c) trunk controls: (i) a move along a whole plot, nothing revealing it; (ii) the same scenes along a VMobject
holding the plot's Manim points (what V5's trim check applies to).
    cd <tree> && tools/env python3 q3_trunk_controls.py"""
import numpy as np
from palladion import Axes, Create, Dot, MoveAlongPath, VMobject
from palladion.timeline import Parallel, Scene, Sequential

def attempt(name, make):
    try:
        make().to_wire(); print(f"== {name}: BUILDS")
    except Exception as e:
        print(f"== {name}: REFUSED: {type(e).__name__}: {e}")

for plot, fn, xr in (("x2", lambda x: x * x, (-2, 2)), ("sin", np.sin, (-3, 3))):
    def whole():
        ax = Axes(); g = ax.plot(fn, x_range=xr); d = Dot(); s = Scene(fps=30); s.add(g, d)
        s.timeline = Sequential(MoveAlongPath(d, g)); return s
    attempt(f"{plot}: move along the whole plot, no reveal", whole)
    def path_of(g):
        P = np.asarray(g.points, dtype=float); return VMobject().set_anchors_and_handles(P[0::4], P[1::4], P[2::4], P[3::4])
    def vm_parallel():
        ax = Axes(); p = path_of(ax.plot(fn, x_range=xr)); d = Dot(); s = Scene(fps=30); s.add(d)
        s.timeline = Sequential(Parallel(Create(p), MoveAlongPath(d, p))); return s
    attempt(f"{plot}: VMobject of the plot's points, Create beside the move", vm_parallel)
    def vm_half():
        ax = Axes(); p = path_of(ax.plot(fn, x_range=xr)); d = Dot(); s = Scene(fps=30); s.add(d)
        s.timeline = Sequential(Create(p, run_time=1, rate_func=lambda t: 0.5 * t), MoveAlongPath(d, p)); return s
    attempt(f"{plot}: VMobject of the plot's points, half Create then move", vm_half)
