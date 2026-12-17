"""Structure: what the typesetting library reports about an equation or a text, without its outlines (C3 AD9).

Per typeset item, in the typesetter's order: its ink box, its placed origin, its
source byte range and syntax node, its glyph and font ids, whether it is a rule, its
shape signature and whether its outline is a plain rectangle; and, for an equation,
the syntax tree (parent, source range, kind). Lengths are in em, y up, origin at the left end of the first baseline, as the library's C interface has
them. No outline reaches Python. A text has no syntax tree: its items are the shaped
glyphs (a ligature is one item over its characters, and whitespace is none), each with
the byte range of its cluster, and no node.

A **structure provider** is the measure provider of `palladion.mobject.typeset`
answering one more question, `structure(request) -> Structure` (V6's method on Z4's
provider), for a math request and a text request alike. Structure is authoritative
from whoever will typeset (AD9): for the in-process engine that is the typesetting
library. The daemon's provider (`palladion.runner.measure.DaemonMeasure`) answers an
equation's and a text's structure from `K9`'s `measure` (`from_measure` converts its reply);
`TypesetToolProvider` asks `pld-measure`, the same job without the daemon
(`palladion.client.tool`), and converts its reply the same way, so the two report the
same items, shape signatures (AD8) and rectangle flags; the tool adds each item's glyph
id and font. The glyphs a typeset declares are the items the build will typeset.
`RecordedStructure` stands in for tests. An item whose source range the library does not
know has `source` None, whatever its node and whether or not it draws.

**The order** (`Structure.order`), an equation's: the items as TeX outputs them, which is the order
Manim CE's `MathTex(tex)[0]` holds its glyphs in, and so the order a staggered
animation (`Write`) and integer indexing walk. The typesetter emits items in an order
of its own (a fraction's bar after its denominator, a matrix by columns, an accent
after its letter); `items`, their indices and their keys stay in that order (AD9:
the engine computes the same key from the library's order), and `order` is a
permutation of them. It is read from the syntax tree and the ink boxes only, by one
rule and two exceptions:

- A syntax node's *pieces* are its child subtrees that hold items, each one unit,
  and the items whose node it is. The pieces go in columns left to right, and top to
  bottom inside a column; each child subtree is ordered inside by the same rule.
- A *column* is a connected component of the pieces whose ink overlaps pairwise
  horizontally by more than a quarter of the narrower one's width (`_OVERLAP`), placed
  by its leftmost ink: ink that only touches (a radical sign meeting its bar, a kerned
  neighbour) is not stacked, and a piece overlapping two columns joins them. A piece's
  ink is its items' ink box; an item with no ink stands at its origin, and a piece of
  such items only is a point, which joins the column it lies in.
- *Top to bottom* is by the middle of a piece's ink, highest first (a fraction's
  numerator, then its bar, then its denominator); pieces whose middles agree to 1e-4 em
  go by left edge, then children before the node's own items, in tree order, then the
  typesetter's order. That order is part of the structure's identity (the keys count
  in it), so the tie-break is deterministic for a given structure.
- Pieces of a column *drawn over one another* (stacked, and their ink overlapping
  vertically too, by more than half the shorter one's height, `_OVER`) go as one, placed
  by their joint ink, in the typesetter's order: geometry cannot tell which TeX output
  first, and the typesetter emits them as TeX does (`\\sqrt[3]{x}`'s index before the
  sign it sits on, a `\\not` slash before the relation it crosses, `\\neq`'s slash before
  its `=`, `\\notin`'s slash before its `\\in`, a cancel's strokes before what they cross,
  a run pulled over itself by negative space as written).
- **The first exception**: a node with a cell separator among its children (`&`,
  `\\\\`: the `matrix` family, `array`, `cases`, `aligned` and their kin, and the
  equation's own rows, as Manim sets a `MathTex` in `align*`) keeps source order, row
  by row: its child subtrees, in tree order, are one piece, ordered inside each by the
  rule, and that piece and the node's own items (the delimiters) are ordered by the rule.
- **The second exception**: the scripts of one nucleus. An attach (a nucleus and its
  scripts) is read as one node with the attaches nested on its nucleus (the tree nests
  `x_i^2` as `(x_i)^2`), without changing the tree or any index: its pieces are the
  nucleus, the superscripts (primes among them) and the subscripts, each in written
  order, whichever was written first.
  Where the scripts stand beside the nucleus, they are one column after it,
  superscripts above subscripts, however much their ink overlaps (an integral's
  staggered limits): the nucleus, then the superscripts, then the subscripts, as TeX
  sets the superscript box before the subscript box. Where every script clears the
  nucleus's ink above or below (a display operator's limits), the rule orders those
  same pieces, which puts them in one column, top to bottom (`\\sum''_a`: the primes
  left to right above the sign, the subscript below). A
  nucleus with no ink (`{}_a^b X`) has its scripts beside it. An attach of another
  shape, or one whose nodes hold items of their own, is read by the rule.
- The rule is total: an item with no node, or a node the tree does not have, is a
  piece of the tree's root (of the top level when the tree has no single root). The
  rule never reads source ranges, so a node with an unknown range orders as any.
- **A paragraph** (a `Tex` set by `PLD_TS_TEX`, its root a `TexParagraph` node) is read
  in the library's display order, line by line and each line left to right, across
  automatic and forced breaks alike (a soft wrap has no newline in the source, so the
  rule's columns would interleave two lines); each formula's items stay together, in the
  rule's order read from its `Formula` node, where its first item stands.
- Tree order is the syntax table's: a provider gives the table with each node's
  children in written order (the library lists nodes parents first, siblings as
  written). It is not recovered from source ranges, which the children of a macro's
  expansion do not have.

**Named differences from Manim's order** (`test_glyph_order_parity.py` measures them
against the golden `tests/parity/goldens/tex_glyph_order.json`):

- Constructs whose glyph counts differ from Manim's can agree only up to their pieces:
  brace and arrow assemblies (`\\underbrace`, `\\overbrace`, `\\xrightarrow`,
  `\\overrightarrow`), `\\boxed`, `\\iint`, `\\vdots`, `vmatrix`'s bars.
- Manim's own defects, where it draws fewer glyphs than LaTeX sets and we draw LaTeX's:
  `n \\choose k` at the top of an equation loses its parentheses in Manim's `align*`,
  and Manim's template drops a degree sign typed as its character (`90°`).
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field, replace
from pathlib import Path

from palladion.mobject.typeset import MeasureProvider, TypesetRequest, measure_provider

UNKNOWN = 0xFFFFFFFF


@dataclass(frozen=True)
class Item:
    """One typeset item. `source` is its byte range in the request's source, None when
    unknown; `node` its syntax node's index, None when it has none; `ink` its ink box
    `(x0, y0, x1, y1)` in em, None when it has no ink; `origin` where its outline's
    origin is placed; `shape` its shape signature (AD8: BLAKE3-256 of its outline as the
    build writes it; an equality key), None from a provider that has none; `rectangle`
    whether that outline is one closed contour of four horizontal and vertical sides
    (`MeasuredItem.rectangle` in cpp/daemon/ipc/schema/measure.fbs); `line` a paragraph's
    line it is set on, from 0 at the top (None for an equation or a text)."""

    source: tuple[int, int] | None
    node: int | None
    ink: tuple[float, float, float, float] | None
    origin: tuple[float, float] = (0.0, 0.0)
    rule: bool = False
    glyph: int | None = None
    font: str | None = None
    shape: bytes | None = None
    rectangle: bool = False
    line: int | None = None


@dataclass(frozen=True)
class SyntaxNode:
    parent: int | None
    start: int
    end: int
    kind: str


@dataclass(frozen=True)
class GlyphDifference:
    """A construct whose glyphs differ from Manim CE 0.20.1's, as measured against the
    golden `tests/parity/goldens/tex_glyph_order.json` (`test_glyph_order_parity.py`
    asserts each case still differs). `kind`: "count" (its glyphs are not as many as
    Manim's) or "order" (as many, in another order); `cases`: each golden case that
    measures it, with Manim's glyphs as indices into ours in Manim's order where `kind`
    is "order" (None for a count); `what`: the difference, in words."""

    kind: str
    cases: dict
    what: str


# The named differences of this module's docstring, one entry per construct (its source
# as written, a control word not followed by a letter; a construct of two names shares
# one): the one table that the parity test measures, found in a source by `differences_in`
# (a lag over a typeset holding one staggers other glyphs than Manim's). A change to the
# glyph decomposition that removes a difference edits its entry.
GLYPH_DIFFERENCES = {
    r"\underbrace": GlyphDifference("count", {r"\underbrace{a+b}_{c}": None, r"\underbrace{x + y}_{n}": None},
                                    "a brace assembly"),
    r"\overbrace": GlyphDifference("count", {r"\overbrace{a+b}^{c}": None}, "a brace assembly"),
    r"\xrightarrow": GlyphDifference("count", {r"x \xrightarrow{f} y": None}, "an arrow assembly"),
    r"\xleftarrow": GlyphDifference("count", {r"a \xleftarrow{g} b": None}, "an arrow assembly"),
    r"\overrightarrow": GlyphDifference("count", {r"\overrightarrow{AB}": None}, "an arrow assembly"),
    r"\iint": GlyphDifference("count", {r"\iint_D f \, dA": None}, "one glyph for Manim's two integral signs"),
    r"\begin{vmatrix}": GlyphDifference("count", {r"\begin{vmatrix} a & b \\ c & d \end{vmatrix}": None},
                                        "bars assembled from pieces in Manim"),
    r"\boxed": GlyphDifference("count", {r"\boxed{x}": None}, "one rule for Manim's four"),
    r"\vdots": GlyphDifference("count", {r"\vdots": None}, "one glyph for Manim's three dots"),
    # Manim's defects, not ours: Manim draws fewer glyphs than LaTeX sets.
    r"\choose": GlyphDifference("count", {r"n \choose k": None},
                                "Manim's defect: at the top of its align* the parentheses are lost (ours 4, as LaTeX)"),
    "°": GlyphDifference("count", {"90°": None},
                         "Manim's defect: its template drops a degree sign typed as its character (ours 3)"),
}


def differences_in(source: str) -> list[tuple[str, tuple[int, int]]]:
    """`(construct, (start, end))` of each construct of `GLYPH_DIFFERENCES` in `source`, its
    byte range there (as an `Item.source` is), in order."""
    import re

    src = source.encode()
    out = []
    for construct in GLYPH_DIFFERENCES:
        word = construct.encode()
        tail = rb"(?![A-Za-z])" if word[-1:].isalpha() else b""
        for m in re.finditer(re.escape(word) + tail, src):
            before = len(src[:m.start()]) - len(src[:m.start()].rstrip(b"\\"))
            if before % 2 == 0:  # an odd run of backslashes before it escapes its own (`\\neq`: a line break)
                out.append((construct, m.span()))
    return sorted(out, key=lambda c: c[1])


# Two pieces stack in a column when their ink overlaps horizontally by more than this
# share of the narrower one's width.
_OVERLAP = 0.25
# Two stacked pieces are drawn over one another when their ink overlaps vertically by more
# than this share of the shorter one's height.
_OVER = 0.5
# Children of a node that make it an environment of cells, ordered row by row.
CELL_SEPARATORS = frozenset({"TokenAmpersand", "ItemNewLine"})
# A node attaching scripts to a nucleus (the scripts exception).
_ATTACH = "ItemAttachComponent"
# A Tex paragraph's root, and the node of each of its formulas (`PLD_TS_TEX`).
PARAGRAPH = "TexParagraph"
FORMULA = "Formula"


@dataclass(frozen=True)
class Structure:
    items: tuple[Item, ...]
    syntax: tuple[SyntaxNode, ...] = ()
    ink: tuple[float, float, float, float] | None = None  # None: the items' union
    # Derived caches: not initializer fields, so `dataclasses.replace` does not copy them.
    _children: dict = field(default=None, init=False, compare=False, repr=False)
    _order: tuple = field(default=None, init=False, compare=False, repr=False)
    _rank: tuple = field(default=None, init=False, compare=False, repr=False)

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

    @property
    def order(self) -> tuple[int, ...]:
        """The item indices in TeX's output order (the module docstring's rule)."""
        if self._order is None:
            object.__setattr__(self, "_order", tuple(_tex_order(self)))
        return self._order

    @property
    def rank(self) -> tuple[int, ...]:
        """Each item's place in `order` (its inverse)."""
        if self._rank is None:
            rank = [0] * len(self.order)
            for r, i in enumerate(self.order):
                rank[i] = r
            object.__setattr__(self, "_rank", tuple(rank))
        return self._rank

    def in_order(self, indices) -> list[int]:
        """`indices` (items') sorted into `order`."""
        return sorted(indices, key=self.rank.__getitem__)

    def children(self, node: int | None) -> list[int]:
        return self._children.get(node, [])

    def subtree(self, node: int) -> set[int]:
        out, stack = set(), [node]
        while stack:
            n = stack.pop()
            out.add(n)
            stack.extend(self.children(n))
        return out


