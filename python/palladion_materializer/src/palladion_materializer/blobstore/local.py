"""The local blob store: ``<root>/sha256/<2 hex>/<64 hex>``, mode 0444, never modified.

A blob appears only by atomic rename of a fully written and flushed temporary file
from ``<root>/tmp/``; a corrupt blob is replaced by rename, never repaired in
place, because the daemon maps blobs read-only (a put of bytes already stored may
rename over the old file, so a blob's inode may change while its bytes never do).

Root (``blob_root``; the native binary ports this rule): ``--blob-root`` where a tool
takes one, else ``$PALLADION_BLOB_ROOT``, else ``$PALLADION_HOME/blobs``, with
``PALLADION_HOME`` defaulting to ``$XDG_DATA_HOME/palladion``, else
``~/.local/share/palladion``. A variable that is set but empty counts as unset, and
``~`` is ``os.path.expanduser("~")``: ``$HOME``, else the password database's entry.
"""

from __future__ import annotations

import hashlib
import os
import sys
import tempfile
import time
from pathlib import Path
from typing import BinaryIO, Mapping

from ..codes import LOCK_BLOB_MISMATCH, LOCK_BLOB_MISSING, MaterializerError
from ..durable import fsync_dir, full_fsync, make_dirs
from ..formats._check import BLOB_ID_RE

_CHUNK = 1 << 20
_FLUSHED = 60  # seconds: `put_stream` flushes a blob within a moment of giving it its name


def default_home(env: Mapping[str, str] | None = None) -> Path:
    env = os.environ if env is None else env
    if env.get("PALLADION_HOME"):
        return Path(env["PALLADION_HOME"])
    data = env.get("XDG_DATA_HOME") or os.path.join(os.path.expanduser("~"), ".local", "share")
    return Path(data) / "palladion"


def blob_root(blob_root: str | os.PathLike[str] | None = None, env: Mapping[str, str] | None = None) -> Path:
    if blob_root is not None:
        return Path(blob_root)
    env = os.environ if env is None else env
    if env.get("PALLADION_BLOB_ROOT"):
        return Path(env["PALLADION_BLOB_ROOT"])
    return default_home(env) / "blobs"


def _hex(blob_id: str) -> str:
    if not isinstance(blob_id, str) or not BLOB_ID_RE.fullmatch(blob_id):
        raise ValueError(f"not a blob id: {blob_id!r}")
    return blob_id[len("sha256:"):]


def _digest(f: BinaryIO) -> str:
    h = hashlib.sha256()
    for chunk in iter(lambda: f.read(_CHUNK), b""):
        h.update(chunk)
    return h.hexdigest()


def _begun(tmp_dir: Path, like: str | os.PathLike[str] | None) -> tuple[int, str, bool]:
    """A new file to write a blob into, open for reading too, its path, and whether it has the blocks of the file at `like` already, which
    both share until one of them is written to."""
    if like is not None and sys.platform == "darwin":
        import ctypes

        tmp = os.path.join(tmp_dir, f"put-{os.getpid()}-{os.urandom(6).hex()}")
        if ctypes.CDLL(None).clonefile(os.fsencode(like), os.fsencode(tmp), 0) == 0:
            os.chmod(tmp, 0o600)
            return os.open(tmp, os.O_RDWR), tmp, True
    fd, tmp = tempfile.mkstemp(prefix="put-", dir=tmp_dir)
    if like is not None and sys.platform == "linux":
        import fcntl

        try:
            with open(like, "rb") as f:
                fcntl.ioctl(fd, 0x40049409, f.fileno())  # FICLONE
            return fd, tmp, True
        except OSError:
            pass
    return fd, tmp, False


