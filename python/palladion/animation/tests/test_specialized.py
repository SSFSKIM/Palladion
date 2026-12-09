"""Manim's `Broadcast` against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from . import golden

CASES = golden.load("v5_specialized")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def test_copies_are_keyed_under_the_animation_key() -> None:
    from palladion import Broadcast, Square, VGroup

    assert [a.mobject.key for a in Broadcast(Square(), n_mobs=2, key="b").animations] == ["b.copy0", "b.copy1"]
    pair = Broadcast(VGroup(Square(), Square()), n_mobs=1, key="b").animations[0].mobject
    assert [m.key for m in pair] == ["b.copy0.0", "b.copy0.1"]


def test_a_part_of_an_equation_is_not_broadcast() -> None:
    """A copy of a part stays in its equation, and Broadcast puts each copy on the scene by itself."""
    from palladion import Broadcast, MathTex
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        eq = MathTex("x", "+", "y")
        with pytest.raises(NotImplementedError, match="a copy of a part stays in its owner"):
            Broadcast(eq[0])
