"""Typeset handles (C3 AD2, AD4; Z4): the em of `MathTex` and `Text` equals Manim's
(golden `tests/parity/goldens/typeset_em.json`), the ink box comes from a measure
provider asked at first need, and base edits compose onto the node's transform."""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
import pytest

from palladion.core import Text as CoreText
from palladion.core import TextStyle
from palladion.layout import Flex
from palladion.mobject import RecordedBoxes, Typeset, VGroup, VMobject, set_measure_provider, using_measure_provider
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme import DOWN, LEFT, ORIGIN, PI, RIGHT, UP
from palladion.timeline import Scene

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                     / "typeset_em.json").read_text())

# A box per source, in em: x0, y0, x1, y1 (composed for these tests).
BOXES = RecordedBoxes({"a+b": (0.0, -0.25, 2.0, 0.75), "label": (0.0, -0.2, 3.0, 0.7)})


class Whole(Typeset):
    """A typeset whose ink is one node (the kernel's own rule; `Text` and the equations
    declare their glyphs as members, V6)."""

    _KIND = "text"

    def __init__(self, text: str):
        super().__init__(CoreText(text, style=TextStyle(font_size=48 / 72), type_name="Text"))


@pytest.fixture
def boxes():
    with using_measure_provider(BOXES) as p:
        yield p


@pytest.mark.parametrize("case", [c for c in GOLDEN["cases"] if c["class"] == "MathTex"],
                         ids=lambda c: f"MathTex-{c['font_size']}")
def test_mathtex_em_equals_manims(case) -> None:
    # dvisvgm prints the rule's size to a few decimals: Manim's em carries ~1.5e-6 of it.
    em = MathTex("x", font_size=case["font_size"]).node.style.font_size
    assert em == pytest.approx(case["em"], rel=2e-6)


@pytest.mark.parametrize("case", [c for c in GOLDEN["cases"] if c["class"] == "Text"],
                         ids=lambda c: f"Text-{c['font_size']}")
def test_text_em_equals_manims(case) -> None:
    em = Text("x", font_size=case["font_size"]).node.style.font_size
    assert em * case["advance_em"] == pytest.approx(case["advance"], rel=1e-7)


def test_asking_without_a_provider_names_what_to_set() -> None:
    previous = set_measure_provider(None)
    try:
        eq = MathTex("a+b")
        with pytest.raises(RuntimeError, match="set_measure_provider"):
            eq.get_center()
        eq.set_color("#FC6255")  # style needs no measurement
    finally:
        set_measure_provider(previous)


def test_an_equation_is_centred_on_its_ink_box_at_first_need(boxes) -> None:
    eq = MathTex("a+b", font_size=48)
    em = eq.node.style.font_size
    assert eq.node.translation == (0.0, 0.0, 0.0)  # nothing asked yet
    assert np.allclose(eq.get_center(), ORIGIN)
    assert np.allclose(eq.node.translation, (-1.0 * em, -0.25 * em, 0.0))
    assert eq.width == pytest.approx(2 * em) and eq.height == pytest.approx(em)


def test_the_hand_over_centres_what_was_never_read(boxes) -> None:
    s = Scene()
    eq = MathTex("a+b")
    s.add(VGroup(eq))
    s.to_wire()
    em = eq.node.style.font_size
    assert np.allclose(eq.node.translation, (-1.0 * em, -0.25 * em, 0.0))


def test_placement_composes_onto_the_node(boxes) -> None:
    eq, label = MathTex("a+b"), Text("label")
    dot = VMobject().set_points_as_corners([ORIGIN, RIGHT * 0.1, UP * 0.1, ORIGIN]).move_to((3, 1, 0))
    label.next_to(dot, DOWN, buff=0.2)
    assert label.get_top()[1] == pytest.approx(dot.get_bottom()[1] - 0.2)
    eq.scale(2).rotate(PI / 2).move_to((1, 2, 0))
    em = eq.node.style.font_size
    assert np.allclose(eq.get_center(), (1, 2, 0))
    assert eq.width == pytest.approx(2 * em) and eq.height == pytest.approx(4 * em)  # turned a quarter
    assert eq.node.angle == pytest.approx(PI / 2) and np.allclose(eq.node.scale, (2, 2, 2))
    VGroup(eq, label).arrange(DOWN, aligned_edge=LEFT)
    assert eq.get_left()[0] == pytest.approx(label.get_left()[0])


