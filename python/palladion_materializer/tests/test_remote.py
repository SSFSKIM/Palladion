"""Blob store with remotes (C6-D8): directory and S3 (a local server); robustness of lock entries."""

from __future__ import annotations

import errno
import hashlib
import json
import os
import shutil
import subprocess
import urllib.request

import pytest

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote, RemoteError, S3Remote, hydrate, push
from palladion_materializer.blobstore.resolve import resolve_asset, resolve_import
from palladion_materializer.codes import ASSET_NOT_IMPORTED, MaterializerError
from palladion_materializer import core
from palladion_materializer.core import Materializer, UsageError
from palladion_materializer.formats import LockDirectory, read_lock
from palladion_materializer.formats.status import binding_status

from helpers import image, manifest, speech


def _s3(s3_server) -> S3Remote:
    return S3Remote(s3_server["make_bucket"](), endpoint=s3_server["endpoint"], region="us-east-1",
                    access_key_id="test", secret_access_key="test")


@pytest.fixture
def s3_remote(s3_server):
    r = _s3(s3_server)
    yield r
    r.close()


@pytest.fixture(params=["dir", "s3"])
def remote(request, tmp_path):
    r = DirectoryRemote(tmp_path / "remote") if request.param == "dir" else _s3(request.getfixturevalue("s3_server"))
    yield r
    r.close()


def test_put_get_verify_push_hydrate_round_trip(tmp_path, remote):
    a, b = BlobStore(tmp_path / "a"), BlobStore(tmp_path / "b")
    data = os.urandom(300_000)
    blob = a.put_bytes(data)
    assert a.verify(blob) and a.get(blob).read_bytes() == data
    assert push(a, remote, [blob]) == [blob]
    assert push(a, remote, [blob]) == [blob]  # already there: confirmed, not re-sent blindly
    assert remote.has_blob(blob) == len(data)
    assert hydrate(b, remote, [blob]) == [blob]
    assert b.verify(blob) and b.get(blob).read_bytes() == data
    assert hydrate(b, remote, [blob]) == []
    with pytest.raises(KeyError):
        hydrate(b, remote, ["sha256:" + "0" * 64])


def test_hydrate_refuses_bytes_that_do_not_match(tmp_path, remote):
    a, b = BlobStore(tmp_path / "a"), BlobStore(tmp_path / "b")
    good = a.put_bytes(b"good bytes")
    bad = a.put_bytes(b"other bytes")
    push(a, remote, [bad])
    # The remote's object under ``good``'s key holds other bytes.
    if isinstance(remote, DirectoryRemote):
        dest = remote.root / "sha256" / good.split(":")[1]
        dest.write_bytes(b"other bytes")
    else:
        remote.client.put_object(Bucket=remote.bucket, Key="sha256/" + good.split(":")[1], Body=b"other bytes")
    with pytest.raises(MaterializerError) as e:
        hydrate(b, remote, [good])
    assert e.value.code == "LOCK_BLOB_MISMATCH" and not b.has(good)
    assert os.listdir(b.root / "tmp") == []


def test_push_repairs_a_remote_object_that_does_not_match(tmp_path, remote):
    a = BlobStore(tmp_path / "a")
    blob = a.put_bytes(b"x" * 1000)
    key = "sha256/" + blob.split(":")[1]
    if isinstance(remote, DirectoryRemote):
        (remote.root / "sha256").mkdir(parents=True)
        (remote.root / key).write_bytes(b"y" * 1000)
    else:
        remote.client.put_object(Bucket=remote.bucket, Key=key, Body=b"y" * 1000)
    assert remote.push_blob(blob, a.get(blob)) is False  # repaired, but the key was not this push's to create
    b = BlobStore(tmp_path / "b")
    hydrate(b, remote, [blob])
    assert b.verify(blob)


