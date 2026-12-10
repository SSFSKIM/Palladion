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
          r"measured with reported none \(one set by hand, such as a RecordedStructure whose items carry no shape: the "
          r"daemon's measure and TypesetToolProvider report one\), which the glyph keeps\. Morph the two objects with "
          r"ReplacementTransform$")


def _unsigned():
    """The daemon's recorded structures (`signed.signed()`) with every signature removed:
    a provider set by hand that reports none."""
    from dataclasses import replace

    from palladion.tex.structure import RecordedStructure

    return RecordedStructure({k: replace(st, items=tuple(replace(it, shape=None) for it in st.items))
                              for k, st in signed.signed().structures.items()})


def test_a_glyph_with_no_signature_is_refused_and_replacement_transform_builds(daemon, tmp_path) -> None:
    """A provider that reports no signature (the daemon's recorded structures, their
    signatures removed) leaves the glyphs with no key: refused, naming the cause. The one
    remedy, `ReplacementTransform`, applied as worded to the very objects refused, builds
    through the daemon's run: each glyph of the larger side morphs glyph into glyph."""
    from palladion import ReplacementTransform

    case = CASES[0]
    with using_measure_provider(_unsigned()):
        scene, play = _played(case)
        with pytest.raises(NotImplementedError, match=NO_KEY):
            scene.to_wire()
        a, b = play.mobject, play.target_mobject  # the same scene, its play replaced
        scene.timeline = Sequential(ReplacementTransform(a, b), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    assert len(morphs) == max(case["glyphs"])
    assert {(s, t) for s, t, _, _ in morphs} == {(fb.NodeKind.Glyph, fb.NodeKind.Glyph)}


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


SPLIT = (r"are rules of one box as drawn \(up to its size\) under two outline signatures: Manim's key, .* is one "
         r"for both if one is the other at another size and two otherwise, .* Morph the two objects with "
         r"ReplacementTransform$")
BARS = (1.0, 0.05, b"B1"), (0.5, 0.025, b"B2")  # one box shape, two signatures (one rule at two sizes, say)


@pytest.mark.parametrize("how", ["one on each side", "one side, transform_mismatches",
                                 "one side, fade_transform_mismatches", "one side, key_map"])
def test_rules_of_one_box_under_two_signatures_are_refused_where_grouping_shows(how) -> None:
    """Two rules of one box as drawn under two signatures: one rule at two sizes (Manim's
    key one) or two shapes of one box (two): refused where the grouping changes the play,
    with the one remedy that holds either way, `ReplacementTransform`, which builds."""
    big, small = BARS
    if how == "one on each side":
        structures, play, kw = {"A": _rules("A", big), "B": _rules("B", small)}, ("A", "B"), {}
    else:
        structures, play = {"A": _rules("A", big, small), "xy": _rules("xy", letters="xy")}, ("A", "xy")
        kw = {"transform_mismatches": True} if "transform_mismatches" in how and "fade" not in how else \
            {"fade_transform_mismatches": True} if "fade" in how else {}
    if how.endswith("key_map"):
        from palladion.morph.matching import shape_key
        from palladion.tex.structure import RecordedStructure

        with using_measure_provider(RecordedStructure(structures)):
            g, t = signed.make("math", "A").declare_glyphs(), signed.make("math", "xy").declare_glyphs()
            kw = {"key_map": {shape_key(g[0]): shape_key(t[0])}}
    with pytest.raises(NotImplementedError, match=SPLIT):
        _rule_play(structures, *play, **kw)
    assert _morph_nodes(_rule_play(structures, *play, "ReplacementTransform"))


def test_rules_of_one_box_on_one_side_that_only_fade_build() -> None:
    """Both rules on one side and nothing of their box on the other: they fade out however
    they are grouped, so the play builds (`\\cancel{x}+\\bcancel{x}` into `y`, the
    daemon's structures); and two rules of another box each are no collision."""
    with using_measure_provider(signed.signed()):
        scene, _ = _played({"kind": "math", "source": r"\cancel{x}+\bcancel{x}", "target": "y", "glyphs": [5, 1]})
        m = Model(scene.to_wire())
    assert _faded_out(m, 5) == [0, 1, 2, 3, 4] and not _pairs(m)
    big, _ = BARS
    other = (0.5, 0.05, b"B3")
    assert _rule_play({"A": _rules("A", big), "B": _rules("B", other)}, "A", "B")


def test_a_cancel_into_a_bcancel_is_refused_and_replacement_transform_builds() -> None:
    """`\\cancel{x}` into `\\bcancel{x}`: the strokes' boxes are one, their signatures two
    (mirrored strokes, two keys in Manim's too, which Python cannot tell from one stroke at
    two sizes): refused naming only `ReplacementTransform` (they are at one size already,
    so a resize would change nothing), which builds."""
    import palladion

    with using_measure_provider(signed.signed()):
        for cls in ("TransformMatchingShapes", "ReplacementTransform"):
            a, b = signed.make("math", r"\cancel{x}"), signed.make("math", r"\bcancel{x}")
            scene = Scene(fps=30)
            scene.add(a)
            scene.timeline = Sequential(getattr(palladion, cls)(a, b), Wait(1 / 30))
            if cls == "TransformMatchingShapes":
                with pytest.raises(NotImplementedError, match=SPLIT):
                    scene.to_wire()
            else:
                assert len(_morph_nodes(Model(scene.to_wire()))) == 2


def test_a_glyph_whose_depth_scale_varies_keys_and_one_whose_plane_scale_varies_is_refused() -> None:
    """The key reads only what acts on the glyph's plane: a scale in depth that varies in
    time is not read (the outline has no depth), and the play builds; a scale in the
    plane that varies is refused with its own message, whose remedy, `ReplacementTransform`,
    builds."""
    import palladion
    from palladion import expr as X

    for plane, cls in ((False, "TransformMatchingShapes"), (True, "TransformMatchingShapes"),
                       (True, "ReplacementTransform")):
        with using_measure_provider(signed.signed()):
            a, b = signed.make("math", "x^2 + y"), signed.make("math", "y + x^2")
            g = a.declare_glyphs()[0]
            g.node.scale = (X.time() + 1, 1.0, 1.0) if plane else (1.0, 1.0, X.time() + 1)
            scene = Scene(fps=30)
            scene.add(a)
            scene.timeline = Sequential(getattr(palladion, cls)(a, b), Wait(1 / 30))
            if plane and cls == "TransformMatchingShapes":
                with pytest.raises(NotImplementedError, match=r"the key of <TexGlyph 0 'x' of MathTex> is Manim's key "
                                                              r"of its outline as it is drawn, and its node's scale is "
                                                              r"not a number Python holds .*: give it a number before "
                                                              r"the play, or morph the two objects with "
                                                              r"ReplacementTransform"):
                    scene.to_wire()
            else:
                assert len(_morph_nodes(Model(scene.to_wire()))) == 4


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


@pytest.fixture
def tool():
    """The library's tool (`TypesetToolProvider`, which asks `pld-measure`), set."""
    from palladion.tex import TypesetToolProvider
    from palladion.tex.structure import typeset_tool

    exe = typeset_tool()
    if exe is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
            pytest.fail("PALLADION_REQUIRE_TYPESET_TOOL=1 and no pld-measure: build it or set PALLADION_TYPESET_TOOL")
        pytest.skip("no pld-measure (build the release preset, or set PALLADION_TYPESET_TOOL)")
    with using_measure_provider(TypesetToolProvider(exe)) as p:
        yield p


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_librarys_tool_reports_signatures_so_its_glyphs_pair_as_the_daemons(case, tool) -> None:
    """The refusal of a glyph with no signature is not reached through the library's tool:
    `TypesetToolProvider` reports each item's signature (K3.i), so the objects it measures
    key and pair as the daemon's measure has them."""
    scene, _ = _played(case)
    assert _pairs(Model(scene.to_wire())) == NAMED.get(case["name"], case)["pairs"]


def test_frames_of_one_outline_pair_frame_into_frame_through_the_daemon(measuring, tmp_path) -> None:
    """A boxed x into a boxed x scaled evenly as a whole (the frame one signature, one box
    up to the scale), built: the frame goes into the frame and x into x."""
    import palladion
    from palladion import MathTex

    with using_measure_provider(measuring):
        a, b = MathTex(r"\boxed{x}"), MathTex(r"\boxed{x}").scale(2)
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    assert len(morphs) == 2


def test_the_strike_refusals_remedy_builds_through_the_daemon(daemon, tmp_path) -> None:
    """`\\cancel{x}` into `\\bcancel{x}`, refused by `TransformMatchingShapes` (the test
    above), built through the daemon with the remedy as worded, `ReplacementTransform`:
    stroke into stroke, x into x."""
    import palladion

    with using_measure_provider(None):
        a, b = signed.make("math", r"\cancel{x}"), signed.make("math", r"\bcancel{x}")
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.ReplacementTransform(a, b), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    assert len(morphs) == 2


def test_the_lag_refusals_remedy_keeps_the_lag_and_builds_through_the_daemon(daemon, tmp_path) -> None:
    """`\\cancel{x}+\\bcancel{x}` into `y` under `lag_ratio=0.5` (the strokes one box
    under two signatures, on one side): refused by `TransformMatchingShapes` (the
    daemon's structures as recorded), and the remedy as worded, `ReplacementTransform`
    with the lag kept, built through the daemon."""
    import palladion

    source = r"\cancel{x}+\bcancel{x}"
    with using_measure_provider(signed.signed()):
        a, b = signed.make("math", source), signed.make("math", "y")
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b, lag_ratio=0.5), Wait(1 / 30))
        with pytest.raises(NotImplementedError, match=SPLIT):
            scene.to_wire()
    with using_measure_provider(None):
        a, b = signed.make("math", source), signed.make("math", "y")
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.ReplacementTransform(a, b, lag_ratio=0.5), Wait(1 / 30))
        morphs = _run(scene, tmp_path)
    assert morphs


