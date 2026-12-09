"""Stage 1 of matching is the pinned Manim's `TransformMatchingTex` (C3 AD10; V6 M4).

Golden `tests/parity/goldens/tex_matching.json`, made by
`tests/parity/generators/tex_matching.py` on Manim CE 0.20.1: per case each side's
parts (their keys and glyph counts) and which glyph goes to which as drawn. Each side
is composed here as a structure with those glyphs per part, in order, and matched by
part keys only (`trees=False`), as an equation from Manim's own TeX run would be.
"""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np

import pytest

from palladion.tex.matching import MatchSide, match_tex
from palladion.tex.structure import Item, Structure, SyntaxNode

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                     / "tex_matching.json").read_text())
CASES = {c["name"]: c for c in GOLDEN["cases"]}


def composed(keys: list[str], glyphs: list[int]) -> tuple[MatchSide, list[list[int]]]:
    """A side with `glyphs[p]` items in part `p`, in order; and where each glyph went."""
    items, where, parts = [], [], []
    for p, (key, n) in enumerate(zip(keys, glyphs, strict=True)):
        mine = []
        for k in range(n):
            mine.append(len(items))
            where.append([p, k])
            items.append(Item(source=None, node=None, ink=None, origin=(float(len(items)), 0.0)))
        parts.append((key, tuple(mine)))
    return MatchSide(Structure(tuple(items)), "", tuple(parts)), where


def ours(case: dict) -> dict:
    s, ws = composed(case["source_keys"], case["source_glyphs"])
    t, wt = composed(case["target_keys"], case["target_glyphs"])
    m = match_tex(s, t, trees=False, **case["options"])
    pairs = [{"s": None if p.source is None else ws[p.source], "t": None if p.target is None else wt[p.target],
              "appears": p.appears, "vanishes": p.vanishes, "fade": p.fade} for p in m.pairs]
    order = (lambda p: (p["s"] or [-1, -1], p["t"] or [-1, -1], p["appears"], p["vanishes"], p["fade"]))
    return {"pairs": sorted(pairs, key=order), "fade_out": sorted(ws[k] for k in m.fade_out),
            "fade_in": sorted(wt[k] for k in m.fade_in)}


def P(s, t, appears=False, vanishes=False, fade=False) -> dict:
    return {"s": s, "t": t, "appears": appears, "vanishes": vanishes, "fade": fade}


# Where the pinned release raises (FadeTransformPieces zips families strictly after
# aligning only their top level), the pieces are aligned as Transform aligns them.
WHERE_MANIM_RAISES = {
    "key_map_counts_differ": {"pairs": [P([0, 0], [0, 0], fade=True), P([0, 1], [0, 0], vanishes=True, fade=True)],
                              "fade_out": [[1, 0]], "fade_in": [[1, 0]]},
    # "ab" -> "d", "e": the one leftover key group is repeated for the second; a moves
    # onto d, b merges into it, and a copy of a becomes e.
    "fade_mismatch_counts_differ": {"pairs": [P([0, 0], [0, 0], fade=True), P([0, 0], [1, 0], appears=True, fade=True),
                                              P([0, 1], [0, 0], vanishes=True, fade=True)],
                                    "fade_out": [], "fade_in": []},
}

# Where the release pairs leftover keys in hash order, they pair here in part order.
IN_PART_ORDER = {
    # `\quad` has no glyph and stays a group: a grows from its point, x goes to b.
    "mismatch_empty_part": {"pairs": [P(None, [0, 0], appears=True), P([1, 0], [1, 0])],
                            "fade_out": [], "fade_in": []},
    # ab -> d (b merges into d) and c -> efg (c splits into three).
    "mismatch_two_each": {"pairs": [P([0, 0], [0, 0]), P([0, 1], [0, 0], vanishes=True), P([1, 0], [1, 0]),
                                    P([2, 0], [2, 0]), P([2, 0], [2, 1], appears=True), P([2, 0], [2, 2], appears=True)],
                          "fade_out": [], "fade_in": []},
    "mismatch_three": {"pairs": [P([0, 0], [0, 0]), P([1, 0], [1, 0]), P([2, 0], [2, 0])],
                       "fade_out": [], "fade_in": []},
    "fade_mismatch_three": {"pairs": [P([0, 0], [0, 0], fade=True), P([1, 0], [1, 0], fade=True),
                                      P([2, 0], [2, 0], fade=True)], "fade_out": [], "fade_in": []},
}


# Where the release's hash order pairs leftover keys whose shapes differ, its
# FadeTransformPieces zips a group with a glyph; here each pair of keys is aligned.
WHERE_MANIM_MISALIGNS = {
    "fade_mismatch_shapes_differ": {"pairs": [P([0, 0], [0, 0], fade=True), P([0, 1], [0, 0], vanishes=True, fade=True),
                                              P([1, 0], [1, 0], fade=True), P([1, 0], [1, 1], appears=True, fade=True)],
                                    "fade_out": [], "fade_in": []},
}


