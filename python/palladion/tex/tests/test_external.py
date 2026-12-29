"""A locked external equation must measure, animate and lay out without TeX."""

import inspect
import json
import os
import subprocess
from pathlib import Path

import pytest

import palladion as P
from palladion import expr as X, runner
from palladion.ir import container, schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.tex import tex_lock
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import write_tex


@pytest.fixture
def project(tmp_path, monkeypatch):
    (tmp_path / "palladion.json").write_text('{"format":"palladion.project/1","project":"test"}')
    script = tmp_path / "equation.py"
    script.touch()
    store = BlobStore(tmp_path / "blobs")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(store.root))
    monkeypatch.setattr("palladion.core.invocation.scene_script", lambda: script)
    return script, store


def equation():
    return P.MathTex(r"\sqrt{x^2 + 1}", r" = \frac{a}{b}", arg_separator="", engine="tex", key="eq")


def lock_sample(project):
    script, store = project
    data = Path(__file__).with_name("dvisvgm_frac.svg").read_bytes()
    req = tex_lock.make_request(
        r'\special{dvisvgm:raw <g id="part0">}\sqrt{x^2 + 1}\special{dvisvgm:raw </g>}'
        r'\special{dvisvgm:raw <g id="part1">} = \frac{a}{b}\special{dvisvgm:raw </g>}',
        "\\documentclass[preview]{standalone}\n\\usepackage{amsmath,amssymb}",
        "\\begin{align*}\n%s\n\\end{align*}")
    return write_tex(script.with_suffix(".lock"), "test", script.stem, req, store.put_bytes(data),
                     len(data), {"latex": "TeX Live 2026", "dvisvgm": "3.6"}, "test")


@pytest.mark.parametrize("read", [float, bool])
def test_cold_read_names_the_fix_at_the_use_not_the_constructor(read, project, fake):
    eq = equation()
    with pytest.raises(DiagnosticError) as caught:
        line = inspect.currentframe().f_lineno + 1
        read(eq.width)
    err = caught.value
    assert err.code == "UNMATERIALIZED_EXTERNAL_TEX" and (err.file, err.line) == (__file__, line)
    assert "materialize_tex" in str(err) and "live" in str(err)
    assert not project[0].with_suffix(".lock").exists()


def test_locked_sizes_and_declared_parts_do_not_call_tex(project, monkeypatch):
    lock_sample(project)
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("asked for TeX"))
    eq = equation()
    # dvisvgm exact viewBox width in bp; 48-point authored font size.
    assert float(eq.width) == pytest.approx(55.932931 / 20, abs=2e-5)
    assert bool(eq.width)
    assert [len(part) for part in eq] == [6, 4]
    assert len(eq.select_tex(r"\sqrt{x^2 + 1}")) == 6
    with pytest.raises(LookupError, match="isolate"):
        len(eq.select_tex("x"))
    with pytest.raises(LookupError, match="syntax"):
        len(eq.select_term("x"))


def test_warm_copy_cannot_supply_ink_from_a_vanished_binding(project):
    entry = lock_sample(project)
    eq = equation()
    assert float(eq.width) > 0
    copy = eq.copy()
    path = project[1].get(entry["blob"])
    assert path.read_bytes().startswith(b"<?xml")
    path.unlink()
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    s.add(copy)
    s.timeline = P.Wait(1)
    with pytest.raises(DiagnosticError, match="LOCK_BLOB_MISSING"):
        s.to_wire()


@pytest.mark.parametrize("write", [False, True])
def test_the_wire_contains_closed_outlines_only(write, project):
    lock_sample(project)
    eq = equation()
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    if write:
        s.timeline = P.Write(eq)
    else:
        s.add(eq)
        s.timeline = P.Wait(1)
    pkg = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0)
    comp = pkg.Composition()
    kinds = [comp.Nodes(i).KindType() for i in range(comp.NodesLength())]
    assert fb.NodeKind.Glyph not in kinds and fb.NodeKind.Equation not in kinds
    assert kinds.count(fb.NodeKind.Path2D) >= (10 if write else 1)


def test_explicit_materialization_makes_width_available_for_placement(project, monkeypatch):
    script, store = project
    lock_sample(project)
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("asked for TeX"))
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = script.with_suffix(".lock"), store
    eq = equation()
    s.materialize_tex(eq)
    assert float(eq.width) > 2
    assert bool(eq.height)


def require_tex():
    try:
        tex_lock.find_tools()
    except tex_lock.TexUnavailable as error:
        if os.environ.get("PALLADION_REQUIRE_TEX") == "1":
            pytest.fail(str(error))
        pytest.skip(str(error))


def _built(project, scene, target, pld_ir, *, layouts=0):
    out = project[0].parent / target
    status = runner.run(scene, ["--build", "--out", str(out)], script=project[0])
    report = json.loads((out / "report.json").read_bytes())
    assert status == runner.EXIT_OK, report
    assert report["jobs"][0]["typeset_calls"] == layouts  # the layout solver shares the batch counter
    pkg = out / "equation.pldn"
    return json.loads(subprocess.check_output([pld_ir.exe, "dump", str(pkg)])), pkg.read_bytes()


