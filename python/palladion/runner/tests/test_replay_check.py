"""The replay gate job's script (examples/tools/replay_check.py) takes only scenes of examples/:
the artifact directory it empties first is named from the scene, never from the argument."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "examples" / "tools" / "replay_check.py"


def _run(tmp_path: Path, *scenes: str, cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, str(SCRIPT), "--out", str(tmp_path / "out"), *scenes], cwd=cwd,
                          capture_output=True, text=True)


def test_a_scene_outside_examples_is_refused_and_left_alone(tmp_path):
    decoy = tmp_path / "decoy"
    decoy.mkdir()
    (decoy / "scene.py").write_text("")
    for arg in (str(decoy), "../" + decoy.name, "examples/tools", "examples/../examples"):
        p = _run(tmp_path, arg, cwd=decoy if arg.startswith("..") else ROOT)
        assert p.returncode == 2, (arg, p.stderr)
        assert "examples/" in p.stderr, p.stderr
        assert (decoy / "scene.py").is_file(), f"{arg}: the scene's own directory was removed"
        assert not (tmp_path / "out").exists(), f"{arg}: a refused run wrote its output directory"


def test_a_scene_is_named_by_name_or_relative_path(monkeypatch):
    monkeypatch.chdir(ROOT)
    sys.path.insert(0, str(SCRIPT.parent))
    try:
        import replay_check
    finally:
        sys.path.remove(str(SCRIPT.parent))
    assert replay_check.scene_name("walking_skeleton") == "walking_skeleton"
    assert replay_check.scene_name("examples/walking_skeleton") == "walking_skeleton"
    assert replay_check.scene_name("examples/walking_skeleton/") == "walking_skeleton"
