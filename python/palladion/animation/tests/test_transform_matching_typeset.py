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


def _do(b, case: dict) -> None:
    """What the case does to its target before the play (a stretch, an even scale)."""
    for method, args in case.get("target_do", ()):
        getattr(b, method)(*args)


# Where this side's pairs are not Manim's, by a named difference (morph/matching.py):
# what it pairs instead. Text in a script is the face's one glyph here (one signature),
# where Manim's LaTeX template sets it in another optical design: the raised k goes into
# the k as a faded copy's partner instead of fading out.
NAMED = {"text k to the k into text k": {"pairs": [[0, False, 0, False], [1, False, 0, True]], "out": [], "in": []}}


def _played(case: dict, cls_name: str = "TransformMatchingShapes"):
    import palladion

    a, b = _keyed(case["kind"], case["source"], "s"), _keyed(case["kind"], case["target"], "t")
    _do(b, case)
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
    want = NAMED.get(case["name"], case)
    if want is not case:  # the named difference: Manim's differs, and this side's is asserted
        assert (case["pairs"], case["out"], case["in"]) != (want["pairs"], want["out"], want["in"])
    with using_measure_provider(signed.signed()):
        scene, play = _played(case)
        m = Model(scene.to_wire())
    assert _pairs(m) == want["pairs"]
    assert _faded_out(m, case["glyphs"][0]) == want["out"]
    _, inner = play._ready()
    copies = [a for a in inner if getattr(a, "_target_copy", False)]
    brought = sorted(int(g.node.key[1:]) for a in copies for g in a._originals)
    assert brought == want["in"]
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
NO_KEY = (r"TransformMatchingShapes: <TexGlyph 0 'x' of MathTex> has no shape key: .*the provider its object was "
          r"measured with reported none .*Make the two objects again with no measure provider set, so that "
          r"palladion\.run\(scene\) measures them through the daemon, or morph them with ReplacementTransform")


def test_a_glyph_with_no_signature_is_refused_and_replacement_transform_builds() -> None:
    """A provider that reports no signature (the stand-in's; `TypesetToolProvider`'s)
    leaves the glyphs with no key: refused, naming the cause. The remedy
    `ReplacementTransform`, on the very objects refused (declared without signatures),
    builds; the other is the daemon's run below."""
    from palladion import ReplacementTransform
    from palladion.tex.tests.conftest import FakeStructures

    case = CASES[0]
    with using_measure_provider(FakeStructures()):
        scene, play = _played(case)
        with pytest.raises(NotImplementedError, match=NO_KEY):
            scene.to_wire()
        a, b = play.mobject, play.target_mobject  # the same scene, its play replaced
        scene.timeline = Sequential(ReplacementTransform(a, b), Wait(1 / 30))
        m = Model(scene.to_wire())
    assert len(_morph_nodes(m)) == 4


def test_unmatched_glyphs_fade_in_as_one_copy_of_their_typeset() -> None:
    """The glyphs left of the target fade in as one copy of the group (Manim's
    `fade_target.copy()`): glyphs of one equation copy it once, not once per glyph."""
    from palladion import MathTex, TransformMatchingShapes

    with using_measure_provider(signed.signed()):
        a, b = MathTex("x^2 + y"), MathTex("x^x + a")  # the raised x and the a are unmatched
        scene = Scene(fps=30)
        scene.add(a)
        t = TransformMatchingShapes(a, b, key="m")
        scene.timeline = Sequential(t, Wait(1 / 30))
        m = Model(scene.to_wire())
    _, inner = t._ready()
    [fade_in] = [x for x in inner if getattr(x, "_target_copy", False)]
    assert len(fade_in._originals) == 2
    kinds = [m.comp.Nodes(i).KindType() for i in range(m.comp.NodesLength())]
    assert kinds.count(fb.NodeKind.Equation) == 3  # the source, the target and one copy


def _rules(source: str, *rules, letters: str = ""):
    """A structure for `source` of rules, each `(width, height, signature)` in em (each
    item's source range the whole source, as a command's rule's is), then a letter per
    character of `letters`, each its own signature."""
    from palladion.tex.structure import Item, Structure, SyntaxNode

    n = len(source.encode())
    items, x = [], 0.0
    for w, h, shape in rules:
        items.append(Item(source=(0, n), node=1, ink=(x, -h / 2, x + w, h / 2), rule=True, shape=shape))
        x += w + 0.2
    for ch in letters:
        items.append(Item(source=(0, n), node=1, ink=(x, 0.0, x + 0.4, 0.6), shape=ch.encode()))
        x += 0.5
    return Structure(tuple(items), (SyntaxNode(None, 0, n, "ScopeRoot"), SyntaxNode(0, 0, n, "ItemCmd")))


