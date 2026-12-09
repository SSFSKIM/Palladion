"""Manim's `ApplyWave` against evaluation of the built package (`golden.py`; V5, M4), and
what it refuses."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import ApplyWave, Rectangle, Square
from palladion.rate import smooth
from palladion.timeline import Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_indication_wave")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def test_the_width_is_the_subjects_when_the_wave_starts(pld_ir, tmp_path) -> None:
    """A rectangle moved on the timeline before the wave is waved across where it then
    stands, as Manim waves the rectangle moved before the play."""
    case = next(c for c in CASES if c["name"] == "a wide rectangle by the defaults")
    r = Rectangle(width=4.0, height=1.0).insert_n_curves(12)
    r.node.key = "r"
    scene = Scene(fps=30)
    scene.add(r)
    move = r.animate(run_time=10 / 30).shift((-0.5, 0.5, 0.0))
    scene.timeline = Sequential(move, ApplyWave(r), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    expected = golden.decode(case["points"][0])
    for k in range(case["frames"] + 1):
        np.testing.assert_allclose(ev.points("r", 10 + k), expected[k], rtol=0, atol=golden.TOL, err_msg=f"frame {k}")


def test_the_defaults_are_manims() -> None:
    w = ApplyWave(Square())
    assert (w.run_time, w.rate_func, w.lag_ratio, w.wave_func, w.amplitude, w.time_width, w.ripples) == \
        (2, smooth, 0.0, smooth, 0.2, 1, 1)
    assert tuple(w.direction) == (0.0, 1.0, 0.0)


def test_a_direction_out_of_the_plane_is_refused() -> None:
    with pytest.raises(NotImplementedError, match="moves z"):
        ApplyWave(Square(), direction=(0.0, 1.0, 1.0))


def test_a_wave_function_that_cannot_be_traced_is_refused_with_the_reason() -> None:
    with pytest.raises(TypeError, match=r"wave_func cannot be traced.*bool\(\)"):
        ApplyWave(Square(), wave_func=lambda t: t if t < 0.5 else 1 - t)


def test_the_wave_function_runs_once(monkeypatch) -> None:
    calls = []

    def counted(t):
        calls.append(t)
        return smooth(t)

    w = ApplyWave(Square(), wave_func=counted, ripples=3)
    s = Scene(fps=30)
    s.add(w.mobject)
    s.timeline = Sequential(w)
    s.to_wire()
    assert len(calls) == 1


def test_the_direction_and_amplitude_may_be_expressions() -> None:
    from palladion import expr as X

    k = X.param(4)
    w = ApplyWave(Square(), direction=(k, 1.0, 0.0), amplitude=k)
    assert all(isinstance(v, X.Expr) for v in w.vect[:2])
