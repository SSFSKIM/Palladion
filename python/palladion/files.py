"""The files a script names. One whose contents the package takes (a picture, a drawing) is `found`. One that the package names
itself (a model and what that names, a typeface) is `kept`, by root `I5`, `palladion_materializer.blobstore.resolve`."""

from __future__ import annotations

import dataclasses
import glob
import os
import re
import sys
from pathlib import Path


class FileUnread(Exception):
    """Why a file is not to be had."""


def beside(site: str) -> Path:
    """The script whose directory a relative name starts from: the scene's, or the file at `site` where none runs."""
    from palladion.core.invocation import scene_script

    return scene_script() or Path(os.path.abspath(site))


def found(name: str | os.PathLike, site: str) -> Path:
    """The file that a line of `site` names, whose contents go into the package: a whole path as it is, another beside the file it is
    named in, beside the scene's script, or where the program runs, the first that is there."""
    path = Path(os.path.expanduser(os.fspath(name)))
    tried = dict.fromkeys(Path(os.path.normpath(d / path)) for d in _folders(site))
    for p in tried:
        if p.is_file():
            return p
    raise _unread(tried)


def all_found(pattern: str | os.PathLike, site: str) -> list[Path]:
    """The files that a pattern in `site` names (`art/*.png`), all from the first place where there are any (`found`)."""
    pattern = os.path.expanduser(os.fspath(pattern))
    for d in dict.fromkeys(_folders(site)):
        if files := [Path(os.path.normpath(f)) for f in glob.glob(os.path.join(glob.escape(str(d)), pattern)) if os.path.isfile(f)]:
            return files
    raise _unread(dict.fromkeys(os.path.normpath(os.path.join(d, pattern)) for d in _folders(site)))


def _folders(site: str) -> tuple:
    return Path(os.path.abspath(site)).parent, beside(site).parent, Path.cwd()


def _unread(tried) -> FileUnread:
    first, *more = map(str, tried)
    return FileUnread(f"there is no file {first!r}" + "".join(f", nor {p!r}" for p in more))


def kept(name: str | os.PathLike, script: Path) -> Path:
    """Where the blob store has a file named in `script`: put there by its hash, which is the name it has there. A file
    outside the project is taken as `palladion-materializer import` took it. Without a project the script's directory
    stands for it."""
    from palladion.core.invocation import build_scope, named
    from palladion_materializer.blobstore import BlobStore
    from palladion_materializer.blobstore.resolve import resolve_asset
    from palladion_materializer.codes import PROJECT_NOT_FOUND, MaterializerError
    from palladion_materializer.formats import LockDirectory, project_of_directory
    from palladion_materializer.formats.lockfile import lock_dir_for

    path = script.parent / Path(os.path.expanduser(os.fspath(name)))
    scope = build_scope.get()
    store = BlobStore.default(scope.blob_root if scope is not None else None)
    try:
        st = os.stat(path)
        seen = str(path), str(script), str(store.root), st.st_ino, st.st_size, st.st_mtime_ns
        if (blob := _SEEN.get(seen)) is not None and blob.is_file():
            return blob
    except OSError:
        seen = None  # of a file that isn't here, an import may tell
    try:
        try:
            root = project_of_directory(script.parent).root
        except MaterializerError as e:
            if e.code != PROJECT_NOT_FOUND:
                raise
            root = script.parent
        held = LockDirectory(lock_dir_for(named(script)))
        blob = store.get(resolve_asset(path, root, held.load() if held.path.is_dir() else None, store))
    except MaterializerError as e:
        raise FileUnread(str(e)) from None
    except OSError as e:
        raise FileUnread(f"{path}: {e.strerror or e}") from None
    _KEPT[blob.name] = blob
    if seen is not None:
        _SEEN[seen] = blob
    return blob


def read(name: str | os.PathLike, script: Path) -> bytes:
    """The bytes of a file named in `script`, from the blob store (`kept`)."""
    return kept(name, script).read_bytes()


_KEPT: dict[str, Path] = {}  # by its digest in hex, each file this process put in a store
_SEEN: dict[tuple, Path] = {}  # by the file as it is on the disk, so that naming it again writes nothing
_DIGEST = re.compile(rb"sha256:([0-9a-f]{64})")


def known(digest: str, blob: Path) -> None:
    """Another process of this run put it in a store: this one hands it on as its own (`hand`)."""
    _KEPT.setdefault(digest, blob)


def size(digest: str) -> int:
    """How large a file this process has kept is; 0 for another."""
    return _KEPT[digest].stat().st_size if digest in _KEPT else 0


def named_in(data: bytes) -> list[str]:
    """The digests of the files that a request or a package names: in a string, `sha256:<64 hex digits>`, or by its 32 bytes as
    the blob table does."""
    said = dict.fromkeys(d.decode() for d in _DIGEST.findall(data) if d.decode() in _KEPT)
    return list(said | dict.fromkeys(d for d in _KEPT if bytes.fromhex(d) in data))


def hand(client, data: bytes, *, package: bool = False) -> None:
    """Sees to it that the daemon finds the files which `data`, about to be sent through `client`, names, in the store the
    client's jobs name, or the default one where they name none yet. Of a `package` also the samples of its shapes and its pictures."""
    from_ = {d: _KEPT[d] for d in named_in(data)}
    stored = sys.modules.get("palladion.core.stored")
    if package and stored is not None and stored.kept:
        from palladion.ir import schema_fb as fb
        from palladion.ir.container import ir_span

        held = fb.ScenePackage.GetRootAs(data, ir_span(data)[0])
        for i in range(held.BlobsLength()):
            if (d := bytes(held.Blobs(i).Digest().BytesAsNumpy()).hex()) in stored.kept:
                from_[d] = stored.kept[d]
    if not from_:
        return
    from palladion_materializer.blobstore import BlobStore

    root = client.roots.blobs
    if root is None:
        root = BlobStore.default().root.resolve()
        client.roots = dataclasses.replace(client.roots, blobs=root)
    store = BlobStore(root)
    for d, path in from_.items():
        if not store.has("sha256:" + d) and path.is_file():
            store.put_file(path, expect="sha256:" + d)
