"""A morph of typeset subjects built the way a script runs (`palladion.run(scene)` with
`--build`, its measurements from the typesetting library's tool): one export, handed to
the daemon, whose package check refuses a morph that ends at an equation or a text drawn
by its glyphs. The wire-level tests (`test_transform_typeset`) never reach that check.
What is asserted is read from the package the run wrote, which holds what the author's
one export built. Needs the release build's palladiond and pld-typeset-corpus: skips
without them, unless PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
from pathlib import Path

import pytest

from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.tests.wiremodel import Model


@pytest.fixture(scope="module")
def daemon():
    """A runtime directory for this module's own daemon; the tool's path."""
    from palladion.client import Client, default_daemon
    from palladion.tex.structure import typeset_tool

    tool = typeset_tool()
    if tool is None or not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond or pld-typeset-corpus: build the release preset")
        pytest.skip("no palladiond or pld-typeset-corpus (build the release preset)")
    rt = Path("/tmp") / f"pldrt-v5-typeset-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    with pytest.MonkeyPatch.context() as mp:
        mp.setenv("PALLADION_RUNTIME_DIR", str(rt))
        try:
            yield tool
        finally:
            Client().stop(wait=10)
            shutil.rmtree(rt, ignore_errors=True)


@pytest.fixture
def release(daemon):
    """The tool's provider, set (the measure slot is emptied for every test)."""
    from palladion.tex.structure import TypesetToolProvider

    with using_measure_provider(TypesetToolProvider(daemon)) as p:
        yield p


def _cell(case: str):
    from palladion import (RED, DecimalNumber, FadeToColor, MathTex, ReplacementTransform, Text,
                           TransformFromCopy)

    if case == "equation into fewer glyphs":
        a = MathTex("a^2", "+", "b^2")
        return a, ReplacementTransform(a, MathTex("c^2"))
    if case == "copy of an equation into more glyphs":
        a = MathTex("c^2")
        return a, TransformFromCopy(a, MathTex("a^2", "+", "b^2"))
    if case == "text":
        a = Text("Hello")
        return a, ReplacementTransform(a, Text("World"))
    if case == "part of an equation":  # drawn inside the equation on screen; the rest stays
        a = MathTex("a^2", "+", "b^2")
        return a, ReplacementTransform(a[0], MathTex("c").shift([0.0, 1.5, 0.0]))
    if case == "copy of a part of an equation":
        a = MathTex("a^2", "+", "b^2")
        return a, TransformFromCopy(a[2], MathTex("x", "+", "y").shift([0.0, 1.5, 0.0]))
    if case == "letter of a text":
        a = Text("Hello")
        return a, ReplacementTransform(a[0], Text("J").shift([0.0, 1.5, 0.0]))
    if case == "number":
        a = DecimalNumber(3.14)
        return a, ReplacementTransform(a, DecimalNumber(42.5))
    a = MathTex("x", "+", "y")  # reddened, then morphed
    return a, Sequential(FadeToColor(a, RED), ReplacementTransform(a, MathTex("x", "-", "y")))


def _built(package: Path) -> list[tuple[int, int, tuple, tuple]]:
    """Each morph of the built package (what an author's one export built): its source's
    and its target's node kind, and the paint its bake holds for each end (fill rgb,
    fill opacity, stroke rgb, stroke opacity, stroke width, at the morph's start and
    end)."""
    from palladion.ir import container

    c = container.read(package.read_bytes())
    pkg = fb.ScenePackage.GetRootAs(c.ir, 0)
    nodes = pkg.Composition()
    baked = pkg.Baked()
    bakes = {}
    for k in range(baked.MorphsLength()):
        b = baked.Morphs(k)
        data = fb.MorphData.GetRootAs(c.resources[b.Data().Index()][1], 0)
        bakes[b.Node()] = (tuple(data.SourceStyleAsNumpy().tolist()), tuple(data.TargetStyleAsNumpy().tolist()))
    out = []
    for i in range(nodes.NodesLength()):
        n = nodes.Nodes(i)
        if n.KindType() != fb.NodeKind.Path2D:
            continue
        path = fb.Path2D()
        path.Init(n.Kind().Bytes, n.Kind().Pos)
        if path.SourceType() == fb.PathSource.Morph:
            morph = fb.Morph()
            morph.Init(path.Source().Bytes, path.Source().Pos)
            out.append((nodes.Nodes(morph.Source()).KindType(), nodes.Nodes(morph.Target()).KindType(), *bakes[i]))
    return out


