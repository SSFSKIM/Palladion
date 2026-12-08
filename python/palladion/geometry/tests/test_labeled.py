"""The labelled shapes against Manim CE 0.20.1 (C3 V4, done-means 1; golden
`tests/parity/goldens/v4_labeled.json`, made by `tests/parity/generators/v4_labeled.py`),
and the keys of the pieces they make (Z4).

Each case runs with real `MathTex` and `Text` under a provider of the boxes the
generator's stand-ins had (the case's `boxes`: width and height at font size 48), so a
label's width, height and centre equal the stand-in's and what is compared is the
placement and the rectangles around it.
"""

from __future__ import annotations

import pytest

from palladion.geometry import Label, LabeledArrow, LabeledDot, LabeledLine, LabeledPolygram
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.tex import MathTex
from palladion.tex.mathtex import EM_PER_FONT_SIZE as MATH_EM
from palladion.text import Text
from palladion.text.text import EM_PER_FONT_SIZE as TEXT_EM
from palladion.theme.constants import DEFAULT_FONT_SIZE

from .golden import Namespace, golden, run_case

CASES = golden("v4_labeled")


def boxes_of(boxes: dict) -> RecordedBoxes:
    """Ink boxes in em, centred, of the given width and height at font size 48."""
    recorded = {}
    for kind, em in (("math", MATH_EM), ("text", TEXT_EM)):
        unit = DEFAULT_FONT_SIZE * em
        for source, (w, h) in boxes[kind].items():
            recorded[(kind, source)] = (-w / 2 / unit, -h / 2 / unit, w / 2 / unit, h / 2 / unit)
    return RecordedBoxes(recorded)


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_case_equals_manims(case) -> None:
    with using_measure_provider(boxes_of(case["boxes"])):
        run_case(case, Namespace(MathTex=MathTex, Text=Text))


@pytest.fixture
def boxes():
    with using_measure_provider(RecordedBoxes(default=(-0.3, -0.2, 0.3, 0.2))) as provider:
        yield provider


def keys(label: Label) -> tuple:
    return label.key, label.background_rect.key, label.rendered_label.key, label.frame.key


def test_label_keys_its_pieces(boxes) -> None:
    assert keys(Label("x", key="eq")) == ("eq", "eq.box", "eq.label", "eq.frame")
    assert keys(Label("x")) == (None, None, None, None)


def test_a_given_label_keeps_its_key(boxes) -> None:
    assert keys(Label(MathTex("x", key="mine"), key="eq")) == ("eq", "eq.box", "mine", "eq.frame")
    assert keys(Label(Text("x"), key="eq")) == ("eq", "eq.box", None, "eq.frame")


def test_labelled_shapes_key_their_label(boxes) -> None:
    line = LabeledLine("x", key="ab")
    assert keys(line.label) == ("ab.label", "ab.label.box", "ab.label.label", "ab.label.frame")
    arrow = LabeledArrow("x", key="v")
    assert (arrow.tip.key, arrow.label.key) == ("v.tip", "v.label")
    polygram = LabeledPolygram([[0, 0, 0], [2, 0, 0], [0, 2, 0]], label="x", key="tri")
    assert keys(polygram.label) == ("tri.label", "tri.label.box", "tri.label.label", "tri.label.frame")
    assert keys(LabeledLine("x").label) == (None, None, None, None)
    assert LabeledDot("x", key="d").submobjects[0].key == "d.label"


def test_label_config_keywords_mathtex_lacks_are_refused_as_not_yet_available() -> None:
    import pytest

    from palladion.geometry import Label

    with pytest.raises(NotImplementedError, match="not available yet.*V6"):
        Label("x", label_config={"fill_opacity": 0.5})