def test_the_golden_is_the_pinned_release() -> None:
    assert GOLDEN["manim"] == "0.20.1"
    assert GOLDEN["generator"] == "tests/parity/generators/tex_matching.py"
    assert set(WHERE_MANIM_RAISES) | set(IN_PART_ORDER) | set(WHERE_MANIM_MISALIGNS) <= set(CASES)


@pytest.mark.parametrize("name", sorted(set(CASES) - set(WHERE_MANIM_RAISES) - set(IN_PART_ORDER)
                                        - set(WHERE_MANIM_MISALIGNS)))
def test_stage_one_is_manims_pairing(name: str) -> None:
    case = CASES[name]
    assert len(case["outcomes"]) == 1 and "error" not in case["outcomes"][0]
    assert ours(case) == case["outcomes"][0]


@pytest.mark.parametrize("name", sorted(WHERE_MANIM_RAISES))
def test_where_manim_raises_the_pieces_are_aligned(name: str) -> None:
    case = CASES[name]
    assert [o.get("error", "")[:10] for o in case["outcomes"]] == ["ValueError"]
    assert ours(case) == WHERE_MANIM_RAISES[name]


@pytest.mark.parametrize("name", sorted(IN_PART_ORDER))
def test_leftover_keys_pair_in_part_order_which_is_one_of_manims_hash_orders(name: str) -> None:
    case = CASES[name]
    assert len(case["outcomes"]) > 1  # the release's pairing changes with PYTHONHASHSEED
    got = ours(case)
    assert got == IN_PART_ORDER[name]
    assert got in case["outcomes"]


@pytest.mark.parametrize("name", sorted(WHERE_MANIM_MISALIGNS))
def test_where_manim_misaligns_the_pieces_are_aligned(name: str) -> None:
    case = CASES[name]
    assert any(o.get("group_with_glyph") or "error" in o for o in case["outcomes"])
    assert ours(case) == WHERE_MANIM_MISALIGNS[name]


# -- the order within a part: TeX's, as Manim's -------------------------------------------------
# Structures of three stacked constructs as the typesetting library reports them (its
# tree, its items in its own order, their ink in em), recorded by hand: a fraction (its
# bar after both arguments), an indexed radical (the index first, then the sign and its
# bar on the command's node) and a display sum with limits (scripts nested on the sign).


def _st(nodes, items) -> Structure:
    return Structure(tuple(Item(source=src, node=n, ink=ink, origin=(ink[0], 0.0), rule=rule, glyph=g)
                           for n, src, ink, rule, g in items),
                     tuple(SyntaxNode(p, s, e, k) for p, s, e, k in nodes))


FRAC = _st(  # \frac{a}{b}
    [(None, 0, 11, "ScopeRoot"), (0, 0, 11, "ItemCmd"), (1, 0, 5, "ClauseCommandName"), (1, 5, 8, "ClauseArgument"),
     (3, 5, 8, "ItemCurly"), (4, 6, 7, "ItemText"), (5, 6, 7, "TokenWord"), (6, 6, 7, "Char"),
     (1, 8, 11, "ClauseArgument"), (8, 8, 11, "ItemCurly"), (9, 9, 10, "ItemText"), (10, 9, 10, "TokenWord"),
     (11, 9, 10, "Char")],
    [(7, (6, 7), (0.149, 0.666, 0.645, 1.119), False, 3550),
     (12, (9, 10), (0.199, -0.697, 0.627, 0.008), False, 3551),
     (1, (0, 11), (0.0, 0.230, 0.770, 0.270), True, None)])

SQRT3 = _st(  # \sqrt[3]{x}
    [(None, 0, 11, "ScopeRoot"), (0, 0, 11, "ItemCmd"), (1, 0, 5, "ClauseCommandName"), (1, 5, 8, "ClauseArgument"),
     (3, 5, 8, "ItemBracket"), (4, 5, 6, "TokenLBracket"), (4, 6, 7, "ItemText"), (6, 6, 7, "TokenWord"),
     (7, 6, 7, "Char"), (4, 7, 8, "TokenRBracket"), (1, 8, 11, "ClauseArgument"), (10, 8, 11, "ItemCurly"),
     (11, 9, 10, "ItemText"), (12, 9, 10, "TokenWord"), (13, 9, 10, "Char")],
    [(8, (6, 7), (0.318, 0.395, 0.578, 0.739), False, 5120),
     (1, (0, 11), (0.136, -0.191, 0.916, 0.810), False, 1001),
     (1, (0, 11), (0.896, 0.770, 1.467, 0.810), True, None),
     (14, (9, 10), (0.925, -0.011, 1.423, 0.442), False, 3572)])

