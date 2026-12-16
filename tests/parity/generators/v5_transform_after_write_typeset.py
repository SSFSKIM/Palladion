"""Golden: Manim CE 0.20.1's `TransformFromCopy` of a part of a written equation into a
part of another with more glyphs, along an arc (the owner's S10 and S13 shape: `Write(l1)`,
then `TransformFromCopy(l1[4], l2[2], path_arc=...)`), frame by frame (C3 V5; the runner
and the golden's fields are `_v5_morph.py`'s, with `before`).

Three glyphs into five: the morph repeats source glyphs as faded copies, so each end's
paint enters its drawn alpha, and the `Write` before it changed the source glyphs' fill
opacity on the way to their authored value. Each case also records `glyphs`, the glyph
counts of the two parts, and `pairs_at`, for each aligned pair in Manim's order, the index
of its source end among the source part's glyphs and of its target end among the target
part's (matched by centre after `begin()`: a repeated copy stands where its original
does), and whether each end is a faded copy (fill alpha 0 after `begin()`). Its glyph
outlines are LaTeX's, not the typesetting library's, so the points are not kept (`style`
and `after_style` are): a test compares the paint.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_after_write_typeset.py

Needs LaTeX and dvisvgm, as the pinned release's `MathTex` does.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import write  # noqa: E402
from _v5_morph import record  # noqa: E402
from programs import run as run_program  # noqa: E402

from _v5 import Namespace  # noqa: E402


def steps(arc: float) -> list:
    return [["new", "l1", "MathTex", "a", "+", "b", "=", "xyz"],
            ["new", "l2", "MathTex", "y", "=", "abcde"], ["do", "l2", "shift", [[0.0, -2.0, 0.0]]],
            ["let", "p", "l1", "__getitem__", [4]], ["let", "q", "l2", "__getitem__", [2]],
            ["new", "w", "Write", "$l1"],
            ["new", "f", "TransformFromCopy", "$p", "$q", {"path_arc": arc}]]


CASES = [dict(name=f"Write, then a copy of three glyphs into five along an arc of {label}", steps=steps(arc),
              play="f", frames=30, before=["w"], after=["q"])
         for label, arc in (("pi / 2", float(np.pi / 2)), ("-pi / 3", float(-np.pi / 3)))]


def _index(m, glyphs) -> int:
    c = m.get_center()
    d = [float(np.linalg.norm(g.get_center() - c)) for g in glyphs]
    k = int(np.argmin(d))
    if d[k] > 1e-6:
        sys.exit(f"an aligned member at {c} is none of the part's glyphs")
    return k


def pairing(case: dict) -> dict:
    """CE's `TransformFromCopy(p, q)` is `Transform(q, p)` run from its end: the drawn
    mobject is the target part `q`, whose glyphs (the recorded units, in order) stand where
    `p`'s padded copy (`target_copy`, faded repeats added) puts them at the start. A pair's
    target end is its own glyph of `q`; its source end is the glyph of `p` its copy repeats."""
    objs = run_program(case["steps"], Namespace(), manim.ManimColor, lambda step, v: None)
    sa, sb = objs["p"].family_members_with_points(), objs["q"].family_members_with_points()
    anim = objs["f"]
    scene = manim.Scene()
    scene.add(objs["l1"])
    anim._setup_scene(scene)
    anim.begin()
    if anim.mobject is not objs["q"]:
        sys.exit("TransformFromCopy no longer draws its target part: the pairing below reads the wrong ends")
    pairs = []
    for m, c in zip(anim.mobject.family_members_with_points(), anim.target_copy.family_members_with_points(),
                    strict=True):
        target = next(k for k, g in enumerate(sb) if g is m)
        pairs.append([_index(c, sa), bool(c.get_fill_opacity() == 0), target, False])
    return {"glyphs": [len(sa), len(sb)], "pairs_at": pairs}


if __name__ == "__main__":
    import tempfile

    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        rows = [{**{k: v for k, v in record(**c).items() if k not in ("points", "after_points")}, **pairing(c)}
                for c in CASES]
        if any(r["glyphs"] != [3, 5] for r in rows):
            sys.exit(f"the parts are not three glyphs and five: {[r['glyphs'] for r in rows]}")
        out = write("v5_transform_after_write_typeset", rows, __file__)
        print(f"{out.name}: {len(rows)} cases, {out.stat().st_size} bytes")
