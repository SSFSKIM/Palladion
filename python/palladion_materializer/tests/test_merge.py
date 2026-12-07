"""Two branches that each lock a different asset merge in git with no conflict (C6-D7)."""

import os
import subprocess

import pytest
from entries import H2, speech_entry, video_entry

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import LockDirectory, read_lock


@pytest.fixture
def git(tmp_path):
    repo = tmp_path / "project"
    repo.mkdir()
    env = {
        "PATH": os.environ["PATH"],
        "HOME": str(tmp_path),
        "GIT_CONFIG_GLOBAL": os.devnull,
        "GIT_CONFIG_NOSYSTEM": "1",
        "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
        "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid",
    }

    def run(*args, check=True):
        return subprocess.run(["git", *args], cwd=repo, env=env, capture_output=True, text=True, check=check)

    run("init", "-q", "-b", "main")
    return repo, run


def test_different_assets_merge_without_conflict(git, tmp_path):
    repo, run = git
    store = BlobStore(tmp_path / "blobs")
    lock = LockDirectory.create(repo / "riemann.lock", "calculus-series", "riemann")
    lock.write_asset("narr/intro-010", speech_entry(store))
    run("add", "-A")
    run("commit", "-q", "-m", "base")

    run("checkout", "-q", "-b", "a")
    a_path = lock.write_asset("narr/outro-020", speech_entry(store, "And that is the limit."))
    a_bytes = a_path.read_bytes()
    run("add", "-A")
    run("commit", "-q", "-m", "lock outro")

    run("checkout", "-q", "main")
    run("checkout", "-q", "-b", "b")
    b_path = lock.write_asset("gen/planet-pushin", video_entry())
    b_bytes = b_path.read_bytes()
    run("add", "-A")
    run("commit", "-q", "-m", "lock planet")

    merge = run("merge", "--no-edit", "a", check=False)
    assert merge.returncode == 0, merge.stdout + merge.stderr
    assert run("diff", "--name-only", "--diff-filter=U").stdout == ""
    assert a_path.read_bytes() == a_bytes and b_path.read_bytes() == b_bytes
    assert sorted(read_lock(repo / "riemann.lock").assets) == ["gen/planet-pushin", "narr/intro-010", "narr/outro-020"]


def test_same_asset_changed_on_both_sides_conflicts(git):
    """The converse: a conflict appears only where both sides bound the same asset."""
    repo, run = git
    lock = LockDirectory.create(repo / "riemann.lock", "p", "riemann")
    run("add", "-A")
    run("commit", "-q", "-m", "base")
    run("checkout", "-q", "-b", "a")
    lock.write_asset("gen/x", video_entry())
    run("add", "-A")
    run("commit", "-q", "-m", "a")
    run("checkout", "-q", "main")
    run("checkout", "-q", "-b", "b")
    lock.write_asset("gen/x", video_entry(blob=H2))
    run("add", "-A")
    run("commit", "-q", "-m", "b")
    assert run("merge", "--no-edit", "a", check=False).returncode != 0
    assert run("diff", "--name-only", "--diff-filter=U").stdout.split() == ["riemann.lock/assets/gen/x.json"]