# -- the third read's findings ----------------------------------------------------------
def _accounted(play, m: Model, glyphs: tuple[int, int]) -> None:
    """Every glyph of both objects is accounted for: each source glyph morphs or fades
    out, each target glyph is a morph's target or fades in (its copy)."""
    _, inner = play._ready()
    pairs = _pairs(m)
    morphed_s, morphed_t = {p[0] for p in pairs}, {p[2] for p in pairs}
    brought = {int(g.node.key[1:]) for x in inner if getattr(x, "_target_copy", False) for g in x._originals}
    assert morphed_s | set(_faded_out(m, glyphs[0])) == set(range(glyphs[0])), (pairs, _faded_out(m, glyphs[0]))
    assert morphed_t | brought == set(range(glyphs[1])), (pairs, brought)


@pytest.mark.parametrize("ends", [(0.0, 0.0008), (0.0008, 0.0)])
def test_near_turns_pair_by_their_keys_and_every_glyph_is_accounted_for(ends) -> None:
    """Three x's turned by 0, 0.0004 and 0.0008 rad, the middle one in the source, the
    ends in the target in either order: each target x pairs with the source x exactly
    where their keys are one (a value: the rounded map), and every glyph morphs or
    fades."""
    from palladion import TransformMatchingShapes
    from palladion.morph.matching import shape_key

    with using_measure_provider(signed.signed()):
        a, b = _keyed("math", "x", "s"), _keyed("math", "x - x", "t")
        a.declare_glyphs()[0].rotate(0.0004)
        gb = b.declare_glyphs()
        gb[0].rotate(ends[0])
        gb[2].rotate(ends[1])
        ka = shape_key(a.declare_glyphs()[0])
        same = [i for i in (0, 2) if shape_key(gb[i]) == ka]
        scene = Scene(fps=30)
        scene.add(a)
        t = TransformMatchingShapes(a, b, key="m")
        scene.timeline = Sequential(t, Wait(1 / 30))
        m = Model(scene.to_wire())
    assert {p[2] for p in _pairs(m)} == set(same)
    _accounted(t, m, (1, 3))


