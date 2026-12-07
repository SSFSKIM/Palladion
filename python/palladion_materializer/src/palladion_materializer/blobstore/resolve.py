"""File references from a scene script (C6-D8, root I5 "portable assets"). Standard library only.

``resolve_asset`` is the one function the SDK calls for a file reference. A path
inside the project is put into the local store and returned by hash; a path outside
it resolves only through an import entry whose blob is the file's content, and
otherwise raises ``ASSET_NOT_IMPORTED`` at build time, because that scene would not
render on a second machine.
"""

from __future__ import annotations

import hashlib
import os
from pathlib import Path

from ..codes import ASSET_NOT_IMPORTED, MaterializerError
from ..formats.lockfile import Lock
from .local import _CHUNK, BlobStore


def _digest(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(_CHUNK), b""):
            h.update(chunk)
    return "sha256:" + h.hexdigest()


def resolve_asset(
    path: str | os.PathLike[str],
    project_root: str | os.PathLike[str],
    lock: Lock | None,
    store: BlobStore | None = None,
) -> str:
    """The blob id of a file a scene reads.

    Outside the project, the import entries are consulted first: with none, or with
    none that matches, the reference raises ``ASSET_NOT_IMPORTED`` (whether or not the
    file exists here). A file present here matches an entry by its content; a file
    absent here (a second machine) matches the one entry imported from a file of that
    name.
    """
    store = store or BlobStore.default()
    p = Path(path).resolve()
    root = Path(project_root).resolve()
    if p == root or root in p.parents:
        return store.put_file(p)
    imports = list(lock.imports.values()) if lock else []
    match = None
    if imports:
        if p.is_file():
            content = _digest(p)
            match = next((e["blob"] for e in imports if e["blob"] == content), None)
            if match is not None and not store.has(match):
                store.put_file(p, expect=match)
        else:
            named = {e["blob"] for e in imports if e["source_name"] == p.name}
            match = named.pop() if len(named) == 1 else None
    if match is None:
        raise MaterializerError(
            ASSET_NOT_IMPORTED,
            f"{p} is outside the project {root} and no import entry holds it; "
            f"run `palladion-materializer import {p}` first",
            str(p),
        )
    return match
