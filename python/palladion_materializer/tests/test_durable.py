import errno
import hashlib
import os

import pytest

from palladion_materializer import durable
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore import local as blob_local


@pytest.fixture
def flushed(monkeypatch):
    """Record every directory flush (the real flush still happens)."""
    calls = []
    real = durable.fsync_dir

    def spy(path):
        calls.append(os.fspath(path))
        real(path)

    monkeypatch.setattr(durable, "fsync_dir", spy)
    monkeypatch.setattr(blob_local, "fsync_dir", spy)
    return calls


@pytest.fixture
def has_full_fsync(monkeypatch):
    """Give fcntl an F_FULLFSYNC on every platform, so the macOS branch runs on Linux too."""
    monkeypatch.setattr(durable.fcntl, "F_FULLFSYNC", getattr(durable.fcntl, "F_FULLFSYNC", 51), raising=False)


def _raise(err):
    def fcntl(fd, op, *a):
        raise OSError(err, os.strerror(err))

    return fcntl


def test_full_fsync_propagates_io_errors(monkeypatch, tmp_path, has_full_fsync):
    monkeypatch.setattr(durable.fcntl, "fcntl", _raise(errno.EIO))
    with open(tmp_path / "f", "wb") as f, pytest.raises(OSError) as e:
        durable.full_fsync(f.fileno())
    assert e.value.errno == errno.EIO


def test_full_fsync_falls_back_only_when_unsupported(monkeypatch, tmp_path, has_full_fsync):
    fsynced = []
    monkeypatch.setattr(durable.fcntl, "fcntl", _raise(errno.ENOTSUP))
    monkeypatch.setattr(durable.os, "fsync", lambda fd: fsynced.append(fd))
    with open(tmp_path / "f", "wb") as f:
        durable.full_fsync(f.fileno())
        assert fsynced == [f.fileno()]


def test_every_created_directory_is_flushed_into_its_parent(tmp_path, flushed):
    target = tmp_path / "a" / "b" / "c" / "entry.json"
    durable.write_atomic(target, b"{}\n")
    assert target.read_bytes() == b"{}\n"
    assert flushed == [str(tmp_path), str(tmp_path / "a"), str(tmp_path / "a" / "b"), str(tmp_path / "a" / "b" / "c")]


def test_put_flushes_shard_sha256_and_root_even_when_another_writer_made_them(tmp_path, flushed):
    store = BlobStore(tmp_path / "root")
    data = b"x"
    blob_id = "sha256:" + hashlib.sha256(data).hexdigest()
    shard = store.path(blob_id).parent
    os.makedirs(shard)  # made by "another writer", never flushed
    os.makedirs(store.root / "tmp")
    assert store.put_bytes(data) == blob_id
    assert flushed == [str(shard), str(shard.parent), str(store.root)]


def test_lock_entry_write_flushes_up_to_the_lock_directory_parent(tmp_path, flushed):
    from entries import video_entry

    from palladion_materializer.formats import LockDirectory

    lock = LockDirectory.create(tmp_path / "scene.lock", "p", "scene")
    os.makedirs(lock.path / "assets" / "gen")  # made by "another writer", never flushed
    del flushed[:]
    lock.write_asset("gen/x", video_entry())
    assert flushed == [
        str(lock.path / "assets" / "gen"),
        str(lock.path / "assets"),
        str(lock.path),
        str(tmp_path),
    ]


def test_fsync_chain_refuses_a_top_that_is_not_an_ancestor(tmp_path):
    with pytest.raises(ValueError):
        durable.fsync_chain(tmp_path / "a", tmp_path / "b")
