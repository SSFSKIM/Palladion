"""The one compare-and-write path for a lock entry file (C6-D7, C6-D9).

Every write of ``assets/<id>.json`` — locking an attempt, adopting a locked one,
accepting a re-pin — comes here with the bytes to write and the digest of the
file it expects to replace (``None``: absent). Under an exclusive ``flock`` on the
lock directory's ``lock.json``, which serializes every writer of that directory, it
checks the header names the same project and scene, then:

- the file already holds these bytes → it is flushed (file, then every directory
  up to the lock directory and its parent: a rename can be on disk before its
  directory is) and the write counts as done;
- the file holds the expected predecessor → the bytes are written atomically;
- anything else (another binding, or no lock directory) → nothing is touched.
"""

from __future__ import annotations

import fcntl
import os
from dataclasses import dataclass
from pathlib import Path

from . import faults
from .durable import fsync_chain, full_fsync, write_atomic
from .formats.jsonio import loads
from .formats.lockfile import LockDirectory, validate_entry
from .formats.manifest import sha256_id

DONE = "done"  # the file holds the entry (written now, or found and flushed)
CONFLICT = "conflict"  # the file holds neither the entry nor the expected predecessor
MISSING = "missing"  # no lock directory for this project and scene at the target


@dataclass(frozen=True)
class Result:
    status: str
    written: bool = False
    message: str = ""


def digest(path: Path) -> str | None:
    try:
        return sha256_id(path.read_bytes())
    except FileNotFoundError:
        return None


def _flush(path: Path, top: Path) -> None:
    fd = os.open(path, os.O_RDONLY)
    try:
        full_fsync(fd)
    finally:
        os.close(fd)
    fsync_chain(path.parent, top)


def write_entry(
    lock_dir: str | os.PathLike[str],
    project: str,
    scene: str,
    asset: str,
    data: bytes,
    expect: str | None,
    *,
    create: bool = False,
) -> Result:
    """Compare and write one entry; ``create`` makes a missing lock directory (an explicit approval)."""
    lock = LockDirectory(lock_dir)
    if create:
        LockDirectory.create(lock.path, project, scene)
    if not lock.header_path.is_file():
        return Result(MISSING, message=f"{lock.path} has no lock.json")
    header = lock.header()
    if (header["project"], header["scene"]) != (project, scene):
        return Result(MISSING, message=f"{lock.path} is the lock directory of {header['project']}/{header['scene']}")
    validate_entry(loads(data, "LOCK_INVALID"))
    path = lock.asset_path(asset)
    with open(lock.header_path, "rb") as guard:
        fcntl.flock(guard, fcntl.LOCK_EX)
        current = digest(path)
        if current == sha256_id(data):
            _flush(path, lock.path)
            return Result(DONE)
        if current != expect:
            return Result(CONFLICT, message=f"{path} holds another binding")
        write_atomic(path, data, durable_from=lock.path, after_rename="lockfile:after-rename")
        faults.point("lockfile:after-write")
        return Result(DONE, written=True)
