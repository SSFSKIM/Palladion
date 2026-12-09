"""Manim's `ComplexHomotopy` and `SmoothedVectorizedHomotopy` against evaluation of the
built package (`golden.py`; V5, M4), and what they refuse."""

from __future__ import annotations

import pytest

from palladion import ComplexHomotopy, SmoothedVectorizedHomotopy, Square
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
