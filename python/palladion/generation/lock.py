"""Reading a scene's lock entries, shared by narrations and generated assets (C6-D7).

It registers no guard: importing it must not import `palladion.narration.narration`,
whose module-level guard registration is kept by whichever copy of that module ran last.
"""

from __future__ import annotations

import os


class Malformed:
    """The binding status of a request whose lock entry could not be read."""

    status, bound = "malformed", False

    def __init__(self, reason: str):
        self.reason = reason


def read_lock_entry(scene, asset_id: str, lock_dir=None):
    """`(entry, malformed)`: the scene's lock entry for `asset_id` (None when there is
    none), or, for an entry that is not `palladion.lock/1` (C6's `LOCK_INVALID`), None and
    why, naming the entry by its path relative to the scene's directory. An entry of another
    kind is returned: C6's `binding_status` judges it (`LOCK_KIND_MISMATCH`). An I/O error
    propagates. Reading fixes the scene's lock directory (`Scene._lock_dir_read`), unless
    `lock_dir` is given: then it is read from there and the scene is left as it was (a
    generated asset's declaration fixes it when it is registered, `Scene._lock_sources`)."""
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats import LockDirectory

    lock_dir = scene._lock_dir_read() if lock_dir is None else lock_dir
    lock = LockDirectory(lock_dir)

    def named(message: str) -> str:
        raw = str(lock.asset_path(asset_id))
        where = os.path.relpath(os.path.abspath(raw), os.path.abspath(scene._dir))  # the entry, not a link's target
        for form in {raw, os.path.abspath(raw), os.path.realpath(raw)}:
            message = message.replace(form, where)
        return message if message.startswith(where) else f"{where}: {message}"

    try:
        entry = lock.read_asset(asset_id) if os.path.isdir(lock_dir) else None
    except MaterializerError as e:  # recorded, raised at the hand-over, the script running on
        if e.code != "LOCK_INVALID":
            raise
        return None, named(f"{e.where}: {e.message}" if e.where else e.message)  # the field the validator names
    return entry, None


def relpath(file: str) -> str:
    try:
        return os.path.relpath(file)
    except ValueError:
        return os.path.basename(file)

