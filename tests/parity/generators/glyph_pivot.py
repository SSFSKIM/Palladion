"""Golden: where Manim CE 0.20.1 turns and scales one glyph of an equation (C3 V6): the
pivot of `rotate`, `scale` and `stretch` with no `about_point` is the glyph's own
centre (`Mobject.get_critical_point(ORIGIN)`), and a named `about_point` is taken as
given.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/glyph_pivot.py

Needs LaTeX and dvisvgm. In `MathTex(r"\\frac{a}{b}")` the bar (`eq[0][1]`, a rule) and
the letter `a` (`eq[0][0]`) are each edited on a fresh equation. Each case records the
glyph's box before (`box0`: x0, y0, x1, y1) and after (`box1`), and `corners`: the four
corners of `box0` carried by the map Manim applied, fitted from the glyph's points
before and after (exact to rounding: every edit here is affine). `box_is_corners` says
whether `box1` is the box of those corners: true for the bar's rectangle and for an
axis-aligned map, false where an outline turns, whose box is not its turned box.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402

TEX = r"\frac{a}{b}"
GLYPHS = {"bar": 1, "a": 0}
EDITS = [
    ("rotate 0.7", lambda g: g.rotate(0.7)),
    ("scale 2.5", lambda g: g.scale(2.5)),
    ("stretch 3 x", lambda g: g.stretch(3, 0)),
    ("rotate 0.7 about the left end", lambda g: g.rotate(0.7, about_point=g.get_left())),
]


def box(m) -> np.ndarray:
    lo, hi = m.get_corner(manim.DL), m.get_corner(manim.UR)
    return np.array([lo[0], lo[1], hi[0], hi[1]])


def corners(b) -> np.ndarray:
    return np.array([[b[0], b[1]], [b[2], b[1]], [b[2], b[3]], [b[0], b[3]]])


def main() -> None:
    cases = []
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        for glyph, index in GLYPHS.items():
            for name, edit in EDITS:
                g = manim.MathTex(TEX)[0][index]
                b0, p0 = box(g), g.points[:, :2].copy()
                edit(g)
                b1, p1 = box(g), g.points[:, :2]
                A = np.hstack([p0, np.ones((len(p0), 1))])
                M, *_ = np.linalg.lstsq(A, p1, rcond=None)
                assert np.abs(A @ M - p1).max() < 1e-12, (glyph, name)
                c = np.hstack([corners(b0), np.ones((4, 1))]) @ M
                mapped = np.array([c[:, 0].min(), c[:, 1].min(), c[:, 0].max(), c[:, 1].max()])
                cases.append({"glyph": glyph, "edit": name, "box0": f64(b0), "box1": f64(b1), "corners": f64(c),
                              "box_is_corners": bool(np.abs(mapped - b1).max() < 1e-9)})
    print(write("glyph_pivot", cases, __file__))


if __name__ == "__main__":
    main()
