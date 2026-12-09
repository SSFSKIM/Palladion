"""Golden: which glyph goes to which in Manim CE 0.20.1's `TransformMatchingTex` (C3 AD10, V6's M4).

    PATH=/Library/TeX/texbin:$PATH ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/tex_matching.py

Needs LaTeX and dvisvgm, as the pinned release uses them. Each case is a pair of
`MathTex` argument lists composed here and the animation's options. Every glyph is
tagged with its part and its index in the part before the animation is built; the
animation is begun (which aligns the families) and each sub-animation's pairs are read
from its families. A case records each side's glyph count per part, and the pairing
as it is drawn:

- `pairs`: `{"s": [part, k] | null, "t": [part, k] | null, "appears", "vanishes",
  "fade"}`. `appears`: the source end is a faded copy (or a point); `vanishes`: the
  target end is; `fade`: the pair is a `FadeTransformPieces`', not a `Transform`'s. A
  pair faded at both ends draws nothing and is left out.
- `fade_out`, `fade_in`: the glyphs of the `FadeOut` and the `FadeIn`.
- `group_with_glyph`: `FadeTransformPieces` zipped a group with a glyph (its families
  differ in shape below the top level); such a zip is left out of `pairs`.

**What is drawn.** Sub-animations of the group can drive the same glyph (a `key_map`
key that is also a common key joins both the common `Transform` and the
`FadeTransformPieces`; its target key's source parts join the `Transform` and the
`FadeOut`). The group interpolates its animations in order, so the last one that holds
a glyph decides where it is drawn; a pair is kept only from that animation. The
generator checks this against Manim's own interpolation at the end of each case: a
kept source glyph ends on its target's centre, a faded-out glyph at opacity 0.

**Hash order.** Under `transform_mismatches` and `fade_transform_mismatches` the
release pairs leftover keys in the order a set of strings iterates, which follows
`PYTHONHASHSEED`. Such cases (`"seeds": true`) are run under seeds 0, 1, 2, ... in
subprocesses (without `-I`, which would drop the variable) until `QUIET` seeds in a
row add no new outcome (at most `MAX_SEEDS`), and record every distinct outcome,
sorted. A case where the release raises records `error`.
"""

from __future__ import annotations

import json
import logging
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from manim import FadeIn, FadeOut, MathTex, Transform, TransformMatchingTex  # noqa: E402
from manim.animation.transform import FadeTransformPieces  # noqa: E402

from _golden import f64, write  # noqa: E402

QUIET, MAX_SEEDS = 40, 400

