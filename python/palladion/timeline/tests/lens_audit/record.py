"""The lens audit's record run (the lens plan's first task, `docs/doperpowers/plans/2026-12-11-p1-c3-v3-lens.md`):
every family read made inside a compile, with its caller and whether an item was in context.

`install()` replaces `Mobject._submobjects` by a recording property and wraps `get_family`,
`Mobject.family_nodes`, the module function `family_nodes`, `members_now` and every class's
`submobjects` getter. A read is recorded only inside a compile (`compile.wire`), and only
the outermost (the reads a wrapped read makes itself are its own). Its key: the read's kind,
its caller (`file:line:function`, the first frame outside the recorder), the item in context
(the nearest frame up the stack whose `self` is a timeline `Item`: `Class.method`, else
None) and the compiler's phase (the nearest `Compiler` method). At exit the counts go to
`$LENS_AUDIT_DIR/reads.<pid>.json`. As a pytest plugin (`-p
palladion.timeline.tests.lens_audit.record`) it installs itself at configure. Not collected
by the suite; it changes no read's answer."""
from __future__ import annotations

import atexit
import collections
import json
import os
import sys
from pathlib import Path

_COUNTS: collections.Counter = collections.Counter()
_STATE = {"compiling": 0, "inside": 0}
_HERE = os.path.abspath(__file__)


def _context(frame) -> tuple:
    from palladion.timeline.animation import Item
    from palladion.timeline.compile import Compiler

    item = phase = None
    f = frame
    while f is not None and (item is None or phase is None):
        me = f.f_locals.get("self")
        if item is None and isinstance(me, Item):
            item = f"{type(me).__name__}.{f.f_code.co_name}"
        if phase is None and isinstance(me, Compiler):
            phase = f.f_code.co_name
        f = f.f_back
    return item, phase


def _caller(frame) -> str:
    f = frame
    while f is not None and os.path.abspath(f.f_code.co_filename) == _HERE:
        f = f.f_back
    if f is None:
        return "?"
    path = f.f_code.co_filename
    cut = path.find("palladion/")
    return f"{path[cut:] if cut >= 0 else path}:{f.f_lineno}:{f.f_code.co_name}"


def _record(kind: str) -> None:
    if not _STATE["compiling"] or _STATE["inside"]:
        return
    frame = sys._getframe(2)
    item, phase = _context(frame)
    _COUNTS[(kind, _caller(frame), item, phase)] += 1


def _wrap(fn, kind: str):
    def wrapped(*args, **kwargs):
        _record(kind)
        _STATE["inside"] += 1
        try:
            return fn(*args, **kwargs)
        finally:
            _STATE["inside"] -= 1

    wrapped.__wrapped__ = fn
    return wrapped


def install() -> None:
    from palladion.mobject import handle as H
    from palladion.mobject import membership as MS
    from palladion.timeline import compile as C

    def get(self):
        _record("_submobjects")
        return self.__dict__["_submobjects"]

    def put(self, value):
        self.__dict__["_submobjects"] = value

    H.Mobject._submobjects = property(get, put)
    H.Mobject.get_family = _wrap(H.Mobject.get_family, "get_family")
    H.Mobject.family_nodes = _wrap(H.Mobject.family_nodes, "Mobject.family_nodes")
    for mod_name, mod in list(sys.modules.items()):
        if not mod_name.startswith("palladion") or mod is None:
            continue
        for name, real, kind in (("family_nodes", H.family_nodes, "family_nodes"),
                                 ("members_now", MS.members_now, "members_now")):
            if getattr(mod, name, None) is real:
                setattr(mod, name, _wrap(real, kind))
    seen = set()
    stack = [H.Mobject]
    while stack:
        cls = stack.pop()
        stack.extend(cls.__subclasses__())
        prop = cls.__dict__.get("submobjects")
        if isinstance(prop, property) and id(prop) not in seen:
            seen.add(id(prop))
            setattr(cls, "submobjects", property(_wrap(prop.fget, f"{cls.__name__}.submobjects"), prop.fset))
    real_wire = C.wire

    def wire(*args, **kwargs):
        _STATE["compiling"] += 1
        try:
            return real_wire(*args, **kwargs)
        finally:
            _STATE["compiling"] -= 1

    C.wire = wire
    for mod_name, mod in list(sys.modules.items()):
        if mod_name.startswith("palladion") and mod is not None and getattr(mod, "wire", None) is real_wire:
            setattr(mod, "wire", wire)
    atexit.register(dump)


def dump() -> None:
    out = Path(os.environ.get("LENS_AUDIT_DIR", "."))
    out.mkdir(parents=True, exist_ok=True)
    rows = [{"kind": k, "caller": c, "item": i, "phase": p, "n": n} for (k, c, i, p), n in _COUNTS.items()]
    (out / f"reads.{os.getpid()}.json").write_text(json.dumps(rows))


def pytest_configure(config):  # the pytest plugin's hook
    install()
