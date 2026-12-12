"""PROTOTYPE (c3/v3-solve-proto, never a slot): the scene-list model ordered by the build's
own solve. `solved(scene, exe)` compiles the scene once with the model off (the owners'
table and its refusal stubbed, presence by the tree), builds the wire with `pld-ir`, and
reads each SDK item's solved interval back from the package: {id(item): (start, end)} in
frames, or None where the compile or the build refuses. `using(frames)` sets them for the
model (`scenelist._SOLVED`) around a compile."""

from __future__ import annotations

import contextlib
import json
import subprocess
import tempfile
from pathlib import Path

from . import compile as C
from . import listpresence as LP
from . import owners as O
from . import scenelist as SL

_busy = [False]
last_reason: list = [None]  # why the last `solved` gave None


def solved(scene, exe: str) -> dict | None:
    if _busy[0]:
        return None
    _busy[0] = True
    grab: dict = {}
    real_trackers = C.Compiler.trackers
    real_table, real_refuse = O.table, O.refuse

    def trackers(self):
        idx = {id(iv): i for i, iv in enumerate(self.core._intervals)}
        grab["map"] = {k: idx[id(iv)] for k, iv in self.intervals.items() if id(iv) in idx}
        grab["labels"] = [iv.label for iv in self.core._intervals]
        return real_trackers(self)

    C.Compiler.trackers = trackers
    O.table, O.refuse = (lambda compiler: O.Owners()), (lambda compiler: None)
    try:
        try:
            wire = scene._to_wire(LP.TREE_ONLY)
        except Exception as e:  # noqa: BLE001 - refused with the model off: no solve to read
            last_reason[0] = f"compile: {type(e).__name__}: {str(e)[:120]}"
            return None
    finally:
        C.Compiler.trackers = real_trackers
        O.table, O.refuse = real_table, real_refuse
        _busy[0] = False
    if "map" not in grab:
        return None
    with tempfile.TemporaryDirectory(prefix="v3solve") as d:
        w, pkg = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        built = subprocess.run([exe, "build", str(w), "-o", str(pkg)], capture_output=True, text=True)
        if built.returncode != 0:
            last_reason[0] = "build: " + built.stderr[:160]
            return None
        dump = json.loads(subprocess.run([exe, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    labels = [iv.get("label", "") for iv in dump["composition"]["timing"]["intervals"]]
    if labels != grab["labels"]:
        raise AssertionError("the wire's intervals are not the core's, in order")
    spans = [(x["start"], x["end"]) for x in dump["baked"]["solved"]]
    return {k: spans[i] for k, i in grab["map"].items()}


@contextlib.contextmanager
def using(frames: dict | None):
    before = SL._SOLVED
    SL._SOLVED = frames
    try:
        yield
    finally:
        SL._SOLVED = before