def _stacked(a, b) -> bool:
    """Whether two pieces' ink boxes overlap horizontally enough to stack them."""
    overlap, narrower = min(a[2], b[2]) - max(a[0], b[0]), min(a[2] - a[0], b[2] - b[0])
    return overlap > _OVERLAP * narrower if narrower > 0 else overlap >= 0


def _drawn_over(a, b) -> bool:
    """Whether two pieces' ink boxes overlap vertically as well, by more than half the
    shorter one's height (`_OVER`): one is drawn over the other, not above or beside it."""
    overlap, shorter = min(a[3], b[3]) - max(a[1], b[1]), min(a[3] - a[1], b[3] - b[1])
    return shorter > 0 and overlap > _OVER * shorter


def _tex_order(st: Structure) -> list[int]:
    n = len(st.syntax)
    kids: dict[int | None, list[int]] = {}
    for j, nd in enumerate(st.syntax):
        kids.setdefault(nd.parent if nd.parent is not None and 0 <= nd.parent < n else None, []).append(j)
    roots = kids.get(None, [])
    top = roots[0] if len(roots) == 1 else None
    own: dict[int | None, list[int]] = {}
    for i, it in enumerate(st.items):
        own.setdefault(it.node if it.node is not None and 0 <= it.node < n else top, []).append(i)

    def box(seq: list[int]) -> tuple[float, float, float, float]:
        inks = [st.items[i].ink for i in seq if st.items[i].ink is not None]
        if not inks:
            inks = [(x, y, x, y) for x, y in (st.items[i].origin for i in seq)]
        return (min(b[0] for b in inks), min(b[1] for b in inks), max(b[2] for b in inks), max(b[3] for b in inks))

    def arrange(seqs: list[list[int]]) -> list[int]:
        """Pieces in columns left to right, top to bottom inside one. A column is a
        connected component of the pieces that stack pairwise, placed by its leftmost
        ink; inside it, by the middle of the ink, then the left edge, then piece order,
        pieces drawn over one another going as one, in the typesetter's order."""
        boxes = [box(s) for s in seqs]
        group = list(range(len(seqs)))

        def find(k: int) -> int:
            while group[k] != k:
                group[k] = group[group[k]]
                k = group[k]
            return k

        def layers(ks: list[int]) -> list[list[int]]:
            """A column's pieces as layers, top to bottom: a connected component of the
            pieces drawn over one another pairwise (`_drawn_over`) is one, its pieces in
            the typesetter's order, by their first item."""
            over = {k: k for k in ks}

            def top(k: int) -> int:
                while over[k] != k:
                    over[k] = over[over[k]]
                    k = over[k]
                return k

            for x, j in enumerate(ks):
                for k in ks[x + 1:]:
                    if _stacked(boxes[j], boxes[k]) and _drawn_over(boxes[j], boxes[k]):
                        over[top(j)] = top(k)
            got: dict[int, list[int]] = {}
            for k in ks:
                got.setdefault(top(k), []).append(k)

            def key(ls: list[int]) -> tuple:
                y0, y1 = min(boxes[k][1] for k in ls), max(boxes[k][3] for k in ls)
                return (-round((y0 + y1) / 2, 4), min(boxes[k][0] for k in ls), min(ls))

            return [sorted(ls, key=lambda k: min(seqs[k])) for ls in sorted(got.values(), key=key)]

        # Sweep by left edge: a piece can stack only with one whose right edge still
        # reaches its left edge, so a flat run compares each piece with few others.
        reaching: list[int] = []
        for j in sorted(range(len(seqs)), key=lambda k: (boxes[k][0], k)):
            reaching = [k for k in reaching if boxes[k][2] >= boxes[j][0]]
            for k in reaching:
                if _stacked(boxes[j], boxes[k]):
                    group[find(j)] = find(k)
            reaching.append(j)
        columns: dict[int, list[int]] = {}
        for k in range(len(seqs)):
            columns.setdefault(find(k), []).append(k)
        out: list[int] = []
        for ks in sorted(columns.values(), key=lambda ks: (min(boxes[k][0] for k in ks), ks[0])):
            for layer in layers(ks):
                for k in layer:
                    out.extend(seqs[k])
        return out

    def scripts_of(node: int):
        """The attach `node` with the attaches nested on its nucleus read as one: its
        nucleus's clause, its superscripts (primes among them) and its subscripts, each in
        written order; None where the tree is not of that shape or a node on the way
        holds items of its own (the general rule then reads it)."""
        sups: list[int] = []
        subs: list[int] = []
        while True:
            cs = kids.get(node, [])
            if own.get(node) or not cs or st.syntax[cs[0]].kind != "ClauseArgument" or own.get(cs[0]):
                return None
            mine_sups, mine_subs, k = [], [], 1
            while k < len(cs):
                kind = st.syntax[cs[k]].kind
                if kind == "TokenApostrophe":
                    mine_sups.append(cs[k])
                    k += 1
                elif kind in ("TokenCaret", "TokenUnderscore") and k + 1 < len(cs) and not own.get(cs[k]):
                    (mine_sups if kind == "TokenCaret" else mine_subs).append(cs[k + 1])
                    k += 2
                else:
                    return None
            sups[:0], subs[:0] = mine_sups, mine_subs  # an inner attach's scripts were written first
            inner = kids.get(cs[0], [])
            if len(inner) != 1 or st.syntax[inner[0]].kind != _ATTACH:
                return cs[0], sups, subs
            node = inner[0]

    def beside(nucleus: list[int], scripts: list[list[int]]) -> bool:
        """Whether the scripts stand beside the nucleus: unless every inked script clears
        the nucleus's ink above or below (a display operator's limits)."""
        if not any(st.items[i].ink is not None for i in nucleus):
            return True
        _, n0, _, n1 = box(nucleus)
        inked = [box(sc) for sc in scripts if any(st.items[i].ink is not None for i in sc)]
        return not inked or not all(b[1] >= n1 or b[3] <= n0 for b in inked)

    # The walk is recursive: about a hundred nested wrappers around one glyph would
    # exhaust Python's stack, and no equation nests so deep.
    memo: dict[int | None, list[int]] = {}

    def walk(node: int | None) -> list[int]:
        if node not in memo:
            memo[node] = read(node)
        return memo[node]

    def read(node: int | None) -> list[int]:
        if node is not None and st.syntax[node].kind == PARAGRAPH:
            return paragraph(node)
        if node is not None and st.syntax[node].kind == _ATTACH and (got := scripts_of(node)) is not None:
            clause, sups, subs = got
            nucleus, scripts = walk(clause), [sc for sc in (walk(c) for c in sups + subs) if sc]
            if beside(nucleus, scripts):
                return nucleus + [i for sc in scripts for i in sc]
            return arrange(([nucleus] if nucleus else []) + scripts)
        subs = [s for s in (walk(c) for c in kids.get(node, ())) if s]
        if node is not None and any(st.syntax[c].kind in CELL_SEPARATORS for c in kids.get(node, ())):
            subs = [[i for s in subs for i in s]] if subs else []
        return arrange(subs + [[i] for i in own.get(node, ())])

    def paragraph(root: int) -> list[int]:
        """A paragraph's display order: its items as the library emits them, line by line
        and each line left to right, each formula's items together in TeX's order (the
        rule, read from the formula's node), where its first item stands."""
        formula_of: dict[int, int] = {}
        for f in range(n):
            if st.syntax[f].kind == FORMULA:
                stack = [f]
                while stack:
                    k = stack.pop()
                    formula_of.setdefault(k, f)
                    stack.extend(kids.get(k, ()))
        out: list[int] = []
        done: set[int] = set()
        for i, it in enumerate(st.items):
            f = formula_of.get(it.node) if it.node is not None else None
            if f is None:
                out.append(i)
            elif f not in done:
                done.add(f)
                out.extend(walk(f))
        return out

    return walk(top)


