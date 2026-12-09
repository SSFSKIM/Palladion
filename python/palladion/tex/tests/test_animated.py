# SPDX-License-Identifier: Apache-2.0
"""An equation on the timeline, from the equation's side (C3 AD7, AD9): its answers to
the kernel's two questions (`_paint_nodes`, `_resolve_for_view`) give a paint animation
of the whole equation to every glyph from that glyph's own value, give one of a part or
a selection to that part's glyphs alone, and make a declaring read change nothing that
is drawn. The kernel's side is `timeline/tests/test_animate_equation.py`."""
from __future__ import annotations

import numpy as np
import pytest

from palladion.animation.fading import FadeIn
from palladion.ir import schema_fb as fb
from palladion.mobject import VMobject
from palladion.tex import MathTex, SingleStringMathTex, Tex
from palladion.theme.colors import BLUE, GREEN, RED, WHITE
from palladion.timeline import Scene, Sequential
from palladion.timeline.tests.test_animate_equation import mix, play, tracks

P = fb.PropertyId
PAINT = (P.FillColor, P.FillOpacity, P.StrokeColor, P.StrokeOpacity)


def test_a_glyph_painted_before_the_timeline_starts_from_its_own_colour(fake) -> None:
    eq = MathTex("x", "y", "z")
    eq[0].set_color(BLUE)
    eq.select_tex("z").set_color(GREEN)
    pl = play(eq, eq.animate.set_color(RED))
    g = eq.declare_glyphs()
    for glyph, before in zip(g, (BLUE, WHITE, GREEN), strict=True):
        np.testing.assert_allclose(pl.prop(glyph, P.FillColor, 0), tuple(before), atol=1e-6)
        np.testing.assert_allclose(pl.prop(glyph, P.FillColor, 12), mix(before, RED, 12), atol=1e-6)
        np.testing.assert_allclose(pl.prop(glyph, P.FillColor, 30), tuple(RED), atol=1e-6)


def test_a_whole_equation_animation_after_one_of_a_part_starts_that_part_from_its_value(fake) -> None:
    eq = MathTex("x", "y")
    pl = play(eq, eq.animate.set_color(RED), eq[0].animate.set_color(BLUE), eq.animate.set_color(GREEN))
    g0, g1 = eq.declare_glyphs()
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 60), tuple(BLUE), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g1, P.FillColor, 60), tuple(RED), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g0, P.FillColor, 72), mix(BLUE, GREEN, 72), atol=1e-6)
    np.testing.assert_allclose(pl.prop(g1, P.FillColor, 72), mix(RED, GREEN, 72), atol=1e-6)


@pytest.mark.parametrize("pick", [lambda eq: eq[1], lambda eq: eq.select_tex("b"), lambda eq: eq[1][1]],
                         ids=["part", "selection by tex", "glyph"])
def test_a_part_a_selection_or_a_glyph_is_animated_on_its_own_glyphs_alone(fake, pick) -> None:
    eq = MathTex("a", "+b")
    handle = pick(eq)
    pl = play(eq, handle.animate.set_color(RED))
    mine = {id(g) for g in handle.get_family() if g.node is not None}
    assert mine and P.FillColor not in tracks(pl, eq)
    for g in eq.declare_glyphs():
        assert (P.FillColor in tracks(pl, g)) == (id(g) in mine)
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 30), tuple(RED if id(g) in mine else WHITE), atol=1e-6)


@pytest.mark.parametrize("frame", [0, 7, 15, 30, 37, 45, 60])
@pytest.mark.parametrize("make", [lambda: MathTex("a + b"), lambda: MathTex("a", "+", "b"), lambda: Tex("a b")],
                         ids=["one string", "three parts", "text"])
def test_a_declaring_read_changes_nothing_drawn_inside_a_fade_or_a_colour_change(fake, make, frame) -> None:
    """Away from overlapping inks the two forms are one picture (AD9): the paint each
    item is drawn with, and what the equation's subtree carries, are equal at every
    frame whether or not a read declared the glyphs."""
    def scene(read: bool):
        eq = make()
        if read:
            eq[0].get_center()
        return eq, play(eq, FadeIn(eq), eq.animate.set_color(RED).set_opacity(0.4))

    lazy, pl_lazy = scene(False)
    read, pl_read = scene(True)
    assert not lazy.glyphs_declared and read.glyphs_declared
    for prop in PAINT:
        drawn = pl_lazy.prop(lazy, prop, frame)
        for g in read.declare_glyphs():
            assert pl_read.prop(g, prop, frame) == pytest.approx(drawn)
    for prop in (P.Opacity, P.Scale, P.Translation):
        assert pl_read.prop(read, prop, frame) == pytest.approx(pl_lazy.prop(lazy, prop, frame))


