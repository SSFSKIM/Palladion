"""The engine-free comparison of presence with Manim's lists (`listdiff`, C3 AD17 part 5) and
the ratchet over every recorded case the SDK can write.

Two hand rows of the scene-list record: one the SDK draws as Manim does at every play boundary,
and one where a replacement's source stays on Manim's list through a second group that holds it
(row9: `p` in `g` and `h`, `ReplacementTransform(p, t)`), which trunk takes off.

**The ratchet.** Every case is read (`listdiff.reading`) and compared with the committed list
(`listdiff_residue.json`: each case that does not match at every boundary, with why: refused by
the SDK, rejected by the engine, not laid out, or the boundaries that differ in presence and in
order, apart, and their causes). A case that matched and no longer does fails, and so does a
listed case whose reading is no longer its entry, one that now matches included: the list is
rewritten (`python -m palladion.timeline.tests.listdiff --engine <pld-ir>`) with the change
that moved it, and each move is checked against the pinned Manim's record it is read from.
The list is the solved route's; where the windows route (no solver) reads a case otherwise,
`listdiff_windows.json` holds that route's entry, and the ratchet is held on both.
Without the engine the cases the list names as rejected are not read; with it (`pld_ir`)
every case is built."""

from __future__ import annotations

from . import listdiff as LD
from .test_scenelist import CASES


def test_a_row_drawn_as_manim_draws_it_matches_at_every_boundary() -> None:
    got = LD.compare(CASES["row8"])
    assert [LD.kind_of(g, w) for _, _, _, w, g in got] == ["match"] * len(got)


def test_a_source_another_group_still_holds_is_a_difference_in_presence() -> None:
    """On the tree's presence: the model's arm, the default, draws `p` as Manim does
    (`test_listpresence`)."""
    from palladion.timeline.listpresence import TREE

    scene = LD.scene_of(CASES["row9"])
    (_, _, _, w0, g0), (_, kind, _, w, g) = LD.compare(CASES["row9"], scene, scene._to_wire(TREE))
    assert LD.kind_of(g0, w0) == "match"
    assert kind == "end" and LD.kind_of(g, w) == "presence" and "p" in w and "p" not in g


def test_manims_side_is_read_from_the_records_at_every_boundary() -> None:
    """Every boundary of every case the SDK builds takes Manim's drawn order from the pinned
    Manim's record (its `start` and last `after`), none from the model's replay."""
    sources: list = []
    for case in LD.cases().values():
        try:
            LD.compare(case, sources=sources)
        except Exception:  # noqa: BLE001 (refused or not laid out: the ratchet's entries)
            continue
    assert sources and set(sources) == {"record"}, sources.count("model")


def _ratchet(build=None) -> list:
    from palladion.timeline import solve

    listed = LD.listed(windows=solve.tool() is None)
    cases = LD.cases()
    assert set(listed) <= set(cases), sorted(set(listed) - set(cases))
    wrong = []
    for name, case in cases.items():
        want = listed.get(name)
        if build is None and want is not None and "rejected" in want:
            continue  # the engine's to read
        got = LD.reading(case, build)
        if got == want:
            continue
        why = "stopped matching" if want is None else "matches, still listed" if got is None else "changed"
        wrong.append((name, why, want, got))
    return wrong


def test_the_ratchet_holds_without_the_engine() -> None:
    wrong = _ratchet()
    assert not wrong, f"{len(wrong)} cases moved (rewrite the list with the change that moved them): {wrong[:10]}"


def test_the_ratchet_holds_on_the_windows_route(windows_route) -> None:
    """With the solver hidden every case is read as a bare checkout reads it: the list with
    the windows route's entries over it (`listdiff_windows.json`), so both routes stay pinned."""
    wrong = _ratchet()
    assert not wrong, f"{len(wrong)} cases moved (rewrite the list with the change that moved them): {wrong[:10]}"


def test_the_ratchet_holds_with_every_case_built(pld_ir) -> None:
    tmp = pld_ir.tmp

    def build(wire: bytes) -> bool:
        import subprocess

        (tmp / "case.wire").write_bytes(wire)
        return subprocess.run([pld_ir.exe, "build", str(tmp / "case.wire"), "-o", str(tmp / "case.pldn")],
                              capture_output=True).returncode == 0

    wrong = _ratchet(build)
    assert not wrong, f"{len(wrong)} cases moved (rewrite the list with the change that moved them): {wrong[:10]}"


# The tree's arm on the windows route: cases whose rank steps fall at instants the tree does not
# prove on distinct frames, which the build's solve puts on one frame, so the engine rejects the
# windows route's wire (no build has that wire: a build always has the solve, and on the solved
# route the steps are one). Since C3 AD17's stage C the default draws them by the scene-list
# model's arm, which builds them and draws Manim's record (the ratchet lists none of them);
# `test_the_ratchet_holds_on_the_windows_route_with_every_case_built` builds each on the tree's
# arm, where it stays rejected, and fails when one builds there.
RANK_UNSETTLED_ON_WINDOWS = {
    "own0108": "two rank steps of x0 on frame 60",
}  # own0259's rank steps are one step since the group's proved window is read (_edge_owner); it stays
# rejected on both routes for two presence writers of x0 on one frame, which the ratchet lists. own0063
# ("two rank steps of x3 on frame 121") left with shape A, which refuses it on every arm before any wire
# (REPLACED_SOURCE_REUSED: its TransformMatchingShapes takes a group its ReplacementTransform replaced),
# so no engine reads its steps; the ratchet lists it as refused


def test_the_ratchet_holds_on_the_windows_route_with_every_case_built(windows_route, pld_ir) -> None:
    """The windows route's list with every case built, so the cases the engine rejects there
    (`RANK_UNSETTLED_ON_WINDOWS` among them) stay pinned as rejected."""
    tmp = pld_ir.tmp

    def build(wire: bytes) -> bool:
        import subprocess

        (tmp / "case.wire").write_bytes(wire)
        return subprocess.run([pld_ir.exe, "build", str(tmp / "case.wire"), "-o", str(tmp / "case.pldn")],
                              capture_output=True).returncode == 0

    from palladion.timeline.listpresence import TREE

    listed, cases = LD.listed(windows=True), LD.cases()
    assert not any(n in listed for n in RANK_UNSETTLED_ON_WINDOWS), {n: listed.get(n) for n in RANK_UNSETTLED_ON_WINDOWS}
    on_tree = {n: LD.reading(cases[n], build, TREE) for n in RANK_UNSETTLED_ON_WINDOWS}
    assert all(r == {"rejected": True} for r in on_tree.values()), on_tree
    wrong = _ratchet(build)
    assert not wrong, f"{len(wrong)} cases moved (rewrite the list with the change that moved them): {wrong[:10]}"
