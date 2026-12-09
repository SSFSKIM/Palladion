"""Palladion's authoring SDK (C1 FD2: K1 owns ir/, expr/, core/; K3 client/; K9 the rest).

Importable from the source tree with no build step: tools/env puts `python/` and
`python/palladion_materializer/src` on PYTHONPATH.

Importing the package installs an exit hook (`sys.excepthook`, in front of the one already
there). It ends a scene script that raised a diagnostic at module level, before it reached
`palladion.run`, as the run ends a build with that diagnostic: `requests.json` first, then the
diagnostic at its `file:line` and the run's exit status (`palladion.runner.exit_on_diagnostic`).
Every other exception, and any exception of a process whose `__main__` is not the script
`sys.argv[0]` names, made no scene, or is already inside `run`, goes to the earlier hook unchanged.
"""

import functools as _functools
import os as _os
import sys as _sys
import weakref as _weakref

from palladion.vocabulary import *  # noqa: E402,F401,F403 (C3's export list, AD1)
from palladion.vocabulary import __all__ as _vocabulary_all  # noqa: E402

__all__ = [*_vocabulary_all, "run"]  # `import *` gives the vocabulary and the run entry point


def run(scene, argv=None, **kw):
    """Builds and renders `scene` from a script's command line (palladion.runner.run)."""
    from palladion.runner import run as _run

    return _run(scene, argv, **kw)


# ------------------------------------------------------------------------- the exit hook

# The scenes this process made, in order, held weakly (a scene's class may define equality,
# so they are not keys); and whether it made any.
_scenes: list = []
_made_scene = False


def _record_scenes(cls) -> None:
    init = cls.__init__

    @_functools.wraps(init)
    def __init__(self, *args, **kwargs):
        global _made_scene
        init(self, *args, **kwargs)
        _scenes.append(_weakref.ref(self, _scenes.remove))
        _made_scene = True

    cls.__init__ = __init__


def _escaped_main(tb) -> bool:
    """Whether the traceback passes through `__main__`, and `__main__` is the file
    `sys.argv[0]` names (not `-c`, a REPL or `-i`, which goes on after the exception)."""
    main = _sys.modules.get("__main__")
    path = getattr(main, "__file__", None)
    if not path or not _sys.argv or not _sys.argv[0] or _sys.flags.inspect:
        return False
    if _os.environ.get("PYTHONINSPECT") and not _sys.flags.ignore_environment:
        return False  # set by the script: the prompt still follows the traceback
    try:
        if not _os.path.samefile(path, _sys.argv[0]):
            return False
    except OSError:
        return False
    names = vars(main)
    while tb is not None:
        if tb.tb_frame.f_globals is names:
            return True
        tb = tb.tb_next
    return False


def _install_exit_hook() -> None:
    from palladion.core import Scene as _CoreScene
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline import Scene as _Scene

    _record_scenes(_CoreScene)
    _record_scenes(_Scene)
    previous = _sys.excepthook

    def excepthook(kind, error, tb):
        runner = _sys.modules.get("palladion.runner")
        if (isinstance(error, DiagnosticError) and _made_scene and not getattr(runner, "in_control", False)
                and _escaped_main(tb)):
            from palladion.runner import exit_on_diagnostic

            exit_on_diagnostic(error, [s for s in (r() for r in _scenes) if s is not None])  # does not return
        previous(kind, error, tb)

    _sys.excepthook = excepthook


_install_exit_hook()
