"""The list of files ``palladion.files/1``: how one entry names one blob where its result is several files.

The list is itself a blob, in canonical JSON, so ``approval.blob == blob``, adoption and receipts are as for one file,
and two versions of an asset share the files that didn't change. An entry's ``media.container`` says ``files`` when its
blob is a list. Whoever needs an asset whole (hydrate, verify, push, export) takes ``whole``; whoever takes one file of
it takes ``main``. Standard library only.
"""

from __future__ import annotations

import os
import re
import shutil
from pathlib import Path
from typing import Any, Iterable, Mapping, Protocol

from ..codes import LOCK_INVALID
from ._check import Checker
from .jsonio import JsonFormatError, canonical_bytes, dumps, loads

FORMAT = "palladion.files/1"
CONTAINER = "files"  # ``media.container`` of an entry whose blob is a list
ROLES = ("model", "map", "card", "rig", "cloth", "licence")  # known now; a reader passes over others
MOST = 1 << 26  # bytes of a list: far more than any asset's, and a bound on what is parsed
_ROW = ("blob", "media_type", "path", "role", "size")
_STEP = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9 ._+-]*$")


def _path(ck: Checker, value: Any, where: str) -> str:
    """A relative path that means the same file on every system: plain steps, no ``..``."""
    ck.string(value, where)
    if len(value) > 400 or any(not _STEP.fullmatch(s) or s[-1] in " ." for s in value.split("/")):
        raise ck.fail(where, f"{value!r} is not a relative path of plain names ([A-Za-z0-9 ._+-], no '..')")
    return value


def validate_files(doc: Any, *, file: str | None = None) -> dict:
    ck = Checker(LOCK_INVALID, file)
    try:
        dumps(doc)
    except JsonFormatError as e:
        raise ck.fail(e.where, e.message) from None
    ck.obj(doc, "$", required=("format", "main", "files"))
    if doc["format"] != FORMAT:
        raise ck.fail("$.format", f"expected {FORMAT!r}, got {doc['format']!r}")
    paths = []
    for i, row in enumerate(ck.lst(doc["files"], "$.files")):
        w = f"$.files[{i}]"
        ck.obj(row, w, required=_ROW, optional=("map",))
        ck.blob_id(row["blob"], f"{w}.blob")
        ck.integer(row["size"], f"{w}.size", lo=0)
        ck.string(row["media_type"], f"{w}.media_type")
        ck.segment(row["role"], f"{w}.role")
        paths.append(_path(ck, row["path"], f"{w}.path"))
        if "map" in row:
            m = ck.obj(row["map"], f"{w}.map", required=("name", "means", "colour_space"), optional=("part",))
            for k, v in m.items():
                ck.string(v, f"{w}.map.{k}")
    if paths != sorted(paths):
        raise ck.fail("$.files", "are in the order of their paths")
    folded = [p.casefold() for p in paths]
    if len(set(folded)) != len(folded):
        raise ck.fail("$.files", "two paths are one, or differ by letter case alone")
    folders = {"/".join(p.split("/")[:n]) for p in folded for n in range(1, p.count("/") + 1)}
    if both := sorted(folders & set(folded)):
        raise ck.fail("$.files", f"{both[0]!r} is a file and a folder")
    if doc["main"] not in paths:
        raise ck.fail("$.main", f"{doc['main']!r} is none of the files")
    return doc


def dump_files(rows: Iterable[Mapping[str, Any]], main: str) -> bytes:
    """The list's bytes; the rows in any order."""
    rows = sorted((dict(r) for r in rows), key=lambda r: r["path"])
    return canonical_bytes(validate_files({"format": FORMAT, "main": main, "files": rows}))


class _Store(Protocol):
    def get(self, blob_id: str) -> Path: ...
    def check(self, blob_id: str, *, size: int | None = None, digest: bool = False) -> Path: ...


def is_list(media: Mapping[str, Any] | None) -> bool:
    return bool(media) and media.get("container") == CONTAINER


def read_files(blob: str, store: _Store) -> dict:
    """The list that ``blob`` is; ``LOCK_BLOB_MISSING`` when the store has none, ``LOCK_INVALID`` when it is no list."""
    path = store.check(blob)
    if os.stat(path).st_size > MOST:
        raise Checker(LOCK_INVALID, blob).fail("$", "too large for a list of files")
    return validate_files(loads(path.read_bytes(), LOCK_INVALID, blob), file=blob)


def whole(blob: str, media: Mapping[str, Any] | None, store: _Store) -> list[str]:
    """Every blob of a result: its own, and those its list names. The list must be in the store."""
    if not is_list(media):
        return [blob]
    return list(dict.fromkeys([blob, *(r["blob"] for r in read_files(blob, store)["files"])]))


def main_file(blob: str, media: Mapping[str, Any] | None, store: _Store) -> str:
    """The one file that a step gets which asks for one."""
    if not is_list(media):
        return blob
    doc = read_files(blob, store)
    return next(r["blob"] for r in doc["files"] if r["path"] == doc["main"])


def copy_out(blob: str, media: Mapping[str, Any], store: _Store, to: Path) -> None:
    """A copy for viewing, one file or a folder, never links back to the store."""
    if not is_list(media):
        to.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(store.check(blob), to)
        return
    for f in read_files(blob, store)["files"]:
        path = to / f["path"]
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(store.check(f["blob"], size=f["size"]), path)


def lay_out(blob: str, store: _Store, folder: str | os.PathLike[str]) -> Path:
    """The files of a list as a folder of links into the store, for what reads a folder; returns the main one's path."""
    doc = read_files(blob, store)
    folder = Path(folder)
    for r in doc["files"]:
        at = folder / r["path"]
        at.parent.mkdir(parents=True, exist_ok=True)
        at.symlink_to(Path(store.check(r["blob"], size=r["size"])).resolve())
    return folder / doc["main"]
