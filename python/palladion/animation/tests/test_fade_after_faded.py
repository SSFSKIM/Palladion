"""A FadeIn after a FadeOut that left its subject faded (C3 V5).

Manim CE 0.20.1's `FadeOut` ends with `interpolate(0)` (fading.py:190-192): under a reversed
rate function its members stay faded. Its `FadeIn` fades in to the subject as it stands when
it starts (`create_target` returns the mobject, fading.py:139-140; `Transform.begin` copies
it, transform.py:203-204), so after such a FadeOut the subject stays faded. The golden
`v5_fade_after_faded` (a square, and `Text("ab")`, on screen; a reversed linear FadeOut at
lag 0 or 0.5; then a FadeIn at the same lag) leaves every member at alpha 0 after the FadeIn,
where this build would fade it in to its own opacity: refused, with `Add(x)` then a `Wait`
of its run time, which draws it faded throughout, as the release does (another authored
form of the same frames, not a difference from them).
"""

from __future__ import annotations

import pytest

import palladion as P
from palladion import rate as R
from palladion.animation import Add
from palladion.timeline import Scene, Sequential, Wait

from .test_lag_glyphs import PID, _effective


def _scene(*items, key="sq") -> tuple[Scene, object]:
    sq = P.Square(fill_opacity=1.0, key=key)
    s = Scene(fps=30)
    s.add(sq)
    s.timeline = Sequential(Wait(1 / 30, key="before"), *[make(sq) for make in items], Wait(1 / 30, key="after"))
    return s, sq


def _reversed_out(lag):
    return lambda sq: P.FadeOut(sq, lag_ratio=lag, rate_func=R.linear, reverse_rate_function=True, key="o")


@pytest.mark.parametrize("lag", [0, 0.5])
def test_a_fade_in_after_a_reversed_fade_out_is_refused(lag) -> None:
    s, _ = _scene(_reversed_out(lag), lambda sq: P.FadeIn(sq, lag_ratio=lag, key="f"))
    with pytest.raises(NotImplementedError, match=r"^FadeIn of <Square key='sq'> follows FadeOut at line \d+, whose "
                                                  r"reversed rate function leaves it faded at its end .* Write Add\(x\) "
                                                  r"then Wait\(1\.0\) in its place"):
        s.to_wire()


def test_a_fade_in_after_a_fade_out_that_leaves_it_whole_builds() -> None:
    """Unreversed, the clean-up's `interpolate(0)` leaves the subject whole (fading.py:190-192
    at alpha 0, `get_sub_alpha` 0, animation.py:384-391), which the FadeIn fades in to."""
    s, _ = _scene(lambda sq: P.FadeOut(sq, key="o"), lambda sq: P.FadeIn(sq, key="f"))
    s.to_wire()


def test_an_opacity_set_whole_after_it_is_what_the_fade_in_fades_to() -> None:
    """`set_opacity(1)` after the reversed FadeOut sets the fill's and the stroke's, and the
    release's FadeIn fades in to the subject as it then stands (fading.py:139-140), whole:
    no refusal. A fill set alone leaves the stroke faded there, which a FadeIn here would
    draw whole: refused."""
    s, _ = _scene(_reversed_out(0), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_opacity(1.0),
                  lambda sq: P.FadeIn(sq, key="f"))
    s.to_wire()
    s, _ = _scene(_reversed_out(0), lambda sq: Add(sq), lambda sq: sq.animate(run_time=0.5).set_fill(opacity=1.0),
                  lambda sq: P.FadeIn(sq, key="f"))
    with pytest.raises(NotImplementedError, match="^FadeIn of <Square key='sq'> follows FadeOut"):
        s.to_wire()


def test_the_remedy_draws_it_faded_throughout() -> None:
    """`Add(x)` then `Wait(run_time)`: added again after a reversed FadeOut, the subject is
    drawn faded, as the golden `v5_fading` holds ("FadeOut with a shift and a scale, its rate
    reversed, then added again: faded"), through the wait: what the release's FadeIn leaves
    (`v5_fade_after_faded`: every member at alpha 0, on the scene)."""
    import json

    from . import golden

    doc = json.loads((golden.PARITY / "goldens" / "v5_fade_after_faded.json").read_text())
    assert doc["manim"] == "0.20.1" and len(doc["cases"]) == 4
    assert all(c["on_after_fade_in"] and set(c["after_fade_in"]) == {0.0} for c in doc["cases"])
    from palladion.timeline.tests.wiremodel import Model

    from .test_typeset_reveals import _in_succession, _spans

    s, _ = _scene(_reversed_out(0), lambda sq: Add(sq), lambda sq: Wait(1.0, key="w"))
    m = Model(s.to_wire())
    spans = _spans(m, 30, _in_succession(m, 30, ("before", "o", "w", "after")))
    n = m.node("sq")
    for k in range(31, 62):
        assert _effective(m, n, PID.FillOpacity, k, spans) == pytest.approx(0.0, abs=1e-12), f"frame {k}"
