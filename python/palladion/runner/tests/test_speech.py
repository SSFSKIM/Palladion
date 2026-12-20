"""The project rule (C6-D6) and the two builds of C1 FD3 as C6 drives them, through the runner.

A scene that has a request or a lock directory belongs to the project its script's nearest
`palladion.json` names, through `palladion_materializer.formats.find_project`; its lock
directory's `lock.json` is a copy checked against it. Such a run writes `requests.json`
first; a scene with neither writes none and removes an earlier one. The speech entry is C6's
s4-narration fixture, reused under these tests' ids; its audio is the gate's, so the store
holds a silent stand-in of the same length, to which the entry is rebound (the build checks
the blob's digest, so the stand-in is stored under its own).

The tests that only decide what happens before the build stand a recorder in for the build
job; the two builds themselves run through a real daemon.
"""

from __future__ import annotations

import json
import shutil
import subprocess
from pathlib import Path

import pytest

from palladion import runner
from palladion.animation import FadeIn
from palladion.geometry import Square
from palladion.timeline import Parallel, Scene
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import check_speech_drift, load_manifest, speech_requests
from palladion_materializer.formats.speech import wav_header

from .test_runner import _palladion, needs_daemon, runtime  # noqa: F401 (fixture)

FIXTURE = Path(__file__).resolve().parents[3] / "palladion_materializer" / "fixtures" / "s4-narration"
ENTRY = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())
SPEC = {k: v for k, v in ENTRY["request"]["spec"].items() if k != "text"}
TEXT = ENTRY["request"]["spec"]["text"]


def standin(store: BlobStore, entry: dict = ENTRY) -> dict:
    """`entry` rebound to a silent WAV of its length, put in `store`: the materializer's
    delivery, stood in for (the fixture's audio is a gate blob, not git's)."""
    media = entry["media"]
    data = 2 * media["channels"] * media["samples"]
    blob = store.put_bytes(wav_header(data, media["sample_rate"], media["channels"]) + bytes(data))
    out = json.loads(json.dumps(entry))
    out["blob"] = out["approval"]["blob"] = blob
    return out


def project(root: Path, pid: str = "k9-test") -> None:
    """`root` as a repository root holding a project file (the walk stops at `.git`)."""
    (root / ".git").mkdir(exist_ok=True)
    (root / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": pid}))


def lock(script: Path, *, pid: str = "k9-test", scene: str | None = None, entry: dict | None = None) -> Path:
    d = script.with_name(script.stem + ".lock")
    d.mkdir()
    (d / "lock.json").write_text(json.dumps({"format": "palladion.lock/1", "project": pid,
                                             "scene": scene or script.stem}))
    if entry is not None:
        (d / "assets" / "narr").mkdir(parents=True)
        (d / "assets" / "narr" / "seams.json").write_text(json.dumps(entry))
    return d


def narrating(script: Path, store: BlobStore):
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = script.with_name(script.stem + ".lock"), store
    n = s.narrate("narr/seams", TEXT, key="narration", **SPEC)
    sq = Square(side_length=1.0, key="sq")
    s.timeline = Parallel(n, *([FadeIn(sq).at(n.cue("signature"))] if n.bound else []))
    return s, n


def silent(script: Path):
    s = Scene(fps=30)
    s.add(Square(side_length=1.0, key="sq"))
    return s


@pytest.fixture
def recorder(monkeypatch):
    """The build job, stood in for: records each package it was asked for and succeeds."""
    built: list[Path] = []
    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: built.append(package) or True)
    return built


def report(out: Path) -> dict:
    return json.loads((out / "report.json").read_text())


def test_a_scene_that_scopes_nothing_needs_no_project_and_leaves_no_manifest(tmp_path, recorder):
    (tmp_path / ".git").mkdir()  # a repository with no project file
    out = tmp_path / "out"
    out.mkdir()
    (out / "requests.json").write_text("{}")  # left by an earlier build
    script = tmp_path / "scene.py"
    assert runner.run(silent(script), ["--out", str(out)], script=script) == runner.EXIT_OK
    assert recorder and not (out / "requests.json").exists() and "requests" not in report(out)


def test_no_project_file_stops_the_run_before_anything_else(tmp_path, recorder, monkeypatch):
    (tmp_path / ".git").mkdir()
    monkeypatch.setenv("PALLADION_PROJECT", "from-the-environment")  # never read
    out = tmp_path / "out"
    out.mkdir()
    (out / "requests.json").write_text("{}")
    script = tmp_path / "scene.py"
    s, _ = narrating(script, BlobStore(tmp_path / "blobs"))
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_USAGE
    assert not recorder and not (out / "requests.json").exists()
    assert "PROJECT_NOT_FOUND" in report(out)["requests_error"]


