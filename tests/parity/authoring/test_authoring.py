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
    unseen = [f"{k}: {g['uncompared']}" for k, g in sorted(observed.items()) if g.get("uncompared")]
    assert not worse and not better and not unseen, "\n".join(
        ["worse than recorded:"] + worse + ["better than recorded:"] + better +
        ["not observed (its draws differ from the still scene's, and its pixels could not be compared):"] + unseen)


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


def test_a_cell_at_its_place_only_in_pixels_reads_so_and_a_change_of_it_is_reported(tmp_path, monkeypatch):
    import record

    lines = [record.line("text", {"outcome": "builds", "by": "pixels"}), record.line("shape", {"outcome": "builds"})]
    (tmp_path / "outcomes.toml").write_text("[Write]\n" + "\n".join(lines) + "\n")
    monkeypatch.setattr(grid, "OUTCOMES", tmp_path / "outcomes.toml")
    rec = grid.recorded()
    assert rec == {"Write x text": {"outcome": "builds", "by": "pixels"}, "Write x shape": {"outcome": "builds"}}
    worse, better, moved = grid.compare(rec, {"Write x text": {"outcome": "builds", "detail": "d"},
                                              "Write x shape": {"outcome": "builds", "by": "pixels", "detail": "d"}})
    assert not worse and not better
    assert moved == ["Write x text: builds (at its place by its draws) where outcomes.toml records builds "
                     "(at its place in pixels). d",
                     "Write x shape: builds (at its place in pixels) where outcomes.toml records builds "
                     "(at its place by its draws). d"]


def test_a_gap_keeps_its_owner_only_while_it_meets_what_it_met():
    import record

    old = {"A x shape": {"outcome": "gap", "owner": "V5", "why": "the class is not on trunk", "saw": "NotExported"}}
    same = {"A x shape": {"outcome": "gap", "saw": "NotExported", "detail": "module 'palladion' has no attribute 'A'"}}
    other = {"A x shape": {"outcome": "gap", "saw": "TypeError", "detail": "A() takes no argument 'x'"}}
    assert record.gap_owned("A x shape", same, old, "V6")["why"] == "the class is not on trunk"
    got = record.gap_owned("A x shape", other, old, "V6")
    assert (got["owner"], got["why"]) == ("V6", "A() takes no argument 'x'")


def test_the_position_control_sees_one_picture_in_other_draws_and_not_a_shifted_one(pld_ir):
    from palladion.client import default_daemon
    from palladion.glyphs.structure import typeset_tool

    if not default_daemon().exists() or typeset_tool() is None:
        pytest.fail("no palladiond or pld-typeset-corpus built: the grid builds through the daemon, measured by the tool")

    def still(dx: float):
        ns = cells.namespace()
        _, roots, shown, _, roots2 = recipe.subjects_of(ns, "Write", "text")
        for r in roots:
            r.shift(dx * ns["RIGHT"])
        scene = cells.Scene(fps=30)
        scene.add(*recipe.added("Write", roots, shown, roots2, animated=False))
        scene.timeline = cells.Sequential(cells.Wait(1), cells.Wait(0.5))
        return scene

    with grid.daemon() as (runner, out, _):
        def last(scene):
            got, failed = grid._build(runner, out, scene, "t", pld_ir, floor=-1, placed=True)
            assert not failed, failed
            return got

        at_rest = last(still(0.0))
        assert grid.drawn_alike(pld_ir, at_rest, last(still(0.0))) == "structure"
        # draws that read differently and draw the same picture: the pixels decide
        assert grid.drawn_alike(pld_ir, dict(at_rest, picture="other draws"), at_rest) == "pixels"
        assert grid.drawn_alike(pld_ir, dict(last(still(0.02)), picture="other draws"), at_rest) is None  # ~1.4 px off
        assert grid.drawn_alike(pld_ir, last(still(0.02)), at_rest) is None
        # Write ends with the text where the still scene draws it, by either route
        assert grid.drawn_alike(pld_ir, last(cells.scene_for("Write", "text")), at_rest) in ("structure", "pixels")
        with pytest.raises(grid._Uncompared):  # an image that cannot be had is no verdict
            grid.drawn_alike(pld_ir, dict(at_rest, picture="other draws", package=b"no package"), at_rest)
