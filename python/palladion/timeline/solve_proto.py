"""PROTOTYPE (c3/v3-solve-proto, never a slot): the scene-list model ordered by the build's
own solve. `solved(scene, exe)` compiles the scene once with the model off (the owners'
table and its refusal stubbed, presence by the tree), builds the wire with `pld-ir`, and
reads each SDK item's solved interval back from the package: {id(item): (start, end)} in
frames, or None where no solve can be read. A package the build refuses for something other
than its timing is built again with every clip left out (the timing table, its nodes and no
tracks: what a timing-only entry would solve); `how[0]` says which build answered,
`last_reason[0]` why none did. `final(scene, arm, exe)` compiles with `arm` as the model then
stands and reads the final package's frames the same way (main's condition 1's check).
`using(frames)` sets frames for the model (`scenelist._SOLVED`) around a compile."""

from __future__ import annotations

import contextlib
import json
import subprocess
import tempfile
from pathlib import Path

from palladion.core import scene as CS

from . import compile as C
from . import listpresence as LP
from . import owners as O
from . import scenelist as SL

_busy = [False]
last_reason: list = [None]  # why the last read gave no frames
how: list = [None]  # "whole" or "timing only": which build the last frames came from
_TIMING_CODES = {"TIMING_CONFLICT", "GRID_INFEASIBLE"}


def _paths(root) -> dict:
    """{tree path: the item played there}, in this compile (a wrapper's stand-in is made per
    compile, so an id does not name the same item in two compiles; a path does)."""
    from .animation import played

    out: dict = {}
    stack = [(root, ())]
    while stack:
        item, path = stack.pop()
        if item is None:
            continue
        it = played(item)
        out[path] = it
        kids = list(getattr(it, "items", ())) + list(getattr(it, "animations", ()))
        stack.extend((c, path + (k,)) for k, c in enumerate(kids))
    return out


@contextlib.contextmanager
def _capture(grab: dict):
    real_trackers, real_to_wire = C.Compiler.trackers, CS.Scene.to_wire

    def trackers(self):
        idx = {id(iv): i for i, iv in enumerate(self.core._intervals)}
        by_id = {k: idx[id(iv)] for k, iv in self.intervals.items() if id(iv) in idx}
        grab["map"] = {p: by_id[id(it)] for p, it in _paths(self.root_item).items() if id(it) in by_id}
        grab["labels"] = [iv.label for iv in self.core._intervals]
        return real_trackers(self)

    def to_wire(self):
        out = real_to_wire(self)
        held = []
        stack = [self.root]
        while stack:
            n = stack.pop()
            held.append((n, n._clips))
            n._clips = []
            stack.extend(n.children)
        try:
            grab["stripped"] = real_to_wire(self)
        except Exception:  # noqa: BLE001 - no timing-only wire
            grab["stripped"] = None
        finally:
            for n, clips in held:
                n._clips = clips
        return out

    C.Compiler.trackers, CS.Scene.to_wire = trackers, to_wire
    try:
        yield
    finally:
        C.Compiler.trackers, CS.Scene.to_wire = real_trackers, real_to_wire


