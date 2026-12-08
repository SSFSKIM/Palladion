"""A brace's typeset label and a typeset target (C3 V4): what the goldens
(`tests/parity/goldens/v4_brace.json`) do not record, since a label's box is the
typesetting's and not Manim's."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.geometry as G
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.tex import MathTex
from palladion.theme.constants import UP


def test_get_tex_is_put_at_the_tip_and_unkeyed() -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        brace = G.Brace(G.Rectangle(width=3.0, height=1.0), UP, key="b")
        tex = brace.get_tex("x^2", buff=0.4)
        by_hand = MathTex("x^2")
        brace.put_at_tip(by_hand, buff=0.4)
        assert tex.key is None
        np.testing.assert_array_equal(tex.get_center(), by_hand.get_center())
        assert tex.get_bottom()[1] == pytest.approx(brace.get_tip()[1] + 0.4)


def test_get_text_names_the_missing_tex() -> None:
    with pytest.raises(NotImplementedError, match="Tex"):
        G.Brace(G.Square()).get_text("words")


def test_a_typeset_target_is_left_where_it_was() -> None:
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        target = MathTex("a + b").shift((1.0, 0.5, 0.0))
        center, width, height = target.get_center(), target.width, target.height
        brace = G.Brace(target, (1.0, -1.0, 0.0))
        np.testing.assert_array_equal(target.get_center(), center)
        assert (target.width, target.height) == (width, height)
        assert tuple(target.node.rotation) == (0.0, 0.0, 0.0, 1.0)
        assert np.linalg.norm(brace.get_direction() - np.array([1.0, -1.0, 0.0]) / np.sqrt(2)) < 1e-9


@pytest.mark.xfail(strict=True, reason="waits for V3's M4 (c3/v3-m4): a member of a rigid owner reads in "
                                       "scene coordinates, and its copy keeps the place it was drawn at; "
                                       "remove this mark when it is merged")
def test_a_brace_on_a_member_of_a_shifted_owner_is_where_the_member_is_drawn() -> None:
    from palladion.mobject import InWorld

    member = G.Square(side_length=1.0)
    InWorld(member).shift((3.0, 1.0, 0.0))
    free = G.Square(side_length=1.0).shift((3.0, 1.0, 0.0))
    np.testing.assert_allclose(G.Brace(member).points, G.Brace(free).points, rtol=0, atol=1e-12)
    np.testing.assert_allclose(G.SurroundingRectangle(member).points, G.SurroundingRectangle(free).points,
                               rtol=0, atol=1e-12)
