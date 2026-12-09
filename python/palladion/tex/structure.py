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

The tool's `items` mode gives all of it in one query (`all_items`, every item in the
typesetter's order, and `syntax`), but for an item's shape signature (AD8), which is
not given at all, so `Item.shape` is None (reported to the design session for K9's
`measure`). An item whose source range the library does not know has `source` None,
whatever its node and whether or not it draws.
"""

from __future__ import annotations

import json
import os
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
    ink: tuple[float, float, float, float] | None = None  # None: the items' union
    _children: dict = field(default=None, compare=False, repr=False)

    def __post_init__(self) -> None:
        if self.ink is None:
            # The union of the items' boxes (a box of zero area too); four zeros when no item
            # draws, as the library reports an equation that draws nothing.
            inks = [it.ink for it in self.items if it.ink is not None]
            ink = ((min(b[0] for b in inks), min(b[1] for b in inks), max(b[2] for b in inks),
                    max(b[3] for b in inks)) if inks else (0.0, 0.0, 0.0, 0.0))
            object.__setattr__(self, "ink", ink)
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
        return self.structure(request).ink


TOOL_ENV = "PALLADION_TYPESET_TOOL"
_ROOT = Path(__file__).resolve().parents[3]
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
        return self.structure(request).ink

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
        syntax = tuple(SyntaxNode(None if p == UNKNOWN or p < 0 else int(p), int(s), int(e), str(k))
                       for p, s, e, k in rec["syntax"])
        items = tuple(Item(source=None if it["s0"] is None else (int(it["s0"]), int(it["s1"])),
                           node=it["node"], ink=None if it["ink"] is None else tuple(float(v) for v in it["ink"]),
                           origin=(float(it["x"]), float(it["y"])), rule=bool(it["rule"]),
                           glyph=it["gid"], font=it["font"])
                      for it in rec["all_items"])
        return Structure(items, syntax)


__all__ = ["Item", "SyntaxNode", "Structure", "RecordedStructure", "TypesetToolProvider", "ask_structure",
           "typeset_tool", "UNKNOWN", "TOOL_ENV"]
