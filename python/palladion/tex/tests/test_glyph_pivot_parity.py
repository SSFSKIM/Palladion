"""A glyph turns, scales and stretches about its own centre, as Manim's submobject does
(C3 V6; golden `tests/parity/goldens/glyph_pivot.json`, made by
`tests/parity/generators/glyph_pivot.py`).

A glyph's own transform composes about its item's placed origin, and the library is
free to move an origin (a rule's may move to the start of the line it strokes), so
each case runs under several origins for the same ink box: the edits with no
`about_point` must land where Manim's do under every one, which keeps the result
independent of where the library puts an origin.

Owed: the same pair for a stretched delimiter, once the library makes an assembly one item.
"""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

from palladion.mobject import using_measure_provider
from palladion.tex import MathTex
from palladion.tex.mathtex import EM_PER_FONT_SIZE
from palladion.tex.structure import Item, RecordedStructure, Structure
from palladion.theme import DL, UR

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "glyph_pivot.json")
                    .read_text())
EM = 48 * EM_PER_FONT_SIZE
SOURCE = {"bar": (0, 11), "a": (6, 7)}  # in \frac{a}{b}
EDITS = {
    "rotate 0.7": lambda g: g.rotate(0.7),
    "scale 2.5": lambda g: g.scale(2.5),
    "stretch 3 x": lambda g: g.stretch(3, 0),
    "rotate 0.7 about the left end": lambda g: g.rotate(0.7, about_point=g.get_left()),
}


def f64(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def origins(glyph: str, box: np.ndarray) -> dict:
    """Origins in em for the same ink box: the bar's where the K3.f library puts a rule's
    (the equation's origin), the left end of its centre line, an arbitrary point; the
    letter's pen position (as the library sets one, left of and above its ink's corner)
    and an arbitrary point."""
    x0, y0, x1, y1 = box / EM
    if glyph == "bar":
        return {"equation origin": (0.0, 0.0), "left end on centre line": (x0, (y0 + y1) / 2),
                "arbitrary": (0.37, -1.3)}
    return {"pen position": (x0 - 0.04, y0 + 0.011), "arbitrary": (-2.0, 0.9)}


CASES = [(c, name, o) for c in GOLDEN["cases"] for name, o in origins(c["glyph"], f64(c["box0"])).items()]


@pytest.mark.parametrize("case,origin", [(c, o) for c, _, o in CASES],
                         ids=[f"{c['glyph']} {c['edit']} ({name})" for c, name, _ in CASES])
def test_a_glyph_edit_pivots_where_manims_does_whatever_its_origin(case, origin) -> None:
    box0 = f64(case["box0"])
    item = Item(SOURCE[case["glyph"]], 1, tuple(box0 / EM), origin=origin, rule=case["glyph"] == "bar")
    with using_measure_provider(RecordedStructure({r"\frac{a}{b}": Structure((item,))})):
        eq = MathTex(r"\frac{a}{b}", should_center=False)
        (g,) = eq.declare_glyphs()
        before = np.concatenate([g.get_corner(DL)[:2], g.get_corner(UR)[:2]])
        assert before == pytest.approx(box0, abs=1e-12)
        EDITS[case["edit"]](g)
        assert np.asarray(g.get_all_points(), dtype=float)[:, :2] == pytest.approx(f64(case["corners"]), abs=1e-9)
        if case["box_is_corners"]:
            after = np.concatenate([g.get_corner(DL)[:2], g.get_corner(UR)[:2]])
            assert after == pytest.approx(f64(case["box1"]), abs=1e-9)