CASES = [
    # Repeated keys: two parts merge into one, one splits into several.
    {"name": "merge", "source": ["x", "+", "x"], "target": ["2", "x"]},
    {"name": "reorder", "source": ["a", "+", "b", "+", "c"], "target": ["c", "+", "b", "+", "a"]},
    {"name": "split", "source": ["x", "+", "y"], "target": ["x", "+", "x", "+", "x"]},
    {"name": "split_parts", "source": ["ab", "=", "c"], "target": ["c", "=", "ab", "+", "ab", "+", "d"]},
    {"name": "merge_parts", "source": ["x^2", "+", "x^2", "+", "x^2"], "target": ["x^2", "=", "y"]},
    {"name": "two_to_three", "source": ["u", "u", "v"], "target": ["u", "u", "u"]},
    # {{ }} groups are parts; isolated substrings are not.
    {"name": "double_braces", "source": ["{{x}}^2 + {{y}}^2"], "target": ["{{y}}^2 + {{x}}^2"]},
    {"name": "isolation_is_not_a_part", "source": ["x + y"], "target": ["y + x"],
     "source_kwargs": {"substrings_to_isolate": ["x", "y"]}, "target_kwargs": {"substrings_to_isolate": ["x", "y"]}},
    {"name": "color_map_is_not_a_part", "source": ["a = b"], "target": ["b = a"],
     "source_kwargs": {"tex_to_color_map": {"a": "#ff0000"}}, "target_kwargs": {"tex_to_color_map": {"a": "#ff0000"}}},
    # key_map.
    {"name": "key_map", "source": ["a", "b"], "target": ["c", "d"], "options": {"key_map": {"a": "c"}}},
    {"name": "key_map_two", "source": ["a", "+", "b"], "target": ["c", "+", "d"],
     "options": {"key_map": {"a": "c", "b": "d"}}},
    {"name": "key_map_over_common", "source": ["a", "b"], "target": ["a", "b"], "options": {"key_map": {"a": "b"}}},
    {"name": "key_map_into_common", "source": ["c", "b"], "target": ["a", "b"], "options": {"key_map": {"c": "b"}}},
    {"name": "key_map_counts_differ", "source": ["ab", "c"], "target": ["d", "e"], "options": {"key_map": {"ab": "d"}}},
    {"name": "key_map_missing_key", "source": ["a", "b"], "target": ["c", "d"], "options": {"key_map": {"z": "c"}}},
    # What is left over.
    {"name": "mismatch_one_each", "source": ["ab", "="], "target": ["efg", "="],
     "options": {"transform_mismatches": True}},
    {"name": "mismatch_two_each", "source": ["ab", "=", "c"], "target": ["d", "=", "efg"],
     "options": {"transform_mismatches": True}, "seeds": True},
    {"name": "mismatch_three", "source": ["a", "b", "c"], "target": ["d", "e", "f"],
     "options": {"transform_mismatches": True}, "seeds": True},
    {"name": "mismatch_source_only", "source": ["a", "b"], "target": ["a"], "options": {"transform_mismatches": True}},
    # The order within a part decides a key_map between differently shaped strings:
    # TeX's output order, a fraction's bar between its arguments, a radical's index
    # before its sign, a sum's upper limit before the sign. Boxes recorded, so a test
    # can place its own glyphs on Manim's.
    {"name": "key_map_frac", "source": [r"\frac{a}{b}"], "target": ["xyz"],
     "options": {"key_map": {r"\frac{a}{b}": "xyz"}}, "boxes": True},
    {"name": "key_map_sqrt_index", "source": [r"\sqrt[3]{x}"], "target": ["wxyz"],
     "options": {"key_map": {r"\sqrt[3]{x}": "wxyz"}}, "boxes": True},
    {"name": "key_map_sum_limits", "source": [r"\sum_{i=1}^{n} i"], "target": ["abcdef"],
     "options": {"key_map": {r"\sum_{i=1}^{n} i": "abcdef"}}, "boxes": True},
    # A fraction in a part matched by its key: equal keys pair alike in any order.
    {"name": "frac_part_by_key", "source": [r"\frac{a}{b}", "+", "c"], "target": ["c", "+", r"\frac{a}{b}"]},
    {"name": "fade_in_only", "source": [r"\quad"], "target": ["a"]},
    {"name": "mismatch_empty_part", "source": [r"\quad", "x"], "target": ["a", "b"],
     "options": {"transform_mismatches": True}, "seeds": True},
    {"name": "fade_mismatch_one_each", "source": ["a", "="], "target": ["b", "="],
     "options": {"fade_transform_mismatches": True}},
    {"name": "fade_mismatch_three", "source": ["a", "b", "c"], "target": ["d", "e", "f"],
     "options": {"fade_transform_mismatches": True}, "seeds": True},
    {"name": "fade_mismatch_counts_differ", "source": ["ab"], "target": ["d", "e"],
     "options": {"fade_transform_mismatches": True}},
    {"name": "fade_mismatch_shapes_differ", "source": ["ab", "c"], "target": ["d", "ef"],
     "options": {"fade_transform_mismatches": True}, "seeds": True},
    {"name": "both_mismatch_options", "source": ["a", "="], "target": ["b", "="],
     "options": {"transform_mismatches": True, "fade_transform_mismatches": True}},
]


