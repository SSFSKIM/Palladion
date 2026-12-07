"""The frame key's encoding plan and the producer's snapshot check, through `pld-ir`
(K1.f).

- The bench scenes' snapshots (bench_builder.py's W-math-sized scene, the static-path
  scene of perf/workloads/static_paths) are keyed under PALLADION_SELF_CHECK=1, which
  makes every canonical encoding the plan serves, the realizer's per-step overlay
  encodings included, abort unless the reflective encoder writes the same bytes;
  and the keys are the same with the self-check off.
- What a built package can carry into a snapshot (a transform that is not finite
  at the frame, the diagnostic scene.h promises; an enum value no snapshot holds)
  is refused with the same code and message whether the producer runs its full
  check (self-check on) or its own (off, as in a release build).

Run by ctest (`pld_ir_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import importlib.util
import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from palladion.core import Camera, Group, Path as PathNode, Scene, Surface

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_ir_python)", pytrace=False)

ROOT = Path(__file__).resolve().parents[4]


def keys(pldn: Path, *args: str, self_check: bool) -> subprocess.CompletedProcess:
    env = dict(os.environ, PALLADION_SELF_CHECK="1" if self_check else "0")
    return subprocess.run([PLD_IR, "keys", str(pldn), *args], capture_output=True, text=True, env=env)


def build(scene: Scene, tmp: Path, name: str) -> Path:
    wire, pldn = tmp / f"{name}.wire", tmp / f"{name}.pldn"
    scene.write_wire(wire)
    p = subprocess.run([PLD_IR, "build", str(wire), "-o", str(pldn)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    return pldn


def load(path: Path, name: str):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.mark.parametrize("steps", ["1", "4"])
def test_bench_scenes_key_alike_through_the_plan_and_the_reflective_encoder(tmp_path, steps):
    w_math = build(load(ROOT / "cpp/ir/tests/py/bench_builder.py", "bench_builder").scene(), tmp_path, "w_math")
    out = tmp_path / "static"
    out.mkdir()
    # 2,000 static paths: the per-step encodings of a scene where nothing moves.
    subprocess.run([sys.executable, str(ROOT / "perf/workloads/static_paths/static_paths.py"), str(out), "2000"],
                   check=True, env=dict(os.environ, PYTHONPATH=str(ROOT / "python")))
    wire = out / "static_paths.wire"
    static = tmp_path / "static.pldn"
    subprocess.run([PLD_IR, "build", str(wire), "-o", str(static)], check=True, capture_output=True)
    # W-math: the start, the middle of a tween (moving opacities) and an expression's frames.
    for pldn, ranges in ((w_math, ["0:6", "1400:1406", "2810:2815"]), (static, ["0:3"])):
        for frames in ranges:
            checked = keys(pldn, "--steps", steps, "--frames", frames, self_check=True)
            assert checked.returncode == 0, checked.stderr[-2000:]
            plain = keys(pldn, "--steps", steps, "--frames", frames, self_check=False)
            assert plain.returncode == 0, plain.stderr[-2000:]
            assert checked.stdout == plain.stdout
            assert len(checked.stdout.splitlines()) == int(frames.split(":")[1]) - int(frames.split(":")[0])


def square() -> PathNode:
    verbs = np.array([0, 1, 1, 1, 4], dtype=np.uint8)
    return PathNode(verbs, np.array([[-1, -1], [1, -1], [1, 1], [-1, 1]], dtype=np.float64))


def mesh(**kw) -> Surface:
    return Surface(positions=[[0, 0, 0], [1, 0, 0], [0, 1, 0]], indices=[[0, 1, 2]], **kw)


def overflowing_overlay() -> Scene:
    s = Scene(fps=30)
    s.timeline = s.beat(1.0)
    p = square()
    p.fill_opacity = 1.0
    p.scale = (1e39, 1.0, 1.0)  # finite in float64, infinite once narrowed
    s.add(p)
    return s


def overflowing_model() -> Scene:
    s = Scene(fps=30)
    s.timeline = s.beat(1.0)
    m = mesh()
    m.scale = (1e39, 1.0, 1.0)
    s.add(Camera(), m)
    return s


def overflowing_card() -> Scene:
    s = Scene(fps=30)
    s.timeline = s.beat(1.0)
    card = Group(embedding="planar_in_world")
    card.scale = (1e39, 1.0, 1.0)
    p = square()
    p.fill_opacity = 1.0
    card.add(p)
    s.add(Camera(), card)
    return s


def camera_of_zero_scale() -> Scene:
    s = Scene(fps=30)
    s.timeline = s.beat(1.0)
    c = Camera()
    c.scale = (0.0, 0.0, 0.0)
    s.add(c, mesh())
    return s


@pytest.mark.parametrize("make, field", [
    (overflowing_overlay, "overlay.steps[0].draws[0].transform"),
    (overflowing_model, "tier1.draws[0].model"),
    (overflowing_card, "tier1.cards[0].plane"),
    (camera_of_zero_scale, "view.steps[0].view_from_world"),
])
def test_a_non_finite_transform_is_named_alike_with_the_full_check_and_without(tmp_path, make, field):
    pldn = build(make(), tmp_path, make.__name__)
    diagnostics = {}
    for self_check in (True, False):
        p = keys(pldn, "--frames", "0:1", self_check=self_check)
        assert p.returncode != 0
        diagnostics[self_check] = [json.loads(line) for line in p.stderr.splitlines() if line.startswith("{")]
    assert diagnostics[True] == diagnostics[False]
    found = [d for d in diagnostics[False] if d["code"] == "SNAPSHOT_INVALID"]
    assert found, diagnostics[False]
    assert any(f": {field}: holds a non-finite entry" in d["message"] for d in found), found


def unlisted(attr: str) -> Scene:
    """A value the evaluator copies from the package, set to one no snapshot holds."""
    s = Scene(fps=30)
    s.timeline = s.beat(1.0)
    if attr == "fill_rule":
        p = square()
        p.fill_opacity = 1.0
        p.fill_rule = 7
        s.add(p)
    elif attr == "projection":
        c = Camera()
        c.projection = 7
        s.add(c, mesh())
    else:
        m = mesh()
        m.domain = 7
        s.add(Camera(), m)
    return s


@pytest.mark.parametrize("attr, field", [
    ("fill_rule", "overlay.steps[0].draws[0].fill_rule"),
    ("projection", "view.steps[0].projection"),
    ("domain", "tier1.draws[0].domain"),
])
def test_an_unlisted_value_from_the_package_is_named_alike_with_the_full_check_and_without(tmp_path, attr, field):
    wire, pldn = tmp_path / "s.wire", tmp_path / "s.pldn"
    unlisted(attr).write_wire(wire)
    built = subprocess.run([PLD_IR, "build", str(wire), "-o", str(pldn)], capture_output=True, text=True)
    if built.returncode != 0:  # the build refuses it: nothing reaches a snapshot
        return
    diagnostics = {}
    for self_check in (True, False):
        p = keys(pldn, "--frames", "0:1", self_check=self_check)
        assert p.returncode != 0
        diagnostics[self_check] = [json.loads(line) for line in p.stderr.splitlines() if line.startswith("{")]
    assert diagnostics[True] == diagnostics[False]
    assert any(d["code"] == "SNAPSHOT_INVALID" and f": {field}: 7, not a value a snapshot holds" in d["message"]
               for d in diagnostics[False]), diagnostics[False]