@needs_daemon
@pytest.mark.parametrize("mode", ["static", "select", "write"])
def test_real_package_on_a_host_without_tex(project, mode, runtime, pld_ir, monkeypatch):
    from palladion.layout import Flex

    lock_sample(project)
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("asked for TeX"))
    scene = P.Scene(fps=30)
    eq = equation()
    if mode == "select":
        assert len(eq[0]) == 6
    scene.add(Flex(eq, P.Square(side_length=1, key="after")))
    scene.timeline = P.Write(eq) if mode == "write" else P.Wait(.2)
    dump, _ = _built(project, scene, "ink", pld_ir, layouts=1)
    path = project[0].parent / "ink" / "equation.pldn"
    nodes = json.loads(subprocess.check_output([pld_ir.exe, "evaluate", str(path), "--frames", "0:1"]))["nodes"]
    world_x = {n["key"]: float.fromhex(nodes[str(n["id"])]["world"][12])
               for n in dump["composition"]["nodes"] if n.get("key")}
    # Even an unrevealed equation must reserve the full width of the ink.
    assert world_x["after"] - .5 == pytest.approx(world_x["eq"] + eq.ink_box()[2], abs=1e-5)
    assert not any(c["content"]["type"] == "StepClip"
                   for t in dump["composition"].get("tracks", []) for c in t["clips"])


@needs_daemon
def test_cold_write_then_same_package_from_the_lock(project, runtime, pld_ir, monkeypatch):
    require_tex()

    def build(name):
        scene = P.Scene(fps=30)
        scene.timeline = P.Write(equation())
        return _built(project, scene, name, pld_ir)[1]

    cold = build("first")
    assert len(list(project[0].with_suffix(".lock").glob("tex/*.json"))) == 1
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("asked for TeX"))
    assert build("again") == cold


def test_an_expression_cannot_be_the_source_of_a_locked_path(project):
    with pytest.raises(TypeError, match="takes one or more TeX strings"):
        P.MathTex(2 * X.time(), engine="tex")


def test_refuse_materialization_when_scene_has_selected_a_different_lock(project, monkeypatch):
    script, store = project
    lock_sample(project)
    scene = P.Scene(fps=30)
    scene.lock_dir, scene.blob_store = script.with_name("different.lock"), store
    scene.add(equation())
    scene.timeline = P.Wait(.5)
    out = script.parent / "out"
    monkeypatch.setattr(runner.Runner, "build", lambda *args: pytest.fail("used a different lock"))
    assert runner.run(scene, ["--build", "--out", str(out)], script=script) != runner.EXIT_OK
    assert "PROJECT_MISMATCH" in (out / "report.json").read_text()


def test_automatic_lock_binding_does_not_hide_a_live_read(project):
    lock_sample(project)
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    eq = equation()
    s.add(eq, P.Dot((eq.live.get_width(), 0, 0)))
    s.timeline = P.Wait(.2)
    assert s.to_wire().startswith(b"PLDN")


@pytest.mark.parametrize("read", [float, bool])
def test_intrinsic_width_is_local_and_only_reads_materialized_ink(read, project, tool):
    eq = equation()
    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
        read(eq.intrinsic_width)
    lock_sample(project)
    for item in (eq, P.MathTex(r"x^2")):
        width = float(item.width)
        item.scale(2)
        assert read(item.intrinsic_width) == pytest.approx(read(width))
        assert float(item.width) == pytest.approx(width * 2)


def test_a_selection_of_an_unmarked_occurrence_cannot_disappear(project):
    require_tex()
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    eq = P.MathTex("x", "+x", engine="tex")
    s.materialize_tex(eq)
    assert len(eq.select_tex("x", occurrence=1)) == 1
    with pytest.raises(LookupError, match="isolate"):
        len(eq.select_tex("x", occurrence=2))


def test_custom_macro_and_isolated_groups(project):
    require_tex()
    script, store = project
    scene = P.Scene(fps=30)
    scene.lock_dir, scene.blob_store = script.with_suffix(".lock"), store
    eq = P.MathTex(r"\pair{x} + y", engine="tex", substrings_to_isolate=["y"],
                   tex_template=r"\newcommand{\pair}[1]{(#1,#1)}")
    scene.materialize_tex(eq)
    assert len(eq[0]) == 7 and len(eq.select_tex("y")) == 1


def test_no_outline_cannot_become_a_permanent_binding(project):
    require_tex()
    scene = P.Scene(fps=30)
    scene.lock_dir, scene.blob_store = project[0].with_suffix(".lock"), project[1]
    with pytest.raises(DiagnosticError, match="TYPESET_INVALID"):
        scene.materialize_tex(P.MathTex(r"\phantom{1}", engine="tex"))
    assert not list(scene.lock_dir.glob("tex/*.json"))


