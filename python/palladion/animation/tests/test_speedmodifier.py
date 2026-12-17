"""Manim's `ChangeSpeed` against evaluation of the built package (`golden.py`), and
what it refuses."""

from __future__ import annotations

import pytest

from palladion import AnimationGroup, ChangeSpeed, Circle, Rotate, Scene, Sequential, Square, Succession, SpringTo
from palladion.rate import linear, smooth, there_and_back

from . import golden

CASES = golden.load("v5_speedmodifier")


def speedinfo(pairs) -> dict:  # the generator's `speedinfo`
    return {float(k): float(v) for k, v in pairs}


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra={"speedinfo": speedinfo})


def test_run_time_and_rate_are_manims_as_executed() -> None:
    """Manim's constructor: run time `scaled_total_time · anim.run_time`, where a speed
    ramps linearly between nodes (each segment takes `2 / (v0 + v1)` of its share); the
    speeds at 0 and 1 default to 1 and the last one given; the rate function is the held
    animation's unless given."""
    sq = Square()
    cs = ChangeSpeed(Rotate(sq, run_time=1.5), {0.25: 2, 0.75: 0.5})
    assert cs.run_time == 1.0666666666666667 * 1.5
    assert cs.rate_func is smooth and cs.lag_ratio == 0
    info = {0.5: 0, 1: 1}
    ChangeSpeed(Rotate(sq), info)
    assert info == {0.5: 0, 1: 1}, "the author's dict is not filled in (Manim adds 0 and 1 to it)"
    assert ChangeSpeed(Rotate(sq), {1: 0}, rate_func=linear).rate_func is linear


def test_the_held_animation_is_its_own_and_the_authors_is_unchanged() -> None:
    sq = Square()
    r = Rotate(sq, rate_func=there_and_back)
    cs = ChangeSpeed(r, {0.5: 0.5})
    assert r.rate_func is there_and_back and cs.anim is not r
    assert cs.rate_func is there_and_back
    assert cs.mobjects == r.mobjects


def test_add_updater_is_refused_and_its_remedy_builds() -> None:
    """Manim's `ChangeSpeed.add_updater` wraps an updater that takes `dt` so it gets the
    remapped step while a ChangeSpeed plays; no step is rescaled here, and the remedy, the
    plain `add_updater`, steps by the frame time."""
    with pytest.raises(NotImplementedError, match=r"^ChangeSpeed\.add_updater .*\(`dt`\).* rescales no updater's "
                                                  r"step\. Attach it with mobject\.add_updater\(update_function\), "
                                                  r"which steps it by the scene's frame time\.$"):
        ChangeSpeed.add_updater(Square(), lambda m, dt: m.shift((dt, 0, 0)))
    c, sq = Circle(), Square()
    sq.add_updater(lambda m, dt: m.shift((dt, 0, 0)))
    s = Scene()
    s.add(c, sq)
    s.timeline = Sequential(ChangeSpeed(Rotate(c, run_time=1.0), speedinfo={0.0: 1.0, 1.0: 2.0}))
    s.to_wire()


def test_a_group_holding_a_succession_is_the_kernels_refusal() -> None:
    """The compile plays the held group in the ChangeSpeed's place (`_stands_for`), with
    the remapped rate function: a held Succession alone equals Manim (the golden), and an
    `AnimationGroup` holding one under a rate other than linear is the kernel's refusal,
    as it is without a ChangeSpeed (Manim's frame sampling decides its hand-offs)."""
    a, b = Square(), Circle()
    scene = Scene()
    scene.add(a, b)
    scene.timeline = Sequential(ChangeSpeed(AnimationGroup(Rotate(a), Succession(Rotate(b), Rotate(a))),
                                            {0.5: 0.5}))
    with pytest.raises(NotImplementedError, match=r"AnimationGroup with a Succession.*a rate function other than "
                                                  r"linear.*left to Manim's frame sampling"):
        scene.to_wire()


def test_a_held_spring_is_refused() -> None:
    with pytest.raises(TypeError, match=r"ChangeSpeed cannot hold SpringTo"):
        ChangeSpeed(SpringTo(Square(), (1, 0), stiffness=10, damping=2, run_time=1), {0.5: 0.5})


def test_a_segment_whose_speeds_sum_to_zero_is_refused() -> None:
    """Manim divides by the sum of a segment's two speeds (ZeroDivisionError)."""
    with pytest.raises(ValueError, match=r"speeds 0 and 0"):
        ChangeSpeed(Rotate(Square()), {0: 0, 1: 0})


def test_two_change_speeds_in_one_timeline_build() -> None:
    """Manim asserts that only one ChangeSpeed with `affects_speed_updaters` exists
    unplayed at a time (a class flag set at construction, cleared by `finish`); here
    animations are values, and the flag steers nothing (no updater takes a step)."""
    sq = Square()
    scene = Scene()
    scene.add(sq)
    # rate_func=linear: under the held Rotate's smooth these profiles land short of 1 and the release
    # draws them back at their start (CHANGE_SPEED_TRUNCATED, test_change_speed_truncated.py)
    scene.timeline = Sequential(ChangeSpeed(Rotate(sq), {0.5: 0.5}, rate_func=linear),
                                ChangeSpeed(Rotate(sq), {0.5: 2}, rate_func=linear))
    scene.to_wire()


def test_a_change_speed_is_a_member_of_a_group() -> None:
    a, b = Square(), Circle()
    scene = Scene()
    scene.add(a, b)
    scene.timeline = Sequential(AnimationGroup(ChangeSpeed(Rotate(a), {0.5: 0.5}), Rotate(b), lag_ratio=0.5))
    scene.to_wire()


def test_the_held_copy_is_set_up_at_the_scenes_own_hand_over() -> None:
    """The kernel's hand-over reaches the held animation through `animations` and sets it
    up; a copy of the ChangeSpeed holds a copy of it (`_hold`), set up at its own
    hand-over."""
    sq = Square()
    scene = Scene()
    scene.add(sq)
    held = ChangeSpeed(Rotate(sq), {0.5: 2}, rate_func=linear)  # lands where the release does (as above)
    scene.timeline = Sequential(held)
    scene.to_wire()
    again = held.copy()
    assert again.anim is not held.anim and type(again.anim) is type(held.anim)
    with pytest.raises(RuntimeError, match="before the hand-over asked its _prepare"):
        again.anim.changes()
    scene.timeline = Sequential(again)
    scene.to_wire()


def test_a_keyword_the_class_sets_itself_raises_manims_type_error() -> None:
    """Manim's constructor passes `run_time` and `rate_func` itself, and the rest of its
    keywords on."""
    with pytest.raises(TypeError, match="multiple values"):
        ChangeSpeed(Rotate(Square()), {0.5: 2}, run_time=2)
    assert ChangeSpeed(Rotate(Square()), {0.5: 2}, remover=True).remover
