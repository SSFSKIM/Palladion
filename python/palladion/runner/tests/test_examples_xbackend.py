"""examples-xbackend's script (examples/tools/examples_xbackend.py) compares a frame with Tier-1
content under xbackend-3d with both hosts' entity buffers, and fails one that left none, before
any pixel is compared (pld-compare refuses that profile without the entity measure)."""

from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "examples" / "tools" / "examples_xbackend.py"


def _load():
    spec = importlib.util.spec_from_file_location("examples_xbackend", SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _host(root: Path, frames: list[dict]) -> Path:
    d = root / "s" / "xbackend"
    d.mkdir(parents=True)
    (d / "frames.json").write_text(json.dumps({"format": "palladion.xbackend-frames/0", "frames": frames}))
    return root


def _run(monkeypatch, tmp_path, mac_frames, l4_frames):
    mod = _load()
    calls = []

    def fake(cmd, **_kw):
        calls.append(cmd)
        return subprocess.CompletedProcess(cmd, 0, "", "")

    monkeypatch.setattr(mod.subprocess, "run", fake)
    mac = _host(tmp_path / "mac", mac_frames)
    l4 = _host(tmp_path / "l4", l4_frames)
    monkeypatch.setattr(sys, "argv", ["x", str(mac), str(l4), "--out", str(tmp_path / "out")])
    return mod.main(), calls, json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())


def test_a_tier1_frame_is_compared_with_both_entity_buffers(monkeypatch, tmp_path):
    frames = [{"frame": 0, "file": "000000.png", "tier1": False},
              {"frame": 9, "file": "000009.png", "tier1": True, "entity": "000009.entity"}]
    status, calls, _ = _run(monkeypatch, tmp_path, frames, frames)
    assert status == 0
    assert "--entity" not in calls[0] and calls[0][calls[0].index("--profile") + 1] == "within-1"
    three_d = calls[1]
    assert three_d[three_d.index("--profile") + 1] == "xbackend-3d"
    i = three_d.index("--entity")
    assert three_d[i + 1:i + 3] == [str(tmp_path / "mac" / "s" / "xbackend" / "000009.entity"),
                                    str(tmp_path / "l4" / "s" / "xbackend" / "000009.entity")]


def test_a_tier1_frame_without_an_entity_buffer_fails_uncompared(monkeypatch, tmp_path):
    with_entity = [{"frame": 9, "file": "000009.png", "tier1": True, "entity": "000009.entity"}]
    without = [{"frame": 9, "file": "000009.png", "tier1": True}]
    status, calls, results = _run(monkeypatch, tmp_path, with_entity, without)
    assert status == 1 and calls == []
    assert results[0]["pass"] is False and "entity" in results[0]["why"]