def test_push_blob_reports_whether_its_own_put_created_the_object(tmp_path, remote, monkeypatch):
    """Created means created at the put itself: an object another writer stored between the
    presence check and the put is reported as already present (and left as it was)."""
    a = BlobStore(tmp_path / "a")
    mine, theirs = a.put_bytes(os.urandom(5000)), a.put_bytes(os.urandom(5000))
    assert remote.push_blob(mine, a.get(mine)) is True
    assert remote.push_blob(mine, a.get(mine)) is False  # present: confirmed, not re-created
    other = BlobStore(tmp_path / "other")
    other.put_bytes(a.get(theirs).read_bytes())
    if isinstance(remote, DirectoryRemote):
        real_copy = shutil.copyfileobj

        def race(src, dst, *args):  # the other writer lands while this push writes its temporary file
            monkeypatch.setattr(shutil, "copyfileobj", real_copy)
            DirectoryRemote(remote.root).push_blob(theirs, other.get(theirs))
            return real_copy(src, dst, *args)

        monkeypatch.setattr(shutil, "copyfileobj", race)
    else:
        real_confirmed = remote._confirmed
        seen = []

        def race(key, size, digest):  # absent at the check; the other writer lands before the put
            if not seen:
                seen.append(key)
                remote.client.put_object(Bucket=remote.bucket, Key=key, Body=other.get(theirs).read_bytes())
                return False
            return real_confirmed(key, size, digest)

        monkeypatch.setattr(remote, "_confirmed", race)
    assert remote.push_blob(theirs, a.get(theirs)) is False
    assert remote.has_blob(theirs) == 5000


def test_without_hard_links_a_directory_push_never_claims_creation(tmp_path, monkeypatch):
    """Where links are unsupported the publish is a replacing rename: a writer landing between
    any check and the rename would be overwritten unseen, so the push does not claim the object."""
    remote = DirectoryRemote(tmp_path / "remote")
    a, other = BlobStore(tmp_path / "a"), BlobStore(tmp_path / "other")
    blob = a.put_bytes(os.urandom(5000))
    other.put_bytes(a.get(blob).read_bytes())

    real_replace = os.replace

    def no_links(src, dst):  # as on exFAT
        raise OSError(errno.EPERM, "links unsupported")

    def replace(src, dst):  # the other writer publishes just before this push's rename
        monkeypatch.undo()
        DirectoryRemote(remote.root).push_blob(blob, other.get(blob))
        real_replace(src, dst)

    monkeypatch.setattr(os, "link", no_links)
    monkeypatch.setattr(os, "replace", replace)
    assert remote.push_blob(blob, a.get(blob)) is False
    assert remote.has_blob(blob) == 5000


def test_presign_is_fetchable(tmp_path, s3_remote):
    remote = s3_remote
    store = BlobStore(tmp_path / "a")
    blob = store.put_bytes(b"presigned bytes")
    push(store, remote, [blob])
    url = remote.presign(blob, 300)
    assert "X-Amz-Signature=" in url
    with urllib.request.urlopen(url) as r:
        assert hashlib.sha256(r.read()).hexdigest() == blob.split(":")[1]


def test_an_unreachable_s3_remote_is_a_remote_error(tmp_path):
    import socket

    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    remote = S3Remote("pldn-none", endpoint=f"http://127.0.0.1:{port}", region="us-east-1",
                      access_key_id="test", secret_access_key="test")
    store = BlobStore(tmp_path / "a")
    blob = store.put_bytes(b"x")
    with pytest.raises(RemoteError) as e:
        push(store, remote, [blob])
    remote.close()
    assert f"127.0.0.1:{port}" not in str(e.value)  # the endpoint is kept out of messages


def _locked_image(tmp_path, remote):
    """A lock directory with one approved image entry, made through the mock."""
    store = BlobStore(tmp_path / "blobs")
    lock_dir = tmp_path / "riemann.lock"
    doc = manifest(image())
    with Materializer(home=tmp_path / "home", store=store, remote=remote) as m:
        m.materialize(doc, lock_dir)
        row = m.candidates()[0]
        m.approve("gen/sketch", row.blob, "owner", lock_dir)
    return store, lock_dir, doc, read_lock(lock_dir).assets["gen/sketch"]


def test_a_flipped_byte_fails_verify_and_rejects_the_entry(tmp_path):
    store, lock_dir, doc, entry = _locked_image(tmp_path, DirectoryRemote(tmp_path / "remote"))
    p = store.get(entry["blob"])
    p.chmod(0o644)
    data = bytearray(p.read_bytes())
    data[100] ^= 0x01
    p.write_bytes(bytes(data))
    assert not store.verify(entry["blob"])
    st = binding_status(doc["requests"][0], entry, store, digest=True)
    assert st.status == "LOCK_BLOB_MISMATCH"
    with Materializer(home=tmp_path / "home", store=store, remote=None) as m:
        res = m.lock_verify(lock_dir)
    assert [r["status"] for r in res] == ["LOCK_BLOB_MISMATCH"]


