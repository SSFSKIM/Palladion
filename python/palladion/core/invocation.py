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
import time
from contextlib import contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import dataclass, field, replace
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
    constructing: bool = False
    # A copied node must check its own provenance, but all nodes using a
    # request in one lock and store share its checked bytes until the next build.
    tex_files: dict[tuple[Path, Path], dict[str, bytes]] = field(default_factory=dict)
    tex_pages: WeakKeyDictionary = field(default_factory=WeakKeyDictionary)


build_scope = ContextVar("build_scope", default=None)


def building(scene, script=None, blob_root=None):
    root = Path(blob_root) if blob_root is not None else None
    return _using(_Build(scene, script, root))


def scene_scope(scene, *, constructing=False):
    """Join this scene's run, or temporarily select its own lock and store.
    Construction shares the run's caches but marks reads that survive hand-over."""
    scope = build_scope.get()
    if scope is None or scope.scene is not scene:
        return _using(_Build(scene, None, None, constructing))
    if constructing and not scope.constructing:
        return _using(replace(scope, constructing=True))
    return nullcontext(scope)


@contextmanager
def _using(scope):
    token = build_scope.set(scope)
    try:
        yield scope
    finally:
        build_scope.reset(token)


loaded = time.perf_counter()  # while `import palladion` ran
taken: float | None = None  # when this process, a spare one, took its script (runner/spare.py)


def builder() -> dict:
    """The process this scene is built in, for the run's report: a fresh Python or the spare one,
    and the seconds from the SDK's import, or from the spare taking the script, to now."""
    return {"process": "fresh" if taken is None else "spare",
            "script_seconds": round(time.perf_counter() - (loaded if taken is None else taken), 4)}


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


def draft() -> bool:
    """Whether this process was asked for drafts of the simulations (`--draft`): what makes one asks, while the script runs."""
    return "--draft" in sys.argv[1:]


def script_frames() -> tuple:
    """The calls of the script's own functions that this one is in, the innermost first, where the command line names one of
    the script's things (`--measure-exposure`, runner/exposure.py): each keeps its variables, also once it has returned.
    None on any other command line, whose script's objects are let go of as ever."""
    if not any(a.partition("=")[0] == "--measure-exposure" for a in sys.argv[1:]):
        return ()
    out, frame = [], sys._getframe(1)
    while frame is not None:
        if not frame.f_globals.get("__name__", "").startswith("palladion."):
            out.append(frame)
        frame = frame.f_back
    return tuple(out)


scene_name: str | None = None  # the scene `--scene` picked, while a film's script is that scene's (palladion.film)
scene_lines: tuple[Path, range] | None = None  # and the file and the lines its callable is written on, once a lint asks


def named(script: Path, scene: str | None = None) -> Path:
    """The path that everything of a scene is named after: its lock directory, its output, its name
    in a request manifest. The script itself; under `--scene NAME`, `<stem>.NAME.py` beside it,
    which need not exist."""
    scene = scene or scene_name
    return script if scene is None else script.with_name(f"{script.stem}.{scene}.py")


__all__ = ["scene_script"]
