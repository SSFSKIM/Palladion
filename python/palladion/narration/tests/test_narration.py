"""Narration against a lock directory (C3 AD12; C1 FD3), on C6's speech fixture."""

from __future__ import annotations

import json
import os
import shutil
import warnings
from pathlib import Path

import pytest

from palladion.ir.diagnostics import DiagnosticError
from palladion.narration import UnboundSpeech
from palladion.narration.narration import RepeatedPhraseWarning
from palladion.timeline import Parallel, Scene
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import request_hash, validate_manifest

FIXTURE = Path(__file__).resolve().parents[3] / "palladion_materializer" / "fixtures" / "s4-narration"
REQUEST = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
ENTRY = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())
SPEC = {k: v for k, v in REQUEST["spec"].items() if k != "text"}


def fake_store(root: Path, entry: dict = ENTRY) -> BlobStore:
    """A blob store holding a file of the entry's blob's size at its id: what the SDK's
    binding check reads (the audio's bytes are the gate's, not git's)."""
    store = BlobStore(root)
    path = store.path(entry["blob"])
    path.parent.mkdir(parents=True)
    with open(path, "wb") as f:
        f.truncate(entry["size"])
    return store


@pytest.fixture
def store(tmp_path: Path) -> BlobStore:
    return fake_store(tmp_path / "blobs")


def scene(store: BlobStore, lock: Path = FIXTURE / "riemann.lock") -> Scene:
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = lock, store
    return s


def t0(word: str, occurrence: int = 1) -> int:
    return [w["t0"] for w in ENTRY["speech"]["words"] if w["w"].strip(",.:").lower() == word][occurrence - 1]


def test_a_bound_narration_has_its_length_and_cues_at_its_words(store) -> None:
    s = scene(store)
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    assert n.bound and s.unbound == []
    assert n.duration_flicks == ENTRY["media"]["duration_flicks"]
    assert n.cue("curve").offset == t0("curve")
    assert n.cue("Curve", occurrence=2).offset == t0("curve", 2)
    assert n.cue("thin vertical strips").offset == t0("thin")
    count = sum(w["w"].strip(",.:").lower() == "curve" for w in ENTRY["speech"]["words"])
    with pytest.raises(ValueError, match=f"occurs {count} time"):
        n.cue("curve", occurrence=count + 1)


def test_a_phrase_said_twice_warns_where_the_cue_does_not_say_which(store) -> None:
    n = scene(store).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    with pytest.warns(RepeatedPhraseWarning, match=r"'curve' \d times .*takes the first.*cue\('curve', 2\)") as said:
        assert n.cue("curve").offset == t0("curve")
    assert said[0].filename == __file__ and f"{t0('curve', 2) / 705_600_000:.1f} s" in str(said[0].message)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        n.cue("curve", 1), n.cue("curve", 2), n.cue("thin vertical strips")


def test_the_request_is_the_manifests_and_hashes_as_the_lock_entry(store) -> None:
    s = scene(store)
    assert s.narrate(REQUEST["id"], REQUEST["spec"]["text"], key="intro", **SPEC).bound  # key stays out
    (req,) = s.speech_requests
    assert request_hash(req) == ENTRY["request_hash"]
    validate_manifest({"format": "palladion.requests/1", "project": "p", "scene": "s", "requests": [req]})


def test_an_unbound_narration_stops_the_wire(tmp_path: Path, store) -> None:
    s = scene(store, tmp_path / "absent.lock")
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    s.timeline = Parallel(n)
    assert not n.bound and s.unbound == [REQUEST["id"]]
    with pytest.raises(UnboundSpeech) as e:
        s.to_wire()
    assert e.value.ids == (REQUEST["id"],)
    # Changing the text is another request: the entry no longer binds it.
    s2 = scene(store)
    assert not s2.narrate(REQUEST["id"], REQUEST["spec"]["text"] + " More.", **SPEC).bound


def test_an_entry_whose_blob_is_not_honoured_does_not_bind(tmp_path: Path, store) -> None:
    n = scene(BlobStore(tmp_path / "empty")).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    assert not n.bound and n.status.status == "LOCK_BLOB_MISSING"
    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    entry = json.loads((lock / "assets" / "narr" / "seg1.json").read_text())
    entry["approval"]["blob"] = "sha256:" + "0" * 64
    (lock / "assets" / "narr" / "seg1.json").write_text(json.dumps(entry))
    n = scene(store, lock).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    assert not n.bound and n.status.status == "LOCK_BLOB_MISMATCH"
    with pytest.raises(UnboundSpeech, match="LOCK_BLOB_MISMATCH"):
        n.scene.to_wire()


