"""What the kernel builds for the group timings Manim leaves to its frame sampling (C3
AD5; V3's groups, `timeline/composition.py`), registered beside Manim's frames (golden
`v5_composition`): a group rate function that turns back or stops short of a member,
and a `Succession` whose lag ratio is not 1. Where the two agree the golden is compared
in evaluation of the built package; where they differ, the test pins what the kernel
does and measures Manim's frames, and its docstring states the difference.

Members animate different objects (a recorded move of `a`, a turn of `b`, a recorded
move of `c`, half a second each), so Manim's whole-object writes and the kernel's
per-property composition cannot differ for that reason.
"""

from __future__ import annotations

import numpy as np
import pytest

from palladion.timeline import Scene, Sequential, Wait

from . import golden

CASES = {c["name"]: c for c in golden.load("v5_composition")}
AGREE = ["AnimationGroup under a lag whose rate function turns back",
         "AnimationGroup whose rate function stops short of a member"]


def moved(case: dict) -> dict[str, np.ndarray]:
    """Per watched object, the farthest any of its control points is from where it stood
    before the play, at each recorded frame (Manim's `interpolate(k / frames)`, then the
    state its `finish()` leaves)."""
    out = {}
    for i, name in enumerate(case["watch"]):
        points = golden.decode(case["points"][i])
        out[name] = np.linalg.norm(points - points[0], axis=2).max(axis=1)
    return out


def build(case: dict) -> None:
    """The case's program on Palladion's classes, compiled as `golden.compare` places it."""
    objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
    scene = Scene(fps=case["fps"])
    scene.add(*[objs[n] for n in case["add"]])
    scene.timeline = Sequential(Wait(1 / case["fps"]), objs[case["play"]], Wait(1 / case["fps"]))
    scene.to_wire()


@pytest.mark.parametrize("name", AGREE)
def test_a_lagged_groups_rate_that_turns_back_or_stops_short_equals_manim(name, pld_ir, tmp_path) -> None:
    """An `AnimationGroup` asks every member at every frame at the group's time, clipped to
    the member's window (`AnimationGroup.interpolate`; a member it skips holds what it
    last wrote, which is that clip's value), and `finish()` ends every member, reached or
    not: the kernel's one clip per node and property, piecewise in the group's progress,
    is the same at every frame."""
    golden.compare(CASES[name], pld_ir, tmp_path)


def test_a_succession_whose_rate_turns_back_is_refused() -> None:
    """Manim moves a `Succession` on only forward (`interpolate` advances the active member
    while the group's time is past its end), so when the time turns back the members
    finished before it stay at their ends, and the member active at the turn runs back
    with the time to its start and holds there (`c`: a progress below 0 is clamped by
    Manim's rate functions, which are `unit_interval`'s), then jumps to its end at
    `finish()`. Which member is active at the turn depends on whether a frame samples the
    peak: one that does finishes the last member, and nothing runs back. The kernel
    refuses the case; the hand-offs of a rate function that decreases are not on the
    frame grid of one Sequential."""
    case = CASES["Succession whose rate function turns back"]
    m = moved(case)
    turn = case["frames"] // 2  # there_and_back turns at half the run
    assert np.allclose(m["a"][turn:], m["a"][-1]) and np.allclose(m["b"][turn:], m["b"][-1])
    assert m["c"][turn] == pytest.approx(1.5, abs=1e-3)  # at its end where the time turns
    assert np.all(m["c"][-12:-1] == 0) and m["c"][-1] == pytest.approx(1.5)  # back at its start, then finished
    with pytest.raises(NotImplementedError, match=r"a rate function that decreases leaves the members' hand-offs to "
                                                  r"Manim's frame sampling, which V5 registers"):
        build(case)


def test_a_succession_whose_rate_stops_short_is_refused_where_manim_has_the_lagged_groups_frames() -> None:
    """Manim never begins a member its rate function does not reach (`c`; `b` gets half
    way), and `finish()` then plays every member to its end, so the frame after the play
    shows all three finished. These are exactly the frames of the `AnimationGroup` with
    `lag_ratio=1` and the same rate function, which the kernel builds and which equal
    Manim's (`test_a_lagged_groups_rate_...`). The kernel refuses the `Succession`, and its
    message's rewrite, dropping the members never reached, would leave `c` where it
    started on that last frame, 1.5 units from where Manim's `finish()` puts it."""
    case = CASES["Succession whose rate function stops short of a member"]
    group = CASES["AnimationGroup whose rate function stops short of a member"]
    for i in range(len(case["watch"])):
        assert np.array_equal(golden.decode(case["points"][i]), golden.decode(group["points"][i]))
    m = moved(case)
    assert np.all(m["c"][:-1] == 0) and m["c"][-1] == pytest.approx(1.5)
    with pytest.raises(NotImplementedError, match=r"its rate function stops short of a member.*drop the members it "
                                                  r"never reaches"):
        build(case)


def test_a_succession_with_a_lag_ratio_other_than_1_is_refused() -> None:
    """Manim's `Succession(lag_ratio=0.5)` keeps one member active at a time: the next
    begins only when the one before has ended (not at its own lagged start), and then at
    the progress its lagged start gives it, so each later member jumps on its first frame
    to half way (`b` by 0.567 units, `c` by 0.876) and the whole runs the lagged total
    (1 s, not 1.5). The kernel refuses it at the constructor."""
    case = CASES["Succession with a lag ratio of one half"]
    assert case["run_time"] == 1.0
    m = moved(case)
    first_b, first_c = np.argmax(m["b"] > 0), np.argmax(m["c"] > 0)
    assert (first_b, first_c) == (15, 23)  # a ends at 0.5 s; b at 0.75 s, crossed at frame 23 (0.767 s)
    assert m["b"][first_b] == pytest.approx(0.567, abs=1e-3) and m["c"][first_c] == pytest.approx(0.876, abs=1e-3)
    with pytest.raises(NotImplementedError, match=r"Succession\(lag_ratio=0.5\): members that overlap are left to "
                                                  r"Manim's frame sampling, which V5 registers"):
        build(case)
