"""One ordering rule for a group's presence edges at one instant (C3 AD5): a member's
end is dealt among the group's clean-ups, in member order, only where it is the end of
the member the group cleans up and falls on the group's actual end; every other end
keeps the hand-off order it has where it happens. So an instant removal and a
re-introduction keep their order however the Successions around them nest or wrap,
and a clean-up reached through nesting still paints in member order."""

from __future__ import annotations

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation.tests.golden import Evaluated

from palladion.timeline.animation import Animation

from .test_composition import z_writes
from .wiremodel import Model


class CleanUp(Animation):
    """A clean-up's `scene.add` of a target on screen at its end, placing it on top
    (`test_composition.CleanUp`, with a run time of its own)."""

    def __init__(self, target, how, run_time=1, **kw):
        super().__init__(target, run_time=run_time, **kw)
        self.how = how

    def places_at_end(self):
        return [(self.mobjects[0], self.how)]


def _scene(timeline, *added, frame_clock=None):
    s = TL.Scene(fps=10, **({} if frame_clock is None else {"frame_clock": frame_clock}))
    s.add(*added)
    s.timeline = TL.Sequential(timeline, TL.Wait(0.5))
    return s


def _visible(pld_ir, tmp_path, name, timeline, d):
    ev = Evaluated(pld_ir.exe, _scene(timeline, d), tmp_path, name=name)
    return [bool(ev.visible("d", f)) for f in range(len(ev.frames))]


def _steps(d, form):
    """Wait(1), an instant FadeOut of d, Add(d), Wait(1): flat, or with the first two in a
    Succession of their own (its end a hand-off inside the outer one, not the group's end)."""
    if form == "nested":
        return [P.Succession(TL.Wait(1), P.FadeOut(d, run_time=0)), P.Add(d), TL.Wait(1)]
    return [TL.Wait(1), P.FadeOut(d, run_time=0), P.Add(d), TL.Wait(1)]


@pytest.mark.parametrize("form", ["flat", "nested"])
def test_an_instant_readd_after_a_nested_successions_end_keeps_its_order(pld_ir, tmp_path, form):
    """AnimationGroup(Succession(<steps>), Wait(2)): d stays on screen at the hand-off
    (frame 10) and throughout, as in the same steps in a Sequential beside the Wait."""
    d = P.Square(key="d")
    got = _visible(pld_ir, tmp_path, form, P.AnimationGroup(P.Succession(*_steps(d, form)), TL.Wait(2)), d)
    d2 = P.Square(key="d")
    ref = _visible(pld_ir, tmp_path, "ref", TL.Parallel(TL.Sequential(*_steps(d2, "flat")), TL.Wait(2)), d2)
    assert ref == [True] * len(ref)
    assert got[10] and got == ref


def test_an_instant_removal_and_readd_as_group_members_keep_their_order(pld_ir, tmp_path):
    """AnimationGroup(FadeOut(d, run_time=0), Add(d), Wait(1)): the instant members, each
    on a step of its own, end at the group's start, not its end, so d stays on screen as in
    the Parallel of the same members."""
    d = P.Square(key="d")
    got = _visible(pld_ir, tmp_path, "group",
                   P.AnimationGroup(P.FadeOut(d, run_time=0), P.Add(d), TL.Wait(1)), d)
    d2 = P.Square(key="d")
    ref = _visible(pld_ir, tmp_path, "ref", TL.Parallel(P.FadeOut(d2, run_time=0), P.Add(d2), TL.Wait(1)), d2)
    assert ref == [True] * len(ref)
    assert got == ref


@pytest.mark.parametrize("last", ["readd", "remove"])
def test_a_hand_off_at_the_groups_end_comes_before_the_clean_ups(pld_ir, tmp_path, last):
    """A Succession whose instant members fall on the group's end: a removal then a
    re-introduction leaves d on, a re-introduction then a removal (the Succession's own end,
    a clean-up) leaves it off, as the same steps in a Sequential beside the Wait."""
    def steps(d):
        tail = [P.FadeOut(d, run_time=0), P.Add(d)] if last == "readd" else [P.Add(d), P.FadeOut(d, run_time=0)]
        return [TL.Wait(2), *tail]

    d = P.Square(key="d")
    got = _visible(pld_ir, tmp_path, "group", P.AnimationGroup(P.Succession(*steps(d)), TL.Wait(2)), d)
    d2 = P.Square(key="d")
    ref = _visible(pld_ir, tmp_path, "ref", TL.Parallel(TL.Sequential(*steps(d2)), TL.Wait(2)), d2)
    assert got == ref
    assert ref[-1] is (last == "readd")


def _top(s, x, y) -> bool:
    """Whether x ends painted above y."""
    model = Model(s.to_wire())
    (x0, xs), (y0, ys) = z_writes(model, x), z_writes(model, y)
    return (xs[-1] if xs else x0) > (ys[-1] if ys else y0)


def _squares():
    from palladion.geometry import Square

    return Square(side_length=2, key="a"), Square(side_length=2, key="b").shift([0.5, 0.5, 0])


@pytest.mark.parametrize("wrap", ["succession", "nested_succession", "group_in_succession", "after_a_wait"])
@pytest.mark.parametrize("first", ["a", "b"])
def test_a_clean_up_reached_through_nesting_comes_in_member_order(wrap, first) -> None:
    """The group cleans its members up in member order, a nested Succession's last member's
    (or a group's inside it) where that Succession stands: the later one ends on top."""
    a, b = _squares()
    inner = {"succession": lambda: TL.Succession(CleanUp(b, "front")),
             "nested_succession": lambda: TL.Succession(TL.Succession(CleanUp(b, "front"))),
             "group_in_succession": lambda: TL.Succession(TL.AnimationGroup(CleanUp(b, "front"))),
             "after_a_wait": lambda: TL.Succession(TL.Wait(0.5), TL.Succession(CleanUp(b, "front", run_time=0.5)))}
    members = [CleanUp(a, "front"), inner[wrap]()]
    if first == "b":
        members.reverse()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.AnimationGroup(*members), TL.Wait(1))
    assert _top(s, "a", "b") is (first == "b")


def test_a_succession_ending_before_the_group_ends_is_not_one_of_its_clean_ups() -> None:
    """A Succession that ends half-way through the group places b there; a's clean-up at the
    group's end comes later and ends on top, whichever member comes first."""
    a, b = _squares()
    s = TL.Scene(fps=30)
    s.add(a, b)
    short = TL.Succession(CleanUp(b, "front", run_time=0.5))
    s.timeline = TL.Sequential(TL.AnimationGroup(CleanUp(a, "front"), short), TL.Wait(1))
    assert _top(s, "a", "b")
