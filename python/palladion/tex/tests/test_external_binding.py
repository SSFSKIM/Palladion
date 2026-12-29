"""A build must bind every external page it consumes, including measurements alone."""

import gc
import weakref
from pathlib import Path
from types import SimpleNamespace

import pytest

import palladion as P
from palladion.animation import bake
from palladion.core.invocation import building
from palladion.ir import container, schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex
from palladion.mobject import cuts, inset, stage, world
from palladion.runner.tests import test_speech as speech
from palladion.tex import tex_lock
from palladion.tex.tests.test_external import equation, lock_sample, project  # noqa: F401
from palladion.water import sea
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import write_tex


def scene_for(project):
    scene = P.Scene(fps=30)
    scene.lock_dir, scene.blob_store = project[0].with_suffix(".lock"), project[1]
    return scene


def test_writing_one_member_emits_the_owners_other_equation_as_locked_paths(project):
    lock_sample(project)
    dot, eq = P.Dot(), equation()
    Flex(dot, eq)
    scene = scene_for(project)
    scene.timeline = P.Write(dot)

    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    kinds = [comp.Nodes(i).KindType() for i in range(comp.NodesLength())]
    assert fb.NodeKind.Equation not in kinds
    assert kinds.count(fb.NodeKind.Path2D) >= 2


@pytest.mark.parametrize("copy", [False, True])
@pytest.mark.parametrize("problem,code", [
    ("unbound", "UNMATERIALIZED_EXTERNAL_TEX"),
    ("changed", "TYPESET_INVALID"),
    ("other-store", "LOCK_BLOB_MISSING"),
    ("vanished", "LOCK_BLOB_MISSING"),
])
def test_measurement_alone_needs_this_builds_binding(project, monkeypatch, copy, problem, code):
    script, store = project
    entry = lock_sample(project)
    eq = equation()
    with building(P.Scene(fps=30), script, None):
        assert float(eq.width) > 2
        if copy:
            eq = eq.copy()

    root = None
    if problem in ("unbound", "changed"):
        script = script.with_name("another.py")
        script.touch()
        if problem == "changed":
            changed = store.get(entry["blob"]).read_bytes() + b"\n"
            write_tex(script.with_suffix(".lock"), "test", script.stem, entry["request"],
                      store.put_bytes(changed), len(changed), {"latex": "test"}, "test")
    elif problem == "other-store":
        root = script.parent / "other"
    else:
        store.get(entry["blob"]).unlink()

    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("compiled on a read"))
    scene = P.Scene(fps=30)
    with building(scene, script, root), pytest.raises(DiagnosticError, match=code):
        scene.add(P.Square(side_length=float(eq.width)))


@pytest.mark.parametrize("member", [lambda eq: eq, lambda eq: eq[0], lambda eq: eq[0][0]],
                         ids=["equation", "part", "glyph"])
def test_declared_glyph_ink_and_cached_center_do_not_bypass_the_binding(project, member):
    script, store = project
    lock_sample(project)
    eq = equation()
    with building(P.Scene(fps=30), script, store.root):
        eq.declare_glyphs()
        assert float(eq.width) > 2
        target = member(eq.copy())

    with building(P.Scene(fps=30), script.with_name("other.py"), store.root):
        with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
            float(target.width)


@pytest.fixture
def recorded_tex(monkeypatch):
    # Keep the real validation and create-only publication, replacing only the tools.
    data = Path(__file__).with_name("dvisvgm_frac.svg").read_bytes()
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: {})
    monkeypatch.setattr(tex_lock, "_toolchain", lambda *a: {"latex": "test", "dvisvgm": "test"})
    monkeypatch.setattr(tex_lock, "_compile_one", lambda *a: data)


@pytest.mark.parametrize("part", [lambda eq: eq, lambda eq: eq[1]], ids=["equation", "part"])
@pytest.mark.parametrize("beside", ["nothing", "things elsewhere", "a view", "a view of it", "a stage"])
def test_write_wire_publishes_cold_ink_but_inspection_does_not(project, recorded_tex, monkeypatch, part, beside):
    # whether a process has made views, stages, layers in the world, cuts and seas is its own to know, so that no other test decides here
    for of, name in ((inset, "_ANY"), (stage, "_ANY"), (world, "_ANY"), (cuts, "ANY")):
        monkeypatch.setattr(of, name, [beside != "nothing"])
    monkeypatch.setattr(sea, "_ALL", [SimpleNamespace(_place=lambda *a, **k: None, _settled=lambda: None, _taken_away=lambda: None)] if beside != "nothing" else [])
    script, _ = project
    scene = scene_for((script.with_name("selected.py"), BlobStore(script.parent / "selected-blobs")))
    ink = part(equation())
    if beside == "a view":
        scene.add(P.View(P.Rectangle(width=4, height=2.25), width=3))
    elif beside == "a view of it":
        scene.add(P.View(P.Rectangle(width=4, height=2.25), width=3, only=[ink]))
    elif beside == "a stage":
        scene.add(P.View(P.Stage(P.Circle(), equation()), width=3))
    scene.timeline = P.Write(ink)
    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
        scene.to_wire()
    assert not scene.lock_dir.exists()
    path = script.parent / "wire"
    _, again = scene.write_wire(path), scene.to_wire()  # on one line, which a camera that the scene is given then names as its own
    assert not script.with_suffix(".lock").exists() and not project[1].root.exists()
    assert scene.blob_store.root.exists()
    assert path.read_bytes() == again


@pytest.mark.parametrize("start", [lambda s: s.to_wire(for_build=True), lambda s: s.to_wire(), lambda s: s.construct()],
                         ids=["build", "inspect", "manual"])