def _build(wire: bytes, exe: str):
    with tempfile.TemporaryDirectory(prefix="v3solve") as d:
        w, pkg = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        built = subprocess.run([exe, "build", str(w), "-o", str(pkg)], capture_output=True, text=True)
        if built.returncode != 0:
            codes = sorted({json.loads(x)["code"] for x in built.stderr.splitlines() if x.startswith("{")})
            return None, codes or ["?"]
        dump = json.loads(subprocess.run([exe, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    timing = dump.get("composition", {}).get("timing", {})
    if "intervals" not in timing:
        return ([], []), None  # no timing intervals: a still scene
    labels = [iv.get("label", "") for iv in timing["intervals"]]
    return (labels, [(x["start"], x["end"]) for x in dump["baked"]["solved"]]), None


def _frames(wire: bytes, grab: dict, exe: str) -> dict | None:
    got, codes = _build(wire, exe)
    how[0] = "whole"
    if got is None and not set(codes) & _TIMING_CODES and grab.get("stripped") is not None:
        last_reason[0] = "build: " + ",".join(codes)
        got, codes2 = _build(grab["stripped"], exe)
        how[0] = "timing only"
        if got is None:
            last_reason[0] += "; timing only: " + ",".join(codes2)
    elif got is None:
        last_reason[0] = "build: " + ",".join(codes)
    if got is None:
        how[0] = None
        return None
    labels, spans = got
    if labels != grab["labels"]:
        raise AssertionError("the wire's intervals are not the core's, in order")
    return {k: spans[i] for k, i in grab["map"].items()}


class _Done(Exception):
    pass


def solved(scene, exe: str) -> dict | None:
    """The pre-pass stops the compile right after `pins()`, the timing table complete and no
    clip written (the order the solve page's B1 binds), emits that wire and rolls back."""
    if _busy[0]:
        return None
    _busy[0] = True
    grab: dict = {}
    last_reason[0] = how[0] = None
    real_table, real_refuse, real_after = O.table, O.refuse, C.Compiler._check_member_targets

    def table(compiler):  # the table runs (the compile's hand-over reads it); an order it refuses leaves it empty
        try:
            return real_table(compiler)
        except (SL.OrderRefused, SL.Unmodelled, SL.ManimRaises):
            return O.Owners()

    def after_pins(self):
        idx = {id(iv): i for i, iv in enumerate(self.core._intervals)}
        by_id = {k: idx[id(iv)] for k, iv in self.intervals.items() if id(iv) in idx}
        grab["map"] = {p: by_id[id(it)] for p, it in _paths(self.root_item).items() if id(it) in by_id}
        grab["labels"] = [iv.label for iv in self.core._intervals]
        grab["wire"] = self.core.to_wire()
        raise _Done

    O.table, O.refuse, C.Compiler._check_member_targets = table, (lambda compiler: None), after_pins
    # The measuring hook runs inside the outer compile's `emitting()` block; the pre-pass is a
    # compile of its own, so its hand-over starts outside one, as the real route's would.
    from palladion.mobject import handle as H
    depth, H._EMITTING[0] = H._EMITTING[0], 0
    try:
        try:
            scene._to_wire(LP.TREE_ONLY)
        except _Done:
            pass
        except Exception as e:  # noqa: BLE001 - refused before its timing table is complete: no solve to read
            last_reason[0] = f"compile: {type(e).__name__}: {str(e)[:120]}"
            return None
    finally:
        O.table, O.refuse, C.Compiler._check_member_targets = real_table, real_refuse, real_after
        H._EMITTING[0] = depth
        _busy[0] = False
    if "wire" not in grab:
        last_reason[0] = "compile: no timeline"
        return None
    return _frames(grab["wire"], {**grab, "stripped": None}, exe)


def final(scene, arm, exe: str):
    """`(wire, frames)` of the compile with `arm` as the model now stands; frames None where
    no build answers. Raises what the compile raises."""
    grab: dict = {}
    with _capture(grab):
        wire = scene._to_wire(arm)
    if "map" not in grab:
        return wire, None
    return wire, _frames(wire, grab, exe)


@contextlib.contextmanager
def using(frames: dict | None):
    """Frames by tree path for the model in every compile inside: at each compile's owners
    table (the model's first question), translated to that compile's items."""
    real_table = O.table

    def table(compiler):
        before = SL._SOLVED
        SL._SOLVED = None if frames is None else \
            {id(it): frames[p] for p, it in _paths(compiler.root_item).items() if p in frames}
        compiler._solved_before = before
        return real_table(compiler)

    O.table = table
    try:
        yield
    finally:
        O.table = real_table
        SL._SOLVED = None


def measure(scene, exe: str, arm, read_stop) -> dict:
    """One compile's record: the model's verdict today and with the solve (`read_stop()`, the
    caller's spy on the model's arm, after each compile), and for a compile the solve decides,
    the final package's frames against the frames the model read."""
    # The measuring hook runs inside the outer compile's `emitting()` block; each compile it
    # makes is one of its own, so it starts outside one.
    from palladion.mobject import handle as H

    depth, H._EMITTING[0] = H._EMITTING[0], 0
    try:
        return _measure(scene, exe, arm, read_stop)
    finally:
        H._EMITTING[0] = depth


def _measure(scene, exe: str, arm, read_stop) -> dict:
    import hashlib
    import time

    def side():
        try:
            w = scene._to_wire(arm)
            return {"stop": read_stop(), "sha": hashlib.sha256(w).hexdigest()[:16]}
        except Exception as e:  # noqa: BLE001
            return {"stop": f"raised {type(e).__name__}: {str(e)[:300]}", "sha": None}

    t = time.perf_counter()
    frames = solved(scene, exe)
    rec = {"solve_s": time.perf_counter() - t, "solved": frames is not None, "how": how[0], "why": last_reason[0]}
    rec["today"] = side()
    if frames is None:
        return rec
    with using(frames):
        rec["proto"] = side()
        if rec["proto"]["stop"] is None:
            try:
                _, after = final(scene, arm, exe)
            except Exception as e:  # noqa: BLE001
                rec["final"] = f"raised {type(e).__name__}: {str(e)[:200]}"
            else:
                rec["final_how"] = how[0]
                if after is None:
                    rec["final"] = "no build answered: " + str(last_reason[0])
                else:
                    moved = [(k, frames[k], after[k]) for k in frames if k in after and frames[k] != after[k]]
                    rec["final"] = "same" if not moved else f"{len(moved)} intervals moved"
                    if moved:
                        names = {}
                        for it in getattr(scene, "_timeline_items", lambda: [])():
                            names[id(it)] = getattr(it, "key", None) or type(it).__name__
                        rec["moved"] = [(names.get(k, str(k)), a, b) for k, a, b in moved[:10]]
    return rec


@contextlib.contextmanager
def direct(frames: dict | None, root):
    """Frames by tree path set for the model outside a compile (a test's `_Order` or `run`)."""
    SL._SOLVED = None if frames is None else {id(it): frames[p] for p, it in _paths(root).items() if p in frames}
    try:
        yield
    finally:
        SL._SOLVED = None
