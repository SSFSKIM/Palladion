"""The files a script names (a model, and what it names itself), by the rule for every one of them: root `I5`,
`palladion_materializer.blobstore.resolve`."""

from __future__ import annotations

import os
from pathlib import Path


class FileUnread(Exception):
    """Why a file is not to be had."""


def beside(site: str) -> Path:
    """The script whose directory a relative name starts from: the scene's, or the file at `site` where none runs."""
    from palladion.core.invocation import scene_script

    return scene_script() or Path(os.path.abspath(site))


def read(name: str | os.PathLike, script: Path) -> bytes:
    """The bytes of a file named in `script`, from the blob store, where they are put by their hash. A file outside the
    project is read as `palladion-materializer import` took it. Without a project the script's directory stands for it."""
    from palladion.core.invocation import named
    from palladion_materializer.blobstore import BlobStore
    from palladion_materializer.blobstore.resolve import resolve_asset
    from palladion_materializer.codes import PROJECT_NOT_FOUND, MaterializerError
    from palladion_materializer.formats import LockDirectory, project_of_directory
    from palladion_materializer.formats.lockfile import lock_dir_for

    path = script.parent / Path(os.path.expanduser(os.fspath(name)))
    try:
        try:
            root = project_of_directory(script.parent).root
        except MaterializerError as e:
            if e.code != PROJECT_NOT_FOUND:
                raise
            root = script.parent
        held = LockDirectory(lock_dir_for(named(script)))
        store = BlobStore.default()
        return store.get(resolve_asset(path, root, held.load() if held.path.is_dir() else None, store)).read_bytes()
    except MaterializerError as e:
        raise FileUnread(str(e)) from None
    except OSError as e:
        raise FileUnread(f"{path}: {e.strerror or e}") from None
