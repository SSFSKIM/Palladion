"""A morph of typeset subjects (C3 V5 M3): the morph names both ends (`_members_needed`),
and the hand-over declares an equation's or a text's glyphs before any play prepares,
so its pairs are glyphs, as Manim's `Transform` pairs the glyph paths (an undeclared equation would be one member, a node
drawn by glyph children, which no morph can take as an end). The pairing is checked against
Manim's (`v5_transform_typeset`) on structures that need no daemon; `test_transform_typeset_build`
has the drawn frames."""

from __future__ import annotations

import pytest

from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.tests.wiremodel import Model

from . import golden

CASES = golden.load("v5_transform_typeset")


def _subjects(kind: str):
    from palladion import DecimalNumber, MathTex, Square, Text, VGroup

    if kind == "equation":
        return MathTex("a^2", "+", "b^2"), MathTex("c^2")
    if kind == "text":
        return Text("abc"), Text("de")
    if kind == "number":
        return DecimalNumber(3.14), DecimalNumber(42.5)
    return VGroup(MathTex("x"), Square()), VGroup(Square(), Square())


def _provider(kind: str):
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.text.tests.conftest import Letters

    return Letters() if kind == "text" else FakeStructures()


@pytest.mark.parametrize("cls_name", ["ReplacementTransform", "TransformFromCopy"])
@pytest.mark.parametrize("kind", ["equation", "text", "number", "group with an equation"])
def test_a_morph_of_a_typeset_subject_pairs_its_glyphs(cls_name, kind) -> None:
    """Every morph node's ends are leaves (glyphs, or paths), never the equation's or
    the text's own node, on both sides."""
    import palladion
    from palladion.core import Equation, Glyph, Text

    with using_measure_provider(_provider(kind)):
        a, b = _subjects(kind)
        scene = Scene(fps=30)
        scene.add(a)
        play = getattr(palladion, cls_name)(a, b, key="m")
        scene.timeline = Sequential(play, Wait(1 / 30))
        scene.to_wire()
        ends = [h.node for s, _, t, _ in golden.pairs(play) for h in (s, t)]
    assert ends and not any(isinstance(n, (Equation, Text)) for n in ends), [type(n).__name__ for n in ends]
    assert any(isinstance(n, Glyph) for n in ends)


def keyed_pairs(play) -> list:
    """`[source index, source faded, target index, target faded]` of each pair, by the ends' keys (`s3`, `t0`)."""
    return [[int(s.node.key[1:]), sf, int(t.node.key[1:]), tf] for s, sf, t, tf in golden.pairs(play)]


@pytest.mark.parametrize("cls_name", ["ReplacementTransform", "Transform"])
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyph_pairs_are_manims(case, cls_name, fake) -> None:
    """Each aligned pair, in Manim's order: which glyph of the source morphs into which
    of the target, and which end is a faded copy (Manim's repeated member)."""
    import palladion
    from palladion import MathTex

    a, b = MathTex(*case["source"]), MathTex(*case["target"])
    for side, eq in (("s", a), ("t", b)):
        for i, g in enumerate(eq.declare_glyphs()):
            g.node.key = f"{side}{i}"
    assert [len(a.declare_glyphs()), len(b.declare_glyphs())] == case["glyphs"]
    scene = Scene(fps=30)
    scene.add(a)
    play = getattr(palladion, cls_name)(a, b)
    scene.timeline = Sequential(play, Wait(1 / 30))
    scene.to_wire()
    assert keyed_pairs(play) == case["pairs"]


@pytest.mark.parametrize("first", ["FadeToColor", "FadeIn"])
def test_what_an_earlier_play_did_to_the_equation_reaches_the_glyphs_the_morph_takes(first, fake) -> None:
    """The morph names both ends (`_members_needed`), so the hand-over declares the glyphs
    before any play prepares: the first export is the second's, byte for byte (before the
    morph declared them, the first export morphed the equation's own node and only a
    second export paired the glyphs),
    and the glyphs the morph starts from are the ones the earlier play reddened or
    faded in (a fade in on the equation's own node, which draws its glyphs)."""
    from palladion import RED, FadeIn, FadeToColor, MathTex, ReplacementTransform, Square

    eq = MathTex("x", "+", "y")
    eq.node.key = "eq"
    scene = Scene(fps=10)
    scene.add(eq)
    play = FadeToColor(eq, RED) if first == "FadeToColor" else FadeIn(eq)
    change = ReplacementTransform(eq, MathTex("x", "-", "y"))
    scene.timeline = Sequential(play, change)
    wire, index = golden.written(scene)
    sources = [index[id(s.node)] for s, *_ in golden.pairs(change)]
    assert scene.to_wire() == wire
    m = Model(wire)
    e = m.node("eq")
    glyphs = [i for i, p in enumerate(m.parents) if p == e]
    assert len(glyphs) == 3 and sources == glyphs
    if first == "FadeToColor":
        red = Square()
        red.node.key = "red"
        control = Scene(fps=10)
        control.add(red)
        control.timeline = Sequential(FadeToColor(red, RED))
        c = Model(control.to_wire())
        [clip] = c.clips(c.node("red"), fb.PropertyId.FillColor)
        want = c.clip_value(clip, 1.0, (1.0, 1.0, 1.0))
        for g in glyphs:
            [clip] = m.clips(g, fb.PropertyId.FillColor)
            assert m.clip_value(clip, 1.0, m.base[(g, fb.PropertyId.FillColor)]) == want
    else:
        [clip] = m.clips(e, fb.PropertyId.Opacity)
        assert [m.clip_value(clip, p, (1.0,)) for p in (0.0, 1.0)] == [(0.0,), (1.0,)]
        assert not any(m.clips(g, fb.PropertyId.Opacity) for g in glyphs)


def test_a_lagged_fade_in_before_a_morph_staggers_the_glyphs_in_the_one_export(fake) -> None:
    """`FadeIn(eq, lag_ratio=0.5)` and then a morph of `eq`: Manim fades the three glyphs
    in one after another (each over half the play, a quarter apart); the one export an
    author's run makes holds that stagger."""
    from palladion import FadeIn, MathTex, ReplacementTransform

    eq = MathTex("x", "+", "y")
    eq.node.key = "eq"
    scene = Scene(fps=10)
    scene.add(eq)
    scene.timeline = Sequential(FadeIn(eq, lag_ratio=0.5), ReplacementTransform(eq, MathTex("x", "-", "y")))
    m = Model(scene.to_wire())
    e = m.node("eq")
    glyphs = [i for i, p in enumerate(m.parents) if p == e]
    clips = [m.clips(g, fb.PropertyId.Opacity) for g in glyphs]
    assert len(glyphs) == 3 and all(len(c) == 1 for c in clips), "the equation fades in as one node"
    at = [[round(m.clip_value(c[0], p, (1.0,))[0], 12) for c in clips] for p in (0.25, 0.5, 0.75)]
    assert at == [[0.5, 0.0, 0.0], [1.0, 0.5, 0.0], [1.0, 1.0, 0.5]]


@pytest.fixture
def fake():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p
