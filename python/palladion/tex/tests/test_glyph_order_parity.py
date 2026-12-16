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

from palladion.tex import MathTex

GOLDEN = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "tex_glyph_order.json"
CASES = json.loads(GOLDEN.read_text())["cases"]

# Cases whose glyph counts differ from Manim's: order can agree only up to the pieces.
COUNT_DIFFERS = {
    r"\underbrace{a+b}_{c}": "a brace assembly", r"\overbrace{a+b}^{c}": "a brace assembly",
    r"\underbrace{x + y}_{n}": "a brace assembly", r"x \xrightarrow{f} y": "an arrow assembly",
    r"a \xleftarrow{g} b": "an arrow assembly", r"\overrightarrow{AB}": "an arrow assembly",
    r"\iint_D f \, dA": "one glyph for Manim's two integral signs",
    r"\begin{vmatrix} a & b \\ c & d \end{vmatrix}": "bars assembled from pieces in Manim",
    r"a \neq b": "one glyph for Manim's relation and slash", r"\boxed{x}": "one rule for Manim's four",
    r"\vdots": "one glyph for Manim's three dots",
    # Manim's defects, not ours: Manim draws fewer glyphs than LaTeX sets.
    r"n \choose k": "Manim's defect: at the top of its align* the parentheses are lost (ours 4, as LaTeX)",
    "90°": "Manim's defect: its template drops a degree sign typed as its character (ours 3)",
}
# Cases whose counts agree and whose order differs (the docstring's named differences).
ORDER_DIFFERS = {  # Manim's glyphs as indices into ours, in Manim's order
    r"x \not\in A": [0, 2, 1, 3], r"x \not= y": [0, 2, 1, 3],  # the overlaid slash and its relation exchanged
    r"a\hspace{-.18em}B\hspace{-.76em}i": [2, 0, 1],  # ours B, i, a: the run pulled together read as a column
}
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
    if len(glyphs) != len(manim):
        assert tex in COUNT_DIFFERS, (f"{tex!r}: {len(glyphs)} glyphs, Manim {len(manim)}: a new difference of "
                                      "counts, to be named in palladion.tex.structure's docstring and here")
        return
    assert tex not in COUNT_DIFFERS, f"{tex!r}: its glyph count now agrees with Manim's: take it off COUNT_DIFFERS"
    theirs = manim_order(manim, np.array([g.item.ink for g in glyphs]))
    agrees = theirs == list(range(len(glyphs)))
    if tex in ORDER_DIFFERS:
        assert not agrees, f"{tex!r} now goes in Manim's order: take it off ORDER_DIFFERS and the docstring"
        assert theirs == ORDER_DIFFERS[tex], f"{tex!r}: Manim's order is now {theirs} of ours, not the one named"
    else:
        src = tex.encode()
        label = [src[g.item.source[0]:g.item.source[1]].decode() if g.item.source else "?" for g in glyphs]
        assert agrees, f"{tex!r}: ours {label}, Manim's {[label[k] for k in theirs]}"
