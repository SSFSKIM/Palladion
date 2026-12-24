"""The ends and corners of strokes, `cap_style` and `joint_type`: on every shape, through all that is made
of a shape, one for the whole film. Read from the package, which is what the engine draws."""

from __future__ import annotations

from collections import Counter

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core.nodes import CAPS, JOINS
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROUND = {"cap_style": "round", "joint_type": "round"}
WORD = {**{("cap", v): k for k, v in CAPS.items()}, **{("join", v): k for k, v in JOINS.items()}}


def drawn(*mobs, play=()) -> Counter:
    """(cap, joint) of each path in the package of a scene of `mobs`, and ("morph " + cap, joint) of each outline one
    draws on its way into another."""
    s = P.Scene(fps=30)
    s.add(*mobs)
    for p in play:
        s.play(p)
    nodes = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0).Composition()
    found = Counter()
    for i in range(nodes.NodesLength()):
        n = nodes.Nodes(i)
        if n.KindType() == fb.NodeKind.Path2D:
            path = fb.Path2D()
            path.Init(n.Kind().Bytes, n.Kind().Pos)
            found[WORD["cap", path.Cap()], WORD["join", path.Join()]] += 1
            for look in changes(path):
                found["morph " + WORD["cap", look.Cap()], WORD["join", look.Join()]] += 1
    return found


def changes(path):
    """How each outline that `path` draws while its shape changes is drawn: as said of it, else as the path."""
    if path.SourceType() == fb.PathSource.PathSwitch:
        switch = fb.PathSwitch()
        switch.Init(path.Source().Bytes, path.Source().Pos)
        for alternate in map(switch.Alternates, range(switch.AlternatesLength())):
            if alternate.SourceType() == fb.PathSource.LinearPath:
                yield alternate.Look() or path


def zigzag(**kw):
    return P.VMobject(**kw).set_points_as_corners([P.LEFT, P.UP, P.RIGHT])


SHAPES = {
    "Line": lambda k: P.Line(P.LEFT, P.RIGHT, **k), "Arc": lambda k: P.Arc(angle=1, **k), "Circle": lambda k: P.Circle(**k),
    "Polygon": lambda k: P.Polygon(P.LEFT, P.UP, P.RIGHT, **k), "Square": lambda k: P.Square(**k),
    "VMobject": lambda k: zigzag(**k), "DashedLine": lambda k: P.DashedLine(P.LEFT, P.RIGHT, **k),
    "CubicBezier": lambda k: P.CubicBezier(P.LEFT, P.UP, P.DOWN, P.RIGHT, **k), "Elbow": lambda k: P.Elbow(**k),
    "SurroundingRectangle": lambda k: P.SurroundingRectangle(P.Square(), **k),
    "Underline": lambda k: P.Underline(P.Square(), **k), "Cutout": lambda k: P.Cutout(P.Square(3), P.Circle(), **k),
    "FunctionGraph": lambda k: P.FunctionGraph(lambda x: x * x, **k),
    "sampled": lambda k: P.ParametricFunction(lambda t: (t, t * t, 0), samples=9, **k),
    "ImplicitFunction": lambda k: P.ImplicitFunction(lambda x, y: x * x + y * y - 4, **k),
    "live line": lambda k: P.Line(P.ORIGIN, (P.ValueTracker(1).value, 0, 0), **k),
    "live plot": lambda k: P.FunctionGraph(lambda x, a=P.ValueTracker(1): a.value * x, **k),
}


@pytest.mark.parametrize("name", SHAPES)
def test_every_stroke_takes_its_ends_and_corners(name):
    assert drawn(SHAPES[name]({})) == {("butt", "miter"): 1}
    assert drawn(SHAPES[name](ROUND)) == {("round", "round"): 1}


