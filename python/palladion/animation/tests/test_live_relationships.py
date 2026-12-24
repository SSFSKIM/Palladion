"""The native timeline: effects compose over a live binding, unless deliberately held."""

import pytest

from palladion import (RIGHT, UP, Create, Dot, FadeIn, FadeOut, GrowFromCenter, Indicate, Rotate, ScaleInPlace, VGroup,
                       ValueTracker, Wiggle)
from palladion.rate import linear
from palladion.timeline import AnimationGroup, LaggedStart, Parallel, Scene, Sequential, Succession, Wait

from .golden import Evaluated

EFFECTS = {
    "fade": lambda dot: FadeIn(dot, rate_func=linear),
    "create": lambda dot: Create(dot, rate_func=linear),
    "indicate": Indicate,
    "grow": GrowFromCenter,
    "scale": lambda dot: ScaleInPlace(dot, 2),
    "rotate": Rotate,
    "identity": lambda d: d.animate.scale(1),
    "builder scale": lambda d: d.animate.scale(2),
    "builder turn": lambda d: d.animate.rotate(1),
    "builder chain": lambda d: AnimationGroup(d.animate.scale(2).rotate(1).set_fill(opacity=0.4)),
    "wiggle": lambda dot: Wiggle(dot, run_time=1),
    "shifted fade": lambda dot: FadeIn(dot, shift=(0, 1, 0), rate_func=linear),
    "unsuspended shifted fade": lambda dot: FadeIn(dot, shift=(0, 1, 0), rate_func=linear,
                                                  suspend_mobject_updating=False),
    "nested group": lambda dot: LaggedStart(Wait(0.5), AnimationGroup(Indicate(VGroup(dot), run_time=0.5)),
                                            lag_ratio=1),
}


def moving_dot(effect):
    t = ValueTracker(0)
    dot = Dot(key="dot")
    dot.node.translation = (t.value, 0.0, 0.0)
    s = Scene(fps=30)
    s.add(dot)
    s.timeline = Sequential(Parallel(effect(dot), t.animate(rate_func=linear).set_value(2)), Wait(0.1))
    return s


