"""Fresh clone (C6 M2; A5): an empty ledger and asset cache, a reachable remote, no re-spend."""

from __future__ import annotations

import shutil

import pytest

from palladion_materializer.formats import dump_bytes

from helpers import Env, image, manifest, outcomes, speech, tree


@pytest.fixture(params=["dir", "s3"])
def remote_url(request, tmp_path):
    if request.param == "dir":
        return f"file://{tmp_path / 'remote'}", {}
    s3 = request.getfixturevalue("s3_server")
    env = {"PALLADION_S3_ENDPOINT": s3["endpoint"], "PALLADION_S3_REGION": "us-east-1",
           "AWS_ACCESS_KEY_ID": "test", "AWS_SECRET_ACCESS_KEY": "test"}
    return f"s3://{s3['make_bucket']()}", env


def test_fresh_clone_hydrates_and_spends_once(tmp_path, remote_url):
    url, extra_env = remote_url
    first = Env(tmp_path / "host1", remote=url, extra_env=extra_env)
    doc = manifest(speech(), image(), image("gen/other", prompt="a planet"))
    m, lock = first.checkout("work", doc)
    first.materialize(m, lock)
    for asset in ("gen/sketch", "gen/other"):
        blob = [r["blob"] for r in first.rows() if r["asset"] == asset][0]
        assert outcomes(first.cli("approve", "--lock-dir", lock, asset, blob, "--by", "owner"))[asset]["outcome"] == "locked"
    committed = tree(lock)
    assert len(committed) == 4

    clone = Env(tmp_path / "host2", remote=url, extra_env=extra_env)  # empty $PALLADION_HOME, its own mock log
    m2, lock2 = clone.checkout("clone", doc)
    shutil.copytree(lock, lock2)
    verify = clone.cli("lock", "verify", "--lock-dir", lock2)
    assert verify.returncode == 0, verify.stdout + verify.stderr
    doc["requests"].append(image("gen/new", prompt="a comet"))
    m2.write_bytes(dump_bytes(doc))
    res = outcomes(clone.materialize(m2, lock2))
    assert {a: o["outcome"] for a, o in res.items()} == {
        "narr/intro": "locked", "gen/sketch": "locked", "gen/other": "locked", "gen/new": "candidate",
    }
    assert len(clone.calls()) == 1 and clone.calls()[0]["kind"] == "image"
    after = tree(lock2)
    assert {k: after[k] for k in committed} == committed