def test_manims_enums_and_the_plain_words_say_the_same():
    a = P.Line(cap_style=P.CapStyleType.SQUARE, joint_type=P.LineJointType.BEVEL)
    b = P.Line().set_cap_style("square").set_joint_type("bevel")
    c = P.Line()
    c.cap_style, c.joint_type = "square", P.LineJointType.BEVEL  # as Manim's own examples set a joint
    d = P.Line().set(cap_style="square", joint_type="bevel")
    assert drawn(a, b, c, d) == {("square", "bevel"): 4}
    assert (a.cap_style, a.joint_type) == (P.CapStyleType.SQUARE, P.LineJointType.BEVEL)
    assert P.Line(cap_style=P.CapStyleType.AUTO).cap_style is P.CapStyleType.BUTT
    with pytest.raises(ValueError, match="cap_style is one of 'butt', 'round', 'square'"):
        P.Line(cap_style="rounded")
    with pytest.raises(ValueError, match="joint_type is one of 'miter', 'round', 'bevel'"):
        P.Line().set_joint_type(3)


def test_a_group_passes_them_to_its_members():
    limbs = P.VGroup(zigzag(), P.VGroup(P.Line(), P.Arrow()))
    limbs.set_cap_style("round").set_joint_type("bevel")
    assert drawn(limbs) == {("round", "bevel"): 4}  # the arrow's tip with its shaft
    assert limbs.cap_style is P.CapStyleType.ROUND
    group = P.VGroup(P.Line())
    group.cap_style = "square"
    assert drawn(group) == {("square", "miter"): 1}


def test_they_go_with_the_outline_to_what_is_made_of_it():
    limb = zigzag(**ROUND)
    assert drawn(limb.copy()) == {("round", "round"): 1}
    assert drawn(P.DashedVMobject(limb)) == {("round", "round"): 1}
    assert drawn(P.CurvesAsSubmobjects(limb)) == {("round", "round"): 2}
    assert drawn(zigzag().match_style(limb)) == {("round", "round"): 1}
    assert drawn(P.DashedVMobject(limb, cap_style="butt")) == {("butt", "round"): 1}
    plot = P.FunctionGraph(lambda x: x, x_range=(0, 1), **ROUND)
    assert drawn(P.DashedVMobject(plot)) == {("round", "round"): 1}
    k = P.ValueTracker(1)
    assert drawn(P.DashedVMobject(P.FunctionGraph(lambda x: k.value * x, **ROUND))) == {("round", "round"): 1}


def test_an_arrows_shaft_and_an_axis_take_them():
    assert drawn(P.Arrow(P.LEFT, P.RIGHT, cap_style="round").scale(.5)) == {("round", "miter"): 1, ("butt", "miter"): 1}
    line = P.NumberLine(x_range=(0, 3), cap_style="round")
    assert drawn(line) == {("round", "miter"): 5}  # the line and its ticks
    plane = P.NumberPlane(x_range=(-1, 1), y_range=(-1, 1), background_line_style={"cap_style": "round"})
    assert ("round", "miter") in drawn(plane)
    assert all(lat.node.cap == CAPS["round"] for part, lat in plane._lattices.items() if part == "grid")


def test_a_change_of_shape_wears_the_ends_of_what_it_ends_as():
    a, b = P.Line(stroke_width=30), P.Line(P.DOWN, P.UP, stroke_width=30, **ROUND)
    got = drawn(a, play=[P.Transform(a, b)])
    assert got["morph round", "round"] == 1 and not got["morph butt", "miter"]
    a, b = P.Line(stroke_width=30, **ROUND), P.Line(P.DOWN, P.UP, stroke_width=30)
    assert drawn(a, play=[P.ReplacementTransform(a, b)])["morph butt", "miter"] == 1
    # a filled shape has no stroke to give: the limb keeps its ends as it goes
    a = P.Line(stroke_width=30, **ROUND)
    assert drawn(a, play=[P.ReplacementTransform(a, P.Dot())])["morph round", "round"] == 1


