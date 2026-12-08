"""Structure: what the typesetting library reports about an equation, without its outlines (C3 AD9).

Per typeset item, in the typesetter's order: its ink box, its placed origin, its
source byte range and syntax node, its glyph and font ids and whether it is a rule;
and the syntax tree (parent, source range, kind). Lengths are in em, y up, origin at
the left end of the first baseline, as the library's C interface has them. No
outline reaches Python.

A **structure provider** is the measure provider of `palladion.mobject.typeset`
answering one more question, `structure(request) -> Structure` (V6's method on Z4's
provider). Structure is authoritative from whoever will typeset (AD9): for the
in-process engine that is the typesetting library. Until `K9`'s `measure` returns
structure over the daemon, `TypesetToolProvider` asks the library's own tool
(`pld-typeset-corpus`) the same question of the same library, so the glyphs an
equation declares are the items the build will typeset. `RecordedStructure` stands
in for tests.

What the tool does not give today, and what is derived instead (reported to the
design session for K9's `measure`): an item's syntax node index and its placed origin
come from the tool's `one` mode, which prints the origin to 1e-3 em; an item's shape
signature (AD8) is not given at all, so `Item.shape` is None; an item with no ink is
dropped by the tool's `items` mode and recovered from `one`.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

from palladion.mobject.typeset import MeasureProvider, TypesetRequest, measure_provider

UNKNOWN = 0xFFFFFFFF


@dataclass(frozen=True)
class Item:
    """One typeset item. `source` is its byte range in the request's source, None when
    unknown; `node` its syntax node's index, None when it has none; `ink` its ink box
    `(x0, y0, x1, y1)` in em, None when it has no ink; `origin` where its outline's
    origin is placed."""

    source: tuple[int, int] | None
    node: int | None
    ink: tuple[float, float, float, float] | None
    origin: tuple[float, float] = (0.0, 0.0)
    rule: bool = False
    glyph: int | None = None
    font: str | None = None
    shape: bytes | None = None


@dataclass(frozen=True)
class SyntaxNode:
    parent: int | None
    start: int
    end: int
    kind: str


@dataclass(frozen=True)
class Structure:
    items: tuple[Item, ...]
    syntax: tuple[SyntaxNode, ...] = ()
    ink: tuple[float, float, float, float] | None = None
    _children: dict = field(default=None, compare=False, repr=False)

    def __post_init__(self) -> None:
        if self.ink is None:
            inks = [it.ink for it in self.items if it.ink is not None]
            if inks:
                object.__setattr__(self, "ink", (min(b[0] for b in inks), min(b[1] for b in inks),
                                                 max(b[2] for b in inks), max(b[3] for b in inks)))
        children: dict[int | None, list[int]] = {}
        for i, n in enumerate(self.syntax):
            children.setdefault(n.parent, []).append(i)
        object.__setattr__(self, "_children", children)

    def keys(self) -> list[tuple[int, int, int]]:
        """Each item's glyph key (AD9): its source range, (UNKNOWN, UNKNOWN) when unknown,
        and its ordinal among the items sharing that range, in the typesetter's order."""
        seen: dict[tuple[int, int], int] = {}
        out = []
        for it in self.items:
            r = it.source if it.source is not None else (UNKNOWN, UNKNOWN)
            out.append((r[0], r[1], seen.get(r, 0)))
            seen[r] = seen.get(r, 0) + 1
        return out

    def children(self, node: int | None) -> list[int]:
        return self._children.get(node, [])

    def subtree(self, node: int) -> set[int]:
        out, stack = set(), [node]
        while stack:
            n = stack.pop()
            out.add(n)
            stack.extend(self.children(n))
        return out


def ask_structure(request: TypesetRequest) -> Structure:
    """The structure of `request` from the current provider, naming what to set when it
    cannot answer."""
    p = measure_provider()
    ask = getattr(p, "structure", None)
    if not callable(ask):
        what = "none is set" if p is None else f"{type(p).__name__} answers only ink_box"
        raise RuntimeError(f"the parts of {request.source!r} need its structure from a provider, and {what}: set "
                           "palladion.tex.TypesetToolProvider() with palladion.mobject.set_measure_provider (the "
                           "daemon's measure once K9 returns structure; RecordedStructure in tests)")
    return ask(request)


