"""PROTOTYPE (c3/v3-solve-proto, never a slot): the model ordered by the build's solve."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.timeline import Scene
from palladion.timeline import scenelist as SL
from palladion.timeline import solve_proto as SP


def _events(order, item):
    return {e.kind: e for e in order.events if e.play is not None and any(a.item is item for a in e.play.animations)}


def _before(order, a, b) -> bool:
    return bool(order.anc[b.index] >> a.index & 1)


def test_the_held_nested_group_is_ordered_as_the_build_places_it(pld_ir):
    """The read's shape: the build holds the inner Parallel, so D ends (30) before C begins
    (120); ordered by the solve, the model says so."""
    a, b, c, d, x = (P.FadeIn(m(), key=k) for m, k in
                     ((P.Square, "A"), (P.Circle, "B"), (P.Dot, "C"), (P.Star, "D"), (P.Triangle, "X")))
    x.at(5.0)
    s = Scene(fps=30)
    s.timeline = P.Sequential(P.Parallel(P.Sequential(P.Parallel(a, b), c), d), x)
    frames = SP.solved(s, pld_ir.exe)
    assert frames is not None
    with SP.direct(frames, s.timeline):
        order = SL._Order(SL.from_timeline(s.timeline, s.core.frame), 30.0)
    assert _before(order, _events(order, d)["end"], _events(order, c)["begin"])


def test_an_anchored_parallel_decides_as_its_unanchored_twin(pld_ir):
    """`FadeOut(c)` from 1 s to 2 s on one branch, `FadeIn(m)` pinned at 2.5 s on the other,
    then a replacement whose write depends on their order: refused by structure today, and
    decided by the solve as the same branches written with a wait (timed today) decide."""
    def build(pinned: bool):
        s_, b, c, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
        E, m = P.VGroup(s_, b), P.VGroup(b, c)
        back = P.FadeIn(m)
        if pinned:
            back.at(2.5)
            other = P.Sequential(back)
        else:
            other = P.Sequential(P.Wait(2.5), back)
        sc = Scene(fps=30)
        sc.add(m, E)
        rt = P.ReplacementTransform(s_, t)
        sc.timeline = P.Sequential(P.Parallel(P.Sequential(P.Wait(1), P.FadeOut(c)), other), rt)
        return sc, E, s_, b, t, m

    sc, E, s_, b, t, m = build(True)
    with pytest.raises(SL.OrderRefused):
        SL.run(SL.SceneList([m, E]), SL.from_timeline(sc.timeline, sc.core.frame))
    frames = SP.solved(sc, pld_ir.exe)
    with SP.direct(frames, sc.timeline):
        got = SL.run(SL.SceneList([m, E]), SL.from_timeline(sc.timeline, sc.core.frame))
    twin, E2, s2, b2, t2, m2 = build(False)
    want = SL.run(SL.SceneList([m2, E2]), SL.from_timeline(twin.timeline, twin.core.frame))
    for r, e in ((got, E), (want, E2)):
        [w] = r[-1].writes
        assert w.owner is None and r[-1].members(e)[1:] == (e is E and b or b2,)
    assert got[-1].members(E)[0] is s_ and want[-1].members(E2)[0] is s2  # the write went to the top level


@pytest.mark.parametrize("fade_out_first", [False, True])
def test_a_begin_pinned_on_a_siblings_end_frame_meets_the_shared_frame_check(pld_ir, fade_out_first):
    """The adversarial read's tie: `FadeIn(b)` pinned at 1 s begins on the frame `FadeOut(b)`
    ends, in two branches of a Parallel the tree cannot time (an anchor). Ordered by the solve,
    the one-frame check still holds: where the begin is authored first the model stops (Manim's
    plays give the clean-up first), as the unanchored twin does today; the other way it decides."""
    from palladion.timeline.tests.test_listpresence import _stop_of

    def build():
        s = Scene(fps=30)
        b = P.Circle()
        s.add(b)
        fade_in, fade_out = P.FadeIn(b, run_time=1).at(1.0), P.FadeOut(b, run_time=1)
        s.timeline = P.Parallel(*((fade_out, fade_in) if fade_out_first else (fade_in, fade_out)))
        return s

    assert (_stop_of(build()) or "").startswith("two edits with no proven order")  # today: untimed
    s = build()
    frames = SP.solved(s, pld_ir.exe)
    assert frames is not None
    with SP.using(frames):
        stop = _stop_of(s)
    if fade_out_first:
        assert stop is None
    else:
        assert (stop or "").startswith("on one frame the model takes a begin before an end")
