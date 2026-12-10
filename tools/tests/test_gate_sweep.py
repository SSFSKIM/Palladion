"""tools/gate sweep: synced checkouts whose worktree is gone, found and removed, with the
machine replaced by the ssh stand-in (fake_remote/ssh runs the command here, at $HOME)."""

import os
import subprocess
import sys
import time
from pathlib import Path

import pytest
from conftest import REPO, sh

sys.path.insert(0, str(REPO / "tools/lib"))
import gate_sweep  # noqa: E402
import on  # noqa: E402

FAKE_SSH = [str(REPO / "tools/tests/fake_remote/ssh")]


@pytest.fixture
def machine(checkout, tmp_path, monkeypatch):
    """A machine (this one, at a home of its own) holding ~/c1 copies synced two days
    ago: `wt` is the checkout's own worktree, `kept-wt` a second worktree, `gone-a` and
    `gone-b` have none, and `theirs` is a directory tools/on did not make."""
    home = tmp_path / "home"
    home.mkdir()
    monkeypatch.setenv("HOME", str(home))  # the stand-in machine's ~ and this machine's live locks
    sh("git", "commit", "-q", "--allow-empty", "-m", "x", cwd=checkout)
    sh("git", "worktree", "add", "-q", str(tmp_path / "kept-wt"), cwd=checkout)
    for name in ("wt", "kept-wt", "gone-a", "gone-b", "theirs"):
        d = home / "c1" / name
        (d / "build").mkdir(parents=True)
        (d / "build/obj").write_bytes(b"x" * 20000)
        if name != "theirs":
            (d / ".pld-sync-commit").write_text("worktree\n")
            (d / gate_sweep.MARKER).write_text("build/obj\n")
        age(d)
    return checkout, home


def age(d: Path, days: float = 2) -> None:
    t = time.time() - days * 86400
    for p in [*d.rglob("*"), d]:
        os.utime(p, (t, t))


def lines(capsys):
    return capsys.readouterr().out.splitlines()


def test_a_dry_run_lists_only_copies_without_a_worktree_and_deletes_nothing(machine, capsys):
    checkout, home = machine
    rc = gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=False, ssh=FAKE_SSH)
    out = lines(capsys)
    assert rc == 0, out
    assert out[0] == "gate sweep: dry run (--remove deletes)"
    assert out[1].startswith("m1: ") and "4 checkout(s) in ~/c1" in out[1], out
    listed = {line.split()[1]: line.split()[0] for line in out[2:-1]}
    assert listed == {"gone-a": "gone", "gone-b": "gone"}, out
    assert out[-1].startswith("  2 gone, ") and out[-1].endswith("; 1 not made by tools/on, never touched"), out
    assert sorted(p.name for p in (home / "c1").iterdir()) == ["gone-a", "gone-b", "kept-wt", "theirs", "wt"]


def test_remove_deletes_the_gone_copies_and_keeps_worktrees(machine, capsys):
    checkout, home = machine
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=FAKE_SSH) == 0
    out = lines(capsys)
    assert out[0] == "gate sweep: removing"
    assert sorted(p.name for p in (home / "c1").iterdir()) == ["kept-wt", "theirs", "wt"]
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
    assert len(list((home / "c1").iterdir())) == 5


def test_a_machine_without_c1_has_nothing_to_sweep(checkout, tmp_path, monkeypatch, capsys):
    monkeypatch.setenv("HOME", str(tmp_path))
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=False, ssh=FAKE_SSH) == 0
    assert lines(capsys)[-1] == "  0 gone, 0 MB; 0 kept; 0 not made by tools/on, never touched"


def test_a_copy_written_in_the_last_day_is_removed_only_with_fresh(machine, capsys):
    checkout, home = machine
    (home / "c1/gone-a/build/result.json").write_text("{}")  # a result not yet fetched
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=FAKE_SSH) == 0
    out = "\n".join(lines(capsys))
    assert (home / "c1/gone-a").is_dir() and not (home / "c1/gone-b").exists()
    assert "fresh   gone-a" in out and "(--fresh removes it)" in out, out
    assert gate_sweep.sweep(checkout, [("m1", "fakehost")], remove=True, ssh=FAKE_SSH, fresh=True) == 0
    assert not (home / "c1/gone-a").exists()


def test_the_removal_rechecks_the_marker_and_freshness_on_the_machine(machine):
    checkout, home = machine
    assert gate_sweep.remove_one(FAKE_SSH, "fakehost", "theirs") == ("kept", "not made by tools/on (no .pld-sync-manifest)")
    (home / "c1/gone-a/new").write_text("")
    assert gate_sweep.remove_one(FAKE_SSH, "fakehost", "gone-a")[0] == "kept"
    assert (home / "c1/theirs").is_dir() and (home / "c1/gone-a").is_dir()


def test_a_worktree_made_since_the_listing_keeps_its_copy(machine, tmp_path):
    checkout, home = machine
    sh("git", "worktree", "add", "-q", str(tmp_path / "gone-a"), cwd=checkout)
    assert gate_sweep.remove_one(FAKE_SSH, "fakehost", "gone-a", fresh=True, root=checkout) == \
        ("kept", "a worktree of that name exists here now")
    assert (home / "c1/gone-a").is_dir()
