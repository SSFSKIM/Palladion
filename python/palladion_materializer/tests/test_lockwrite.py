"""The one compare-and-write path for lock entries, and durability of bytes found already in place."""

from __future__ import annotations

import pytest

from palladion_materializer import lockwrite
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore import remote as remote_mod
from palladion_materializer.formats import LockDirectory, dump_bytes, sha256_id

from entries import video_entry


@pytest.fixture
def lock(tmp_path):
    return LockDirectory.create(tmp_path / "riemann.lock", "demo", "riemann")


def test_writes_over_the_expected_predecessor_only(lock):
    one, two = dump_bytes(video_entry()), dump_bytes(video_entry("sha256:" + "ef" * 32))
    assert lockwrite.write_entry(lock.path, "demo", "riemann", "gen/clip", one, None).written
    path = lock.asset_path("gen/clip")
    res = lockwrite.write_entry(lock.path, "demo", "riemann", "gen/clip", two, None)
    assert res.status == lockwrite.CONFLICT and path.read_bytes() == one
    assert lockwrite.write_entry(lock.path, "demo", "riemann", "gen/clip", two, sha256_id(one)).written
    assert path.read_bytes() == two


def test_another_scenes_lock_directory_is_not_a_target(lock):
    res = lockwrite.write_entry(lock.path, "demo", "other-scene", "gen/clip", dump_bytes(video_entry()), None)
    assert res.status == lockwrite.MISSING and not lock.asset_path("gen/clip").exists()
    res = lockwrite.write_entry(lock.path.with_name("absent.lock"), "demo", "riemann", "gen/clip", dump_bytes(video_entry()), None)
    assert res.status == lockwrite.MISSING


def test_bytes_already_in_place_are_flushed_before_they_count(lock, monkeypatch):
    data = dump_bytes(video_entry())
    lockwrite.write_entry(lock.path, "demo", "riemann", "gen/clip", data, None)
    flushed = []
    monkeypatch.setattr(lockwrite, "full_fsync", lambda fd: flushed.append("file"))
    monkeypatch.setattr(lockwrite, "fsync_chain", lambda start, top: flushed.append((start, top)))
    res = lockwrite.write_entry(lock.path, "demo", "riemann", "gen/clip", data, "sha256:" + "0" * 64)
    assert res.status == lockwrite.DONE and not res.written
    assert flushed == ["file", (lock.asset_path("gen/clip").parent, lock.path)]


def test_a_remote_object_already_in_place_is_flushed_before_it_counts(tmp_path, monkeypatch):
    store = BlobStore(tmp_path / "blobs")
    remote = remote_mod.DirectoryRemote(tmp_path / "remote")
    blob = store.put_bytes(b"already there")
    remote.push_blob(blob, store.get(blob))
    flushed = []
    monkeypatch.setattr(remote_mod, "full_fsync", lambda fd: flushed.append("file"))
    monkeypatch.setattr(remote_mod, "fsync_chain", lambda start, top: flushed.append((start, top)))
    remote.push_blob(blob, store.get(blob))
    dest = tmp_path / "remote" / remote_mod.blob_key(blob)
    assert flushed == ["file", (dest.parent, remote.root)]
