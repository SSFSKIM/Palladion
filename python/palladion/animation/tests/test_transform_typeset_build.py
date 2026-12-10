"""A morph of typeset subjects built the way a script runs (`palladion.run(scene)` with
`--build`, its measurements from the typesetting library's tool): one export, handed to
the daemon, whose package check refuses a morph that ends at an equation or a text drawn
by its glyphs. The wire-level tests (`test_transform_typeset`) never reach that check.
Needs the release build's palladiond and pld-typeset-corpus: skips without them, unless
PALLADION_REQUIRE_PLD_IR=1."""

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
    if case == "number":
        a = DecimalNumber(3.14)
        return a, ReplacementTransform(a, DecimalNumber(42.5))
    a = MathTex("x", "+", "y")  # reddened, then morphed
    return a, Sequential(FadeToColor(a, RED), ReplacementTransform(a, MathTex("x", "-", "y")))


@pytest.mark.parametrize("case", ["equation into fewer glyphs", "copy of an equation into more glyphs", "text",
                                  "number", "reddened equation"])
def test_a_typeset_morph_builds_through_the_daemon(case, release, tmp_path) -> None:
    from palladion import runner

    subject, play = _cell(case)
    scene = Scene(fps=30)
    scene.add(subject)
    scene.timeline = Sequential(play, Wait(1 / 30))
    out = tmp_path / "out"
    status = runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / "cell.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    m = Model(scene.to_wire())
    kinds = set()
    for i in range(m.comp.NodesLength()):
        n = m.comp.Nodes(i)
        if n.KindType() != fb.NodeKind.Path2D:
            continue
        path = fb.Path2D()
        path.Init(n.Kind().Bytes, n.Kind().Pos)
        if path.SourceType() == fb.PathSource.Morph:
            morph = fb.Morph()
            morph.Init(path.Source().Bytes, path.Source().Pos)
            kinds |= {m.comp.Nodes(morph.Source()).KindType(), m.comp.Nodes(morph.Target()).KindType()}
    assert kinds == {fb.NodeKind.Glyph}, kinds
