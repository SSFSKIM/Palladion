"""The build's timing solve, asked by the compile (C3 V3, the solve page's B3 and B9;
owner V3): `solved_frames(wire)` is the one seam. It gives each interval of the wire's
timing table its solved start and end in frames, in the table's order, from the build's
own `eval::solve_timing`, or raises the solve's diagnostic as the scene's refusal.

This checkout's release build serves it, inside this process where it holds the solve as a
Python extension (`cpp/pysolve`), else by its `pld-ir solve <wire>`, which PALLADION_PLD_IR
replaces: the same code, a few milliseconds of starting a program apart. The extension answers
a scene whose timing is good; for any other, `pld-ir` says what is wrong. The switch between
them is this function's alone.

**Without a solver** (a test environment only: every real build has one, since the build
itself is `pld-ir` or the daemon), the compile answers as before the solve was asked: the
scene-list model orders a `Parallel` by the windows the tree proves (`scenelist._windows`,
par-hold's `_pinned`), `Compiler.order_route` is "windows", the end check has nothing to
compare, and `Compiler.solved_frame` answers only where the tree proves one frame
(`WindowsRouteUnanswered` elsewhere). A compile for a build (`for_build=True`) is refused
there instead (`NoSolverAnswered`)."""

from __future__ import annotations

import importlib.machinery
import importlib.util
import json
import os
import re
import subprocess
import sysconfig
from dataclasses import dataclass
from pathlib import Path

from palladion.ir.diagnostics import DiagnosticError

_ROOT = Path(__file__).resolve().parents[3]
_NAME = "_palladion_solve"


@dataclass(frozen=True)
class SolvedFrames:
    """`intervals[i]`: interval i's solved `(start, end)` in frames, parallel to the wire's
    timing intervals; `frames`: the scene's length in frames."""

    intervals: tuple
    frames: int


class SolverMissing(RuntimeError):
    """No solver to ask: the compile orders a `Parallel`'s events by the build's solve, and
    no `pld-ir` is found."""


class WindowsRouteUnanswered(SolverMissing):
    """`Compiler.solved_frame` with no solver, at a point the tree proves no single frame
    for (the windows route)."""


class NoSolverAnswered(SolverMissing):
    """A compile for a build (`Scene.to_wire(for_build=True)`) whose order needs the solve,
    where no solver answered."""


def why_missing(refused: str | None = None) -> str:
    """The text of `NoSolverAnswered`: what was looked for and what each answered."""
    env = os.environ.get("PALLADION_PLD_IR")
    path = env or tool()
    if refused is not None:
        pld = f"{path} refused the wire: {refused}"
    elif not env:
        pld = "unset"
    elif not os.path.exists(env):
        pld = f"{env} does not exist"
    elif not os.access(env, os.X_OK) or not os.path.isfile(env):
        pld = f"{env} is not executable"
    else:
        pld = f"{env} gave no answer"
    return ("No timing solver answered this build. Looked for: the daemon's `solve` job (no daemon client); `pld-ir` "
            f"named by PALLADION_PLD_IR ({pld}). A build needs one of them to answer.")


class SolveRefused(DiagnosticError):
    """The solve's own diagnostic (`TIMING_CONFLICT`, `GRID_INFEASIBLE`, `PACKAGE_INVALID`),
    with the code the build gives: the scene's refusal. `message` is the diagnostic's own."""

    def __init__(self, code: str, message: str, file: str | None = None, line: int | None = None,
                 *, fix: str | None = None):
        super().__init__(code, message, file, line, fix=fix)
        self.message = message


# The container's own version checks (cpp/ir/src/container.cpp): the only refusals that say
# the solver cannot read the wire at all, as a pld-ir of another schema refuses it.
_UNREADABLE = re.compile(r"^(schema|container) version \d+, this build reads \d+$")


def unreadable(e: SolveRefused) -> bool:
    """Whether the solver's refusal says it cannot read the wire at all (another schema or
    container version), so it answered nothing; any other refusal, PACKAGE_INVALID's
    included, is a refusal of the wire it read."""
    return e.code == "PACKAGE_INVALID" and bool(_UNREADABLE.match(e.message))


def tool() -> str | None:
    """The `pld-ir` the seam runs: PALLADION_PLD_IR, else this checkout's release build;
    None where it names no executable file."""
    p = os.environ.get("PALLADION_PLD_IR") or str(_ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    return p if os.path.isfile(p) and os.access(p, os.X_OK) else None


_module = None  # the extension, once it is loaded


def in_process():
    """The release build's own solve as a module of this process (`cpp/pysolve`); None where the
    build has none that loads."""
    global _module
    if _module is not None:
        return _module
    path = _ROOT / "build" / "release" / "python" / (_NAME + sysconfig.get_config_var("EXT_SUFFIX"))
    if not path.is_file():
        return None
    loader = importlib.machinery.ExtensionFileLoader(_NAME, str(path))
    try:
        module = importlib.util.module_from_spec(importlib.util.spec_from_file_location(_NAME, path, loader=loader))
        loader.exec_module(module)
    except ImportError:  # another platform's, or half of a build: `pld-ir` answers
        return None
    _module = module
    return module


def solved_frames(wire: bytes) -> SolvedFrames:
    """The solve of `wire`'s timing table (the module's docstring). Raises `SolveRefused`
    with the solve's first error, or `SolverMissing` where no solver is found."""
    exe = tool()
    if exe is None:
        raise SolverMissing("the compile orders the events of a Parallel by the build's solve, and no pld-ir is "
                            "found: build the release preset, or set PALLADION_PLD_IR")
    here = in_process() if not os.environ.get("PALLADION_PLD_IR") else None
    if here is not None and (got := here.solve(wire)) is not None:
        return SolvedFrames(*got)
    # The wire through a pipe: `pld-ir solve` reads its path as a stream (`ir::read_file`), so /dev/stdin serves, and
    # no file or directory is made per read.
    done = subprocess.run([exe, "solve", "/dev/stdin"], input=wire, capture_output=True)
    done = subprocess.CompletedProcess(done.args, done.returncode, done.stdout.decode(), done.stderr.decode())
    if done.returncode != 0:
        diags = []
        for line in done.stderr.splitlines():
            if line.startswith("{"):
                try:
                    diags.append(json.loads(line))
                except ValueError:
                    pass
        errors = [x for x in diags if x.get("severity") == "error"] or diags
        if not errors:
            raise RuntimeError(f"internal: pld-ir solve failed with no diagnostic: {done.stderr.strip()}")
        first = errors[0]
        from palladion.ir.diagnostics import registry

        if first.get("code") not in registry():
            raise RuntimeError(f"internal: pld-ir solve gave a code the registry does not hold: {first}")
        raise SolveRefused(first["code"], first.get("message", ""), first.get("file"), first.get("line"))
    out = json.loads(done.stdout.strip().splitlines()[-1])
    return SolvedFrames(tuple((int(a), int(b)) for a, b in out["intervals"]), int(out["frames"]))
