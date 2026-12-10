"""Golden: Manim CE 0.20.1's reveals of typeset glyphs that V5's `v5_typeset_reveals`
leaves out (C3 V6): `Write` of an equation coloured by `set_fill` alone (outlined in its
white stroke), of a long equation (21 glyphs: 2 s, lag 4/21), of an equation with an
empty part and of one with a space (the drawn-member count is of glyphs with ink only);
`Create` of a single glyph of an equation; `Uncreate` and `Unwrite` of a text.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v6_glyph_reveal.py

Run it from a scratch directory: Manim writes `media/` into its working directory (this
script points it at a temporary one, but LaTeX still runs where it is told). Needs LaTeX
and dvisvgm (`MathTex`) and Pango (`Text`), as the pinned release uses them.

The recorder and the fields are V5's (`v5_typeset_reveals.py`, `record`), so the test
compares them with V5's comparison. Every case's glyph count is one both typesetters
agree on (a letter, a digit, `+`, a script: one glyph each; no ligature in the text).
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _golden import write  # noqa: E402
from v5_typeset_reveals import RED, case, record  # noqa: E402

X2 = [["new", "eq", "MathTex", "x^2"]]
TEXT = [["new", "t", "Text", "Hello world"]]  # 10 letters: the space is no member

CASES = [
    case("Write an equation filled red by set_fill alone: outlined in its white stroke", 30,
         X2 + [["do", "eq", "set_fill", [RED]]], "Write", "eq"),
    case("Write an equation of 21 glyphs: 2 s, lag 4/21", 60, [["new", "eq", "MathTex", "a+b+c+d+e+f+g+h+i+j+k"]],
         "Write", "eq"),
    case("Write an equation with an empty part: two glyphs drawn", 30, [["new", "eq", "MathTex", "a", "", "b"]],
         "Write", "eq"),
    case("Write an equation with a space: two glyphs drawn", 30, [["new", "eq", "MathTex", r"a\ b"]], "Write", "eq"),
    case("Create a single glyph of an equation", 30,
         X2 + [["let", "p", "eq", "__getitem__", [0]], ["let", "g", "p", "__getitem__", [1]]], "Create", "g"),
    case("Uncreate a text", 30, TEXT, "Uncreate", "t", add=True),
    case("Unwrite a text: the last letter first", 30, TEXT, "Unwrite", "t", add=True),
]

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        cases = [record(**c) for c in CASES]
        out = write("v6_glyph_reveal", cases, __file__)
    for c in cases:
        print(f"{c['name']}: {c['members']} members, {c['run_time']} s, lag {c['lag_ratio']:.4g}")
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
