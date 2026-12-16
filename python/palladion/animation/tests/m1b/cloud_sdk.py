"""The S09-like cloud as the SDK writes it (`cloud_common.py`). `make(frame_clock, extra_wait)` returns a fresh
Scene; `extra_wait` (seconds) closes the timeline with one more wait."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import cloud_common as K  # noqa: E402
from palladion import Dot, ValueTracker, VMobject  # noqa: E402
from palladion.timeline import Scene, Sequential, Wait  # noqa: E402


def make(frame_clock: str = "manim", extra_wait: float | None = None) -> Scene:
    b, f = ValueTracker(K.B0, key="b"), ValueTracker(K.F_START, key="f")
    dots = [Dot((K.X0, K.Y0 + K.DY * (i - (K.N - 1) / 2), 0.0)) for i in range(K.N)]
    for i, d in enumerate(dots):
        d.node.key = f"e{i}"
        d.set_opacity(0.0)
    # The release's cloud is a VGroup. Here a VMobject holds the dots: an updater on a VGroup, which has no node in
    # this SDK, is not admitted (clause 2) and does not bake, so the carrier needs a node of its own; an empty
    # path draws nothing, and the dots, the step's only writes, are the same objects either way.
    cloud = VMobject()
    cloud.add(*dots)
    state = K.new_state()

    def emit(m, dt):
        for d, (x, y, o) in zip(m, K.step(state, b.get_value(), f.get_value(), dt), strict=True):
            d.move_to((x, y, 0.0))
            d.set_opacity(o)

    cloud.add_updater(emit)
    s = Scene(fps=K.FPS, frame_clock=frame_clock)
    s.add(cloud)
    s.timeline = Sequential(Wait(K.WAIT1), b.animate(run_time=K.RAMP_B).set_value(K.B1),
                            f.animate(run_time=K.RAMP_F).set_value(K.F_END), Wait(K.WAIT2),
                            *((Wait(extra_wait),) if extra_wait is not None else ()))
    return s
