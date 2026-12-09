"""Manim's `ComplexHomotopy` and `SmoothedVectorizedHomotopy` against evaluation of the
built package (`golden.py`; V5, M4), and what they refuse."""

from __future__ import annotations

import pytest

from palladion import ComplexHomotopy, SmoothedVectorizedHomotopy, Square
from palladion import expr as X
from palladion.animation._complex import Traced, traced_complex
from palladion.animation._warp import bind
from palladion.rate import smooth

from . import golden
from ._warp_functions import H, W, namespace

CASES = golden.load("v5_movement_homotopies")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())


def test_a_complex_homotopy_that_cannot_be_traced_is_refused_with_the_reason() -> None:
    """A branch on the time meets the tracer's refusal at the author's line."""
    with pytest.raises(TypeError, match=r"cannot be traced into the warp's map.*bool\(\)"):
        ComplexHomotopy(W.branch, Square())
    with pytest.raises(TypeError, match="cannot be traced.*numpy.tan has no traced form on a complex value"):
        ComplexHomotopy(lambda z, t: z + t * __import__("numpy").tan(z), Square())


def test_the_complex_function_runs_once() -> None:
    calls = []

    def counted(z, t):
        calls.append(t)
        return W.spin(z, t)

    ComplexHomotopy(counted, Square())
    assert len(calls) == 1


def test_the_defaults_are_manims() -> None:
    for cls, fn in ((ComplexHomotopy, W.spin), (SmoothedVectorizedHomotopy, H.shear)):
        a = cls(fn, Square())
        assert (a.run_time, a.rate_func, a.lag_ratio, a.apply_function_kwargs) == (3, smooth, 0.0, {})


def test_a_smoothed_homotopy_that_moves_z_is_refused() -> None:
    with pytest.raises(NotImplementedError, match="moves z"):
        SmoothedVectorizedHomotopy(H.lift, Square())


def _at(e, x, y, t=0.0):
    return X._evaluate(bind((X.lift(e),), {0: x, 1: y, 2: t})[0])


def test_equality_of_a_complex_value_is_a_condition_on_both_parts() -> None:
    z = Traced(X.param(0), X.param(1))
    points = ((0.0, 0.0), (0.0, 1.0), (1.0, 0.0), (1.0, 1.0))
    for cond, of in ((z == 0, lambda w: w == 0), (z != 0, lambda w: w != 0), (z == 1j, lambda w: w == 1j),
                     (z != 1 + 1j, lambda w: w != 1 + 1j), (0 == z, lambda w: 0 == w)):
        assert [_at(cond, x, y) for x, y in points] == [float(of(complex(x, y))) for x, y in points]
    assert (Traced(2.0) == 2) is True and (Traced(2.0) != 2) is False


@pytest.mark.parametrize("branch", [lambda z, t: z if z == 0 else z * (1 + t),
                                    lambda z, t: z * (1 + t) if z != 0 else z], ids=["==", "!="])
def test_a_branch_on_complex_equality_is_refused_naming_where(branch) -> None:
    with pytest.raises(TypeError, match=r"cannot be traced into the warp's map.*bool\(\).*np\.where"):
        ComplexHomotopy(branch, Square())


@pytest.mark.parametrize("f", [lambda z, t: z ** t, lambda z, t: z ** (1 + t), lambda z, t: t ** z,
                               lambda z, t: z ** (t * 1j), lambda z, t: (z - 0.5) ** (0.5 + 0.25j),
                               lambda z, t: 2 ** z, lambda z, t: z ** 2],
                         ids=["z^t", "z^(1+t)", "t^z", "z^(ti)", "(z-0.5)^w", "2^z", "z^2"])
def test_a_power_is_pythons_at_a_zero_base_and_a_zero_exponent(f) -> None:
    """CPython's complex power: 1 to the exponent 0, 0 of the base 0; elsewhere its polar
    form. (Where Python raises, a zero base to an exponent with an imaginary or negative
    real part, the map is not compared.)"""
    w = traced_complex(f, Traced(X.param(0), X.param(1)), Traced(X.param(2)))
    for x, y in ((0.0, 0.0), (0.5, 0.0), (0.5, 0.5), (-1.0, 0.25)):
        for t in (0.0, 0.5, 1.0):
            try:
                want = complex(f(complex(x, y), t))
            except ZeroDivisionError:
                continue
            got = complex(_at(w[0], x, y, t), _at(w[1], x, y, t))
            assert abs(got - want) < 1e-12, (x, y, t, got, want)
