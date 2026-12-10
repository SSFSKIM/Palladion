"""Golden: Manim CE 0.20.1's `TransformMatchingShapes` of one equation, or one text, into
another (C3 V5 M3): which glyph goes to which by shape, and which fade.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_matching_typeset.py

Needs LaTeX and dvisvgm, as the pinned release's `MathTex` does. The glyphs' outlines are
the typesetter's and are not compared (pld-ir evaluates no glyph-drawn equation until
K9.b): each case records, after `begin()`, for each pair of the group's `Transform` in
Manim's order (`get_all_families_zipped()`), the index of its source end among the
source's glyphs and of its target end among the target's, matched by centre (a repeated
copy stands where its original does), and whether each end is a faded copy (fill alpha
0); then the source glyphs the `FadeOut` takes and the target glyphs the `FadeIn` brings.
The keys come in hash order, so the generator re-runs itself under one pinned seed, as
`v5_transform_matching.py` does (the pairs are compared as a set: the order is the
named difference of that file).
"""

from __future__ import annotations

import os
import sys
import tempfile
from pathlib import Path

SEED = "2"
if os.environ.get("PYTHONHASHSEED") != SEED or sys.flags.ignore_environment:  # `-I` drops the variable
    os.execve(sys.executable, [sys.executable, "-s", "-P", __file__, *sys.argv[1:]],
              {**os.environ, "PYTHONHASHSEED": SEED})

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import write  # noqa: E402

CASES = [
    # every glyph pairs: the same letters, reordered
    dict(name="x^2 + y into y + x^2", kind="math", source="x^2 + y", target="y + x^2"),
    # a repeated letter: two l's go into one (the target's repeated, a faded copy)
    dict(name="hello into hole", kind="text", source="hello", target="hole"),
    # a letter in a script is another glyph (the script style's): it fades out with the
    # plus and the a, the minus fades in, and one x goes into two
    dict(name="x^x + a into x - x", kind="math", source="x^x + a", target="x - x"),
    # a fraction's bar pairs with a bar of one size
    dict(name="a over b into b over a", kind="math", source=r"\frac{a}{b}", target=r"\frac{b}{a}"),
    # a stretch of the target is another key (Manim's key keeps the aspect): x fades out,
    # the wide x in; an even scale is not (the control)
    dict(name="x into x stretched", kind="math", source="x", target="x", target_do=[["stretch", [2, 0]]]),
    dict(name="x into x scaled", kind="math", source="x", target="x", target_do=[["scale", [2]]]),
    # one bar whatever spells it: \frac, \dfrac, \over, a macro of the user's
    dict(name="frac into over", kind="math", source=r"\frac{a}{b}", target=r"{a\over b}"),
    dict(name="frac into dfrac", kind="math", source=r"\frac{a}{b}", target=r"\dfrac{a}{b}"),
    dict(name="frac into a macro", kind="math", source=r"\frac{a}{b}",
         target=r"\newcommand{\fr}[2]{\frac{#1}{#2}} \fr{a}{b}"),
    # a fraction further along an equation: its bar is one key with the fraction's alone
    dict(name="a fraction after quads into the fraction", kind="math",
         source=r"x \quad\quad\quad\quad\quad \frac{a}{b}", target=r"\frac{a}{b}"),
    # text in a script: Manim's template sets it in another optical design (another
    # shape), so the baseline k goes into the k and the raised one fades out; here the
    # face's one k is one signature (a named difference: the test asserts this side's)
    dict(name="text k to the k into text k", kind="math", source=r"\text{k}^{\text{k}}", target=r"\text{k}"),
]


def _index(m, glyphs) -> int:
    c = m.get_center()
    d = [float(np.linalg.norm(g.get_center() - c)) for g in glyphs]
    k = int(np.argmin(d))
    if d[k] > 1e-6:
        sys.exit(f"a member at {c} is none of the glyphs")
    return k


def record(name, kind, source, target, target_do=()) -> dict:
    make = manim.MathTex if kind == "math" else manim.Text
    a, b = make(source), make(target)
    for method, args in target_do:
        getattr(b, method)(*args)
    sa, sb = a.family_members_with_points(), b.family_members_with_points()
    anim = manim.TransformMatchingShapes(a, b)
    scene = manim.Scene()
    scene.add(a)
    anim._setup_scene(scene)
    anim.begin()
    pairs, out, inn = [], [], []
    for sub in anim.animations:
        if type(sub).__name__ == "Transform":
            for z in sub.get_all_families_zipped():
                s, t = z[0], z[-1]
                if s.has_points() or t.has_points():
                    pairs.append([_index(s, sa), bool(s.get_fill_opacity() == 0), _index(t, sb),
                                  bool(t.get_fill_opacity() == 0)])
        elif type(sub).__name__ == "FadeOut":
            out = sorted(_index(m, sa) for m in sub.mobject.family_members_with_points())
        elif type(sub).__name__ == "FadeIn":
            inn = sorted(_index(m, sb) for m in sub.mobject.family_members_with_points())
        else:
            sys.exit(f"{name}: an unexpected {type(sub).__name__}")
    return {"name": name, "kind": kind, "source": source, "target": target, "target_do": [list(d) for d in target_do],
            "glyphs": [len(sa), len(sb)],
            "pairs": sorted(pairs), "out": out, "in": inn}


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        out = write("v5_transform_matching_typeset", [record(**c) for c in CASES], __file__)
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
