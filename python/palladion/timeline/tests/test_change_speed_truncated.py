"""A ChangeSpeed whose remap the release truncates (CHANGE_SPEED_TRUNCATED), and one whose
remap this build cannot run as the release does (CHANGE_SPEED_UNPLACED).

Manim CE 0.20.1's ChangeSpeed remaps through `numpy.piecewise(self.rate_func(t), ...)`
(animation/speedmodifier.py:197-201), whose result keeps the type of the rate's value. Every
`unit_interval` rate gives the int 0 or 1 outside [0, 1] (utils/rate_functions.py:124-132),
linear included; `smooth` gives the int 1 from its `min(..., 1)` (:156-161) where its raw
value passes 1; `there_and_back_with_pause` gives the literal 1 over its pause (:222-227).
`get_sub_alpha` (animation/animation.py:384-391) passes `alpha * full_length - lower`
unclipped, and `finish` reads the remap at the int 1. So where a profile's last segment
gives 0.9999999999999999 at 1, the release draws the held animation back at its start.

`change_speed_truncated_manim.json` is the pinned release's record, written by its generator
beside it on palladion-cpu: per case, the run time, and the x of each square's centre before
the play, at each frame of the play (10 fps) and of a 0.5 s wait. `speedmodifier.executed`
runs the release's chain beside this build's remap; these tests hold its first value to the
record on every frame, its second to what this build draws, and the compile's refusal to the
samples where the two differ."""

import json
import warnings
from pathlib import Path

import numpy as np
import pytest

from palladion import (RIGHT, UP, AnimationGroup, ChangeSpeed, Circumscribe, Square, Succession, TransformFromCopy,
                       VGroup)
from palladion.animation import speedmodifier
from palladion.animation.speedmodifier import executed
from palladion.animation.tests import golden
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear, smooth, there_and_back, there_and_back_with_pause
from palladion.timeline import Scene
from palladion.timeline.clock_fallback import FrameClockWarning
from palladion.timeline.compile import _parts

RECORD = json.loads((Path(__file__).parent / "change_speed_truncated_manim.json").read_text())
assert RECORD["manim"] == "0.20.1" and RECORD["fps"] == 10
X = {name: case["x"] for name, case in RECORD["cases"].items()}
RUN = {name: case["run_time"] for name, case in RECORD["cases"].items()}
START, END = 0.3, 1.3


def _inner(a):
    return ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}, affects_speed_updaters=False)


CASES = {
    "smooth": lambda a: ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}),
    "remedy_linear": lambda a: ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}, rate_func=linear),
    "held_linear": lambda a: ChangeSpeed(a.animate(rate_func=linear).shift(RIGHT), speedinfo={0.5: 2}),
    "set_after_linear": lambda a: ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}).set_rate_func(linear),
    "there_and_back": lambda a: ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}, rate_func=there_and_back),
    "exact_end": lambda a: ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.3: 0.5}),
    "pause": lambda a: ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}, rate_func=there_and_back_with_pause),
    "nested_smooth": lambda a: ChangeSpeed(_inner(a), speedinfo={0.3: 0.5}),
    "nested_outer_linear": lambda a: ChangeSpeed(_inner(a), speedinfo={0.3: 0.5}, rate_func=linear),
    "linear_int_lag": lambda a: ChangeSpeed(a.animate(lag_ratio=0).shift(RIGHT), speedinfo={0.5: 2}, rate_func=linear),
    "linear_float_lag": lambda a: ChangeSpeed(a.animate(lag_ratio=0.0).shift(RIGHT), speedinfo={0.5: 2},
                                              rate_func=linear),
    "lagged_smooth": lambda g: ChangeSpeed(g.animate(lag_ratio=0.5).shift(RIGHT), speedinfo={0.5: 2}),
    "lagged_linear": lambda g: ChangeSpeed(g.animate(lag_ratio=0.5).shift(RIGHT), speedinfo={0.5: 2}, rate_func=linear),
    "lagged_exact_end": lambda g: ChangeSpeed(g.animate(lag_ratio=0.5).shift(RIGHT), speedinfo={0.3: 0.5}),
    "group_end": lambda a: ChangeSpeed(AnimationGroup(a.animate.shift(RIGHT)), speedinfo={0.5: 2}),
    "group_there_and_back": lambda a: ChangeSpeed(AnimationGroup(a.animate.shift(RIGHT)), speedinfo={0.5: 2},
                                                  rate_func=there_and_back),
    "succession_end": lambda a: ChangeSpeed(Succession(a.animate.shift(RIGHT)), speedinfo={0.5: 2}),
}
assert set(CASES) == set(X)
LAGGED = ("lagged_smooth", "lagged_linear", "lagged_exact_end")
GROUPS = ("group_end", "group_there_and_back", "succession_end")
# refused: the release's value differs from this build's at a sample it draws; each with the
# remedy `check_released` proves, or none
REFUSED = {
    "smooth": "Pass rate_func=linear to this ChangeSpeed",
    "pause": "Pass rate_func=linear to this ChangeSpeed",
    "nested_smooth": "Pass rate_func=linear to this ChangeSpeed",
    "linear_int_lag": "Give the animation it holds lag_ratio=0.0 (a float)",
    "lagged_smooth": "No form builds yet",
    "lagged_linear": "No form builds yet",
    "group_there_and_back": "Pass rate_func=linear to this ChangeSpeed",
}
BUILT = [n for n in CASES if n not in REFUSED]
# each remedied form as the refusal words it, and the case of the record it draws as
REMEDIED = {
    "smooth": ("remedy_linear", CASES["remedy_linear"]),
    "pause": ("remedy_linear", CASES["remedy_linear"]),
    "linear_int_lag": ("linear_float_lag", CASES["linear_float_lag"]),
    "group_there_and_back": ("group_end", lambda a: ChangeSpeed(AnimationGroup(a.animate.shift(RIGHT)),
                                                                speedinfo={0.5: 2}, rate_func=linear)),
}


