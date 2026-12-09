"""`membership.read_in(owner)`: the kernel's reads of a member, in the coordinates the
owner gives its members (what a collection under an owner does Manim's arithmetic in)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.geometry import Square
from palladion.mobject import InWorld, RecordedBoxes, VGroup, using_measure_provider
from palladion.text import Text
from palladion.mobject.membership import points_in, read_in
from palladion.theme import ORIGIN, PI, RIGHT, UP


def test_reads_inside_are_in_the_owners_member_coordinates() -> None:
    sq = Square().shift(RIGHT)
    w = InWorld(VGroup(sq)).rotate(PI / 3, about_point=ORIGIN).scale(2, about_point=ORIGIN).shift(UP)
    on_screen = sq.get_center()
    with read_in(w):
        assert np.allclose(sq.get_center(), RIGHT) and sq.width == pytest.approx(2.0)
    assert np.allclose(sq.get_center(), on_screen)  # outside, the scene's again
    corners = points_in(w, sq, boundary=True)
    assert np.allclose(corners.min(axis=0)[:2], [0.0, -1.0]) and np.allclose(corners.max(axis=0)[:2], [2.0, 1.0])
    assert len(points_in(w, sq)) == len(sq.get_all_points())


def test_an_upright_typeset_under_a_turned_owner_is_read_in_its_frame() -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        upright = Text("x")
        size = (upright.width, upright.height)
        t = Text("x")
        w = InWorld(t).rotate(PI / 4, about_point=ORIGIN)
        with pytest.raises(NotImplementedError, match="not by a quarter turn"):
            t.width  # on screen it is turned: refused
        with read_in(w):
            assert (t.width, t.height) == pytest.approx(size)
        turned = Text("x").rotate(PI / 4)
        w2 = InWorld(turned)
        with read_in(w2), pytest.raises(NotImplementedError, match="not by a quarter turn"):
            turned.width  # turned in the owner's frame itself: still refused


def test_a_read_of_a_mobject_not_under_the_owner_is_refused() -> None:
    w = InWorld(Square())
    other = Square()
    InWorld(other)
    with read_in(w), pytest.raises(ValueError, match="not under"):
        other.get_center()
    with pytest.raises(ValueError, match="not under"):
        points_in(w, Square())
