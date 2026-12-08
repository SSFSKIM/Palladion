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


def test_an_output_inside_examples_is_refused_before_anything_is_emptied(tmp_path):
    # In a copy of the script's layout, so a regression empties a decoy and not the tree's scene.
    tools = tmp_path / "examples" / "tools"
    tools.mkdir(parents=True)
    (tools / SCRIPT.name).write_text(SCRIPT.read_text())
    (tools / "picks.py").write_text((SCRIPT.parent / "picks.py").read_text())  # which the script imports
    scene = tmp_path / "examples" / "walking_skeleton"
    scene.mkdir()
    (scene / "scene.py").write_text("")
    for out in ("examples", "examples/tools"):
        p = subprocess.run([sys.executable, str(tools / SCRIPT.name), "--out", out, "walking_skeleton"],
                           cwd=tmp_path, capture_output=True, text=True)
        assert p.returncode == 2 and "inside examples/" in p.stderr, (out, p.stderr)
        assert (scene / "scene.py").is_file(), f"--out {out}: the scene's own directory was emptied"


def test_only_a_directory_the_check_made_is_emptied(tmp_path):
    # An artifact directory with content and no marker (another checkout's examples/, say) is
    # refused and left intact; one holding the marker of an earlier run is the check's own.
    out = tmp_path / "out"
    theirs = out / "walking_skeleton"
    theirs.mkdir(parents=True)
    (theirs / "scene.py").write_text("keep me")
    p = _run(tmp_path, "walking_skeleton")
    assert p.returncode == 2 and "nothing was deleted" in p.stderr, p.stderr
    assert (theirs / "scene.py").read_text() == "keep me"
    sys.path.insert(0, str(SCRIPT.parent))
    try:
        import replay_check
    finally:
        sys.path.remove(str(SCRIPT.parent))
    (theirs / replay_check.MARKER).write_text("")
    replay_check.claim(theirs)
    assert sorted(x.name for x in theirs.iterdir()) == [replay_check.MARKER]