def _subject(name):
    if name in LAGGED:
        members = [Square(side_length=0.5).shift(START * RIGHT + i * UP) for i in range(3)]
        for i, m in enumerate(members):
            m.node.key = f"sq{i}"
        return VGroup(*members), members
    a = Square().shift(START * RIGHT)
    a.node.key = "sq0"
    return a, [a]


def _scene(name, make=None, **clock):
    s = Scene(fps=10, **clock)
    subject, members = _subject(name)
    s.add(subject)
    cs = (make or CASES[name])(subject)
    s.play(cs)
    s.wait(0.5)
    return s, cs, members


def _count(cs):
    held = speedmodifier._chain(cs)[1]
    return 1 if isinstance(held, AnimationGroup) else max(_parts(held), 1)


def _x(name, progress):
    """A member's x at the held animation's (a group's: the group's) progress."""
    if name in ("group_end", "group_there_and_back"):  # its one member, on its own rate (smooth)
        return START + smooth(float(np.clip(progress, 0, 1)))
    return START + progress


# -- the record --------------------------------------------------------------------------------

def test_the_record_is_the_boundary():
    """Back at the start after the play where a rate's int meets a remap short of 1 (smooth;
    linear under an int lag_ratio; a lagged animation's members whose window passed); at the
    end where the value is a float (linear, a float lag), where the remap reaches 1 exactly
    (the {0.3: 0.5} profile), and where a group's finish finishes each member."""
    for name in ("smooth", "nested_smooth", "linear_int_lag", "pause"):
        assert X[name][-1] == [START], name
    for name in ("remedy_linear", "held_linear", "set_after_linear", "exact_end", "nested_outer_linear",
                 "linear_float_lag", "group_end", "group_there_and_back", "succession_end"):
        assert X[name][-1] == [END], name
    assert X["lagged_smooth"][-1] == [START] * 3
    assert X["lagged_linear"][-1] == [START, START, END]  # the last member's window ends at 1.0 exactly
    assert X["lagged_exact_end"][-1] == [END] * 3
    assert START in [x[0] for x in X["pause"][2:-6]]  # the pause, drawn at its start


@pytest.mark.parametrize("name", [n for n in CASES if n not in GROUPS])
def test_the_releases_side_of_executed_is_the_record_on_every_frame(name):
    """`executed`'s first value, at each alpha the release draws (`np.arange(0, run_time, 1/10)
    / run_time`) and at its finish (the int 1), for each member, is where the record has it."""
    subject, members = _subject(name)
    cs = CASES[name](subject)
    assert float(cs.run_time) == RUN[name]
    n = _count(cs)
    assert n == len(members)
    alphas = [t / RUN[name] for t in np.arange(0, RUN[name], 1 / 10)]
    assert len(X[name]) == 1 + len(alphas) + 5
    for k, a in enumerate(alphas):
        for i in range(n):
            assert abs(_x(name, executed(cs, a, i, n)[0]) - X[name][1 + k][i]) < 1e-8, (name, k, i)
    for i in range(n):
        assert abs(_x(name, executed(cs, 1, i, n)[0]) - X[name][-1][i]) < 1e-8, (name, i)


