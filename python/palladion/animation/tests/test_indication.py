"""Manim's indications that change properties (`FocusOn`, `Indicate`, `Wiggle`,
`Blink`) against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import Blink, Dot, FocusOn, Indicate, Square, VGroup, Wiggle
from palladion.ir import schema_fb as fb
from palladion.rate import smooth, there_and_back
from palladion.theme.colors import PURE_YELLOW, WHITE
from palladion.timeline import Parallel, Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_indication")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


# -- beyond the goldens ----------------------------------------------------------------------
P = fb.PropertyId


# V3's pending kernel asks `_prepare` at the hand-over, before any clip is written. On this
# base the reads run while the clips are written, where a Python read of a handle an earlier
# animation moved raises (`mobject/vmobject.py:134` reads `node.translation`, Tracked once a
# clip is on it). Strict: these pass once the hook is under this branch, and the mark goes.
AFTER_HAND_OVER_PREPARE = pytest.mark.xfail(strict=True, raises=TypeError,
                                            reason="reads at the hand-over: V3's pending `_prepare` hook")


@AFTER_HAND_OVER_PREPARE
def test_focus_on_follows_its_mobject_while_it_plays(pld_ir, tmp_path) -> None:
    """Manim's target dot has an updater: it is where the mobject is at each frame."""
    d = Dot([1.0, 0.5, 0.0], key="d")
    focus = FocusOn(d, run_time=1, key="f")
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(Wait(1 / 30), Parallel(d.animate(run_time=1).shift([2.0, -1.0, 0.0]), focus))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    for k in (0, 7, 15, 29):
        r = smooth(k / 30)
        centre = np.array([1.0, 0.5, 0.0]) + r * np.array([2.0, -1.0, 0.0])
        np.testing.assert_allclose(ev.prop("f.dot", "translation", 1 + k), r * centre, rtol=0, atol=1e-12)


def test_own_mobjects_are_keyed_under_the_animation_key() -> None:
    assert FocusOn([0.0, 0.0, 0.0], key="spot").mobject.key == "spot.dot"
    assert FocusOn([0.0, 0.0, 0.0]).mobject.key is None
    b = Blink(Square(), blinks=2, key="b")
    assert [a.key for a in b.animations] == ["b.on0", "b.off0", "b.on1", "b.off1", "b.on2"]


# Over an equation: paint reaches each glyph; a move of a part waits for V3's member moves.
@pytest.fixture
def fake():
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


def _played(eq, anim, *leaves):
    from palladion.timeline.tests.test_animate import Played

    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(anim)
    pl = Played(s, *leaves)
    pl.by_node = {}
    return pl


def test_indicate_recolours_a_part_of_an_equation_glyph_by_glyph(fake) -> None:
    from palladion import MathTex

    eq = MathTex("x", "+", "y")
    pl = _played(eq, Indicate(eq[0], scale_factor=1, key="i"), "i")
    (glyph,), (other,) = eq[0].submobjects, eq[2].submobjects
    for k in (0, 9, 15, 24):
        r = there_and_back(k / 30)
        np.testing.assert_allclose(pl.prop(glyph, P.FillColor, k), np.asarray(tuple(WHITE)) * (1 - r)
                                   + r * np.asarray(tuple(PURE_YELLOW)), atol=1e-12)
        np.testing.assert_allclose(pl.prop(other, P.FillColor, k), tuple(WHITE), atol=1e-12)


def test_a_move_of_a_part_waits_for_member_moves(fake) -> None:
    from palladion import MathTex

    for anim in (lambda eq: Indicate(eq[0]), lambda eq: Wiggle(eq[0])):
        eq = MathTex("x", "+", "y")
        s = Scene(fps=30)
        s.add(eq)
        s.timeline = Sequential(anim(eq))
        with pytest.raises(NotImplementedError, match="drawn inside another's"):
            s.to_wire()


def test_blink_sets_a_part_s_glyphs_outright(fake) -> None:
    from palladion import MathTex

    eq = MathTex("x", "+", "y")
    pl = _played(eq, Blink(eq[1], key="b"), "b.on0", "b.off0", "b.on1")
    (glyph,), (other,) = eq[1].submobjects, eq[0].submobjects
    assert [pl.prop(glyph, P.FillOpacity, k)[0] for k in (0, 14, 15, 29, 30, 44)] == [1, 1, 0, 0, 1, 1]
    assert pl.prop(other, P.FillOpacity, 20)[0] == 1


def test_wiggle_of_a_group_member_moves_that_member_alone(pld_ir, tmp_path) -> None:
    a, b = Square(side_length=1.0, key="a").shift([-2.0, 0.0, 0.0]), Square(side_length=0.5, key="b")
    s = Scene(fps=30)
    s.add(VGroup(a, b))
    s.timeline = Sequential(Wait(1 / 30), Wiggle(b, run_time=1))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    still = ev.points("a", 0)
    for k in range(31):
        np.testing.assert_array_equal(ev.points("a", 1 + k), still)


def test_wiggle_asks_for_members_only_under_a_lag() -> None:
    """Without a lag every member moves alike, so no member is asked for (a family walk
    while the clips are written could make a lazy equation's parts resolve there); under
    one, the drawn members are asked."""
    asked = []
    for lag in (0.0, 0.5):
        g = VGroup(Square(), Square().shift([2.0, 0.0, 0.0]))
        walk = g.family_members_with_points
        g.family_members_with_points = lambda walk=walk, lag=lag: asked.append(lag) or walk()
        s = Scene(fps=30)
        s.add(g)
        s.timeline = Sequential(Wiggle(g, lag_ratio=lag))
        s.to_wire()
    assert asked and set(asked) == {0.5}
