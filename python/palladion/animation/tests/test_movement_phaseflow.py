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

# Manim's flow ignores a lag; here one is refused (`test_lag.py`).
CASES = [c for c in golden.load("v5_movement_phaseflow") if "its lag unused" not in c["name"]]


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())


N, STEP = 30, 1 / 30


def own(k):
    """A run of 1 s on its own clock: frame k at k / 30, 1 from frame 30."""
    return X.where(k >= N, 1.0, (k * STEP) / 1.0)


def alphas(n=N, run_time=1.0):
    """Manim's progress at each frame of the play, then 1 at its finish."""
    return [k * STEP / run_time for k in range(n)] + [1.0]


def mapped(flow, p, point):
    fn = flow._map(N, own)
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
    flow._map(N, own)(X.param(0), X.param(1), X.param(2))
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


def test_in_a_lagged_group_the_flow_steps_at_the_groups_frames(monkeypatch) -> None:
    """Members of 1 s under a lag of 0.25 start 7.5 frames apart in a group of 45 frames:
    each flow's frames are the group's 45, frame k at the member's clamped progress at
    k / 45 (Manim's sub-alpha), so the second member's first step is half a frame's."""
    from palladion.timeline import LaggedStart

    seen = []
    real = PhaseFlow._frames

    def spy(self, compiler):
        n, alpha = real(self, compiler)
        seen.append((n, [X._evaluate(X.lift(alpha(X.const(float(k))))) for k in range(n + 1)]))
        return n, alpha

    monkeypatch.setattr(PhaseFlow, "_frames", spy)
    squares = [Square().shift((2.0 * i, 0.0, 0.0)) for i in range(3)]
    scene = Scene(fps=30)
    scene.add(*squares)
    scene.timeline = Sequential(LaggedStart(*[PhaseFlow(W.current, s) for s in squares], lag_ratio=0.25),
                                Wait(1 / 30))
    scene.to_wire()
    assert [n for n, _ in seen] == [45, 45, 45]
    for i, (_, a) in enumerate(seen):
        start = 0.25 * i
        want = [min(max((k / 45 * 1.5 - start) / 1.0, 0.0), 1.0) for k in range(45)] + [1.0]
        np.testing.assert_allclose(a, want, rtol=0, atol=1e-15)
    assert seen[1][1][8] == pytest.approx(0.5 / 30)


def test_a_member_starting_and_ending_between_frames_moves_straight_between_manims_frames(monkeypatch) -> None:
    """The second of three 1 s flows under a lag of 0.25 runs from group frame 7.5 to 37.5
    of 45. Between two group frames its map is the point part of the way from Manim's
    frame to the next, that part read on the group's clock (the oracle runs Manim's steps
    at the group's frames on its own, `AnimationGroup.interpolate`'s sub-alpha, and
    interpolates two of them): halfway into frame 7 it is halfway to frame 8, though its
    own progress is still 0 there."""
    from fractions import Fraction

    from palladion.animation.phaseflow import _Frames
    from palladion.timeline import LaggedStart
    from palladion.timeline import compile as kernel

    n, start = 45, 0.25
    clock = kernel.Clock(None, Fraction(1, 6), Fraction(5, 6))

    def alpha(k):  # as PhaseFlow._frames gives it on a group's clock
        return X.where(k >= n, 1.0, clock.progress(k / n))

    point = (0.4, -0.3)
    x, frames = np.array([*point, 0.0]), [np.array(point)]
    last = 0.0
    for j in range(1, n + 1):  # Manim's frames of the group, then its finish
        sub = 1.0 if j == n else min(max((j / n * 1.5 - start) / 1.0, 0.0), 1.0)
        x = x + (linear(sub) - linear(last)) * W.current(x)
        last = sub
        frames.append(x[:2].copy())
    flow = PhaseFlow(W.current, Square())
    fn = flow._map(n, alpha)
    for j, part in ((7, 0.0), (7, 0.5), (7, 0.9), (8, 0.0), (20, 0.3), (37, 0.25), (37, 0.5), (37, 0.75), (38, 0.0)):
        p = (j + part) / n
        got = np.array([float(v) for v in fn(X.const(p), X.const(point[0]), X.const(point[1]))])
        oracle = frames[j] + part * (frames[j + 1] - frames[j])
        np.testing.assert_allclose(got, oracle, rtol=0, atol=1e-13, err_msg=f"frame {j} + {part}")
    assert np.linalg.norm(frames[8] - frames[7]) > 1e-3  # the partial first step moves

    seen = []  # the compile hands the map the clock's own progress, the member's window kept
    real = kernel.Compiler.warp

    def spy(self, node, fn, *, during, **kw):
        seen.append(during)
        return real(self, node, fn, during=during, **kw)

    monkeypatch.setattr(kernel.Compiler, "warp", spy)
    squares = [Square().shift((2.0 * i, 0.0, 0.0)) for i in range(3)]
    scene = Scene(fps=30)
    scene.add(*squares)
    scene.timeline = Sequential(LaggedStart(*[PhaseFlow(W.current, s) for s in squares], lag_ratio=0.25),
                                Wait(1 / 30))
    scene.to_wire()
    assert all(isinstance(c, _Frames) and c.progress(0.3) == 0.3 for c in seen)
    assert [(c.start, c.end) for c in seen] == [(0, Fraction(2, 3)), (Fraction(1, 6), Fraction(5, 6)),
                                                (Fraction(1, 3), 1)]


def test_a_field_whose_loop_starts_from_the_point_flows_as_its_unrolled_form() -> None:
    """A field's loop that reads the point only as its initial value is carried through the
    flow's steps: it maps as the same field with that loop unrolled in Python."""
    looped = PhaseFlow(lambda p: np.array([X.loop(2, p[1], lambda k, s: 0.5 * s + 0.1), -p[0], 0.0]), Square())
    unrolled = PhaseFlow(lambda p: np.array([0.5 * (0.5 * p[1] + 0.1) + 0.1, -p[0], 0.0]), Square())
    for p in (0.0, 0.37, 1.0):
        np.testing.assert_allclose(mapped(looped, p, (0.4, -0.3)), mapped(unrolled, p, (0.4, -0.3)), rtol=0,
                                   atol=1e-15)
