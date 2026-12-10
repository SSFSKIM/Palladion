"""`TransformMatchingShapes` of equations and texts (C3 V5 M3; AD8): a glyph is keyed by
the outline signature the daemon's `measure` reports (`Item.shape`), so the glyphs of
one outline go into each other and the rest fade, as Manim's shape key pairs them.
pld-ir evaluates no glyph-drawn equation until K9.b, so the pairing is checked on the
wire against Manim's (`v5_transform_matching_typeset`), with the daemon's structures as
recorded (`signed.py`); the daemon's own run builds it (the tests at the end)."""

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

from . import golden, signed
from .test_transform_typeset import _end, _morph_nodes

CASES = golden.load("v5_transform_matching_typeset")


def _keyed(kind: str, source: str, side: str):
    """The subject, its glyphs declared and keyed `<side><index>` in Manim's order."""
    m = signed.make(kind, source)
    for i, g in enumerate(m.declare_glyphs()):
        g.node.key = f"{side}{i}"
    return m


def _played(case: dict, cls_name: str = "TransformMatchingShapes"):
    import palladion

    a, b = _keyed(case["kind"], case["source"], "s"), _keyed(case["kind"], case["target"], "t")
    assert [len(a.declare_glyphs()), len(b.declare_glyphs())] == case["glyphs"]
    scene = Scene(fps=30)
    scene.add(a)
    play = getattr(palladion, cls_name)(a, b, key="m")
    scene.timeline = Sequential(play, Wait(1 / 30))
    return scene, play


def _pairs(m: Model) -> list:
    """Each morph node's `[source index, source faded, target index, target faded]` (a
    faded copy is drawn at opacity 0 at its end), sorted."""
    out = []
    for i in _morph_nodes(m):
        source, target = _end(m, i)
        clips = m.clips(i, fb.PropertyId.Opacity)
        at = [m.clip_value(clips[0], p, (1.0,))[0] for p in (0.0, 1.0)] if clips else [1.0, 1.0]
        out.append([int(m.keys[source][1:]), round(at[0], 12) == 0.0, int(m.keys[target][1:]), round(at[1], 12) == 0.0])
    return sorted(out)


def _faded_out(m: Model, count: int) -> list:
    """The source glyphs an opacity clip fades from 1 toward 0 (half way at the middle:
    the rate is smooth; at its end the glyph is off screen, restored as Manim restores)."""
    out = []
    for i in range(count):
        clips = m.clips(m.node(f"s{i}"), fb.PropertyId.Opacity)
        if clips and [round(m.clip_value(clips[-1], p, (1.0,))[0], 12) for p in (0.0, 0.5)] == [1.0, 0.5]:
            out.append(i)
    return out


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_glyphs_pair_and_fade_as_manims(case) -> None:
    """Manim's pairs (as a set: the order of the keys is the named difference), the
    source glyphs that fade out, and the target glyphs whose copies fade in, from 0 to
    their own opacity."""
    with using_measure_provider(signed.signed()):
        scene, play = _played(case)
        m = Model(scene.to_wire())
    assert _pairs(m) == case["pairs"]
    assert _faded_out(m, case["glyphs"][0]) == case["out"]
    _, inner = play._ready()
    copies = [a for a in inner if getattr(a, "_target_copy", False)]
    brought = sorted(int(g.node.key[1:]) for a in copies for g in a._originals)
    assert brought == case["in"]
    for a in copies:
        for g in a.mobject.family_members_with_points():
            [clip] = m.clips(m.node(g.node.key), fb.PropertyId.Opacity)
            assert [round(m.clip_value(clip, p, (1.0,))[0], 12) for p in (0.0, 1.0)] == [0.0, 1.0]


def test_the_recorded_structures_are_the_daemons(tmp_path, monkeypatch) -> None:
    """`signed_structures.json` is what the daemon of this checkout answers."""
    from palladion.client import Client, Roots, default_daemon

    if not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond: build the release preset")
        pytest.skip("no palladiond (build the release preset)")
    rt = Path("/tmp") / f"pldrt-v5-signed-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    root = tmp_path / "project"
    (root / "cache").mkdir(parents=True)
    client = Client(roots=Roots(project=root.resolve(), cache=(root / "cache").resolve())).connect()
    try:
        assert signed.record(client) == json.loads(signed.RECORDED.read_text())
    finally:
        client.close()
        Client().stop(wait=10)
        shutil.rmtree(rt, ignore_errors=True)


# -- refusals, each with its remedy as worded --------------------------------------------
def test_a_glyph_with_no_signature_is_refused_and_replacement_transform_builds() -> None:
    """A provider that reports no signature (the stand-in's; `TypesetToolProvider`'s) leaves
    the glyphs with no key: refused, naming the cause. The remedy `ReplacementTransform`
    builds under the same provider; the other, `palladion.run`, is the daemon's build below."""
    from palladion.tex.tests.conftest import FakeStructures

    case = CASES[0]
    with using_measure_provider(FakeStructures()):
        scene, _ = _played(case)
        with pytest.raises(NotImplementedError, match=r"TransformMatchingShapes: <TexGlyph 0 'x' of MathTex> has no "
                                                      r"shape key: .*the measure provider FakeStructures reported "
                                                      r"none for it\. Build the scene with palladion\.run\(scene\), "
                                                      r"whose provider is the daemon's measure, or morph it with "
                                                      r"ReplacementTransform"):
            scene.to_wire()
        scene, _ = _played(case, "ReplacementTransform")
        m = Model(scene.to_wire())
    assert len(_morph_nodes(m)) == 4