class RecordedStructure(MeasureProvider):
    """Structures recorded beforehand, by source (tests): the ink box is their items'."""

    def __init__(self, structures: dict[str, Structure]):
        self.structures = dict(structures)

    def structure(self, request: TypesetRequest) -> Structure:
        if request.kind != "math":
            raise NotImplementedError(f"the structure of a {request.kind} request is C2's text mobjects'")
        try:
            return self.structures[request.source]
        except KeyError:
            raise KeyError(f"no recorded structure for {request.source!r}") from None

    def ink_box(self, request: TypesetRequest):
        ink = self.structure(request).ink
        return ink if ink is not None else (0.0, 0.0, 0.0, 0.0)


TOOL_ENV = "PALLADION_TYPESET_TOOL"
_ROOT = Path(__file__).resolve().parents[3]
_ONE_ITEM = re.compile(r"^\s+(-?\d+) (\S+) rule=(true|false) at \((-?[0-9.]+),(-?[0-9.]+)\) scale (-?[0-9.]+) "
                       r"node (\d+) ")
_ONE_INK = re.compile(r"^box: .* ink \[([^\]]*)\]")


def typeset_tool() -> str | None:
    """`pld-typeset-corpus`: $PALLADION_TYPESET_TOOL, else this checkout's release build."""
    p = os.environ.get(TOOL_ENV) or str(_ROOT / "build" / "release" / "cargo" / "release" / "pld-typeset-corpus")
    return p if os.path.isfile(p) else None


class TypesetToolProvider(MeasureProvider):
    """Ink boxes and structure from the typesetting library's own tool, for equations
    the in-process engine typesets; cached by source."""

    def __init__(self, exe: str | None = None):
        exe = exe or typeset_tool()
        if exe is None:
            raise FileNotFoundError(f"no pld-typeset-corpus: build the release preset, or set {TOOL_ENV}")
        self.exe = exe
        self._cache: dict[str, Structure] = {}

    def ink_box(self, request: TypesetRequest):
        ink = self.structure(request).ink
        return ink if ink is not None else (0.0, 0.0, 0.0, 0.0)

    def structure(self, request: TypesetRequest) -> Structure:
        if request.kind != "math":
            raise NotImplementedError(f"the structure of a {request.kind} request is C2's text mobjects'")
        if request.engine != "typst":
            raise NotImplementedError("the structure of an engine='tex' equation comes from the builder's own TeX "
                                      "run (V6's M5)")
        got = self._cache.get(request.source)
        if got is None:
            got = self._cache[request.source] = self._ask(request.source)
        return got

    def _ask(self, tex: str) -> Structure:
        line = json.dumps({"id": "q", "tex": tex})
        out = subprocess.run([self.exe, "items"], input=line + "\n", capture_output=True, text=True, check=True)
        rec = json.loads(out.stdout.splitlines()[0])
        if rec.get("status") != "ok":
            raise ValueError(f"the typesetting library cannot typeset {tex!r}: {rec.get('status')}")
        one = subprocess.run([self.exe, "one", tex], capture_output=True, text=True, check=True).stdout
        placed, ink = [], None
        for ln in one.splitlines():
            if m := _ONE_ITEM.match(ln):
                gid = int(m[1])
                placed.append((None if gid < 0 else gid, m[3] == "true", float(m[4]), float(m[5]), int(m[7])))
            elif m := _ONE_INK.match(ln):
                ink = tuple(float(v) for v in m[1].split(","))
        syntax = tuple(SyntaxNode(None if p == UNKNOWN or p < 0 else int(p), int(s), int(e), str(k))
                       for p, s, e, k in rec["syntax"])
        # `items` lists the items that have ink, in order; `one` lists every item.
        inked = list(rec["items"])
        items = []
        for gid, rule, x, y, node in placed:
            src = None if node == UNKNOWN else (syntax[node].start, syntax[node].end)
            it = inked[0] if inked else None
            if it is not None and it["gid"] == gid and it["rule"] == rule and abs(it["x"] - x) < 6e-4:
                inked.pop(0)
                box = tuple(float(v) for v in it["ink"])
                src = None if it["s0"] is None else (int(it["s0"]), int(it["s1"]))
                font = it["font"]
            else:
                box, font = None, None
            items.append(Item(source=src, node=None if node == UNKNOWN else node, ink=box, origin=(x, y), rule=rule,
                              glyph=gid, font=font))
        if inked:
            raise RuntimeError(f"pld-typeset-corpus: its items and one modes disagree on {tex!r}")
        return Structure(tuple(items), syntax, ink)


__all__ = ["Item", "SyntaxNode", "Structure", "RecordedStructure", "TypesetToolProvider", "ask_structure",
           "typeset_tool", "UNKNOWN", "TOOL_ENV"]