@needs_daemon
def test_play_of_one_external_part_compiles_without_a_preceding_size_read(project, pld_ir, runtime):
    require_tex()
    scene = P.Scene(fps=30)
    eq = equation()
    scene.play(P.Write(eq[1]))
    scene.wait(.1)
    _built(project, scene, "part", pld_ir)


PART_PLAYS = {
    "write": lambda s, eq: s.play(P.Write(eq[1])),
    "beside another": lambda s, eq: s.play(P.FadeIn(eq[1]), P.FadeIn(P.Square(key="other"))),
    "in a group": lambda s, eq: s.play(P.FadeIn(P.VGroup(eq[1], P.Square(key="other")))),
    "faded out": lambda s, eq: (s.add(eq), s.play(P.FadeOut(eq[1]))),
    "transformed": lambda s, eq: (s.add(eq), s.play(P.Transform(eq[0], P.Square(key="other")))),
    "played twice": lambda s, eq: (s.play(P.Write(eq[1])), s.play(P.FadeOut(eq[1]))),
}


@pytest.mark.parametrize("attached", [False, True], ids=["", "beside what goes along"])
@pytest.mark.parametrize("form", PART_PLAYS)
def test_a_play_of_an_uncompiled_part_asks_for_no_page(form, attached, project, fake):
    """What a play leaves is recorded when it is written; the page arrives at the build. (No TeX needed.)"""
    scene, eq = P.Scene(fps=30), equation()
    if attached:  # from then on each play looks for what of it goes along
        scene.add(held := P.Square(key="held"), dot := P.Dot(key="dot"))
        dot.attach_to(held)
        scene.play(held.animate.shift(P.UP))
    PART_PLAYS[form](scene, eq)
    with pytest.raises(DiagnosticError, match="materialize_tex"):
        eq[1].get_center()
    assert not project[0].with_suffix(".lock").exists()


def test_a_play_of_an_uncompiled_part_leaves_the_others_known(project, fake):
    scene, eq, square = P.Scene(fps=30), equation(), P.Square(key="other")
    scene.add(square)
    scene.play(P.Write(eq[1]), square.animate.shift(P.UP))
    assert tuple(square.get_center()) == (0., 1., 0.)


def test_external_width_and_item_ink_in_em_match_the_native_example(project, tool):
    # Compare ink in DVI order. Use the x glyph as an anchor: the native
    # radical pivots at its centre whereas the DVI starts at its top.
    import numpy as np

    lock_sample(project)
    outside = equation()
    native = P.MathTex(r"\sqrt{x^2 + 1} = \frac{a}{b}")

    def ink(eq):
        structure = eq._ask_structure()
        items = [structure.items[i] for i in eq._display_order(structure)]
        assert [i for i, it in enumerate(items) if it.rule] == [1, 8]
        boxes = np.array([it.ink for it in items])
        return boxes - np.tile(boxes[2, :2], 2)

    np.testing.assert_allclose(ink(native), ink(outside), atol=.01)


@pytest.mark.parametrize("src,token", [
    (r"\frac{a}{b}", "a"),  # not the a in the name of the control word
    (r"x^2 + y_2", "2"),
    (r"t^\alpha", r"\alpha"),
])
def test_isolating_an_atom_keeps_the_ink_and_selects_only_that_atom(project, src, token):
    require_tex()
    scene = P.Scene(fps=30)
    scene.lock_dir, scene.blob_store = project[0].with_suffix(".lock"), project[1]
    plain = P.MathTex(src, engine="tex")
    marked = P.MathTex(src, engine="tex", substrings_to_isolate=[token])
    scene.materialize_tex(plain, marked)
    assert len(marked.select_tex(token)) == (2 if token == "2" else 1)
    assert len(marked.select_tex(token, occurrence=1)) == 1
    for a, b in zip(plain._ask_structure().items, marked._ask_structure().items, strict=True):
        assert a.shape == b.shape
        assert a.ink == pytest.approx(b.ink, abs=1e-6)


def test_two_spellings_of_one_marked_page_retain_their_own_source_ranges(project):
    require_tex()
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    eqs = [P.MathTex(src, engine="tex", substrings_to_isolate=["2"]) for src in ("x^2", "x^{2}")]
    s.materialize_tex(*eqs)
    for eq in eqs:
        assert len(eq[0]) == 2
        assert len(eq.select_tex("2")) == 1


def test_external_paragraph_parts_terminate_a_control_word(project):
    require_tex()
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    text = P.Tex(r"\LaTeX", "xyz", engine="tex", tex_to_color_map={"x": P.RED})
    s.materialize_tex(text)
    assert len(text.select_tex(r"\LaTeX")) == len(text[0]) > 0
    assert len(text.select_tex("xyz")) == 3
    assert len(text.select_tex("x")) == 1
    assert text[1][0].get_color() == P.RED
