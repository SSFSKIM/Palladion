"""Presence from the scene-list model (C3 AD17, design M), stage A: the model runs in every
compile and draws nothing on the default path; on the model's arm (`arms.MODEL`, reachable
only from tests) it draws every scene it decides, and a scene with a stop is drawn by the
tree's presence throughout.

Proofs, over the recorded cases the SDK can write (`listdiff.cases`):

- the default wire of every case is byte-equal to its wire with the model never run
  (`arms.TREE_ONLY`): stage A changes no package;
- on the model's arm, a case with a stop anywhere is byte-equal to its tree-only wire (the
  fallback is per scene, the tree's code unchanged);
- on the model's arm, every case the model decides draws the pinned Manim's record at every
  play boundary `listdiff` reads (with the engine, every case is built: the ones its
  provisional order writer cannot build are listed, `PROVISIONAL`).

`provisional_z_rank`'s tests read as provisional: stage B replaces that writer.
"""

from __future__ import annotations

import subprocess

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import listpresence as LP

from . import arms as A
from . import listdiff as LD

# Cases the model decides whose model-arm wire the engine rejects: the provisional order
# writer's rank steps of one node at two edges that solve to one frame (stage C's writer must
# not make these), and own0680, which the tree refuses (an Indicate and a FadeTransform move one
# Dot at once) and the model's arm brings to the engine, which refuses the two clips.
PROVISIONAL = {"gen0478": "z_index", "own0601": "z_index", "own0643": "z_index", "own0768": "z_index",
               "own0680": "translation"}


def _wire(case, arm):
    return LD.scene_of(case)._to_wire(arm)  # one line: a wire holds its caller's line in sites


def _verdicts(case) -> LP.Verdicts:
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        real(self)
        got["v"] = self.model_verdicts

    PR.PresenceMixin.presence = presence
    try:
        LD.scene_of(case).to_wire()
    finally:
        PR.PresenceMixin.presence = real
    return got["v"]


@pytest.fixture(scope="module")
def built():
    """Every case's wire on each arm (None where the SDK refuses it), and the model's verdicts."""
    out = {}
    for name, case in LD.cases().items():
        try:
            tree = _wire(case, LP.TREE_ONLY)
        except Exception:  # noqa: BLE001 (refused: on every arm, below)
            out[name] = None
            continue
        out[name] = (tree, _wire(case, None), _wire(case, A.MODEL), _verdicts(case))
    return out


def test_the_default_wire_is_the_tree_only_wire_in_every_case(built) -> None:
    wires = [w for w in built.values() if w is not None]
    assert len(wires) >= 400
    assert [n for n, w in built.items() if w is not None and w[0] != w[1]] == []


def test_a_case_with_a_stop_is_drawn_by_the_tree_throughout(built) -> None:
    stopped = {n: w for n, w in built.items() if w is not None and w[3].stop is not None}
    assert len(stopped) >= 20
    assert [n for n, w in stopped.items() if w[2] != w[0]] == []


def test_every_case_the_model_decides_draws_manims_record_at_every_boundary(built) -> None:
    decided = [n for n, w in built.items() if w is not None and w[3].stop is None]
    assert len(decided) >= 350
    cases = LD.cases()
    wrong = {n: got for n in decided if (got := LD.reading(cases[n], arm=A.MODEL)) is not None}
    assert wrong == {}


def test_every_case_the_model_decides_builds_and_draws_manims_record(built, pld_ir) -> None:
    tmp = pld_ir.tmp

    def build(wire: bytes) -> bool:
        (tmp / "case.wire").write_bytes(wire)
        return subprocess.run([pld_ir.exe, "build", str(tmp / "case.wire"), "-o", str(tmp / "case.pldn")],
                              capture_output=True).returncode == 0

    import json

    cases = LD.cases()
    tree_rejected = {n for n, r in json.loads(LD.RESIDUE.read_text()).items() if "rejected" in r}
    decided = [n for n, w in built.items() if w is not None and w[3].stop is None]
    wrong = {}
    for n in decided:
        got = LD.reading(cases[n], build, A.MODEL)
        if got is None or got == {"rejected": True} and (n in PROVISIONAL or n in tree_rejected):
            continue  # Manim's record, or a case the engine rejects on the tree's arm too
        wrong[n] = got
    assert wrong == {}


def test_a_source_another_group_holds_is_drawn_by_the_model_as_manim_draws_it() -> None:
    """Row 9 (`p` in `g` and `h`, `ReplacementTransform(p, t)`, then `FadeOut(g)`): the tree
    takes `p` off at the end, Manim's list still draws it through `h`; the two arms' wires
    differ, so the wrong picture is the tree's."""
    case = LD.cases()["row9"]
    assert LD.reading(case) is not None and LD.reading(case, arm=A.MODEL) is None
    assert _wire(case, None) != _wire(case, A.MODEL)


# -- stops --------------------------------------------------------------------------------
def _stop_of(scene) -> str | None:
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        real(self)
        got["v"] = self.model_verdicts

    PR.PresenceMixin.presence = presence
    try:
        scene.to_wire()
    finally:
        PR.PresenceMixin.presence = real
    return got["v"].stop


class _Own(TL.Animation):
    """An animation written outside the SDK that declares what it brings on."""

    def introduces(self):
        return self.mobjects


def test_a_declaration_written_outside_the_sdk_is_a_stop() -> None:
    s = TL.Scene(fps=30)
    a = P.Square()
    s.timeline = TL.Sequential(_Own(a, run_time=1))
    assert _stop_of(s) == "_Own declares its own introduces"


def test_a_layout_call_is_a_stop() -> None:
    from palladion.layout import Flex

    a, x = P.Square(key="a"), P.Circle(key="x")
    anim = Flex(a, key="row").animate.add(x)
    assert "makes a layout call, which the model does not follow" in (LP._unported(anim) or "")


@pytest.mark.parametrize("name, stop", [("own0483", "the model stops: "), ("own0789", "two edits the timeline leaves "
                                                                                    "unordered reach one family")])
def test_where_manim_raises_or_unordered_edits_add_and_remove_one_family_the_model_stops(name, stop) -> None:
    v = _verdicts(LD.cases()[name])
    assert v.stop is not None and v.stop.startswith(stop), v.stop


def test_branches_the_tree_leaves_unordered_that_add_and_remove_nothing_in_common_do_not_stop() -> None:
    """A native shape: a long Wait beside a Sequential of fades and an anchored Indicate of
    another shape. Their adds are taken in authored order; nothing one adds the other
    removes, so the model decides it."""
    s = TL.Scene(fps=30)
    a, b, c = P.Square(), P.Circle(), P.Dot()
    s.add(c)
    s.timeline = TL.Parallel(TL.Wait(3), TL.Sequential(P.FadeIn(a), P.FadeOut(b)), P.Indicate(c).at(1.5))
    s.add(b)
    assert _stop_of(s) is None


# -- the provisional order writer (stage A; replaced in stage B) --------------------------------
def test_provisional_z_rank_refuses_an_expression_z_index() -> None:
    s = TL.Scene(fps=30)
    t = P.ValueTracker(0.0)
    a, b = P.Square(), P.Circle()
    a.node.z_index = t.value * 0 + 1
    s.add(t, a)
    s.timeline = TL.Sequential(P.FadeIn(b))
    s.to_wire()  # the default arm: one placement each, no rank written
    with pytest.raises(NotImplementedError, match="provisional writer of the model's paint order"):
        A.wire(s, A.MODEL)
