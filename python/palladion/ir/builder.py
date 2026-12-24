"""Which writer puts a scene's wire into bytes: the compiled one a build made (`cpp/pywire`), or flatbuffers' own Python
Builder. The bytes are the same; the compiled one takes about a sixth of the time.

`builder(size)` is the FlatBuffers builder every part of a wire is written with. The first call in a process chooses, for
the whole process: the compiled writer, when this tree's release build holds one made from the very `schema_fb.py` beside
this file; else the Python one, with the reason kept for the run's report (`report()`), since a stale build costs only
time and nothing the author wrote is wrong. A compiled writer that was chosen and then fails is an error like any other:
nothing falls back in the middle of a wire.

$PALLADION_WIRE_WRITER overrides the choice: `python`, or `compiled`, which refuses to run without it (the tests' and the
gate's way to know which one they ran).
"""

from __future__ import annotations

import hashlib
import importlib.machinery
import importlib.util
import os
import sysconfig
import threading
from pathlib import Path

import flatbuffers

from . import schema_fb

NAME = "_palladion_wire"
DIRECTORY = Path(__file__).resolve().parents[3] / "build" / "release" / "python"
# Read as the module is loaded, not at the first wire: a build that regenerates the schema in between leaves this process
# with the old field numbers, and its compiled writer has the new ones.
SCHEMA = hashlib.sha256(Path(schema_fb.__file__).read_bytes()).hexdigest()

_lock = threading.Lock()
_make = None  # the chosen writer's builder class, once chosen
_report: dict | None = None


class WireWriterUnavailable(RuntimeError):
    """$PALLADION_WIRE_WRITER asks for the compiled writer, and this tree has none that fits."""


_modules: dict = {}  # directory -> the module: the spare process has it before its run (`runner.preload`)


def _loaded(directory: Path):
    """(the module the build made, "") or (None, why not), which is looked at again the next time."""
    if directory in _modules:
        return _modules[directory], ""
    path = directory / (NAME + sysconfig.get_config_var("EXT_SUFFIX"))
    if not path.is_file():
        return None, f"no compiled writer at {path}: build the release preset to have one"
    loader = importlib.machinery.ExtensionFileLoader(NAME, str(path))
    try:
        module = importlib.util.module_from_spec(importlib.util.spec_from_file_location(NAME, path, loader=loader))
        loader.exec_module(module)
    except ImportError as e:
        return None, f"the compiled writer at {path} does not load: {e}"
    _modules[directory] = module
    return module, ""


def _compiled(directory: Path):
    """(the compiled module, "") or (None, why not)."""
    module, why = _loaded(directory)
    if module is not None and module.schema_module != SCHEMA:
        return None, (f"the compiled writer at {module.__file__} was built from another schema_fb.py: build the release "
                      "preset again")
    return module, why


def _choose(directory: Path = DIRECTORY):
    global _make, _report
    with _lock:
        if _make is not None:
            return _make
        asked = os.environ.get("PALLADION_WIRE_WRITER", "")
        if asked not in ("", "python", "compiled"):
            raise WireWriterUnavailable(f"PALLADION_WIRE_WRITER={asked!r}: it is `python`, `compiled` or unset")
        module, why = (None, "PALLADION_WIRE_WRITER=python") if asked == "python" else _compiled(directory)
        if module is None and asked == "compiled":
            raise WireWriterUnavailable(f"PALLADION_WIRE_WRITER=compiled: {why}")
        if module is not None:
            module.install(schema_fb)  # its field functions too; each still serves a Python Builder
        _report = {"writer": "python", "reason": why} if module is None else {"writer": "compiled"}
        _make = flatbuffers.Builder if module is None else module.Builder
        return _make


def builder(size: int = 1024):
    """A FlatBuffers builder with `size` bytes of room to start with."""
    return (_make or _choose())(size)


def compiled(name: str):
    """The compiled module's function `name`, for work the SDK can also do itself; None where the wires of this process are
    written in Python, or where the module's build is older than the function."""
    if _make is None:
        _choose()
    return getattr(_modules.get(DIRECTORY), name, None) if _report["writer"] == "compiled" else None


def report() -> dict | None:
    """Which writer this process writes wires with, and why when it is not the compiled one; None before the first wire."""
    return dict(_report) if _report is not None else None