def test_a_stretch_of_a_turned_equation_is_refused(boxes) -> None:
    eq = MathTex("a+b").rotate(0.3)
    with pytest.raises(TypeError, match="shear"):
        eq.stretch(2, 0, about_point=ORIGIN)  # about a point given: a turned box's centre is not read


def test_an_item_of_a_container_is_placed_by_the_layout(boxes) -> None:
    eq = MathTex("a+b")
    Flex(eq, gap=0.1)
    eq.shift(RIGHT)  # an authored offset from its slot
    assert eq.node.translation == (1.0, 0.0, 0.0)
    with pytest.raises(TypeError, match="layout container"):
        eq.get_center()
    eq._hand_over()
    assert eq.node.translation == (1.0, 0.0, 0.0)


def test_a_copy_keeps_its_measurement_and_placement(boxes) -> None:
    eq = MathTex("a+b").shift(UP)
    c = eq.copy().shift(RIGHT)
    assert np.allclose(c.get_center() - eq.get_center(), RIGHT)
    assert c.node is not eq.node and c.node.key is None and math.isclose(c.width, eq.width)


def test_font_size_reads_the_scale_and_setting_it_scales(boxes) -> None:
    eq = MathTex("a+b", font_size=48)
    w = eq.width
    eq.scale(1.5)
    assert eq.font_size == pytest.approx(72)
    eq.font_size = 24
    assert eq.width == pytest.approx(w / 2) and np.allclose(eq.get_center(), ORIGIN)


def test_a_refused_edit_changes_nothing(boxes) -> None:
    eq = MathTex("a+b").rotate(0.3)
    before = (eq.node.translation, eq.node.angle, eq.node.scale)
    with pytest.raises(TypeError, match="shear"):
        eq.stretch(2, 0, about_point=ORIGIN)
    assert (eq.node.translation, eq.node.angle, eq.node.scale) == before


def test_a_failed_measurement_is_asked_again_and_then_centres() -> None:
    previous = set_measure_provider(None)
    try:
        s = Scene()
        eq = MathTex("a+b")
        s.add(eq)
        with pytest.raises(RuntimeError, match="set_measure_provider"):
            s.to_wire()
        assert eq.node.translation == (0.0, 0.0, 0.0)  # nothing changed
        set_measure_provider(BOXES)
        s.to_wire()
        em = eq.node.style.font_size
        assert np.allclose(eq.node.translation, (-1.0 * em, -0.25 * em, 0.0))
    finally:
        set_measure_provider(previous)


def test_a_container_item_taken_out_is_centred_beneath_its_edits(boxes) -> None:
    eq = MathTex("a+b")
    row = Flex(eq)
    eq.shift(RIGHT)  # an offset from its slot, while the layout places it: not centred
    with pytest.raises(TypeError, match="finished container"):
        eq.scale(2, about_point=ORIGIN)  # a point on screen, against a slot not placed yet (V8)
    row.remove(eq)
    assert np.allclose(eq.get_center(), RIGHT)  # as if centred when made, as Manim does
    eq.scale(2, about_point=RIGHT)
    assert eq.width == pytest.approx(4 * eq.node.style.font_size) and np.allclose(eq.get_center(), RIGHT)


def test_a_provider_answers_one_method_per_question() -> None:
    class Unit:
        def ink_box(self, request):
            return (0.0, 0.0, 1.0, 1.0)

    with using_measure_provider(Unit()):
        assert MathTex("x").height == pytest.approx(MathTex("x").node.style.font_size)
    with pytest.raises(TypeError, match="ink_box"):
        set_measure_provider(object())


