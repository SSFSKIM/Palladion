"""Palladion's authoring SDK (C1 FD2: K1 owns ir/, expr/, core/; K3 client/; K9 the rest).

Importable from the source tree with no build step: tools/env puts `python/` and
`python/palladion_materializer/src` on PYTHONPATH.

Importing the package installs an exit hook (`sys.excepthook`, in front of the one already
there). It ends a scene script that raised a diagnostic, or a typeset node's refused
measurement, at module level, before it reached `palladion.run`, as the run ends a build that
met it: `requests.json` first, then the error at its `file:line` and the run's exit status
(`palladion.runner.exit_on_diagnostic`).
Every other exception, and any exception of a process that was not started on a scene script
(`palladion.core.invocation.scene_script`), holds no live scene, or is already inside `run`, goes to
the earlier hook unchanged.

Importing the package also registers the daemon's measure provider as the default
(`palladion.runner.default_measure_provider`): a scene script that measures a typeset handle
before `run` gets it at that first measurement, and a provider the script sets wins over it.

And it registers what lets the process end without taking the scene apart (`_leave_the_scene`), and in a process
started on a scene script it begins to look where the script's time goes (palladion/core/watch.py).
"""

import atexit as _atexit
import os as _os
import sys as _sys


def _runs_a_film() -> bool:
    """Whether Python was started on a film's script, by its text, and not for one scene of it. A
    guess: at worst a process loads the SDK for nothing, or a film's does so later."""
    main = _sys.modules.get("__main__")
    file = getattr(main, "__file__", None)
    if not isinstance(file, str) or not file.endswith(".py") or getattr(main, "__spec__", None) is not None:
        return False
    try:
        with open(file, "rb") as f:
            return b"Film(" in f.read() and not any(a.startswith("--scene") for a in _sys.argv)
    except OSError:
        return False


if "numpy" not in _sys.modules and "OPENBLAS_THREAD_TIMEOUT" not in _os.environ:
    # As numpy loads, its OpenBLAS starts a thread for each processor, and each of them spins for 2**26 cycles before it
    # sleeps: a second of processor time in all on 64, taken from the scene that is being built. After 2**20 the next
    # product of large arrays still finds them awake. It reads this once; the script's environment is as it was.
    _os.environ["OPENBLAS_THREAD_TIMEOUT"] = "20"
    try:
        import numpy as _numpy  # noqa: F401
    finally:
        del _os.environ["OPENBLAS_THREAD_TIMEOUT"]

if _runs_a_film():  # before the rest of this import, which it runs beside
    from palladion import copies as _copies

    _copies.begin()

from palladion.expr import time  # noqa: E402,F401 (`P.time()`, the scene's time)
from palladion.vocabulary import *  # noqa: E402,F401,F403 (C3's export list, AD1)
from palladion.vocabulary import __all__ as _vocabulary_all  # noqa: E402
from palladion.assets import project  # noqa: E402,F401 (`P.project`, the assets that all scenes of a film share)
from palladion import library  # noqa: E402,F401 (`P.library.credits`, whom a film's end titles name for its ready ones)

__all__ = [*_vocabulary_all, "run"]  # `import *` gives the vocabulary and the run entry point, and hides no module `time`


def run(scene, argv=None, **kw):
    """Builds and renders `scene` from a script's command line (palladion.runner.run).

    A run whose script took more than 5 s before the build says which of its functions the time went to. One
    that only computes numbers, a simulation or the light of a mesh, is computed once if it is marked
    `@P.cached`: later runs read what it gave, until something it computes from changes."""
    from palladion.runner import run as _run

    return _run(scene, argv, **kw)


# ------------------------------------------------------------------------- the exit hook

def _interactive_stdin() -> bool:
    """Whether CPython opens its prompt after the script (it needs a terminal on stdin, or `-i`)."""
    try:
        return _sys.flags.interactive or _os.isatty(0)
    except OSError:
        return False


def _escaped_main(tb) -> bool:
    """Whether the process was started on a scene script and the traceback passes through it
    (not `-m`, `-c`, a REPL or `-i`, which goes on after the exception)."""
    from palladion.core.invocation import scene_script

    if scene_script() is None or _sys.flags.inspect:
        return False
    if _os.environ.get("PYTHONINSPECT") and not _sys.flags.ignore_environment and _interactive_stdin():
        return False  # set by the script: Python's prompt still follows the traceback
    names = vars(_sys.modules["__main__"])
    while tb is not None:
        if tb.tb_frame.f_globals is names:
            return True
        tb = tb.tb_next
    return False


def _install_exit_hook() -> None:
    from palladion.core import scene as _core
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject.typeset import TypesetMeasureError
    from palladion.timeline import scene as _timeline

    previous = _sys.excepthook

    def excepthook(kind, error, tb):
        runner = _sys.modules.get("palladion.runner")
        if isinstance(error, (DiagnosticError, TypesetMeasureError)) and not getattr(runner, "in_control", False):
            # The scenes still alive, each registered at the end of its __init__.
            scenes = [*_timeline.scenes(), *_core.scenes()]
            if scenes and _escaped_main(tb):
                from palladion.runner import exit_on_diagnostic

                exit_on_diagnostic(error, scenes)  # does not return
        if isinstance(error, ValueError) and "read-only" in str(error):
            from palladion.results import explain

            explain(error)
        previous(kind, error, tb)

    _sys.excepthook = excepthook


def _daemon_measure_provider():
    """`palladion.runner.default_measure_provider`, imported at the first measurement that asks
    for it, so importing the SDK loads no client."""
    from palladion.runner import default_measure_provider

    return default_measure_provider()


def _register_measure_provider() -> None:
    from palladion.mobject.typeset import register_default_measure_provider

    register_default_measure_provider(_daemon_measure_provider)


def _watch_the_script() -> None:
    from palladion.core import watch
    from palladion.core.invocation import scene_script

    if scene_script() is not None:
        watch.begin()


_install_exit_hook()
_register_measure_provider()
_watch_the_script()


# ------------------------------------------------------------------------- the process's end

def _writes_a_file() -> bool:
    """Whether some file, pipe or terminal but the three standard streams is open for writing:
    Python may hold data for it that only the freeing of the object that wrote it sends."""
    import fcntl
    import stat

    try:
        numbers = [int(n) for n in _os.listdir("/dev/fd")]
    except OSError:
        return True
    for fd in numbers:
        try:
            if fd > 2 and fcntl.fcntl(fd, fcntl.F_GETFL) & _os.O_ACCMODE != _os.O_RDONLY \
                    and not stat.S_ISSOCK(_os.fstat(fd).st_mode):
                return True
        except OSError:  # the one the listing was read through
            pass
    return False


def _leave_the_scene() -> None:
    """An exit handler. Python ends by collecting its garbage, which takes every node of a scene apart
    only to give the memory back: a tenth to a fifth of a script's whole run. What exists by now is left
    out of that collection (`gc.freeze`), and goes with the process. The rest of the ending is as it was:
    the exit handlers registered after this one have run, the others follow, the standard streams are
    flushed, and what the script alone holds is freed. An object in a cycle, a scene's among them, has no
    `__del__` called, which Python doesn't promise either."""
    import gc

    if not _writes_a_file():
        gc.freeze()


_atexit.register(_leave_the_scene)
