"""The engine-free comparison of presence with Manim's lists (`listdiff`, C3 AD17 part 5's
mechanism) on two hand rows of the scene-list record: one the SDK draws as Manim does at every
play boundary, and one where a replacement's source stays on Manim's list through a second
group that holds it (row9: `p` in `g` and `h`, `ReplacementTransform(p, t)`), which trunk takes
off. The ratchet over every case, with its committed list, is the head's later part."""

from __future__ import annotations

from .listdiff import compare, kind_of
from .test_scenelist import CASES


def test_a_row_drawn_as_manim_draws_it_matches_at_every_boundary() -> None:
    got = compare(CASES["row8"])
    assert [kind_of(g, w) for _, _, _, w, g in got] == ["match"] * len(got)


def test_a_source_another_group_still_holds_is_a_difference_in_presence() -> None:
    (_, _, _, w0, g0), (_, kind, _, w, g) = compare(CASES["row9"])
    assert kind_of(g0, w0) == "match"
    assert kind == "end" and kind_of(g, w) == "presence" and "p" in w and "p" not in g