def test_the_nodes_transform_is_the_state_an_edit_starts_from(boxes) -> None:
    eq = MathTex("a+b")
    eq.shift(RIGHT)
    t = eq.node.translation
    eq.node.translation = (4.0, t[1], 0.0)  # written on the node directly
    eq.shift(UP)
    assert np.allclose(eq.node.translation, (4.0, t[1] + 1, 0.0))
    eq.node.scale = (2.0, 2.0, 2.0)
    eq.scale(3, about_point=eq.get_center())
    assert np.allclose(eq.node.scale, (6, 6, 6))
    assert eq.font_size == pytest.approx(48 * 6)


def test_an_edit_of_control_points_that_would_reach_glyphs_is_refused_before_anything_changes(boxes) -> None:
    """`make_smooth` and `apply_function` reach them as a warp at the scene's start
    (`test_base_warp.py`); the other edits of control points are refused."""
    path = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP])
    before = path.points.copy()
    eq = MathTex("a+b")
    for edit in (lambda: eq.make_jagged(), lambda: VGroup(path, eq).make_jagged(),
                 lambda: VGroup(path, eq).scale_handle_to_anchor_distances(2)):
        with pytest.raises(NotImplementedError, match="not available yet"):
            edit()
    assert np.array_equal(path.points, before)
    VGroup(path, eq).scale(2, scale_stroke=True)  # what a VMobject does to its family reaches both
    assert path.get_stroke_width() == 8 and eq.get_stroke_width() == 8


@pytest.mark.parametrize("group", ["VGroup", "Group"])
def test_every_family_edit_of_control_points_is_preflighted(boxes, group) -> None:
    from palladion.mobject import Group

    path = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP])
    before = path.points.copy()
    g = (VGroup if group == "VGroup" else Group)(path, MathTex("x"))
    edits = [lambda: g.reverse_points(), lambda: g.repeat(2)]
    if group == "VGroup":
        edits += [lambda: g.make_jagged(), lambda: g.scale_handle_to_anchor_distances(0.5)]
    for edit in edits:
        with pytest.raises(NotImplementedError, match="not available yet"):
            edit()
    assert np.array_equal(path.points, before)


def _handed_over_translation(read: bool) -> tuple:
    s = Scene()
    t = Text("x")
    if read:
        t.width  # a size read: Manim centres at construction, so it moves nothing
    s.add(Flex(t))
    s._hand_over()
    return t.node.translation


def test_a_size_read_does_not_move_a_later_layout_item() -> None:
    with using_measure_provider(RecordedBoxes(default=(0, -0.25, 2, 0.75))):
        assert _handed_over_translation(read=True) == _handed_over_translation(read=False) == (0.0, 0.0, 0.0)
        t = Text("x").shift(UP)  # an edit outside centres it beneath the shift
        Flex(t)
        t._hand_over()
        assert np.allclose(t.node.translation, UP)  # the slot offset is the authored shift alone


def test_a_turned_box_is_not_read_as_its_corners(boxes) -> None:
    # Manim reduces the glyphs' outlines: after an eighth of a turn the box's corners
    # stick out past them (Text('O'): 0.459 wide in Manim, the corners 0.634).
    eq = MathTex("a+b")
    w = eq.width
    eq.rotate(PI / 4)  # about its centre, read while upright: allowed
    for read in (lambda: eq.width, lambda: eq.get_center(), lambda: VGroup(eq).get_top(),
                 lambda: Text("label").next_to(eq, DOWN)):
        with pytest.raises(NotImplementedError, match="turned, not by a quarter turn"):
            read()
    eq.rotate(PI / 4, about_point=ORIGIN)  # a quarter turn in all: the box's extremes are the glyphs' again
    assert eq.height == pytest.approx(w)


