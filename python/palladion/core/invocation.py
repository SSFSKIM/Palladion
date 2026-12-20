"""What a scene script is: the one rule `palladion.run`, the daemon's default measure provider,
the exit hook `import palladion` installs and a scene's default lock directory all apply.

A scene script is an existing file whose name ends in `.py` that Python was started on:
`python3 scene.py` (or `./scene.py`), where `__main__` is that file's module, with a `__file__`
and no `__spec__`. A process started any other way has none: `python3 -m pkg.scene` and
`python3 -m pytest` (their `__main__` has a spec), `python3 -c` and a REPL (no file), a program
read from standard input (`python3 -`, a pipe or a heredoc: its `__file__` is `<stdin>`), and a
launcher with no `.py` (a console script such as `pytest`, run bare). Scenes are `<scene>.py`
wherever else a scene's name is read (its lock directory, the project file's stem rule), so
the suffix is what separates a scene from a tool that happens to be a file. Code run some other
way names the script it means, `run(scene, script=...)`, and sets its measure provider
(`palladion.mobject.set_measure_provider`).
"""

from __future__ import annotations

import sys
from contextlib import contextmanager
from contextvars import ContextVar
from dataclasses import dataclass, field
from pathlib import Path
from weakref import WeakKeyDictionary


# The runner also accepts a script explicitly (tests, notebooks). A
# locked external measurement and the subsequent build need the same
# script and blob store, even during construct or a nested run.
@dataclass
class _Build:
    scene: object
    script: Path | None  # None for a direct wire build: use the scene's own lock
    blob_root: Path | None
    # A copied node or a new build must recheck the binding. Repeated reads
    # of one equation (including its glyphs) need not re-read the blob.
    tex_pages: WeakKeyDictionary = field(default_factory=WeakKeyDictionary)


build_scope = ContextVar("build_scope", default=None)


@contextmanager
def building(scene, script=None, blob_root=None):
    root = Path(blob_root) if blob_root is not None else None
    token = build_scope.set(_Build(scene, script, root))
    try:
        yield
    finally:
        build_scope.reset(token)


def scene_script() -> Path | None:
    """The scene script this process was started on, resolved (CPython gives
    `__main__.__file__` absolute, so a later `os.chdir` does not change it); None when the
    process was not started on an existing `.py` file."""
    main = sys.modules.get("__main__")
    file = getattr(main, "__file__", None)
    if not isinstance(file, str) or not file.endswith(".py") or getattr(main, "__spec__", None) is not None:
        return None
    path = Path(file).resolve()
    return path if path.is_file() else None


__all__ = ["scene_script"]
