"""Compare unforced AD14 outcomes on main and the fixed-family head.

Run once per checkout via tools/env, with its matching PALLADION_PLD_IR.
Each exemption runs on both clocks. The tracer control uses Manim's.
Use each branch's normal admission; never force the bake. The evaluator on
branches with verification calls bake.accept before reading any frames.
Pass this script on stdin to use it against a checkout that predates it.
"""

import os
from pathlib import Path
import sys
import tempfile

import numpy as np

sys.path.insert(0, str(Path.cwd() / "python"))
from palladion.animation import bake  # noqa: E402
from palladion.animation.tests import golden, release_grid as grid  # noqa: E402
from palladion.animation.tests.test_bake_parity import _built, _keyed, _state  # noqa: E402
from palladion.animation.tests.test_schedule_golden import BUILDS, CASES, _decode  # noqa: E402
from palladion.animation.updaters import UpdaterRefused  # noqa: E402
from palladion.ir.diagnostics import DiagnosticError  # noqa: E402
from palladion.mobject import STROKE_WIDTH_UNIT  # noqa: E402


def evaluate(make, tmp):
    samples = bake.record(make())
    scene = make()
    bake.provide(scene, samples)
    return golden.Evaluated(os.environ["PALLADION_PLD_IR"], scene, tmp)


def exemption(rp, case, clock, tmp):
    offset = {}

    def make():
        sc, objects = grid.build_scene(rp, case)
        sc.frame_clock = clock
        offset.update({k: h.get_x() - float(h.node.base("translation")[0]) for k, h in objects.items()})
        return sc

    ev = evaluate(make, tmp)
    rows = rp.rows(case)
    assert len(ev.frames) == len(rows) + 1
    key = "w" if case["write"] == "argument" else "x"
    gap = 0.
    for k, row in enumerate(rows):
        got = (ev.prop(key, "stroke_width", k)[0] / STROKE_WIDTH_UNIT if case["write"] == "stroke"
               else ev.prop(key, "translation", k)[0] + offset[key])
        y = ev.prop("y", "translation", k)[0] + offset["y"]
        assert np.isfinite([got, y, row.value, row.y_x]).all()
        gap = max(gap, abs(got - row.value), abs(y - row.y_x))
    return gap


def traced(name, build, tmp):
    state = CASES[name]["state"]
    keys = {}

    def make():
        sc, handles = _built(build)
        keys.update(_keyed(handles, state["objects"]))
        return sc

    ev = evaluate(make, tmp)
    assert len(ev.frames) == CASES[name]["frames"] + 1
    for n, rows in state["objects"].items():
        for phase, frame, want in zip(state["phase"], _decode(state["frame"]), _decode(rows), strict=True):
            if phase == "frame":
                got = _state(ev, keys[n], int(frame))
                if want[14]:
                    np.testing.assert_allclose(got, want, rtol=0, atol=1e-6)
                else:
                    assert not got[14]
    return 0.


def check(tag, fn, *args):
    with tempfile.TemporaryDirectory() as tmp:
        try:
            error = fn(*args, Path(tmp))
        except (UpdaterRefused, DiagnosticError, NotImplementedError) as exc:
            why = getattr(exc, "code", type(exc).__name__)
            print(tag, "refused", why, grid._where(exc))
        else:
            print(tag, "match" if error <= grid.TOL else "differs", error)


if __name__ == "__main__":
    rp = grid.grid()
    for clock in ("exact", "manim"):
        for i, case in enumerate(rp.cases("release_parity_exemption")):
            check(f"{clock}-{i}", exemption, rp, case, clock)
    row, builder, _ = next(t for t in BUILDS if t[0].startswith("resume_counts: a single .animate on P with suspend"))
    check("clock", traced, row, builder)