def test_long_bars_of_two_widths_are_two_keys_and_fade() -> None:
    """Display bars 10 and 11 em long, 0.04 em thick: at unit height their lengths are 250
    and 275, two keys in Manim's and here, so the play builds and both bars fade (no
    collision of one box under two signatures)."""
    m = _rule_play({"A": _rules("A", (10.0, 0.04, b"L1")), "B": _rules("B", (11.0, 0.04, b"L2"))}, "A", "B")
    assert not _pairs(m) and _faded_out(m, 1) == [0]


def _sequence(source: str, *glyphs):
    """A structure for `source` of `glyphs` in that order, each a rule `(width, height,
    signature)` or a letter (a one-character string, its own signature)."""
    from palladion.tex.structure import Item, Structure, SyntaxNode

    n = len(source.encode())
    items, x = [], 0.0
    for g in glyphs:
        if isinstance(g, str):
            items.append(Item(source=(0, n), node=1, ink=(x, 0.0, x + 0.4, 0.6), shape=g.encode()))
            x += 0.5
        else:
            w, h, shape = g
            items.append(Item(source=(0, n), node=1, ink=(x, -h / 2, x + w, h / 2), rule=True, shape=shape))
            x += w + 0.2
    return Structure(tuple(items), (SyntaxNode(None, 0, n, "ScopeRoot"), SyntaxNode(0, 0, n, "ItemCmd")))


