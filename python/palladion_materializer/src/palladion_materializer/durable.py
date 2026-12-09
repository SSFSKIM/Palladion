"""Durable file-system primitives (standard library only).

A write is durable when its bytes are on stable storage and every directory entry
leading to it is too: the file is flushed, renamed into place, and each directory
that gained an entry is flushed. On macOS ``fsync`` does not reach stable storage;
``F_FULLFSYNC`` does.
"""

from __future__ import annotations

import errno
import fcntl
import os
import tempfile
from pathlib import Path

_UNSUPPORTED = frozenset({errno.EINVAL, errno.ENOTSUP, errno.EOPNOTSUPP, errno.ENOTTY})


def full_fsync(fd: int) -> None:
    """Flush ``fd`` to stable storage: ``F_FULLFSYNC`` where it exists.

    Falls back to ``fsync`` only when the file system does not support
    ``F_FULLFSYNC``; any other failure (an I/O error) propagates.
    """
    full = getattr(fcntl, "F_FULLFSYNC", None)
    if full is not None:
        try:
            fcntl.fcntl(fd, full)
            return
        except OSError as e:
            if e.errno not in _UNSUPPORTED:
                raise
    os.fsync(fd)


def fsync_dir(path: str | os.PathLike[str]) -> None:
    fd = os.open(path, os.O_RDONLY)
    try:
        full_fsync(fd)
    finally:
        os.close(fd)


def make_dirs(d: str | os.PathLike[str]) -> None:
    """Create ``d`` and any missing ancestors, flushing the parent of each one created.

    A directory that already exists may have been created by another process that has
    not flushed its parent yet, so existence proves nothing about durability: callers
    that need a known chain durable flush it with ``fsync_chain`` after their write.
    """
    d = Path(d)
    missing = []
    while not d.is_dir():
        missing.append(d)
        d = d.parent
    for m in reversed(missing):
        try:
            m.mkdir()
        except FileExistsError:
            if not m.is_dir():
                raise
            continue
        fsync_dir(m.parent)


def fsync_chain(start: str | os.PathLike[str], top: str | os.PathLike[str]) -> None:
    """Flush every directory from ``start`` up to and including ``top``, then ``top``'s parent.

    After a rename into ``start``, this makes the new entry reachable from ``top``'s
    parent even when intermediate directories were made by a concurrent writer.
    """
    d, top = Path(start), Path(top)
    if d != top and top not in d.parents:
        raise ValueError(f"{d} is not inside {top}")
    while True:
        fsync_dir(d)
        if d == top:
            break
        d = d.parent
    fsync_dir(top.parent)


def write_atomic(
    path: str | os.PathLike[str],
    data: bytes,
    mode: int = 0o644,
    *,
    durable_from: str | os.PathLike[str] | None = None,
    after_rename: str | None = None,
) -> None:
    """Write ``data`` to ``path`` durably: flushed temporary file, rename, flushed directories.

    With ``durable_from`` (an ancestor directory of ``path``), every directory from
    ``path``'s parent up to it, and its parent, is flushed after the rename; otherwise
    ``path``'s parent and any directory this call created. ``after_rename`` names a
    fault point between the rename and the directory flush (tests of that window).
    """
    path = Path(path)
    make_dirs(path.parent)
    fd, tmp = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fchmod(f.fileno(), mode)
            full_fsync(f.fileno())
        os.replace(tmp, path)
        if after_rename is not None:
            from . import faults

            faults.point(after_rename)
    except BaseException:
        try:
            os.unlink(tmp)
        except FileNotFoundError:
            pass
        raise
    if durable_from is None:
        fsync_dir(path.parent)
    else:
        fsync_chain(path.parent, durable_from)


def write_new(
    path: str | os.PathLike[str],
    data: bytes,
    mode: int = 0o644,
    *,
    durable_from: str | os.PathLike[str] | None = None,
) -> bool:
    """Create ``path`` holding ``data`` durably, only if no entry of that name exists.

    The flushed temporary file is hard-linked to ``path``, which fails when the name is
    taken: of concurrent writers exactly one creates it, and a reader never sees it
    partly written. Returns ``False``, writing nothing, when ``path`` already exists; the
    name is durable on return either way.
    Directories are flushed as by ``write_atomic``.
    """
    path = Path(path)
    make_dirs(path.parent)
    fd, tmp = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fchmod(f.fileno(), mode)
            full_fsync(f.fileno())
        try:
            os.link(tmp, path, follow_symlinks=False)
            created = True
        except FileExistsError:
            created = False
    finally:
        os.unlink(tmp)
    # Also when the name was taken: the caller is about to rely on the entry that stands,
    # whose writer may not have flushed its link yet.
    if durable_from is None:
        fsync_dir(path.parent)
    else:
        fsync_chain(path.parent, durable_from)
    return created
