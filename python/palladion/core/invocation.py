"""What a scene script is: the one rule `palladion.run`, the daemon's default measure provider,
the exit hook `import palladion` installs and a scene's default lock directory all apply.

A scene script is the file Python was started on: `python3 scene.py` (or `./scene.py`), where
`__main__` is that file's module, with a `__file__` and no `__spec__`. A process started any
other way has none: `python3 -m pkg.scene` and `python3 -m pytest` (their `__main__` has a
spec), `python3 -c` and a REPL (no file). One case the rule cannot tell apart: a tool started
through its console script (`pytest`, say) has that script as `__main__`, so it reads as the
scene script. Code run under such a tool names the script it means, `run(scene, script=...)`,
and the SDK's tests empty the measure slot (`python/palladion/conftest.py`).
"""

from __future__ import annotations

import sys
from pathlib import Path


def scene_script() -> Path | None:
    """The scene script this process was started on, resolved (CPython gives
    `__main__.__file__` absolute, so a later `os.chdir` does not change it); None when the
    process was not started on a file."""
    main = sys.modules.get("__main__")
    file = getattr(main, "__file__", None)
    if not file or getattr(main, "__spec__", None) is not None:
        return None
    return Path(file).resolve()


__all__ = ["scene_script"]
