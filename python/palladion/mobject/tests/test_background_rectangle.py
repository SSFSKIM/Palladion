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


@pytest.mark.xfail(strict=False, reason="needs #62 (V6 equations)")
def test_an_equations_background_rectangle_goes_into_the_equation() -> None:
    # Manim adds it to the equation's own members, behind its glyphs (add_to_back); with
    # V6's equations a mobject added to one is drawn in its frame, under its node.
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        eq = MathTex("a+b").shift((1.0, 0.5, 0.0))
        center, width = eq.get_center(), eq.width
        assert eq.add_background_rectangle() is eq
        rect = eq.background_rectangle
        assert eq.submobjects[0] is rect and rect.node.parent is eq.node
        assert np.allclose(rect.get_center(), center) and rect.width == pytest.approx(width)
