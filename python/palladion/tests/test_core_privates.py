"""The SDK reaches the core only through its public names (C3 V3, M3): no code of C3's
(outside the core and C1's packages beside it, `C1_OWNED`) reads or writes an underscore attribute the core defines on its
objects (`node._props`, `scene._intervals`, ...). The core changes those freely; what the
SDK needs from it is an accessor (`Scene.compiling`, `site=`, `Node.base`).

The scan is an AST walk of every SDK source file, tests included. A name counts as the
core's when a core module defines it as an attribute of its objects (an assignment to
`self._x`, a class attribute or method `_x`). An access `obj._x` outside the core fails
with its file and line, unless `obj` is `self` or `cls` in a class that defines `_x`
itself (its own attribute, which happens to share the name); so do the same name given
as a literal to `getattr`, `setattr`, `hasattr` or `delattr`, and a subscript
`vars(obj)["_x"]` or `obj.__dict__["_x"]`. A name the SDK also defines on its own
classes (`Mobject._copied`, a handle's hook) is the SDK's wherever it is read: the scan
cannot tell an SDK handle from a core object, and the core's names this test exists for
(`_props`, `_clips`, ...) must never become such a name.

`ALLOWED` lists what has no public accessor yet, each with the accessor it waits for.
"""

from __future__ import annotations

import ast
from pathlib import Path

PY = Path(__file__).resolve().parents[1]  # python/palladion
CORE = PY / "core"
# C1's packages beside the core (FD2): the core's owner reads its own privates there.
C1_OWNED = ("core/", "ir/", "expr/", "client/", "runner/")

# file (relative to python/palladion), attribute -> the accessor it waits for.
ALLOWED: dict[tuple[str, str], str] = {
    # #84's membership snapshot: every set property of each node in the trees a
    # conversion touches, restored when it fails.
    ("mobject/membership.py", "_props"): "a public read/write of a node's set properties (C1)",
    # #84's `frame.authored`: the object a node stores for a property, whose identity tells a
    # typeset's centring from a later write of equal numbers (`Node.base` builds a new value).
    ("mobject/frame.py", "_props"): "a public read of the object a node stores for a property (C1)",
    # What a room of a changing item was measured from: the stored objects, whose identity tells an edit.
    ("layout/rooms.py", "_props"): "a public read of the object a node stores for a property (C1)",
    # The freeze's motion check: where a pose of the layout may move a node a path's points read.
    ("timeline/compile.py", "_layout_poses"): "a public read of the scene's layout poses (C1)",
    # A trail's: where a pose of the layout puts a row's items elsewhere at once.
    ("timeline/trails.py", "_layout_poses"): "a public read of the scene's layout poses (C1)",
    # The copy of a row that an instant's edit measures by: the poses that lay out the row, for the copy.
    ("timeline/mapped.py", "_layout_poses"): "a public way to lay out a copy of a row as the row (C1)",
    # The edits of live places and instants, taken in the order their intervals were listed.
    ("timeline/mapped.py", "_intervals"): "a public order of the scene's intervals (C1)",
    # Whether anything in the scene is held to a time, which can squeeze a short step to no frame.
    ("timeline/mapped.py", "_constraints"): "a public read of the scene's constraints (C1)",
    # Presence's check of an object kept off: where a pose of the layout may move a node it reads.
    ("timeline/presence.py", "_layout_poses"): "a public read of the scene's layout poses (C1)",
    # A text written on its own lines for the wire: the poses that name it name its group.
    ("layout/lettered.py", "_layout_poses"): "a public way to name another node in the scene's layout poses (C1)",
}

# Private names of one C3 lane read from another, pinned so that a rename fails here, with
# its reader, rather than at the reader's first run. (reader, owner, name) -> what replaces the
# read; `Class.name` is a method or class attribute, a bare name a module-level one. A pin
# catches a rename, not a change of what the name does: the head that changes the rule a
# pinned read copies moves the reader onto a public read and drops its pins.
PINNED: dict[tuple[str, str, str], str] = {
    # V5's `_unproved` (head 1): the hold clusters `suspension_spans` gives no span, read with
    # the rule it uses. V3's span-correction head adds that read to `Compiler` and drops these.
    ("animation/schedule.py", "timeline/compile.py", "_clusters"): "V3's public read of unproved suspensions",
    ("animation/schedule.py", "timeline/compile.py", "Compiler._ordered"): "V3's public read of unproved suspensions",
    ("animation/schedule.py", "timeline/presence.py", "_Event"): "V3's public read of unproved suspensions",
    ("animation/schedule.py", "timeline/presence.py", "PresenceMixin.canonical"):
        "V3's public read of unproved suspensions",
}


