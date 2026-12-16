"""Writes of presence that the tree puts at one instant merge into one step (what ends, then
what begins; at an interval of length 0, the timeline's order), since two steps of one
property at one instant have no order the engine can take (AMBIGUOUS_PREDECESSOR). A play's
longest child of a fixed length ends where the play does: a morph's arrival at its end and a
removal of no length after the play are one instant (sweep: `self.remove(*mA.get_family())`
after the play that morphed the rows, as a `FadeOut(..., run_time=0)`)."""

from __future__ import annotations

import pytest

from palladion import Circle, FadeOut, ReplacementTransform, Square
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
