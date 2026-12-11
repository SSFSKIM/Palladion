"""The edit-loop probe (perf/tools/editloop/editloop.py): it refuses a bad scene, run count or
edit before it makes any scratch; it names each phase for what it times; and it stops its own
daemon and removes its own directories however the runs end."""

from __future__ import annotations

import importlib.util
import json
import signal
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
        {"job": "sheet", "seconds": 0.1, "job_seconds": 0.09, "rendered": 12},
        {"job": "dump", "seconds": 0.03, "job_seconds": 0.025}]}
    ph = mod.phases(report, 0.5)
    assert "builder" not in ph and ph["to_wire"] == 0.01
    assert ph["script"] == pytest.approx(0.5 - 0.01 - 0.2)
    assert ph["protocol"] == pytest.approx(0.03) and ph["sheet_rendered"] == 12
    assert ph["build_other"] == pytest.approx(0.04 - 0.02 - 0.001)
    assert ph["other_jobs"] == pytest.approx(0.025)
    # every second of the wall is in exactly one phase
    named = sum(v for k, v in ph.items() if k not in ("total", "sheet_rendered"))
    assert named == pytest.approx(0.5)


def _harness(monkeypatch, tmp_path, scene_status: int, stop_status: int):
    mod = _load()
    calls, made = [], []
    real = mod.tempfile.mkdtemp

    def mkdtemp(suffix=None, prefix=None, dir=None):
        d = real(suffix, prefix, str(tmp_path))
        made.append(Path(d))
        return d

    def run(cmd, **kw):
        calls.append((cmd, kw.get("env", {}).get("PALLADION_RUNTIME_DIR"), kw.get("cwd"), kw.get("env", {})))
        status = stop_status if cmd[1:3] == ["daemon", "stop"] else scene_status
        return subprocess.CompletedProcess(cmd, status, "", "failed")

    monkeypatch.setattr(mod.tempfile, "mkdtemp", mkdtemp)
    monkeypatch.setattr(mod.subprocess, "run", run)
    monkeypatch.setattr(mod, "PALLADION", Path(sys.executable))
    monkeypatch.setattr(sys, "argv", ["x", "--scene", "expr_surface", "--edit", "2.4 * t=2.4{{k}} * t",
                                      "--out", str(tmp_path / "out")])
    return mod, calls, made


def test_a_failed_run_still_stops_its_own_daemon_and_removes_its_directories(monkeypatch, tmp_path):
    mod, calls, made = _harness(monkeypatch, tmp_path, scene_status=1, stop_status=0)
    assert mod.main() == 1
    runtime = calls[0][1]
    assert runtime and runtime.startswith(str(tmp_path))
    stop = [c for c in calls if c[0][1:3] == ["daemon", "stop"]]
    assert len(stop) == 1 and stop[0][1] == runtime and stop[0][2] == mod.ROOT  # this probe's daemon only
    assert len(made) == 2 and not any(d.exists() for d in made)


def test_a_failed_stop_is_reported_and_the_directories_still_go(monkeypatch, tmp_path):
    mod, _, made = _harness(monkeypatch, tmp_path, scene_status=1, stop_status=1)
    with pytest.raises(RuntimeError, match="daemon stop"):
        mod.main()
    assert len(made) == 2 and not any(d.exists() for d in made)


def test_a_term_during_setup_is_held_until_scratch_is_covered(monkeypatch, tmp_path):
    mod, _, made = _harness(monkeypatch, tmp_path, scene_status=1, stop_status=0)
    real = mod.tempfile.mkdtemp  # the harness's, which records each directory in `made`

    def mkdtemp_with_term(suffix=None, prefix=None, dir=None):
        d = real(suffix, prefix, dir)
        mod.signal.raise_signal(mod.signal.SIGTERM)  # between making the directory and covering it
        return d

    monkeypatch.setattr(mod.tempfile, "mkdtemp", mkdtemp_with_term)
    with pytest.raises(SystemExit) as e:
        mod.main()
    assert e.value.code == 128 + mod.signal.SIGTERM
    assert len(made) == 2 and not any(d.exists() for d in made)


def test_a_term_held_through_teardown_still_ends_the_probe(monkeypatch, tmp_path):
    mod, calls, made = _harness(monkeypatch, tmp_path, scene_status=0, stop_status=0)
    real_run = mod.subprocess.run

    def run(cmd, **kw):
        if cmd[1:3] == ["daemon", "stop"]:
            mod.signal.raise_signal(mod.signal.SIGTERM)  # arrives while the stop runs
            return subprocess.CompletedProcess(cmd, 0, "", "")
        return subprocess.CompletedProcess(cmd, 1, "", "scene failed")

    monkeypatch.setattr(mod.subprocess, "run", run)
    assert mod.main() == 1  # nonzero, and the teardown completed
    assert not any(d.exists() for d in made)


def test_every_k_in_the_edit_varies(monkeypatch, tmp_path):
    mod, _, _ = _harness(monkeypatch, tmp_path, scene_status=1, stop_status=0)
    written = []
    real_write = Path.write_text
    monkeypatch.setattr(Path, "write_text", lambda self, t, *a, **k: (written.append(t), real_write(self, t, *a, **k))[1])
    mod.main()
    assert any("2.4{1} * t" in t for t in written)


def test_the_sigterm_handler_is_restored_and_the_daemon_never_idles_out(monkeypatch, tmp_path):
    mod, calls, _ = _harness(monkeypatch, tmp_path, scene_status=1, stop_status=0)

    def mine(_n, _f):
        pass

    before = signal.signal(signal.SIGTERM, mine)
    try:
        assert mod.main() == 1  # a return
        assert signal.getsignal(signal.SIGTERM) is mine
        assert calls and all(c[3].get("PALLADION_DAEMON_IDLE_EXIT") == "0" for c in calls)
        mod2, _, _ = _harness(monkeypatch, tmp_path, scene_status=1, stop_status=1)
        with pytest.raises(RuntimeError):  # an exception
            mod2.main()
        assert signal.getsignal(signal.SIGTERM) is mine
        monkeypatch.setattr(sys, "argv", ["x", "--scene", "no_such_scene", "--out", str(tmp_path / "o")])
        with pytest.raises(SystemExit):  # a refusal before any scratch
            mod2.main()
        assert signal.getsignal(signal.SIGTERM) is mine
    finally:
        signal.signal(signal.SIGTERM, before)
