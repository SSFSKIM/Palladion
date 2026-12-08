"""The SDK reaches the core only through its public names (C3 V3, M3): no code outside
`python/palladion/core/` reads or writes an underscore attribute the core defines on its
objects (`node._props`, `scene._intervals`, ...). The core changes those freely; what the
SDK needs from it is an accessor (`Scene.compiling`, `site=`, `Node.base`).

The scan is an AST walk of every SDK source file, tests included. A name counts as the
core's when a core module defines it as an attribute of its objects (an assignment to
`self._x`, a class attribute or method `_x`). An access `obj._x` outside the core fails
with its file and line, unless `obj` is `self` or `cls` in a class that defines `_x`
itself (its own attribute, which happens to share the name).

`ALLOWED` lists what has no public accessor yet, each with the accessor it waits for.
"""

from __future__ import annotations

import ast
from pathlib import Path

PY = Path(__file__).resolve().parents[1]  # python/palladion
CORE = PY / "core"

# file (relative to python/palladion), attribute -> the accessor it waits for.
ALLOWED = {
    ("mobject/copying.py", "_props"): "a copy of a node (its authored properties, no clips): Node.copy() or "
                                      "copy.copy support in the core",
    ("mobject/copying.py", "_clips"): "the same: a copied node starts with no clips",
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
        for child in ast.iter_child_nodes(node):
            visit(child, own)

    visit(tree, set())
    return out


def test_the_sdk_uses_no_underscore_attribute_of_the_core() -> None:
    core = _core_names()
    assert {"_props", "_clips", "_intervals", "_constraints", "_cues", "_grouped", "_narrations", "_blobs"} <= core
    found, allowed_seen = [], set()
    for f in sorted(PY.rglob("*.py")):
        rel = f.relative_to(PY).as_posix()
        if rel.startswith("core/"):
            continue
        for line, attr in _hits(f, core):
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
                   "        return self._frame, node._props, scene._intervals, node._frame\n")
    assert _hits(src, _core_names()) == [(5, "_props"), (5, "_intervals"), (5, "_frame")]
