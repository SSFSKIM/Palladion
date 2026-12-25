"""Every geometry class builds a package `pld-ir build` accepts, and the pieces a shape
generates are keyed from its key, the same on every run (C3 V4, done-means 2 and 3)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
import palladion.geometry as G
from palladion.geometry import shapes
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.timeline import Scene

L1 = ((-2.0, -1.0, 0.0), (2.0, 1.0, 0.0))
L2 = ((-1.0, 2.0, 0.0), (1.0, -2.0, 0.0))


def one_of_each(key: str | None) -> list:
    """An instance of every class of the module (keyed `key.<class>` when `key` is given),
    with its generated pieces: tips at both ends, grid lines, an angle's dot."""

    def k(name):
        return None if key is None else f"{key}.{name}"

    target = G.Square(key=k("target"))
    out = [
        target,
        G.Arc(key=k("Arc")).add_tip().add_tip(at_start=True, tip_shape=G.ArrowCircleTip),
        G.ArcBetweenPoints((0, 0, 0), (2, 1, 0), key=k("ArcBetweenPoints")),
        G.TangentialArc(G.Line(*L1), G.Line(*L2), 0.5, key=k("TangentialArc")),
        G.CurvedArrow((0, 0, 0), (2, 1, 0), key=k("CurvedArrow")),
        G.CurvedDoubleArrow((0, 0, 0), (2, 1, 0), key=k("CurvedDoubleArrow")),
        G.Circle(key=k("Circle")), G.Dot(key=k("Dot")), G.AnnotationDot(key=k("AnnotationDot")),
        G.LabeledDot("x", key=k("LabeledDot")), G.Ellipse(key=k("Ellipse")),
        G.AnnularSector(key=k("AnnularSector")), G.Sector(key=k("Sector")), G.Annulus(key=k("Annulus")),
        G.CubicBezier((0, 0, 0), (0.4, 2.2, 0), (1.7, -1.6, 0), (2, 0.3, 0), key=k("CubicBezier")),
        G.ArcPolygon((0, 0, 0), (2, 0, 0), (1, 1.5, 0), key=k("ArcPolygon")),
        G.ArcPolygonFromArcs(G.Arc(angle=1.0, key=k("arc_a")), G.Arc(start_angle=2.0, angle=1.0, key=k("arc_b")),
                             key=k("ArcPolygonFromArcs")),
        G.Line(key=k("Line")), G.DashedLine(key=k("DashedLine")).add_tip(),
        G.DashedVMobject(G.Arrow(key=k("dashed_source")), key=k("DashedVMobject")), G.TangentLine(G.Circle(), 0.3, key=k("TangentLine")), G.Elbow(key=k("Elbow")),
        G.Arrow(key=k("Arrow")), G.Vector((1, 2), key=k("Vector")), G.DoubleArrow(key=k("DoubleArrow")),
        G.Angle(G.Line(*L1), G.Line(*L2), dot=True, key=k("Angle")),
        G.RightAngle(G.Line((-2, 0, 0), (2, 0, 0)), G.Line((0, -2, 0), (0, 2, 0)), key=k("RightAngle")),
        G.Polygram([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(2, 0, 0), (3, 0, 0), (2, 1, 0)], key=k("Polygram")),
        G.Polygon((0, 0, 0), (1.5, -0.2, 0), (2.1, 1, 0), key=k("Polygon")).round_corners(0.2),
        G.RegularPolygram(6, key=k("RegularPolygram")), G.RegularPolygon(key=k("RegularPolygon")),
        G.Star(key=k("Star")), G.Triangle(key=k("Triangle")),
        G.Rectangle(grid_xstep=1.0, grid_ystep=0.5, key=k("Rectangle")), G.Square(key=k("Square")),
        G.RoundedRectangle(key=k("RoundedRectangle")),
        G.Cutout(G.Square(side_length=4), G.Circle(radius=0.5), key=k("Cutout")),
        G.SurroundingRectangle(target, key=k("SurroundingRectangle")),
        G.BackgroundRectangle(target, key=k("BackgroundRectangle")), G.Cross(target, key=k("Cross")),
        G.Underline(target, key=k("Underline")), G.ScreenRectangle(key=k("ScreenRectangle")),
        G.FullScreenRectangle(key=k("FullScreenRectangle")),
        G.Brace(target, key=k("Brace")), G.BraceBetweenPoints((0, 0, 0), (2, 1, 0), key=k("BraceBetweenPoints")),
        G.ArcBrace(key=k("ArcBrace")),
        G.Label("x", key=k("Label")), G.LabeledLine("x", key=k("LabeledLine")),
        G.LabeledArrow("x", key=k("LabeledArrow")),
        G.LabeledPolygram([(0, 0, 0), (2, 0, 0), (0, 2, 0)], label="x", key=k("LabeledPolygram")),
        G.ConvexHull((0, 0), (2, 0), (1, 0.5), (0, 1), key=k("ConvexHull")),
        G.AnimatedBoundary(target, key=k("AnimatedBoundary")),
        G.SVGPath("M 0 0 Q 1 2 2 0 Z", key=k("SVGPath")), G.VMobjectFromSVGPath("M 0 0 H 2 V 1", key=k("VMobjectFromSVGPath")),
        G.Line(key=k("TwiceTipped")).add_tip().add_tip().add_tip(at_start=True).add_tip(at_start=True),
    ]
    for tip in (G.ArrowTriangleTip, G.ArrowTriangleFilledTip, G.ArrowCircleTip, G.ArrowCircleFilledTip,
                G.ArrowSquareTip, G.ArrowSquareFilledTip, G.StealthTip):
        out.append(tip(key=k(tip.__name__)))
    return out


