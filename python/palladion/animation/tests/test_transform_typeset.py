"""A morph of typeset subjects (C3 V5 M3): the morph names both ends (`_members_needed`),
and the hand-over declares an equation's or a text's glyphs before any play prepares,
so its pairs are glyphs, as Manim's `Transform` pairs the glyph paths (an undeclared equation would be one member, a node
drawn by glyph children, which no morph can take as an end). pld-ir evaluates no
glyph-drawn equation until K9.b, so the pairing is checked on the wire against Manim's
(`v5_transform_typeset`)."""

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
        ends = [n for pr in play._ready() for n in (pr.node.source, pr.node.target)]
    assert ends and not any(isinstance(n, (Equation, Text)) for n in ends), [type(n).__name__ for n in ends]
    assert any(isinstance(n, Glyph) for n in ends)


def _morphs(m: Model) -> list:
    """`(source key, target key, opacity at the start, at the end)` of each morph node on
    the wire, in node order (the pairs' order)."""
    out = []
    for i in _morph_nodes(m):
        source, target = _end(m, i)
        clips = m.clips(i, fb.PropertyId.Opacity)
        at = [m.clip_value(clips[0], p, (1.0,))[0] for p in (0.0, 1.0)] if clips else [1.0, 1.0]
        out.append((m.keys[source], m.keys[target], *at))
    return out


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyph_pairs_on_the_wire_are_manims(case, fake) -> None:
    """Each aligned pair, in Manim's order: which glyph of the source morphs into which
    of the target, and which end is a faded copy (Manim's repeated member, drawn at
    opacity 0 at that end)."""
    from palladion import MathTex, ReplacementTransform

    a, b = MathTex(*case["source"]), MathTex(*case["target"])
    for side, eq in (("s", a), ("t", b)):
        for i, g in enumerate(eq.declare_glyphs()):
            g.node.key = f"{side}{i}"
    assert [len(a.declare_glyphs()), len(b.declare_glyphs())] == case["glyphs"]
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    got = _morphs(Model(scene.to_wire()))
    want = [(f"s{s}", f"t{t}", 0.0 if sf else 1.0, 0.0 if tf else 1.0) for s, sf, t, tf in case["pairs"]]
    assert [(s, t, round(x, 12), round(y, 12)) for s, t, x, y in got] == want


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
    scene.timeline = Sequential(play, ReplacementTransform(eq, MathTex("x", "-", "y")))
    wire = scene.to_wire()
    assert scene.to_wire() == wire
    m = Model(wire)
    e = m.node("eq")
    glyphs = [i for i, p in enumerate(m.parents) if p == e]
    sources = [_end(m, i)[0] for i in _morph_nodes(m)]
    assert len(glyphs) == 3 and sorted(sources) == glyphs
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


def _morph_nodes(m: Model) -> list[int]:
    return [i for i in range(m.comp.NodesLength()) if _end(m, i) is not None]


def _end(m: Model, i: int):
    """(source, target) node of node `i` when it is a morph, else None."""
    n = m.comp.Nodes(i)
    if n.KindType() != fb.NodeKind.Path2D:
        return None
    path = fb.Path2D()
    path.Init(n.Kind().Bytes, n.Kind().Pos)
    if path.SourceType() != fb.PathSource.Morph:
        return None
    morph = fb.Morph()
    morph.Init(path.Source().Bytes, path.Source().Pos)
    return morph.Source(), morph.Target()


@pytest.fixture
def fake():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


# Pinned Manim 0.20.1's opacity of each of five members under `FadeIn(..., lag_ratio=0.5)`
# (`get_sub_alpha` under `smooth`) at p = 0.1, 0.25, 0.5, 0.75, 0.9, 1; FadeOut's is 1 minus it.
_LAGGED_FADE_IN = [
    [0.114036530089456, 0.0, 0.0, 0.0, 0.0],
    [0.929896283454892, 0.070103716545108, 0.0, 0.0, 0.0],
    [1.0, 1.0, 0.5, 0.0, 0.0],
    [1.0, 1.0, 1.0, 0.929896283454892, 0.070103716545108],
    [1.0, 1.0, 1.0, 1.0, 0.885963469910545],
    [1.0, 1.0, 1.0, 1.0, 1.0],
]


