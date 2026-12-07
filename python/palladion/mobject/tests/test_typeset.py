"""Typeset handles (C3 AD2, AD4; Z4): the em of `MathTex` and `Text` equals Manim's
(golden `tests/parity/goldens/typeset_em.json`), the ink box comes from a measure
provider asked at first need, and base edits compose onto the node's transform."""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
import pytest

from palladion.layout import Flex
from palladion.mobject import RecordedBoxes, VGroup, VMobject, set_measure_provider, using_measure_provider
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme import DOWN, LEFT, ORIGIN, PI, RIGHT, UP
from palladion.timeline import Scene

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                     / "typeset_em.json").read_text())

# A box per source, in em: x0, y0, x1, y1 (composed for these tests).
BOXES = RecordedBoxes({"a+b": (0.0, -0.25, 2.0, 0.75), "label": (0.0, -0.2, 3.0, 0.7)})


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
        eq.stretch(2, 0)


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
    before = (eq.get_center().copy(), eq.width, eq.node.angle, eq.node.scale)
    with pytest.raises(TypeError, match="shear"):
        eq.stretch(2, 0)
    assert np.allclose(eq.get_center(), before[0]) and eq.width == before[1]
    assert (eq.node.angle, eq.node.scale) == before[2:]
