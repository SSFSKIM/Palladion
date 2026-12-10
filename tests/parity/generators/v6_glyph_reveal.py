"""Golden: Manim CE 0.20.1's reveals of typeset glyphs that V5's `v5_typeset_reveals`
leaves out (C3 V6): `Write` of an equation coloured by `set_fill` alone (outlined in its
white stroke), of a long equation (21 glyphs: 2 s, lag 4/21), of an equation with an
empty part and of one with a space (the drawn-member count is of glyphs with ink only);
`Create` of a single glyph of an equation; `Uncreate` and `Unwrite` of a text; `Write`
and `Create` of a `DecimalNumber`, a `Table` and a `BraceLabel`, whose drawn members mix
glyphs with paths (a table's lines, a brace) in one walk.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v6_glyph_reveal.py

Run it from a scratch directory: Manim writes `media/` into its working directory (this
script points it at a temporary one, but LaTeX still runs where it is told). Needs LaTeX
and dvisvgm (`MathTex`) and Pango (`Text`), as the pinned release uses them.

The recorder and the fields are V5's (`v5_typeset_reveals.py`, `record`: the owner is
the program's first name, as it stands at the end), so the test compares them with V5's
comparison. A case whose members are not all glyphs also records `classes`, each drawn
member's class, `centre_y`, its centre's y, and `extent`, its width and height, before
the play (with V5's `owner_x`, where it stands and which way a line runs: the test
checks that its walk is Manim's family order). Every case's glyph count is one both
typesetters agree on (a letter, a digit, `+`, a script: one glyph each; no ligature in
the text).
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _golden import write  # noqa: E402
from _v5 import Namespace  # noqa: E402
from programs import run as run_program  # noqa: E402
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
NUMBER = [["new", "n", "DecimalNumber", 3.14]]
TABLE = [["new", "tb", "Table", {"list": [{"list": ["1", "2"]}, {"list": ["3", "4"]}]}, {}]]
# The owner V5's recorder reads is the first step's name: here the brace label, named
# first by an empty group it then replaces.
BRACE = [["new", "bl", "VGroup"], ["new", "sq", "Square"], ["new", "bl", "BraceLabel", "$sq", "x"]]
MIXED = [
    case("Write a DecimalNumber", 30, NUMBER, "Write", "n"),
    case("Create a DecimalNumber", 30, NUMBER, "Create", "n"),
    case("Write a Table: its entries' glyphs, then its lines", 30, TABLE, "Write", "tb"),
    case("Create a Table", 30, TABLE, "Create", "tb"),
    case("Write a BraceLabel: the brace, then the label's glyph", 30, BRACE, "Write", "bl"),
    case("Create a BraceLabel", 30, BRACE, "Create", "bl"),
]


def placed(c: dict) -> dict:
    """`classes`, `centre_y` and `extent` of the drawn members, from the same program run afresh."""
    objs = run_program(c["steps"], Namespace(), manim.ManimColor, lambda step, v: None)
    units = objs["w"].mobject.family_members_with_points()
    return {"classes": [type(u).__name__ for u in units], "centre_y": [float(u.get_center()[1]) for u in units],
            "extent": [[float(u.width), float(u.height)] for u in units]}


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        cases = [record(**c) for c in CASES] + [{**record(**c), **placed(c)} for c in MIXED]
        out = write("v6_glyph_reveal", cases, __file__)
    for c in cases:
        print(f"{c['name']}: {len(c['units'])} drawn, {c['run_time']} s, lag {c['lag_ratio']:.4g}")
    print(f"{out.name}: {len(cases)} cases, {out.stat().st_size} bytes")