def tag(eq: MathTex, side: str) -> MathTex:
    for p, part in enumerate(eq.submobjects):
        for k, leaf in enumerate(part.family_members_with_points()):
            leaf._pld = (side, p, k)
    return eq


def part_boxes(eq) -> list:
    """Per part, its glyphs' boxes `(left, bottom, right, top)` in Manim's order."""
    return [f64([[float(g.get_left()[0]), float(g.get_bottom()[1]), float(g.get_right()[0]), float(g.get_top()[1])]
                 for g in part.family_members_with_points()]) for part in eq.submobjects]


def ref(m) -> list | None:
    t = getattr(m, "_pld", None)
    return None if t is None else [t[1], t[2]]


def faded(m) -> bool:
    return getattr(m, "_pld", None) is None or bool(m.get_fill_opacity() == 0)


def family_pairs(a, b) -> list:
    out = []
    for x, y in zip(a.get_family(), b.get_family(), strict=True):
        if x.has_points() or y.has_points():
            out.append((x, y))
    return out


def originals(m) -> set[int]:
    return {id(x) for x in m.family_members_with_points() if hasattr(x, "_pld")}


def run(case: dict) -> dict:
    s = tag(MathTex(*case["source"], **case.get("source_kwargs", {})), "s")
    t = tag(MathTex(*case["target"], **case.get("target_kwargs", {})), "t")
    rec = {"source_glyphs": [len(p.family_members_with_points()) for p in s.submobjects],
           **({"source_boxes": part_boxes(s), "target_boxes": part_boxes(t)} if case.get("boxes") else {}),
           "target_glyphs": [len(p.family_members_with_points()) for p in t.submobjects],
           "source_keys": [p.tex_string for p in s.submobjects], "target_keys": [p.tex_string for p in t.submobjects]}
    leaves = {id(x): x for x in s.family_members_with_points()}
    try:
        tmt = TransformMatchingTex(s, t, **case.get("options", {}))
        anims = list(tmt.animations)
        # Which animation drives each source glyph: the last one that holds it.
        owner = {}
        for i, a in enumerate(anims):
            holder = a.mobject[0] if isinstance(a, FadeTransformPieces) else a.mobject
            for k in originals(holder):
                owner[k] = i
        tmt.begin()
    except ValueError as e:
        rec["error"] = f"ValueError: {e}"
        return rec
    by_tag = {tuple(leaves[k]._pld): o for k, o in owner.items() if k in leaves}
    original = {tuple(x._pld): x for x in leaves.values()}
    pairs, fade_out, fade_in, fade_in_copies = [], [], [], []
    kept_end: dict[int, list] = {}
    for i, a in enumerate(anims):
        if isinstance(a, FadeTransformPieces):
            # The start holds the aligned source; the end holds the target before it is
            # ghosted (the start's target and the end's source are set to opacity 0).
            got, fade = family_pairs(a.starting_mobject[0], a.ending_mobject[1]), True
        elif isinstance(a, FadeOut):
            fade_out.extend(ref(m) for m in a.mobject.family_members_with_points() if owner.get(id(m)) == i)
            continue
        elif isinstance(a, FadeIn):
            fade_in.extend(ref(m) for m in a.mobject.family_members_with_points())
            fade_in_copies.extend(a.mobject.family_members_with_points())  # what is drawn
            continue
        elif isinstance(a, Transform):
            got, fade = family_pairs(a.mobject, a.target_copy), False
        else:
            raise TypeError(type(a).__name__)
        for x, y in got:
            if x.has_points() != y.has_points():
                rec["group_with_glyph"] = True  # FadeTransformPieces zipped a group with a glyph
                continue
            # A faded copy carries the tag of what it copies and goes with that glyph's owner.
            tx = getattr(x, "_pld", None)
            if tx is not None and by_tag.get(tuple(tx), i) != i:
                continue
            gs, gt = faded(x), faded(y)
            if gs and gt:
                continue
            pairs.append({"s": ref(x), "t": ref(y), "appears": gs, "vanishes": gt, "fade": fade})
            if not gs and tx is not None and hasattr(y, "_pld"):
                # FadeTransformPieces holds copies: the glyph drawn is the original.
                kept_end.setdefault(id(original[tuple(tx)]), []).append(y)
    if check(tmt, leaves, kept_end, fade_out, fade_in_copies, t) == 0 and (pairs or fade_out or fade_in):
        raise AssertionError(f"case {case['name']}: nothing it pairs or fades was checked")
    rec.update(pairs=sorted(pairs, key=_order), fade_out=sorted(fade_out), fade_in=sorted(fade_in))
    return rec