@pytest.mark.parametrize("effect", EFFECTS)
def test_an_entrance_or_accent_follows_through_the_whole_play(effect, pld_ir, tmp_path):
    ev = Evaluated(pld_ir, moving_dot(EFFECTS[effect]), tmp_path)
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
    s = Scene(fps=30)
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
    s = Scene(fps=30)
    s.add(leader, follower)
    s.timeline = Sequential(leader.animate.shift((1, 0, 0)),
                            Parallel(Indicate(follower), leader.animate(rate_func=linear).shift((2, 0, 0))),
                            Wait(0.1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for k in (30, 31, 45, 59, 60):
        assert ev.prop("follower", "translation", k)[0] == pytest.approx(1 + (k - 30) / 15)


@pytest.mark.parametrize("effect", [
    lambda d: Parallel(FadeIn(d, suspend_mobject_updating=True), Indicate(d)),
    lambda d: Parallel(ScaleInPlace(d, 1), AnimationGroup(Wait(1), group=d, suspend_mobject_updating=True)),
    lambda d: AnimationGroup(FadeIn(d, suspend_mobject_updating=True), d.animate.scale(2)),
], ids=["held sibling", "held group beside writer", "held member beside builder"])
def test_an_explicit_hold_supplies_the_base_for_a_local_effect(effect, pld_ir, tmp_path):
    ev = Evaluated(pld_ir, moving_dot(effect), tmp_path)
    for k in (1, 15, 29, 30):
        assert ev.prop("dot", "translation", k)[0] == (0 if k < 30 else 2)


def test_a_hold_and_an_offset_with_partly_overlapping_windows_are_named():
    s = moving_dot(lambda d: Parallel(FadeIn(d, run_time=0.5, suspend_mobject_updating=True), Indicate(d)))
    with pytest.raises(NotImplementedError, match="translation.*FadeIn.*Sequential"):
        s.to_wire()


@pytest.mark.parametrize("effect, there", [
    (lambda d: FadeOut(d, target_position=(4, 0, 0), rate_func=linear), lambda u: u),
    (lambda d: FadeIn(d, target_position=(4, 0, 0), rate_func=linear), lambda u: 1 - u),
], ids=["fade to", "fade from"])
def test_a_fade_to_a_fixed_place_goes_between_that_and_the_live_one(effect, there, pld_ir, tmp_path):
    ev = Evaluated(pld_ir, moving_dot(effect), tmp_path)
    for k in (0, 15, 29):
        live = 2 * k / 30
        assert ev.prop("dot", "translation", k)[0] == pytest.approx(live + there(k / 30) * (4 - live))
    assert ev.prop("dot", "translation", 30)[0] == 2


@pytest.mark.parametrize("local", [True, False])
def test_a_local_pivot_travels_but_a_fixed_pivot_maps_the_live_point(pld_ir, tmp_path, local):
    def effect(d):
        a = d.animate(rate_func=linear)
        return a.scale(2).shift((5, 0, 0)) if local else a.scale(2, about_point=(3, 0, 0))

    ev = Evaluated(pld_ir, moving_dot(effect), tmp_path)
    for k in range(31):
        u = k / 30
        expected = 2*u + 5*u if local else 3 + (1+u)*(2*u - 3)
        assert ev.prop("dot", "translation", k)[0] == pytest.approx(expected)


@pytest.mark.parametrize("pivot", ["scale_about_point", "rotate_about_point"])
def test_a_wiggle_with_an_explicit_pivot_returns_to_the_live_point(pivot, pld_ir, tmp_path):
    ev = Evaluated(pld_ir, moving_dot(lambda d: Wiggle(d, run_time=1, **{pivot: (0, 0, 0)})), tmp_path)
    for k in (1, 14, 29, 30):
        x, y, _ = ev.prop("dot", "translation", k)
        # Its own centre stays on the tracker as it grows; a fixed point does not travel with it.
        grown = ev.prop("dot", "scale", k)[0] if pivot == "scale_about_point" else 1
        assert (x*x + y*y)**.5 == pytest.approx(k / 15 * grown)
    assert ev.prop("dot", "translation", 30) == pytest.approx([2, 0, 0])


@pytest.mark.parametrize("combine", [
    Parallel, AnimationGroup, lambda *a: AnimationGroup(*a, suspend_mobject_updating=False),
    lambda *a: AnimationGroup(AnimationGroup(a[0]), a[1]),
], ids=["parallel", "group", "unsuspended group", "nested"])
def test_a_default_fade_cannot_activate_an_unsuspended_position_writer(combine, pld_ir, tmp_path):
    def effect(d):
        return combine(d.animate(suspend_mobject_updating=False, rate_func=linear).shift((5, 0, 0)), FadeIn(d))

    ev = Evaluated(pld_ir, moving_dot(effect), tmp_path)
    for k in (1, 15, 29, 30):
        assert ev.prop("dot", "translation", k)[0] == pytest.approx(k / 15)


@pytest.mark.parametrize("moving, grouped", [(False, False), (True, False), (True, True)])
def test_a_suppressed_scale_cannot_move_the_dot_about_its_edge(moving, grouped, pld_ir, tmp_path):
    x, size = ValueTracker(0), ValueTracker(1)
    dot = Dot(key="dot", radius=1)
    if moving:
        dot.node.translation = (x.value, 0., 0.)
    dot.node.scale = (size.value, size.value, 1.)
    s = Scene(fps=30)
    s.add(dot)
    scale = dot.animate(suspend_mobject_updating=False).scale(2, about_edge=RIGHT)
    s.timeline = Sequential(Parallel(AnimationGroup(scale) if grouped else scale,
                                     x.animate(rate_func=linear).set_value(2),
                                     size.animate(rate_func=linear).set_value(3)), Wait(0.1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for k in (15, 29, 30):
        assert ev.prop("dot", "scale", k)[0] == pytest.approx(1 + k / 15)
        assert ev.prop("dot", "translation", k)[0] == pytest.approx(k / 15 if moving else 0)


def test_a_partial_affine_cannot_keep_a_pivot_computed_for_both_operations():
    dot = Dot(radius=1)
    dot.node.scale = (ValueTracker(1).value, 1., 1.)
    s = Scene(fps=30)
    s.add(dot)
    s.timeline = dot.animate(suspend_mobject_updating=False).scale(2, about_edge=RIGHT).rotate(1)
    with pytest.raises(NotImplementedError, match="pivot.*suspend_mobject_updating"):
        s.to_wire()


def test_a_group_hold_crossing_succession_requires_the_member_windows():
    with pytest.raises(NotImplementedError, match="Succession.*suspend_mobject_updating.*member"):
        moving_dot(lambda d: AnimationGroup(AnimationGroup(Succession(Wait(0.5), FadeIn(d, run_time=0.5))),
                                            suspend_mobject_updating=True)).to_wire()


@pytest.mark.parametrize("combine", [Parallel, AnimationGroup])
def test_only_a_real_hold_activates_the_unsuspended_writer(combine, pld_ir, tmp_path):
    def effect(d):
        return combine(d.animate(suspend_mobject_updating=False, rate_func=linear).shift((5, 0, 0)),
                       FadeIn(d, suspend_mobject_updating=True))

    ev = Evaluated(pld_ir, moving_dot(effect), tmp_path)
    assert ev.prop("dot", "translation", 15)[0] == pytest.approx(2.5)
    assert ev.prop("dot", "translation", 30)[0] == 2


def test_a_disjoint_sibling_hold_still_freezes_after_the_local_effect(pld_ir, tmp_path):
    def effect(d):
        return Parallel(Indicate(d, run_time=0.5),
                        Sequential(Wait(0.5), FadeIn(d, run_time=0.5, suspend_mobject_updating=True)))

    ev = Evaluated(pld_ir, moving_dot(effect), tmp_path)
    assert ev.prop("dot", "translation", 9)[0] == pytest.approx(0.6)
    assert ev.prop("dot", "translation", 24)[0] == 1
    assert ev.prop("dot", "translation", 30)[0] == 2


def test_an_accent_and_a_move_in_one_group_both_follow(pld_ir, tmp_path):
    ev = Evaluated(pld_ir, moving_dot(lambda d: AnimationGroup(Indicate(d), d.animate(rate_func=linear).shift((5, 0, 0)))),
                   tmp_path)
    for k in range(31):
        assert ev.prop("dot", "translation", k) == pytest.approx([7 * k / 30, 0, 0]), k
    assert ev.prop("dot", "scale", 15)[0] == pytest.approx(1.2)
