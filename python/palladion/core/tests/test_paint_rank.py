"""`Node.paint_rank` (the IR's PaintRank, C3 V1): the place among siblings of equal `z_index`
that the timeline's presence pass writes, so that it never goes into `z_index` itself. Read
unset as 0, written as the node's PaintRank property, and, through `pld-ir`, the order the
frame paints its siblings in: by z_index, then paint rank, then node order."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path as File

import pytest

from palladion.core import Path, Scene
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROOT = File(__file__).resolve().parents[4]
P = fb.PropertyId
SQUARE = ([0, 1, 1, 1, 4], [[0, 0], [1, 0], [1, 1], [0, 1]])


def scene() -> tuple[Scene, dict[str, Path]]:
    """Four squares under the root: `a` and `b` at z_index 0 ranked 2 and 1, `c` unranked
    (0), `d` at z_index -1 ranked 9; `b` steps to rank 3 after the first beat."""
    s = Scene(fps=30)
    first, step, second = s.beat(1), s.beat(0), s.beat(1)
    s.timeline = s.seq(first, step, second)
    sq = {k: Path(*SQUARE, key=k) for k in "abcd"}
    s.add(*sq.values())
    sq["a"].paint_rank = 2
    sq["b"].paint_rank = 1
    sq["d"].z_index = -1
    sq["d"].paint_rank = 9
    sq["b"].tween("paint_rank", to=3.0, during=step)
    return s, sq


def base(node) -> dict[int, list[float]]:
    """A serialized node's constant base values, by PropertyId."""
    out = {}
    for k in range(node.PropertiesLength()):
        p = node.Properties(k)
        if p.ValueType() != fb.Value.Constant:
            continue
        c = fb.Constant()
        c.Init(p.Value().Bytes, p.Value().Pos)
        out[p.Id()] = [c.Values(j) for j in range(c.ValuesLength())]
    return out


def test_paint_rank_reads_unset_as_zero_and_is_written_as_its_property() -> None:
    s, sq = scene()
    assert sq["c"].paint_rank == 0.0 and sq["a"].paint_rank == 2.0
    assert "paint_rank" not in sq["c"].stated_properties()
    assert sq["a"].stated_properties()["paint_rank"] == (2.0,)
    pkg = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0)
    comp = pkg.Composition()
    index = {comp.Nodes(i).Key(): i for i in range(comp.NodesLength())}
    assert {k: base(comp.Nodes(i)).get(P.PaintRank) for k, i in index.items() if k} == {
        b"a": [2.0], b"b": [1.0], b"c": None, b"d": [9.0]}
    assert base(comp.Nodes(index[b"d"]))[P.ZIndex] == [-1.0]
    tracked = {(comp.Tracks(k).Node(), comp.Tracks(k).Property()) for k in range(comp.TracksLength())}
    assert (index[b"b"], P.PaintRank) in tracked


@pytest.fixture
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


def test_the_frame_paints_siblings_by_z_index_then_paint_rank(pld_ir, tmp_path) -> None:
    s, _ = scene()
    (tmp_path / "scene.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "scene.wire"), "-o", str(tmp_path / "scene.pldn")],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "scene.pldn")], capture_output=True,
                                     text=True, check=True).stdout)
    entity = {n["key"]: i + 1 for i, n in enumerate(dump["composition"]["nodes"]) if n.get("key")}

    def painted(frame: int) -> list[str]:
        out = subprocess.run([pld_ir, "snapshot", str(tmp_path / "scene.pldn"), "--frame", str(frame)],
                             capture_output=True, text=True, check=True)
        [step] = json.loads(out.stdout)["overlay"]["steps"]
        by_entity = {v: k for k, v in entity.items()}
        return [by_entity[d["entity"]] for d in step["draws"]]

    # d first (z_index -1, whatever its rank); then at z_index 0: c (0), b (1), a (2) ...
    assert painted(0) == ["d", "c", "b", "a"]
    # ... until b steps to 3, past a.
    assert painted(29) == ["d", "c", "b", "a"]
    assert painted(30) == ["d", "c", "a", "b"]


K = fb.NodeKind
PAINTED = {  # what a scene holds as one picture among its pictures, or in its 3D space
    K.Group, K.FlexContainer, K.GridContainer, K.Path2D, K.Text, K.Equation, K.Surface, K.SubdivMesh, K.VolumeField,
    K.PointSplatCloud, K.ImplicitExpr, K.Sliced4D, K.SpaceDescriptor, K.Copies, K.Density, K.Lines}
PART_OF_ANOTHER = {  # the scene itself never holds one: a letter, a colour, a form of a drawing, an edge
    K.Glyph, K.GradientStop, K.StopList, K.LinearGradient, K.RadialGradient, K.SoftPicture, K.ImagePaint, K.FieldPaint,
    K.Form, K.FormLamp, K.FormPaint, K.FormLight, K.RestMesh, K.Edge, K.EdgePlace}


def test_each_kind_of_node_is_known_to_be_painted_in_an_order_or_not() -> None:
    from palladion.timeline.presence import _NOT_PAINTED

    names = {v: k for k, v in vars(K).items() if isinstance(v, int) and v}
    new = sorted(names[v] for v in names.keys() - PAINTED - PART_OF_ANOTHER - _NOT_PAINTED)
    assert not new, (
        f"new kinds of node: {', '.join(new)}. Does one have a place in the order of what is painted, over or under its "
        "neighbours? If not (it lights, looks, cuts, finishes, or says a value or what a thing is made of), add it to "
        "_NOT_PAINTED in python/palladion/timeline/presence.py, or the timeline writes it a paint_rank, which the engine may "
        "refuse. If it does, add it to PAINTED in this file; if only another node ever holds it, to PART_OF_ANOTHER.")
    twice = (PAINTED & PART_OF_ANOTHER) | (_NOT_PAINTED & (PAINTED | PART_OF_ANOTHER))
    assert not twice, f"painted and not painted: {sorted(names[v] for v in twice)}"