def test_a_missing_blob_is_hydrated_or_is_lock_blob_missing(tmp_path):
    remote = DirectoryRemote(tmp_path / "remote")
    store, lock_dir, doc, entry = _locked_image(tmp_path, remote)
    shutil.rmtree(store.root)
    with Materializer(home=tmp_path / "home", store=store, remote=None) as m:
        assert m.status(doc["requests"][0], LockDirectory(lock_dir)).status == "LOCK_BLOB_MISSING"
        assert [r["status"] for r in m.lock_verify(lock_dir)] == ["LOCK_BLOB_MISSING"]
        out = m.materialize(doc, lock_dir)
        assert out.outcomes[0].code == "LOCK_BLOB_MISSING"  # a missing blob is never paid for again
    with Materializer(home=tmp_path / "home", store=store, remote=remote) as m:
        assert m.status(doc["requests"][0], LockDirectory(lock_dir)).status == "LOCKED"
    assert store.verify(entry["blob"])


def test_a_file_outside_the_project_needs_an_import(tmp_path):
    project = tmp_path / "project"
    (project / "refs").mkdir(parents=True)
    inside = project / "refs" / "a.png"
    inside.write_bytes(b"inside")
    outside = tmp_path / "elsewhere" / "planet-sketch.png"
    outside.parent.mkdir()
    outside.write_bytes(b"outside")
    store = BlobStore(tmp_path / "blobs")
    lock_dir = project / "riemann.lock"
    LockDirectory.create(lock_dir, "demo", "riemann")
    assert resolve_asset(inside, project, read_lock(lock_dir), store) == "sha256:" + hashlib.sha256(b"inside").hexdigest()
    with pytest.raises(MaterializerError) as e:
        resolve_asset(outside, project, read_lock(lock_dir), store)
    assert e.value.code == ASSET_NOT_IMPORTED
    with pytest.raises(MaterializerError) as e:
        resolve_asset(tmp_path / "missing.png", project, read_lock(lock_dir), store)
    assert e.value.code == ASSET_NOT_IMPORTED
    remote = DirectoryRemote(tmp_path / "remote")
    with Materializer(home=tmp_path / "home", store=store, remote=remote) as m:
        name, entry = m.import_file(str(outside), lock_dir, "owner", "refs/planet-sketch")
    assert name == "refs/planet-sketch" and entry["media_type"] == "image/png"
    assert entry["source_name"] == "../elsewhere/planet-sketch.png"  # relative to the scene's directory
    assert remote.has_blob(entry["blob"]) == len(b"outside")
    assert resolve_asset(outside, project, read_lock(lock_dir), store) == entry["blob"]
    outside.write_bytes(b"changed since the import")
    with pytest.raises(MaterializerError):
        resolve_asset(outside, project, read_lock(lock_dir), store)
    # Another machine: the file is absent; only the path recorded at import, or the import's name, resolves it.
    outside.unlink()
    assert resolve_asset(str(outside), project, read_lock(lock_dir), store) == entry["blob"]
    assert resolve_import("refs/planet-sketch", read_lock(lock_dir)) == entry["blob"]
    for absent in (tmp_path / "other" / "planet-sketch.png", tmp_path / "elsewhere" / "never-imported.png"):
        with pytest.raises(MaterializerError) as e:  # a file of the same name elsewhere is not that import
            resolve_asset(absent, project, read_lock(lock_dir), store)
        assert e.value.code == ASSET_NOT_IMPORTED
    with pytest.raises(MaterializerError) as e:
        resolve_import("refs/never", read_lock(lock_dir))
    assert e.value.code == ASSET_NOT_IMPORTED


def test_an_import_records_an_outside_path_without_the_home_directory(tmp_path):
    home = tmp_path / "Users" / "someone"
    project = home / "work" / "film"
    shared = home / "Downloads" / "x.png"
    shared.parent.mkdir(parents=True)
    shared.write_bytes(b"a downloaded reference")
    lock_dir = project / "scenes" / "riemann.lock"
    LockDirectory.create(lock_dir, "demo", "riemann")
    store = BlobStore(tmp_path / "blobs")
    with Materializer(home=tmp_path / "state", store=store, remote=DirectoryRemote(tmp_path / "remote")) as m:
        _, entry = m.import_file(str(shared), lock_dir, "owner", "refs/x")
    assert entry["source_name"] == "../../../Downloads/x.png"
    raw = (lock_dir / "imports" / "refs" / "x.json").read_text()
    assert str(tmp_path) not in raw and "someone" not in raw
    # Another clone of the same layout, under another user's home: the absent file still resolves.
    other = tmp_path / "Users" / "another"
    shutil.copytree(home / "work", other / "work")
    clone_lock = other / "work" / "film" / "scenes" / "riemann.lock"
    absent = other / "Downloads" / "x.png"
    assert resolve_asset(absent, other / "work" / "film", read_lock(clone_lock), store) == entry["blob"]