LAGGED = {  # the source's glyphs, L the large bar and S the small (`BARS`), in order
    # adjacent: a known over-refusal where Manim keys the two bars two (two shapes of one
    # box), whose fade order is then this side's; refused with the rest (the blanket rule)
    "L, S, x": "LSx",
    "L, x, S": "LxS",
    "L, S, L": "LSL",
    # the key_map takes the target's x for the w, so the source's x fades between the bars
    "L, x, S, w; key_map w into x": "LxSw",
}


def _lagged_play(case: str, cls_name: str):
    """`LAGGED[case]` played into `y` (into `x` for the key_map case, with the key_map; the
    remedy as worded, `ReplacementTransform`, takes none) under `lag_ratio=0.5`."""
    import palladion
    from palladion.tex.structure import RecordedStructure

    big, small = BARS
    glyphs = [big if g == "L" else small if g == "S" else g for g in LAGGED[case]]
    target = "x" if "key_map" in case else "y"
    with using_measure_provider(RecordedStructure({"A": _sequence("A", *glyphs), target: _sequence(target, target)})):
        a, b = _keyed("math", "A", "s"), _keyed("math", target, "t")
        kw = {"key_map": {a.declare_glyphs()[3]: b.declare_glyphs()[0]}} \
            if "key_map" in case and cls_name != "ReplacementTransform" else {}
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(getattr(palladion, cls_name)(a, b, key="m", lag_ratio=0.5, **kw), Wait(1 / 30))
        return Model(scene.to_wire())


@pytest.mark.parametrize("case", list(LAGGED))
def test_a_lag_refuses_rules_of_one_box_on_one_side_whatever_the_order(case) -> None:
    """Rules of one box under two signatures, on the source's side alone, faded under
    `lag_ratio=0.5`: whether Manim keys them as one decides their slots of the lag (a key's
    members take one slot), whatever stands between them, so the play is refused, and the
    remedy as worded, `ReplacementTransform` with the lag kept, builds."""
    with pytest.raises(NotImplementedError, match=SPLIT):
        _lagged_play(case, "TransformMatchingShapes")
    assert _morph_nodes(_lagged_play(case, "ReplacementTransform"))