def test_a_narration_of_another_scene_is_refused(store) -> None:
    n = scene(store).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    other = scene(store)
    other.timeline = Parallel(n)
    with pytest.raises(ValueError, match="another scene"):
        other.to_wire()


def test_caption_grade_timestamps_are_not_cues(tmp_path: Path, store) -> None:
    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    entry = json.loads((lock / "assets" / "narr" / "seg1.json").read_text())
    entry["speech"]["timestamps"]["trust"] = "caption"
    (lock / "assets" / "narr" / "seg1.json").write_text(json.dumps(entry))
    n = scene(store, lock).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    assert n.bound
    with pytest.raises(DiagnosticError) as e:
        n.cue("curve")
    assert e.value.code == "UNTRUSTED_WORD_TIMESTAMPS" and "caption-grade" in str(e.value)


def test_a_narration_is_placed_like_any_leaf(store) -> None:
    from palladion.timeline import Sequential, Wait

    s = scene(store)
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    w = Wait(1)
    assert n.at(w.end) is n and n.at(2.0) is n
    s.timeline = Sequential(Wait(1.5), n)
    s.to_wire()


def test_a_cue_needs_its_narration_in_the_timeline(store) -> None:
    from palladion.timeline import Sequential, Wait

    s = scene(store)
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    s.timeline = Sequential(Wait(1).at(n.cue("strips")))
    with pytest.raises(ValueError, match="not in this scene's timeline"):
        s.to_wire()


def test_a_copied_tree_cues_its_own_narrations_copy(store) -> None:
    from palladion.timeline import Sequential, Wait

    s = scene(store)
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    tree = Parallel(n, Wait(1).at(n.cue("curve")))
    twin = tree.copy()
    assert twin.items[1]._at.narration is twin.items[0] and twin.items[1]._at.offset == t0("curve")
    s.timeline = Sequential(tree, twin)
    s.to_wire()


def test_a_copied_cue_to_a_narration_outside_the_copy_stays_on_it(store) -> None:
    from palladion.timeline import Sequential, Wait

    s = scene(store)
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    cued = Sequential(Wait(1).at(n.cue("curve")))
    twin = cued.copy()
    assert twin.items[0]._at.narration is n
    s.timeline = Parallel(n, cued, twin)
    s.to_wire()
def test_a_malformed_lock_entry_is_kept_as_a_request_and_refused_at_the_hand_over(tmp_path: Path, store) -> None:
    # The script runs on (its requests reach the manifest); the build ends with the error.
    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    (lock / "assets" / "narr" / "seg1.json").write_text("{ not json")
    s = scene(store, lock)
    s._dir = tmp_path  # the script's directory, beside its lock
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)  # no traceback at the script's line
    assert not n.bound and n.status.status == "malformed" and s.unbound == [REQUEST["id"]]
    assert [r["id"] for r in s.speech_requests] == [REQUEST["id"]]
    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_SPEECH_DURATION|malformed") as d:
        n.duration
    assert "malformed" in str(d.value)
    assert n.cue("curve").offset is None
    s.timeline = Parallel(n)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert e.value.code == "LOCK_INVALID"
    msg = str(e.value)
    assert REQUEST["id"] in msg and "riemann.lock/assets/narr/seg1.json" in msg and str(tmp_path) not in msg


def test_an_entry_of_another_kind_is_an_invalid_entry(tmp_path: Path, store) -> None:
    # The validator reads it as its kind (an image entry lacks its fields): LOCK_INVALID. A
    # valid entry made for another request binds nothing instead (unbound).
    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    entry = json.loads((lock / "assets" / "narr" / "seg1.json").read_text())
    entry["kind"] = "image"
    (lock / "assets" / "narr" / "seg1.json").write_text(json.dumps(entry))
    s = scene(store, lock)
    s._dir = tmp_path
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)  # no traceback at the script's line
    assert not n.bound and s.unbound == [REQUEST["id"]] and [r["id"] for r in s.speech_requests] == [REQUEST["id"]]
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert e.value.code == "LOCK_INVALID" and "riemann.lock/assets/narr/seg1.json" in str(e.value)


def test_a_malformed_entry_is_named_from_the_scenes_directory(tmp_path: Path, store) -> None:
    lock = tmp_path / "locks" / "n.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    (lock / "assets" / "narr" / "seg1.json").write_text("{ not json")
    s = scene(store, lock)
    s._dir = tmp_path  # the script's directory
    s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    with pytest.raises(DiagnosticError, match=r"locks/n\.lock/assets/narr/seg1\.json"):
        s.to_wire()


def test_an_unreadable_entry_is_not_called_malformed(tmp_path: Path, store, monkeypatch) -> None:
    from palladion_materializer.formats import LockDirectory

    def denied(self, asset_id):
        raise PermissionError("denied")

    monkeypatch.setattr(LockDirectory, "read_asset", denied)
    with pytest.raises(PermissionError):
        scene(store).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)


