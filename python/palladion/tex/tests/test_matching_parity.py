"""Stage 1 of matching is the pinned Manim's `TransformMatchingTex` (C3 AD10; V6 M4).

Golden `tests/parity/goldens/tex_matching.json`, made by
`tests/parity/generators/tex_matching.py` on Manim CE 0.20.1: per case each side's
parts (their keys and glyph counts) and which glyph goes to which as drawn. Each side
is composed here as a structure with those glyphs per part, in order, and matched by
part keys only (`trees=False`), as an equation from Manim's own TeX run would be.
"""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from palladion.tex.matching import MatchSide, match_tex
from palladion.tex.structure import Item, Structure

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
