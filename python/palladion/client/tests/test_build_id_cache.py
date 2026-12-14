"""The remembered build id (client.py, after build_id_of): every way an entry can go stale ends
in a fresh hash, and an entry is written and trusted only by the rule stated there.

A fake palladiond, a shell script, prints its id and counts its runs, so a hash is a run. The
margin is cut to MARGIN_NS here so that waiting it out is cheap; the rule is the same."""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import threading
import time
from pathlib import Path

import pytest

from palladion.client import client as c
from palladion.client import build_id_of

ID_A = "a" * 64
ID_B = "b" * 64
MARGIN_NS = 50_000_000


def script(id_: str, calls: Path, extra: str = "") -> bytes:
    return f'#!/bin/sh\necho run >> "{calls}"\n{extra}printf "%s\\n" {id_}\n'.encode()


@pytest.fixture
def rt(monkeypatch):
    # under /tmp, not pytest's tmp_path: the runtime directory's real path stays short and plain
    base = Path(tempfile.mkdtemp(prefix="pld-bid-", dir="/tmp"))
    directory = base / "rt"
    directory.mkdir(mode=0o700)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(directory))
    monkeypatch.setattr(c, "RACY_MARGIN_NS", MARGIN_NS)
    try:
        yield base
    finally:
        shutil.rmtree(base, ignore_errors=True)


def fs_now(near: Path) -> int:
    """The file system's clock now: the stamp the kernel gives a file it creates."""
    probe = near.with_name(near.name + ".now")
    probe.write_bytes(b"")
    try:
        return probe.stat().st_ctime_ns
    finally:
        probe.unlink()


def newest(path: Path) -> int:
    st = path.stat()
    return max(st.st_mtime_ns, st.st_ctime_ns)


class Fake:
    def __init__(self, base: Path, name: str = "palladiond", id_: str = ID_A):
        self.path = base / name
        self.calls = base / f"{name}.calls"
        self.path.write_bytes(script(id_, self.calls))
        self.path.chmod(0o755)

    @property
    def runs(self) -> int:
        return len(self.calls.read_text().splitlines()) if self.calls.exists() else 0

    @property
    def entry(self) -> Path:
        return c._entry_path(self.path.resolve(), c.runtime_dir())

    def wait_past(self, ns: int) -> None:
        """Waits until the file system's clock is `ns` past the binary's last change."""
        while fs_now(self.path) <= newest(self.path) + ns:
            time.sleep(0.002)

    def settle(self) -> None:
        self.wait_past(MARGIN_NS)

    def rewrite_in_place(self, data: bytes) -> None:
        # in a later timestamp tick than the binary's last change (Linux stamps from a clock of
        # 1 to 4 ms ticks): a change in the same tick keeps the key, which only the margin covers
        self.wait_past(0)
        with open(self.path, "r+b") as f:
            f.truncate(0)
            f.write(data)


def remembered(fake: Fake) -> Fake:
    """A fake whose id is remembered and trusted: one run, then hits."""
    fake.settle()
    runs = fake.runs
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1
    return fake


def key_of(path: Path) -> tuple[int, ...]:
    st = path.stat()
    return st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns


def test_the_entry_name_is_fnv1a_64_of_the_resolved_path():
    # the native client computes the same name (cpp/daemon/cli/src/client.cpp, build_id_entry)
    assert c._entry_path(Path("a"), Path("/d")).name == "build-id-af63dc4c8601ec8c"
    assert c._entry_path(Path("foobar"), Path("/d")).name == "build-id-85944171f73967e8"


def test_an_id_is_remembered_only_for_a_binary_settled_before_the_hash(rt):
    fake = Fake(rt)
    # just written: not settled when the hash starts, so nothing is remembered
    c.RACY_MARGIN_NS = 10 * 1_000_000_000  # (monkeypatched: restored after the test) far past this call
    assert build_id_of(fake.path) == ID_A and fake.runs == 1 and not fake.entry.exists()
    assert not list(fake.entry.parent.glob("*.tmp.*"))  # and no temporary is left behind
    c.RACY_MARGIN_NS = MARGIN_NS
    fake.settle()
    assert build_id_of(fake.path) == ID_A and fake.runs == 2
    st = os.stat(fake.path.resolve())
    assert fake.entry.read_text() == (f"palladion-build-id 1 {st.st_dev} {st.st_ino} {st.st_size} {st.st_mtime_ns} "
                                      f"{st.st_ctime_ns} {ID_A} {fake.path.resolve()}\n")
    assert fake.entry.stat().st_mode & 0o777 == 0o600
    for _ in range(3):
        assert build_id_of(fake.path) == ID_A
    assert fake.runs == 2


