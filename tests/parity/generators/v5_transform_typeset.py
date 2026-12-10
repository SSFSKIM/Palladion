"""Golden: Manim CE 0.20.1's `ReplacementTransform` of one equation, or of a part of one
on screen (`part`: the index of `MathTex(*source)[part]`), into another (C3 V5 M3): which
glyph morphs into which once the two families are aligned, and which ends are faded
copies (Manim's repeated members). A part's glyph indices are among the part's own.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_typeset.py

Needs LaTeX and dvisvgm, as the pinned release's `MathTex` does. The glyphs' outlines are
the typesetter's and are not compared (pld-ir evaluates no glyph-drawn equation until
K9.b): each case records, for each aligned pair in Manim's order
(`get_all_families_zipped()` after `begin()`), the index of its source end among the
source equation's glyphs and of its target end among the target's, matched by centre
(a repeated copy stands where its original does), and whether each end is a faded copy
(fill alpha 0 after `begin()`).
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import write  # noqa: E402

CASES = [
    dict(name="a^2 + b^2 into c^2", source=["a^2", "+", "b^2"], target=["c^2"]),
    dict(name="c^2 into a^2 + b^2", source=["c^2"], target=["a^2", "+", "b^2"]),
    dict(name="the part a^2 of a^2 + b^2 into c", source=["a^2", "+", "b^2"], target=["c"], part=0),
    dict(name="the part b^2 of a^2 + b^2 into x + y", source=["a^2", "+", "b^2"], target=["x", "+", "y"], part=2),
]


def _index(m, glyphs) -> int:
    c = m.get_center()
    d = [float(np.linalg.norm(g.get_center() - c)) for g in glyphs]
    k = int(np.argmin(d))
    if d[k] > 1e-6:
        sys.exit(f"an aligned member at {c} is none of the equation's glyphs")
    return k


def record(name, source, target, part=None) -> dict:
    whole, b = manim.MathTex(*source), manim.MathTex(*target)
    a = whole if part is None else whole[part]  # a part: drawn inside the equation on screen
    sa, sb = a.family_members_with_points(), b.family_members_with_points()
    anim = manim.ReplacementTransform(a, b)
    scene = manim.Scene()
    scene.add(whole)
    anim._setup_scene(scene)
    anim.begin()
    pairs = []
    for z in anim.get_all_families_zipped():
        s, t = z[0], z[-1]
        pairs.append([_index(s, sa), bool(s.get_fill_opacity() == 0), _index(t, sb), bool(t.get_fill_opacity() == 0)])
    out = {"name": name, "source": source, "target": target, "glyphs": [len(sa), len(sb)], "pairs": pairs}
    if part is not None:
        out["part"] = part
    return out


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        out = write("v5_transform_typeset", [record(**c) for c in CASES], __file__)
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
