"""Golden: the members of Manim CE 0.20.1's `Text` set in Palladion's bundled face (C3 V6 M6).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v6_text_members.py

Run it from a scratch directory: Manim writes `media/` into its working directory
(this script points it at a temporary one). The bundled text face
(`rust/palladion_typeset/fonts/PalladionText-*.otf`, family "Palladion Text") is
registered with Pango through `manim.register_font`, so both sides set the same
outlines and only the shaping and placement differ.

Each case is a string, a font size, a weight and a slant, and records Manim's members
(`Text(...)`'s submobjects, in Manim's order) as boxes `(left, bottom, right, top)` in
Manim's units (`boxes`, shape `(n, 4)`): their count and order, and where each is.
Manim centres a text on its members' anchors; the boxes are read as Manim reads them
(`get_left` and kin, over the anchors). Strings are composed here for what they test:
ligatures, kerning pairs, whitespace (which is no member), punctuation, digits and
letters outside ASCII.
"""

from __future__ import annotations

import sys
import tempfile
from contextlib import ExitStack
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _golden import ROOT, f64, write  # noqa: E402

FAMILY = "Palladion Text"
FONTS = sorted((ROOT / "rust" / "palladion_typeset" / "fonts").glob("PalladionText-*.otf"))

# (text, font_size, weight, slant)
CASES = [
    ("office", 48, "NORMAL", "NORMAL"),
    ("a b", 48, "NORMAL", "NORMAL"),
    ("fluffy waffles", 48, "NORMAL", "NORMAL"),
    ("ffi ffl fi fl ff", 48, "NORMAL", "NORMAL"),
    ("AVAWAY", 48, "NORMAL", "NORMAL"),
    ("To Wave, Yes.", 48, "NORMAL", "NORMAL"),
    ("Typography", 48, "NORMAL", "NORMAL"),
    ("Hello, world!", 48, "NORMAL", "NORMAL"),
    ("0123456789", 48, "NORMAL", "NORMAL"),
    ("x = 3.14", 48, "NORMAL", "NORMAL"),
    ("(a) [b] {c}", 48, "NORMAL", "NORMAL"),
    ("naïve café", 48, "NORMAL", "NORMAL"),
    ("  padded  ", 48, "NORMAL", "NORMAL"),
    ("Area under a curve", 48, "NORMAL", "NORMAL"),
    ("office", 24, "NORMAL", "NORMAL"),
    ("Typography", 24, "NORMAL", "NORMAL"),
    ("Hello, world!", 96, "NORMAL", "NORMAL"),
    ("AVAWAY", 96, "NORMAL", "NORMAL"),
    ("office", 48, "BOLD", "NORMAL"),
    ("Hello, world!", 48, "NORMAL", "ITALIC"),
    ("Typography", 48, "BOLD", "ITALIC"),
]


def boxes(text: str, font_size: float, weight: str, slant: str) -> list:
    t = manim.Text(text, font=FAMILY, font_size=font_size, weight=weight, slant=slant)
    return [[float(g.get_left()[0]), float(g.get_bottom()[1]), float(g.get_right()[0]), float(g.get_top()[1])]
            for g in t.submobjects]


def main() -> None:
    if len(FONTS) != 4:
        sys.exit(f"expected the four PalladionText faces, found {FONTS}")
    with tempfile.TemporaryDirectory() as media, ExitStack() as stack:
        manim.config.media_dir = media
        for f in FONTS:
            stack.enter_context(manim.register_font(str(f)))
        if FAMILY not in manim.Text.font_list():
            sys.exit(f"Pango does not list {FAMILY!r} after registering {FONTS}")
        cases = [{"text": text, "font_size": size, "weight": weight, "slant": slant,
                  "boxes": f64(boxes(text, size, weight, slant))}
                 for text, size, weight, slant in CASES]
    print(write("v6_text_members", cases, __file__))


if __name__ == "__main__":
    main()
