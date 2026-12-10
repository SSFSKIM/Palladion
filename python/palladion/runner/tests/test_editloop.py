"""The edit-loop probe (perf/tools/editloop/editloop.py): it refuses a bad scene, run count or
edit before it makes any scratch; it names each phase for what it times; and it stops its own
daemon and removes its own directories however the runs end."""

from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "perf" / "tools" / "editloop" / "editloop.py"


def _load():
    spec = importlib.util.spec_from_file_location("editloop", SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@pytest.mark.parametrize("args, says", [
    (["--scene", "../python"], "not a scene directory"),
    (["--scene", "tools"], "not a scene directory"),
    (["--scene", "no_such_scene"], "not a scene directory"),
    (["--scene", "expr_surface", "--runs", "0"], "at least 1"),
    (["--scene", "expr_surface", "--edit", "2.4 * t"], "OLD=NEW"),
    (["--scene", "expr_surface", "--edit", "2.4 * t=2.5 * t"], "{k}"),
    (["--scene", "expr_surface", "--edit", "not in it=x{k}"], "is not in the scene"),
])
def test_bad_arguments_are_refused_before_any_scratch(tmp_path, args, says):
    before = set((ROOT / "examples").iterdir())
    p = subprocess.run([sys.executable, str(SCRIPT), *args, "--out", str(tmp_path / "out")],
                       capture_output=True, text=True)
    assert p.returncode == 2 and says in p.stderr
    assert set((ROOT / "examples").iterdir()) == before and not (tmp_path / "out").exists()


def test_phases_are_named_for_what_they_time():
    mod = _load()
    report = {"builder_seconds": 0.01, "jobs": [
        {"job": "build", "seconds": 0.05, "job_seconds": 0.04, "stages": [["typeset", 0.02]], "write_seconds": 0.001},
        {"job": "lint", "seconds": 0.02, "job_seconds": 0.015},
        {"job": "sheet", "seconds": 0.1, "job_seconds": 0.09, "rendered": 12}]}
    ph = mod.phases(report, 0.5)
    assert "builder" not in ph and ph["to_wire"] == 0.01
    assert ph["script"] == pytest.approx(0.5 - 0.01 - 0.17)
    assert ph["protocol"] == pytest.approx(0.025) and ph["sheet_rendered"] == 12


def test_a_failed_run_still_stops_its_daemon_and_removes_its_directories(monkeypatch, tmp_path):
    mod = _load()
    calls, made = [], []
    real_mkdtemp = mod.tempfile.mkdtemp

    def mkdtemp(**kw):
        d = real_mkdtemp(**{**kw, "dir": str(tmp_path)})
        made.append(Path(d))
        return d

    def run(cmd, **kw):
        calls.append((cmd, kw.get("env", {}).get("PALLADION_RUNTIME_DIR")))
        return subprocess.CompletedProcess(cmd, 1, "", "the scene failed")

    monkeypatch.setattr(mod.tempfile, "mkdtemp", mkdtemp)
    monkeypatch.setattr(mod.subprocess, "run", run)
    monkeypatch.setattr(mod, "PALLADION", Path(sys.executable))  # exists, so the stop is issued
    monkeypatch.setattr(sys, "argv", ["x", "--scene", "expr_surface", "--out", str(tmp_path / "out")])
    assert mod.main() == 1
    runtime = calls[0][1]
    assert runtime and runtime.startswith(str(tmp_path))
    stop = [c for c in calls if c[0][1:3] == ["daemon", "stop"]]
    assert stop and stop[0][1] == runtime  # this probe's daemon only
    assert made and not any(d.exists() for d in made)
