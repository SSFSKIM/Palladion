"""The materializer's own project checks (C6-D6), before any reservation."""

from __future__ import annotations

import json

import pytest

from palladion_materializer.adapters.mock import MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.codes import PROJECT_MISMATCH, PROJECT_NOT_FOUND, MaterializerError
from palladion_materializer.core import Materializer
from palladion_materializer.formats import LockDirectory

from helpers import manifest, speech

pytestmark = pytest.mark.own_project


def _project(directory, project="demo"):
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": project}))
    return directory


@pytest.fixture
def m(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    mock = MockAdapter(store, tmp_path / "mock")
    with Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                      adapters=[mock]) as mat:
        yield mat


def _calls(m):
    return m.adapters[("mock", "unrecoverable/speech")].calls()


def test_a_manifest_for_another_project_is_refused_before_any_reservation(m, tmp_path):
    root = _project(tmp_path / "proj", "calculus")
    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(speech()), root / "riemann.lock")
    assert e.value.code == PROJECT_MISMATCH and "calculus" in e.value.message
    assert _calls(m) == [] and m.ledger.find() == [] and not (root / "riemann.lock").exists()


def test_a_lock_directory_no_project_file_scopes_is_refused(m, tmp_path):
    (tmp_path / "bare" / ".git").mkdir(parents=True)  # a repository root ends the walk
    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(speech()), tmp_path / "bare" / "riemann.lock")
    assert e.value.code == PROJECT_NOT_FOUND and _calls(m) == []


def test_a_lock_json_naming_another_scene_is_a_mismatch(m, tmp_path):
    root = _project(tmp_path / "proj")
    LockDirectory.create(root / "riemann.lock", "demo", "other")
    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(speech()), root / "riemann.lock")
    assert e.value.code == PROJECT_MISMATCH and _calls(m) == []


def test_a_second_lock_directory_for_a_known_scene_is_refused(m, tmp_path):
    root = _project(tmp_path / "proj")
    assert [o.outcome for o in m.materialize(manifest(speech()), root / "riemann.lock").outcomes] == ["locked"]
    (root / "chapter2").mkdir()
    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(speech(text="Another take.")), root / "chapter2" / "riemann.lock")
    assert e.value.code == PROJECT_MISMATCH and "riemann.lock" in e.value.message
    assert len(_calls(m)) == 1 and not (root / "chapter2" / "riemann.lock").exists()
    with pytest.raises(MaterializerError):  # plan, which writes nothing, refuses it too
        m.plan(manifest(speech()), root / "chapter2" / "riemann.lock")


def test_another_checkout_of_the_project_is_the_same_lock_directory(m, tmp_path):
    for checkout in ("a", "b"):  # two worktrees: the same place under each one's project root
        root = _project(tmp_path / checkout)
        outcomes = m.materialize(manifest(speech()), root / "riemann.lock").outcomes
        assert [o.outcome for o in outcomes] == (["locked"] if checkout == "a" else ["adopted"])
    assert len(_calls(m)) == 1


def test_an_existing_lock_directory_without_lock_json_is_invalid(m, tmp_path):
    root = _project(tmp_path / "proj")
    (root / "riemann.lock" / "assets").mkdir(parents=True)
    from palladion_materializer.codes import LOCK_INVALID

    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(speech()), root / "riemann.lock")
    assert e.value.code == LOCK_INVALID and _calls(m) == [] and not (root / "riemann.lock" / "lock.json").exists()
    assert "holds assets and no lock.json" in e.value.message and "restore lock.json from git" in e.value.message
    with pytest.raises(MaterializerError) as e:  # an import or a prune checks its target too
        m.lock_prune(root / "riemann.lock", "narr/intro")
    assert e.value.code == LOCK_INVALID


def test_an_empty_lock_directory_left_without_its_header_is_adopted(m, tmp_path):
    """What an interrupted creation of an earlier build left (a directory, perhaps a temporary) holds nothing."""
    root = _project(tmp_path / "proj")
    (root / "riemann.lock").mkdir()
    (root / "riemann.lock" / ".lock.json.x1.tmp").write_text("{")
    report = m.materialize(manifest(speech()), root / "riemann.lock")
    assert [o.outcome for o in report.outcomes] == ["locked"] and len(_calls(m)) == 1
    assert LockDirectory(root / "riemann.lock").header()["scene"] == "riemann"


def test_prune_and_import_refuse_a_lock_directory_whose_header_names_another_scene(m, tmp_path):
    root = _project(tmp_path / "proj")
    LockDirectory.create(root / "riemann.lock", "demo", "other")
    with pytest.raises(MaterializerError) as e:
        m.lock_prune(root / "riemann.lock", "narr/intro")
    assert e.value.code == PROJECT_MISMATCH
    (root / "f.txt").write_text("x")
    with pytest.raises(MaterializerError) as e:
        m.import_file(root / "f.txt", root / "riemann.lock", "owner")
    assert e.value.code == PROJECT_MISMATCH and not (root / "riemann.lock" / "imports").exists()


def test_a_link_to_a_headerless_directory_is_refused_before_anything_is_recorded(m, tmp_path):
    """Refused at the path as given, so the place it names is not remembered as the scene's lock directory."""
    from palladion_materializer.codes import LOCK_INVALID

    root = _project(tmp_path / "proj")
    (root / "other.lock").mkdir()
    (root / "riemann.lock").symlink_to(root / "other.lock", target_is_directory=True)
    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(speech()), root / "riemann.lock")
    assert e.value.code == LOCK_INVALID and _calls(m) == []
    (root / "riemann.lock").unlink()
    report = m.materialize(manifest(speech()), root / "riemann.lock")  # not PROJECT_MISMATCH against other.lock
    assert [o.outcome for o in report.outcomes] == ["locked"]
