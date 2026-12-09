"""An item that stands for what it holds (`Item._stands_for`, `played`): the compile and
presence treat a wrapper as a copy of the animation or group it holds, at the wrapper's
place, length and anchors, with the rate function the wrapper gives it; and the nodes an
item suspends are its own answer (`Animation._suspends_nodes`), so a wrapper that plays
what it holds suspends what that suspends."""

from __future__ import annotations

import pytest

from palladion import timeline as TL
from palladion.ir import schema_fb as fb
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.timeline.animation import Animation

from .test_animate import Played
from .test_composition import Write, subject
from .test_suspension import keyed, pair, releases

P = fb.PropertyId


class Stand(Animation):
    """A minimal wrapper: plays a copy of what it holds in its place, at its own run time,
    under `rate` (a speed change's shape, without its arithmetic)."""

    def __init__(self, anim, *, run_time, rate=linear, key=None):
        held = anim.copy()
        super().__init__(*held.mobjects, run_time=run_time, rate_func=linear, key=key)
        self.anim, self.rate = held, rate

    @property
    def animations(self) -> list:  # the hand-over reaches the held copy through it
        return [self.anim]

    def _stands_for(self):
        return self.anim

    def _stand_in_rate(self):
        return self.rate


def square(p):
    return p * p


def opacities(timeline, handles, frames: int) -> list:
    s = TL.Scene(fps=30)
    s.add(*handles)
    s.timeline = timeline
    pl = Played(s, "m1", "m2")
    return [[pl.model.value(pl.index(h), P.Opacity, k, pl.spans, unset=(1.0,))[0] for h in handles]
            for k in range(frames + 1)]


def members(x, y):
    return Write(x, 1, run_time=1, key="m1"), Write(y, 2, run_time=1, key="m2")


@pytest.mark.parametrize("rate", [linear, square])
def test_a_wrapper_of_a_succession_plays_it_at_its_own_length_and_rate(rate) -> None:
    x, y = subject("x"), subject("y")
    got = opacities(TL.Sequential(Stand(TL.Succession(*members(x, y)), run_time=2, rate=rate)), [x, y], 60)
    x, y = subject("x"), subject("y")
    want = opacities(TL.Sequential(TL.Succession(*members(x, y), run_time=2, rate_func=rate)), [x, y], 60)
    assert sum(got, []) == pytest.approx(sum(want, []))
    assert got[15][0] != pytest.approx(got[0][0]) and got[60] == pytest.approx([11.0, 21.0])


def test_a_pin_to_a_wrapper_is_a_pin_to_its_stand_in() -> None:
    x, y = subject("x"), subject("y")
    w = Stand(TL.Succession(*members(x, y)), run_time=2)
    after = Write(x, 5, run_time=1, key="after")
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Parallel(w, after.at(w.end))
    s.to_wire()  # the anchor names an item of the timeline


def test_a_wrapper_appears_once() -> None:
    x, y = subject("x"), subject("y")
    w = Stand(TL.Succession(*members(x, y)), run_time=2)
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Sequential(w, w)
    with pytest.raises(ValueError, match="appears twice"):
        s.to_wire()


class Delegate(Animation):
    """A wrapper that plays what it holds as one leaf (its changes) and suspends what that
    suspends: the kernel's answer, not a copy of the compile's rule."""

    def __init__(self, anim):
        super().__init__(*anim.mobjects, run_time=anim.run_time, rate_func=linear)
        self.anim = anim

    @property
    def animations(self) -> list:
        return [self.anim]

    def changes(self):
        return self.anim.changes()

    def _suspends_nodes(self) -> list:
        return self.anim._suspends_nodes()


def test_a_wrapper_suspends_what_it_holds_suspends() -> None:
    # an AnimationGroup given `group=` suspends that group, beyond its members' subjects
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    from palladion.mobject import VGroup

    held = TL.AnimationGroup(b.animate(rate_func=linear).shift(C.RIGHT), group=VGroup(a, b))
    s.timeline = TL.Sequential(keyed(Delegate(held), "d"))
    assert releases(s, a, P.Translation) == [True]  # `a` held over the play: its follow is suspended
