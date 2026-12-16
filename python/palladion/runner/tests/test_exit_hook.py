"""The exit hook `import palladion` installs: a scene script that raises a diagnostic at module
level, before `palladion.run`, still writes `requests.json` first and ends as the run ends a build
with that diagnostic; nothing else it sees changes.

Each case runs a small script in its own process, since the hook acts at the process's exit.
"""

from __future__ import annotations

import gc
import json
import os
import subprocess
import sys
import weakref
from pathlib import Path

import pytest

from palladion import runner
from palladion.core import scene as core_scene
from palladion.timeline import scene as timeline_scene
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
    assert report["requests"]["complete"] is False, "the hook writes the union of the scenes made so far"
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


WAITED_FOR = """\
import atexit, sys, threading, time
from pathlib import Path

marker = Path(__file__).with_name("marker")
threading.Thread(target=lambda: (time.sleep(0.3), marker.write_text("written"))).start()
atexit.register(lambda: print("at exit, the marker is", "there" if marker.exists() else "missing"))
"""


def test_the_hook_ends_the_process_as_python_ends_it(tmp_path):
    """The script's non-daemon threads finish before its exit handlers run, as at any exit."""
    project(tmp_path)
    script = script_at(tmp_path / "scene.py", NARRATING.replace("import palladion\n", WAITED_FOR + "import palladion\n"))
    p = launch([str(script), "--out", str(tmp_path / "out")], tmp_path, PALLADION_BLOB_ROOT=str(tmp_path / "blobs"))
    assert p.returncode == runner.EXIT_UNBOUND, p.stderr
    assert (tmp_path / "marker").read_text() == "written"
    assert p.stdout == "at exit, the marker is there\n"


CORE_ONLY = """\
import palladion
from palladion.core import Scene
from palladion.ir.diagnostics import DiagnosticError

scene = Scene()
raise DiagnosticError("UNFINISHED_LAYOUT_READ", "raised by hand.", "scene.py", 6)
"""


def test_a_diagnostic_in_a_core_scene_script_ends_as_run_ends_it(tmp_path):
    """No timeline scene: the error status and the clean line, and the manifest `run` writes
    for a scene with a lock directory and no speech."""
    project(tmp_path)
    script = script_at(tmp_path / "scene.py", CORE_ONLY)
    lock(script)
    out = tmp_path / "out"
    p = launch([str(script), "--out", str(out)], tmp_path)
    assert p.returncode == runner.EXIT_ERROR, p.stderr
    assert p.stderr.startswith("palladion: scene.py:6: UNFINISHED_LAYOUT_READ: raised by hand.")
    assert "Traceback" not in p.stderr
    assert load_manifest(out / "requests.json")["requests"] == []
    report = json.loads((out / "report.json").read_text())
    assert (report["status"], report["diagnostic"]["code"]) == (runner.EXIT_ERROR, "UNFINISHED_LAYOUT_READ")


def test_a_blob_root_that_would_bind_the_speech_is_refused_as_run_refuses_it(tmp_path):
    """The length was read unbound because the audio is only in `--blob-root`'s store: the
    usage status and how to select the store, not a request to materialize it again."""
    project(tmp_path)
    selected = BlobStore(tmp_path / "selected")
    script = script_at(tmp_path / "scenes" / "intro.py", NARRATING)
    lock(script, entry=standin(selected))
    out = tmp_path / "out"
    p = launch([str(script), "--out", str(out), "--blob-root", str(selected.root)], tmp_path,
               PALLADION_BLOB_ROOT=str(tmp_path / "scene-blobs"))
    assert p.returncode == runner.EXIT_USAGE, p.stderr
    assert "scene.blob_store" in p.stderr
    report = json.loads((out / "report.json").read_text())
    assert report["status"] == runner.EXIT_USAGE and report["blob_root_error"]["ids"] == ["narr/seams"]


@pytest.mark.parametrize("module", [timeline_scene, core_scene], ids=["timeline", "core"])
def test_the_registry_the_hook_reads_holds_the_live_scenes(module):
    """What the hook rests on: a scene is weak-referenceable and registered once made; one
    dropped leaves the registry, and one whose construction raised was never in it."""
    gc.collect()  # earlier tests' scenes held only by cycles leave first
    # Held, not counted: a scene another test left in a cycle could otherwise be collected by
    # this test's own `gc.collect()` and shorten the registry between the two counts.
    before_scenes = module.scenes()
    before = len(before_scenes)
    s = module.Scene(fps=30)
    dropped = weakref.ref(s)
    assert module.scenes()[-1] is s and len(module.scenes()) == before + 1
    del s
    gc.collect()
    assert dropped() is None and module.scenes() == before_scenes
    with pytest.raises(ValueError) as raised:
        module.Scene(fps=0)
    # Checked while the traceback still holds the half-made scene, as when the hook runs.
    assert raised.value.__traceback__ is not None and len(module.scenes()) == before


def test_pythoninspect_set_by_the_script_without_a_prompt_changes_nothing(tmp_path):
    """No terminal on stdin: Python opens no prompt, so the hook still ends the run."""
    project(tmp_path)
    script = script_at(tmp_path / "scene.py",
                       NARRATING.replace("import palladion\n", "import os\nos.environ['PYTHONINSPECT'] = '1'\nimport palladion\n"))
    p = subprocess.run([sys.executable, str(script), "--out", str(tmp_path / "out")], cwd=tmp_path,
                       capture_output=True, text=True, stdin=subprocess.DEVNULL,
                       env={**os.environ, "PALLADION_BLOB_ROOT": str(tmp_path / "blobs")})
    assert p.returncode == runner.EXIT_UNBOUND, p.stderr
    assert (tmp_path / "out" / "requests.json").exists()


MEASURES = """\
import palladion
from palladion.client import DaemonError
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import set_measure_provider
from palladion.tex import MathTex
from palladion.timeline import Scene


class Failing:
    def ink_box(self, request):
        raise {raised}


set_measure_provider(Failing())
scene = Scene(fps=30)
n = scene.narrate("narr/seams", {text!r}, key="narration", **{spec!r})
eq = MathTex("x^2", key="eq")
width = eq.width  # measured at module level
palladion.run(scene)
"""


def test_a_measurement_refused_at_module_level_ends_as_at_the_hand_over(tmp_path):
    """The manifest first, then the run's classification of the refusal: the daemon's status
    for a daemon that could not be reached, the error status for a diagnostic at the node."""
    project(tmp_path)
    cases = {'DaemonError("no daemon at the socket")': (runner.EXIT_DAEMON, "daemon_error"),
             'DiagnosticError("TYPESET_INVALID", "refused.", "x.py", 1)': (runner.EXIT_ERROR, "diagnostic")}
    for raised, (status, key) in cases.items():
        text = MEASURES.format(raised=raised, text=TEXT, spec=SPEC)
        script = script_at(tmp_path / "scene.py", text)
        out = tmp_path / "out"
        p = launch([str(script), "--out", str(out)], tmp_path, PALLADION_BLOB_ROOT=str(tmp_path / "blobs"))
        assert p.returncode == status, p.stderr
        assert "Traceback" not in p.stderr and "could not be measured" in p.stderr, p.stderr
        assert [r["id"] for r in load_manifest(out / "requests.json")["requests"]] == ["narr/seams"]
        report = json.loads((out / "report.json").read_text())
        assert report["status"] == status and key in report, report
        if key == "diagnostic":
            line = line_of(text, "eq = MathTex(\"x^2\", key=\"eq\")")
            assert (report["diagnostic"]["file"], report["diagnostic"]["line"]) == (str(script), line), report
