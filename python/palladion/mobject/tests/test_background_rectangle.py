"""`Mobject.add_background_rectangle` as Manim CE 0.20.1's (golden
`tests/parity/goldens/v3_background_rectangle.json`, made by
`tests/parity/generators/v3_background_rectangle.py` with V4's runner): the rectangle's
corners, paint and place as the first member, around a shape and a group."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.geometry.tests.golden import golden, run_case
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.tex import MathTex

CASES = golden("v3_background_rectangle")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_add_background_rectangle_equals_manims(case) -> None:
    run_case(case)


@pytest.mark.xfail(strict=False, reason="needs #62 (V6 equations) and V2's glyph nodes; refused until then")
def test_an_equations_background_rectangle_goes_into_the_equation() -> None:
    # Manim adds it to the equation's own members, behind its glyphs (add_to_back); with
    # V6's equations a mobject added to one is drawn in its frame, under its node, and
    # with V2's glyph nodes it can be drawn before them.
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        eq = MathTex("a+b").shift((1.0, 0.5, 0.0))
        center, width = eq.get_center(), eq.width
        assert eq.add_background_rectangle() is eq
        rect = eq.background_rectangle
        assert eq.submobjects[0] is rect and rect.node.parent is eq.node
        assert np.allclose(rect.get_center(), center) and rect.width == pytest.approx(width)


def test_a_background_rectangle_is_placed_in_its_owners_frame() -> None:
    # Made around where the mobject is on screen; as a member its points are its owner's.
    from palladion.geometry import Square
    from palladion.mobject import InWorld
    from palladion.theme import ORIGIN, RIGHT, UP

    w = InWorld(Square()).shift(2 * RIGHT)
    w.add_background_rectangle()
    assert np.allclose(w.background_rectangle.get_center(), 2 * RIGHT)
    assert np.allclose(w.background_rectangle.get_center(), w[1].get_center())

    sq = Square()
    InWorld(sq).scale(2, about_point=ORIGIN).shift(UP)
    center, width = sq.get_center(), sq.width
    sq.add_background_rectangle(buff=0.5)
    rect = sq.background_rectangle
    assert np.allclose(rect.get_center(), center) and rect.width == pytest.approx(width + 1.0)


def test_a_background_rectangle_of_a_member_moved_by_an_expression_is_placed_in_its_owners_frame() -> None:
    # Its constant corners and the varying offset each map into the owner's frame.
    from palladion import expr as X
    from palladion.geometry import Square
    from palladion.mobject import InWorld
    from palladion.theme import ORIGIN, UP

    sq = Square()
    InWorld(sq).scale(2, about_point=ORIGIN).shift(UP)
    sq.node.translation = (X.time(), 0.0, 0.0)
    sq.add_background_rectangle(buff=0.5)
    rect = sq.background_rectangle
    box = rect._pts  # its constant corners, in the owner's frame: the square's, grown by half the buff
    assert np.allclose(box.min(axis=0), (-1.25, -1.25, 0.0)) and np.allclose(box.max(axis=0), (1.25, 1.25, 0.0))
    x, y, z = rect.node.translation  # the square's offset, mapped in through the owner
    assert x.has_time and (y, z) == (0.0, 0.0)
    assert [float(c) for c in rect.get_center()[1:]] == pytest.approx([1.0, 0.0])


def test_a_background_rectangle_under_an_owner_moved_in_depth_by_an_expression_stays_on_its_plane() -> None:
    # The offset the rectangle was made at is the owner's own: taken off as the same value,
    # it leaves the rectangle at depth 0 in the owner's frame.
    from palladion import expr as X
    from palladion.geometry import Square
    from palladion.mobject import InWorld
    from palladion.timeline import Scene

    sq = Square()
    w = InWorld(sq)
    w.node.translation = (0.0, 0.0, X.time())
    sq.add_background_rectangle()
    rect = sq.background_rectangle
    assert tuple(rect.node.translation) == (0.0, 0.0, 0.0) and np.allclose(rect._pts[:, 2], 0.0)
    s = Scene()
    s.add(w)
    assert s.to_wire()[:4] == b"PLDN"


def test_a_refused_background_rectangle_is_not_left_behind() -> None:
    from palladion.layout import Flex

    f = Flex()
    with pytest.raises(TypeError, match="layout"):
        f.add_background_rectangle(buff=0.5)
    assert f.submobjects == [] and not hasattr(f, "background_rectangle")


def test_an_owner_that_keeps_its_members_placed_puts_the_rectangle_back_itself() -> None:
    # Such an owner converts what enters it (#62's hook), so the method leaves the
    # rectangle as made, in scene coordinates, for the hook; it is not mapped twice.
    from palladion.geometry import Square
    from palladion.mobject import InWorld
    from palladion.theme import RIGHT

    class Keeping(InWorld):
        KEEPS_MEMBERS_PLACED = True  # a stub with no hook: what the method does is all there is

    w = Keeping(Square()).shift(2 * RIGHT)
    w.add_background_rectangle()
    assert np.allclose(w.background_rectangle.get_center(), 4 * RIGHT)  # not put back by the method
