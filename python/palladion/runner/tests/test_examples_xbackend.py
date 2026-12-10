"""examples-xbackend's script (examples/tools/examples_xbackend.py) renders here the frames the
mini's replay left, from the mini's own package (root I3: the package crosses hosts), and
compares each pair under its profile: a frame with Tier-1 content under xbackend-3d with both
entity buffers, failing uncompared when one side left none (pld-compare refuses that profile
without the entity measure)."""

from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "examples" / "tools" / "examples_xbackend.py"

MAC = [{"frame": 0, "file": "000000.png", "tier1": False},
       {"frame": 9, "file": "000009.png", "tier1": True, "entity": "000009.entity"}]


def _load():
    spec = importlib.util.spec_from_file_location("examples_xbackend", SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _mac(root: Path) -> Path:
    (root / "s" / "xbackend").mkdir(parents=True)
    (root / "s" / "run").mkdir()
    (root / "s" / "xbackend" / "frames.json").write_text(json.dumps({"frames": MAC}))
    (root / "s" / "run" / "report.json").write_text(json.dumps({"preset": "preview", "size": [640, 360]}))
    return root


def _run(monkeypatch, tmp_path, here_frames):
    mod = _load()
    renders, compares = [], []

    def fake_frames(package, frames, sized, env, out, result):
        renders.append((package, frames, sized, env["PALLADION_RUNTIME_DIR"]))
        out.mkdir(parents=True, exist_ok=True)
        (out / "frames.json").write_text(json.dumps({"frames": here_frames}))

    def fake_run(cmd, **_kw):
        compares.append(cmd)
        return subprocess.CompletedProcess(cmd, 0, "", "")

    monkeypatch.setattr(mod.replay_check, "xbackend_frames", fake_frames)
    monkeypatch.setattr(mod.replay_check, "daemon", lambda env, *a: None)
    monkeypatch.setattr(mod.subprocess, "run", fake_run)
    mac = _mac(tmp_path / "mac")
    monkeypatch.setattr(sys, "argv", ["x", str(mac), "--out", str(tmp_path / "out")])
    status = mod.main()
    return status, renders, compares, json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())


def test_the_minis_package_is_rendered_here_and_each_pair_compared_under_its_profile(monkeypatch, tmp_path):
    status, renders, compares, _ = _run(monkeypatch, tmp_path, MAC)
    assert status == 0
    [(package, frames, sized, runtime)] = renders
    assert package == tmp_path / "mac" / "s" / "run" / "scene.pldn"
    assert frames == [0, 9] and sized == ["--preset", "preview", "--size", "640x360"]
    assert runtime.startswith("/tmp/pldxb-")
    assert "--entity" not in compares[0] and compares[0][compares[0].index("--profile") + 1] == "within-1"
    three_d = compares[1]
    assert three_d[three_d.index("--profile") + 1] == "xbackend-3d"
    i = three_d.index("--entity")
    assert three_d[i + 1] == str(tmp_path / "mac" / "s" / "xbackend" / "000009.entity")
    assert three_d[i + 2].endswith("/s/000009.entity")


def test_a_tier1_frame_without_an_entity_buffer_fails_uncompared(monkeypatch, tmp_path):
    here = [MAC[0], {"frame": 9, "file": "000009.png", "tier1": True}]
    status, _, compares, results = _run(monkeypatch, tmp_path, here)
    assert status == 1 and len(compares) == 1
    assert results[1]["pass"] is False and "entity" in results[1]["why"]


def test_differing_3d_flags_fail_uncompared(monkeypatch, tmp_path):
    here = [MAC[0], {"frame": 9, "file": "000009.png", "tier1": False}]
    status, _, compares, results = _run(monkeypatch, tmp_path, here)
    assert status == 1 and len(compares) == 1 and "3D pass" in results[1]["why"]
