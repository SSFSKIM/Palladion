"""B2's scenes under one tree's SDK (PYTHONPATH=<tree>/python): for each case a linear 4 s Create at 60 fps,
white on black, written to <out>/<case>.wire, and the never-revealed plot to <out>/<case>_whole.wire.
    PYTHONPATH=<tree>/python python3 b2_wires.py <out>"""
import sys
from pathlib import Path

import numpy as np
from palladion import WHITE, Axes, Create, Scene
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.rate import linear

OUT = Path(sys.argv[1])
OUT.mkdir(parents=True, exist_ok=True)
HALF_PI = float(np.pi / 2)


def foundation_axes():
    return Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0).shift((-3.6, -0.55, 0.0))


CASES = {
    "sin": (Axes, np.sin, dict(x_range=(-3.0, 3.0))),
    "x2": (foundation_axes, lambda x: x * x, dict(x_range=(0, 2))),
    "exp": (Axes, np.exp, dict(x_range=(-3.0, 1.3))),
    "sin_short": (Axes, np.sin, dict(x_range=(-3.0, 2.995))),
    "tan_breaks": (Axes, np.tan, dict(x_range=(-3.0, 3.0), discontinuities=[-HALF_PI, HALF_PI])),
    "tan_traced_only": (Axes, np.tan, dict(x_range=(-3.0, 3.0))),
    "inv_break": (Axes, lambda x: 1 / x, dict(x_range=(-3.0, 3.0), discontinuities=[0.0])),
}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for name, (mk, fn, kw) in CASES.items():
        g = mk().plot(fn, key="plot", color=WHITE, **kw)
        s = Scene(fps=60)
        s.add(g)
        s.timeline = Create(g, rate_func=linear, run_time=4.0, key="reveal")
        (OUT / f"{name}.wire").write_bytes(s.to_wire())
        g = mk().plot(fn, key="plot", color=WHITE, **kw)
        s = Scene(fps=60)
        s.add(g)
        (OUT / f"{name}_whole.wire").write_bytes(s.to_wire())
    # B7: Create and then ApplyMatrix builds; its frames are compared with trunk's (no release reading).
    from palladion import ApplyMatrix, Sequential
    g = Axes().plot(lambda x: x * x, key="plot", color=WHITE, x_range=(-2, 2))
    s = Scene(fps=60)
    s.add(g)
    s.timeline = Sequential(Create(g, rate_func=linear, run_time=1.0), ApplyMatrix([[1.0, 0.5], [0.0, 1.0]], g,
                                                                                    run_time=1.0))
    (OUT / "create_then_shear.wire").write_bytes(s.to_wire())
print("wires written", flush=True)
