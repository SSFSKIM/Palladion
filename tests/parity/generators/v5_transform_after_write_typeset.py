"""Golden: Manim CE 0.20.1's morph of a written equation into one with more glyphs, frame
by frame (C3 V5; the runner and the golden's fields are `_v5_morph.py`'s, with `before`):
the owner's S10 and S13 shape, `Write(l1)`, then `TransformFromCopy(l1[4], l2[2],
path_arc=...)`, three glyphs of a part into five along an arc; and S08's line
(`tests/parity/transform/elastic.py:177`), `Write(kform)`, then `ReplacementTransform(kform,
karith)` of the whole equation at arc 0, eight glyphs into seventeen, so the first glyph is
repeated twice.

The morph repeats source glyphs as faded copies, so each end's paint enters its drawn
alpha, and the `Write` before it changed the source glyphs' fill opacity on the way to
their authored value. Each case also records `glyphs`, the glyph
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


KEC = "#6FCF8B"
# S08's line as the owner's scene has it (scenes.py:1552; elastic.py:177): sizes, colour, place, run times
S08 = [["new", "kform", "MathTex", r"K = \tfrac{1}{2} m v^2", {"color": {"color": KEC}, "font_size": 30}],
       ["do", "kform", "move_to", [[0.0, -2.95, 0.0]]],
       ["new", "karith", "MathTex", r"\tfrac{1}{2}(2)(3.0)^2 = 9.0\ \text{J}",
        {"color": {"color": KEC}, "font_size": 26}],
       ["do", "karith", "move_to", [[0.0, -2.95, 0.0]]],
       ["new", "w", "Write", "$kform", {"run_time": 2.0}],
       ["new", "f", "ReplacementTransform", "$kform", "$karith", {"run_time": 1.6}]]

CASES = [dict(name=f"Write, then a copy of three glyphs into five along an arc of {label}", steps=steps(arc),
              play="f", frames=30, before=["w"], after=["q"])
         for label, arc in (("pi / 2", float(np.pi / 2)), ("-pi / 3", float(-np.pi / 3)))] + \
    [dict(name="S08: Write, then the whole equation replaced by one of seventeen glyphs at arc 0", steps=S08,
          play="f", frames=48, before=["w"], after=["karith"])]
# each case's glyph counts (source, target) and, for S08, the first glyph repeated twice
GLYPHS = [[3, 5], [3, 5], [8, 17]]


def _index(m, glyphs) -> int:
    """`m`'s place among `glyphs`: itself, or the glyph it stands on (a copy, or a repeat)."""
    k = next((k for k, g in enumerate(glyphs) if g is m), None)
    if k is not None:
        return k
    c = m.get_center()
    d = [float(np.linalg.norm(g.get_center() - c)) for g in glyphs]
    k = int(np.argmin(d))
    if d[k] > 1e-6:
        sys.exit(f"an aligned member at {c} is none of the part's glyphs")
    return k


def pairing(case: dict) -> dict:
    """Each aligned pair's ends among the two parts' glyphs, in Manim's order.

    CE's `TransformFromCopy(p, q)` is `Transform(q, p)` run from its end: the drawn mobject
    is the target `q`, whose glyphs (the recorded units, in order) stand where `p`'s padded
    copy (`target_copy`, faded repeats added) puts them at the start. A `ReplacementTransform`
    draws its source, padded with the faded repeats, toward `target_copy`, a copy of the
    target. Either way a pair's source end is the source glyph it repeats, and its target
    end the target glyph it stands on (by centre: a copy, or a repeat, stands where its
    original does); each end is flagged where it is a faded copy (fill alpha 0)."""
    objs = run_program(case["steps"], Namespace(), manim.ManimColor, lambda step, v: None)
    _, _, kind, src, dst, *_ = case["steps"][-1]
    src, dst = src[1:], dst[1:]
    written = next(s for s in case["steps"] if s[:3] == ["new", "w", "Write"])[3][1:]
    sa, sb = objs[src].family_members_with_points(), objs[dst].family_members_with_points()
    anim = objs["f"]
    scene = manim.Scene()
    scene.add(objs[written])
    anim._setup_scene(scene)
    anim.begin()
    copy = kind == "TransformFromCopy"
    if anim.mobject is not objs[dst if copy else src]:
        sys.exit(f"{kind} no longer draws the mobject the pairing below reads: it reads the wrong ends")
    pairs = []
    # The drawn mobject's k-th member is the k-th pair (as recorded), and places it: the
    # target glyph itself (`TransformFromCopy`), or the source glyph or a repeat of it,
    # standing on its original (`ReplacementTransform`, shown at its start after `begin()`).
    # Each end's flag is read as Manim aligned it, before any frame: the Transform's own
    # start is `starting_mobject` (the drawn mobject copied after `align_data`, before
    # `begin()`'s `interpolate(0)`), its end `target_copy`; a `TransformFromCopy` runs from
    # its end. The drawn mobject is not read for a flag: after `begin()` a
    # `TransformFromCopy` shows it at its end, wearing the faded copies' paint.
    for m, a, b in zip(anim.mobject.family_members_with_points(), anim.starting_mobject.family_members_with_points(),
                       anim.target_copy.family_members_with_points(), strict=True):
        if copy:
            pairs.append([_index(b, sa), bool(b.get_fill_opacity() == 0), _index(m, sb), bool(a.get_fill_opacity() == 0)])
        else:
            pairs.append([_index(m, sa), bool(a.get_fill_opacity() == 0), _index(b, sb), bool(b.get_fill_opacity() == 0)])
    return {"glyphs": [len(sa), len(sb)], "pairs_at": pairs}


if __name__ == "__main__":
    import tempfile

    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        rows = [{**{k: v for k, v in record(**c).items() if k not in ("points", "after_points")}, **pairing(c)}
                for c in CASES]
        if [r["glyphs"] for r in rows] != GLYPHS:
            sys.exit(f"the glyph counts are not {GLYPHS}: {[r['glyphs'] for r in rows]}")
        first = [p[1] for p in rows[2]["pairs_at"] if p[0] == 0]
        if first != [False, True, True]:
            sys.exit(f"S08's first glyph is not repeated twice as faded copies: {rows[2]['pairs_at']}")
        print("S08 pairs_at:", rows[2]["pairs_at"])
        out = write("v5_transform_after_write_typeset", rows, __file__)
        print(f"{out.name}: {len(rows)} cases, {out.stat().st_size} bytes")