def _red() -> tuple:
    """The fill a square's `FadeToColor(RED)` comes to, on the wire."""
    from palladion import RED, FadeToColor, Square

    square = Square()
    square.node.key = "sq"
    scene = Scene(fps=30)
    scene.add(square)
    scene.timeline = Sequential(FadeToColor(square, RED))
    m = Model(scene.to_wire())
    [clip] = m.clips(m.node("sq"), fb.PropertyId.FillColor)
    return m.clip_value(clip, 1.0, (1.0, 1.0, 1.0))


@pytest.mark.parametrize("case", ["equation into fewer glyphs", "copy of an equation into more glyphs", "text",
                                  "number", "reddened equation", "part of an equation",
                                  "copy of a part of an equation", "letter of a text"])
def test_a_typeset_morph_builds_through_the_daemon(case, release, tmp_path) -> None:
    """The package the run built morphs glyphs into glyphs, each end's paint baked; a
    reddened equation's glyphs start the morph red."""
    from palladion import runner

    subject, play = _cell(case)
    scene = Scene(fps=30)
    scene.add(subject)
    scene.timeline = Sequential(play, Wait(1 / 30))
    out = tmp_path / "out"
    status = runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / "cell.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    morphs = _built(out / "cell.pldn")
    assert morphs and {(s, t) for s, t, _, _ in morphs} == {(fb.NodeKind.Glyph, fb.NodeKind.Glyph)}
    if case == "reddened equation":
        red = _red()
        for _, _, source, target in morphs:
            assert source[:3] == pytest.approx(red) and target[:3] == pytest.approx((1.0, 1.0, 1.0))


def _runs(scene, tmp_path, name: str) -> None:
    from palladion import runner

    out = tmp_path / name
    status = runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / f"{name}.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())


def test_an_equation_after_a_replacement_of_its_part_is_refused_and_naming_the_target_builds(release, tmp_path) -> None:
    """Manim's clean-up puts the target among the equation's members, so a later `FadeOut`
    of the equation takes it too; here it would stay: refused, and the remedy as worded,
    `Group(owner, target)` after the morph, builds."""
    from palladion import FadeOut, Group, MathTex, ReplacementTransform

    def scene_of(named: bool):
        eq, c = MathTex("a^2", "+", "b^2"), MathTex("c").shift([0.0, 1.5, 0.0])
        scene = Scene(fps=30)
        scene.add(eq)
        scene.timeline = Sequential(ReplacementTransform(eq[0], c), FadeOut(Group(eq, c) if named else eq))
        return scene

    with pytest.raises(NotImplementedError, match=r"FadeOut at .* acts on <MathTex>, inside which ReplacementTransform "
                                                  r"at .* Name it with the owner, Group\(owner, target\) in place of "
                                                  r"the owner, in an animation played after ReplacementTransform in a "
                                                  r"Sequential"):
        scene_of(False).to_wire()
    _runs(scene_of(True), tmp_path, "named")


def test_a_part_of_a_translucent_equation_is_refused_and_each_remedy_named_builds(release, tmp_path) -> None:
    """An equation whose node is at opacity 0.5: a replacement of its part is refused,
    naming the rewrites, each of which builds: the equation at opacity 1, the equation
    morphed itself, and a copy of the part morphed."""
    from palladion import MathTex, ReplacementTransform, TransformFromCopy

    def scene_of(form: str, opacity: float = 0.5):
        eq, c = MathTex("a^2", "+", "b^2"), MathTex("c").shift([0.0, 1.5, 0.0])
        eq.node.opacity = opacity
        scene = Scene(fps=30)
        scene.add(eq)
        play = {"part": ReplacementTransform(eq[0], c), "itself": ReplacementTransform(eq, c),
                "copy": TransformFromCopy(eq[0], c)}[form]
        scene.timeline = Sequential(play, Wait(1 / 30))
        return scene

    with pytest.raises(NotImplementedError, match=r"replaces .*, drawn inside MathTex, whose opacity when it starts is "
                                                  r"0.5: .*Bring MathTex to opacity 1 before ReplacementTransform "
                                                  r"starts .*, morph MathTex itself, or keep the part and morph a copy "
                                                  r"of it: TransformFromCopy\(part, target\)$"):
        scene_of("part").to_wire()
    _runs(scene_of("part", opacity=1.0), tmp_path, "opaque")
    _runs(scene_of("itself"), tmp_path, "itself")
    _runs(scene_of("copy"), tmp_path, "copy")
