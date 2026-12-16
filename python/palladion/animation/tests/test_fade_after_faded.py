"""A FadeIn of what a FadeOut left wholly faded (C3 V5).

Manim CE 0.20.1's `FadeOut` ends with `interpolate(0)` (fading.py:190-192): under a reversed
rate function its members stay at nothing. Its `FadeIn` fades in to the subject as it stands
when it starts (`create_target` returns the mobject, fading.py:139-140; `Transform.begin`
copies it, transform.py:203-204), so they stay at nothing. The golden `v5_fade_after_faded`
(a square, and `Text("ab")`, on screen; a reversed linear FadeOut at lag 0 or 0.5; then a
FadeIn at the same lag) leaves every member at alpha 0 after the FadeIn, where this build
would fade it in to its own opacity. Refused only where the FadeOut is the last writer of
the node's opacity and left it wholly faded, with nothing written since, with `Add(x)` then
a `Wait` of its run time, which draws it at nothing throughout as the release does. Every
other history builds as before this rule (the residue).
"""

from __future__ import annotations

import pytest

import palladion as P
from palladion import rate as R
from palladion.animation import Add
from palladion.timeline import Parallel, Scene, Sequential, Wait

from .test_lag_glyphs import PID, _effective

def _scene(*items, keys=("sq",)) -> tuple[Scene, list]:
    squares = [P.Square(fill_opacity=1.0, key=k).shift(P.RIGHT * 2 * i) for i, k in enumerate(keys)]
    s = Scene(fps=30)
    s.add(*squares)
    one = squares[0] if len(squares) == 1 else squares
    s.timeline = Sequential(Wait(1 / 30, key="before"), *[make(one) for make in items], Wait(1 / 30, key="after"))
    return s, squares


def _reversed_out(lag=0, rate=R.linear, key="o"):
    return lambda sq: P.FadeOut(sq, lag_ratio=lag, rate_func=rate, reverse_rate_function=True, key=key)


@pytest.mark.parametrize("lag", [0, 0.5])
def test_a_fade_in_after_a_reversed_fade_out_is_refused(lag) -> None:
    s, _ = _scene(_reversed_out(lag), lambda sq: P.FadeIn(sq, lag_ratio=lag, key="f"))
    with pytest.raises(NotImplementedError, match=r"^FadeIn of <Square key='sq'> fades in what a FadeOut left wholly "
                                                  r"faded at its end .*: <Square key='sq'>\. .*Write Add\(x\) then "
                                                  r"Wait\(1\.0\) in its place for what stays faded: it draws that "
                                                  r"faded throughout"):
        s.to_wire()


def test_a_fade_in_after_a_fade_out_that_leaves_it_whole_builds() -> None:
    """Unreversed, the clean-up's `interpolate(0)` leaves the subject whole (fading.py:190-192
    at alpha 0, `get_sub_alpha` 0, animation.py:384-391), which the FadeIn fades in to."""
    s, _ = _scene(lambda sq: P.FadeOut(sq, key="o"), lambda sq: P.FadeIn(sq, key="f"))
    s.to_wire()


# Histories the rule does not prove, built as before it (the residue): the release keeps
# each faded part (fading.py:190-192, 139-140), which this build may fade in whole.
HISTORIES = [
    ("a Write after it", [_reversed_out(), lambda sq: P.Write(sq)]),
    ("its opacity set again", [_reversed_out(), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_opacity(1.0)]),
    ("its opacity set again, then there and back",
     [_reversed_out(), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_opacity(1.0),
      lambda sq: sq.animate(run_time=0.5, rate_func=R.there_and_back).set_opacity(0.2)]),
    ("a fill set alone", [_reversed_out(), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_fill(opacity=1.0)]),
    ("a reversed FadeOut keeping half", [_reversed_out(rate=lambda t: 0.5 * t), lambda sq: Add(sq)]),
    ("two reversed FadeOuts keeping half", [_reversed_out(rate=lambda t: 0.5 * t), lambda sq: Add(sq),
                                            _reversed_out(rate=lambda t: 0.5 * t, key="o2"), lambda sq: Add(sq)]),
    ("an ordinary FadeOut after it", [_reversed_out(), lambda sq: Add(sq), lambda sq: P.FadeOut(sq)]),
    ("a reversed FadeIn", [lambda sq: P.FadeOut(sq), lambda sq: P.FadeIn(sq, rate_func=R.linear,
                                                                            reverse_rate_function=True)]),
]


@pytest.mark.parametrize("name, before", HISTORIES, ids=[h[0] for h in HISTORIES])
def test_a_history_the_rule_does_not_prove_builds_as_before(name, before) -> None:
    s, _ = _scene(*before, lambda sq: P.FadeIn(sq, key="f"))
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
    with pytest.raises(NotImplementedError, match=r"^FadeIn of .* fades in what a FadeOut left wholly faded .*: "
                                                  r"<Square key='sq'>\. .*beside FadeIn of the others"):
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
