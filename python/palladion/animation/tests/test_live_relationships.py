"""The native timeline: effects compose over a live binding, unless deliberately held."""

import pytest

from palladion import (UP, Create, Dot, FadeIn, GrowFromCenter, Indicate, Rotate, ScaleInPlace, VGroup,
                       ValueTracker, Wiggle)
from palladion.rate import linear
from palladion.timeline import AnimationGroup, LaggedStart, Parallel, Scene, Sequential, Wait

from .golden import Evaluated

EFFECTS = {
    "fade": lambda dot: FadeIn(dot, rate_func=linear),
    "create": lambda dot: Create(dot, rate_func=linear),
    "indicate": Indicate,
    "grow": GrowFromCenter,
    "scale": lambda dot: ScaleInPlace(dot, 2),
    "rotate": Rotate,
    "wiggle": lambda dot: Wiggle(dot, run_time=1),
    "shifted fade": lambda dot: FadeIn(dot, shift=(0, 1, 0), rate_func=linear),
    "unsuspended shifted fade": lambda dot: FadeIn(dot, shift=(0, 1, 0), rate_func=linear,
                                                  suspend_mobject_updating=False),
    "nested group": lambda dot: LaggedStart(Wait(0.5), AnimationGroup(Indicate(VGroup(dot), run_time=0.5)),
                                            lag_ratio=1),
}


@pytest.mark.parametrize("effect", EFFECTS)
def test_an_entrance_or_accent_follows_through_the_whole_play(effect, pld_ir, tmp_path):
    t = ValueTracker(0)
    dot = Dot(key="dot")
    dot.node.translation = (t.value, 0.0, 0.0)
    s = Scene(fps=30, frame_clock="exact")
    s.add(dot)
    anim = EFFECTS[effect](dot)
    s.timeline = Sequential(Parallel(anim, t.animate(rate_func=linear).set_value(2)), Wait(0.1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for k in range(31):
        y = k / 30 - 1 if effect.endswith("shifted fade") else 0
        assert ev.prop("dot", "translation", k) == pytest.approx([2 * k / 30, y, 0]), k
    if effect == "fade":
        assert ev.prop("dot", "opacity", 15) == pytest.approx([0.5])
    if effect == "create":
        assert ev.prop("dot", "trim_end", 15) == pytest.approx([0.5])
    if effect == "indicate":
        assert ev.prop("dot", "scale", 15)[0] == pytest.approx(1.2)


def test_only_the_explicitly_held_member_stops_following_and_releases_at_the_join(pld_ir, tmp_path):
    t = ValueTracker(0)
    a, b = Dot(key="a"), Dot(key="b")
    a.node.translation = (t.value, 1.0, 0.0)
    b.node.translation = (t.value, -1.0, 0.0)
    s = Scene(fps=30, frame_clock="exact")
    s.add(a, b)
    s.timeline = Sequential(Parallel(AnimationGroup(FadeIn(a, suspend_mobject_updating=True), FadeIn(b)),
                                     t.animate(rate_func=linear).set_value(2)), Wait(0.1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for k in (1, 15, 29, 30, 31):
        assert ev.prop("a", "translation", k)[0] == (0 if k < 30 else 2)
        assert ev.prop("b", "translation", k)[0] == pytest.approx(min(2, 2 * k / 30))


def test_an_accent_travels_with_a_live_anchor_after_an_earlier_move(pld_ir, tmp_path):
    leader, follower = Dot(key="leader"), Dot(key="follower")
    follower.always.next_to(leader, UP)
    s = Scene(fps=30, frame_clock="exact")
    s.add(leader, follower)
    s.timeline = Sequential(leader.animate.shift((1, 0, 0)),
                            Parallel(Indicate(follower), leader.animate(rate_func=linear).shift((2, 0, 0))),
                            Wait(0.1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for k in (30, 31, 45, 59, 60):
        assert ev.prop("follower", "translation", k)[0] == pytest.approx(1 + (k - 30) / 15)