@pytest.mark.parametrize("declared", [False, True], ids=["lazy", "declared"])
def test_what_was_added_to_an_equation_is_painted_through_its_own_node_once(fake, declared) -> None:
    eq = MathTex("x", "y")
    tick = VMobject().set_points_as_corners([(0, 1, 0), (1, 1, 0)]).set_stroke(BLUE)
    eq.add(tick)  # adding declares nothing
    glyphs = eq.declare_glyphs() if declared else []
    pl = play(eq, eq.animate.set_color(RED).shift((0, 1, 0)))
    assert eq.glyphs_declared == declared
    for h in (*glyphs, tick):
        assert len(pl.model.clips(pl.index(h), P.StrokeColor)) == 1
        assert P.Translation not in tracks(pl, h)  # the subtree moves with the equation's node
    assert P.Translation in tracks(pl, eq) and len(pl.model.clips(pl.index(eq), P.FillColor)) == 1
    np.testing.assert_allclose(pl.prop(tick, P.StrokeColor, 12), mix(BLUE, RED, 12), atol=1e-6)
    for g in glyphs:
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 12), mix(WHITE, RED, 12), atol=1e-6)


def test_a_single_string_equation_answers_as_a_math_tex_does(fake) -> None:
    eq = SingleStringMathTex("xy")
    pl = play(eq, eq.animate.set_color(RED), FadeIn(eq[0]))
    assert eq._paint_nodes() == [g.node for g in eq.declare_glyphs()]
    for g in eq.declare_glyphs():
        np.testing.assert_allclose(pl.prop(g, P.FillColor, 12), mix(WHITE, RED, 12), atol=1e-6)


def test_an_animated_equation_with_declared_glyphs_reaches_the_build(fake, pld_ir) -> None:
    s = Scene(fps=30)
    eq = MathTex("a", "+b", key="eq")
    s.add(eq)
    s.timeline = Sequential(eq.animate.set_color(RED), eq[1].animate.set_color(BLUE), FadeIn(eq.select_tex("a")))
    p = pld_ir.build(s)
    # Until K9.b binds typeset items to glyph nodes the build refuses an unbound glyph,
    # naming that stage; then it builds.
    assert p.returncode == 0 or ("SCHEMA_MEMBER_UNIMPLEMENTED" in p.stderr and "K9.b" in p.stderr), p.stderr


class Labelled(MathTex):
    """An equation that keeps a selection of its own and paints it in a chain method."""

    def __init__(self, *strings, **kwargs):
        super().__init__(*strings, **kwargs)
        self._label = self.select_tex("y")

    def saved(self):
        return [self._label]

    def highlight(self):
        self._label.set_color(RED)
        return self


class Marked(MathTex):
    """An equation that keeps its selections in containers of its own."""

    def __init__(self, *strings, **kwargs):
        super().__init__(*strings, **kwargs)
        self._marks = {"second": [self.select_tex("y")], "others": (frozenset({self.select_tex("x")}),)}

    def saved(self):
        return [self._marks["second"][0], *self._marks["others"][0]]

    def highlight(self):
        self._marks["second"][0].set_color(RED)
        return self


def _as_made(eq):
    return eq


def _copied(eq):
    return eq.copy()


def _loaded(eq):
    import pickle

    return pickle.loads(pickle.dumps(eq))


@pytest.mark.parametrize("through", [_as_made, _copied, _loaded], ids=["as made", "a copy", "unpickled"])
@pytest.mark.parametrize("kind", [Labelled, Marked], ids=["an attribute", "inside a dict, a list and a set"])
def test_a_selection_a_subclass_keeps_is_animated_through_the_view(fake, kind, through) -> None:
    """A selection saved on the equation is the equation's glyphs under another name: a
    chain method that paints it records on the glyph's view, never on the real glyph. A
    copy and an equation read back from a pickle keep theirs, in whatever container."""
    eq = through(kind("x", "y"))
    own = [sel for sel in eq.saved() if sel._equation is eq]
    # The kernel's copy leaves the contents of a set shared with the original, so a copy's
    # set still holds the original's selection; every other one is the equation's own.
    assert own[0] is eq.saved()[0] and (through is _copied or len(own) == len(eq.saved()))
    taken = eq._taken_with()
    assert all(any(sel is t for t in taken) for sel in own)
    pl = play(eq, eq.animate.highlight())
    x, y = eq.declare_glyphs()
    assert tuple(y.get_color()) == pytest.approx(tuple(WHITE))  # the base is the author's, untouched
    np.testing.assert_allclose(pl.prop(y, P.FillColor, 12), mix(WHITE, RED, 12), atol=1e-6)
    np.testing.assert_allclose(pl.prop(x, P.FillColor, 30), tuple(WHITE), atol=1e-6)
