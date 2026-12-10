"""The runner reads a scene's blob store through its public name, `selected_blob_store`: no
underscore attribute the timeline scene defines is read or written by the runner, so the
scene may change its fields freely. And the read selects nothing: a scene that never chose a
store still has none after a run, and C6's store module is not imported for it."""

from __future__ import annotations

import ast
import subprocess
import sys
from pathlib import Path

PY = Path(__file__).resolve().parents[2]  # python/palladion
RUNNER = PY / "runner"
SCENE = PY / "timeline" / "scene.py"


def _scene_privates() -> set[str]:
    """Underscore names the timeline scene module defines on its objects (`self._x = ...`)."""
    out = set()
    for node in ast.walk(ast.parse(SCENE.read_text())):
        if (isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name) and node.value.id == "self"
                and node.attr.startswith("_") and not node.attr.startswith("__")):
            out.add(node.attr)
    return out


def _uses(path: Path, names: set[str]) -> list[str]:
    """Every read or write of one of `names` on an object other than `self`, as an attribute
    or as a literal given to getattr/setattr/hasattr/delattr."""
    found = []
    for node in ast.walk(ast.parse(path.read_text())):
        if isinstance(node, ast.Attribute) and node.attr in names and not (
                isinstance(node.value, ast.Name) and node.value.id == "self"):
            found.append(f"{path.name}:{node.lineno}: .{node.attr}")
        if (isinstance(node, ast.Call) and isinstance(node.func, ast.Name)
                and node.func.id in ("getattr", "setattr", "hasattr", "delattr") and len(node.args) >= 2
                and isinstance(node.args[1], ast.Constant) and node.args[1].value in names):
            found.append(f"{path.name}:{node.lineno}: {node.func.id}(..., {node.args[1].value!r})")
    return found


def test_the_runner_reads_no_private_of_the_timeline_scene() -> None:
    names = _scene_privates()
    assert names  # the scan sees the scene's fields, whatever they are named
    found = [u for f in sorted(RUNNER.glob("*.py")) for u in _uses(f, names)]
    assert not found, "the runner reads the timeline scene's privates; use its public names:\n" + "\n".join(found)


def test_a_run_of_a_scene_that_chose_no_store_creates_none(tmp_path) -> None:
    """The runner's read of the store is `selected_blob_store`, which selects nothing: after a
    run (whose build is replaced here; no daemon), the scene has still chosen no store and C6's
    store module was never imported."""
    code = f"""
import sys
from palladion import runner
from palladion.timeline import Scene
runner.Runner.build = lambda self, wire, package: True
s = Scene(fps=30)
status = runner.run(s, ["--out", {str(tmp_path / "out")!r}], script={str(tmp_path / "scene.py")!r})
assert status == runner.EXIT_OK, status
assert s.selected_blob_store is None
assert "palladion_materializer.blobstore.local" not in sys.modules, "a store was created"
print("ok")
"""
    p = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, cwd=tmp_path)
    assert p.returncode == 0 and p.stdout.strip() == "ok", p.stderr
