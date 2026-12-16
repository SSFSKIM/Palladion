"""Two `.animate` refusals whose remedy is Manim's own form of `.animate`, a Transform to a
changed copy: each refusal names it, and the remedy as worded builds."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL


def _builds(item, *mobjects) -> None:
    s = TL.Scene(fps=10)
    s.add(*mobjects)
    s.timeline = TL.Sequential(item)
    s.to_wire()


def test_an_off_plane_animate_rotation_names_the_transform_to_a_rotated_copy_which_builds() -> None:
    sq = P.Square()
    with pytest.raises(NotImplementedError) as e:
        sq.animate.rotate(1.0, P.UP)
    assert f"write Transform({sq!r}, {sq!r}.copy().rotate(angle, axis)) instead" in str(e.value), str(e.value)
    sq = P.Square()
    _builds(P.Transform(sq, sq.copy().rotate(1.0, P.UP)), sq)  # as worded


@pytest.mark.parametrize("k, v", [("path_arc", np.pi / 2), ("path_arc_axis", P.UP)])
def test_an_animate_keyword_of_transform_names_the_transform_to_a_changed_copy_which_builds(k, v) -> None:
    sq = P.Square()
    with pytest.raises(TypeError) as e:
        sq.animate(**{k: v}).shift(P.RIGHT)
    assert f"{k} is Transform's: write Transform({sq!r}, {sq!r}.copy().<method>(...), {k}=...) instead" \
        in str(e.value), str(e.value)
    sq = P.Square()
    _builds(P.Transform(sq, sq.copy().shift(P.RIGHT), **{k: v}), sq)  # as worded


def test_an_animate_keyword_of_no_one_animation_keeps_the_general_text() -> None:
    with pytest.raises(TypeError, match="belongs to another animation: write that animation instead"):
        P.Square().animate(remover=True)
