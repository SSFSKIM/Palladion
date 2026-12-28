"""G2's round trip from Python: the SDK writes the wire form, `pld-ir` builds the
package, and both C++ (`pld-ir dump`) and Python read it back bit for bit.

Run by ctest (`pld_ir_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import inspect
import json
import os
import struct
import subprocess
import textwrap
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import Flicks, Group, Path as PathNode, Scene
from palladion.ir import container
from palladion.ir import schema_fb as fb

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_ir_python)", pytrace=False)


def f64(pattern: int) -> float:
    return struct.unpack("<d", struct.pack("<Q", pattern))[0]


def pattern(v: float) -> int:
    return struct.unpack("<Q", struct.pack("<d", v))[0]


AWKWARD = [
    0x8000000000000000,  # -0.0
    0x7FF8000000000123,  # quiet NaN with a payload
    0xFFF0000000000001,  # signalling NaN, sign set
    0x0000000000000001,  # smallest denormal
    0x800FFFFFFFFFFFFF,  # largest negative denormal
    0xFFF0000000000000,  # -inf
    0x7FEFFFFFFFFFFFFF,  # max double
]
INT64_MIN, INT64_MAX = -(2**63), 2**63 - 1


def run(*args: str, ok: bool = True) -> subprocess.CompletedProcess:
    p = subprocess.run([PLD_IR, *args], capture_output=True, text=True)
    if ok:
        assert p.returncode == 0, p.stderr
    return p


def build(scene: Scene, tmp: Path, name: str = "scene") -> tuple[Path, dict]:
    wire = tmp / f"{name}.wire"
    scene.write_wire(wire)
    out = tmp / f"{name}.pldn"
    hashes = json.loads(run("build", str(wire), "-o", str(out)).stdout)
    return out, hashes


def awkward_scene() -> Scene:
    s = Scene(fps=(24000, 1001), background=(f64(AWKWARD[0]), 0.5, 1.0))
    root = Group(key="content")
    for i in range(3):
        verbs = [fb.PathVerb.MoveTo, fb.PathVerb.LineTo, fb.PathVerb.CubicTo, fb.PathVerb.Close]
        pts = np.array([[0, 0], [1, 0], [1, 1], [0.5, 2], [0, 1]], dtype=np.float64) * (1 + (i % 2))
        p = PathNode(verbs, pts, label=f"path {i}")
        p.fill_color = tuple(f64(b) for b in AWKWARD[:3])
        p.stroke_width = f64(AWKWARD[3])
        root.add(p)
    wave = Group(type_name="Wave")
    wave.opacity = E.sin(E.time() * f64(AWKWARD[1])) * f64(AWKWARD[6]) + E.time() * f64(AWKWARD[5]) + f64(AWKWARD[4])
    root.add(wave)
    s.add(root)
    b1 = s.beat(1.0, label="π intro")
    b2 = s.beat(2.0, min=Flicks(1), max=3)
    s.timeline = s.seq(b1, b2)
    s.constrain(b1.end, s.cue("riemann", Flicks(INT64_MIN + 1)))  # lo, hi unbounded: the int64 extremes
    return s


@pytest.fixture
def tmp(tmp_path: Path) -> Path:
    return tmp_path


def dump(path: Path) -> dict:
    return json.loads(run("dump", str(path)).stdout)


# A node that blends normally, is its parent's content and shows as no group of its own (package.fbs Node).
NODE_DEFAULTS = {"blend": 0, "part": 0, "isolate": 0, "mask_kind": 1, "at_opening": 0, "card_shadow": 0}


def strip_build_outputs(d):
    """The wire and the package differ only by what the build writes: node ids,
    resource hashes, resource indices (sorted by hash), the baked results and the
    entity table."""
    if isinstance(d, dict):
        return {k: strip_build_outputs(v) for k, v in d.items()
                if not (d.get("_type") == "Node" and k == "id")
                and not (d.get("_type") == "ScenePackage" and k in ("baked", "entities"))
                and not (d.get("_type") == "ResourceEntry" and k == "hash")
                and not (d.get("_type") == "PathResource" and k == "data")
                # The build stores every default (one encoding); the SDK writes no view group
                # where the scene names none (package.fbs Composition.view_group), no camera where it has one, no background that changes, no finish where it says none, and no look but another than film.
                and not (d.get("_type") == "Composition" and k == "look" and v == 0)
                and not (d.get("_type") == "Composition" and k in ("view_group", "camera", "finish", "background_of") and v == 0xFFFFFFFF)
                and not (d.get("_type") == "Path2D" and k in ("rest", "edge") and v == 0xFFFFFFFF)  # nor a drawing at rest, a soft edge
                and not (d.get("_type") == "Node" and k in NODE_DEFAULTS and v == NODE_DEFAULTS[k])}  # nor these
    if isinstance(d, list):
        return [strip_build_outputs(x) for x in d]
    return d


def test_round_trip_is_bit_exact(tmp: Path) -> None:
    scene = awkward_scene()
    pldn, hashes = build(scene, tmp)
    run("verify", str(pldn))
    wire_dump, pkg_dump = dump(tmp / "scene.wire"), dump(pldn)
    assert strip_build_outputs(wire_dump) == strip_build_outputs(pkg_dump)

    # The C++ side read every awkward value back with its exact bits.
    nodes = pkg_dump["composition"]["nodes"]
    paths = [n for n in nodes if n["type_name"] == "Path"]
    assert len(paths) == 3
    for n in paths:
        props = {p["id"]: p["value"]["value"]["values"] for p in n["properties"]}
        assert props[fb.PropertyId.FillColor] == [f"f64:{b:016x}" for b in AWKWARD[:3]]
        assert props[fb.PropertyId.StrokeWidth] == [f"f64:{AWKWARD[3]:016x}"]
    consts = {x["value"] for x in pkg_dump["composition"]["expr"]["nodes"] if x["op"] == fb.ExprOp.Const}
    assert {f"f64:{AWKWARD[i]:016x}" for i in (1, 4, 5, 6)} <= consts
    con = pkg_dump["composition"]["timing"]["constraints"][0]
    assert (con["lo"], con["hi"]) == (INT64_MIN, INT64_MAX)
    assert pkg_dump["composition"]["cues"][0]["time"] == INT64_MIN + 1
    assert all(n["id"] != 0 for n in nodes)

    # Python reads the built package with the generated accessors, bit for bit.
    c = container.read(pldn.read_bytes())
    assert c.built and c.package_hash.hex() == hashes["package_hash"]
    pkg = fb.ScenePackage.GetRootAs(c.ir, 0)
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (24000, 1001)
    comp = pkg.Composition()
    assert pattern(comp.Background().X()) == AWKWARD[0]
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.TypeName() != b"Path":
            continue
        prop = n.Properties(0)
        value = fb.Constant()
        value.Init(prop.Value().Bytes, prop.Value().Pos)
        assert [pattern(value.Values(j)) for j in range(value.ValuesLength())] == AWKWARD[:3]
        # The reference resolves to the path's bytes.
        src = fb.Path2D()
        src.Init(n.Kind().Bytes, n.Kind().Pos)
        ref = fb.PathResource()
        ref.Init(src.Source().Bytes, src.Source().Pos)
        data = fb.PathData.GetRootAs(c.resources[ref.Data().Index()][1], 0)
        assert data.VerbsLength() == 4 and data.PointsLength() == 10
    # Two of the three paths are equal: the build kept one resource for them.
    assert len(c.resources) == 2
    assert [h for h, _ in c.resources] == sorted(h for h, _ in c.resources)


def shifted(fn, lines: int):
    """`fn` recompiled `lines` lines further down its file: every node it creates
    gets another line number."""
    src = textwrap.dedent(inspect.getsource(fn))
    first = fn.__code__.co_firstlineno
    namespace: dict = {}
    exec(compile("\n" * (first - 1 + lines) + src, fn.__code__.co_filename, "exec"), fn.__globals__, namespace)
    return namespace[fn.__name__]


def test_build_is_deterministic_and_lines_change_nothing(tmp: Path) -> None:
    pa, a = build(awkward_scene(), tmp, "a")
    pb, b = build(shifted(awkward_scene, 7)(), tmp, "b")
    lines = lambda d: [n["provenance"]["line"] for n in d["composition"]["nodes"]]
    assert all(y == x + 7 for x, y in zip(lines(dump(pa)), lines(dump(pb))))
    assert a == b


def test_frame_rate_is_in_the_package_hash(tmp: Path) -> None:
    def scene(fps):
        s = Scene(fps=fps)
        s.add(Group(key="x"))
        return s

    _, a = build(scene(60), tmp, "a")
    _, b = build(scene((60000, 1001)), tmp, "b")
    _, c = build(scene(60), tmp, "c")
    assert a["package_hash"] != b["package_hash"]
    assert a == c


def test_duplicate_key_is_a_build_error_naming_both(tmp: Path) -> None:
    s = Scene()
    s.add(Group(key="dup"), Group(key="dup"))
    wire = tmp / "dup.wire"
    s.write_wire(wire)
    p = run("build", str(wire), "-o", str(tmp / "dup.pldn"), ok=False)
    assert p.returncode == 1
    d = json.loads(p.stderr.splitlines()[0])
    assert d["code"] == "DUPLICATE_NODE_KEY" and d["severity"] == "error"
    assert "node 1" in d["message"] and "node 2" in d["message"]
    assert d["file"].endswith("test_roundtrip.py") and d["line"] > 0
    assert not (tmp / "dup.pldn").exists()


def solved(path: Path) -> list[tuple[int, int]]:
    """The solved spans, in frames."""
    return [(i["start"], i["end"]) for i in dump(path)["baked"]["solved"]]


def test_beats_off_the_frame_grid_land_on_frames(tmp: Path) -> None:
    s = Scene(fps=24)
    beats = [s.beat(0.1) for _ in range(5)]
    s.timeline = s.seq(*beats)
    out, _ = build(s, tmp, "free")
    spans = solved(out)
    assert spans == [(0, 2), (2, 4), (4, 6), (6, 8), (8, 10), (0, 10)]  # drifts 2 frames from 12

    s = Scene(fps=24)
    beats = [s.beat(0.1) for _ in range(5)]
    s.timeline = s.seq(*beats)
    s.constrain(s.timeline.end, s.cue("pinned", 0.5), lo=0, hi=0)  # 12 frames for 12 frames' worth
    out, _ = build(s, tmp, "pinned")
    spans = solved(out)
    assert spans[5] == (0, 12)
    assert sorted(b - a for a, b in spans[:5]) == [2, 2, 2, 3, 3]