def test_the_project_is_the_project_files_never_the_environments(tmp_path, recorder, monkeypatch):
    project(tmp_path)
    monkeypatch.setenv("PALLADION_PROJECT", "from-the-environment")
    out = tmp_path / "out"
    script = tmp_path / "scenes" / "intro.py"
    script.parent.mkdir()
    s, _ = narrating(script, BlobStore(tmp_path / "blobs"))
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_UNBOUND
    m = load_manifest(out / "requests.json")
    assert (m["project"], m["scene"]) == ("k9-test", "intro")


@pytest.mark.parametrize("pid,scene", [("other", None), ("k9-test", "other")])
def test_a_lock_directory_of_another_project_or_scene_is_refused(tmp_path, recorder, pid, scene):
    project(tmp_path)
    script = tmp_path / "scene.py"
    lock(script, pid=pid, scene=scene)
    out = tmp_path / "out"
    assert runner.run(silent(script), ["--out", str(out)], script=script) == runner.EXIT_USAGE
    assert not recorder and not (out / "requests.json").exists()
    assert "PROJECT_MISMATCH" in report(out)["requests_error"]


def test_a_malformed_project_file_is_refused_where_it_is_found(tmp_path, recorder):
    project(tmp_path)  # a good one higher up is never used in its place
    sub = tmp_path / "sub"
    sub.mkdir()
    (sub / "palladion.json").write_text(json.dumps({"format": "palladion.project/1"}))
    script = sub / "scene.py"
    s, _ = narrating(script, BlobStore(tmp_path / "blobs"))
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_USAGE
    error = report(out)["requests_error"]
    assert "PROJECT_NOT_FOUND" in error and str(sub / "palladion.json") in error and not recorder


def test_a_lock_directory_with_no_request_left_writes_an_empty_manifest(tmp_path, recorder):
    project(tmp_path)
    script = tmp_path / "scene.py"
    lock(script)
    out = tmp_path / "out"
    assert runner.run(silent(script), ["--out", str(out)], script=script) == runner.EXIT_OK
    m = load_manifest(out / "requests.json")
    assert m["requests"] == [] and m["project"] == "k9-test" and recorder


@needs_daemon
def test_two_builds(tmp_path, runtime):  # noqa: F811
    project(tmp_path)
    store = BlobStore(tmp_path / "blobs")
    script = tmp_path / "scene.py"
    out = tmp_path / "out"
    argv = ["--out", str(out), "--blob-root", str(store.root)]

    # First build: no lock directory. The manifest is written, and the run stops with its own status.
    s, n = narrating(script, store)
    assert not n.bound
    assert runner.run(s, argv, script=script) == runner.EXIT_UNBOUND
    first = load_manifest(out / "requests.json")
    assert [r["id"] for r in first["requests"]] == ["narr/seams"]
    assert (first["project"], first["scene"]) == ("k9-test", "scene")
    r = report(out)
    assert r["unbound"] == ["narr/seams"] and not r["jobs"] and not (out / "scene.pldn").exists()
    assert r["requests"]["complete"] is True, "run writes the whole set of the scene it was handed"

    # The materializer's work, stood in for: the entry locked under this id, its audio stored.
    entry = standin(store)
    lock(script, entry=entry)

    # Second build: bound, placed on a cue-grade word; the speech set did not drift; the
    # package names the audio.
    s, n = narrating(script, store)
    assert n.bound and n.duration_flicks == ENTRY["media"]["duration_flicks"]
    assert runner.run(s, argv, script=script) == runner.EXIT_OK
    second = load_manifest(out / "requests.json")
    check_speech_drift(speech_requests(first), second)  # raises SPEECH_REQUEST_DRIFT on a change
    listed = json.loads(subprocess.run([str(_palladion), "blobs", str(out / "scene.pldn"), "--blob-root",
                                        str(store.root)], capture_output=True, text=True, check=True).stdout)
    assert listed["blobs"] == [{"id": entry["blob"], "size": ENTRY["size"], "role": "narration", "present": True,
                                "stored": ENTRY["size"]}]

    # The lock directory gone again: the run stops as the first time did.
    shutil.rmtree(script.with_name("scene.lock"))
    s, _ = narrating(script, store)
    assert runner.run(s, argv, script=script) == runner.EXIT_UNBOUND


# ------------------------------------------------- what every build pins (without a daemon)