SUM = _st(  # \sum_{i=1}^{n} i
    [(None, 0, 16, "ScopeRoot"), (0, 0, 14, "ItemAttachComponent"), (1, 0, 10, "ClauseArgument"),
     (2, 0, 10, "ItemAttachComponent"), (3, 0, 4, "ClauseArgument"), (4, 0, 4, "ItemCmd"),
     (5, 0, 4, "ClauseCommandName"), (3, 4, 5, "TokenUnderscore"), (3, 5, 10, "ItemCurly"), (8, 6, 9, "ItemText"),
     (9, 6, 9, "TokenWord"), (10, 6, 7, "Char"), (10, 7, 8, "Char"), (10, 8, 9, "Char"), (1, 10, 11, "TokenCaret"),
     (1, 11, 14, "ItemCurly"), (15, 12, 13, "ItemText"), (16, 12, 13, "TokenWord"), (17, 12, 13, "Char"),
     (0, 15, 16, "ItemText"), (19, 15, 16, "TokenWord"), (20, 15, 16, "Char")],
    [(5, (0, 4), (0.056, -0.450, 1.387, 0.950), False, 6872),
     (18, (12, 13), (0.508, 1.150, 0.936, 1.466), False, 5882),
     (11, (6, 7), (0.107, -1.089, 0.320, -0.618), False, 5877),
     (12, (7, 8), (0.432, -0.989, 0.898, -0.825), False, 8607),
     (13, (8, 9), (1.047, -1.082, 1.302, -0.617), False, 5486),
     (21, (15, 16), (1.640, -0.011, 1.904, 0.661), False, 3557)])

STACKED = {r"\frac{a}{b}": FRAC, r"\sqrt[3]{x}": SQRT3, r"\sum_{i=1}^{n} i": SUM}


def _boxes(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def _to_manim(st: Structure, part_boxes: list) -> dict[int, list[int]]:
    """Each of our items as Manim's [part, k], by the nearest centre of the normalised
    boxes (one part per side here); asserted one to one."""
    ours = np.array([st.items[k].ink for k in range(len(st.items))])
    theirs = _boxes(part_boxes[0])
    def norm(b):
        lo, hi = b[:, :2].min(axis=0), b[:, 2:].max(axis=0)
        c = (b[:, :2] + b[:, 2:]) / 2
        return (c - lo) / np.maximum(hi - lo, 1e-9)
    a, m = norm(ours), norm(theirs)
    got = {k: [0, int(np.argmin(((m - a[k]) ** 2).sum(axis=1)))] for k in range(len(ours))}
    assert sorted(v[1] for v in got.values()) == list(range(len(theirs)))
    return got


@pytest.mark.parametrize("name", ["key_map_frac", "key_map_sqrt_index", "key_map_sum_limits"])
def test_a_stacked_part_pairs_glyph_by_glyph_in_manims_order(name: str) -> None:
    # A key_map pairs a stacked construct with a flat run glyph by glyph, so the order
    # within the part decides the pairing: TeX's, as Manim's (the part is given here in
    # the library's order, as `Structure.items` holds it). Pairing in the library's
    # order would fail `key_map_frac` (bar after the denominator) and
    # `key_map_sum_limits` (the sign before its upper limit), not `key_map_sqrt_index`,
    # whose library order (index, sign, bar, x) is already Manim's: that case checks the
    # radical's alignment, and is no witness of the order.
    case = CASES[name]
    (s_tex,), (t_tex,) = case["source"], case["target"]
    st = STACKED[s_tex]
    s = MatchSide(st, s_tex, ((s_tex, tuple(range(len(st.items)))),))
    t = _run(t_tex)
    m = match_tex(s, t, **case["options"])
    ms, mt = _to_manim(s.structure, case["source_boxes"]), _to_manim(t.structure, case["target_boxes"])
    got = sorted(({"s": ms[p.source], "t": mt[p.target], "appears": p.appears, "vanishes": p.vanishes,
                   "fade": p.fade} for p in m.pairs), key=lambda p: (p["s"], p["t"]))
    assert len(case["outcomes"]) == 1
    assert {"pairs": got, "fade_out": [], "fade_in": []} == case["outcomes"][0]


def _run(text: str) -> MatchSide:
    """A run of letters as the library reports it: one ItemText, one TokenWord, a Char
    per letter, 0.5 em apart."""
    n = len(text)
    nodes = [SyntaxNode(None, 0, n, "ScopeRoot"), SyntaxNode(0, 0, n, "ItemText"), SyntaxNode(1, 0, n, "TokenWord")]
    items = []
    for k, c in enumerate(text):
        nodes.append(SyntaxNode(2, k, k + 1, "Char"))
        items.append(Item(source=(k, k + 1), node=3 + k, ink=(0.5 * k, 0.0, 0.5 * k + 0.4, 0.45),
                          origin=(0.5 * k, 0.0), glyph=ord(c)))
    return MatchSide(Structure(tuple(items), tuple(nodes)), text, ((text, tuple(range(n))),))