def test_a_hash_whose_entry_is_published_late_is_not_remembered(rt, monkeypatch):
    # The binary changed just before the hash started; the hash runs past the margin, the key
    # reads the same after it, and the entry would be written well after the change. Only the
    # stamp taken before the hash shows the binary was not settled then.
    monkeypatch.setattr(c, "RACY_MARGIN_NS", 300_000_000)  # room for this process to start the hash
    fake = Fake(rt)
    fake.rewrite_in_place(script(ID_A, fake.calls, extra="sleep 0.4\n"))
    assert build_id_of(fake.path) == ID_A
    assert not fake.entry.exists()


def test_a_rebuild_in_place_is_hashed_again(rt):
    fake = remembered(Fake(rt))
    before = key_of(fake.path)
    fake.rewrite_in_place(script(ID_B, fake.calls))
    after = key_of(fake.path)
    assert after[:3] == before[:3] and after != before  # same inode and size, later stamps
    assert build_id_of(fake.path) == ID_B


def test_a_copy_over_the_binary_with_its_times_put_back_is_hashed_again(rt):
    fake = remembered(Fake(rt))
    before = fake.path.stat()
    other = rt / "other"
    other.write_bytes(script(ID_B, fake.calls).replace(b"run", b"rum"))  # same size, other bytes
    assert other.stat().st_size == before.st_size
    fake.wait_past(0)
    shutil.copyfile(other, fake.path)  # into the same inode
    os.utime(fake.path, ns=(before.st_atime_ns, before.st_mtime_ns))
    after = fake.path.stat()
    assert (after.st_ino, after.st_size, after.st_mtime_ns) == (before.st_ino, before.st_size, before.st_mtime_ns)
    assert after.st_ctime_ns != before.st_ctime_ns
    assert build_id_of(fake.path) == ID_B


def test_a_change_inside_one_timestamp_tick_of_the_entry_is_not_trusted(rt):
    # A write to the binary that leaves its key as recorded (same tick). Stand-in: an entry that
    # records the binary's key now with the old id, stamped within the margin of the change.
    fake = remembered(Fake(rt))
    fake.rewrite_in_place(script(ID_B, fake.calls))
    st = os.stat(fake.path.resolve())
    forged = (f"palladion-build-id 1 {st.st_dev} {st.st_ino} {st.st_size} {st.st_mtime_ns} {st.st_ctime_ns} "
              f"{ID_A} {fake.path.resolve()}\n")
    fake.entry.write_text(forged)
    soon = max(st.st_mtime_ns, st.st_ctime_ns) + MARGIN_NS // 2
    os.utime(fake.entry, ns=(soon, soon))
    runs = fake.runs
    assert build_id_of(fake.path) == ID_B and fake.runs == runs + 1
    # and the margin is what refused it: the same entry stamped past the margin is believed
    fake.entry.write_text(forged)
    late = max(st.st_mtime_ns, st.st_ctime_ns) + 2 * MARGIN_NS
    os.utime(fake.entry, ns=(late, late))
    assert build_id_of(fake.path) == ID_A


@pytest.mark.parametrize("how", ["upper-case id", "short id", "non-hex id", "no newline", "other magic", "other version",
                                 "other path", "other key", "empty", "garbage", "too long", "binary bytes"])
def test_a_corrupt_entry_is_a_miss_that_hashes_and_rewrites_it(rt, how):
    fake = remembered(Fake(rt))
    line = fake.entry.read_bytes()
    words = line[:-1].split(b" ", 8)
    if how == "upper-case id":
        words[7] = ID_A.upper().encode()
    elif how == "short id":
        words[7] = words[7][:63]
    elif how == "non-hex id":
        words[7] = b"g" * 64
    elif how == "other magic":
        words[0] = b"palladion-build-ix"
    elif how == "other version":
        words[1] = b"2"
    elif how == "other path":
        words[8] += b"x"
    elif how == "other key":
        words[3] = str(int(words[3]) + 1).encode()
    bad = {"no newline": line[:-1], "empty": b"", "garbage": b"not an entry\n", "too long": line[:-1] + b"x" * 9000 + b"\n",
           "binary bytes": os.urandom(200)}.get(how, b" ".join(words) + b"\n")
    fake.entry.write_bytes(bad)
    runs = fake.runs
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1
    assert fake.entry.read_bytes() == line
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1  # the rewritten entry is trusted