def test_construct_uses_its_own_lock_even_for_a_measurement_alone(project, start, monkeypatch):
    script, store = project
    lock_sample(project)
    eq = equation()
    assert float(eq.width) > 2

    class Example(P.Scene):
        def construct(self):
            self.lock_dir, self.blob_store = script.with_name("other.lock"), store
            self.add(P.Square(side_length=float(eq.width)))
            self.wait(.2)

    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("compiled on a read"))
    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
        start(Example(fps=30))


@pytest.mark.parametrize("first_build", [False, True], ids=["inspect", "build"])
@pytest.mark.parametrize("problem,code", [
    ("missing", "UNMATERIALIZED_EXTERNAL_TEX"),
    ("changed", "TYPESET_INVALID"),
    ("other-store", "LOCK_BLOB_MISSING"),
])
def test_next_build_checks_construct_measurements_without_keeping_the_equations(
        project, first_build, problem, code, monkeypatch):
    script, store = project
    entry = lock_sample(project)
    used = []

    class Example(P.Scene):
        def construct(self):
            eq = equation()
            used.append(weakref.ref(eq))
            self.add(P.Square(side_length=float(eq.width)))
            self.wait(.2)

    scene = Example(fps=30)
    scene.lock_dir = script.with_suffix(".lock")
    scene.to_wire(for_build=first_build)
    gc.collect()
    assert len(used) == 1 and used[0]() is None

    if problem == "missing":
        next((scene.lock_dir / "tex").glob("*.json")).unlink()
    elif problem == "changed":
        changed = store.get(entry["blob"]).read_bytes() + b"\n"
        write_tex(scene.lock_dir, "test", script.stem, entry["request"], store.put_bytes(changed),
                  len(changed), {"latex": "test"}, "test", replace=True)
    else:
        scene.blob_store = BlobStore(script.parent / "other")
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("recompiled a measurement"))
    with pytest.raises(DiagnosticError, match=code):
        scene.to_wire(for_build=True)
    assert len(used) == 1


def test_failed_measurement_cannot_seed_a_different_lock_in_the_same_construct(project):
    script, store = project
    entry = lock_sample(project)
    eq = equation()
    expected = float(eq.width)
    changed = store.get(entry["blob"]).read_bytes() + b"\n"
    other = script.with_name("other.lock")
    write_tex(other, "test", "other", entry["request"], store.put_bytes(changed),
              len(changed), {"latex": "test"}, "test")

    class Example(P.Scene):
        def construct(self):
            self.lock_dir = other
            with pytest.raises(DiagnosticError, match="TYPESET_INVALID"):
                float(eq.width)
            self.lock_dir = script.with_suffix(".lock")
            assert float(eq.width) == expected
            self.wait(.2)

    Example(fps=30).to_wire()


def test_measurement_and_emission_share_one_lookup_per_build(project, monkeypatch):
    script, store = project
    lock_sample(project)
    reads = []
    lookup = tex_lock.lookup

    def counted(lock, blobs, req):
        reads.append(blobs.root)
        return lookup(lock, blobs, req)

    monkeypatch.setattr(tex_lock, "lookup", counted)

    class Example(P.Scene):
        def construct(self):
            eq = equation()
            self.add(P.Square(side_length=float(eq.width)), eq.copy())
            self.wait(.2)

    scene = Example(fps=30)
    scene.lock_dir = script.with_suffix(".lock")
    scene.to_wire()
    assert reads == [store.root]
    scene.to_wire(for_build=True)
    assert reads == [store.root, store.root]


def test_tex_blob_override_cannot_change_which_narrations_are_bound(project, monkeypatch):
    script, store = project
    selected = BlobStore(script.parent / "other")
    speech.lock(script, pid="test", entry=speech.standin(selected))
    lock_sample((script, selected))

    class Example(P.Scene):
        def construct(self):
            self.add(P.Square(side_length=float(equation().width)))
            self.timeline = self.narrate("narr/seams", speech.TEXT, **speech.SPEC)

    scene = Example(fps=30)
    out = script.parent / "out"
    monkeypatch.setattr(P.runner.Runner, "build", lambda *args: True)
    status = P.runner.run(scene, ["--out", str(out), "--blob-root", str(selected.root)], script=script)
    assert status == P.runner.EXIT_USAGE
    assert speech.report(out)["blob_root_error"]["ids"] == ["narr/seams"]
    assert not scene.narrations[0].bound and scene.blob_store.root == store.root


def test_nested_materialization_settles_geometry_in_its_own_scene_then_restores_outer(project):
    script, store = project
    lock_sample(project)
    inner = scene_for(project)
    outer = P.Scene(fps=30)
    eq = P.MathTex(r"\sqrt{x^2 + 1}", r" = \frac{a}{b}", arg_separator="", engine="tex", height=2)
    with building(outer, script.with_name("outer.py"), store.root):
        inner.materialize_tex(eq)
        with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
            float(eq.width)
    assert eq.height == pytest.approx(2)


@pytest.mark.parametrize("traced", [True, False], ids=["trace", "bake"])
def test_updater_cannot_materialize_tex_before_the_score_guard(project, recorded_tex, traced):
    scene = scene_for(project)
    materialize, eq = scene.materialize_tex, equation()

    def step(m, dt):
        materialize(eq)
        m.shift(P.RIGHT * dt)

    dot = P.Dot()
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        if traced:
            dot.add_updater(step)
            scene.add(dot)
            scene.timeline = P.Wait(.2)
            scene.to_wire()
        else:
            bake.Builder(bake._Working(None)).call(dot, [(step, .1)], 0)
    assert not scene.lock_dir.exists()