def test_font_size_is_read_off_the_height_as_manims() -> None:
    # Manim: Text('iiiiiiii', font_size=48).rotate(PI/2).font_size == 153.63, its height
    # now (the old width) over its height when made.
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.1, 3.2, 0.9))):
        t = Text("iiiiiiii", font_size=48)
        t.rotate(PI / 2)
        assert t.font_size == pytest.approx(48 * 3.2)
        t.font_size = 48  # the setter scales by what the getter reads, as Manim's
        assert t.height == pytest.approx(t.node.style.font_size)


def test_a_gradient_across_glyphs_is_refused_before_any_paint_changes(boxes) -> None:
    # Manim: Text('ABC').set_color_by_gradient(RED, BLUE) gives #FC6255, #AA9399, #58C4DD,
    # one per glyph; here the text is one node.
    path = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    t = Whole("ABC")
    for target in (t, VGroup(path, t)):
        with pytest.raises(NotImplementedError, match="glyph"):
            target.set_color_by_gradient("#FC6255", "#58C4DD")
    assert path.get_color().hex == "#FFFFFF" and t.get_color().hex == "#FFFFFF"
    t.set_color_by_gradient("#FC6255")  # one colour is no gradient
    assert t.get_color().hex == "#FC6255"


def test_a_gradient_through_a_group_reaches_an_equations_glyphs() -> None:
    """Manim: VGroup(Square(), MathTex("abc")).set_color_by_gradient(RED, BLUE) grades the
    square and the three glyphs, RED first and BLUE last. An equation whose glyphs are its
    members declares them when the walk asks, as it does for the gradient on it alone."""
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.theme import BLUE, RED, Color

    with using_measure_provider(FakeStructures()):
        square = VMobject().set_points_as_corners([LEFT, UP, RIGHT, DOWN, LEFT])
        eq = MathTex("abc")
        group = VGroup(square, eq)
        group.set_color_by_gradient(RED, BLUE)
        glyphs = eq.declare_glyphs()
        assert len(glyphs) == 3 and group.family_members_with_points() == [square, *glyphs]
        alone = MathTex("abc").set_color_by_gradient(RED, BLUE).declare_glyphs()
        assert square.get_color() == Color(RED) and glyphs[-1].get_fill_color() == Color(BLUE)
        # Four stops through the group, three on the equation alone: its first glyph is graded on.
        assert alone[0].get_fill_color() == Color(RED) and glyphs[0].get_fill_color() != Color(RED)
        # Every equation the walk meets declares, not only the first.
        a, b = MathTex("ab"), MathTex("cd")
        VGroup(a, b).set_color_by_gradient(RED, BLUE)
        assert a.declare_glyphs()[0].get_fill_color() == Color(RED)
        assert b.declare_glyphs()[-1].get_fill_color() == Color(BLUE)


@pytest.mark.parametrize("assign", ["translation", "scale", "angle"])
def test_a_size_read_does_not_move_a_layout_item_after_a_direct_node_edit(assign) -> None:
    # The centring a read gave is the vector the translation holds: an assignment to the
    # translation replaces it, and a scale or turn assigned leaves it there to take off.
    def handed_over(read: bool) -> tuple:
        t = Text("x")
        if read:
            t.width
        if assign == "translation":
            t.node.translation = (3.0, 0.0, 0.0)
        elif assign == "scale":
            t.node.scale = (2.0, 2.0, 2.0)
        else:
            t.node.angle = PI / 3
        s = Scene()
        s.add(Flex(t))
        s._hand_over()
        return t.node.translation

    with using_measure_provider(RecordedBoxes(default=(0, -0.25, 2, 0.75))):
        assert np.allclose(handed_over(read=True), handed_over(read=False))


def test_a_layout_item_never_centred_is_handed_over_without_reading_its_frame() -> None:
    from palladion import expr as X

    t = Text("ab")
    t.node.angle = X.time()
    s = Scene()
    s.add(Flex(t))
    assert s.to_wire()[:4] == b"PLDN"  # no provider asked, no frame read


