"""A morph of typeset subjects built the way a script runs (`palladion.run(scene)` with
`--build`, its measurements from the typesetting library's tool): one export, handed to
the daemon, whose package check refuses a morph that ends at an equation or a text drawn
by its glyphs. The wire-level tests (`test_transform_typeset`) never reach that check.
What is asserted is read from the package the run wrote, which holds what the author's
one export built. Needs the release build's palladiond and pld-measure: skips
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

from . import golden


@pytest.fixture(scope="module")
def daemon():
    """A runtime directory for this module's own daemon; the tool's path."""
    from palladion.client import Client, default_daemon
    from palladion.tex.structure import typeset_tool

    tool = typeset_tool()
    if tool is None or not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond or pld-measure: build the release preset")
        pytest.skip("no palladiond or pld-measure (build the release preset)")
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
                                  "number", "reddened equation"])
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


_AFTER_WRITE = golden.load("v5_transform_after_write_typeset")
_COPIES = [c for c in _AFTER_WRITE if c["steps"][-1][2] == "TransformFromCopy"]
_S08 = [c for c in _AFTER_WRITE if c["name"].startswith("S08")]


def _copy_after_write(arc: float) -> Scene:
    """The owner's S10 and S13 shape (`v5_transform_after_write_typeset`'s steps): `Write(l1)`,
    then `TransformFromCopy(l1[4], l2[2], path_arc=arc)`, three glyphs into five; the source
    part's glyphs keyed `s0`..`s2` and the target's `t0`..`t4`, in their family's order."""
    from palladion import DOWN, MathTex, TransformFromCopy, Write

    l1 = MathTex("a", "+", "b", "=", "xyz")
    l2 = MathTex("y", "=", "abcde").shift(2 * DOWN)
    for prefix, part in (("s", l1[4]), ("t", l2[2])):
        for j, g in enumerate(part.family_members_with_points()):
            g.node.key = f"{prefix}{j}"
    assert (len(l1[4].family_members_with_points()), len(l2[2].family_members_with_points())) == (3, 5)
    scene = Scene(fps=30)
    scene.timeline = Sequential(Write(l1, key="w"), TransformFromCopy(l1[4], l2[2], path_arc=arc, key="m"),
                                Wait(1 / 30))
    return scene


def _s08() -> Scene:
    """S08's line (`tests/parity/transform/elastic.py:177`, the golden's third case):
    `Write(kform)`, then `ReplacementTransform(kform, karith)` of the whole equation at arc
    0, eight glyphs into seventeen; `kform`'s glyphs keyed `s0`..`s7` and `karith`'s
    `t0`..`t16`, in their family's order."""
    import numpy as np

    from palladion import MathTex, ReplacementTransform, Write

    kform = MathTex(r"K = \tfrac{1}{2} m v^2", color="#6FCF8B", font_size=30).move_to(np.array([0.0, -2.95, 0.0]))
    karith = MathTex(r"\tfrac{1}{2}(2)(3.0)^2 = 9.0\ \text{J}", color="#6FCF8B",
                     font_size=26).move_to(np.array([0.0, -2.95, 0.0]))
    def declared(h) -> None:  # an equation declares its members when they are read, as the morph reads them
        for k in h.submobjects:
            declared(k)

    for prefix, whole in (("s", kform), ("t", karith)):
        declared(whole)
        for j, g in enumerate(whole.family_members_with_points()):
            g.node.key = f"{prefix}{j}"
    assert (len(kform.family_members_with_points()), len(karith.family_members_with_points())) == (8, 17)
    scene = Scene(fps=30)
    scene.timeline = Sequential(Write(kform, run_time=2.0, key="w"),
                                ReplacementTransform(kform, karith, run_time=1.6, key="m"), Wait(1 / 30))
    return scene


def _ends(model, key: str) -> tuple[str, str]:
    """The keys of the nodes the morph node `key` morphs from and into, on the wire."""
    n = model.comp.Nodes(model.node(key))
    path = fb.Path2D()
    path.Init(n.Kind().Bytes, n.Kind().Pos)
    assert path.SourceType() == fb.PathSource.Morph, key
    morph = fb.Morph()
    morph.Init(path.Source().Bytes, path.Source().Pos)
    return model.keys[morph.Source()], model.keys[morph.Target()]


