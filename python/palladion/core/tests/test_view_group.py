"""Scene.view_group: the 2D camera's view group (package.fbs Composition.view_group, C3 AD4)."""

from __future__ import annotations

import os
import subprocess
from pathlib import Path as File

import flatbuffers
import pytest

from palladion import expr as E
from palladion.core import ExprPath, Group, Path, Scene
from palladion.core.nodes import Captured, OutlineEnd, draw
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROOT = File(__file__).resolve().parents[4]
NONE = 0xFFFFFFFF
VIEW_GROUP_ID = 11  # Composition.view_group (package.fbs), after generated (id: 10)
VIEW_GROUP_SLOT = 4 + 2 * VIEW_GROUP_ID  # its vtable offset


def scene(mark: bool) -> tuple[Scene, Group]:
    s = Scene(fps=30)
    view = Group(key="view")
    view.add(Path([0, 1, 1], [[0, 0], [1, 0], [1, 1]], key="sq"))
    s.add(view, Path([0, 1], [[0, 0], [1, 0]], key="out"))
    s.timeline = s.beat(1)
    if mark:
        s.view_group = view
    return s, view


def composition(data: bytes):
    comp = fb.ScenePackage.GetRootAs(container.read(data).ir, 0).Composition()
    tab = comp._tab
    vtable = tab.Pos - tab.Get(flatbuffers.number_types.SOffsetTFlags, tab.Pos)
    return comp, tab.Get(flatbuffers.number_types.VOffsetTFlags, vtable)


def test_without_a_view_group_the_wire_holds_no_field(monkeypatch) -> None:
    # The default writes nothing: no field and no vtable entry, so a scene that never names a
    # group is the bytes it was before the member existed.
    s, _ = scene(False)
    assert s.view_group is None
    plain = s.to_wire()
    comp, vtable_size = composition(plain)
    assert comp.ViewGroup() == NONE and comp._tab.Offset(VIEW_GROUP_SLOT) == 0
    assert vtable_size <= 4 + 2 * VIEW_GROUP_ID  # ids below the view group's at most

    # A writer that cannot write the field at all gives the same bytes.
    def unknown(*_):
        raise AssertionError("the view group was written")

    monkeypatch.setattr(fb, "CompositionAddViewGroup", unknown)
    assert scene(False)[0].to_wire() == plain
    with pytest.raises(AssertionError):
        scene(True)[0].to_wire()


def test_a_view_group_is_written_as_its_nodes_index() -> None:
    s, view = scene(True)
    assert s.view_group is view
    comp, vtable_size = composition(s.to_wire())
    at = {comp.Nodes(i).Key().decode(): i for i in range(comp.NodesLength()) if comp.Nodes(i).Key()}
    assert comp.ViewGroup() == at["view"] and comp._tab.Offset(VIEW_GROUP_SLOT) != 0
    assert vtable_size == 4 + 2 * (VIEW_GROUP_ID + 1)
    s.view_group = None  # cleared: no field again
    assert composition(s.to_wire())[0]._tab.Offset(VIEW_GROUP_SLOT) == 0


def test_a_view_group_is_a_node_of_the_scene() -> None:
    s, _ = scene(False)
    with pytest.raises(TypeError, match="view group is a node"):
        s.view_group = 3  # type: ignore[assignment]
    s.view_group = Group()  # not in the tree: refused when the package is written
    with pytest.raises(ValueError, match="which is not on this scene"):
        s.to_wire()


def test_a_failed_compile_restores_the_view_group() -> None:
    s, view = scene(False)
    with pytest.raises(RuntimeError):
        with s.compiling():
            s.view_group = view
            raise RuntimeError("compile failed")
    assert s.view_group is None


def _pld_ir() -> str | None:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    return exe if os.path.exists(exe) else None


@pytest.mark.skipif(_pld_ir() is None, reason="no pld-ir built")
def test_the_engine_checks_what_the_view_group_names(tmp_path) -> None:
    # The SDK refuses argument types only; what the node may be is the engine's (validate.cpp
    # check_view_group): a Group builds, a Path does not.
    def build(s: Scene) -> subprocess.CompletedProcess:
        wire = tmp_path / "s.wire"
        s.write_wire(wire)
        return subprocess.run([_pld_ir(), "build", str(wire), "-o", str(tmp_path / "s.pldn")], capture_output=True,
                              text=True)

    s, _ = scene(True)
    p = build(s)
    assert p.returncode == 0, p.stderr
    s, view = scene(False)
    s.view_group = view.children[0]
    p = build(s)
    assert p.returncode != 0 and "PACKAGE_INVALID" in p.stderr and "the view group is a Group" in p.stderr, p.stderr


@pytest.fixture(scope="module")
def pld_ir() -> str:
    exe = _pld_ir()
    if exe is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


def test_a_change_of_shape_and_an_expression_path_under_a_moving_view_group_build(pld_ir, tmp_path) -> None:
    # A Transform's outline (one a node captures from two others) and an expression path (a Path2D
    # with an ExprPath source) under a view group that is not the identity, zoomed and panned
    # while the shape changes, build through pld-ir with no refusal.
    V = fb.PathVerb
    s = Scene(fps=30)
    view = Group(key="view")
    square = Path([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [[0, 0], [1, 0], [1, 1], [0, 1]], key="square")
    triangle = Path([V.MoveTo, V.LineTo, V.LineTo, V.Close], [[2, 0], [3, 0], [2.5, 1]], key="triangle")
    triangle.visible = 0.0
    changing = s.beat(1)
    square.choice = draw(square, Captured(OutlineEnd(square, 1), OutlineEnd(triangle), changing,
                                          (1 - E.time(), 0.0, E.time(), 0.0)))
    wave = ExprPath([V.MoveTo, V.LineTo, V.LineTo], [(0, -1), (1, -1 + 0.5 * E.time()), (2, -1)], key="wave")
    view.add(square, triangle, wave)
    s.add(view)
    s.timeline = changing
    view.scale = (2.5, 2.5, 1.0)
    view.tween("translation", to=(1.5, -0.5, 0.0), during=changing)
    s.view_group = view
    wire = tmp_path / "s.wire"
    s.write_wire(wire)
    p = subprocess.run([pld_ir, "build", str(wire), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    assert composition(wire.read_bytes())[0].ViewGroup() != NONE