def _order(p: dict) -> tuple:
    return (p["s"] or [-1, -1], p["t"] or [-1, -1], p["appears"], p["vanishes"], p["fade"])


def check(tmt, leaves, kept_end, fade_out, fade_in_copies, t) -> int:
    """Manim's own interpolation at the end agrees with what is kept: a kept source glyph
    ends on the centre of one of its targets, a faded-out one at opacity 0, the drawn
    copy of a faded-in one on its glyph at its opacity. Returns how many glyphs it
    checked."""
    tmt.interpolate(1.0)
    tl = {tuple(x._pld): x for x in t.family_members_with_points()}
    for k, ends in kept_end.items():
        c = leaves[k].get_center()
        if not any(np.allclose(c, tl[tuple(y._pld)].get_center(), atol=1e-6) for y in ends):
            raise AssertionError(f"glyph {leaves[k]._pld} does not end on any kept target")
    by_ref = {tuple(ref(m)): m for m in leaves.values()}
    for p, k in fade_out:
        m = by_ref[(p, k)]
        if m.get_fill_opacity() > 1e-9:
            raise AssertionError(f"faded-out glyph {(p, k)} ends visible")
    for m in fade_in_copies:
        y = tl[tuple(m._pld)]
        if not (np.allclose(m.get_center(), y.get_center(), atol=1e-6)
                and abs(m.get_fill_opacity() - y.get_fill_opacity()) < 1e-9 and y.get_fill_opacity() > 0):
            raise AssertionError(f"faded-in glyph {m._pld} does not end on its glyph, visible")
    return len(kept_end) + len(fade_out) + len(fade_in_copies)


def outcome(rec: dict) -> dict:
    return {k: rec[k] for k in ("pairs", "fade_out", "fade_in", "error", "group_with_glyph") if k in rec}


def main() -> None:
    manim.logger.setLevel(logging.ERROR)
    if len(sys.argv) == 4 and sys.argv[1] == "--case":
        manim.config.media_dir = sys.argv[3]  # the parent's, so TeX runs once per string
        print(json.dumps(run(CASES[int(sys.argv[2])])))
        return
    cases = []
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        for i, case in enumerate(CASES):
            rec = run(case)
            out = {"name": case["name"], "source": case["source"], "target": case["target"],
                   "options": case.get("options", {}),
                   **{k: v for k, v in rec.items() if k not in ("pairs", "fade_out", "fade_in", "error", "group_with_glyph")}}
            if case.get("seeds"):
                seen, seed, quiet = [], 0, 0
                while quiet < QUIET and seed < MAX_SEEDS:
                    env = {**os.environ, "PYTHONHASHSEED": str(seed)}
                    got = subprocess.run([sys.executable, "-s", "-P", __file__, "--case", str(i), media], env=env,
                                         check=True, capture_output=True, text=True).stdout
                    o = outcome(json.loads(got.strip().splitlines()[-1]))
                    quiet = 0 if o not in seen else quiet + 1
                    if o not in seen:
                        seen.append(o)
                    seed += 1
                out["outcomes"] = sorted(seen, key=lambda o: json.dumps(o, sort_keys=True))
            else:
                out["outcomes"] = [outcome(rec)]
            cases.append(out)
    print(write("tex_matching", cases, __file__))


if __name__ == "__main__":
    main()