class BlobStore:
    def __init__(self, root: str | os.PathLike[str]):
        self.root = Path(root)

    @classmethod
    def default(cls, blob_root_arg: str | os.PathLike[str] | None = None) -> "BlobStore":
        return cls(blob_root(blob_root_arg))

    def path(self, blob_id: str) -> Path:
        hx = _hex(blob_id)
        return self.root / "sha256" / hx[:2] / hx

    def has(self, blob_id: str) -> bool:
        return self.path(blob_id).is_file()

    def get(self, blob_id: str) -> Path:
        """The path of a local blob; ``LOCK_BLOB_MISSING`` if it is not in the store."""
        p = self.path(blob_id)
        if not p.is_file():
            raise MaterializerError(LOCK_BLOB_MISSING, f"{blob_id} is not in the blob store", str(self.root))
        return p

    def check(self, blob_id: str, *, size: int | None = None, digest: bool = False) -> Path:
        """Existence, then size if given, then the full digest if asked.

        The SDK's binding status asks for existence and size only. The digest is
        checked when a blob enters a store (``put_stream`` hashes what it writes, and
        ``expect`` holds it to an id), by ``lock verify``, and by the daemon's build
        when it closes a package (C6-D8).
        """
        p = self.get(blob_id)
        if size is not None and p.stat().st_size != size:
            raise MaterializerError(
                LOCK_BLOB_MISMATCH, f"{blob_id} is {p.stat().st_size} bytes, expected {size}", str(p)
            )
        if digest and not self.verify(blob_id):
            raise MaterializerError(LOCK_BLOB_MISMATCH, f"{blob_id} does not match its digest", str(p))
        return p

    def verify(self, blob_id: str) -> bool:
        """True when the blob is present and its bytes hash to its id."""
        p = self.path(blob_id)
        if not p.is_file():
            return False
        with open(p, "rb") as f:
            return _digest(f) == _hex(blob_id)

    def put_bytes(self, data: bytes, *, expect: str | None = None, like: str | os.PathLike[str] | None = None) -> str:
        """`put_stream` of bytes. `like`: a file that is expected to have the same: a disk that can do so (APFS, btrfs, XFS) gives the
        blob that file's blocks instead of a second copy, and what is written to either later is its own."""
        import io

        return self.put_stream(io.BytesIO(data), expect=expect, like=like)

    def put_file(self, path: str | os.PathLike[str], *, expect: str | None = None) -> str:
        """`put_stream` of a file. A script names its files at every run, so one that is here already, whole and since long
        enough that whoever put it has flushed it, is only looked at: each flush of a write takes milliseconds."""
        with open(path, "rb") as f:
            if not f.seekable():  # a pipe
                return self.put_stream(f, expect=expect)
            blob_id = "sha256:" + _digest(f)
            if expect in (None, blob_id):
                try:
                    s = self.path(blob_id).stat()
                    if time.time() - s.st_ctime > _FLUSHED and not s.st_mode & 0o222 and self.verify(blob_id):
                        return blob_id
                except OSError:
                    pass
            f.seek(0)
            return self.put_stream(f, expect=expect)

    def put_stream(self, stream: BinaryIO, *, expect: str | None = None, like: str | os.PathLike[str] | None = None) -> str:
        """Store the stream's bytes and return their id.

        With ``expect``, bytes that hash otherwise are discarded and raise
        ``LOCK_BLOB_MISMATCH`` before anything is renamed into the store.
        """
        tmp_dir = self.root / "tmp"
        make_dirs(tmp_dir)
        fd, tmp, shares = _begun(tmp_dir, like)
        try:
            h, size = hashlib.sha256(), 0
            with os.fdopen(fd, "r+b") as f:
                for chunk in iter(lambda: stream.read(_CHUNK), b""):
                    h.update(chunk)
                    if shares and f.read(len(chunk)) != chunk:  # the file is another by now
                        shares = False
                        f.seek(size)
                        f.truncate(size)
                    if not shares:
                        f.write(chunk)
                    size += len(chunk)
                if shares:
                    f.truncate(size)
                f.flush()
                os.fchmod(f.fileno(), 0o444)
                full_fsync(f.fileno())
            blob_id = "sha256:" + h.hexdigest()
            if expect is not None and blob_id != expect:
                raise MaterializerError(LOCK_BLOB_MISMATCH, f"bytes hash to {blob_id}, expected {expect}")
            final = self.path(blob_id)
            make_dirs(final.parent)
            os.replace(tmp, final)
        except BaseException:
            try:
                os.unlink(tmp)
            except FileNotFoundError:
                pass
            raise
        # Shard, sha256/ and the root: any of them may have been made by a concurrent
        # writer that has not flushed it yet, so success implies reachability only
        # once all three are flushed.
        for d in (final.parent, final.parent.parent, self.root):
            fsync_dir(d)
        return blob_id
