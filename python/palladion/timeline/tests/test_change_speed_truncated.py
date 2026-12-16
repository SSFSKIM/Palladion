"""A ChangeSpeed whose remap the release truncates (CHANGE_SPEED_TRUNCATED).

Manim CE 0.20.1's ChangeSpeed takes `self.rate_func = self.anim.rate_func if rate_func is
None else rate_func` (animation/speedmodifier.py:124; an outer ChangeSpeed replaces it with
its own `func`, :207) and remaps through `piecewise(self.rate_func(t), ...)` (:197-201,
numpy's), whose result keeps the type of the rate's value. `smooth(1.0)` is the integer 1
(its `min(..., 1)`), so where the profile's last segment gives 0.9999999999999999 at 1 the
value is truncated to 0 and the release draws the held animation back at its start. The
converse holds by the same remap: an integer 0 remaps to 0 on both sides, and an integer 1
at an interior frame truncates the remap at 1, so frames differ only where the remap at 1
lies strictly between 0 and 1 and the rate gives the integer 1 there. Refused where that
is the play's end (the state after it) or an interval of the play (a pause); an integer 1
at one instant inside the play (`there_and_back` at its middle) differs only on a frame of
the release at that very instant, and builds.

`change_speed_truncated_manim.json` is the pinned release's record (its generator beside
it): the square's x before the play, then per frame of the play and of a 0.5 s wait, at 10
fps. Its "smooth" case (back at 0.3) against the linear ones (at 1.3) is the boundary."""

import json
from pathlib import Path

import pytest

from palladion import RIGHT, ChangeSpeed, Square
from palladion.animation.tests import golden
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear, there_and_back, there_and_back_with_pause
from palladion.timeline import Scene

RECORD = json.loads((Path(__file__).parent / "change_speed_truncated_manim.json").read_text())
assert RECORD["manim"] == "0.20.1" and RECORD["fps"] == 10
X = {name: case["x"] for name, case in RECORD["cases"].items()}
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
}
REFUSED = ("smooth", "pause", "nested_smooth")
BUILT = ("remedy_linear", "held_linear", "set_after_linear", "there_and_back", "exact_end", "nested_outer_linear")


def _scene(make, **clock):
    s = Scene(fps=10, **clock)
    a = Square().shift(START * RIGHT)
    a.node.key = "sq"
    s.add(a)
    s.play(make(a))
    s.wait(0.5)
    return s


def test_the_record_is_the_boundary():
    """The release draws the smooth case back at its start after the play, and during the
    pause at its start; the linear ones end where this build does."""
    assert X["smooth"][-1] == START
    assert START in X["pause"][2:-6] and max(X["pause"]) < END
    for name in ("remedy_linear", "held_linear", "set_after_linear", "exact_end", "nested_outer_linear"):
        assert X[name][-1] == END, name


@pytest.mark.parametrize("name", REFUSED)
def test_a_remap_the_release_truncates_is_refused_on_the_exact_clock(name):
    with pytest.raises(DiagnosticError, match="CHANGE_SPEED_TRUNCATED") as e:
        _scene(CASES[name], frame_clock="exact").to_wire()
    text = str(e.value)
    assert "0.9999999999999999" in text and "back at its start" in text
    assert "Pass rate_func=linear to ChangeSpeed" in text and "instead of easing in and out" in text


def test_the_play_form_without_a_clock_raises_the_exact_refusal():
    with pytest.raises(DiagnosticError, match="CHANGE_SPEED_TRUNCATED"):
        _scene(CASES["smooth"]).to_wire()


def test_manims_clock_keeps_its_own_refusal_first():
    with pytest.raises(NotImplementedError, match="Manim's frame clock") as e:
        _scene(CASES["smooth"], frame_clock="manim").to_wire()
    assert "CHANGE_SPEED_TRUNCATED" not in str(e.value)


@pytest.mark.parametrize("name", BUILT)
def test_what_the_release_draws_at_its_end_builds_and_ends_where_the_release_does(name, pld_ir, tmp_path):
    """The remedy as the refusal words it (`remedy_linear`), the shapes the release ends at
    1.3, and `there_and_back`, which ends at its start on both sides: this build's frames
    after the play are the record's last."""
    ev = golden.Evaluated(pld_ir, _scene(CASES[name], frame_clock="exact"), tmp_path)
    for f in range(len(ev.frames) - 5, len(ev.frames)):
        assert abs(float(ev.points("sq", f).mean(axis=0)[0]) - X[name][-1]) < 1e-9, (name, f)