def test_an_upright_labels_font_size_needs_no_provider() -> None:
    # Its height over its height when made is the scale along y: the ink height cancels.
    from palladion.mobject import InWorld

    previous = set_measure_provider(None)
    try:
        t = Text("x", font_size=48)
        assert t.font_size == 48
        t.node.scale = (1.0, 1.5, 1.0)
        assert t.font_size == pytest.approx(72)
        InWorld(t).scale(2, about_point=ORIGIN)  # an owner's scale is on screen too
        assert t.font_size == pytest.approx(144)
        t.node.angle = PI / 2  # a quarter turn: the height is the box's width, which needs the box
        with pytest.raises(RuntimeError, match="set_measure_provider"):
            t.font_size
    finally:
        set_measure_provider(previous)


def test_font_size_with_members_is_the_familys_height_over_the_ink_height() -> None:
    # Manim CE 0.20.1: Text('A') is 0.4488281 high at 48; with a unit square added (Manim's
    # family) its font_size reads 106.94517566970516, and setting 48 scales the family back.
    from palladion.geometry import Square

    em = Text("A").node.style.font_size
    with using_measure_provider(RecordedBoxes(default=(0.0, 0.0, 0.3 / em, 0.4488281 / em))):
        t = Text("A")
        assert t.font_size == pytest.approx(48)
        t.add(Square(side_length=1))
        assert t.height == pytest.approx(1.0)
        assert t.font_size == pytest.approx(106.94517566970516, rel=1e-6)
        t.font_size = 48
        assert t.height == pytest.approx(0.4488281, rel=1e-6)


def test_a_background_at_the_back_of_whole_node_typeset_is_refused(boxes) -> None:
    # Manim draws it beneath the glyphs, its members; here they are one node, drawn first.
    from palladion.geometry import BackgroundRectangle, Square

    for t in (Whole("label"),):  # a typeset whose glyphs are members (V6's) takes them: next test
        with pytest.raises(NotImplementedError, match=r"VGroup\(BackgroundRectangle\(t\), t\)"):
            t.add_background_rectangle()
        with pytest.raises(NotImplementedError, match=r"VGroup\(member, t\)"):
            t.add_to_back(Square())
        assert t.submobjects == [] and not hasattr(t, "background_rectangle")
        g = VGroup(BackgroundRectangle(t), t)  # the rewrite: the rectangle drawn first
        assert g.family_nodes().index(g[0].node) < g.family_nodes().index(t.node)


def test_typeset_whose_glyphs_are_members_takes_a_background_at_the_back(boxes) -> None:
    # The refusal holds while the ink is one node; a subclass whose glyphs are members
    # (an equation that declares its glyphs, #62) says so, and Manim's add_to_back applies.
    from palladion.geometry import Square

    class Declared(Whole):
        def _glyphs_are_members(self) -> bool:
            return True

    t = Declared("label")
    sq = Square()
    assert t.add_to_back(sq) is t and t.submobjects[0] is sq
    assert Declared("label").add_background_rectangle().background_rectangle is not None


def test_the_centring_mark_is_read_and_waived_through_methods(boxes) -> None:
    t = Text("x")
    assert t._centring_pending()
    t._waive_centring()  # Manim's should_center=False: never centred on its ink
    assert not t._centring_pending()


def test_a_waived_centring_survives_a_layout() -> None:
    from palladion.layout import Flex
    from palladion.theme import RIGHT

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 3.0, 0.75))):
        t = Text("x")
        t._waive_centring()
        f = Flex(t)
        t.shift(RIGHT)
        f.remove(t)
        before = tuple(t.node.translation)
        t.get_center()
        assert tuple(t.node.translation) == before and not t._centring_pending()