def test_an_import_from_home_into_a_checkout_outside_it_is_recorded_from_home(tmp_path, monkeypatch):
    home = tmp_path / "Users" / "someone"
    shared = home / "Downloads" / "image.png"
    shared.parent.mkdir(parents=True)
    shared.write_bytes(b"a downloaded reference")
    monkeypatch.setenv("HOME", str(home))
    lock_dir = tmp_path / "Volumes" / "work" / "film" / "riemann.lock"  # another volume, outside the home
    LockDirectory.create(lock_dir, "demo", "riemann")
    store = BlobStore(tmp_path / "blobs")
    with Materializer(home=tmp_path / "state", store=store, remote=DirectoryRemote(tmp_path / "remote")) as m:
        _, entry = m.import_file(str(shared), lock_dir, "owner", "refs/image")
    assert entry["source_name"] == "~/Downloads/image.png"
    assert not set(entry["source_name"].split("/")) & set(home.resolve().parts[1:])
    raw = (lock_dir / "imports" / "refs" / "image.json").read_text()
    assert str(tmp_path) not in raw and "someone" not in raw
    # Another machine, another user: the same file under that home resolves while absent.
    other = tmp_path / "Users" / "another"
    monkeypatch.setenv("HOME", str(other))
    shared.unlink()
    lock = read_lock(lock_dir)
    assert resolve_asset("~/Downloads/image.png", lock_dir.parent, lock, store) == entry["blob"]
    assert resolve_asset(other / "Downloads" / "image.png", lock_dir.parent, lock, store) == entry["blob"]


def test_import_records_nothing_until_the_file_is_in_the_remote(tmp_path, monkeypatch):
    outside = tmp_path / "ref.png"
    outside.write_bytes(b"a reference")
    lock_dir = tmp_path / "riemann.lock"
    LockDirectory.create(lock_dir, "demo", "riemann")
    store = BlobStore(tmp_path / "blobs")
    with Materializer(home=tmp_path / "home", store=store, remote=None) as m:
        with pytest.raises(UsageError):
            m.import_file(outside, lock_dir, "owner")
    remote = DirectoryRemote(tmp_path / "remote")

    def failing(*_args):
        raise RemoteError("the remote refused the write")

    monkeypatch.setattr(core, "push", failing)
    with Materializer(home=tmp_path / "home", store=store, remote=remote) as m:
        with pytest.raises(RemoteError):
            m.import_file(outside, lock_dir, "owner")
    assert read_lock(lock_dir).imports == {}


def test_closure_export_verifies_with_shasum(tmp_path):
    remote = DirectoryRemote(tmp_path / "remote")
    store, lock_dir, _, entry = _locked_image(tmp_path, remote)
    extra = tmp_path / "ref.bin"
    extra.write_bytes(b"an imported reference")
    with Materializer(home=tmp_path / "home", store=store, remote=remote) as m:
        _, imp = m.import_file(extra, lock_dir, "owner", "refs/ref")
        ids = m.closure_export(m.closure_ids(lock_dir), tmp_path / "closure")
    assert ids == sorted({entry["blob"], imp["blob"]})
    out = subprocess.run(["shasum", "-a", "256", "-c", "MANIFEST.sha256"], cwd=tmp_path / "closure", capture_output=True, text=True)
    assert out.returncode == 0, out.stdout + out.stderr
    assert out.stdout.count(": OK") == 2
    assert sorted(p.name for p in (tmp_path / "closure").iterdir()) == ["MANIFEST.sha256", "sha256"]


def test_speech_and_image_through_an_s3_remote(tmp_path, s3_remote):
    remote = s3_remote
    store = BlobStore(tmp_path / "blobs")
    lock_dir = tmp_path / "riemann.lock"
    with Materializer(home=tmp_path / "home", store=store, remote=remote) as m:
        rep = m.materialize(manifest(speech(), image()), lock_dir)
    assert [o.outcome for o in rep.outcomes] == ["locked", "candidate"]
    entry = read_lock(lock_dir).assets["narr/intro"]
    for blob in (entry["blob"], entry["speech"]["alignment_blob"]):
        assert remote.has_blob(blob) == store.get(blob).stat().st_size
    receipts = remote.client.list_objects_v2(Bucket=remote.bucket, Prefix="receipts/demo/riemann/")["Contents"]
    assert len(receipts) == 2
    # Each receipt names the blobs its delivery's push created (here every one: the remote began empty).
    for o in receipts:
        r = json.loads(remote.get_object(o["Key"]))
        assert set(r["uploaded"]) == {r["blob"]} | ({r["speech"]["alignment_blob"]} if r["speech"] else set())
