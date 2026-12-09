"""The exit hook `import palladion` installs: a scene script that raises a diagnostic at module
level, before `palladion.run`, still writes `requests.json` first and ends as the run ends a build
with that diagnostic; nothing else it sees changes.

Each case runs a small script in its own process, since the hook acts at the process's exit.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

from palladion import runner
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import load_manifest

from .test_runner import needs_daemon, runtime  # noqa: F401 (fixture)
from .test_speech import ENTRY, SPEC, TEXT, lock, project, standin

READS_LENGTH = "length = n.duration  # read at module level"

NARRATING = f"""\
import palladion
from palladion.timeline import Parallel, Scene

scene = Scene(fps=30)
n = scene.narrate("narr/seams", {TEXT!r}, key="narration", **{SPEC!r})
{READS_LENGTH}
print(f"duration {{length}}")
scene.timeline = Parallel(n)
palladion.run(scene)
"""


def script_at(path: Path, text: str) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def launch(args: list[str], cwd: Path, **env: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, *args], cwd=cwd, capture_output=True, text=True,
                          env={**os.environ, **env})


def tree(root: Path) -> dict[str, tuple[int, bytes]]:
    """Every file under `root`, with its modification time and bytes."""
    return {str(p.relative_to(root)): (p.stat().st_mtime_ns, p.read_bytes())
            for p in sorted(root.rglob("*")) if p.is_file()}


def line_of(text: str, needle: str) -> int:
    return text.splitlines().index(needle) + 1


def first_build(tmp_path: Path) -> tuple[Path, Path, BlobStore, dict]:
    project(tmp_path)
    store = BlobStore(tmp_path / "blobs")
    script = script_at(tmp_path / "scenes" / "intro.py", NARRATING)
    out = tmp_path / "out"
    p = launch([str(script), "--out", str(out)], tmp_path, PALLADION_BLOB_ROOT=str(store.root))
    assert p.returncode == runner.EXIT_UNBOUND, p.stderr
    assert "duration" not in p.stdout and "Traceback" not in p.stderr, p.stderr
    where = f"{script}:{line_of(NARRATING, READS_LENGTH)}: UNMATERIALIZED_SPEECH_DURATION"
    assert f"palladion: {where}" in p.stderr, p.stderr
    manifest = load_manifest(out / "requests.json")
    assert [r["id"] for r in manifest["requests"]] == ["narr/seams"]
    assert (manifest["project"], manifest["scene"]) == ("k9-test", "intro")
    report = json.loads((out / "report.json").read_text())
    assert report["status"] == runner.EXIT_UNBOUND and report["unbound"] == ["narr/seams"]
    assert report["diagnostic"]["code"] == "UNMATERIALIZED_SPEECH_DURATION"
    assert report["diagnostic"]["line"] == line_of(NARRATING, READS_LENGTH) and not report["jobs"]
    return script, out, store, manifest


def test_a_length_read_at_module_level_writes_the_manifest_and_stops_unbound(tmp_path):
    first_build(tmp_path)


@needs_daemon
def test_two_builds_of_a_script_that_reads_a_length_at_module_level(tmp_path, runtime):  # noqa: F811
    script, out, store, _ = first_build(tmp_path)
    lock(script, entry=standin(store))  # the materializer's work, stood in for
    p = launch([str(script), "--out", str(out)], tmp_path, PALLADION_BLOB_ROOT=str(store.root),
               PALLADION_RUNTIME_DIR=str(runtime))
    assert p.returncode == runner.EXIT_OK, p.stderr
    assert p.stdout == f"duration {ENTRY['media']['duration_flicks'] / 705_600_000}\n"
    assert [r["id"] for r in load_manifest(out / "requests.json")["requests"]] == ["narr/seams"]
    assert (out / "intro.pldn").exists()


def test_a_script_that_ends_normally_changes_no_file(tmp_path):
    project(tmp_path)
    script = script_at(tmp_path / "scene.py", "import palladion\nfrom palladion.timeline import Scene\n\n"
                                              "scene = Scene(fps=30)\n")
    script_at(tmp_path / "scene.out" / "requests.json", '{"left": "by an earlier run"}')
    before = tree(tmp_path)
    p = launch([str(script)], tmp_path)
    assert (p.returncode, p.stdout, p.stderr) == (0, "", "")
    assert tree(tmp_path) == before


PLAIN_BUG = f"""\
import palladion
{{removal}}
from palladion.timeline import Scene

scene = Scene(fps=30)
scene.narrate("narr/seams", {TEXT!r}, key="narration", **{SPEC!r})
raise ValueError("a plain bug")
"""


def test_a_plain_exception_at_module_level_is_pythons_own(tmp_path):
    """Its traceback and status are the ones the same script gets with the hook taken out, and
    an earlier run's manifest stays where it is."""
    project(tmp_path)
    script = tmp_path / "scene.py"
    left = script_at(tmp_path / "scene.out" / "requests.json", '{"left": "by an earlier run"}')
    runs = {}
    for removal in ("import sys", "import sys; sys.excepthook = sys.__excepthook__"):
        script_at(script, PLAIN_BUG.replace("{removal}", removal))
        before = tree(tmp_path)
        runs[removal] = launch([str(script)], tmp_path, PALLADION_BLOB_ROOT=str(tmp_path / "blobs"))
        assert tree(tmp_path) == {**before, "scene.py": before["scene.py"]}
    hooked, bare = runs.values()
    assert hooked.returncode == bare.returncode == 1
    assert hooked.stderr == bare.stderr
    assert hooked.stderr.startswith("Traceback") and hooked.stderr.endswith("ValueError: a plain bug\n")
    assert left.read_text() == '{"left": "by an earlier run"}'


DIAGNOSTIC = """\
import sys
sys.excepthook = lambda kind, error, tb: print("previous hook:", kind.__name__, file=sys.stderr)
import palladion
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene
{scene}
raise DiagnosticError("UNMATERIALIZED_SPEECH_DURATION", "raised by hand.", "scene.py", 7)
"""


def test_a_diagnostic_outside_a_scene_script_goes_to_the_earlier_hook(tmp_path):
    """`python3 -c` (no script for `__main__`) and a script that made no scene: the hook stands
    aside. The same script with a scene is the hook's."""
    project(tmp_path)
    before = tree(tmp_path)
    for args in (["-c", DIAGNOSTIC.format(scene="scene = Scene(fps=30)")],
                 [str(script_at(tmp_path / "noscene.py", DIAGNOSTIC.format(scene="")))]):
        p = launch(args, tmp_path)
        assert (p.returncode, p.stderr) == (1, "previous hook: DiagnosticError\n"), p.stderr
    assert set(tree(tmp_path)) == {*before, "noscene.py"}

    script = script_at(tmp_path / "scene.py", DIAGNOSTIC.format(scene="scene = Scene(fps=30)"))
    p = launch([str(script)], tmp_path)
    assert p.returncode == runner.EXIT_UNBOUND and "previous hook" not in p.stderr, p.stderr
    assert "palladion: scene.py:7: UNMATERIALIZED_SPEECH_DURATION" in p.stderr
    assert json.loads((tmp_path / "scene.out" / "report.json").read_text())["status"] == runner.EXIT_UNBOUND
