"""An equation's glyphs in Manim's order (C3 V6): each case of the golden
`tests/parity/goldens/tex_glyph_order.json` (made by its generator under
`tests/parity/generators/`) typeset with the typesetting library's own tool, its
glyphs matched to Manim's by position, and the orders compared wherever the glyph
counts agree. A case that differs is one of the named differences of
`palladion.tex.structure`'s docstring, and is asserted to still differ, so a change
that removes a difference is noticed and the list shrinks with it."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest
from scipy.optimize import linear_sum_assignment

from palladion.glyphs.structure import GLYPH_DIFFERENCES
from palladion.tex import MathTex

GOLDEN = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "tex_glyph_order.json"
CASES = json.loads(GOLDEN.read_text())["cases"]



def count_differs() -> dict:
    """The cases whose glyph counts differ from Manim's (order can agree only up to the
    pieces), from the named differences (`glyphs.structure.GLYPH_DIFFERENCES`, one entry per
    construct), read at use."""
    return {case: d.what for d in GLYPH_DIFFERENCES.values() if d.kind == "count" for case in d.cases}


def order_differs() -> dict:
    """The cases whose counts agree and whose order differs: Manim's glyphs as indices into
    ours, in Manim's order."""
    return {case: order for d in GLYPH_DIFFERENCES.values() if d.kind == "order" for case, order in d.cases.items()}


# Matching by position is refused where two of our glyphs lie within this distance (in
# normalised box coordinates) of being equally near one of Manim's: the assignment could
# then certify an order it cannot see. The golden's closest call is 0.078.
AMBIGUOUS = 0.02


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def normalised(boxes: np.ndarray) -> np.ndarray:
    """Boxes `(left, bottom, right, top)` over the ink box of them all, as [0, 1]²."""
    lo, hi = boxes[:, :2].min(axis=0), boxes[:, 2:].max(axis=0)
    span = np.maximum(hi - lo, 1e-9)
    return (boxes - np.tile(lo, 2)) / np.tile(span, 2)


def manim_order(manim: np.ndarray, ours: np.ndarray) -> list[int]:
    """Manim's glyphs as indices into ours, in Manim's order: the assignment of least
    total squared distance between the normalised boxes. Fails where it is ambiguous
    (`AMBIGUOUS`)."""
    a, b = normalised(manim), normalised(ours)
    cost = ((a[:, None, :] - b[None, :, :]) ** 2).sum(axis=-1)
    if len(manim) > 1:
        apart = np.sqrt(((a[:, None, :] - a[None, :, :]) ** 2).sum(axis=-1)) + np.eye(len(manim)) * 1e9
        j, k = np.unravel_index(int(np.argmin(apart)), apart.shape)
        assert apart[j, k] >= AMBIGUOUS, (f"Manim's glyphs {j} and {k} are {apart[j, k]:.4f} apart: matching by "
                                          "position cannot tell their order")
    if len(ours) > 1:
        near = np.sort(np.sqrt(cost), axis=1)
        r = int(np.argmin(near[:, 1] - near[:, 0]))
        assert near[r, 1] - near[r, 0] >= AMBIGUOUS, (
            f"Manim's glyph {r} is within {AMBIGUOUS} of equally near two of ours "
            f"({near[r, 0]:.4f}, {near[r, 1]:.4f}): matching by position cannot tell their order")
    rows, cols = linear_sum_assignment(cost)
    return [int(c) for _, c in sorted(zip(rows, cols, strict=True))]


def test_an_ambiguous_match_is_refused() -> None:
    manim = np.array([[0.0, 0.0, 1.0, 1.0], [2.0, 0.0, 3.0, 1.0]])
    assert manim_order(manim, manim[::-1].copy()) == [1, 0]
    with pytest.raises(AssertionError, match="cannot tell their order"):  # two of ours at one place
        manim_order(manim, np.array([[1.0, 0.0, 2.0, 1.0], [1.0, 0.0, 2.0, 1.0]]))
    coinciding = np.array([[0.0, 0.0, 1.0, 1.0], [0.0, 0.0, 1.0, 1.0], [2.0, 0.0, 3.0, 1.0]])
    with pytest.raises(AssertionError, match="cannot tell their order"):  # two of Manim's at one place
        manim_order(coinciding, np.array([[0.0, 0.0, 1.0, 1.0], [1.0, 0.0, 2.0, 1.0], [2.0, 0.0, 3.0, 1.0]]))


@pytest.mark.parametrize("case", CASES, ids=[f"{k}-{c['family']}" for k, c in enumerate(CASES)])
def test_an_equations_glyphs_go_in_manims_order(tool, case) -> None:
    tex = case["tex"]
    assert "error" not in case, f"Manim could not set {tex!r}: {case['error']}"
    glyphs = [g for g in MathTex(tex)[0] if g.item.ink is not None]
    manim = decode(case["boxes"])
    COUNT_DIFFERS, ORDER_DIFFERS = count_differs(), order_differs()
    if len(glyphs) != len(manim):
        assert tex in COUNT_DIFFERS, (f"{tex!r}: {len(glyphs)} glyphs, Manim {len(manim)}: a new difference of "
                                      "counts, to be named in glyphs.structure's docstring and GLYPH_DIFFERENCES")
        return
    assert tex not in COUNT_DIFFERS, f"{tex!r}: its glyph count now agrees with Manim's: take its case off GLYPH_DIFFERENCES"
    theirs = manim_order(manim, np.array([g.item.ink for g in glyphs]))
    agrees = theirs == list(range(len(glyphs)))
    if tex in ORDER_DIFFERS:
        assert not agrees, f"{tex!r} now goes in Manim's order: take its case off GLYPH_DIFFERENCES and the docstring"
        assert theirs == ORDER_DIFFERS[tex], f"{tex!r}: Manim's order is now {theirs} of ours, not the one named"
    else:
        src = tex.encode()
        label = [src[g.item.source[0]:g.item.source[1]].decode() if g.item.source else "?" for g in glyphs]
        assert agrees, f"{tex!r}: ours {label}, Manim's {[label[k] for k in theirs]}"


def test_each_named_difference_is_found_in_the_cases_that_measure_it() -> None:
    """Each entry of `GLYPH_DIFFERENCES` is found (`differences_in`, under one of its names)
    in each of its cases, and each case is the golden's, so what the search finds is what this
    test measures."""
    from palladion.glyphs.structure import differences_in

    golden = {c["tex"] for c in CASES}
    for construct, d in GLYPH_DIFFERENCES.items():
        names = {c for c, e in GLYPH_DIFFERENCES.items() if e is d}
        for case in d.cases:
            assert case in golden, f"{case!r} ({construct}) is no case of the golden"
            assert names & {c for c, _ in differences_in(case)}, f"{construct} is not found in {case!r}"
