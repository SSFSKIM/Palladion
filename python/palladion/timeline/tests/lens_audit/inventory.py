"""Join the recorder's observations to the static family-read inventory.

Run with the directory of reads.*.json as the argument. With --lines instead,
write the list of line addresses for the recorder's optional LENS_AUDIT_LINES.
Paths are relative to python/ and never identify the checkout used to run it.
"""

from __future__ import annotations

import ast
import collections
import json
import sys
from pathlib import Path

SDK = Path(__file__).resolve().parents[3]
READS = frozenset(("family_nodes", "get_family", "family_members_with_points", "submobjects",
                   "_submobjects", "_placed_members", "_geometry_children", "_geometry_family",
                   "reachable", "members_now", "split"))


def candidates(source, path):
    """Plain access, imported helper calls and literal getattr/dict lookups."""
    tree = ast.parse(source)
    scopes = []

    def walk(node):
        scope = isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef))
        if scope:
            scopes.append(node.name)
        name = None
        if isinstance(node, ast.Attribute) and isinstance(node.ctx, ast.Load):
            name = node.attr
        elif isinstance(node, ast.Call):
            if isinstance(node.func, ast.Name):
                name = node.func.id
                if name == "getattr" and len(node.args) >= 2 and isinstance(node.args[1], ast.Constant):
                    name = node.args[1].value
            elif isinstance(node.func, ast.Attribute) and node.func.attr == "get" and node.args:
                if isinstance(node.args[0], ast.Constant):
                    name = node.args[0].value
        elif isinstance(node, ast.Subscript) and isinstance(node.ctx, ast.Load) and isinstance(node.slice, ast.Constant):
            name = node.slice.value
        if name in READS:
            yield f"{path}:{node.lineno}", ".".join(scopes), name
        for child in ast.iter_child_nodes(node):
            yield from walk(child)
        if scope:
            scopes.pop()

    yield from walk(tree)


def static():
    for path in sorted(SDK.rglob("*.py")):
        relative = path.relative_to(SDK.parent)
        if "tests" not in relative.parts and relative.name != "schema_fb.py":
            yield from candidates(path.read_text(), relative.as_posix())


def inventory(folder):
    locations = collections.defaultdict(set)
    runs = collections.defaultdict(set)
    for address, scope, kind in static():
        locations[address].add((scope, kind))
    for path in sorted(folder.glob("reads.*.json")):
        for row in json.loads(path.read_text()):
            caller = row["caller"]
            if not caller.startswith("palladion/") or "/tests/" in caller:
                continue
            address, _, fn = caller.rpartition(":")
            if address not in locations:
                locations[address].add((fn, row["kind"]))
            runs[address].add((row["phase"] or "-", row["item"] or "-", row["sub"]))
    if not runs:
        raise ValueError("no recorded compile reads; supply the directory of reads.*.json")
    for address, readers in locations.items():
        for scope, kind in sorted(readers):
            yield address, scope, kind, sorted(runs[address])


if __name__ == "__main__":
    if sys.argv[1] == "--lines":
        print(json.dumps(sorted({key for key, _, _ in static()})))
    else:
        for entry in inventory(Path(sys.argv[1])):
            print(json.dumps(entry))