def from_measure(measured) -> Structure:
    """The Structure of the daemon's answer: `Measurement.structure` of a `measure` asked
    with `structure=True` (a `palladion.client.Structure`), in this module's types. The
    items stay in the library's emission order, each with its node, source range, origin,
    ink box, rule and rectangle flag as the reply holds them and its shape signature as
    `shape`; the reply carries no glyph id or font, so those are None (the matcher keys on `shape`
    where it is given). A node whose source range is unknown has UNKNOWN at both ends, as
    the tool gives it. The ink is the items' union, which is the reply's own ink box (the
    library's, the union of its items')."""
    syntax = tuple(SyntaxNode(n.parent, *(n.source if n.source is not None else (UNKNOWN, UNKNOWN)), n.kind)
                   for n in measured.nodes)
    items = tuple(Item(source=it.source, node=it.node, ink=it.ink, origin=it.origin, rule=it.rule, shape=it.signature,
                       rectangle=it.rectangle, line=it.line)
                  for it in measured.items)
    return Structure(items, syntax)


def ask_structure(request: TypesetRequest) -> Structure:
    """The structure of `request` from the current provider, naming what to set when it
    cannot answer."""
    p = measure_provider()
    ask = getattr(p, "structure", None)
    if not callable(ask):
        what = "none is set" if p is None else f"{type(p).__name__} answers only ink_box"
        whose = "letters" if request.kind == "text" else "parts"
        raise RuntimeError(f"the {whose} of {request.source!r} need its structure from a provider, and {what}: set "
                           "palladion.tex.TypesetToolProvider() with palladion.mobject.set_measure_provider (the "
                           "daemon's measure, palladion.runner.measure.DaemonMeasure; RecordedStructure in tests)")
    return ask(request)


