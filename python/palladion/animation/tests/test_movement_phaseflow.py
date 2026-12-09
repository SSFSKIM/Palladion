"""Manim's `PhaseFlow` against evaluation of the built package (`golden.py`; V5, M4): its
Euler steps per frame as a bounded loop in a warp's map; the map between frames; and what
it refuses."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import PhaseFlow, Square
from palladion import expr as X
from palladion.rate import linear, there_and_back
from palladion.timeline import Scene, Sequential, Wait

from . import golden
from ._warp_functions import W, namespace

CASES = golden.load("v5_movement_phaseflow")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())


N, STEP = 30, 1 / 30


def alphas(n=N, run_time=1.0):
    """Manim's progress at each frame of the play, then 1 at its finish."""
    return [k * STEP / run_time for k in range(n)] + [1.0]


def flowed(point, rate, p, vt=1.0):
    """Manim's steps at the frames passed by progress `p`, the current one in proportion:
    the map the warp is written to hold, in numpy."""
    x = np.array([*point, 0.0])
    a = alphas()
    for k in range(N):
        dt = vt * (rate(min(max(p, a[k]), a[k + 1])) - rate(a[k]))
        x = x + dt * W.current(x)
    return x[:2]


def mapped(flow, p, point):
    fn = flow._map(N, STEP)
    return np.array([float(v) for v in fn(X.const(p), X.const(point[0]), X.const(point[1]))])


@pytest.mark.parametrize("rate", [linear, there_and_back], ids=["linear", "there_and_back"])
def test_between_frames_the_current_step_is_taken_in_proportion(rate) -> None:
    """At a frame's progress the map is Manim's frame; inside a frame it moves on by a part
    of that frame's step, so the shutter steps of one frame see the motion; and a progress
    a hair under a frame's changes the result by rounding, not by a whole step."""
    flow = PhaseFlow(W.current, Square(), rate_func=rate)
    a, point = alphas(), (0.4, -0.3)
    for k in (1, 7, 29, 30):
        np.testing.assert_allclose(mapped(flow, a[k], point), flowed(point, rate, a[k]), rtol=0, atol=1e-14)
        below = mapped(flow, np.nextafter(a[k], 0) - 1e-15, point)
        np.testing.assert_allclose(below, mapped(flow, a[k], point), rtol=0, atol=1e-12)
    mid = (a[7] + a[8]) / 2
    got, before, after = mapped(flow, mid, point), mapped(flow, a[7], point), mapped(flow, a[8], point)
    np.testing.assert_allclose(got, flowed(point, rate, mid), rtol=0, atol=1e-14)
    assert np.linalg.norm(got - before) > 1e-4 and np.linalg.norm(got - after) > 1e-4


def test_the_defaults_are_manims() -> None:
    f = PhaseFlow(W.current, Square())
    assert (f.run_time, f.rate_func, f.lag_ratio, f.virtual_time, f.suspend_mobject_updating) == \
        (1.0, linear, 0.0, 1, False)


def test_the_function_runs_once() -> None:
    calls = []

    def counted(p):
        calls.append(p)
        return W.current(p)

    flow = PhaseFlow(counted, Square())
    flow._map(N, STEP)(X.param(0), X.param(1), X.param(2))
    assert len(calls) == 1


def test_an_elastic_run_time_is_refused_at_the_authors_line() -> None:
    with pytest.raises(ValueError, match="elastic run time has no frame count"):
        PhaseFlow(W.current, Square(), run_time=(1, 2))


def test_a_run_time_of_part_of_a_frame_is_refused_at_the_compile() -> None:
    s = Square()
    scene = Scene(fps=30)
    scene.add(s)
    scene.timeline = Sequential(PhaseFlow(W.current, s, run_time=1.01), Wait(1 / 30))
    with pytest.raises(ValueError, match="not whole frames at 30 fps"):
        scene.to_wire()


def test_a_function_that_cannot_be_traced_or_moves_z_is_refused() -> None:
    with pytest.raises(TypeError, match=r"cannot be traced into the warp's map.*bool\(\).*stepped bake"):
        PhaseFlow(lambda p: p if p[0] > 0 else -p, Square())
    with pytest.raises(NotImplementedError, match="moves z"):
        PhaseFlow(W.climb, Square())
