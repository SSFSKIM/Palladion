"""A FadeIn of what a FadeOut left faded (C3 V5).

Manim CE 0.20.1's `FadeOut` ends with `interpolate(0)` (fading.py:190-192): under a reversed
rate function its members stay faded, and an ordinary FadeOut after it starts from that
faded state and leaves it so. Its `FadeIn` fades in to the subject as it stands when it
starts (`create_target` returns the mobject, fading.py:139-140; `Transform.begin` copies it,
transform.py:203-204), so what is faded stays faded. The golden `v5_fade_after_faded` (a
square, and `Text("ab")`, on screen; a reversed linear FadeOut at lag 0 or 0.5; then a
FadeIn at the same lag) leaves every member at alpha 0 after the FadeIn, where this build
would fade it in to its own opacity: refused, unless the fill and the stroke are set again
in between by a writer that ends at a constant, with `Add(x)` then a `Wait` of its run time
where everything faded is faded whole, which draws it faded throughout, as the release does
(another authored form of the same frames, not a difference from them).
"""

from __future__ import annotations

import pytest

import palladion as P
from palladion import rate as R
from palladion.animation import Add
from palladion.timeline import Parallel, Scene, Sequential, Wait

from .test_lag_glyphs import PID, _effective

HEAD = r"^FadeIn of <Square key='sq'> fades in what a FadeOut with a reversed rate function left faded at its end"


def _scene(*items, keys=("sq",)) -> tuple[Scene, list]:
    squares = [P.Square(fill_opacity=1.0, key=k).shift(P.RIGHT * 2 * i) for i, k in enumerate(keys)]
    s = Scene(fps=30)
    s.add(*squares)
    one = squares[0] if len(squares) == 1 else squares
    s.timeline = Sequential(Wait(1 / 30, key="before"), *[make(one) for make in items], Wait(1 / 30, key="after"))
    return s, squares


def _reversed_out(lag=0, rate=R.linear):
    return lambda sq: P.FadeOut(sq, lag_ratio=lag, rate_func=rate, reverse_rate_function=True, key="o")


@pytest.mark.parametrize("lag", [0, 0.5])
def test_a_fade_in_after_a_reversed_fade_out_is_refused(lag) -> None:
    s, _ = _scene(_reversed_out(lag), lambda sq: P.FadeIn(sq, lag_ratio=lag, key="f"))
    with pytest.raises(NotImplementedError, match=HEAD + r" .*: <Square key='sq'> \(its fill and stroke, keeping "
                                                         r"none\)\. .*Write Add\(x\) then Wait\(1\.0\) in its place "
                                                         r"for what stays faded: it draws that faded throughout"):
        s.to_wire()


def test_an_ordinary_fade_out_between_leaves_it_faded_and_is_refused() -> None:
    """A reversed FadeOut, Add, an ordinary FadeOut, then a FadeIn: the ordinary one starts
    from the faded state and its clean-up at 0 leaves that (fading.py:190-192)."""
    s, _ = _scene(_reversed_out(), lambda sq: Add(sq), lambda sq: P.FadeOut(sq), lambda sq: P.FadeIn(sq, key="f"))
    with pytest.raises(NotImplementedError, match=HEAD):
        s.to_wire()


def test_a_fade_in_after_a_fade_out_that_leaves_it_whole_builds() -> None:
    """Unreversed, the clean-up's `interpolate(0)` leaves the subject whole (fading.py:190-192
    at alpha 0, `get_sub_alpha` 0, animation.py:384-391), which the FadeIn fades in to."""
    s, _ = _scene(lambda sq: P.FadeOut(sq, key="o"), lambda sq: P.FadeIn(sq, key="f"))
    s.to_wire()


def test_fill_and_stroke_set_again_to_a_constant_are_what_it_fades_in_to() -> None:
    """`set_opacity(1)` after the reversed FadeOut sets the fill's and the stroke's, ending
    at 1 (its rate `smooth` is 1 at its end), and the release's FadeIn fades in to the
    subject as it then stands (fading.py:139-140), whole: no refusal. Under `there_and_back`
    it ends where it began, faded; with the fill set alone the stroke stays faded: both
    refused, and no form builds them (the release fades in to a state part faded)."""
    s, _ = _scene(_reversed_out(), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_opacity(1.0),
                  lambda sq: P.FadeIn(sq, key="f"))
    s.to_wire()
    s, _ = _scene(_reversed_out(), lambda sq: Add(sq),
                  lambda sq: sq.animate(run_time=0.5, rate_func=R.there_and_back).set_opacity(1.0),
                  lambda sq: P.FadeIn(sq, key="f"))
    with pytest.raises(NotImplementedError, match=HEAD + r".*\(its fill and stroke, keeping none\)"):
        s.to_wire()
    s, _ = _scene(_reversed_out(), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_fill(opacity=1.0),
                  lambda sq: P.FadeIn(sq, key="f"))
    with pytest.raises(NotImplementedError, match=HEAD + r".*\(its stroke, keeping none\)\. .*No form here builds"):
        s.to_wire()