def _rule_play(structures: dict, source: str, target: str, cls_name: str = "TransformMatchingShapes", **kw):
    import palladion
    from palladion.tex.structure import RecordedStructure

    with using_measure_provider(RecordedStructure(structures)):
        a, b = _keyed("math", source, "s"), _keyed("math", target, "t")
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(getattr(palladion, cls_name)(a, b, key="m", **kw), Wait(1 / 30))
        return Model(scene.to_wire())


SPLIT = (r"are rules of one box up to its size: Manim's key \(centred, at unit height\) may be one for both, .*"
         r"Set the rules at one size, or morph the two objects with ReplacementTransform")


@pytest.mark.parametrize("sides", ["both", "one"])
def test_rules_of_one_box_at_two_sizes_are_refused_and_set_at_one_size_they_pair(sides) -> None:
    """Rules of a shape not known (a frame: `\\boxed`), the second the first at 0.7 of its
    size: Manim's key may be one, the signatures (a rule's outline keeps its size) are
    two. Refused on both sides, and on one side alone under `transform_mismatches`, where
    Manim's one group of the two changes the pairs. The remedy as worded, the refused rule
    set at the other's size (its signature then the other's): `TransformMatchingShapes`
    builds, frame into frame; `ReplacementTransform` builds too. The control: a frame of
    another box is another key in both and builds."""
    big, small, same = (1.8, 1.9, b"F1"), (1.26, 1.33, b"F2"), (1.8, 1.9, b"F1")
    other = (1.0, 1.9, b"F3")
    if sides == "both":
        refused = {r"\boxed{a}": _rules(r"\boxed{a}", big), r"\boxed{b}": _rules(r"\boxed{b}", small)}
        fixed = {r"\boxed{a}": _rules(r"\boxed{a}", big), r"\boxed{b}": _rules(r"\boxed{b}", same)}
        control = {r"\boxed{a}": _rules(r"\boxed{a}", big), r"\boxed{b}": _rules(r"\boxed{b}", other)}
        play, kw, want = (r"\boxed{a}", r"\boxed{b}"), {}, [[0, False, 0, False]]
    else:
        refused = {r"\boxed{a}": _rules(r"\boxed{a}", big, small), "xy": _rules("xy", letters="xy")}
        fixed = {r"\boxed{a}": _rules(r"\boxed{a}", big, same), "xy": _rules("xy", letters="xy")}
        control = {r"\boxed{a}": _rules(r"\boxed{a}", big, other), "xy": _rules("xy", letters="xy")}
        play, kw = (r"\boxed{a}", "xy"), {"transform_mismatches": True}
        want = None  # Manim's group of the two equal rules into the two letters (the test below counts it)
    with pytest.raises(NotImplementedError, match=SPLIT):
        _rule_play(refused, *play, **kw)
    m = _rule_play(fixed, *play, **kw)
    if want is not None:
        assert _pairs(m) == want
    else:
        assert len(_morph_nodes(m)) == 4
    assert _morph_nodes(_rule_play(refused, *play, "ReplacementTransform"))
    assert _rule_play(control, *play, **kw)


def test_rectangle_rules_are_keyed_by_their_box_whatever_their_size() -> None:
    """Fraction bars are rectangles: Manim's key of one is its box's, so two bars of one
    shape at two sizes are one key (`RuleShape`) though their signatures differ. Two such
    bars on the source's side alone, into two letters under `transform_mismatches`, are
    one group: four pairs, as Manim's group of two proportional rectangles into a circle
    and a triangle gives (pinned Manim, `TransformMatchingShapes(VGroup(Rectangle(2,
    0.1), Rectangle(1, 0.05)), VGroup(Circle(), Triangle()), transform_mismatches=True)`)."""
    from palladion.morph.matching import RuleShape, shape_key

    src = r"\frac{a}{b}"
    structures = {src: _rules(src, (1.0, 0.05, b"B1"), (0.5, 0.025, b"B2")), "xy": _rules("xy", letters="xy")}
    m = _rule_play(structures, src, "xy", transform_mismatches=True)
    assert len(_morph_nodes(m)) == 4
    from palladion.tex.structure import RecordedStructure

    with using_measure_provider(RecordedStructure(structures)):
        g = signed.make("math", src).declare_glyphs()
        assert isinstance(shape_key(g[0]), RuleShape) and shape_key(g[0]) == shape_key(g[1])


