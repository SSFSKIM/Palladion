"""One frame's own wire (`Scene.to_wire(at=...)`, timeline/oneframe.py) against the whole scene's,
by `frame_key`, a hash of the values the frame draws (`pld-ir keys`).

`compare` does it for one scene, a timeline's or a core's (`core/reach.py`). As a plugin it does it for every
scene the suite hands over, and for the core scenes it writes:

    PALLADION_RUNTIME_DIR=<your own> pytest -p palladion.timeline.tests.oneframe_plugin PATHS

Run that over `python/palladion` after a change to the compile that lets a frame depend on
something new. `ONE_FRAME_LOG` (`one_frame.jsonl`) gets a line per scene, `ONE_FRAME_N` frames
of each are asked (4). The wrong ones are listed at the end; a test that only counts compiles or
solves fails under the plugin, which makes more of them."""

from __future__ import annotations

import atexit
import json
import os
import subprocess
import tempfile
import warnings
from fractions import Fraction
from pathlib import Path

from palladion.core import Scene as Core
from palladion.runner import Runner
from palladion.timeline import solve
from palladion.timeline.scene import Scene

_real, _core = Scene._to_wire, Core.to_wire


def wire(scene, at=None, for_build: bool = False) -> bytes:
    """All from this line: what a hand-over makes (a copy) is placed at the line that asked for it."""
    return _core(scene, at=at) if isinstance(scene, Core) else _real(scene, for_build=for_build, at=at)


class Builder:
    """Builds with the daemon, which has the typesetting a package with text needs."""

    def __init__(self, folder: Path):
        self.folder, self.runner = folder, Runner(out=folder, stem="scene", project=folder)

    def keys(self, wire: bytes, *frames: str) -> tuple[list, str]:
        """The frame keys of `wire`'s package, or none and why."""
        package = self.folder / "scene.pldn"
        self.runner.report["jobs"].clear()
        try:
            if not self.runner.build(wire, package, show=False):
                return [], str(self.runner.report["jobs"][-1]["diagnostics"])[:300]
        except Exception as e:  # noqa: BLE001 - reported
            return [], f"{type(e).__name__}: {e}"[:300]
        got = subprocess.run([solve.tool(), "keys", str(package), *frames], capture_output=True, text=True)
        return [json.loads(line)["frame_key"] for line in got.stdout.splitlines()], got.stderr[-300:]


def compare(scene, builder: Builder, count: int, for_build: bool = False) -> dict:
    """`count` frames of `scene`, evenly spread, each asked alone; `wrong` has those that are not
    the whole scene's, and `whole_same` says whether the whole wire is the same after them."""
    whole = wire(scene, for_build=for_build)
    keys, none = builder.keys(whole)
    wrong, n = [], len(keys)
    frames = sorted({int(n * (i + .5) / count) for i in range(count)} | {0, n - 1}) if n else []
    for f in frames:
        try:
            got, why = builder.keys(wire(scene, Fraction(f) / getattr(scene, "core", scene).frame_rate, for_build),
                                    "--frames", f"{f}:{f + 1}")
            if got != [keys[f]]:
                wrong.append([f, why or "differs"])
        except Exception as e:  # noqa: BLE001 - what the frame alone refuses is a finding
            wrong.append([f, f"{type(e).__name__}: {e}"[:300]])
    return {"moves": len(set(keys)), "frames": len(frames), "wrong": wrong, "none": "" if keys else none,
            "whole_same": wire(scene, for_build=for_build) == whole}


# -- the plugin -----------------------------------------------------------------------------------

_test, _asking, _builder, _wrong = [""], [False], [], []


def pytest_runtest_setup(item):
    _test[0] = item.nodeid


def _compared(scene, for_build: bool = False) -> None:
    _asking[0] = True
    try:
        if not _builder:
            folder = tempfile.TemporaryDirectory()
            _builder.append(Builder(Path(folder.name).resolve()))
            atexit.register(folder.cleanup)
            atexit.register(lambda: _builder[0].runner.client and _builder[0].runner.client.stop())
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            row = compare(scene, _builder[0], int(os.environ.get("ONE_FRAME_N", 4)), for_build)
    finally:
        _asking[0] = False
    if row["wrong"] or not row["whole_same"]:
        _wrong.append(f"{_test[0]}: {row['wrong'] or 'the whole wire is another after them'}")
    with open(os.environ.get("ONE_FRAME_LOG", "one_frame.jsonl"), "a") as log:
        log.write(json.dumps({"test": _test[0], "core": isinstance(scene, Core), **row}) + "\n")


def _to_wire(self, arm=None, *, for_build=False, at=None):
    asking, _asking[0] = _asking[0], True  # the core scene it writes is no scene of its own
    try:
        out = _real(self, arm, for_build=for_build, at=at)
    finally:
        _asking[0] = asking
    if arm is None and at is None and not asking and solve.tool() is not None:
        _compared(self, for_build)
    return out


def _core_to_wire(self, *, at=None):
    out = _core(self, at=at)
    if at is None and not _asking[0] and solve.tool() is not None:
        _compared(self)
    return out


def pytest_configure(config):
    Scene._to_wire, Core.to_wire = _to_wire, _core_to_wire


def pytest_terminal_summary(terminalreporter):
    terminalreporter.section("one frame alone against the whole scene")
    for line in _wrong or ["none is wrong in this process (with -n, see the log)"]:
        terminalreporter.write_line(line)
