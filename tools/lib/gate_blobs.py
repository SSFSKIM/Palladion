"""Blobs a gate job reads, named by a manifest (C1 FD2).

Test data that may not be committed (third-party or owner-derived) lives in C6's
content-addressed blob store, layout `<root>/sha256/<2 hex>/<64 hex>`, root
`$PALLADION_BLOB_ROOT`, else `$PALLADION_HOME/blobs`, else
`~/.local/share/palladion/blobs`. A job entry names a manifest:

  blobs = "ci/blobs/<name>.json"

  {"format": "palladion.gate-blobs/1",
   "blobs": [{"name": "<one path segment>", "blob": "sha256:<64 hex>", "size": <bytes>}]}

Before the job runs on a host, the gate makes every named blob present in that
host's store and checks its size and hash there, then the job reads
`$PALLADION_GATE_BLOBS/<name>` (a link into the store). A blob the host lacks is
streamed from this machine's store over ssh into `<root>/tmp/gate-<hex>.part`,
which a later run resumes from, and is renamed into place only once its bytes hash
to its id. A blob missing from this machine's store fails the job before anything
is sent. Stale partial transfers (untouched for a week) are removed by the next
transfer to that host; blobs stay in the stores, which are content-addressed.

Outside the gate, on this machine, a job's command runs with its blobs as

  tools/gate blobs run <manifest> '<the job's command>'

`tools/gate blobs add <manifest> <name> <file>` stores a file and writes its entry.
"""

from __future__ import annotations

import fcntl
import hashlib
import shutil
import json
import os
import re
import sys
import tempfile
import time
from pathlib import Path

FORMAT = "palladion.gate-blobs/1"
BLOB_RE = re.compile(r"^sha256:[0-9a-f]{64}$")
CHUNK = 1 << 20
PART_DAYS = 7
RETRY = 75  # receive: the partial file is not the length the sender resumed from


class BlobError(Exception):
    pass


# ------------------------------------------------------------------ the manifest

def check_path(rel: object) -> str:
    """A manifest path from a job entry: repository-relative, inside the repository."""
    if not isinstance(rel, str) or not rel or rel.startswith("/") or ".." in Path(rel).parts:
        raise BlobError(f"blobs must be a repository-relative path, not {rel!r}")
    return rel


def manifest_path(root: Path, rel: str) -> Path:
    """The manifest's file, which must be inside the repository even through links."""
    path = root / check_path(rel)
    if not path.resolve().is_relative_to(root.resolve()):
        raise BlobError(f"{rel} resolves outside the repository")
    return path


def load_manifest(root: Path, rel: str) -> list[dict]:
    try:
        data = json.loads(manifest_path(root, rel).read_text())
    except (OSError, ValueError) as e:
        raise BlobError(f"{rel}: {e}")
    return parse_manifest(data, rel)


def parse_manifest(data, rel: str) -> list[dict]:
    if not isinstance(data, dict) or set(data) != {"format", "blobs"} or data["format"] != FORMAT:
        raise BlobError(f"{rel}: expected {{\"format\": \"{FORMAT}\", \"blobs\": [...]}}")
    if not isinstance(data["blobs"], list):
        raise BlobError(f"{rel}: blobs is a list")
    seen: set[str] = set()
    for b in data["blobs"]:
        if not isinstance(b, dict) or set(b) != {"name", "blob", "size"}:
            raise BlobError(f"{rel}: each blob is {{name, blob, size}}, not {b!r}")
        name = b["name"]
        if not isinstance(name, str) or name in ("", ".", "..") or "/" in name or "\0" in name:
            raise BlobError(f"{rel}: a blob name is one path segment, not {name!r}")
        if name in seen:
            raise BlobError(f"{rel}: the name {name!r} appears twice")
        seen.add(name)
        if not isinstance(b["blob"], str) or not BLOB_RE.match(b["blob"]):
            raise BlobError(f"{rel}: {name}: blob is sha256:<64 lowercase hex>, not {b['blob']!r}")
        if type(b["size"]) is not int or b["size"] < 0:
            raise BlobError(f"{rel}: {name}: size is a byte count, not {b['size']!r}")
    return data["blobs"]


# ------------------------------------------------------------------ the store (C6's)

def local_store(root: Path):
    """This machine's blob store, through C6's standard-library half of it."""
    src = str(root / "python/palladion_materializer/src")
    if src not in sys.path:
        sys.path.insert(0, src)
    from palladion_materializer.blobstore.local import BlobStore, blob_root

    return BlobStore(blob_root().absolute())  # links into it must not depend on a working directory


def hex_of(blob: str) -> str:
    if not BLOB_RE.match(blob):
        raise BlobError(f"not a blob id: {blob!r}")
    return blob[len("sha256:"):]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(CHUNK), b""):
            h.update(chunk)
    return h.hexdigest()


def problem(store, blob: str, size: int, *, digest: bool = True) -> str | None:
    """Why the store's copy of a blob is unusable, or None when it is present and right."""
    p = store.path(blob)
    if not p.is_file():
        return "missing"
    if p.stat().st_size != size:
        return f"is {p.stat().st_size} bytes, not {size}"
    if digest and sha256_file(p) != hex_of(blob):
        return "does not hash to its id"
    return None


