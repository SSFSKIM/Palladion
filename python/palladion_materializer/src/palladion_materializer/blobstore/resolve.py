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


def source_key(path: str | os.PathLike[str], lock_path: str | os.PathLike[str]) -> str:
    """The machine-neutral form an import records for an outside file, holding no home directory.

    A file under the home directory, read from a scene that is not under it, is
    ``~/<path below home>``; otherwise the path relative to the scene's directory (the
    lock directory's parent), e.g. ``../shared/x.png``, which then shares any home
    prefix with the scene or lies outside the home. The lookup at build time computes
    the same form on the current machine.
    """
    p = Path(os.path.expanduser(os.fspath(path))).resolve()
    scene = Path(lock_path).resolve().parent
    home = Path(os.path.expanduser("~")).resolve()
    if home in p.parents and not (scene == home or home in scene.parents):
        return "~/" + p.relative_to(home).as_posix()
    return Path(os.path.relpath(p, scene)).as_posix()


def resolve_asset(
    path: str | os.PathLike[str],
    project_root: str | os.PathLike[str],
    lock: Lock | None,
    store: BlobStore | None = None,
) -> str:
    """The blob id of a file a scene reads.

    Outside the project the reference resolves only through an import entry, and
    otherwise raises ``ASSET_NOT_IMPORTED`` (whether or not the file exists here). A
    file present here matches an entry by its content. A file absent here (another
    machine) matches only the entry whose recorded source (``source_key``, relative to
    the scene's directory) is this path's; ``resolve_import`` looks one up by its
    logical name.
    """
    store = store or BlobStore.default()
    given = os.fspath(path)
    p = Path(os.path.expanduser(given)).resolve()
    root = Path(project_root).resolve()
    if p == root or root in p.parents:
        return store.put_file(p)
    imports = list(lock.imports.values()) if lock else []
    match = None
    if p.is_file():
        content = _digest(p)
        match = next((e["blob"] for e in imports if e["blob"] == content), None)
        if match is not None and not store.has(match):
            store.put_file(p, expect=match)
    else:
        key = source_key(given, lock.path) if lock else None
        named = {e["blob"] for e in imports if e["source_name"] == key}
        match = named.pop() if len(named) == 1 else None
    if match is None:
        raise MaterializerError(
            ASSET_NOT_IMPORTED,
            f"{given} is outside the project {root} and no import entry holds it; "
            f"run `palladion-materializer import {given}` first, or name the import by its logical name",
            given,
        )
    return match


def resolve_import(name: str, lock: Lock | None) -> str:
    """The blob id of the import entry ``imports/<name>.json``; ``ASSET_NOT_IMPORTED`` when there is none."""
    entry = lock.imports.get(name) if lock else None
    if entry is None:
        raise MaterializerError(ASSET_NOT_IMPORTED, f"no import named {name}; run `palladion-materializer import <file> --as {name}`", name)
    return entry["blob"]
