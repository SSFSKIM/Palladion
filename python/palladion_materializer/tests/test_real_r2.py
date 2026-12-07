"""Opt-in checks against the real R2 bucket (``uv run pytest -m real``); no provider is called.

Credentials and the endpoint are read from ``~/.config/claude-secrets`` by the
process that uses them and never printed: the endpoint identifies the account.
Every object a test creates that no committed lock entry names is deleted.
"""

from __future__ import annotations

import base64
import hashlib
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import blob_key, hydrate, open_remote, push, receipt_key
from palladion_materializer.formats import dump_bytes, load_manifest

from conftest import FIXTURE
from helpers import Env, image, outcomes, tree
from r2 import delete_run_keys, delivered_by_this_run

pytestmark = pytest.mark.real

SECRETS = Path("~/.config/claude-secrets").expanduser()
BUCKET = "palladion-blobs"


@pytest.fixture
def r2():
    files = {
        "endpoint_file": SECRETS / "R2_ENDPOINT",
        "access_key_id_file": SECRETS / "R2_ACCESS_KEY_ID",
        "secret_access_key_file": SECRETS / "R2_SECRET_ACCESS_KEY",
    }
    missing = [p.name for p in files.values() if not p.is_file()]
    assert not missing, f"R2 credentials missing: {missing}"  # waiting, never silently skipped
    spec = {"kind": "s3", "bucket": BUCKET, "region": "auto", **{k: str(v) for k, v in files.items()}}
    remote = open_remote(spec)
    yield remote, files
    remote.close()


def test_round_trip_and_a_presigned_fetch(tmp_path, r2):
    remote, _ = r2
    a, b = BlobStore(tmp_path / "a"), BlobStore(tmp_path / "b")
    blob = a.put_bytes(b"palladion c6 m2 real round trip\n" + os.urandom(256 * 1024))
    key = blob_key(blob)
    assert remote.has_blob(blob) is None  # created by this test, so this test may delete it
    try:
        assert push(a, remote, [blob]) == [blob]
        head = remote.client.head_object(Bucket=BUCKET, Key=key, ChecksumMode="ENABLED")
        assert head["ContentLength"] == a.get(blob).stat().st_size
        reported = head.get("ChecksumSHA256")
        # R2 verifies a supplied SHA-256 on upload and reports it back (else push read back the object).
        assert reported is None or base64.b64decode(reported).hex() == blob.split(":")[1]
        assert hydrate(b, remote, [blob]) == [blob] and b.verify(blob)
        url = remote.presign(blob, 300)
        out = tmp_path / "fetched"
        rc = subprocess.run(["curl", "-sf", "-o", str(out), url], capture_output=True).returncode
        assert rc == 0
        assert hashlib.sha256(out.read_bytes()).hexdigest() == blob.split(":")[1]
    finally:
        remote.delete_object(key)
    assert remote.has_blob(blob) is None


def test_a_blob_put_is_create_only_and_says_whether_it_created(tmp_path, r2, monkeypatch):
    """R2 honours ``If-None-Match: *`` on a put: an object another writer stored after the
    presence check is reported as found, not created, and left as it was."""
    remote, _ = r2
    a = BlobStore(tmp_path / "a")
    mine, theirs = (a.put_bytes(b"palladion c6 create-only\n" + os.urandom(4096)) for _ in range(2))
    keys = [blob_key(mine), blob_key(theirs)]
    try:  # random bytes: both keys are created by this test, so this test may delete them
        assert remote.push_blob(mine, a.get(mine)) is True
        assert remote.push_blob(mine, a.get(mine)) is False
        real_confirmed, seen = remote._confirmed, []

        def race(key, size, digest):  # absent at the check; another writer lands before the put
            if not seen:
                seen.append(key)
                remote.client.put_object(Bucket=BUCKET, Key=key, Body=a.get(theirs).read_bytes())
                return False
            return real_confirmed(key, size, digest)

        monkeypatch.setattr(remote, "_confirmed", race)
        assert remote.push_blob(theirs, a.get(theirs)) is False and seen == [keys[1]]
    finally:
        delete_run_keys(remote, keys)


def test_fresh_clone_restores_the_fixture_from_r2(tmp_path, r2):
    remote, files = r2
    extra = {
        "PALLADION_S3_ENDPOINT_FILE": str(files["endpoint_file"]),
        "PALLADION_S3_ACCESS_KEY_ID_FILE": str(files["access_key_id_file"]),
        "PALLADION_S3_SECRET_ACCESS_KEY_FILE": str(files["secret_access_key_file"]),
        "PALLADION_S3_REGION": "auto",
    }
    clone = Env(tmp_path / "host", remote=f"s3://{BUCKET}", extra_env=extra)  # empty ledger and store
    doc = load_manifest(FIXTURE / "riemann.requests.json")
    m, lock = clone.checkout("clone", doc)
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    committed = tree(lock)
    p = clone.cli("lock", "verify", "--lock-dir", lock)
    assert p.returncode == 0, p.stdout
    doc["requests"].append(image("gen/new", prompt="a comet"))
    m.write_bytes(dump_bytes(doc))
    p = clone.materialize(m, lock)
    rows = [r for r in clone.rows() if r["asset"] == "gen/new"]
    try:
        res = outcomes(p)
        assert res["narr/seg1"]["outcome"] == "locked" and res["gen/new"]["outcome"] == "candidate"
        assert len(clone.calls()) == 1
        after = tree(lock)
        assert {k: after[k] for k in committed} == committed
        # A fresh output: the delivery's create-only push created it, and its receipt says so.
        assert [delivered_by_this_run(remote, r) for r in rows] == [[rows[0]["blob"]]]
    finally:  # the mock's candidate depends on its fresh client id, so it and its receipt are this run's alone
        delete_run_keys(remote, [blob_key(r["blob"]) for r in rows if r["blob"]]
                        + [receipt_key(r["project"], r["scene"], r["asset"], r["client_request_id"]) for r in rows])
