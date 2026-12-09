"""tools/gate sweep: synced checkouts whose worktree is gone, found and removed, with the
machine replaced by the ssh stand-in (fake_remote/ssh runs the command here, at $HOME)."""

import os
import subprocess
import sys
from pathlib import Path

import pytest
from conftest import REPO, sh

sys.path.insert(0, str(REPO / "tools/lib"))
import gate_sweep  # noqa: E402
import on  # noqa: E402

FAKE_SSH = [str(REPO / "tools/tests/fake_remote/ssh")]


@pytest.fixture
def machine(checkout, tmp_path, monkeypatch):
    """A machine (this one, at a home of its own) holding ~/c1 copies: `wt` is the
    checkout's own worktree, `kept-wt` a second worktree, the rest have none."""
    home = tmp_path / "home"
    home.mkdir()
    monkeypatch.setenv("HOME", str(home))  # the stand-in machine's ~ and this machine's live locks
    sh("git", "commit", "-q", "--allow-empty", "-m", "x", cwd=checkout)
    sh("git", "worktree", "add", "-q", str(tmp_path / "kept-wt"), cwd=checkout)
    for name in ("wt", "kept-wt", "gone-a", "gone-b"):
        d = home / "c1" / name
        (d / "build").mkdir(parents=True)
        (d / "build/obj").write_bytes(b"x" * 20000)
        (d / ".pld-sync-commit").write_text("worktree\n")
    return checkout, home


def lines(capsys):
    return capsys.readouterr().out.splitlines()


def test_a_dry_run_lists_only_copies_without_a_worktree_and_deletes_nothing(machine, capsys):
    checkout, home = machine
    rc = gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=False, ssh=FAKE_SSH)
    out = lines(capsys)
    assert rc == 0, out
    assert out[0] == "gate sweep: dry run (--remove deletes)"
    assert out[1].startswith("m1: ") and "4 checkout(s) in ~/c1" in out[1]
    listed = {line.split()[1]: line.split()[0] for line in out[2:-1]}
    assert listed == {"gone-a": "gone", "gone-b": "gone"}, out
    assert out[-1].startswith("  2 gone, ")
    assert sorted(p.name for p in (home / "c1").iterdir()) == ["gone-a", "gone-b", "kept-wt", "wt"]


def test_remove_deletes_the_gone_copies_and_keeps_worktrees(machine, capsys):
    checkout, home = machine
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=FAKE_SSH) == 0
    out = lines(capsys)
    assert out[0] == "gate sweep: removing"
    assert sorted(p.name for p in (home / "c1").iterdir()) == ["kept-wt", "wt"]
    assert sum(line.split()[0] == "removed" for line in out[2:-1]) == 2, out


def test_a_copy_whose_live_lock_is_held_here_is_never_touched(machine, capsys):
    checkout, home = machine
    fd = on.take_live("run 20261209-x fakehost", wait=False, name="gone-a")
    try:
        assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=FAKE_SSH) == 0
    finally:
        os.close(fd)
    out = "\n".join(lines(capsys))
    assert (home / "c1/gone-a").is_dir() and not (home / "c1/gone-b").exists()
    assert "live    gone-a" in out and "run 20261209-x holds its live lock here" in out, out


def test_a_copy_a_process_works_in_is_never_touched(machine, capsys):
    checkout, home = machine
    p = subprocess.Popen(["sleep", "60"], cwd=home / "c1/gone-b/build")
    try:
        assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=FAKE_SSH) == 0
    finally:
        p.kill()
        p.wait()
    out = "\n".join(lines(capsys))
    assert (home / "c1/gone-b").is_dir() and not (home / "c1/gone-a").exists()
    assert f"a process there (pid {p.pid})" in out, out


def test_a_process_that_arrives_after_the_listing_stops_the_removal(machine):
    checkout, home = machine
    p = subprocess.Popen(["sleep", "60"], cwd=home / "c1/gone-a")
    try:
        state, why = gate_sweep.remove_one(FAKE_SSH, "fakehost", "gone-a")
    finally:
        p.kill()
        p.wait()
    assert (state, why) == ("kept", f"a process there (pid {p.pid})")
    assert (home / "c1/gone-a").is_dir()


def test_a_machine_that_cannot_be_listed_fails_the_sweep_and_removes_nothing(machine, tmp_path, capsys):
    checkout, home = machine
    broken = tmp_path / "ssh-down"
    broken.write_text("#!/bin/sh\necho 'ssh: connect to host fakehost port 22: Connection refused' >&2\nexit 255\n")
    broken.chmod(0o755)
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=[str(broken)]) == 1
    assert "m1: could not list ~/c1: ssh: connect to host fakehost port 22: Connection refused" in lines(capsys)
    assert len(list((home / "c1").iterdir())) == 4


def test_a_machine_without_c1_has_nothing_to_sweep(checkout, tmp_path, monkeypatch, capsys):
    monkeypatch.setenv("HOME", str(tmp_path))
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=False, ssh=FAKE_SSH) == 0
    assert lines(capsys)[-1] == "  0 gone, 0 MB; 0 kept"