def _defined(tree: ast.AST) -> set[str]:
    """Underscore names a module defines on its objects: `self._x = ...`, and class-level
    `_x` attributes and methods (dunders excluded)."""
    out: set[str] = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.ClassDef):
            for b in node.body:
                if isinstance(b, (ast.FunctionDef, ast.AsyncFunctionDef)) and _private(b.name):
                    out.add(b.name)
                elif isinstance(b, ast.Assign):
                    out.update(t.id for t in b.targets if isinstance(t, ast.Name) and _private(t.id))
                elif isinstance(b, ast.AnnAssign) and isinstance(b.target, ast.Name) and _private(b.target.id):
                    out.add(b.target.id)
        elif isinstance(node, (ast.Assign, ast.AugAssign, ast.AnnAssign)):
            targets = node.targets if isinstance(node, ast.Assign) else [node.target]
            for t in targets:
                if isinstance(t, ast.Attribute) and isinstance(t.value, ast.Name) and t.value.id == "self" \
                        and _private(t.attr):
                    out.add(t.attr)
    return out


def _private(name: str) -> bool:
    return name.startswith("_") and not name.startswith("__")


def _core_names() -> set[str]:
    names: set[str] = set()
    for f in CORE.glob("*.py"):
        names |= _defined(ast.parse(f.read_text(), str(f)))
    return names


def _sdk_files() -> list[tuple[str, Path]]:
    files = [(f.relative_to(PY).as_posix(), f) for f in sorted(PY.rglob("*.py"))]
    return [(rel, f) for rel, f in files if not rel.startswith(C1_OWNED)]


def _sdk_names() -> set[str]:
    """Underscore names the SDK defines on its own classes (tests included)."""
    names: set[str] = set()
    for _, f in _sdk_files():
        names |= _defined(ast.parse(f.read_text(), str(f)))
    return names


def _own_names(cls: ast.ClassDef) -> set[str]:
    return _defined(ast.Module(body=[cls], type_ignores=[]))


def _hits(path: Path, core: set[str]) -> list[tuple[int, str]]:
    tree = ast.parse(path.read_text(), str(path))
    out = []

    def visit(node: ast.AST, own: set[str]) -> None:
        if isinstance(node, ast.ClassDef):
            own = own | _own_names(node)
        if isinstance(node, ast.Attribute) and node.attr in core:
            mine = isinstance(node.value, ast.Name) and node.value.id in ("self", "cls") and node.attr in own
            if not mine:
                out.append((node.lineno, node.attr))
        name, obj = _named(node)
        if name in core and not (isinstance(obj, ast.Name) and obj.id in ("self", "cls") and name in own):
            out.append((node.lineno, name))
        for child in ast.iter_child_nodes(node):
            visit(child, own)

    visit(tree, set())
    return out


def _named(node: ast.AST) -> tuple[str | None, ast.AST | None]:
    """An attribute named by a literal: `getattr(obj, "_x", ...)` (and setattr, hasattr,
    delattr), `vars(obj)["_x"]`, `obj.__dict__["_x"]`."""
    if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) \
            and node.func.id in ("getattr", "setattr", "hasattr", "delattr") and len(node.args) >= 2 \
            and isinstance(node.args[1], ast.Constant) and isinstance(node.args[1].value, str):
        return node.args[1].value, node.args[0]
    if isinstance(node, ast.Subscript) and isinstance(node.slice, ast.Constant) \
            and isinstance(node.slice.value, str):
        v = node.value
        if isinstance(v, ast.Call) and isinstance(v.func, ast.Name) and v.func.id == "vars" and v.args:
            return node.slice.value, v.args[0]
        if isinstance(v, ast.Attribute) and v.attr == "__dict__":
            return node.slice.value, v.value
    return None, None


