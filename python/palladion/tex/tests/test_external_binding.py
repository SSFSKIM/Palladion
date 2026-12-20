"""A build must bind every external page it consumes, including measurements alone."""

from pathlib import Path

import pytest

import palladion as P
from palladion.animation import bake
from palladion.core.invocation import building
from palladion.ir import container, schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex
from palladion.tex import tex_lock
from palladion.tex.tests.test_external import equation, lock_sample, project  # noqa: F401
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


def test_write_wire_publishes_cold_ink_but_inspection_does_not(project, recorded_tex):
    script, _ = project
    scene = scene_for((script.with_name("selected.py"), BlobStore(script.parent / "selected-blobs")))
    scene.timeline = P.Write(equation()[1])
    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
        scene.to_wire()
    assert not scene.lock_dir.exists()
    path = script.parent / "wire"
    scene.write_wire(path)
    assert not script.with_suffix(".lock").exists() and not project[1].root.exists()
    assert scene.blob_store.root.exists()
    assert path.read_bytes() == scene.to_wire()


def test_direct_build_construct_uses_its_own_lock_even_for_a_measurement_alone(project):
    script, store = project
    lock_sample(project)
    eq = equation()
    assert float(eq.width) > 2

    class Example(P.Scene):
        def construct(self):
            self.lock_dir, self.blob_store = script.with_name("other.lock"), store
            self.add(P.Square(side_length=float(eq.width)))
            self.wait(.2)

    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
        Example(fps=30).to_wire(for_build=True)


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