def test_a_fade_out_that_keeps_part_of_it_is_refused_with_no_form() -> None:
    """A reversed rate ending at 0.5 keeps half the opacity (`interpolate(0)`: alpha 0.5,
    fading.py:190-192); the release's FadeIn fades it in from nothing to that half, which no
    form here draws."""
    s, _ = _scene(_reversed_out(rate=lambda t: 0.5 * t), lambda sq: Add(sq), lambda sq: P.FadeIn(sq, key="f"))
    with pytest.raises(NotImplementedError, match=HEAD + r".*keeping 0\.5 of it\)\. .*No form here builds"):
        s.to_wire()


def test_the_remedy_draws_what_stays_faded_faded_throughout() -> None:
    """`Add(x)` then `Wait(run_time)`: added again after a reversed FadeOut, the subject is
    drawn faded, as the golden `v5_fading` holds ("FadeOut with a shift and a scale, its rate
    reversed, then added again: faded"), through the wait: what the release's FadeIn leaves
    (`v5_fade_after_faded`: every member at alpha 0, on the scene)."""
    import json

    from palladion.timeline.tests.wiremodel import Model

    from . import golden
    from .test_typeset_reveals import _in_succession, _spans

    doc = json.loads((golden.PARITY / "goldens" / "v5_fade_after_faded.json").read_text())
    assert doc["manim"] == "0.20.1" and len(doc["cases"]) == 4
    assert all(c["on_after_fade_in"] and set(c["after_fade_in"]) == {0.0} for c in doc["cases"])
    s, _ = _scene(_reversed_out(), lambda sq: Add(sq), lambda sq: Wait(1.0, key="w"))
    m = Model(s.to_wire())
    spans = _spans(m, 30, _in_succession(m, 30, ("before", "o", "w", "after")))
    n = m.node("sq")
    for k in range(31, 62):
        assert _effective(m, n, PID.FillOpacity, k, spans) == pytest.approx(0.0, abs=1e-12), f"frame {k}"


def test_a_fade_in_of_two_one_faded_is_refused_and_its_remedy_builds() -> None:
    """FadeIn(a, b) after a reversed FadeOut of `a` alone: the release fades `a` in to its
    faded state (nothing) and `b` in whole, at one progress (lag 0). Refused; its remedy, Add
    and Wait for `a` beside FadeIn of `b`, draws `a` faded throughout and fades `b` in."""
    from palladion.timeline.tests.wiremodel import Model

    from .test_typeset_reveals import _in_succession, _spans

    s, _ = _scene(lambda q: _reversed_out()(q[0]), lambda q: P.FadeIn(*q, key="f"), keys=("sq", "b"))
    with pytest.raises(NotImplementedError, match=r"^FadeIn of .* fades in what a FadeOut .*: <Square key='sq'> \(its "
                                                  r"fill and stroke, keeping none\).*beside FadeIn of the others"):
        s.to_wire()
    s, _ = _scene(lambda q: _reversed_out()(q[0]),
                  lambda q: Parallel(Sequential(Add(q[0]), Wait(1.0)), P.FadeIn(q[1], run_time=1.0, key="w")),
                  keys=("sq", "b"))  # the Parallel's span is its FadeIn's
    m = Model(s.to_wire())
    spans = _spans(m, 30, _in_succession(m, 30, ("before", "o", "w", "after")))
    a, b = m.node("sq"), m.node("b")
    for k in range(31, 62):
        assert _effective(m, a, PID.FillOpacity, k, spans) == pytest.approx(0.0, abs=1e-12), f"frame {k}"
        assert _effective(m, b, PID.FillOpacity, k, spans) == pytest.approx(float(R.smooth((k - 31) / 30)),
                                                                              abs=1e-9), f"frame {k}"
