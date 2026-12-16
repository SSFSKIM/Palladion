"""Writes of presence that the tree puts at one instant merge into one step (what ends, then
what begins; at an interval of length 0, the timeline's order), since two steps of one
property at one instant have no order the engine can take (AMBIGUOUS_PREDECESSOR). A play's
longest child of a fixed length ends where the play does: a morph's arrival at its end and a
removal of no length after the play are one instant (sweep: `self.remove(*mA.get_family())`
after the play that morphed the rows, as a `FadeOut(..., run_time=0)`). Fixed lengths alone
do not prove it: a pin or an `until` later in the tree can hold the play past its leaves, so
without a solve the merge needs a tree with neither (the solved route is `test_solve.py`'s)."""

from __future__ import annotations

import pytest

from palladion import Circle, FadeIn, FadeOut, ReplacementTransform, Square
from palladion.ir import schema_fb as fb
from palladion.timeline import Parallel, Scene, Sequential, Wait

from .wiremodel import Model

P = fb.PropertyId


def _scene(morph_run_time: float, removal_run_time: float = 0.0):
    a, t0, other = Square(), Square().shift((2.0, 0.0, 0.0)), Circle()
    t0.node.key = "t0"
    s = Scene(fps=30)
    s.add(a, other)
    s.timeline = Sequential(
        Parallel(ReplacementTransform(a, t0, run_time=morph_run_time), FadeOut(other, run_time=2.2)),
        FadeOut(t0, run_time=removal_run_time),
        Wait(1))
    return Model(s.to_wire())


def test_a_removal_of_no_length_after_a_play_merges_with_the_morphs_arrival() -> None:
    m = _scene(2.2)
    steps = m.clips(m.node("t0"), P.Visible)
    assert [c.end for c in steps] == [(0.0,)], steps  # one write: the removal, which comes after


@pytest.mark.parametrize("morph, removal", [(1.0, 0.0), (2.2, 0.5)])
def test_writes_at_other_instants_stay_two(morph, removal) -> None:
    """A morph shorter than the play ends before it; a removal with a length ends after the
    arrival: the arrival and the removal are two writes, in the timeline's order."""
    m = _scene(morph, removal)
    steps = m.clips(m.node("t0"), P.Visible)
    assert [c.end for c in steps] == [(1.0,), (0.0,)], steps


@pytest.mark.parametrize("held", [False, True])
def test_without_a_solve_only_a_tree_with_no_pin_or_until_ends_a_parallel_with_its_leaf(monkeypatch, windows_route,
                                                                                          held) -> None:
    """With no solve read, a later `until` (`FadeIn(a).until(3)`, which holds the Parallel of
    one-second fades to 2 s) leaves the leaf's end its own; with none, the longest fixed leaf
    ends where the Parallel does. (Here, with no solver, the scene-list model already puts the
    fades' clean-up on the Parallel itself; with a solve the leaf's end decides: `test_solve`.)"""
    from palladion.timeline import compile as C

    a, b = Square(), Circle()
    s = Scene(fps=30)
    s.add(a, b)
    out, back = FadeOut(a), FadeIn(a)
    if held:
        back.until(3)
    play = Parallel(out, FadeOut(b))
    s.timeline = Sequential(play, back, Wait(1))
    seen: dict = {}
    real = C.Compiler.presence

    def presence(self):
        seen["ends"] = self._ends_parallel(out, play)
        return real(self)

    monkeypatch.setattr(C.Compiler, "presence", presence)
    s.to_wire()
    assert seen["ends"] is (not held)
