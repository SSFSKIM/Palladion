"""A trim on a `Glyph` from Python (C3 AD8, #134): the node states `trim_start` and
`trim_end` as base values and clips, beside fill and stroke clips at the same time (a
`Write` draws a glyph's border under its trim, then its fill), and the package the daemon
builds from it evaluates as #134 defines. A partial trim draws part of the outline, in
proportion of its curves, evaluated for the frame; exactly [0, 1] draws the item's
outline resource itself, as an untrimmed glyph does."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from palladion import runner
from palladion.client import default_daemon
from palladion.core import Equation, Glyph, Scene, TextStyle
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROOT = Path(__file__).resolve().parents[4]
P = fb.PropertyId


def scene(*, partial: float | None = None) -> Scene:
    """`x` as a glyph node: revealed over the first beat while its stroke
    widens and its fill fades in, then held whole; or, with `partial`, held at that trim."""
    s = Scene(fps=30)
    a, b = s.beat(1), s.beat(0.5)
    s.timeline = s.seq(a, b)
    g = Glyph((0, 1), key="g")
    s.add(Equation("x", g, style=TextStyle(font_size=0.8), key="eq"))
    g.stroke_width = 0.04
    if partial is not None:
        g.trim_end = partial
        return s
    g.trim_start = 0.0
    g.trim_end = 0.0
    g.fill_opacity = 0.0
    g.tween("trim_end", to=1.0, during=a)
    g.tween("stroke_width", to=0.08, during=a)
    g.tween("fill_opacity", to=1.0, during=a)
    return s


def test_a_glyph_states_its_trim_as_base_values_and_clips() -> None:
    s = scene()
    pkg = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0)
    comp = pkg.Composition()
    [g] = [i for i in range(comp.NodesLength()) if comp.Nodes(i).Key() == b"g"]
    node = comp.Nodes(g)
    base = {node.Properties(k).Id() for k in range(node.PropertiesLength())}
    assert {P.TrimStart, P.TrimEnd, P.FillOpacity, P.StrokeWidth} <= base
    tracked = {comp.Tracks(k).Property() for k in range(comp.TracksLength()) if comp.Tracks(k).Node() == g}
    assert tracked == {P.TrimEnd, P.StrokeWidth, P.FillOpacity}


def test_a_glyph_refuses_a_trim_mode_and_a_dash() -> None:
    """A glyph's trim is by proportion of curves: it has no mode, and no dash to cut."""
    g = Glyph((0, 1))
    for name in ("trim_mode", "dash", "dash_offset"):
        assert not hasattr(g, name), name


def _pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        pytest.skip("no pld-ir built")
    return exe


@pytest.fixture
def runtime(tmp_path, monkeypatch):
    if not default_daemon().exists():
        pytest.skip("no palladiond built")
    rt = Path("/tmp") / f"pldrt-glyph-trim-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield rt
    from palladion.client import Client
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def evaluated(s: Scene, tmp: Path) -> tuple[list[dict], str, dict]:
    """Every frame's evaluated nodes of the package the daemon builds, the glyph's id, and
    the package's resources by hash."""
    out = tmp / "out"
    assert runner.run(s, ["--build", "--out", str(out)], script=tmp / "glyph_trim.py") == runner.EXIT_OK
    package = out / "glyph_trim.pldn"
    pld_ir = _pld_ir()
    dump = json.loads(subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True,
                                     check=True).stdout)
    [gid] = [str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "g"]
    ev = subprocess.run([pld_ir, "evaluate", str(package)], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr
    resources = {h.hex(): data for h, data in container.read(package.read_bytes()).resources}
    return [json.loads(line)["nodes"] for line in ev.stdout.splitlines()], gid, resources


def prop(node: dict, name: str) -> float:
    return float.fromhex(node["properties"][name][0])


def test_a_revealed_glyph_draws_part_of_its_outline_then_its_resource(tmp_path, runtime) -> None:
    frames, g, _ = evaluated(scene(), tmp_path)
    whole = frames[-1][g]
    assert prop(whole, "trim_end") == 1.0 and prop(whole, "trim_start") == 0.0
    assert whole["geometry"]["kind"] == "PathResource", whole["geometry"]
    assert prop(whole, "fill_opacity") == 1.0 and prop(whole, "stroke_width") == 0.08
    mid = frames[15][g]
    assert 0.0 < prop(mid, "trim_end") < 1.0
    assert mid["geometry"]["kind"] == "Path", mid["geometry"]["kind"]
    assert 0.0 < prop(mid, "fill_opacity") < 1.0 and 0.04 < prop(mid, "stroke_width") < 0.08


CURVES = {fb.PathVerb.LineTo, fb.PathVerb.QuadTo, fb.PathVerb.CubicTo}


def test_a_glyph_held_at_half_its_trim_draws_half_its_curves(tmp_path, runtime) -> None:
    whole, gw, resources = evaluated(scene(partial=1.0), tmp_path / "whole")
    geometry = whole[0][gw]["geometry"]
    assert geometry["kind"] == "PathResource", geometry
    outline = fb.PathData.GetRootAs(resources[geometry["resource"]], 0)
    total = sum(1 for v in outline.VerbsAsNumpy() if v in CURVES)
    half, g, _ = evaluated(scene(partial=0.5), tmp_path / "half")
    drawn = half[0][g]["geometry"]
    assert drawn["kind"] == "Path", drawn["kind"]
    curves = sum(1 for v in drawn["verbs"] if v in ("LineTo", "QuadTo", "CubicTo"))
    assert total > 2 and abs(curves - total / 2) <= 1, (curves, total)