def two_narrations(script: Path, store: BlobStore, *, extra: bool = True, cue_always: bool = False, tex: bool = False):
    """`narrating`'s scene, with a second speech request (never materialized) when `extra`, the
    square cued on the narration whatever its binding when `cue_always`, and an external-TeX
    equation with a malformed preamble (refused at the hand-over) when `tex`."""
    from palladion.tex import MathTex

    s = Scene(fps=30)
    s.lock_dir, s.blob_store = script.with_name(script.stem + ".lock"), store
    n = s.narrate("narr/seams", TEXT, key="narration", **SPEC)
    items = [n]
    if extra:
        items.append(s.narrate("narr/extra", "One more line.", key="extra", **SPEC))
    sq = Square(side_length=1.0, key="sq")
    if n.bound or cue_always:
        items.append(FadeIn(sq).at(n.cue("signature")))
    if tex:
        s.add(MathTex("x", engine="tex", tex_template=r"\begin{document}", key="eq"))
    s.timeline = Parallel(*items)
    return s, n


def ids(out: Path) -> list[str]:
    return [r["id"] for r in load_manifest(out / "requests.json")["requests"]]


def test_a_build_that_stops_unbound_leaves_the_current_manifest(tmp_path, recorder):
    project(tmp_path)
    store = BlobStore(tmp_path / "blobs")
    script = tmp_path / "scene.py"
    lock(script, entry=standin(store))
    out = tmp_path / "out"
    out.mkdir()
    (out / "requests.json").write_text('{"left": "by an earlier run"}')
    s, n = two_narrations(script, store)
    assert n.bound
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_UNBOUND
    assert ids(out) == ["narr/seams", "narr/extra"] and report(out)["unbound"] == ["narr/extra"] and not recorder


def test_a_second_build_whose_script_dropped_a_request_lists_what_is_left_and_passes(tmp_path, recorder):
    project(tmp_path)
    store = BlobStore(tmp_path / "blobs")
    script = tmp_path / "scene.py"
    lock(script, entry=standin(store))
    out = tmp_path / "out"
    s, _ = two_narrations(script, store)
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_UNBOUND
    first = load_manifest(out / "requests.json")
    s, _ = two_narrations(script, store, extra=False)
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_OK
    assert ids(out) == ["narr/seams"] and recorder
    # The drift is the materializer driver's to refuse (orchestrate.py), from these two files.
    with pytest.raises(Exception, match="SPEECH_REQUEST_DRIFT"):
        check_speech_drift(speech_requests(first), load_manifest(out / "requests.json"))


def test_a_build_that_fails_later_still_leaves_the_current_manifest(tmp_path, recorder):
    project(tmp_path)
    store = BlobStore(tmp_path / "blobs")
    script = tmp_path / "scene.py"
    lock(script, entry=standin(store))
    out = tmp_path / "out"
    s, _ = two_narrations(script, store, extra=False, tex=True)
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_ERROR
    assert ids(out) == ["narr/seams"] and not recorder
    assert report(out)["diagnostic"]["code"] == "TYPESET_INVALID"


def test_a_lock_directory_other_than_the_scripts_own_is_refused(tmp_path, recorder):
    project(tmp_path)
    store = BlobStore(tmp_path / "blobs")
    script = tmp_path / "scene.py"
    # A valid lock directory of this project and scene name, elsewhere: its entry binds.
    (tmp_path / "elsewhere").mkdir()
    foreign = lock(tmp_path / "elsewhere" / "scene.py", entry=standin(store))
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = foreign, store
    n = s.narrate("narr/seams", TEXT, key="narration", **SPEC)
    assert n.bound
    s.timeline = Parallel(n)
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_USAGE
    error = report(out)["requests_error"]
    assert "PROJECT_MISMATCH" in error and str(foreign) in error, error
    own = script.with_name(script.stem + ".lock")
    assert f"Set scene.lock_dir to {own}" in error, "the message names the directory to set"
    assert not recorder and not (out / "requests.json").exists()


def test_a_blob_root_that_would_rebind_speech_is_refused_and_changes_nothing(tmp_path, recorder):
    project(tmp_path)
    scenes_store, selected = BlobStore(tmp_path / "scene-blobs"), BlobStore(tmp_path / "selected")
    script = tmp_path / "scene.py"
    lock(script, entry=standin(selected))
    out = tmp_path / "out"

    # The audio only in --blob-root's store, after the script saw the narration unbound.
    s, n = two_narrations(script, scenes_store, extra=False, cue_always=True)
    status = n.status
    assert not n.bound and status.status == "LOCK_BLOB_MISSING"
    assert runner.run(s, ["--out", str(out), "--blob-root", str(selected.root)], script=script) == runner.EXIT_USAGE
    r = report(out)
    assert r["blob_root_error"]["ids"] == ["narr/seams"] and "scene.blob_store" in r["blob_root_error"]["message"]
    assert not n.bound and n.status is status, "the refused run changed the narration"
    assert not recorder and ids(out) == ["narr/seams"]

    # The same store selected before construction builds.
    s, n = two_narrations(script, selected, extra=False, cue_always=True)
    assert n.bound
    assert runner.run(s, ["--out", str(out), "--blob-root", str(selected.root)], script=script) == runner.EXIT_OK
    assert len(recorder) == 1