def request_key(request: TypesetRequest):
    """What a structure answers to: an equation's source; a Tex paragraph's whole semantic
    request (`("tex", source, environment, markers)`: `Tex("fi")` and `Tex("f", "i")` share a
    source and set different glyphs); a text's `("text", source)`."""
    if request.kind == "math":
        return request.source
    if request.kind == "tex":
        return ("tex", request.source, request.environment, tuple(request.markers))
    return (request.kind, request.source)


class RecordedStructure(MeasureProvider):
    """Structures recorded beforehand (tests): an equation's by its source, a Tex
    paragraph's by `("tex", source, environment, markers)`, a text's by `("text", source)`
    (`request_key`). The ink box is their items'."""

    def __init__(self, structures: dict):
        self.structures = dict(structures)

    def structure(self, request: TypesetRequest) -> Structure:
        key = request_key(request)
        try:
            return self.structures[key]
        except KeyError:
            what = "" if request.kind == "math" else f"{request.kind} "
            raise KeyError(f"no recorded structure for {what}{request.source!r}") from None

    def ink_box(self, request: TypesetRequest):
        return self.structure(request).ink


TOOL_ENV = "PALLADION_TYPESET_TOOL"
_ROOT = Path(__file__).resolve().parents[3]
def typeset_tool() -> str | None:
    """`pld-measure`, the `measure` job without the daemon: $PALLADION_TYPESET_TOOL, else this
    checkout's release build."""
    p = os.environ.get(TOOL_ENV) or str(_ROOT / "build" / "release" / "bin" / "pld-measure")
    return p if os.path.isfile(p) else None


