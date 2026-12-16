"""Shared harness core (V10 P2): the checkout's paths, a case's class from its exception, the
build of one scene the way the runner builds it, and the engine's verdict.

Run on the host under `tools/env` from the checkout root ($ADMIT_ROOT, default the cwd)."""
from __future__ import annotations

import json
import os
import signal
import subprocess
import sys
import tempfile
import traceback
from pathlib import Path

ROOT = Path(os.environ.get("ADMIT_ROOT", os.getcwd())).resolve()
PKG = str(ROOT / "python" / "palladion") + os.sep
PLD_IR = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
os.environ.setdefault("PALLADION_PLD_IR", PLD_IR)
for p in (ROOT / "python", ROOT / "tests" / "parity", ROOT / "tests" / "parity" / "scenes"):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))

_RAISES = None


def raise_lines():
    """{(file under python/, any line of a raise statement): (file, its first line)}: a frame on
    one is a deliberate raise, classed by the statement's first line."""
    global _RAISES
    if _RAISES is None:
        sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
        import shape  # noqa: E402
        _RAISES = {}
        for (rel, line), sh in shape.sites(ROOT).items():
            for k in range(line, sh["end"] + 1):
                _RAISES.setdefault((rel, k), (rel, line))
    return _RAISES


def _inside(fn: str) -> bool:
    return fn.startswith(PKG) and (os.sep + "tests" + os.sep) not in fn[len(PKG):]


def where(e: BaseException) -> dict:
    """The class of `e`: the innermost traceback frame inside palladion (tests excluded), its
    qualname and line, the object's type, code and clause; `deliberate` if the innermost frame of
    all is a raise statement there."""
    frames = []
    tb = e.__traceback__
    while tb is not None:
        frames.append((tb.tb_frame.f_code, tb.tb_lineno))
        tb = tb.tb_next
    inside = [(c, l) for c, l in frames if _inside(c.co_filename)]
    out = {"type": type(e).__name__, "code": getattr(e, "code", None) if isinstance(getattr(e, "code", None), str) else None,
           "clause": getattr(e, "clause", None), "seam": getattr(e, "seam", None) or None}
    if inside:
        c, l = inside[-1]
        rel = os.path.relpath(c.co_filename, ROOT / "python")
        last = frames[-1]
        hit = raise_lines().get((rel, l))
        out.update(file=rel, qualname=getattr(c, "co_qualname", c.co_name), line=hit[1] if hit else l)
        out["deliberate"] = last[0] is c and hit is not None
    else:
        c, l = frames[-1] if frames else (None, None)
        out.update(file=None, qualname=c.co_name if c else None, line=l, deliberate=False,
                   outer=os.path.basename(c.co_filename) if c else None)
    disc = out["code"] if out["code"] else (out["clause"] if out["clause"] is not None else "")
    out["cls"] = f"{out['file']}::{out['qualname']}::{out['type']}" + (f"[{disc}]" if disc != "" else "")
    return out


class CaseTimeout(BaseException):
    pass


def _alarm(*_):
    raise CaseTimeout()


def timed(seconds: int):
    signal.signal(signal.SIGALRM, _alarm)
    signal.alarm(seconds)


def untimed():
    signal.alarm(0)


def to_wire(s) -> bytes:
    if hasattr(type(s), "_to_wire"):
        return s.to_wire(for_build=True)
    return s.to_wire()


def wire_of(make, notes: dict):
    """(scene, wire) as the runner compiles it; a bake scene (BAKE_NEEDS_RUNNER: the runner's one
    run refuses it, today) is noted with what made it one, and built by both builder runs in this
    process on a fresh scene (`bake.record`, then `bake.provide`), the route the SDK's bake tests
    take."""
    from palladion.animation import bake
    from palladion.ir.diagnostics import DiagnosticError
    s = make()
    notes["phase"] = "compile"
    try:
        return s, to_wire(s)
    except DiagnosticError as e:
        if e.code != "BAKE_NEEDS_RUNNER":
            raise
        notes["bake_needs_runner"] = True
        if e.__cause__ is not None:
            c = where(e.__cause__)
            notes["bake_cause"] = {k: c.get(k) for k in ("cls", "type", "code", "clause", "line")}
    s = make()
    samples = bake.record(s)
    bake.provide(s, samples)
    notes["two_runs"] = True
    return s, to_wire(s)


def engine_build(wire: bytes, tmp: Path, timeout=300):
    """(True, package) or (False, {"codes": [...], "tail": ...})."""
    w, pkg = tmp / "s.wire", tmp / "s.pldn"
    w.write_bytes(wire)
    r = subprocess.run([PLD_IR, "build", str(w), "-o", str(pkg)], capture_output=True, text=True, timeout=timeout)
    if r.returncode == 0:
        return True, pkg
    codes = []
    for line in r.stderr.splitlines():
        try:
            d = json.loads(line)
            if isinstance(d, dict) and "code" in d:
                codes.append(d["code"])
        except ValueError:
            pass
    return False, {"codes": codes, "tail": r.stderr[-400:]}


def outcome_of(make, tmp: Path, timeout=240) -> dict:
    """One case: `make()` gives the scene; the record says builds / refused / rejected / fails /
    timeout, with the class."""
    notes: dict = {"phase": "make"}
    try:
        timed(timeout)
        try:
            _s, wire = wire_of(make, notes)
            notes["phase"] = "build"
            ok, got = engine_build(wire, tmp)
        finally:
            untimed()
    except CaseTimeout:
        return {"outcome": "timeout", **notes}
    except subprocess.TimeoutExpired:
        return {"outcome": "timeout", **notes}
    except Exception as e:  # noqa: BLE001  every exception is the case's reading
        w = where(e)
        kind = "refused" if w["deliberate"] else "fails"
        return {"outcome": kind, **w, "msg": str(e)[:300], **notes}
    if ok:
        return {"outcome": "builds", **notes}
    return {"outcome": "rejected", "phase": "build", "codes": got["codes"],
            "cls": "engine::pld-ir build::" + (got["codes"][0] if got["codes"] else "?"), "tail": got["tail"], **notes}
