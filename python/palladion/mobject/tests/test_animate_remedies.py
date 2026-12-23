"""An `.animate` refusal whose remedy is Manim's own form of `.animate`, a Transform to a
changed copy, which is `ReplacementTransform` here (the copy on screen after it): the
refusal names it, and the remedy as worded builds."""

from __future__ import annotations

import pytest

import palladion as P
from palladion import timeline as TL


def _builds(item, *mobjects) -> None:
    s = TL.Scene(fps=10)
    s.add(*mobjects)
    s.timeline = TL.Sequential(item)
    s.to_wire()


def test_a_flat_shape_turned_out_of_the_plane_builds() -> None:
    sq = P.Square()
    _builds(sq.animate.rotate(1.0, P.UP), sq)


def test_an_animate_keyword_of_no_one_animation_keeps_the_general_text() -> None:
    with pytest.raises(TypeError, match="belongs to another animation: write that animation instead"):
        P.Square().animate(remover=True)