def test_an_authored_translation_equal_to_the_centring_is_kept_in_a_layout() -> None:
    # The centring is taken off only while the translation is the one the handle wrote:
    # an author's write of the same numbers is an offset of its own.
    def handed_over(read: bool) -> tuple:
        t = Text("x")
        if read:
            t.width  # centres it by (-1, 0, 0) with this box
        t.node.translation = (-1.0, 0.0, 0.0)
        s = Scene()
        s.add(Flex(t))
        s._hand_over()
        return t.node.translation

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.75, 3.0, 0.75))):
        assert handed_over(read=True) == handed_over(read=False) == (-1.0, 0.0, 0.0)


def test_a_layout_item_whose_translation_is_tweened_after_a_size_read_is_handed_over() -> None:
    # The clip starts from the base: the centring is taken off the base, as without the read.
    from palladion.mobject.frame import authored

    def base(read: bool) -> tuple:
        s = Scene()
        t = Text("x")
        if read:
            t.width
        t.node.tween("translation", to=(1.0, 2.0, 0.0), during=s.core.beat(1))
        s.add(Flex(t))
        assert s.to_wire()[:4] == b"PLDN"
        return tuple(authored(t.node, "translation"))

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.75, 3.0, 0.75))):
        assert base(read=True) == base(read=False) == (0.0, 0.0, 0.0)


def test_a_half_turned_labels_font_size_needs_no_provider() -> None:
    # A half turn keeps the height: sin(pi) is not exactly 0, and is read as 0 at the
    # scale of the transform, as the turned-box check reads it.
    previous = set_measure_provider(None)
    try:
        t = Text("A", font_size=48)
        t.node.angle = PI
        assert t.font_size == pytest.approx(48)
    finally:
        set_measure_provider(previous)


def test_adding_no_member_at_the_back_of_typeset_is_manims_no_op() -> None:
    t = Whole("A")
    assert t.add_to_back() is t and t.submobjects == []


@pytest.mark.parametrize("view", ["animate", "live"])
def test_a_background_rectangle_through_a_view_is_refused_before_it_reads_the_node(boxes, view) -> None:
    from palladion.geometry import Square

    for t in (MathTex("a+b"), Text("label"), Square()):
        node_before = t.node.translation, t.__dict__.get("_correction", "unset")
        with pytest.raises(TypeError, match=rf"\.{view}\.add_background_rectangle.*(before the first play|between two plays)"):
            getattr(t, view).add_background_rectangle()
        # the view centred nothing on the real node, and recorded nothing on the handle
        assert (t.node.translation, t.__dict__.get("_correction", "unset")) == node_before
        assert t.get_family() == [t] and not hasattr(t, "background_rectangle")


def test_a_copy_keeps_its_centring_as_the_handles_not_as_an_authored_offset(boxes) -> None:
    eq = MathTex("a+b")
    eq.get_center()  # centred on its ink now
    cp, moved = eq.copy(), eq.copy().shift(RIGHT)
    s = Scene(fps=30)
    s.add(Flex(eq, cp, moved))  # a layout places each by its ink: the centring comes off, an authored offset stays
    s.to_wire()
    assert eq.node.translation == cp.node.translation == (0.0, 0.0, 0.0)
    assert np.allclose(moved.node.translation, RIGHT)
    eq2 = MathTex("a+b")
    eq2.get_center()
    eq2.node.translation = tuple(eq2.node.translation)  # assigned: the author's now, whatever its numbers
    cp2 = eq2.copy()
    s2 = Scene(fps=30)
    s2.add(Flex(eq2, cp2))
    s2.to_wire()
    assert np.allclose(cp2.node.translation, eq2.node.translation) and any(eq2.node.translation)


def test_a_copy_keeps_a_subclass_attribute_that_shares_the_centring_markers_name() -> None:
    from palladion.geometry import Square

    class Marked(Square):
        def __init__(self):
            super().__init__()
            self._correction = 2

    assert Marked().copy()._correction == 2