def test_a_malformed_entry_keeps_the_field_the_validator_names(tmp_path: Path, store) -> None:
    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    entry = json.loads((lock / "assets" / "narr" / "seg1.json").read_text())
    entry["provenance"]["delivered_at"] = "oops"
    (lock / "assets" / "narr" / "seg1.json").write_text(json.dumps(entry))
    s = scene(store, lock)
    s._dir = tmp_path
    s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    with pytest.raises(DiagnosticError, match=r"provenance\.delivered_at"):
        s.to_wire()


# -- one lock directory per scene ---------------------------------------------------------------
def test_the_lock_directory_is_fixed_once_a_narration_has_read_it(store, tmp_path) -> None:
    """Every narration of a scene reads one lock directory, the one the runner checks:
    set before the first narration it is the scene's; set to another after one, it is
    refused at its line; set to the same one again it is no change."""
    s = Scene(fps=30)
    s.lock_dir = tmp_path / "elsewhere.lock"  # before any narration: the scene's
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", store
    s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    s.lock_dir = str(FIXTURE / "riemann.lock")  # the same directory again
    s.lock_dir = FIXTURE / "riemann.lock" / ".." / "riemann.lock"
    with pytest.raises(ValueError, match="has read its lock directory"):
        s.lock_dir = tmp_path / "elsewhere.lock"
    assert Path(s.lock_dir) == FIXTURE / "riemann.lock"


def test_the_lock_directory_a_narration_read_does_not_follow_the_working_directory(store, tmp_path,
                                                                                    monkeypatch) -> None:
    """A relative lock directory is fixed where the narration read it; a link to it, or a
    spelling of it through `..`, names the same directory, and another one through `..`
    does not."""
    monkeypatch.chdir(FIXTURE)
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = "riemann.lock", store
    s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    monkeypatch.chdir(tmp_path)
    assert Path(s.lock_dir) == FIXTURE / "riemann.lock"
    (tmp_path / "link.lock").symlink_to(FIXTURE / "riemann.lock")
    s.lock_dir = tmp_path / "link.lock"  # the same directory
    with pytest.raises(ValueError, match="has read its lock directory"):
        s.lock_dir = FIXTURE / "riemann.lock" / ".." / ".." / "s4-narration" / "riemann.lock" / ".." / "other.lock"
    assert Path(s.lock_dir) == FIXTURE / "riemann.lock"


def _run_script(tmp_path: Path, how: str) -> str:
    """Builds a Scene in a helper module that a script in another directory imports, runs the
    script as `how` says, and returns what it prints: the scene's lock directory."""
    import subprocess
    import sys

    lib, app = tmp_path / "lib", tmp_path / "app"
    lib.mkdir()
    app.mkdir()
    (lib / "helper.py").write_text("from palladion import Scene\n\ndef make():\n    return Scene(fps=30)\n")
    (app / "talk.py").write_text("import sys\nsys.path.insert(0, sys.argv[1])\nimport helper\n"
                                 "s = helper.make()\nprint(s.lock_dir)\n")
    python = Path(__file__).resolve().parents[3]
    env = {**os.environ, "PYTHONPATH": os.pathsep.join([str(python), os.environ.get("PYTHONPATH", "")])}
    (app / "alias.py").symlink_to(app / "talk.py")
    cmd = {"file": [sys.executable, str(app / "talk.py"), str(lib)],
           "link": [sys.executable, str(app / "alias.py"), str(lib)],
           "module": [sys.executable, "-m", "talk", str(lib)]}[how]
    out = subprocess.run(cmd, cwd=app, env=env, capture_output=True, text=True, check=True)
    return out.stdout.strip()


def test_a_scene_made_in_a_helper_module_takes_the_running_scripts_lock_directory(tmp_path):
    """The runner and the materializer name the lock directory after the script Python was
    started on; a scene built in a module it imports reads the same one."""
    assert Path(_run_script(tmp_path, "file")).resolve() == (tmp_path / "app" / "talk.lock").resolve()


def test_a_scene_made_under_a_module_start_takes_the_constructing_files_lock_directory(tmp_path):
    """Started as a module (`python -m`, as pytest is), there is no running script to name: the
    file that built the scene names it, as before."""
    assert Path(_run_script(tmp_path, "module")).resolve() == (tmp_path / "lib" / "helper.lock").resolve()


def test_a_script_started_through_a_link_takes_its_targets_lock_directory(tmp_path):
    """The runner resolves the script it was started on before naming its lock directory; the
    scene's default does the same."""
    assert Path(_run_script(tmp_path, "link")).resolve() == (tmp_path / "app" / "talk.lock").resolve()
