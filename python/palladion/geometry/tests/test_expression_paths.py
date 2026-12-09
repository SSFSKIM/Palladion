"""Shapes built from expressions beyond the sampled goldens (C3 V4, AD4 items 4 and 5):
read at a value, an expression path is the shape built from that value as a number
(Manim's arithmetic, which the constant goldens check), its subpaths close as that
shape's do, and what has no expression form is refused, naming why."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.geometry as G
from palladion.geometry.tests.test_expression_goldens import V, bound
from palladion.ir.schema_fb import PathVerb
from palladion.mobject import VMobject

BUILDS = {
    "Angle of a line that varies": lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 0, 0], [v, 1.5, 0])),
    "Angle the other way, with a dot": lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 0, 0], [v, 1.5, 0]),
                                                         other_angle=True, dot=True),
    "Angle of short lines": lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 0, 0], [v * 0.3, 0.2, 0])),
    "RightAngle of a line that varies": lambda v: G.RightAngle(G.Line([0, 0, 0], [v, 0, 0]),
                                                               G.Line([0, 0, 0], [0, 2, 0])),
    "TangentialArc": lambda v: G.TangentialArc(G.Line([0, 0, 0], [v, 0, 0]), G.Line([0, 0, 0], [0.5, 2, 0]), 0.5),
    "TangentialArc other corner": lambda v: G.TangentialArc(G.Line([0, 0, 0], [v, 0, 0]),
                                                            G.Line([0, 0, 0], [0.5, 2, 0]), 0.5, corner=(-1, 1)),
    "Polygon rounded": lambda v: G.Polygon([0, 0, 0], [v, 0, 0], [1, 1.5, 0]).round_corners(0.2),
    "Line pulled in": lambda v: G.Line([0, 0, 0], [v, 1, 0], buff=0.5),
    "Line too short to pull in": lambda v: G.Line([0, 0, 0], [v * 0.1, 0.05, 0], buff=0.5),
    "Line curved": lambda v: G.Line([0, 0, 0], [v, 1, 0], path_arc=1.0),
    "Arrow with a stealth tip": lambda v: G.Arrow([0, 0, 0], [v, 1, 0], tip_shape=G.StealthTip),
    "Arrow with a circle tip": lambda v: G.Arrow([0, 0, 0], [v, 1, 0], tip_shape=G.ArrowCircleFilledTip),
    "Arrow with a square tip": lambda v: G.Arrow([0, 0, 0], [v, 1, 0], tip_shape=G.ArrowSquareFilledTip),
    "Arc with a start tip": lambda v: G.Arc(angle=v).add_tip(at_start=True),
    "Brace above a target that varies": lambda v: G.Brace(G.Square(side_length=v), direction=[0, 1, 0]),
    "Brace left of a target moved": lambda v: G.Brace(G.Rectangle(width=v, height=1).shift([0.3, v, 0]),
                                                      direction=[-1, 0, 0]),
    "BraceBetweenPoints": lambda v: G.BraceBetweenPoints([0.5, 0.2, 0], [v, 1, 0]),
    "BraceBetweenPoints pointing back": lambda v: G.BraceBetweenPoints([0.5, 0.2, 0], [-v, -1, 0]),
    "BraceBetweenPoints given a direction": lambda v: G.BraceBetweenPoints([0, 0, 0], [v, 1, 0], direction=[0, -1, 0]),
    "SurroundingRectangle of two": lambda v: G.SurroundingRectangle(G.Square(1.0), G.Circle(radius=v)),
    "Annulus": lambda v: G.Annulus(inner_radius=v * 0.5),
    "DashedVMobject of a circle": lambda v: G.DashedVMobject(G.Circle(radius=v)),
}


def _paths(m) -> list:
    return [p for p in m.get_family() if isinstance(p, VMobject)]


def _closes(p) -> int:
    return [int(v) for v in p.node.verbs].count(PathVerb.Close)


@pytest.mark.parametrize("name", sorted(BUILDS))
def test_an_expression_path_read_at_a_value_is_the_shape_built_from_it(name) -> None:
    built = BUILDS[name](V)
    assert any(p.expression_points for p in _paths(built))
    for value in (1.3, 2.7):
        expected = _paths(BUILDS[name](value))
        with bound(value):
            got = [(np.asarray(p.points, dtype=float), [len(s) for s in p.get_subpaths()], _closes(p))
                   for p in _paths(built)]
        assert len(got) == len(expected)
        for (points, subpaths, closes), e in zip(got, expected, strict=True):
            np.testing.assert_allclose(points, e.points, rtol=0, atol=1e-9, err_msg=f"{name} = {value}")
            assert (subpaths, closes) == ([len(s) for s in e.get_subpaths()], _closes(e))


@pytest.mark.parametrize("build", [
    lambda: G.Annulus(outer_radius=V), lambda: G.DashedVMobject(G.Circle(radius=V)), lambda: G.Square(side_length=V),
    lambda: G.Brace(G.Square(side_length=V)), lambda: G.SurroundingRectangle(G.Square(1.0).live),
], ids=["Annulus", "DashedVMobject", "Square", "Brace", "SurroundingRectangle of a live view"])
def test_each_closed_subpath_of_an_expression_path_closes(build) -> None:
    m = build()
    assert m.expression_points
    assert _closes(m) == len(m.get_subpaths())


@pytest.mark.parametrize("build, says", [
    (lambda: G.Brace(G.Square(side_length=V), direction=[1, 1, 0]), "quarter turns only"),
    (lambda: G.Line(G.Square(side_length=V), [3, 0, 0]), "met at its boundary"),
    (lambda: G.Cutout(G.Square(side_length=V), G.Circle(radius=0.5)), "which way each shape turns"),
], ids=["Brace off an axis", "Line met at a boundary", "Cutout"])
def test_what_has_no_expression_form_is_refused_naming_why(build, says) -> None:
    with pytest.raises(TypeError, match=says):
        build()
