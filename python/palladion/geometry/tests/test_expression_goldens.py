"""Each shape built from an expression gives Manim's points at each value the expression
takes (C3 V4, AD4 items 4 and 5): every template of `v4_expression.json` is built once
with a runtime input in the place of its sampled parameter (or of its target's size or
position), and its record, read with the input bound to each sampled value, equals the
golden's for that value within 1e-9."""

from __future__ import annotations

import contextlib
import numpy as np
import pytest

from palladion import expr as X
from palladion import timeline as TL
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import Mobject
from palladion.theme.colors import Color

from .golden import PROGRAMS, RECORD, Namespace, check, dashed, golden, is_group, is_label

SCENE = TL.Scene()
V = SCENE.core.runtime_input("v4_sampled", 1.0, min=-10.0, max=10.0)
# Values at which the expression path is a named difference, checked apart (below).
APART = {("ArcBetweenPoints angle", 0.0)}
# Templates refused until the core's dash takes a dash length to recount by (approved,
# `Dash.dash_length`; V2's milestone): a dashed line whose ends vary.
WAITING = {"DashedLine end", "DashedLine diagonal end", "DashedLine start"}


class _At(X._Eval):
    def __init__(self, value: float) -> None:
        super().__init__()
        self.v = value

    def value(self, e, frame):
        if e.op in (Op.Read, Op.RuntimeInput, Op.Time):
            return np.float64(self.v)
        return super().value(e, frame)


@contextlib.contextmanager
def bound(value: float):
    """Within it, a number read from an expression is its value at `value` (the record
    reads numbers as Manim's mobjects give them)."""
    original = X.Expr.__float__
    X.Expr.__float__ = lambda e: float(_At(value).value(e, None))
    try:
        yield
    finally:
        X.Expr.__float__ = original


def substitute(steps, value):
    if steps == {"sampled": "v"}:
        return value
    if isinstance(steps, list):
        out = [substitute(x, value) for x in steps]
        # A point holding the value goes to the program's decoder as a tuple, which it passes
        # on as given: a list of points it reads as a float array, which would read the value.
        return tuple(out) if {"sampled": "v"} in steps else out
    if isinstance(steps, dict):
        return {k: substitute(x, value) for k, x in steps.items()}
    return steps


def templates() -> dict[str, list]:
    out: dict[str, list] = {}
    for case in golden("v4_expression"):
        if "sampled" in case:
            name = case["name"].rsplit(" = ", 1)[0]
            out.setdefault(name, []).append(case)
    return out


TEMPLATES = templates()


@pytest.mark.parametrize("name", sorted(TEMPLATES))
def test_a_shape_built_from_an_expression_gives_manims_points_at_each_value(name) -> None:
    cases = TEMPLATES[name]
    template = cases[0]["sampled"]["template"]
    if name in WAITING:
        from palladion.ir.diagnostics import DiagnosticError

        with pytest.raises(DiagnosticError, match="how many dashes"):
            PROGRAMS.run(substitute(template, V), Namespace(), Color, lambda step, v: None)
        return
    objs = PROGRAMS.run(substitute(template, V), Namespace(), Color, lambda step, v: None)
    shapes = {k: o for k, o in objs.items() if isinstance(o, Mobject)}
    assert any(getattr(m, "expression_points", False) for o in shapes.values() for m in o.get_family()), \
        f"{name}: nothing was built as an expression path"
    for case in cases:
        value = case["sampled"]["value"]
        if (name, value) in APART:
            continue
        for key, o in shapes.items():
            with bound(value):
                got = RECORD.record(o, is_group, is_label, dashed)
            check(case["shapes"][key], got, f"{name} = {value:g}: {key}")


def test_an_arc_between_points_at_an_angle_of_0_is_manims_line_in_the_arcs_curves() -> None:
    """The one named difference: where Manim draws its one-curve line, the expression
    path draws the same line as its arc's eight curves (collinear, handles at thirds)."""
    (case,) = [c for c in TEMPLATES["ArcBetweenPoints angle"] if c["sampled"]["value"] == 0.0]
    objs = PROGRAMS.run(substitute(case["sampled"]["template"], V), Namespace(), Color, lambda step, v: None)
    with bound(0.0):
        points = np.asarray(objs["m"].points, dtype=float)
    manim = RECORD_POINTS(case)
    assert np.isfinite(points).all() and points.shape == (32, 3)
    np.testing.assert_allclose(points[[0, -1]], manim[[0, -1]], rtol=0, atol=1e-9)
    a, b = manim[0], manim[-1]
    line = np.array([a + (b - a) * (i + j / 3) / 8 for i in range(8) for j in range(4)])
    np.testing.assert_allclose(points, line, rtol=0, atol=1e-9)


def RECORD_POINTS(case) -> np.ndarray:  # noqa: N802 -- Manim's points of a case's `m`
    import base64

    r = case["shapes"]["m"]["list"][0]["points"]
    return np.frombuffer(base64.b64decode(r["f64le"]), "<f8").reshape(r["shape"])
