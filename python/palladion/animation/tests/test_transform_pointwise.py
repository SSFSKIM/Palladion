"""Manim's pointwise transforms against evaluation of the built package (`golden.py`; V5,
M4): `ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyMatrix` and
`MatrixTransform`, `ApplyPointwiseFunctionToCenter`; and what they refuse."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (ApplyComplexFunction, ApplyMatrix, ApplyPointwiseFunction, ApplyPointwiseFunctionToCenter,
                       MatrixTransform, Square)
from palladion import expr as X
from palladion.animation._warp import bind
from palladion.animation.pointwise import path_map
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


def _value(e, params):
    return X._evaluate(bind((X.lift(e),), params)[0])


@pytest.mark.parametrize("arc", [0.0, 0.005, -0.005, 0.8, -1.2, float(np.pi), 2.5])
@pytest.mark.parametrize("sign", [1.0, -1.0])
def test_an_expression_path_arc_takes_manims_branches_as_conditions(arc, sign) -> None:
    """The straight path under 0.01 and the arc of pi without its centre's offset, as the
    path of the number does."""
    image = W.bend(np.array([X.param(0), X.param(1), 0.0], dtype=object))[:2]
    number, traced = path_map(image, arc, sign), path_map(image, X.param(4), X.param(5))
    for x, y, a in ((0.3, -0.7, 0.0), (0.3, -0.7, 0.4), (-1.2, 0.5, 1.0)):
        at = {0: x, 1: y, 2: a}
        for n, t in zip(number, traced, strict=True):
            assert _value(t, {**at, 4: arc, 5: sign}) == pytest.approx(_value(n, at), abs=1e-12)


def test_numbers_stay_expressions() -> None:
    """`path_arc`, `about_point` and the arc axis's z are kept as the expressions given."""
    k, a = X.param(4), X.param(5)
    s = Square()
    assert ApplyPointwiseFunction(W.bend, s, path_arc=k).path_arc is k
    m = ApplyMatrix([[1.0, 0.5], [0.0, 1.0]], s, about_point=(a, 0.25, 0.0))
    assert m.about_point[0] is a
    fx = m._image[0]  # (x - a) + 0.5 (y - 0.25) + a
    assert _value(fx, {0: 1.0, 1: 2.0, 4: 0.0, 5: 3.0}) == pytest.approx(1.0 + 0.5 * 1.75)
    ApplyPointwiseFunction(W.bend, s, path_arc=1.0, path_arc_axis=(0.0, 0.0, a))
    ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 1]], s, about_point=(0.0, 0.0, a))  # z kept about any z


def test_what_planarity_reads_is_refused_unless_0_by_its_form() -> None:
    a = X.param(5)
    with pytest.raises(NotImplementedError, match="0 by their form"):
        ApplyPointwiseFunction(W.bend, Square(), path_arc=1.0, path_arc_axis=(a, 0.0, 1.0))
    with pytest.raises(NotImplementedError, match=r"moves z.*\(0, 0, m\) about a point at z = 0"):
        ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 2]], Square(), about_point=(0.0, 0.0, a))
    with pytest.raises(NotImplementedError, match="moves z"):
        ApplyMatrix([[1, 0, 0], [0, 1, 0], [a, 0, 1]], Square())


def test_the_centre_moves_to_the_functions_point_its_z_included() -> None:
    """`move_to(function(centre))`: a function that reads or moves z is Manim's move."""
    s = Square()
    a = ApplyPointwiseFunctionToCenter(lambda p: np.array([p[0] + 1.0, p[1], p[2] + 0.5]), s)
    assert [float(v) for v in bind(a._image, {0: 0.0, 1: 0.0, 3: 0.0})] == [1.0, 0.0, 0.5]
