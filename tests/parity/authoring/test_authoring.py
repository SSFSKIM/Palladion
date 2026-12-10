"""The authoring grid (C3 composite, V10): every animation class of `cells.CLASSES` applied to
every kind of subject of `recipe.KINDS`, built as an author's run builds it, against its line in
`outcomes.toml`. A cell that does worse than its line fails, naming the cell and its owner; one
that does better fails until the head flips its line; a gap that meets something else, at the
same rank, is reported in the run's summary and fails nothing."""
from __future__ import annotations

import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE)]
import authoring_cells as cells  # noqa: E402
import authoring_grid as grid  # noqa: E402
import recipe  # noqa: E402


@pytest.fixture(scope="module")
def observed(pld_ir):
    from palladion.client import default_daemon
    from palladion.glyphs.structure import typeset_tool

    if not default_daemon().exists() or typeset_tool() is None:
        pytest.fail("no palladiond or pld-typeset-corpus built: the grid builds through the daemon, measured by the tool")
    return grid.observe(pld_ir)


def test_the_record_holds_every_cell_and_only_those():
    want = {grid.cell_name(n, k) for n in cells.CLASSES for k in recipe.KINDS} | {grid.cell_name(grid.PROVIDER, w) for w in grid.SELECTS}
    assert set(grid.recorded()) == want


def test_the_release_refuses_the_cells_recorded_as_its_refusals_and_only_those():
    import json

    doc = json.loads(grid.GOLDEN.read_text())
    assert doc["recipe"] == grid.recipe_digest(), \
        "recipe.py changed since the golden was made: rerun tests/parity/generators/v10_authoring.py"
    golden = doc["cases"]
    assert {grid.cell_name(c["class"], c["kind"]) for c in golden} == {
        grid.cell_name(n, k) for n in cells.CLASSES for k in recipe.KINDS}, \
        "the golden's cells are not the grid's: rerun tests/parity/generators/v10_authoring.py"
    assert {k: r["manim"] for k, r in grid.recorded().items() if r["outcome"] == "manim"} == grid.manim_refuses()
    assert {k for k, r in grid.recorded().items() if r["outcome"] == "no-op"} <= grid.manim_still()


def test_no_cell_does_worse_or_better_than_its_line(observed):
    worse, better, moved = grid.compare(grid.recorded(), observed)
    grid.MOVED[:] = moved
    assert not worse and not better, "\n".join(
        ["worse than recorded:"] + worse + ["better than recorded:"] + better)


def test_the_comparison_orders_and_names(monkeypatch):
    rec = {"A x shape": {"outcome": "builds"}, "B x shape": {"outcome": "gap", "owner": "V6", "why": "w", "saw": "X"},
           "C x shape": {"outcome": "gap", "owner": "K9", "why": "w", "saw": "X"},
           "D x shape": {"outcome": "refused", "code": "MANIM_IDIOM"}}
    got = {"A x shape": {"outcome": "gap", "saw": "TypeError", "detail": "d"},
           "B x shape": {"outcome": "builds", "detail": "clips 2"},
           "C x shape": {"outcome": "gap", "saw": "Y", "detail": "d"},
           "D x shape": {"outcome": "refused", "code": "MANIM_IDIOM", "detail": "d"}}
    monkeypatch.setattr(grid, "class_owner", lambda name: "V5")
    worse, better, moved = grid.compare(rec, got)
    assert len(worse) == 1 and worse[0].startswith("A x shape") and "owner V5" in worse[0]
    assert len(better) == 1 and better[0].startswith("B x shape now builds") and "flip its line" in better[0]
    assert len(moved) == 1 and moved[0].startswith("C x shape") and "K9" in moved[0]


def test_a_cell_the_release_refuses_is_never_observed():
    worse, better, moved = grid.compare({"A x shape": {"outcome": "manim", "manim": "TypeError"}},
                                        {"A x shape": {"outcome": "builds", "detail": "changes 2"}})
    assert len(worse) == 1 and "golden" in worse[0] and not better and not moved


def test_a_no_op_that_starts_failing_falls_below_its_line_and_one_that_acts_is_reported():
    rec = {"A x shape": {"outcome": "no-op"}, "B x shape": {"outcome": "no-op"}}
    got = {"A x shape": {"outcome": "gap", "saw": "TypeError", "detail": "d"},
           "B x shape": {"outcome": "builds", "detail": "changes 2"}}
    worse, better, moved = grid.compare(rec, got)
    assert len(worse) == 1 and worse[0].startswith("A x shape") and not better
    assert len(moved) == 1 and moved[0].startswith("B x shape")


def test_a_node_put_on_screen_or_taken_off_is_not_an_effect():
    def frame(visible, opacity):
        return {"nodes": {"1": {"visible": visible, "opacity": opacity}}}

    assert grid.states_beyond_presence([frame("0x1p+0", "0x1p+0"), frame("0x0p+0", "0x1p+0")]) == 1

    def evaluated(visible, opacity):  # as `pld-ir evaluate` gives it: inherited and as a property
        return {"nodes": {"1": {"visible": visible, "opacity": opacity, "properties": {"visible": [visible]}}}}

    assert grid.states_beyond_presence([evaluated("0x1p+0", "0x1p+0"), evaluated("0x0p+0", "0x1p+0")]) == 1
    assert grid.states_beyond_presence([frame("0x1p+0", "0x1p+0"), frame("0x1p+0", "0x1p-1")]) == 2


def test_a_picture_leaves_out_entity_ids_and_rounds_to_a_thousandth():
    a = {"draws": [{"entity": 1, "transform": {"m": ["f32:3f800000", "f32:00000000"]}}]}
    b = {"draws": [{"entity": 9, "transform": {"m": ["f32:3f800001", "f32:80000000"]}}]}
    c = {"draws": [{"entity": 1, "transform": {"m": ["f32:3f800000", "f32:3c23d70a"]}}]}  # 0.01 off
    assert grid.picture(a) == grid.picture(b) != grid.picture(c)
