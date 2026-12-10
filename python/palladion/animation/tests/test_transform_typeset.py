"""A morph of typeset subjects (C3 V5 M3): the morph declares an equation's or a text's
glyphs before it walks the two families, so its pairs are glyphs, as Manim's
`Transform` pairs the glyph paths (an undeclared equation would be one member, a node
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
    from palladion import MathTex, Square, Text, VGroup

    if kind == "equation":
        return MathTex("a^2", "+", "b^2"), MathTex("c^2")
    if kind == "text":
        return Text("abc"), Text("de")
    return VGroup(MathTex("x"), Square()), VGroup(Square(), Square())


def _provider(kind: str):
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.text.tests.conftest import Letters

    return Letters() if kind == "text" else FakeStructures()


@pytest.mark.parametrize("cls_name", ["ReplacementTransform", "TransformFromCopy"])
@pytest.mark.parametrize("kind", ["equation", "text", "group with an equation"])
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
    for i in range(m.comp.NodesLength()):
        n = m.comp.Nodes(i)
        if n.KindType() != fb.NodeKind.Path2D:
            continue
        path = fb.Path2D()
        path.Init(n.Kind().Bytes, n.Kind().Pos)
        if path.SourceType() != fb.PathSource.Morph:
            continue
        morph = fb.Morph()
        morph.Init(path.Source().Bytes, path.Source().Pos)
        clips = m.clips(i, fb.PropertyId.Opacity)
        at = [m.clip_value(clips[0], p, (1.0,))[0] for p in (0.0, 1.0)] if clips else [1.0, 1.0]
        out.append((m.keys[morph.Source()], m.keys[morph.Target()], *at))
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


@pytest.fixture
def fake():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p