class TypesetToolProvider(MeasureProvider):
    """Ink boxes and structure from `pld-measure`, the daemon's `measure` without the daemon,
    for equations and Tex paragraphs the in-process engine typesets and for texts (set on
    one line, as the daemon's provider sets them); cached by the whole semantic request
    (kind, source, and a paragraph's environment and markers; a text's face)."""

    def __init__(self, exe: str | None = None):
        exe = exe or typeset_tool()
        if exe is None:
            raise FileNotFoundError(f"no pld-measure: build the release preset, or set {TOOL_ENV}")
        self.exe = exe
        self._cache: dict = {}

    def ink_box(self, request: TypesetRequest):
        return self.structure(request).ink

    def structure(self, request: TypesetRequest) -> Structure:
        from palladion.client import measure_item

        if request.kind in ("math", "tex"):
            if request.engine != "typst":
                raise NotImplementedError("the structure of an engine='tex' equation comes from the builder's own "
                                          "TeX run (V6's M5)")
            key = request_key(request)
        elif request.kind == "text":
            key = ("text", request.source, request.font_family, request.weight, request.italic)
        else:
            raise NotImplementedError(f"no structure of a {request.kind} request")
        got = self._cache.get(key)
        if got is None:
            got = self._cache[key] = self._ask(measure_item(request, structure=True))
        return got

    def _ask(self, item) -> Structure:
        from palladion.client import MeasureStatus, Math, TexParagraph, tool

        [(m, faces, _)] = tool.measure([item], self.exe)
        if not m.ok:
            what = (repr(item.source) if isinstance(item, Math) else
                    f"the Tex {item.source!r} in {item.environment!r}" if isinstance(item, TexParagraph) else
                    f"the text {item.source!r}")
            message = f" ({m.message})" if not isinstance(item, Math) and m.message else ""
            try:
                status = MeasureStatus(m.status).name.title()
            except ValueError:
                status = str(m.status)
            raise ValueError(f"the typesetting library cannot typeset {what}: {status}{message}")
        st = from_measure(m.structure)
        return replace(st, items=tuple(replace(it, glyph=g, font=f)
                                       for it, (g, f) in zip(st.items, faces, strict=True)))


__all__ = ["GLYPH_DIFFERENCES", "GlyphDifference", "Item", "SyntaxNode", "Structure", "RecordedStructure",
           "TypesetToolProvider", "ask_structure", "differences_in", "from_measure", "request_key", "typeset_tool",
           "UNKNOWN", "TOOL_ENV", "CELL_SEPARATORS", "PARAGRAPH", "FORMULA"]
