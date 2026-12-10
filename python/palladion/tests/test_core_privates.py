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
    # V6's equations (#62): a node's set properties, snapshotted to undo a failed conversion
    # and copied from an equation to its glyphs; waits for a public accessor of a node's set
    # properties (C1), or V6 moving to the per-property accessors. Moved to glyphs/ with
    # V6's M6 (the lazy base an equation and a text share).
    ("glyphs/typeset.py", "_props"): "a public read/write of a node's set properties (C1)",
    ("glyphs/parts.py", "_props"): "a public read/write of a node's set properties (C1)",
    # #84's membership snapshot: every set property of each node in the trees a
    # conversion touches, restored when it fails.
    ("mobject/membership.py", "_props"): "a public read/write of a node's set properties (C1)",
    # #84's `frame.authored`: the object a node stores for a property, whose identity tells a
    # typeset's centring from a later write of equal numbers (`Node.base` builds a new value).
    ("mobject/frame.py", "_props"): "a public read of the object a node stores for a property (C1)",
    # `Compiler.held`: whether every clip on a node's property is one the compile wrote (an
    # animation may write one on the node directly), counted; `Compiler.outside`: what a
    # node's clips read, for the transaction to restore; `Compiler._touch` and
    # `restore_enrolled`: a node outside the transaction the compile writes clips on, its
    # clips put back (or a transaction that takes a node once the block has begun, C1).
    ("timeline/compile.py", "_clips"): "K9's `Node.clips(prop=None)`",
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
