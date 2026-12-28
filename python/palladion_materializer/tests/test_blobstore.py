import hashlib
import os
import stat
import threading
from pathlib import Path

import pytest

from palladion_materializer.blobstore import BlobStore, blob_root, default_home
from palladion_materializer.codes import LOCK_BLOB_MISMATCH, LOCK_BLOB_MISSING, MaterializerError


def test_root_resolution():
    home = os.path.expanduser("~")
    assert blob_root("/x", {"PALLADION_BLOB_ROOT": "/y", "PALLADION_HOME": "/z"}) == Path("/x")
    assert blob_root(None, {"PALLADION_BLOB_ROOT": "/y", "PALLADION_HOME": "/z"}) == Path("/y")
    assert blob_root(None, {"PALLADION_HOME": "/z", "XDG_DATA_HOME": "/d"}) == Path("/z/blobs")
    assert blob_root(None, {"XDG_DATA_HOME": "/d"}) == Path("/d/palladion/blobs")
    assert blob_root(None, {"XDG_DATA_HOME": "", "PALLADION_BLOB_ROOT": ""}) == Path(home, ".local/share/palladion/blobs")
    assert default_home({}) == Path(home, ".local/share/palladion")


def test_tests_run_against_an_isolated_home(_isolated_home):
    assert BlobStore.default().root == _isolated_home / "blobs"


def test_put_layout_mode_and_idempotence(tmp_path):
    store = BlobStore(tmp_path / "root")
    data = b"hello blob"
    hx = hashlib.sha256(data).hexdigest()
    blob_id = store.put_bytes(data)
    assert blob_id == "sha256:" + hx
    path = tmp_path / "root" / "sha256" / hx[:2] / hx
    assert store.path(blob_id) == path and store.get(blob_id) == path
    assert path.read_bytes() == data
    assert stat.S_IMODE(path.stat().st_mode) == 0o444
    assert store.put_bytes(data) == blob_id
    assert os.listdir(tmp_path / "root" / "tmp") == []
    src = tmp_path / "src.bin"
    src.write_bytes(data * 3)
    assert store.put_file(src) == "sha256:" + hashlib.sha256(data * 3).hexdigest()
    assert store.verify(blob_id)


def test_put_large_stream(tmp_path):
    store = BlobStore(tmp_path)
    data = os.urandom(3 * (1 << 20) + 17)
    blob_id = store.put_bytes(data)
    assert store.get(blob_id).read_bytes() == data and store.verify(blob_id)


def test_expect_refuses_other_bytes_and_leaves_nothing(tmp_path):
    store = BlobStore(tmp_path)
    want = "sha256:" + hashlib.sha256(b"right").hexdigest()
    with pytest.raises(MaterializerError) as e:
        store.put_bytes(b"wrong", expect=want)
    assert e.value.code == LOCK_BLOB_MISMATCH
    assert not (tmp_path / "sha256").exists() and os.listdir(tmp_path / "tmp") == []
    assert store.put_bytes(b"right", expect=want) == want


def test_verify_check_and_replacement_by_rename(tmp_path):
    store = BlobStore(tmp_path)
    blob_id = store.put_bytes(b"0123456789")
    path = store.path(blob_id)
    inode = path.stat().st_ino
    os.chmod(path, 0o644)
    path.write_bytes(b"0123456780")  # same size, one byte flipped
    assert not store.verify(blob_id)
    store.check(blob_id, size=10)
    with pytest.raises(MaterializerError) as e:
        store.check(blob_id, size=10, digest=True)
    assert e.value.code == LOCK_BLOB_MISMATCH
    with pytest.raises(MaterializerError) as e:
        store.check(blob_id, size=11)
    assert e.value.code == LOCK_BLOB_MISMATCH

    store.put_bytes(b"0123456789")  # a fresh put replaces the corrupt file by rename
    assert store.verify(blob_id) and path.stat().st_ino != inode
    assert stat.S_IMODE(path.stat().st_mode) == 0o444


def test_missing_blob(tmp_path):
    store = BlobStore(tmp_path)
    missing = "sha256:" + "0" * 64
    assert not store.has(missing) and not store.verify(missing)
    with pytest.raises(MaterializerError) as e:
        store.get(missing)
    assert e.value.code == LOCK_BLOB_MISSING


@pytest.mark.parametrize("bad", ["sha256:ABC", "md5:" + "0" * 32, "sha256:" + "0" * 63, "0" * 64])
def test_bad_blob_ids(tmp_path, bad):
    with pytest.raises(ValueError):
        BlobStore(tmp_path).path(bad)


def test_a_file_that_is_here_and_whole_is_not_written_again(tmp_path, monkeypatch):
    from palladion_materializer.blobstore import local

    store, src = BlobStore(tmp_path / "store"), tmp_path / "it"
    src.write_bytes(b"0123456789")
    path = store.path(blob_id := store.put_file(src))
    inode = path.stat().st_ino
    assert store.put_file(src) == blob_id and path.stat().st_ino != inode  # just made: its writer may not have flushed it
    monkeypatch.setattr(local, "_FLUSHED", -1)
    inode = path.stat().st_ino
    assert store.put_file(src) == blob_id and store.put_file(src, expect=blob_id) == blob_id and path.stat().st_ino == inode
    with pytest.raises(MaterializerError) as e:
        store.put_file(src, expect="sha256:" + "0" * 64)
    assert e.value.code == LOCK_BLOB_MISMATCH
    os.chmod(path, 0o644)
    assert store.put_file(src) == blob_id and stat.S_IMODE(path.stat().st_mode) == 0o444
    inode = path.stat().st_ino
    os.chmod(path, 0o644)
    path.write_bytes(b"0123456780")
    os.chmod(path, 0o444)
    assert store.put_file(src) == blob_id and store.verify(blob_id) and path.stat().st_ino != inode
    os.mkfifo(pipe := tmp_path / "pipe")
    writer = threading.Thread(target=pipe.write_bytes, args=(b"0123456789",))
    writer.start()
    assert store.put_file(pipe) == blob_id
    writer.join()


def test_a_blob_made_like_a_file_shares_nothing_that_is_written_later(tmp_path):
    """Whether the disk gives it the file's blocks or not."""
    store, src, data = BlobStore(tmp_path / "store"), tmp_path / "it", bytes(range(256)) * 9000  # more than one read
    for held in (data, data[:-1] + b"x", data + b"more", data[:5], b"", None):  # as it was, or changed since `data` was read of it
        src.unlink(missing_ok=True)
        if held is not None:
            src.write_bytes(held)
        blob_id = store.put_bytes(data, like=src)
        path = store.path(blob_id)
        assert path.read_bytes() == data and stat.S_IMODE(path.stat().st_mode) == 0o444
        if held:
            with open(src, "r+b") as f:
                f.write(b"written in place")
            assert store.verify(blob_id)
    assert not list((tmp_path / "store" / "tmp").iterdir())