def test_the_sdk_uses_no_underscore_attribute_of_the_core() -> None:
    core = _core_names()
    watched = {"_props", "_clips", "_intervals", "_constraints", "_cues", "_grouped", "_narrations", "_blobs"}
    assert watched <= core
    shared = core & _sdk_names()  # the SDK's own names too (a handle's `_copied`): read as the SDK's
    assert not shared & watched, f"the SDK defines a core private on its own classes: {shared & watched}"
    found, allowed_seen = [], set()
    for rel, f in _sdk_files():
        for line, attr in _hits(f, core - shared):
            if (rel, attr) in ALLOWED:
                allowed_seen.add((rel, attr))
                continue
            found.append(f"python/palladion/{rel}:{line}: .{attr}")
    assert not found, "underscore attributes of the core used outside it:\n" + "\n".join(found)
    assert allowed_seen == set(ALLOWED), f"allowed but no longer used (remove them): {set(ALLOWED) - allowed_seen}"


def test_the_scan_names_what_it_finds(tmp_path) -> None:
    src = tmp_path / "x.py"
    src.write_text("class A:\n"
                   "    def __init__(self):\n"
                   "        self._frame = 1\n"
                   "    def f(self, node, scene):\n"
                   "        return self._frame, node._props, scene._intervals, node._frame\n"
                   "    def g(self, node):\n"
                   "        return getattr(node, '_clips', None), vars(node)['_props'], node.__dict__['_clips']\n")
    assert _hits(src, _core_names()) == [(5, "_props"), (5, "_intervals"), (5, "_frame"), (7, "_clips"),
                                         (7, "_props"), (7, "_clips")]


def _module(rel: str) -> str:
    return "palladion." + rel.removesuffix(".py").replace("/", ".")


def _defines(tree: ast.Module, name: str) -> bool:
    """`name` (`f`, or `Class.f`) is defined at the top of `tree`, or on that class."""
    cls, _, attr = name.rpartition(".")
    body = tree.body
    if cls:
        body = next((b.body for b in tree.body if isinstance(b, ast.ClassDef) and b.name == cls), [])
    for b in body:
        if isinstance(b, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)) and b.name == attr:
            return True
        targets = b.targets if isinstance(b, ast.Assign) else [b.target] if isinstance(b, ast.AnnAssign) else []
        if any(isinstance(t, ast.Name) and t.id == attr for t in targets):
            return True
    return False


def _reads(tree: ast.Module, owner: str, name: str) -> bool:
    """`tree` imports `name` from `owner` (a module-level name), or reads `.name` (a method)."""
    cls, _, attr = name.rpartition(".")
    for node in ast.walk(tree):
        if not cls and isinstance(node, ast.ImportFrom) and node.module == _module(owner) \
                and any(a.name == attr for a in node.names):
            return True
        if cls and isinstance(node, ast.Attribute) and node.attr == attr:
            return True
    return False


def test_a_private_read_across_lanes_is_pinned_where_it_is_defined_and_read() -> None:
    """Each pinned name is still defined by its owner and still read by its reader: a rename
    fails here with both files named, and a pin whose read is gone must be removed."""
    gone, stale = [], []
    for (reader, owner, name), _ in PINNED.items():
        if not _defines(ast.parse((PY / owner).read_text()), name):
            gone.append(f"python/palladion/{owner} no longer defines {name}, read by python/palladion/{reader}")
        if not _reads(ast.parse((PY / reader).read_text()), owner, name):
            stale.append(f"python/palladion/{reader} no longer reads {name}: remove its pin")
    assert not gone, "a pinned private read lost its name:\n" + "\n".join(gone)
    assert not stale, "pinned but no longer read:\n" + "\n".join(stale)


def test_the_pin_names_a_lost_name_and_a_stale_pin(tmp_path) -> None:
    owner = ast.parse("def _f():\n    pass\nclass C:\n    def _m(self):\n        pass\n")
    reader = ast.parse("def g(c):\n    from palladion.timeline.compile import _f\n    return c._m()\n")
    assert _defines(owner, "_f") and _defines(owner, "C._m")
    assert not _defines(owner, "_g") and not _defines(owner, "D._m") and not _defines(owner, "_m")
    assert _reads(reader, "timeline/compile.py", "_f") and _reads(reader, "timeline/compile.py", "C._m")
    assert not _reads(reader, "timeline/presence.py", "_f") and not _reads(reader, "timeline/compile.py", "C._n")