def test_a_trail_is_drawn_with_the_ends_it_is_given():
    def trail(pieces=False, **kw):
        x = P.ValueTracker(0)
        dot = P.Dot() if pieces else P.Dot((x.value, 0, 0))
        line = P.TracedPath(dot, stroke_width=20, **kw)
        # along the circle from a point the dot is not at: the line goes on through a cut
        play = [P.MoveAlongPath(dot, P.Circle())] if pieces else [x.animate.set_value(2)]
        return line, drawn(line, dot, play=[P.Wait(.5), *play])

    plain, got = trail()
    assert got["butt", "round"] == 1  # as before
    assert (plain.cap_style, plain.joint_type) == (P.CapStyleType.BUTT, P.LineJointType.ROUND)
    line, got = trail(cap_style="round", joint_type="bevel")
    assert got["round", "bevel"] == 2 and line.joint_type is P.LineJointType.BEVEL
    _, got = trail(pieces=True)
    assert got["round", "round"] == 2  # round where they meet, where nothing else was asked
    for cap in ("butt", "square"):
        line, got = trail(pieces=True, cap_style=cap)
        assert got[cap, "round"] == 2 and not got["round", "round"], cap


def test_dashes_with_round_ends_are_drawn_on_one_after_another():
    ring = P.DashedVMobject(P.Circle(), num_dashes=8, cap_style="round")
    assert drawn(play=[P.Create(ring)]) == {("round", "miter"): 1}


def test_they_hold_for_the_whole_film():
    limb = P.Line(stroke_width=30)
    with pytest.raises(NotImplementedError, match=r"holds for the whole film. Give cap_style= where the object is made"):
        limb.animate.set_cap_style("round")
    with pytest.raises(TypeError, match="which is a read of the engine's state"):
        limb.live.set_joint_type("round")
    s = P.Scene(fps=30)
    s.play(P.FadeIn(limb))
    with pytest.raises(NotImplementedError, match=r"^set_cap_style\(\.\.\.\) gives <Line> another cap_style after a play: .*: give cap_style= where"):
        limb.set_cap_style("round")
    with pytest.raises(NotImplementedError, match=r"another joint_type after a play: .*: give joint_type= where"):
        limb.joint_type = "round"
    with pytest.raises(NotImplementedError, match=r"^match_style\(\.\.\.\) gives <Line> another cap_style after a play: .* give cap_style= where"):
        limb.match_style(P.Line(cap_style="round"))
    s, other = P.Scene(fps=30), P.Line()
    s.add(other.add_updater(lambda m: m.set_cap_style("round")))
    s.play(P.Wait(1))
    with pytest.raises(Exception, match="the updater at .* calls set_cap_style .* holds for the whole film"):
        s.to_wire()


def test_what_has_no_such_stroke_says_so_and_is_passed_by_in_a_group():
    hill = P.ParametricSurface(lambda u, v: (u, v, u * v))
    with pytest.raises(NotImplementedError, match="drawn without a stroke. Set cap_style on the lines"):
        hill.set_cap_style("round")
    word = P.Text("limb")
    with pytest.raises(NotImplementedError, match="so it has no ends"):
        word.set_cap_style("round")
    with pytest.raises(NotImplementedError, match="mitred corners"):
        word.set_joint_type("round")
    line = P.Line()
    P.Group(hill, word, line).set_cap_style("round").set_joint_type("round")
    assert (line.cap_style, line.joint_type) == (P.CapStyleType.ROUND, P.LineJointType.ROUND)
    word.set_stroke(width=3)  # now its corners are drawn, and would come out mitred
    with pytest.raises(NotImplementedError, match="mitred corners"):
        P.VGroup(word, line).set_joint_type("round")


def test_the_corner_of_a_shape_with_live_corners():
    v = P.ValueTracker(1)
    shape = P.Polygon(P.LEFT, np.array([0, 1, 0]) * v.value, P.RIGHT, joint_type="round")
    assert drawn(shape, play=[v.animate.set_value(2)]) == {("butt", "round"): 1}
