"""A `Text`'s members against Manim CE 0.20.1 with the bundled face registered there
(C3 V6 M6; golden `tests/parity/goldens/v6_text_members.json`, made by
`tests/parity/generators/v6_text_members.py`). Counts and order are exact; each
member's box (left, bottom, right, top, read as each side reads it) is within `BOUND`.

The bound. Ours are the face's own outline bounds, exactly (checked against the face's
tables); Manim's are the outline Pango hands cairo through FreeType, whose coordinates
are 26.6 fixed point, 1/64 of a pixel of Pango's render, which Manim scales by 0.05: each
coordinate of a Manim glyph sits on a grid of 0.05/64 units (a glyph's width there is a
multiple of it), so it can differ from the exact outline by half a step, 0.05/128 =
3.9e-4 units, at every font size. Measured over the golden's strings: worst 2.61e-4 units
(`'Area under a curve'` at 48), and the same per glyph wherever it recurs. Kerning and
ligatures agree in kind: every count is equal (`'ffi ffl fi fl ff'` is five members on
both sides) and kerned pairs (`AVAWAY`, `To Wave`) are within the grid.
"""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

from palladion.text import Text

GOLDEN = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "v6_text_members.json"
CASES = json.loads(GOLDEN.read_text())["cases"]
BOUND = 0.05 / 128  # half of Manim's outline grid (the module docstring); measured worst 2.61e-4
FAMILY = "Palladion Text"  # the face the golden registered with Pango (not the theme's default)


def manim_boxes(case) -> np.ndarray:
    v = case["boxes"]
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def our_boxes(case) -> np.ndarray:
    t = Text(case["text"], font=FAMILY, font_size=case["font_size"], weight=case["weight"], slant=case["slant"])
    return np.array([[g.get_left()[0], g.get_bottom()[1], g.get_right()[0], g.get_top()[1]] for g in t])


def worst() -> list[tuple[float, str]]:
    """Each case's largest difference of a box coordinate, against Manim (a provider set)."""
    out = []
    for case in CASES:
        ours, theirs = our_boxes(case), manim_boxes(case)
        d = float(np.max(np.abs(ours - theirs))) if ours.shape == theirs.shape else float("inf")
        out.append((d, f"{case['text']!r} {case['font_size']} {case['weight']} {case['slant']}"))
    return out


@pytest.mark.parametrize("case", CASES, ids=lambda c: f"{c['text']}-{c['font_size']}-{c['weight']}-{c['slant']}")
def test_members_equal_manims(case, tool) -> None:
    ours, theirs = our_boxes(case), manim_boxes(case)
    assert len(ours) == len(theirs)
    assert np.max(np.abs(ours - theirs)) <= BOUND