STRETCHED = (r"are one outline stretched past what this key distinguishes: .* Morph the two objects with "
             r"ReplacementTransform$")


# Manim's key of each copy (a rectangle, centred, `set(height=1)`, its points rounded to
# three decimals: the corners' and the thirds' x, the edges' y):
#   20:1 by 1.00049 and by 1.00051: x 10.005, 3.335, -3.335, -10.005; y 0.5: one key.
#   1:50 (0.02 x 1 em) by 1 and by 1.01 along its width: x 0.01, 0.003, -0.003, -0.01;
#   y 0.5: one key.
# Manim pairs each two copies; here their maps round apart (1.000 and 1.001; 1.000 and
# 1.010) in one box cell, so the play is refused and the remedy as worded builds.
@pytest.mark.parametrize("rule, stretches", [((20.0, 1.0, b"R"), (1.00049, 1.00051)),
                                             ((0.02, 1.0, b"T"), (1.0, 1.01))], ids=["20:1", "1:50"])
def test_copies_of_one_rule_whose_keys_round_apart_in_one_cell_are_refused(rule, stretches) -> None:
    """Two copies of one rule (one signature), one on each side, stretched along x by
    slightly different factors: two keys of one box cell, which Manim keys as one (the
    comment above). Refused, naming one outline stretched past what this key
    distinguishes; `ReplacementTransform` builds."""
    import palladion
    from palladion.tex.structure import RecordedStructure

    def play(cls_name):
        with using_measure_provider(RecordedStructure({"A": _rules("A", rule), "B": _rules("B", rule)})):
            a, b = _keyed("math", "A", "s"), _keyed("math", "B", "t")
            a.declare_glyphs()[0].stretch(stretches[0], 0)
            b.declare_glyphs()[0].stretch(stretches[1], 0)
            scene = Scene(fps=30)
            scene.add(a)
            scene.timeline = Sequential(getattr(palladion, cls_name)(a, b, key="m"), Wait(1 / 30))
            return Model(scene.to_wire())

    with pytest.raises(NotImplementedError, match=STRETCHED):
        play("TransformMatchingShapes")
    assert _morph_nodes(play("ReplacementTransform"))


def _scaled_glyph(scale, cls_name: str):
    """`x^2 + y` into `y + x^2`, the source's first glyph scaled by `scale(scene)` in the
    plane, played by `cls_name`."""
    import palladion

    scene = Scene(fps=30)
    a, b = signed.make("math", "x^2 + y"), signed.make("math", "y + x^2")
    a.declare_glyphs()[0].node.scale = (scale(scene), 1.0, 1.0)
    scene.add(a)
    if cls_name == "fade":
        scene.timeline = Sequential(palladion.FadeOut(a), palladion.FadeIn(b), Wait(1 / 30))
    else:
        scene.timeline = Sequential(getattr(palladion, cls_name)(a, b), Wait(1 / 30))
    return scene


def test_a_plane_scale_from_a_runtime_input_is_refused_naming_what_builds(measuring, tmp_path) -> None:
    """A glyph's scale in the plane that follows a runtime input: no morph bakes it either
    (`ReplacementTransform` is refused at build, RUNTIME_INPUT_IN_BAKED_SINK), so the
    message names what builds: the scale made independent of the input, or a fade. Both,
    as worded, build through the daemon."""
    def runtime(scene):
        return scene.core.runtime_input("s", 1.0, min=0.5, max=2.0)

    with using_measure_provider(measuring):
        with pytest.raises(NotImplementedError, match=r"its node's scale is not a number Python holds .*: make it "
                                                      r"independent of the runtime input .*, or fade the two objects "
                                                      r"\(FadeOut of one, FadeIn of the other\)$"):
            _scaled_glyph(runtime, "TransformMatchingShapes").to_wire()
        # the input's default as a number: x keeps its key and the four pairs build
        assert len(_run(_scaled_glyph(lambda scene: 1.0, "TransformMatchingShapes"), tmp_path / "number")) == 4
        assert _run(_scaled_glyph(runtime, "fade"), tmp_path / "fade") == []


