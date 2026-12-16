"""Manim's play-level arguments written on a timeline group (`Parallel(a, b, run_time=2)`)
are refused by name, and each form the refusal names builds."""

from __future__ import annotations

import pytest

from palladion import FadeIn, Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear
from palladion.timeline import AnimationGroup, Parallel, Scene, Sequential, Succession


def _build(item, *mobjects) -> bytes:
    s = Scene(fps=30)
    s.add(*mobjects)
    s.timeline = Sequential(item)
    return s.to_wire()


@pytest.mark.parametrize("group, form", [(Parallel, "AnimationGroup"), (Sequential, "Succession")])
def test_play_arguments_on_a_timeline_group_are_refused_naming_the_animation_group(group, form) -> None:
    a, b = Square(), Square().shift((2.0, 0.0, 0.0))
    with pytest.raises(DiagnosticError) as info:
        group(FadeIn(a), FadeIn(b, run_time=2), run_time=3, rate_func=linear)
    e = info.value
    assert e.code == "MANIM_IDIOM" and isinstance(e, TypeError)
    assert e.file == __file__ and e.line is not None
    assert f"Write `{form}(..., run_time=3, rate_func=linear)`" in str(e)
    assert "scales their timings to its run time" in str(e)
    # The forms named, as worded: the animation group with the arguments, or each animation its own
    # (each scene its own squares: a shape is on one scene).
    made = {"AnimationGroup": AnimationGroup, "Succession": Succession}[form](
        FadeIn(a), FadeIn(b, run_time=2), run_time=3, rate_func=linear)
    assert made.run_time == 3
    _build(made, a, b)
    c, d = Square(), Square().shift((2.0, 0.0, 0.0))
    _build(group(FadeIn(c, run_time=3, rate_func=linear), FadeIn(d, run_time=3, rate_func=linear)), c, d)


def test_the_animation_group_scales_its_members_to_its_run_time() -> None:
    """Manim's `AnimationGroup(..., run_time=r)` plays its members over r in their own
    proportions (`interpolate`: rate_func(alpha) * max_end_time), which the refusal relies on."""
    g = AnimationGroup(FadeIn(Square(), run_time=1), FadeIn(Square(), run_time=2), run_time=4, rate_func=linear)
    assert g.max_end_time == 2 and g.run_time == 4
    # A quarter in (1 s of 4): the 1 s member, scaled to the group's first half, is half done, the
    # 2 s member a quarter; at the half, the first has ended.
    assert float(g.member_progress(0, g.group_time(0.25))) == 0.5
    assert float(g.member_progress(1, g.group_time(0.25))) == 0.25
    assert float(g.member_progress(0, g.group_time(0.5))) == 1.0


def test_an_unknown_keyword_stays_a_type_error() -> None:
    with pytest.raises(TypeError, match="unexpected keyword argument"):
        Parallel(FadeIn(Square()), colour=1)
