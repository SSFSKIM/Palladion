"""The lens audit's record run (the lens plan's first task, `docs/doperpowers/plans/2026-12-11-p1-c3-v3-lens.md`):
every family read made inside a compile, with its caller and whether an item was in context.

`install()` replaces `Mobject._submobjects` by a recording property and wraps `get_family`,
`Mobject.family_nodes`, the module function `family_nodes`, `members_now` and every class's
`submobjects` getter. A read is recorded only inside a compile (`compile.wire`), and only
the outermost (the reads a wrapped read makes itself are its own). Its key: the read's kind,
its caller (`file:line:function`, the first frame outside the recorder), the item in context
(the nearest frame up the stack whose `self` is a timeline `Item`: `Class.method`, else
None) and the compiler's phase (the nearest `Compiler` method) and whether the handle may be substituted there (`_sub`:
"meets" where the read's subjects' authored families meet an owner, a source or a target
of a write in the compile's owners' table, "apart" where they meet none, "none" where the
table holds no write, "early" before the table is made: a proxy over the whole compile,
not the item's own moment). At exit the counts go to
`$LENS_AUDIT_DIR/reads.<pid>.json`. As a pytest plugin (`-p
palladion.timeline.tests.lens_audit.record`) it installs itself at configure. Not collected
by the suite; it changes no read's answer."""
from __future__ import annotations

import atexit
import collections
import json
import os
import sys
import weakref
from pathlib import Path

_COUNTS: collections.Counter = collections.Counter()
_STATE = {"compiling": 0, "inside": 0}
_HERE = os.path.abspath(__file__)


def _context(frame) -> tuple:
    from palladion.timeline.animation import Item
    from palladion.timeline.compile import Compiler

    item = phase = compiler = None
    f = frame
    while f is not None and (item is None or compiler is None):
        code = f.f_code
        # a frame's `f_locals` is cached on the frame and holds what it names: read it only
        # where a method's `self` or `wire`'s `compiler` is wanted, never a test's own frame
        if not ((code.co_argcount and code.co_varnames[0] == "self") or code.co_name == "wire"):
            f = f.f_back
            continue
        loc = f.f_locals
        me = loc.get("self")
        if item is None and isinstance(me, Item):
            item = f"{type(me).__name__}.{f.f_code.co_name}"
        if compiler is None and isinstance(me, Compiler):
            phase, compiler = f.f_code.co_name, me
        elif compiler is None and f.f_code.co_name == "wire" and isinstance(loc.get("compiler"), Compiler):
            phase, compiler = "wire", loc["compiler"]
        f = f.f_back
    return item, phase, compiler


_WRITTEN: dict = {}  # id(compiler) -> (a weak reference to it, ids of every owner, source and target its table's writes name)


def _sub(compiler, subjects) -> str:
    if compiler is None or "_owners" not in compiler.__dict__:
        return "early"
    got = _WRITTEN.get(id(compiler))
    if got is None or got[0]() is not compiler:
        ids = set()
        for e in getattr(compiler.owners, "edges", ()):
            ids.update(id(x) for x in (e.owner, e.source, e.target) if x is not None)
        got = _WRITTEN[id(compiler)] = (weakref.ref(compiler), ids)
    if not got[1]:
        return "none"
    seen, stack = set(), list(subjects)
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        if id(m) in got[1]:
            return "meets"
        stack.extend(getattr(m, "__dict__", {}).get("_submobjects", ()) or ())
    return "apart"


def _caller(frame) -> str:
    f = frame
    while f is not None and os.path.abspath(f.f_code.co_filename) == _HERE:
        f = f.f_back
    if f is None:
        return "?"
    path = f.f_code.co_filename
    cut = path.find("palladion/")
    return f"{path[cut:] if cut >= 0 else path}:{f.f_lineno}:{f.f_code.co_name}"


def _record(kind: str, subjects=()) -> None:
    if not _STATE["compiling"] or _STATE["inside"]:
        return
    _STATE["inside"] += 1
    try:
        frame = sys._getframe(2)
        item, phase, compiler = _context(frame)
        _COUNTS[(kind, _caller(frame), item, phase, _sub(compiler, subjects))] += 1
    finally:
        _STATE["inside"] -= 1


def _subjects(args) -> list:
    first = args[0] if args else None
    return list(first) if isinstance(first, (list, tuple)) else [first] if first is not None else []


def _wrap(fn, kind: str):
    def wrapped(*args, **kwargs):
        _record(kind, _subjects(args))
        _STATE["inside"] += 1
        try:
            return fn(*args, **kwargs)
        finally:
            _STATE["inside"] -= 1

    wrapped.__wrapped__ = fn
    return wrapped