def test_a_plane_scale_varying_in_time_is_refused_and_replacement_transform_builds(measuring, tmp_path) -> None:
    """A glyph's scale in the plane that varies in time: refused, naming
    `ReplacementTransform`, which the daemon's build builds (the package, not the wire
    only): one morph per pair."""
    from palladion import expr as X

    with using_measure_provider(measuring):
        with pytest.raises(NotImplementedError, match=r"its node's scale is not a number Python holds .*: give it a "
                                                      r"number before the play, or morph the two objects with "
                                                      r"ReplacementTransform$"):
            _scaled_glyph(lambda scene: X.time() + 1, "TransformMatchingShapes").to_wire()
        assert len(_run(_scaled_glyph(lambda scene: X.time() + 1, "ReplacementTransform"), tmp_path)) == 4


# -- the key is a value (AD8; C3's ruling of wave 4) ---------------------------------------
def _many(n: int, shape: bytes = b"X"):
    from palladion.tex.structure import Item, Structure, SyntaxNode

    src = "x" * n
    items = tuple(Item(source=(i, i + 1), node=1 + i, ink=(0.5 * i, 0.0, 0.5 * i + 0.4, 0.6), shape=shape)
                  for i in range(n))
    return Structure(items, (SyntaxNode(None, 0, n, "ScopeRoot"),
                             *(SyntaxNode(0, i, i + 1, "Char") for i in range(n))))


def test_identical_glyphs_are_keyed_once_each(monkeypatch) -> None:
    """500 identical glyphs into one other: each member is keyed exactly once (a key is a
    value grouped by a dict, so there are no pairwise comparisons and no second
    keying)."""
    import palladion.morph.matching as matching
    from palladion import MathTex, TransformMatchingShapes
    from palladion.tex.structure import RecordedStructure

    calls: dict[int, int] = {}
    real = matching.shape_key

    def counted(m):
        calls[id(m)] = calls.get(id(m), 0) + 1
        return real(m)

    monkeypatch.setattr(matching, "shape_key", counted)
    with using_measure_provider(RecordedStructure({"x" * 500: _many(500), "y": _many(1, b"Y")})):
        a, b = MathTex("x" * 500), MathTex("y")
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(TransformMatchingShapes(a, b), Wait(1 / 30))
        scene.to_wire()
        glyphs = a.declare_glyphs()
    assert sum(calls[id(g)] for g in glyphs) == 500 and len(calls) == 501


def test_a_move_gives_a_bit_equal_key() -> None:
    """The bar of a fraction alone and of the same fraction further along an equation (the
    daemon's structures: their measured bounds differ in the last bits) get bit-equal
    keys: no positioned bound enters a key."""
    import pickle

    from palladion.morph.matching import shape_key

    with using_measure_provider(signed.signed()):
        alone = signed.make("math", r"\frac{a}{b}").declare_glyphs()
        along = signed.make("math", r"x \quad\quad\quad\quad\quad \frac{a}{b}").declare_glyphs()
        [bar] = [g for g in alone if g.item.rule]
        [bar2] = [g for g in along if g.item.rule]
        assert bar.item.ink[2] - bar.item.ink[0] != bar2.item.ink[2] - bar2.item.ink[0]
        assert pickle.dumps(shape_key(bar)) == pickle.dumps(shape_key(bar2))


