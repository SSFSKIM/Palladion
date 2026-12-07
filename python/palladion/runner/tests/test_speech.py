"""The two builds of C1 FD3 as C6 drives them, through the runner and a real daemon: with no
lock directory the run writes the request manifest and stops with its own status; with the
lock directory and the audio in the store it builds, names the audio blob in the package, and
C6's drift check passes between the two manifests. The lock entry is C6's s4-narration fixture,
reused under this test's id; the store holds a stand-in file of the entry's size (a build
checks existence and size, C6's rule)."""

from __future__ import annotations

import json
import shutil
import subprocess
from pathlib import Path

import pytest

from palladion import runner
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import check_speech_drift, load_manifest, speech_requests

from .test_runner import _palladion, needs_daemon, runtime  # noqa: F401 (fixture)

FIXTURE = Path(__file__).resolve().parents[3] / "palladion_materializer" / "fixtures" / "s4-narration"
ENTRY = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())


def scene(lock_dir: Path, store: BlobStore):
    import palladion as P

    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = lock_dir, store
    n = s.narrate("narr/seams", ENTRY["request"]["spec"]["text"], key="narration",
                  **{k: v for k, v in ENTRY["request"]["spec"].items() if k != "text"})
    s.timeline = P.Sequential(n) if n.bound else P.Wait(1.0)
    return s, n


@needs_daemon
def test_two_builds(tmp_path, runtime):  # noqa: F811
    store = BlobStore(tmp_path / "blobs")
    lock_dir = tmp_path / "scene.lock"
    out = tmp_path / "out"
    argv = ["--out", str(out), "--blob-root", str(store.root)]

    # First build: the lock directory holds only its header (the project's id, until C6's
    # find_project reads palladion.json; then this build runs with no lock directory at all).
    # The manifest is written, the run stops with status 4.
    lock_dir.mkdir()
    (lock_dir / "lock.json").write_text(json.dumps({"format": "palladion.lock/1", "project": "k9-test",
                                                    "scene": "scene"}))
    s, n = scene(lock_dir, store)
    assert not n.bound
    assert runner.run(s, argv, script=tmp_path / "scene.py") == runner.EXIT_UNBOUND
    first = load_manifest(out / "requests.json")
    assert [r["id"] for r in first["requests"]] == ["narr/seams"] and first["scene"] == "scene"
    report = json.loads((out / "report.json").read_text())
    assert report["unbound"] == ["narr/seams"] and not any(j["job"] == "build" for j in report["jobs"])
    assert not (out / "scene.pldn").exists()

    # The materializer's work, stood in for: the entry locked under this id, the audio stored.
    (lock_dir / "assets" / "narr").mkdir(parents=True)
    shutil.copy(FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json", lock_dir / "assets" / "narr" / "seams.json")
    digest = ENTRY["blob"].removeprefix("sha256:")
    stored = store.root / "sha256" / digest[:2] / digest
    stored.parent.mkdir(parents=True)
    with open(stored, "wb") as f:
        f.truncate(ENTRY["size"])

    # Second build: bound; the drift check passes; the package names the audio.
    s, n = scene(lock_dir, store)
    assert n.bound and n.duration_flicks == ENTRY["media"]["duration_flicks"]
    assert runner.run(s, argv, script=tmp_path / "scene.py") == runner.EXIT_OK
    second = load_manifest(out / "requests.json")
    assert second["project"] == "k9-test"
    check_speech_drift(speech_requests(first), second)  # raises SPEECH_REQUEST_DRIFT on a change
    listed = json.loads(subprocess.run([str(_palladion), "blobs", str(out / "scene.pldn"), "--blob-root",
                                        str(store.root)], capture_output=True, text=True, check=True).stdout)
    assert listed["blobs"] == [{"id": ENTRY["blob"], "size": ENTRY["size"], "role": "narration", "present": True,
                                "stored": ENTRY["size"]}]



def test_project_is_never_guessed(tmp_path, monkeypatch):
    store = BlobStore(tmp_path / "blobs")
    monkeypatch.setenv("PALLADION_PROJECT", "from-the-environment")  # never read
    s, _ = scene(tmp_path / "scene.lock", store)
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_USAGE
    assert not (out / "requests.json").exists(), "a scene with a request never gets a placeholder project"


@needs_daemon
def test_no_manifest_without_requests_and_a_stale_one_is_removed(tmp_path, runtime):  # noqa: F811
    import palladion as P

    out = tmp_path / "out"
    out.mkdir()
    (out / "requests.json").write_text("{}")  # left by an earlier build
    s = P.Scene(fps=30)
    s.lock_dir = tmp_path / "no.lock"
    s.timeline = P.Wait(0.5)
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_OK
    assert not (out / "requests.json").exists()


@needs_daemon
def test_a_lock_with_no_requests_left_writes_an_empty_manifest(tmp_path, runtime):  # noqa: F811
    import palladion as P

    lock = tmp_path / "scene.lock"
    lock.mkdir()
    (lock / "lock.json").write_text(json.dumps({"format": "palladion.lock/1", "project": "k9-test", "scene": "scene"}))
    s = P.Scene(fps=30)
    s.lock_dir = lock
    s.timeline = P.Wait(0.5)
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_OK
    m = load_manifest(out / "requests.json")
    assert m["requests"] == [] and m["project"] == "k9-test"