def _rules(width: float, shape: bytes, at: float):
    """A structure of one rule, `width` em long, 0.04 em thick (or 0.028 at the script
    size `at` < 1, every length scaled), its signature `shape`."""
    from palladion.tex.structure import Item, Structure, SyntaxNode

    w, h = width * at, 0.04 * at
    return Structure((Item(source=(0, 1), node=1, ink=(0.0, -h / 2, w, h / 2), rule=True, shape=shape),),
                     (SyntaxNode(None, 0, 1, "ScopeRoot"), SyntaxNode(0, 0, 1, "Rule")))


@pytest.mark.parametrize("scaled", [True, False])
def test_rules_of_one_shape_at_two_sizes_are_refused_and_replacement_transform_builds(scaled) -> None:
    """Two rules, the second the first at 0.7 of its size: Manim's key (centred, unit
    height) is one, the signatures (a rule's outline keeps its size) two: refused, and
    the remedy `ReplacementTransform` builds. The control: a rule of another shape (not
    a scale of the first) is another key in both, and builds."""
    from palladion import MathTex, ReplacementTransform, TransformMatchingShapes
    from palladion.tex.structure import RecordedStructure

    other = _rules(0.5, b"b", 0.7) if scaled else _rules(0.9, b"b", 0.7)
    with using_measure_provider(RecordedStructure({"A": _rules(0.5, b"a", 1.0), "B": other})):
        for cls in (TransformMatchingShapes, ReplacementTransform):
            a, b = MathTex("A"), MathTex("B")
            scene = Scene(fps=30)
            scene.add(a)
            scene.timeline = Sequential(cls(a, b), Wait(1 / 30))
            if cls is TransformMatchingShapes and scaled:
                with pytest.raises(NotImplementedError, match=r"are rules of one shape at two sizes: Manim's key .* "
                                                              r"Morph the two objects with ReplacementTransform"):
                    scene.to_wire()
            else:
                assert scene.to_wire()


def test_a_key_map_names_a_glyph_by_its_handle_or_its_signature() -> None:
    """`key_map` holds shape keys: a glyph's handle names its signature (`shape_key`), so
    `{a's +: b's minus}` fade-transforms the plus into the minus, as Manim's `key_map`
    of the two keys does."""
    from palladion import TransformMatchingShapes
    from palladion.morph.matching import Signature, shape_key

    with using_measure_provider(signed.signed()):
        for by_handle in (True, False):
            a, b = signed.make("math", "x^x + a"), signed.make("math", "x - x")
            ga, gb = a.declare_glyphs(), b.declare_glyphs()
            assert shape_key(ga[2]) == Signature(ga[2].item.shape) and shape_key(ga[0]) == shape_key(gb[0])
            km = {ga[2]: gb[1]} if by_handle else {shape_key(ga[2]): shape_key(gb[1])}
            scene = Scene(fps=30)
            scene.add(a)
            t = TransformMatchingShapes(a, b, key_map=km, key="t")
            scene.timeline = Sequential(t, Wait(1 / 30))
            scene.to_wire()
            _, inner = t._ready()
            pieces = [x for x in inner if type(x).__name__ == "FadeTransformPieces"]
            assert len(pieces) == 1
            assert [m for g in pieces[0].mobject.submobjects for m in g.submobjects] == [ga[2]]
            assert [m for g in pieces[0].target_mobject.submobjects for m in g.submobjects] == [gb[1]]


# -- the daemon's build ------------------------------------------------------------------
@pytest.fixture(scope="module")
def daemon():
    """A runtime directory for this module's own daemon."""
    from palladion.client import Client, default_daemon

    if not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond: build the release preset")
        pytest.skip("no palladiond (build the release preset)")
    rt = Path("/tmp") / f"pldrt-v5-matching-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    with pytest.MonkeyPatch.context() as mp:
        mp.setenv("PALLADION_RUNTIME_DIR", str(rt))
        try:
            yield
        finally:
            Client().stop(wait=10)
            shutil.rmtree(rt, ignore_errors=True)


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_daemons_run_builds_the_pairs(case, daemon, tmp_path) -> None:
    """`palladion.run` with no provider set measures through the daemon (its provider
    reports each glyph's signature: the refusal's remedy as worded): the package the run
    built holds one morph per Manim pair, glyph into glyph, each end's paint baked."""
    from palladion import runner
    from palladion.mobject.typeset import current_measure_provider

    from .test_transform_typeset_build import _built

    import palladion

    with using_measure_provider(None):
        assert current_measure_provider() is None
        a, b = signed.make(case["kind"], case["source"]), signed.make(case["kind"], case["target"])
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b, key="m"), Wait(1 / 30))
        out = tmp_path / "out"
        status = runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / "cell.py")
        assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    morphs = _built(out / "cell.pldn")
    assert len(morphs) == len(case["pairs"])
    assert {(s, t) for s, t, _, _ in morphs} == {(fb.NodeKind.Glyph, fb.NodeKind.Glyph)}
