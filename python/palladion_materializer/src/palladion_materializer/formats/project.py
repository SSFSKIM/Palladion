"""The project a scene belongs to (C6-D6): the nearest ``palladion.json`` above its script.

The project id is part of the ledger key ``(project, scene, asset, tier)``, so a value
that could differ between shells or worktrees would let one scene be paid for twice.
It therefore comes from one committed file and from nowhere else; the directory that
holds the file is the project root that ``resolve_asset`` judges "outside the project" by.
"""

from __future__ import annotations

import os
import stat
from pathlib import Path
from typing import Iterable, NamedTuple

from ..codes import ASSET_SCOPE_CONFLICT, LOCK_INVALID, PROJECT_MISMATCH, PROJECT_NOT_FOUND, MaterializerError
from ._check import Checker
from .jsonio import loads
from .lockfile import LockDirectory, lock_dir_for

PROJECT_FILE = "palladion.json"
PROJECT_FORMAT = "palladion.project/1"


class Project(NamedTuple):
    id: str
    root: Path


def _read(path: Path) -> str:
    """The id a project file names. Keys other than ``format`` and ``project`` belong to whoever added them."""
    ck = Checker(PROJECT_NOT_FOUND, str(path))
    try:
        if not stat.S_ISREG(os.lstat(path).st_mode):  # as for lock entries: no symlink, no directory
            raise ck.fail("$", "not a regular file")
        data = path.read_bytes()
    except OSError as e:
        raise ck.fail("$", f"cannot be read ({e.strerror})") from None
    doc = ck.open_obj(loads(data, PROJECT_NOT_FOUND, str(path)), "$")
    for key in ("format", "project"):
        if key not in doc:
            raise ck.fail("$", f"missing key {key!r}; a project file is "
                               f'{{"format": "{PROJECT_FORMAT}", "project": "<id>"}}')
    if doc["format"] != PROJECT_FORMAT:
        raise ck.fail("$.format", f"expected {PROJECT_FORMAT!r}, got {doc['format']!r}")
    return ck.segment(doc["project"], "$.project")


def project_of_directory(directory: str | os.PathLike[str]) -> Project:
    """Walk up from ``directory`` to the nearest project file.

    The walk ends at a repository root (a directory holding ``.git``, as a checkout's
    directory or a worktree's file): a file above the repository never names the project.
    It follows the directory's real path, so a place reached through a symlink has one
    project. A name that differs from ``palladion.json`` only in case is refused, since a
    case-folding file system would read it and a case-sensitive one walk past it.
    """
    start = Path(os.path.realpath(directory))
    for d in (start, *start.parents):
        try:
            entries = os.listdir(d)
        except OSError as e:
            raise MaterializerError(PROJECT_NOT_FOUND, f"cannot be searched ({e.strerror})", str(d)) from None
        names = [n for n in entries if n.casefold() == PROJECT_FILE]
        if names == [PROJECT_FILE]:
            return Project(_read(d / PROJECT_FILE), d)
        if names:
            raise MaterializerError(
                PROJECT_NOT_FOUND,
                f"the project file must be named exactly {PROJECT_FILE}",
                str(d / next(n for n in names if n != PROJECT_FILE)),
            )
        if ".git" in entries:
            stopped = f"up to the repository root {d}"
            break
    else:
        stopped = "up to the file-system root"
    raise MaterializerError(
        PROJECT_NOT_FOUND,
        f"no {PROJECT_FILE} from {start} {stopped}; commit one at the project's root: "
        f'{{"format": "{PROJECT_FORMAT}", "project": "<id>"}}',
        str(start),
    )


def find_project(scene_script: str | os.PathLike[str]) -> Project:
    """The project of a scene script, checked against the scene's lock directory when one exists.

    The project file is the truth and ``<scene>.lock/lock.json`` a copy of it: a lock
    directory naming another project, or a scene other than the script's stem, is refused.
    A lock directory with no readable ``lock.json`` is ``LOCK_INVALID``, as for every reader.
    The script's real path is what counts. Nothing is created; a fresh project needs only
    its project file.
    """
    script = Path(os.path.realpath(scene_script))
    project = project_of_directory(script.parent)
    lock = LockDirectory(lock_dir_for(script))
    if os.path.lexists(lock.path):
        if not lock.path.is_dir():
            raise MaterializerError(LOCK_INVALID, "not a directory", str(lock.path))
        header = lock.header()
        if (header["project"], header["scene"]) != (project.id, script.stem):
            raise MaterializerError(
                PROJECT_MISMATCH,
                f"lock directory is for {header['project']}/{header['scene']}, but {script.name} is scene "
                f"{script.stem} of project {project.id} ({project.root / PROJECT_FILE}); "
                "to rename, change the project file and every lock.json under it in one commit",
                str(lock.header_path),
            )
    return project


def assets_script(root: str | os.PathLike[str]) -> Path | None:
    """The script that declares the assets of the project itself, which every scene may use: the project file's
    ``"assets"``, a path under its root; ``None`` when it names none. It is a declaring script as a scene's is: its lock
    directory, its scope in the ledger and its receipts follow from its name by the same rules."""
    path = Path(root) / PROJECT_FILE
    ck = Checker(PROJECT_NOT_FOUND, str(path))
    doc = ck.open_obj(loads(path.read_bytes(), PROJECT_NOT_FOUND, str(path)), "$")
    if "assets" not in doc:
        return None
    name = ck.string(doc["assets"], "$.assets")
    script = Path(root) / name
    steps = name.split("/")
    if not name.endswith(".py") or any(s in ("", ".", "..") for s in steps) or "\\" in name:
        raise ck.fail("$.assets", f"{name!r} is not the path of a script under the project's root")
    ck.segment(script.stem, "$.assets")
    return script


def made_by(root: str | os.PathLike[str]) -> str | None:
    """Who makes the solids of the project's persons and creatures where an asset itself says nothing: the project file's
    ``"made_by"``, one short word; ``None`` when it has none."""
    path = Path(root) / PROJECT_FILE
    ck = Checker(PROJECT_NOT_FOUND, str(path))
    doc = ck.open_obj(loads(path.read_bytes(), PROJECT_NOT_FOUND, str(path)), "$")
    return ck.string(doc["made_by"], "$.made_by") if "made_by" in doc else None


def refuse_shadowed(ids: Iterable[str], script: Path, root: str | os.PathLike[str]) -> None:
    """``ASSET_SCOPE_CONFLICT`` when a scene has one of ``ids`` and the project's own lock has it too: neither is
    silently preferred. ``script`` is the scene's; the project's own script shares nothing with itself."""
    own = assets_script(root)
    if own is None or os.path.realpath(own) == os.path.realpath(script):
        return
    held = LockDirectory(lock_dir_for(own))
    if not os.path.lexists(held.path):
        return
    both = sorted(set(ids) & set(held.asset_ids()))
    if both:
        raise MaterializerError(
            ASSET_SCOPE_CONFLICT,
            f"{', '.join(both)}: an asset of the project ({held.path.name}) and of scene {script.stem}; give the scene's "
            "another id, or take the project's", str(held.path), ids=tuple(both))