def test_a_binary_that_changes_while_it_is_hashed_leaves_no_entry(rt):
    fake = Fake(rt)
    fake.rewrite_in_place(script(ID_A, fake.calls, extra='echo "# changed" >> "$0"\n'))
    fake.settle()
    assert build_id_of(fake.path) == ID_A
    assert not fake.entry.exists()


def test_the_binary_hashed_is_the_one_whose_key_is_recorded(rt, monkeypatch):
    # The daemon named by a symbolic link that is switched to another binary between the
    # resolution and the run: the id must still be the resolved binary's.
    a, b = Fake(rt, "a", ID_A), Fake(rt, "b", ID_B)
    link = rt / "palladiond-link"
    link.symlink_to(a.path)
    a.settle()
    real_run = subprocess.run

    def switching_run(argv, *args, **kw):
        link.unlink()
        link.symlink_to(b.path)
        return real_run(argv, *args, **kw)

    monkeypatch.setattr(c.subprocess, "run", switching_run)
    assert build_id_of(link) == ID_A
    monkeypatch.setattr(c.subprocess, "run", real_run)
    assert build_id_of(a.path) == ID_A


def test_two_checkouts_keep_their_own_entries(rt):
    one, two = remembered(Fake(rt, "one", ID_A)), Fake(rt, "two", ID_B)
    two.settle()
    assert build_id_of(two.path) == ID_B
    assert one.entry != two.entry
    assert build_id_of(one.path) == ID_A and build_id_of(two.path) == ID_B
    assert one.runs == 1 and two.runs == 1


def test_a_symlink_to_the_binary_shares_its_entry(rt):
    fake = remembered(Fake(rt))
    link = rt / "link"
    link.symlink_to(fake.path)
    runs = fake.runs
    assert build_id_of(link) == ID_A and fake.runs == runs


def test_an_entry_another_user_could_have_written_is_not_read(rt):
    fake = remembered(Fake(rt))
    runtime = c.runtime_dir()
    runtime.chmod(0o755)
    try:
        runs = fake.runs
        assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1
    finally:
        runtime.chmod(0o700)
    # nor one reached through a symbolic link
    target = rt / "planted"
    target.write_bytes(fake.entry.read_bytes())
    fake.entry.unlink()
    fake.entry.symlink_to(target)
    runs = fake.runs
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1


def test_a_fifo_at_the_entry_is_a_miss_not_a_hang(rt):
    fake = Fake(rt)
    fake.settle()
    os.mkfifo(fake.entry)
    got: list[str] = []
    t = threading.Thread(target=lambda: got.append(build_id_of(fake.path)), daemon=True)
    t.start()
    t.join(10)
    assert got == [ID_A], "build_id_of blocked opening a FIFO at the entry's name"


def test_a_runtime_directory_that_cannot_hold_entries_only_costs_a_hash(rt, monkeypatch):
    fake = Fake(rt)
    fake.settle()
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt / "palladiond"))  # a file, not a directory
    assert build_id_of(fake.path) == ID_A and build_id_of(fake.path) == ID_A
    assert fake.runs == 2


def test_a_failed_close_of_the_entry_costs_the_entry_not_the_id(rt, monkeypatch):
    # A delayed write error surfaces at close, which has released the descriptor anyway: the id
    # still returns, the descriptor is closed once, and no temporary stays.
    import errno
    import sys

    fake = Fake(rt)
    fake.settle()
    real_close = os.close
    closed: list[int] = []

    def failing_close(fd):
        if sys._getframe(1).f_code.co_name in ("publish", "discard"):
            closed.append(fd)
            real_close(fd)
            raise OSError(errno.EIO, "delayed write error")
        real_close(fd)

    monkeypatch.setattr(c.os, "close", failing_close)
    assert build_id_of(fake.path) == ID_A
    monkeypatch.setattr(c.os, "close", real_close)
    assert len(closed) == 1
    assert not list(fake.entry.parent.glob("*.tmp.*"))