def prepare(store, root: Path, rel: str, manifest: list[dict], dest: Path, where: str) -> Path:
    """Check every blob of a manifest in this host's store, then link them by name into dest."""
    bad = []
    for b in manifest:
        why = problem(store, b["blob"], b["size"])
        if why:
            bad.append(f"{b['name']} ({b['blob']}) {why}")
    if bad:
        raise BlobError(f"blobs named by {rel} are not usable in {where} ({store.root}): " + "; ".join(bad))
    dest.mkdir(parents=True, exist_ok=True)
    for old in dest.iterdir():
        if old.is_symlink():
            old.unlink()
    for b in manifest:
        (dest / b["name"]).symlink_to(store.path(b["blob"]))
    return dest


# ------------------------------------------------------------------ the remote half

def _tmp(store) -> Path:
    d = store.root / "tmp"
    d.mkdir(parents=True, exist_ok=True)
    return d


def status(store, items: list[tuple[str, int]]) -> dict:
    """Which blobs this host has, checked by size and hash, and how much of each
    missing one an earlier transfer left behind."""
    tmp = _tmp(store)
    cutoff = time.time() - PART_DAYS * 86400
    for part in tmp.glob("gate-*.part"):  # lock files stay: unlinking one would split its lock
        with open(part.with_suffix(".lock"), "a") as lock:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                continue  # a transfer holds it
            try:
                if part.stat().st_mtime < cutoff:
                    part.unlink()
            except OSError:
                pass
    out = {}
    for blob, size in items:
        out[blob] = {"problem": problem(store, blob, size), "partial": _size(tmp / f"gate-{hex_of(blob)}.part")}
    return {"root": str(store.root), "blobs": out}


def _size(p: Path) -> int:
    try:
        return p.stat().st_size
    except FileNotFoundError:  # absent, or promoted into the store a moment ago
        return 0


def receive(store, blob: str, size: int, offset: int, stream) -> tuple[int, str]:
    """Append stdin to the blob's partial file from `offset`; once it holds `size`
    bytes hashing to the id, rename it into the store (C6: blobs appear only by
    rename, mode 0444). Concurrent senders of one blob take turns on a lock."""
    from palladion_materializer.durable import fsync_dir, full_fsync, make_dirs

    hx = hex_of(blob)
    tmp = _tmp(store)
    part = tmp / f"gate-{hx}.part"
    with open(tmp / f"gate-{hx}.lock", "a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if problem(store, blob, size) is None:
            return 0, "already present"
        have = _size(part)
        if have > size:  # cannot be a prefix: start again (a sender offers 0 for it)
            part.unlink()
            have = 0
        if have != offset:  # another transfer moved it on, or reset it, since the sender looked
            return RETRY, f"the partial file holds {have} bytes, not the {offset} the sender resumed from"
        if part.exists():
            os.chmod(part, 0o644)  # a receiver that died between chmod and rename left it read-only
        with open(part, "ab") as f:
            while True:
                chunk = stream.read(CHUNK)
                if not chunk:
                    break
                f.write(chunk)
            f.flush()
            full_fsync(f.fileno())
        got = part.stat().st_size
        if got < size:
            return 1, f"received {got} of {size} bytes; the next transfer resumes"
        if got > size or sha256_file(part) != hx:
            part.unlink()
            return 1, "the received bytes do not hash to the blob's id (the sender's copy may be corrupt)"
        os.chmod(part, 0o444)
        final = store.path(blob)
        make_dirs(final.parent)
        os.replace(part, final)
        for d in (final.parent, final.parent.parent, store.root):
            fsync_dir(d)
        return 0, "stored"


# ------------------------------------------------------------------ this machine's commands

def run_with(root: Path, rel: str, command: str) -> int:
    """Run a job's command here, from the repository root inside tools/env, with
    the manifest's blobs from this machine's store at $PALLADION_GATE_BLOBS (a
    directory private to this call). Nothing runs when a blob is unusable."""
    import subprocess

    manifest = load_manifest(root, rel)
    base = Path.home() / ".local/share/palladion-gate/blobs"
    base.mkdir(parents=True, exist_ok=True)
    links = Path(tempfile.mkdtemp(prefix="run-", dir=base))
    try:
        prepare(local_store(root), root, rel, manifest, links, "this machine's blob store")
        env = dict(os.environ, PALLADION_GATE_BLOBS=str(links))
        return subprocess.run([str(root / "tools/env"), "bash", "-o", "pipefail", "-ec", command], cwd=root,
                              env=env).returncode
    finally:
        shutil.rmtree(links, ignore_errors=True)


def add(root: Path, rel: str, name: str, file: Path) -> dict:
    """Store a file in this machine's store and write its entry into the manifest."""
    path = manifest_path(root, rel)
    blobs = load_manifest(root, rel) if path.exists() else []
    entry = {"name": name, "blob": "sha256:" + sha256_file(file), "size": file.stat().st_size}
    data = {"format": FORMAT, "blobs": [b for b in blobs if b["name"] != name] + [entry]}
    parse_manifest(data, rel)  # refuse before anything changes
    local_store(root).put_file(file, expect=entry["blob"])
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=".manifest-")
    with os.fdopen(fd, "w") as f:
        f.write(json.dumps(data, indent=2) + "\n")
    os.replace(tmp, path)
    return entry
