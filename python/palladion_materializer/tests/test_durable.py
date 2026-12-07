import errno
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


def test_full_fsync_propagates_io_errors(monkeypatch, tmp_path):
    if not hasattr(durable.fcntl, "F_FULLFSYNC"):
        pytest.skip("F_FULLFSYNC is macOS only")

    def eio(fd, op, *a):
        raise OSError(errno.EIO, "I/O error")

    monkeypatch.setattr(durable.fcntl, "fcntl", eio)
    with open(tmp_path / "f", "wb") as f, pytest.raises(OSError) as e:
        durable.full_fsync(f.fileno())
    assert e.value.errno == errno.EIO


def test_full_fsync_falls_back_only_when_unsupported(monkeypatch, tmp_path):
    fsynced = []
    monkeypatch.setattr(durable.fcntl, "fcntl", lambda fd, op, *a: (_ for _ in ()).throw(OSError(errno.ENOTSUP, "nope")))
    monkeypatch.setattr(durable.os, "fsync", lambda fd: fsynced.append(fd))
    with open(tmp_path / "f", "wb") as f:
        durable.full_fsync(f.fileno())
        assert fsynced == [f.fileno()]


def test_every_created_directory_is_flushed_into_its_parent(tmp_path, flushed):
    target = tmp_path / "a" / "b" / "c" / "entry.json"
    durable.write_atomic(target, b"{}\n")
    assert target.read_bytes() == b"{}\n"
    assert flushed == [str(tmp_path), str(tmp_path / "a"), str(tmp_path / "a" / "b"), str(tmp_path / "a" / "b" / "c")]


def test_put_flushes_the_shard_parent_even_when_the_shard_exists(tmp_path, flushed):
    store = BlobStore(tmp_path)
    blob_id = store.put_bytes(b"x")
    shard = store.path(blob_id).parent
    del flushed[:]
    os.remove(store.path(blob_id))  # the shard now exists, made "by another writer"
    store.put_bytes(b"x")
    assert flushed == [str(shard.parent), str(shard)]
