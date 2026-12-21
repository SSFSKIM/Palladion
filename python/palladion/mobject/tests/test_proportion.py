"""A point at a proportion of a path that is an expression (C3 V5, M1; `proportion.py`):
the expression `point_from_proportion` gives, evaluated at a number, Manim CE 0.20.1's
point within 1e-9 at every recorded proportion (both ends, an even sweep, each curve
boundary of the length table and the floats either side of it; golden
`tests/parity/goldens/v5_proportion.json`), and the number form's point."""

from __future__ import annotations

import base64
import importlib.util
import json
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion import mobject as M
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import ValueTracker, Vector, VMobject
from palladion.theme.colors import Color

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
GOLDEN = json.loads((PARITY / "goldens" / "v5_proportion.json").read_text())
_spec = importlib.util.spec_from_file_location("parity_programs", PARITY / "programs.py")
PROGRAMS = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(PROGRAMS)
CASES = GOLDEN["cases"]
TOL = 1e-9


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


class _At(X._Eval):
    """An expression's value with every read bound to `value`."""

    def __init__(self, value: float):
        super().__init__()
        self.bound = np.float64(value)

    def value(self, e, frame):
        if e.op == Op.Read:
            return self.bound
        return super().value(e, frame)


def at(p, alpha: float) -> np.ndarray:
    ev = _At(alpha)
    return np.array([float(ev.value(c, None)) if isinstance(c, X.Expr) else float(c) for c in p])


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_expression_form_at_a_number_is_manims_point_and_the_number_forms(case) -> None:
    path = PROGRAMS.run(case["steps"], M, Color, lambda step, v: None)["path"]
    alpha = ValueTracker(0.0).value
    p = path.point_from_proportion(alpha)
    assert isinstance(p, Vector) and all(isinstance(c, X.Expr) for c in p[:2]) and p[2] == 0  # a plane path's z
    for a, expected in zip(decode(case["alphas"]), decode(case["points"]), strict=True):
        got = at(p, a)
        np.testing.assert_allclose(got, expected, rtol=0, atol=TOL, err_msg=f"{case['name']}: alpha {a!r}")
        np.testing.assert_allclose(got, path.point_from_proportion(float(a)), rtol=0, atol=1e-15,
                                   err_msg=f"{case['name']}: alpha {a!r}, the number form")


def test_a_translation_that_is_an_expression_is_added_to_the_point() -> None:
    t = ValueTracker(0.5)
    path = VMobject().set_points_as_corners([(0, 0, 0), (2, 0, 0), (2, 2, 0)]).shift((t.value, 0, 0))
    p = path.point_from_proportion(ValueTracker(0.0).value)
    np.testing.assert_allclose(at(p, 0.25), (1.0 + 0.25, 0.0, 0.0), rtol=0, atol=1e-15)  # every read bound to 0.25
    np.testing.assert_allclose(at(p, 1.0), (2.0 + 1.0, 2.0, 0.0), rtol=0, atol=1e-15)


def test_outside_zero_and_one_an_expression_holds_the_nearer_end_and_a_number_raises() -> None:
    path = VMobject().set_points_as_corners([(0, 0, 0), (2, 0, 0), (2, 2, 0)])
    p = path.point_from_proportion(ValueTracker(0.0).value)
    np.testing.assert_allclose(at(p, -0.5), (0, 0, 0), rtol=0, atol=0)
    np.testing.assert_allclose(at(p, 1.5), (2, 2, 0), rtol=0, atol=0)
    for alpha in (-0.5, 1.5):
        with pytest.raises(ValueError, match="not between 0 and 1"):
            path.point_from_proportion(alpha)


def test_a_path_of_no_complete_curve_refuses() -> None:
    path = VMobject()
    path.start_new_path((1.0, 0.0, 0.0))
    with pytest.raises(ValueError, match="no complete cubic"):
        path.point_from_proportion(ValueTracker(0.0).value)


def test_a_multi_curve_path_whose_points_are_expressions_refuses_at_the_authors_line() -> None:
    path = VMobject(expression_points=True).set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])
    path.scale(ValueTracker(2.0).value)
    with pytest.raises(DiagnosticError) as e:
        path.point_from_proportion(ValueTracker(0.0).value)
    assert e.value.code == "TIME_VARYING_READ" and e.value.file == __file__


def test_a_proportion_that_is_a_constant_expression_is_the_number_form() -> None:
    path = VMobject().set_points_as_corners([(0, 0, 0), (2, 0, 0), (2, 2, 0)])
    p = path.point_from_proportion(X.const(0.75))
    assert not isinstance(p, Vector)
    np.testing.assert_array_equal(p, path.point_from_proportion(0.75))


def test_a_sliding_chord_supplies_its_own_midpoint(pld_ir, tmp_path):
    import palladion as P
    from palladion.animation.tests.golden import Evaluated

    s = P.Scene(fps=30)
    d = P.ValueTracker(-1.)
    half = X.sqrt(1 - d.value*d.value)
    chord = P.Line((-half, d.value, 0), (half, d.value, 0), key="AB")
    mid = P.Dot(chord.get_midpoint(), key="M")
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(chord.get_midpoint()[1])
    bead = P.Dot(chord.point_from_proportion(.5 + d.value), key="bead")
    s.add(d, chord, mid, bead)
    s.play(d.animate(run_time=1., rate_func=P.linear).set_value(1.))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    for f in range(31):
        a, b = ev.points("AB", f)[[0, -1]]
        u = min(1., max(0., f / 15 - .5))
        np.testing.assert_allclose(ev.points("M", f).mean(0), (a + b) / 2, atol=1e-10)
        np.testing.assert_allclose(ev.points("bead", f).mean(0), (1-u)*a + u*b, atol=1e-10)


def test_one_moving_cubic_uses_its_handles_and_translation():
    t = ValueTracker(.25).value
    curve = VMobject(expression_points=True)
    curve.add_cubic_bezier_curve((0., 0., 0.), (t, 2., 0.), (1., 2., 0.), (2., 0., 0.))
    curve.shift((t, 0., 0.))
    with pytest.raises(ValueError, match="not between"):
        curve.point_from_proportion(1.25)
    for u in (.0, .25, .5, 1.):
        want = [u + 3*(1-u)**2*u*u + 3*(1-u)*u*u + 2*u**3, 6*(1-u)*u, 0.]
        np.testing.assert_allclose(at(curve.point_from_proportion(t), u), want, atol=1.e-12)