@pytest.mark.parametrize("cls", ["FadeIn", "FadeOut"])
def test_a_lagged_fade_of_an_equation_alone_staggers_its_glyphs_as_manim(cls, fake) -> None:
    """`FadeIn(MathTex("a^2", "+", "b^2"), lag_ratio=0.5)` with nothing else on the
    timeline: the fade names its subject (`_members_needed`), so the hand-over declares
    the glyphs and the five fade one after another, each at Manim's alpha; the equation's
    own node fades nothing. FadeOut the same, reversed, until its end, where the subject
    is taken off screen with its opacity as it was (Manim's clean-up, `interpolate(0)`)."""
    import palladion
    from palladion import MathTex

    eq = MathTex("a^2", "+", "b^2")
    eq.node.key = "eq"
    scene = Scene(fps=30)
    if cls == "FadeOut":
        scene.add(eq)
    scene.timeline = Sequential(getattr(palladion, cls)(eq, lag_ratio=0.5))
    m = Model(scene.to_wire())
    e = m.node("eq")
    glyphs = [i for i, p in enumerate(m.parents) if p == e]
    assert len(glyphs) == 5 and not m.clips(e, fb.PropertyId.Opacity)
    clips = [m.clips(g, fb.PropertyId.Opacity) for g in glyphs]
    assert all(len(c) == 1 for c in clips)
    for p, want in zip((0.1, 0.25, 0.5, 0.75, 0.9, 1.0), _LAGGED_FADE_IN, strict=True):
        if cls == "FadeOut" and p == 1.0:
            continue
        got = [m.clip_value(c[0], p, (1.0,))[0] for c in clips]
        expect = want if cls == "FadeIn" else [1.0 - w for w in want]
        assert got == pytest.approx(expect, abs=1e-12), p


@pytest.mark.parametrize("cls", ["FadeIn", "FadeOut"])
def test_a_fade_of_an_equation_with_no_lag_stays_one_node(cls, fake) -> None:
    """With no lag the fade names nothing: the equation fades on its own node, its
    glyphs undeclared, as before."""
    import palladion
    from palladion import MathTex

    eq = MathTex("a^2", "+", "b^2")
    eq.node.key = "eq"
    scene = Scene(fps=30)
    if cls == "FadeOut":
        scene.add(eq)
    play = getattr(palladion, cls)(eq)
    assert play._members_needed() == []
    scene.timeline = Sequential(play)
    m = Model(scene.to_wire())
    e = m.node("eq")
    assert len(m.clips(e, fb.PropertyId.Opacity)) == 1
    assert not [i for i, p in enumerate(m.parents) if p == e] and eq._glyphs is None


def test_a_lagged_wiggle_of_an_equation_is_refused_and_one_with_no_lag_builds(fake) -> None:
    """Under a lag Manim wiggles each glyph of an equation in turn. The lag names the
    equation, so its glyphs are its drawn members, and the equation's node carries them,
    which one transform cannot stagger: refused, where it wiggled the equation as one
    member. With no lag it wiggles whole, as Manim's does."""
    from palladion import MathTex, Wiggle

    for lag, refused in ((0.5, True), (0.0, False)):
        eq = MathTex("a^2", "+", "b^2")
        scene = Scene(fps=30)
        scene.add(eq)
        scene.timeline = Sequential(Wiggle(eq, lag_ratio=lag))
        if refused:
            with pytest.raises(NotImplementedError, match=r"Wiggle\(lag_ratio=\.\.\.\) staggers the drawn members"):
                scene.to_wire()
        else:
            scene.to_wire()