@pytest.mark.parametrize("case", _COPIES, ids=lambda c: c["name"])
def test_a_copy_of_a_written_equations_part_into_more_glyphs_along_an_arc_builds_and_draws_manims_alpha(
        case, release, tmp_path) -> None:
    """Manim repeats two source glyphs as faded copies, so the morph's opacity reads each
    end's paint, which the `Write` changed on the way to its authored value; the morph takes
    the value the `Write` leaves (it was refused: "Write changes the fill_opacity of
    <TexGlyph ...>"). The package the run built morphs glyphs into glyphs, one morph per
    target glyph, each end's fill baked at the authored 1. Each morph node is Manim's pair of
    the same target glyph (`pairs_at`), from the same source glyph where its source is one,
    and draws that pair's alpha at each frame: the morph node's opacity times the baked fill
    between its ends (two faded copies coming on as the rate, three glyphs at 1). The glyph
    outlines, LaTeX's in Manim, are not compared."""
    from palladion import runner
    from palladion.rate import smooth

    arc = case["steps"][-1][-1]["path_arc"]
    assert case["before_frames"] == [30] and case["frames"] == 30 and case["rate_func"] == "smooth"
    out = tmp_path / "out"
    status = runner.run(_copy_after_write(arc), ["--build", "--out", str(out)], script=tmp_path / "cell.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    morphs = _built(out / "cell.pldn")
    assert len(morphs) == case["pairs"] and {(s, t) for s, t, _, _ in morphs} == {(fb.NodeKind.Glyph,) * 2}
    for _, _, source, target in morphs:  # fill opacity at the morph's start and end: the authored 1
        assert source[3] == 1.0 and target[3] == 1.0, (source, target)
    model = Model(_copy_after_write(arc).to_wire())
    want = golden.decode(case["style"])  # frames x pairs x 9: fill RGBA, stroke RGBA, width
    at = {}  # morph node -> Manim's pair of the same target glyph
    for i in range(case["pairs"]):
        source, target = _ends(model, f"m.morph.{i}")
        j = next(j for j, (_, _, t, _) in enumerate(case["pairs_at"]) if f"t{t}" == target)
        if source is not None and source.startswith("s"):
            assert source == f"s{case['pairs_at'][j][0]}", (i, source, case["pairs_at"][j])
        at[i] = j
    assert sorted(at.values()) == list(range(case["pairs"]))
    for k in range(case["frames"]):
        a = float(smooth(k / case["frames"]))
        for i, j in at.items():
            node = model.node(f"m.morph.{i}")
            opacity = model.base.get((node, fb.PropertyId.Opacity), (1.0,))
            for clip in model.clips(node, fb.PropertyId.Opacity):
                opacity = model.clip_value(clip, k / case["frames"], opacity)
            drawn = min(max(opacity[0], 0.0), 1.0) * ((1 - a) * 1.0 + a * 1.0)
            assert abs(drawn - want[k, j, 3]) <= 1e-9, (k, i, j, drawn, want[k, j, 3])


@pytest.mark.parametrize("case", _S08, ids=lambda c: c["name"])
def test_s08s_written_equation_replaced_by_one_of_more_glyphs_draws_manims_pairs_and_alpha(
        case, release, tmp_path) -> None:
    """S08's line: Manim pads the written equation's eight glyphs with nine faded copies
    (the first glyph twice, each other once) to meet the seventeen of the one replacing it,
    so the morph's opacity reads each end's paint, which the `Write` changed on the way to
    its authored value (main refused it: "Write changes the fill_opacity of <TexGlyph 0 'K'
    of MathTex>"). The package the run built morphs glyphs into glyphs, one morph per pair,
    each end's fill baked at the authored 1. Each morph node is Manim's pair of the same
    target glyph (`pairs_at`), from the same source glyph, and draws that pair's alpha at
    each of the morph's 48 frames. The glyph outlines, LaTeX's in Manim, are not compared."""
    from palladion import runner
    from palladion.rate import smooth

    assert case["before_frames"] == [60] and case["frames"] == 48 and case["rate_func"] == "smooth"
    assert case["glyphs"] == [8, 17] and [p[1] for p in case["pairs_at"] if p[0] == 0] == [False, True, True]
    out = tmp_path / "out"
    status = runner.run(_s08(), ["--build", "--out", str(out)], script=tmp_path / "cell.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    morphs = _built(out / "cell.pldn")
    assert len(morphs) == case["pairs"] == 17 and {(s, t) for s, t, _, _ in morphs} == {(fb.NodeKind.Glyph,) * 2}
    for _, _, source, target in morphs:  # fill opacity at the morph's start and end: the authored 1
        assert source[3] == 1.0 and target[3] == 1.0, (source, target)
    model = Model(_s08().to_wire())
    want = golden.decode(case["style"])  # frames x pairs x 9: fill RGBA, stroke RGBA, width
    at = {}  # morph node -> Manim's pair of the same target glyph
    for i in range(case["pairs"]):
        source, target = _ends(model, f"m.morph.{i}")
        j = next(j for j, (_, _, t, _) in enumerate(case["pairs_at"]) if f"t{t}" == target)
        assert source == f"s{case['pairs_at'][j][0]}", (i, source, case["pairs_at"][j])
        at[i] = j
    assert sorted(at.values()) == list(range(case["pairs"]))
    for k in range(case["frames"]):
        a = float(smooth(k / case["frames"]))
        for i, j in at.items():
            node = model.node(f"m.morph.{i}")
            opacity = model.base.get((node, fb.PropertyId.Opacity), (1.0,))
            for clip in model.clips(node, fb.PropertyId.Opacity):
                opacity = model.clip_value(clip, k / case["frames"], opacity)
            drawn = min(max(opacity[0], 0.0), 1.0) * ((1 - a) * 1.0 + a * 1.0)
            assert abs(drawn - want[k, j, 3]) <= 1e-9, (k, i, j, drawn, want[k, j, 3])