def _classes() -> list:
    """Every class the SDK's modules define, each module imported first (tests' aside)."""
    import importlib
    import inspect
    import pkgutil

    import palladion

    for m in pkgutil.walk_packages(palladion.__path__, "palladion."):
        if ".tests" not in m.name:
            try:
                importlib.import_module(m.name)
            except Exception:  # noqa: BLE001 - a module that needs what this host lacks holds no read the run makes
                pass
    out = []
    for name, mod in list(sys.modules.items()):
        if name.startswith("palladion.") and ".tests" not in name and mod is not None:
            out += [c for _, c in inspect.getmembers(mod, inspect.isclass) if c.__module__ == name]
    return out


def install() -> None:
    from palladion.animation import updaters
    from palladion import expr

    from palladion.mobject import handle as H
    from palladion.mobject import membership as MS
    from palladion.timeline import compile as C

    # The release tracer and site capture distinguish SDK from author by
    # filename. A recorder frame is neither a new author read nor a call
    # site. Classify this one file only, for the lifetime of the plugin.
    def include_recorder(internal):
        return lambda path: path == _HERE or internal(path)

    updaters._internal = include_recorder(updaters._internal)
    expr._internal = include_recorder(expr._internal)

    for cls in _classes():  # every class's own member-list property (a selection's, a view's, a styled run's)
        for name in ("_submobjects", "submobjects"):
            prop = cls.__dict__.get(name)
            if isinstance(prop, property):
                setattr(cls, name, property(_wrap(prop.fget, f"{cls.__name__}.{name}"), prop.fset, prop.fdel))

    def get(self):  # the base's member list is an instance attribute (`Mobject.__init__`)
        _record("_submobjects", [self])
        return self.__dict__["_submobjects"]

    def put(self, value):
        self.__dict__["_submobjects"] = value

    H.Mobject._submobjects = property(get, put)
    H.Mobject.get_family = _wrap(H.Mobject.get_family, "get_family")
    H.Mobject.family_nodes = _wrap(H.Mobject.family_nodes, "Mobject.family_nodes")
    helpers = (("family_nodes", H.family_nodes), ("members_now", MS.members_now))
    for mod_name, mod in list(sys.modules.items()):
        if not mod_name.startswith("palladion") or mod is None:
            continue
        for name, real in helpers:
            if vars(mod).get(name) is real:
                setattr(mod, name, _wrap(real, name))
    real_wire = C.wire

    def wire(*args, **kwargs):
        _STATE["compiling"] += 1
        try:
            return real_wire(*args, **kwargs)
        finally:
            _STATE["compiling"] -= 1
            if not _STATE["compiling"]:
                _WRITTEN.clear()  # no compiler outlives its compile through the recorder

    C.wire = wire
    for mod_name, mod in list(sys.modules.items()):
        if mod_name.startswith("palladion") and mod is not None and getattr(mod, "wire", None) is real_wire:
            setattr(mod, "wire", wire)
    atexit.register(dump)


def dump() -> None:
    out = Path(os.environ.get("LENS_AUDIT_DIR", "."))
    out.mkdir(parents=True, exist_ok=True)
    rows = [{"kind": k, "caller": c, "item": i, "phase": p, "sub": s, "n": n}
            for (k, c, i, p, s), n in _COUNTS.items()]
    (out / f"reads.{os.getpid()}.json").write_text(json.dumps(rows))
    if _LINES:
        lines = [{"file": f, "line": n, "inside": i, "outside": o} for (f, n), (i, o) in _LINES.items() if i or o]
        (out / f"lines.{os.getpid()}.json").write_text(json.dumps(lines))


_LINES: dict = {}  # (abs file, line) -> [run inside a compile, run outside one], for the watched sites


def watch_lines() -> None:
    """Line coverage of the crude grep's sites (`$LENS_AUDIT_LINES`: a JSON list of
    `palladion/...:line`), split by whether a compile was running: what tells a site no
    compile reached from one the run never ran. `sys.monitoring`'s LINE events, each other
    location disabled at its first event."""
    spec = os.environ.get("LENS_AUDIT_LINES")
    if not spec:
        return
    import palladion

    root = os.path.dirname(os.path.dirname(os.path.abspath(palladion.__file__)))
    for site in json.loads(Path(spec).read_text()):
        path, line = site.rsplit(":", 1)
        _LINES[(os.path.join(root, path), int(line))] = [False, False]
    mon = sys.monitoring
    tool = mon.COVERAGE_ID
    mon.use_tool_id(tool, "lens_audit")

    def on_line(code, line):
        got = _LINES.get((code.co_filename, line))
        if got is None:
            return mon.DISABLE
        got[0 if _STATE["compiling"] else 1] = True
        return mon.DISABLE if got[0] and got[1] else None

    mon.register_callback(tool, mon.events.LINE, on_line)
    mon.set_events(tool, mon.events.LINE)


def pytest_configure(config):  # the pytest plugin's hook
    install()
    watch_lines()
