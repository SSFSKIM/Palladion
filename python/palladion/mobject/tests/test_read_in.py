"""`membership.points_in(owner, mobject, ...)`: a member's points in the coordinates the
owner gives its members (what a collection under an owner does Manim's arithmetic in)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.geometry import Square
from palladion.layout import Flex
from palladion.mobject import InWorld, RecordedBoxes, VGroup, using_measure_provider
from palladion.mobject.membership import points_in
from palladion.text import Text
from palladion.theme import ORIGIN, PI, RIGHT, UP


def test_points_are_in_the_owners_member_coordinates() -> None:
    sq = Square().shift(RIGHT)
    w = InWorld(VGroup(sq)).rotate(PI / 3, about_point=ORIGIN).scale(2, about_point=ORIGIN).shift(UP)
    corners = points_in(w, sq, boundary=True)
    assert np.allclose(corners.min(axis=0)[:2], [0.0, -1.0]) and np.allclose(corners.max(axis=0)[:2], [2.0, 1.0])
    assert len(points_in(w, sq)) == len(sq.get_all_points()) and len(points_in(w, sq, own=True))
    assert not np.allclose(sq.get_center(), RIGHT)  # a read outside is the scene's, as before


def test_an_upright_typeset_under_a_turned_owner_is_read_in_its_frame() -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        upright = Text("x")
        box = upright.get_points_defining_boundary()
        t = Text("x")
        w = InWorld(t).rotate(PI / 4, about_point=ORIGIN)
        with pytest.raises(NotImplementedError, match="not by a quarter turn"):
            t.width  # on screen it is turned: refused
        assert np.allclose(points_in(w, t, boundary=True), box)
        turned = Text("x").rotate(PI / 4)
        w2 = InWorld(turned)
        with pytest.raises(NotImplementedError, match="not by a quarter turn"):
            points_in(w2, turned, boundary=True)  # turned in the owner's frame itself: still refused


def test_a_mobject_not_under_the_owner_is_refused_before_it_is_read() -> None:
    w = InWorld(Square())
    with pytest.raises(ValueError, match="not under"):
        points_in(w, Square())
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        t = Text("x")
        with pytest.raises(ValueError, match="not under"):
            points_in(w, t)
        assert t._centring_pending()  # not measured, not centred


def test_a_layouts_slots_are_not_a_frame() -> None:
    a, b = Square(), Square()
    row = Flex(a, b, gap=1)
    with pytest.raises(ValueError, match="layout"):
        points_in(row, a)


def test_an_owner_above_the_frame_is_not_asked() -> None:
    from palladion.mobject.tests.test_scene_coordinates import _refusing

    p = Square().shift(RIGHT)
    w = InWorld(p)
    _refusing(w)
    assert np.allclose(points_in(w, p, boundary=True).mean(axis=0)[:2], [1.0, 0.0])


def test_a_read_that_copies_its_mobject_reads_in_the_frame() -> None:
    class Inset(Square):
        def get_points_defining_boundary(self):
            return self.copy().scale(0.8).points

    p = Inset()
    w = InWorld(p).shift(3 * RIGHT)
    pts = points_in(w, p, boundary=True)
    assert np.allclose(pts.min(axis=0)[:2], [-0.8, -0.8]) and np.allclose(pts.max(axis=0)[:2], [0.8, 0.8])