def test_a_blob_root_that_changes_no_binding_builds(tmp_path, recorder):
    project(tmp_path)
    scenes_store, selected = BlobStore(tmp_path / "scene-blobs"), BlobStore(tmp_path / "selected")
    script = tmp_path / "scene.py"
    lock(script, entry=standin(scenes_store))
    standin(selected)  # the same audio in both stores
    s, n = two_narrations(script, scenes_store, extra=False)
    assert n.bound
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out), "--blob-root", str(selected.root)], script=script) == runner.EXIT_OK
    assert recorder and "blob_root_error" not in report(out)


def test_what_a_scene_classs_construct_declares_reaches_the_manifest(tmp_path, recorder):
    """Manim's body of a scene (`construct`) runs before the run reads the scene's requests:
    a narration and an image it declares are in the manifest, and the unbound narration
    stops the run as one declared at module level does."""
    project(tmp_path)
    script = tmp_path / "scene.py"
    store = BlobStore(tmp_path / "blobs")

    class Narrated(Scene):
        def construct(self):
            self.lock_dir, self.blob_store = script.with_name(script.stem + ".lock"), store
            self.narrate("narr/seams", TEXT, key="narration", **SPEC)
            self.image("gen/still", "a still", model="openai/gpt-image-2.6-flare")
            self.play(FadeIn(Square(side_length=1.0, key="sq")))

    out = tmp_path / "out"
    assert runner.run(Narrated(fps=30), ["--out", str(out)], script=script) == runner.EXIT_UNBOUND
    m = load_manifest(out / "requests.json")
    assert sorted(r["id"] for r in m["requests"]) == ["gen/still", "narr/seams"]
    assert report(out)["unbound"] == ["narr/seams"] and not recorder


def test_a_first_runs_speech_length_read_leaves_its_request_and_no_earlier_manifest(tmp_path, recorder):
    """A body that reads its narration's length (`self.wait(n.duration)`) before the speech is
    materialized stops there, with the unbound status; the manifest of what it declared is
    written first (`complete` false), so materializing it and running again binds the length,
    and an earlier run's manifest is never what is left."""
    project(tmp_path)
    script = tmp_path / "scene.py"
    store = BlobStore(tmp_path / "blobs")
    out = tmp_path / "out"
    out.mkdir()
    (out / "requests.json").write_text('{"stale": true}')  # an earlier run's

    class Paced(Scene):
        def construct(self):
            self.lock_dir, self.blob_store = script.with_name(script.stem + ".lock"), store
            n = self.narrate("narr/seams", TEXT, key="narration", **SPEC)
            self.wait(n.duration)

    assert runner.run(Paced(fps=30), ["--out", str(out)], script=script) == runner.EXIT_UNBOUND
    m = load_manifest(out / "requests.json")
    assert [r["id"] for r in m["requests"]] == ["narr/seams"]
    r = report(out)
    assert r["requests"]["ids"] == ["narr/seams"] and r["requests"]["complete"] is False
    assert r["diagnostic"]["code"] == "UNMATERIALIZED_SPEECH_DURATION" and not recorder


def test_a_second_run_of_a_scene_whose_body_raised_is_refused_before_its_requests_are_published(tmp_path, recorder):
    """A scene instance whose body raised holds only what it did before the raise: a second
    run of it is refused (CONSTRUCT_INCOMPLETE) before its requests are written as complete,
    and the manifest it leaves says it is not (`complete` false)."""
    project(tmp_path)
    script = tmp_path / "scene.py"
    store = BlobStore(tmp_path / "blobs")
    out = tmp_path / "out"

    class Paced(Scene):
        def construct(self):
            self.lock_dir, self.blob_store = script.with_name(script.stem + ".lock"), store
            n = self.narrate("narr/seams", TEXT, key="narration", **SPEC)
            self.wait(n.duration)

    s = Paced(fps=30)
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_UNBOUND
    assert runner.run(s, ["--out", str(out)], script=script) == runner.EXIT_ERROR
    r = report(out)
    assert r["diagnostic"]["code"] == "CONSTRUCT_INCOMPLETE" and r["requests"]["complete"] is False, r
    assert load_manifest(out / "requests.json")["requests"] and not recorder
