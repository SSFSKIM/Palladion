"""Manim's pointwise transforms against evaluation of the built package (`golden.py`; V5,
M4): `ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyMatrix` and
`MatrixTransform`, `ApplyPointwiseFunctionToCenter`; and what they refuse."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (ApplyComplexFunction, ApplyMatrix, ApplyPointwiseFunction, ApplyPointwiseFunctionToCenter,
                       MatrixTransform, Square)
from palladion.rate import smooth

from . import golden
from ._warp_functions import W, namespace

CASES = golden.load("v5_transform_pointwise")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())


def test_matrix_transform_is_apply_matrix(pld_ir, tmp_path) -> None:
    """Root I1's name plays Manim's `ApplyMatrix` frames."""
    case = next(c for c in CASES if c["name"] == "ApplyMatrix: 3x3 about a point, a turned triangle")
    steps = [[*s[:2], "MatrixTransform", *s[3:]] if s[:3] == ["new", "f", "ApplyMatrix"] else s for s in case["steps"]]
    golden.compare(case, pld_ir, tmp_path, extra=namespace(), steps=steps)
    assert issubclass(MatrixTransform, ApplyMatrix)


def test_the_defaults_are_manims() -> None:
    s = Square()
    for a, run_time in ((ApplyPointwiseFunction(W.bend, s), 3.0), (ApplyComplexFunction(W.quarter, s), 1.0),
                        (ApplyMatrix([[1, 1], [0, 1]], s), 3.0), (ApplyPointwiseFunctionToCenter(W.toward, s), 3.0)):
        assert (a.run_time, a.rate_func, a.lag_ratio) == (run_time, smooth, 0.0), type(a).__name__
    a = ApplyMatrix([[1, 1], [0, 1]], s)
    assert np.array_equal(a.about_point, [0, 0, 0]) and a.matrix.shape == (3, 3) and a.path_arc == 0


def test_a_function_that_cannot_be_traced_is_refused_with_the_reason_and_the_form_that_holds_it() -> None:
    with pytest.raises(TypeError, match=r"cannot be traced into the warp's map.*bool\(\).*ReplacementTransform"):
        ApplyPointwiseFunction(lambda p: p if p[0] > 0 else -p, Square())
    with pytest.raises(TypeError, match=r"cannot be traced.*complex\(\)"):
        ApplyComplexFunction(lambda z: complex(z) * 2, Square())


def test_a_function_that_moves_z_is_refused() -> None:
    with pytest.raises(NotImplementedError, match="moves z"):
        ApplyPointwiseFunction(W.lift, Square())
    with pytest.raises(NotImplementedError, match="moves z"):
        ApplyMatrix([[1, 0, 0], [0, 1, 0], [0.5, 0, 1]], Square())
    with pytest.raises(NotImplementedError, match="moves z"):
        ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 2]], Square(), about_point=(0, 0, 1))
    ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 2]], Square())  # z scaled about 0 stays 0


def test_a_matrix_of_bad_dimensions_is_manims_error() -> None:
    with pytest.raises(ValueError, match="Matrix has bad dimensions"):
        ApplyMatrix([[1, 0, 0], [0, 1, 0]], Square())


def test_paths_the_warp_cannot_take_are_refused() -> None:
    with pytest.raises(NotImplementedError, match="give path_arc"):
        ApplyPointwiseFunction(W.bend, Square(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="give path_arc"):
        ApplyPointwiseFunction(W.bend, Square(), path_arc=1, path_arc_centers=(0, 0, 0))
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ApplyComplexFunction(W.quarter, Square(), path_arc=1, path_arc_axis=(1, 0, 0))