@pytest.mark.parametrize("do, paired", [([["stretch", [2, 0]]], False), ([["scale", [2]]], True),
                                         ([["rotate", [0.5]]], False)])
def test_a_glyph_stretched_or_turned_is_another_key_and_one_scaled_evenly_is_not(do, paired) -> None:
    """Manim's key centres a glyph and sets its height to 1, keeping its aspect: a stretch
    or a turn of the equation is another key (x fades out, the other x in), an even
    scale is not (x into x). The stretch and the scale are the golden's cases; a turn
    reads the same way."""
    case = {"kind": "math", "source": "x", "target": "x", "target_do": do, "glyphs": [1, 1]}
    with using_measure_provider(signed.signed()):
        scene, _ = _played(case)
        m = Model(scene.to_wire())
    assert _pairs(m) == ([[0, False, 0, False]] if paired else [])
    assert _faded_out(m, 1) == ([] if paired else [0])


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
            assert isinstance(shape_key(ga[2]), Signature) and shape_key(ga[0]) == shape_key(gb[0])
            assert shape_key(ga[0]) != shape_key(ga[1])  # the raised x: another glyph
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


@pytest.fixture
def measuring(daemon, tmp_path):
    """The daemon's measure provider over a client of its own (`DaemonMeasure`): what a
    scene script that measures before `palladion.run` gets as the default
    (`runner.default_measure_provider`), which a test, started on no scene script, cannot."""
    from palladion.client import Client, Roots
    from palladion.runner.measure import DaemonMeasure

    root = tmp_path / "measuring"
    (root / "cache").mkdir(parents=True)
    client = Client(roots=Roots(project=root.resolve(), cache=(root / "cache").resolve())).connect()
    try:
        yield DaemonMeasure(lambda: client)
    finally:
        client.close()


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_daemons_run_builds_the_pairs(case, measuring, tmp_path) -> None:
    """`palladion.run` with no provider set measures through the daemon, which reports
    each glyph's signature: the package the run built holds one morph per pair (Manim's,
    or this side's where `NAMED` says), glyph into glyph, each end's paint baked."""
    import palladion

    # a case that edits its target before the run measures it then: through the daemon's
    # provider, as a scene script's default; the rest with no provider set
    with using_measure_provider(measuring if case.get("target_do") else None):
        a, b = signed.make(case["kind"], case["source"]), signed.make(case["kind"], case["target"])
        _do(b, case)
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b, key="m"), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    want = NAMED.get(case["name"], case)["pairs"]
    assert len(morphs) == len(want)
    assert {(s, t) for s, t, _, _ in morphs} <= {(fb.NodeKind.Glyph, fb.NodeKind.Glyph)}


def _run(scene, tmp_path):
    from palladion import runner

    from .test_transform_typeset_build import _built

    out = tmp_path / "out"
    status = runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / "cell.py")
    assert status == runner.EXIT_OK, json.loads((out / "report.json").read_text())
    return _built(out / "cell.pldn")


def test_the_no_signature_remedy_as_worded_builds_through_the_daemon(daemon, tmp_path) -> None:
    """From the refused scene (its equations declared under a provider that reports no
    signature), the remedy as worded: the provider set no more, the two objects made
    again, `palladion.run(scene)`: the run measures them through the daemon and builds
    Manim's four pairs."""
    import palladion
    from palladion.mobject.typeset import current_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    case = CASES[0]
    with using_measure_provider(FakeStructures()):
        scene, _ = _played(case)
        with pytest.raises(NotImplementedError, match=NO_KEY):
            scene.to_wire()
    with using_measure_provider(None):
        assert current_measure_provider() is None
        a, b = signed.make("math", case["source"]), signed.make("math", case["target"])
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    assert len(morphs) == len(case["pairs"])


def test_frames_at_one_size_pair_frame_into_frame_through_the_daemon(measuring, tmp_path) -> None:
    """The rule refusal's remedy, rules at one size in the request, built: a boxed x into
    a boxed x scaled evenly as a whole (one signature, one box up to the scale): the frame
    goes into the frame and x into x."""
    import palladion
    from palladion import MathTex

    with using_measure_provider(measuring):
        a, b = MathTex(r"\boxed{x}"), MathTex(r"\boxed{x}").scale(2)
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    assert len(morphs) == 2
