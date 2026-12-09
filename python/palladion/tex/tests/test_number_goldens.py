"""`DecimalNumber` and `Integer` put each character where Manim CE 0.20.1 puts it, within
1e-9, given Manim's glyph boxes (C3 V6 M2; golden `tests/parity/goldens/v6_numbers.json`,
made by `tests/parity/generators/v6_numbers.py`; both run its programs with
`tests/parity/programs.py`, here on Palladion's classes).

The boxes stand in for the typesetter's: a provider gives each character of a number's
source Manim's width and height, set at an arbitrary place, so what is checked is the
arrangement around the boxes, never where a typesetter sets a glyph."""

from __future__ import annotations

import base64
import importlib.util
import json
from pathlib import Path

import numpy as np
import pytest

from palladion import tex
from palladion.mobject import using_measure_provider
from palladion.tex.mathtex import EM_PER_FONT_SIZE
from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode
from palladion.theme.colors import Color

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
GOLDEN = json.loads((PARITY / "goldens" / "v6_numbers.json").read_text())
_spec = importlib.util.spec_from_file_location("parity_programs", PARITY / "programs.py")
PROGRAMS = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(PROGRAMS)
GLYPHS = {(c["font_size"], c["unit"]): c for c in GOLDEN["cases"] if c["kind"] == "glyphs"}
CASES = [c for c in GOLDEN["cases"] if c["kind"] == "program"]
TOL = 1e-9


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def groups(source: str) -> list[tuple[int, int]]:
    """The byte spans of the contents of `source`'s top-level brace groups."""
    out, depth, start = [], 0, 0
    for i, b in enumerate(source.encode()):
        if b == ord("{"):
            depth += 1
            if depth == 1:
                start = i + 1
        elif b == ord("}"):
            depth -= 1
            if depth == 0:
                out.append((start, i))
    return out


class ManimBoxes(RecordedStructure):
    """One item per group of a number's source, with Manim's box for its character at
    one font size, set at a place that differs from item to item."""

    def __init__(self, glyphs: dict):
        super().__init__({})
        em = glyphs["font_size"] * EM_PER_FONT_SIZE
        self.boxes = {k: decode(v) / em for k, v in glyphs["boxes"].items()}

    def structure(self, request) -> Structure:
        src = request.source.encode()
        items, syntax, x = [], [SyntaxNode(None, 0, len(src), "ScopeRoot")], 0.3
        for n, (a, b) in enumerate(groups(request.source)):
            text = src[a:b].decode()
            w, h = self.boxes["dots" if text == "\\dots" else text if text in self.boxes else "unit"]
            y = 0.07 * (n % 3) - 0.2
            syntax.append(SyntaxNode(0, a, b, "Group"))
            items.append(Item(source=(a, b), node=len(syntax) - 1, ink=(x, y, x + w, y + h),
                              origin=(x - 0.02, y + 0.1)))
            x += w + 0.31
        return Structure(tuple(items), tuple(syntax))


def run(case):
    results = []

    def on_get(step, value):
        if step[2] == "submobjects":
            results.append(np.array([[m.get_left()[0], m.get_bottom()[1], m.width, m.height] for m in value]))
        else:
            results.append(np.array([float(value)]))

    with using_measure_provider(ManimBoxes(GLYPHS[case["font_size"], case["unit"]])):
        PROGRAMS.run(case["steps"], tex, Color, on_get)
    return results


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_characters_are_where_manim_puts_them(case) -> None:
    got = run(case)
    assert len(got) == len(case["results"])
    for i, (g, e) in enumerate(zip(got, case["results"], strict=True)):
        want = decode(e)
        assert g.shape == want.shape, f"result {i}: {g.shape} characters against Manim's {want.shape}"
        np.testing.assert_allclose(g, want, rtol=0, atol=TOL, err_msg=f"{case['name']}: result {i}")


def test_the_golden_covers_the_quirks() -> None:
    """The sign quirk (-0.005 shows "0.01"), a carry into a new digit (999999.996 shows
    "1,000,000.00"), an exact tie to even (0.125 shows "0.12") and a binary value below
    its decimal tie (2.675 shows "2.67") are among the values."""
    fresh = next(c for c in CASES if c["name"].startswith("format 0 "))
    values = [fresh["steps"][0][3]] + [s[3] for s in fresh["steps"] if s[0] == "new"][1:]
    by_value = dict(zip(values, (decode(r) for r in fresh["results"]), strict=True))
    lengths = {v: len(by_value[v]) for v in (-0.005, 999999.996, 0.125, 2.675)}
    assert lengths == {-0.005: len("0.01"), 999999.996: len("1,000,000.00"), 0.125: len("0.12"), 2.675: len("2.67")}
