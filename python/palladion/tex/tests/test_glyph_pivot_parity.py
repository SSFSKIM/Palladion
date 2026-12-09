"""A glyph turns, scales and stretches about its own centre, as Manim's submobject does
(C3 V6; golden `tests/parity/goldens/glyph_pivot.json`, made by
`tests/parity/generators/glyph_pivot.py`).

A glyph's own transform composes about its item's placed origin, and the library is
free to move an origin (a rule's may move to the start of the line it strokes), so
each case runs under several origins for the same ink box: the edits with no
`about_point` must land where Manim's do under every one, which keeps the result
independent of where the library puts an origin.

Turned off a quarter turn, a letter's extent is refused to the author (its ink box is not
its outline), so its pivot is checked on the transform: its box carried by the glyph's
transform against the golden's `corners`, the box carried by Manim's map. A rule's box is
its outline, so the bar's turned cases are compared through the author's reads.

Owed: the same pair for a stretched delimiter, once the library makes an assembly one item.
"""

from __future__ import annotations

import base64
import json
import re
from pathlib import Path

import numpy as np
import pytest

from palladion.mobject import VGroup, using_measure_provider
from palladion.mobject.membership import to_scene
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

TURNED_OFF_A_QUARTER_TURN = {"rotate 0.7": True, "scale 2.5": False, "stretch 3 x": False,
                             "rotate 0.7 about the left end": True}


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
        # The pivot: box0's corners carried by the glyph's transform, against the same
        # corners carried by Manim's map (the golden's `corners`), read inside the test.
        carried = np.concatenate([a for a, _ in to_scene(g, g._local_groups())])
        assert carried[:, :2] == pytest.approx(f64(case["corners"]), abs=1e-9)
        if TURNED_OFF_A_QUARTER_TURN[case["edit"]] and case["glyph"] != "bar":
            # A letter's ink box is not its outline: an author's read of its extent is
            # refused, with the kernel's message (a rule's box is its outline, and answers).
            with pytest.raises(NotImplementedError, match=re.escape(f"MathTex {eq.node.source!r} is turned, not by a")):
                g.get_all_points()
            return
        assert np.asarray(g.get_all_points(), dtype=float)[:, :2] == pytest.approx(f64(case["corners"]), abs=1e-9)
        if case["box_is_corners"]:
            after = np.concatenate([g.get_corner(DL)[:2], g.get_corner(UR)[:2]])
            assert after == pytest.approx(f64(case["box1"]), abs=1e-9)


def test_a_turned_bar_reads_alone_and_refuses_with_a_turned_letter() -> None:
    """A rule answers turned: its box is its outline. A read that also reduces a turned
    letter is refused."""
    case = {(c["glyph"], c["edit"]): c for c in GOLDEN["cases"]}
    bar_case, a_case = case[("bar", "rotate 0.7")], case[("a", "rotate 0.7")]
    a_box = f64(a_case["box0"])
    items = (Item(SOURCE["a"], 1, tuple(a_box / EM), origin=origins("a", a_box)["pen position"]),
             Item(SOURCE["bar"], 2, tuple(f64(bar_case["box0"]) / EM), origin=(0.0, 0.0), rule=True))
    with using_measure_provider(RecordedStructure({r"\frac{a}{b}": Structure(items)})):
        eq = MathTex(r"\frac{a}{b}", should_center=False)
        a, bar = sorted(eq.declare_glyphs(), key=lambda g: g.item.rule)
        bar.rotate(0.7)
        assert np.asarray(bar.get_all_points(), dtype=float)[:, :2] == pytest.approx(f64(bar_case["corners"]), abs=1e-9)
        assert eq.width > 0  # the letter is upright
        a.rotate(0.7)
        for read in (lambda: eq.width, lambda: VGroup(bar, a).get_center(), lambda: a.height):
            with pytest.raises(NotImplementedError, match="not by a quarter turn"):
                read()
        assert bar.get_corner(DL)[:2] == pytest.approx(f64(bar_case["box1"])[:2], abs=1e-9)