ABSTRACT = {"ArrowTip", *shapes.__all__}  # the shapes made of others need the engine's own work: test_shapes.py


def test_every_class_is_importable_from_palladion_and_has_a_case_here() -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        made = {type(m).__name__ for m in one_of_each(None)}
    for name in G.__all__:
        assert getattr(palladion, name) is getattr(G, name)
    missing = set(G.__all__) - made - ABSTRACT
    assert not missing


def test_a_scene_of_every_class_builds(pld_ir_build) -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        s = Scene(fps=30)
        s.add(*one_of_each("g"))
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr


def _keys(mobjects) -> list:
    return [n.key for m in mobjects for n in m.family_nodes()]


def test_generated_pieces_are_keyed_from_the_parent_and_stable() -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        first, second = _keys(one_of_each("g")), _keys(one_of_each("g"))
        unkeyed = _keys(one_of_each(None))
    assert first == second
    assert all(k is not None and k.startswith("g.") for k in first), [k for k in first if k is None]
    assert len(set(first)) == len(first), "two pieces share a key"
    assert all(k is None for k in unkeyed)
    assert {"g.Arc.tip", "g.Arc.start_tip", "g.DoubleArrow.tip", "g.DoubleArrow.start_tip", "g.Angle.dot",
            "g.Rectangle.grid_x1", "g.Rectangle.grid_y3", "g.ArcPolygon.arc0", "g.Cross.line1", "g.Cross.line2",
            "g.LabeledDot.label", "g.Label.box", "g.LabeledArrow.tip", "g.LabeledArrow.label.label",
            "g.TwiceTipped.tip", "g.TwiceTipped.tip2", "g.TwiceTipped.start_tip",
            "g.TwiceTipped.start_tip2"} <= set(first)


def test_a_tip_given_by_the_author_keeps_its_key_and_scaling_an_arrow_keeps_its_tips() -> None:
    a = G.Arrow(key="a")
    tip = a.tip
    a.scale(0.5)
    assert a.tip is tip and tip.key == "a.tip"
    b = G.Line(key="b").add_tip(G.ArrowSquareTip(key="mine"))
    assert b.tip.key == "mine"
    np.testing.assert_allclose(b.get_end(), b.tip.get_start())


@pytest.mark.parametrize("cls", [G.Line, G.Arc])
def test_create_tip_is_unkeyed_until_added(cls) -> None:
    assert cls(key="p").create_tip().key is None
    assert cls(key="p").get_unpositioned_tip().key is None


def test_a_second_tip_at_an_end_takes_the_next_free_key() -> None:
    line = G.Line(key="l").add_tip().add_tip()
    assert [m.key for m in line.submobjects] == ["l.tip", "l.tip2"]
    assert line.tip.key == "l.tip2"
    taken = G.Line(key="m")
    taken.add(G.Dot(key="m.tip2"))
    taken.add_tip().add_tip()
    assert [m.key for m in taken.submobjects] == ["m.tip2", "m.tip", "m.tip3"]


def test_add_tip_uses_a_subclass_s_create_tip_and_keys_what_it_returns() -> None:
    made = []

    class SquareTipped(G.Line):
        def create_tip(self, tip_shape=None, tip_length=None, tip_width=None, at_start=False):
            tip = super().create_tip(G.ArrowSquareTip, tip_length, tip_width, at_start)
            made.append(tip)
            return tip

    line = SquareTipped(key="s").add_tip()
    assert made == [line.tip] and isinstance(line.tip, G.ArrowSquareTip) and line.tip.key == "s.tip"


def test_add_tip_uses_a_subclass_s_get_unpositioned_tip() -> None:
    class CircleTipped(G.Arc):
        def get_unpositioned_tip(self, tip_shape=None, tip_length=None, tip_width=None):
            return G.ArrowCircleTip(length=0.2, key="own")

    arc = CircleTipped(key="a").add_tip()
    assert isinstance(arc.tip, G.ArrowCircleTip) and arc.tip.key == "own"