@pytest.mark.parametrize("turn", [0.0, 0.3])
def test_an_even_scale_gives_one_key(turn) -> None:
    """One glyph at four font sizes and eleven even scales (thirds and sevenths among
    them), upright and turned: one key, bit-equal."""
    import pickle

    from palladion import MathTex
    from palladion.morph.matching import shape_key

    keys = set()
    with using_measure_provider(signed.signed()):
        for size in (12, 36, 48, 100):
            for f in (1, 2, 3, 1 / 3, 2 / 3, 7, 1 / 7, 3 / 7, 5 / 7, 0.1, 13 / 3):
                eq = MathTex("x", font_size=size).scale(f).rotate(turn)
                keys.add(pickle.dumps(shape_key(eq.declare_glyphs()[0])))
    assert len(keys) == 1


def test_stretches_fall_in_cells_of_a_thousandth() -> None:
    """51 x's stretched by 1 + 0.0004 k: their keys group in cells of the grid, none
    spanning more than 1e-3 of stretch, and the narrowest and the widest are two keys.
    Played from the narrowest x into the 51, only the x's of its cell pair."""
    from palladion import MathTex, TransformMatchingShapes
    from palladion.morph.matching import shape_key
    from palladion.tex.structure import RecordedStructure

    factors = [1 + 0.0004 * k for k in range(51)]
    with using_measure_provider(RecordedStructure({"x" * 51: _many(51), "x": _many(1)})):
        a, b = _keyed("math", "x", "s"), _keyed("math", "x" * 51, "t")
        for g, f in zip(b.declare_glyphs(), factors, strict=True):
            g.stretch(f, 0)
        keys = [shape_key(g) for g in b.declare_glyphs()]
        cells: dict = {}
        for f, k in zip(factors, keys, strict=True):
            cells.setdefault(k, []).append(f)
        assert all(max(fs) - min(fs) < 1e-3 for fs in cells.values()) and keys[0] != keys[-1]
        scene = Scene(fps=30)
        scene.add(a)
        t = TransformMatchingShapes(a, b, key="m")
        scene.timeline = Sequential(t, Wait(1 / 30))
        m = Model(scene.to_wire())
    want = [i for i, k in enumerate(keys) if k == shape_key(a.declare_glyphs()[0])]
    assert {p[2] for p in _pairs(m)} == set(want) and 0 in want and 50 not in want


def test_a_key_map_resolves_each_key_on_its_own_side_and_refuses_one_it_cannot() -> None:
    """A source key against the source, a target key against the target: `{x_handle:
    minus_handle}` pairs the x's into the minus. An entry whose key is none of its side's
    (the target's x named as a source key) is refused by name, and the remedy as worded,
    the entry dropped, builds."""
    from palladion import TransformMatchingShapes
    from palladion.morph.matching import shape_key

    with using_measure_provider(signed.signed()):
        for entry in ("own sides", "the other side"):
            a, b = _keyed("math", "x^x + a", "s"), _keyed("math", "x - x", "t")
            ga, gb = a.declare_glyphs(), b.declare_glyphs()
            km = {ga[2]: gb[1]} if entry == "own sides" else {shape_key(gb[1]): gb[0]}
            scene = Scene(fps=30)
            scene.add(a)
            t = TransformMatchingShapes(a, b, key_map=km, key="t")
            scene.timeline = Sequential(t, Wait(1 / 30))
            if entry == "own sides":
                scene.to_wire()
                _, inner = t._ready()
                [pieces] = [x for x in inner if type(x).__name__ == "FadeTransformPieces"]
                assert [m for g in pieces.mobject.submobjects for m in g.submobjects] == [ga[2]]
                continue
            with pytest.raises(NotImplementedError, match=r"key_map pairs .* with .*, and the source has no "
                                                          r"member of that key.*drop the entry"):
                scene.to_wire()
            scene.timeline = Sequential(TransformMatchingShapes(a, b, key="t2"), Wait(1 / 30))
            assert _pairs(Model(scene.to_wire()))
