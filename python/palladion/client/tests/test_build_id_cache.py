"""The remembered build id (client.py, after build_id_of): every way an entry can go stale ends
in a fresh hash, and an entry is written and trusted only by the rule stated there.

A fake palladiond, a shell script, prints its id and counts its runs, so a hash is a run. An
entry's own mtime stands for when it was written; a test that needs the binary to be settled
(changed longer than the margin before the entry) moves the entry's mtime forward, since the
binary's ctime cannot be moved back."""

from __future__ import annotations

import os
import shutil
import tempfile
import time
from pathlib import Path

import pytest

from palladion.client import client as c
from palladion.client import build_id_of

ID_A = "a" * 64
ID_B = "b" * 64


def script(id_: str, calls: Path, extra: str = "") -> bytes:
    return f'#!/bin/sh\necho run >> "{calls}"\n{extra}printf "%s\\n" {id_}\n'.encode()


@pytest.fixture
def rt(monkeypatch):
    # under /tmp, not pytest's tmp_path: the runtime directory's real path stays short and plain
    base = Path(tempfile.mkdtemp(prefix="pld-bid-", dir="/tmp"))
    directory = base / "rt"
    directory.mkdir(mode=0o700)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(directory))
    try:
        yield base
    finally:
        shutil.rmtree(base, ignore_errors=True)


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

    def settle(self) -> None:
        """Moves the entry's write past the margin after the binary's last change."""
        far = time.time_ns() + 10 * c.RACY_MARGIN_NS
        os.utime(self.entry, ns=(far, far))

    def rewrite_in_place(self, data: bytes) -> None:
        with open(self.path, "r+b") as f:
            f.truncate(0)
            f.write(data)


def remembered(fake: Fake) -> Fake:
    """A fake whose id is remembered and trusted: one run, then hits."""
    assert build_id_of(fake.path) == ID_A
    fake.settle()
    runs = fake.runs
    assert build_id_of(fake.path) == ID_A and fake.runs == runs
    return fake


def test_the_entry_name_is_fnv1a_64_of_the_resolved_path():
    # the native client computes the same name (cpp/daemon/cli/src/client.cpp, build_id_entry)
    assert c._entry_path(Path("a"), Path("/d")).name == "build-id-af63dc4c8601ec8c"
    assert c._entry_path(Path("foobar"), Path("/d")).name == "build-id-85944171f73967e8"


def test_an_id_is_trusted_only_once_the_binary_settled_before_the_entry(rt):
    fake = Fake(rt)
    assert build_id_of(fake.path) == ID_A and fake.runs == 1
    line = fake.entry.read_text()
    st = os.stat(fake.path.resolve())
    assert line == (f"palladion-build-id 1 {st.st_dev} {st.st_ino} {st.st_size} {st.st_mtime_ns} {st.st_ctime_ns} "
                    f"{ID_A} {fake.path.resolve()}\n")
    assert fake.entry.stat().st_mode & 0o777 == 0o600
    # just written: within the margin of the entry, so hashed again (and the entry rewritten)
    assert build_id_of(fake.path) == ID_A and fake.runs == 2
    fake.settle()
    for _ in range(3):
        assert build_id_of(fake.path) == ID_A
    assert fake.runs == 2


def test_a_rebuild_in_place_is_hashed_again(rt):
    fake = remembered(Fake(rt))
    inode = fake.path.stat().st_ino
    fake.rewrite_in_place(script(ID_B, fake.calls))
    assert fake.path.stat().st_ino == inode
    assert build_id_of(fake.path) == ID_B


def test_a_copy_over_the_binary_with_its_times_put_back_is_hashed_again(rt):
    fake = remembered(Fake(rt))
    before = fake.path.stat()
    other = rt / "other"
    other.write_bytes(script(ID_B, fake.calls).replace(b"run", b"rum"))  # same size, other bytes
    assert other.stat().st_size == before.st_size
    shutil.copyfile(other, fake.path)  # into the same inode
    os.utime(fake.path, ns=(before.st_atime_ns, before.st_mtime_ns))
    after = fake.path.stat()
    assert (after.st_ino, after.st_size, after.st_mtime_ns) == (before.st_ino, before.st_size, before.st_mtime_ns)
    assert build_id_of(fake.path) == ID_B


def test_a_change_inside_one_timestamp_tick_of_the_hash_is_not_trusted(rt):
    # The case the margin exists for: a write to the binary that leaves its key as the hash read
    # it (same tick). Stand-in: the entry records the binary's key now with the old id, written
    # right after the change, as a hash finishing in that tick would have.
    fake = remembered(Fake(rt))
    fake.rewrite_in_place(script(ID_B, fake.calls))
    st = os.stat(fake.path.resolve())
    forged = (f"palladion-build-id 1 {st.st_dev} {st.st_ino} {st.st_size} {st.st_mtime_ns} {st.st_ctime_ns} "
              f"{ID_A} {fake.path.resolve()}\n")
    fake.entry.write_text(forged)
    soon = st.st_ctime_ns + 1_000_000
    os.utime(fake.entry, ns=(soon, soon))
    runs = fake.runs
    assert build_id_of(fake.path) == ID_B and fake.runs == runs + 1
    # and the margin is what refused it: the same entry written later would be believed
    fake.entry.write_text(forged)
    fake.settle()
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
    fake.settle()
    runs = fake.runs
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1
    assert fake.entry.read_bytes() == line
    fake.settle()
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1  # the rewritten entry is trusted


def test_a_binary_that_changes_while_it_is_hashed_leaves_no_entry(rt):
    fake = Fake(rt)
    fake.rewrite_in_place(script(ID_A, fake.calls, extra='echo "# changed" >> "$0"\n'))
    assert build_id_of(fake.path) == ID_A
    assert not fake.entry.exists()


def test_two_checkouts_keep_their_own_entries(rt):
    one, two = Fake(rt, "one", ID_A), Fake(rt, "two", ID_B)
    assert build_id_of(one.path) == ID_A and build_id_of(two.path) == ID_B
    assert one.entry != two.entry
    one.settle(), two.settle()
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
    os.utime(target, ns=(fake.entry.stat().st_mtime_ns,) * 2)
    fake.entry.unlink()
    fake.entry.symlink_to(target)
    runs = fake.runs
    assert build_id_of(fake.path) == ID_A and fake.runs == runs + 1


def test_a_runtime_directory_that_cannot_hold_entries_only_costs_a_hash(rt, monkeypatch):
    fake = Fake(rt)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt / "palladiond"))  # a file, not a directory
    assert build_id_of(fake.path) == ID_A and build_id_of(fake.path) == ID_A
    assert fake.runs == 2
