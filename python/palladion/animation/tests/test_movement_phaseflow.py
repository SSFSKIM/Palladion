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


def mapped(flow, p, point):
    fn = flow._map(N, STEP)
    return np.array([float(v) for v in fn(X.const(p), X.const(point[0]), X.const(point[1]))])


def manim_frames(point, rate, vt=1.0):
    """Manim's frames, independently: one Euler step per frame of the play, from the
    rate's change between two frames (`PhaseFlow.interpolate_mobject`), then the finish."""
    x, last, out = np.array([*point, 0.0]), 0.0, []
    for a in alphas():
        x = x + vt * (rate(a) - rate(last)) * W.current(x)
        last = a
        out.append(x[:2].copy())
    return [np.array(point, dtype=float)] + out[1:]


def kinked(t):
    """A rate that turns inside a frame (at 0.51, between frames 15 and 16): Manim's frames
    see only its values at the frames."""
    return np.minimum(1.9 * t, 0.969 + 0.1 * (t - 0.51))


@pytest.mark.parametrize("rate", [linear, there_and_back, kinked], ids=["linear", "there_and_back", "kinked"])
def test_between_frames_the_map_moves_straight_from_one_manim_frame_to_the_next(rate) -> None:
    """At a frame's progress the map is Manim's frame; inside frame k it is the point a
    part of the way from Manim's frame k to frame k + 1, that part the frame elapsed (the
    oracle interpolates Manim's two frames, not the map's formula), so a turn of the rate
    inside a frame moves nothing between its instants."""
    flow = PhaseFlow(W.current, Square(), rate_func=rate)
    a, point = alphas(), (0.4, -0.3)
    frames = manim_frames(point, rate)
    for k in (1, 7, 15, 16, 29, 30):
        np.testing.assert_allclose(mapped(flow, a[k], point), frames[k], rtol=0, atol=1e-13)
    for k, part in ((7, 0.5), (15, 0.25), (15, 0.9), (29, 0.6)):
        p = a[k] + part * (a[k + 1] - a[k])
        oracle = frames[k] + part * (frames[k + 1] - frames[k])
        np.testing.assert_allclose(mapped(flow, p, point), oracle, rtol=0, atol=1e-13)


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