@pytest.mark.parametrize("name", ["group_end", "group_there_and_back"])
def test_a_held_groups_side_is_the_record_on_every_frame_and_its_finish_each_members(name):
    cs = CASES[name](_subject(name)[0])
    alphas = [t / RUN[name] for t in np.arange(0, RUN[name], 1 / 10)]
    for k, a in enumerate(alphas):
        assert abs(_x(name, executed(cs, a)[0]) - X[name][1 + k][0]) < 1e-8, (name, k)
    assert executed(cs, 1)[0] == 1.0 and X[name][-1] == [END]


def test_a_held_successions_finish_finishes_its_members():
    cs = CASES["succession_end"](_subject("succession_end")[0])
    assert executed(cs, 1)[0] == 1.0 and X["succession_end"][-1] == [END]


# -- this build's side is what this build draws (C3's condition 1) ----------------------------

@pytest.mark.parametrize("name", list(CASES))
def test_this_builds_side_of_executed_is_what_this_build_draws(name, pld_ir, tmp_path, monkeypatch):
    """Every case, the refused ones built with the refusal taken out: on each frame of the play
    and after it, each member's x is `executed`'s second value at the alpha this build draws
    that frame at, so a refusal fires only where this build draws otherwise than the release.
    The exact clock plays the ChangeSpeed over whole frames (its length rounded to the grid,
    the wait's start here: a named difference of that clock), so frame f is at f / frames."""
    monkeypatch.setattr(speedmodifier, "check_released", lambda compiler: None)
    s, cs, members = _scene(name, frame_clock="exact")
    ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    n, frames = _count(cs), ev.spans["Wait"][0]
    assert frames == round(float(cs.run_time) * 10)
    for f in range(len(ev.frames)):
        for i, m in enumerate(members):
            got = float(ev.points(m.node.key, f).mean(axis=0)[0])
            if name == "succession_end":  # its member's own clip; after the play, the group's end
                if f >= frames:
                    assert abs(got - END) < 1e-6, (name, f)
                continue
            want = _x(name, executed(cs, 1 if f >= frames else f / frames, i, n)[1])
            assert abs(got - want) < 1e-6, (name, f, i, got, want)


# -- the refusal -------------------------------------------------------------------------------

@pytest.mark.parametrize("name", list(REFUSED))
def test_where_the_release_draws_otherwise_the_exact_clock_refuses_by_name(name):
    with pytest.raises(DiagnosticError, match="CHANGE_SPEED_TRUNCATED") as e:
        _scene(name, frame_clock="exact")[0].to_wire()
    text = str(e.value)
    assert "numpy.piecewise" in text and "truncated" in text and REFUSED[name] in text, text
    if not REFUSED[name].startswith("No form"):
        assert "this changes what Manim draws" in text


@pytest.mark.parametrize("name", BUILT)
def test_what_draws_as_the_release_does_builds(name):
    _scene(name, frame_clock="exact")[0].to_wire()


@pytest.mark.parametrize("name", list(REMEDIED))
def test_the_named_remedy_builds_and_lands_where_the_release_does(name, pld_ir, tmp_path):
    case, make = REMEDIED[name]
    s, _, _ = _scene(name, make, frame_clock="exact")
    ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    for f in range(len(ev.frames) - 5, len(ev.frames)):
        assert abs(float(ev.points("sq0", f).mean(axis=0)[0]) - X[case][-1][0]) < 1e-6, (name, f)


def test_the_play_form_falls_back_and_raises_the_exact_refusal():
    """No clock given: Manim's refuses every ChangeSpeed (its own refusal, first), the build
    tries the exact clock, and the exact clock's refusal is raised."""
    with pytest.raises(DiagnosticError, match="CHANGE_SPEED_TRUNCATED"):
        _scene("smooth")[0].to_wire()


def test_the_play_form_builds_what_draws_as_the_release_does_on_the_exact_clock():
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        _scene("remedy_linear")[0].to_wire()
    assert any(isinstance(w.message, FrameClockWarning) for w in caught)


@pytest.mark.parametrize("name", ["smooth", "remedy_linear"])
def test_manims_clock_keeps_its_own_refusal_first(name):
    with pytest.raises(NotImplementedError, match="Manim's frame clock") as e:
        _scene(name, frame_clock="manim")[0].to_wire()
    assert "CHANGE_SPEED" not in str(e.value)


def test_an_authors_rate_is_called_with_the_releases_argument_types():
    """An author's rate function, called as the release calls it: the identity under a float
    lag_ratio gives the float 1.0 at the finish and lands; under an int lag_ratio the int 1,
    which the release's piecewise truncates."""
    def ident(t):
        return t

    for lag, refused in ((0.0, False), (0, True)):
        s = Scene(fps=10, frame_clock="exact")
        a = Square().shift(START * RIGHT)
        s.add(a)
        s.play(ChangeSpeed(a.animate(lag_ratio=lag).shift(RIGHT), speedinfo={0.5: 2}, rate_func=ident))
        s.wait(0.5)
        if refused:
            with pytest.raises(DiagnosticError, match="CHANGE_SPEED_TRUNCATED"):
                s.to_wire()
        else:
            s.to_wire()


# -- what no record places ---------------------------------------------------------------------

@pytest.mark.parametrize("make", [
    lambda a, b: ChangeSpeed(TransformFromCopy(a, b), speedinfo={0.5: 2}),
    lambda a, b: ChangeSpeed(Circumscribe(a), speedinfo={0.5: 2}),
], ids=["transform_from_copy", "circumscribe"])
def test_a_chain_no_record_places_is_refused_by_name(make):
    s = Scene(fps=10, frame_clock="exact")
    a, b = Square().shift(START * RIGHT), Square().shift(2 * RIGHT)
    s.add(a, b)
    s.play(make(a, b))
    with pytest.raises(DiagnosticError, match="CHANGE_SPEED_UNPLACED") as e:
        s.to_wire()
    assert "Play the animation without ChangeSpeed" in str(e.value)


def test_a_rate_that_cannot_be_called_with_a_number_is_refused_by_name():
    def expr_only(t):
        return t.sin()  # an expression's method: a number has none

    s = Scene(fps=10, frame_clock="exact")
    a = Square()
    s.add(a)
    s.play(ChangeSpeed(a.animate.shift(RIGHT), speedinfo={0.5: 2}, rate_func=expr_only))
    with pytest.raises(DiagnosticError, match="CHANGE_SPEED_UNPLACED"):
        s.to_wire()


# -- the rate functions' return types, as the release's (V5's condition 1) ---------------------

def test_the_rate_functions_return_the_releases_types_at_their_bounds():
    """palladion.rate is Manim's arithmetic, operation for operation; at the bounds the type
    is the release's too: `unit_interval`'s 0 and 1 outside [0, 1] are ints
    (rate_functions.py:124-132), so linear(1) is the int 1 and linear(1.0) the float;
    smooth(1.0) is the int 1 from `min(..., 1)` (:156-161), its raw value a hair over 1;
    there_and_back_with_pause gives the literal int 1 over its pause (:222-227); `zero`'s
    0 outside [0, 1] is an int (:139-147)."""
    assert type(linear(1)) is int and type(linear(1.0)) is float and type(linear(1.5)) is int
    assert type(linear(-0.5)) is int and linear(-0.5) == 0
    assert type(smooth(1.0)) is int and smooth(1.0) == 1
    assert type(smooth(1.5)) is int
    assert type(there_and_back_with_pause(0.5)) is int and there_and_back_with_pause(0.5) == 1
    assert type(there_and_back(1.5)) is int and there_and_back(1.5) == 0
    assert there_and_back(1.0) == 0.0 and type(there_and_back(1.0)) is not int


# -- the read side ------------------------------------------------------------------------------

@pytest.mark.parametrize("name,answered", [("smooth", False), ("linear_float_lag", True), ("linear_int_lag", False),
                                           ("group_end", True)])
def test_a_read_after_a_change_speed_play_is_answered_only_where_the_release_lands_alike(name, answered):
    s = Scene(fps=10)
    subject, _ = _subject(name)
    s.add(subject)
    s.play(CASES[name](subject))
    if answered:
        assert abs(float(subject.get_center()[0]) - END) < 1e-9
    else:
        with pytest.raises(Exception, match="ChangeSpeed"):
            subject.get_center()
