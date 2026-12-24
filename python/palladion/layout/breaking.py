"""Where an equation breaks into lines, and where its glyphs then go (the fit rule of
docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md). Plain functions over what
the typesetter reports (`palladion.glyphs.structure`): lengths in em, y up.

An equation breaks before a relation, then before a sum's sign, where the sign stands at
the top level: not in a fraction, a radical, a script, a braced group, or a pair of
brackets or bars. Two places are better still, and are taken first among equals: the start
of a new statement (`a = b,\\quad c = d` after the comma) and an implication arrow. A sign
that has nothing on its left (`= -x`, `2 \\times -3`) is no sum's. A break that would leave a
short left side alone on its line (`y` before `= a + b`) is no better than one at a sign,
and a final `+ \\cdots` never has a line of its own.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import NamedTuple

from palladion.glyphs.structure import CELL_SEPARATORS, FORMULA, Structure

INDENT = 1.0  # a continuation line starts this far in
LEADING = 0.45  # at least this between the ink of two lines,
BASELINE = 1.2  # and this between their baselines
SHORT = 2.0  # a left side no wider than this does not stand on a line by itself
TOUCH = 0.15  # neighbours may overlap by this (a slanted letter's overhang) and still be cut apart

# Break ranks, the best first.
STATEMENT, RELATION, SIGN = 0, 1, 2

_RELATIONS = frozenset("= < > ≤ ≥ ≠ ≈ ≡ ∼ ∝ ∈ → ↦".split()) | {f"\\{n}" for n in (
    "le leq leqslant ge geq geqslant ll gg ne neq approx equiv sim simeq cong propto doteq triangleq coloneqq coloneq "
    "eqqcolon to rightarrow longrightarrow leftarrow longleftarrow leftrightarrow mapsto longmapsto in notin ni "
    "subset subseteq subsetneq supset supseteq lesssim gtrsim prec preceq succ succeq models vdash perp parallel "
    "not mathrel stackrel xrightarrow xleftarrow lt gt asymp").split()}
_IMPLICATIONS = frozenset("⇒ ⇔".split()) | {f"\\{n}" for n in (
    "Rightarrow Longrightarrow implies iff Leftrightarrow Longleftrightarrow Leftarrow impliedby therefore").split()}
_SIGNS = frozenset(("+", "-", "\N{MINUS SIGN}", "±", "∓", "\\pm", "\\mp"))
_OPERATORS = frozenset("* / × ·".split()) | {f"\\{n}" for n in (
    "times cdot div ast star circ bullet cap cup wedge vee oplus ominus otimes odot setminus mathbin").split()}
_OPEN = frozenset(("(", "[", "\\{", "\\lbrace", "\\langle", "\\lfloor", "\\lceil", "\\lvert", "\\lVert"))
_CLOSE = frozenset((")", "]", "\\}", "\\rbrace", "\\rangle", "\\rfloor", "\\rceil", "\\rvert", "\\rVert"))
_BARS = frozenset(("|", "\\|", "\\vert", "\\Vert"))
_DOTS = frozenset(f"\\{n}" for n in "cdots dots ldots dotsb".split()) | {"⋯", "…"}
_SEPARATORS = frozenset((",", ";", "\\quad", "\\qquad"))
# Commands that set what follows them and draw nothing: what follows is still the top level.
_DECLARATIONS = frozenset(f"\\{n}" for n in "displaystyle textstyle scriptstyle color bf rm it sf tt cal".split())
_THROUGH = frozenset(("ScopeRoot", "ItemText", "TokenWord"))
_SIZED = re.compile(r"\\([bB]igg?)([lrm]?)$")
_COMMAND = re.compile(r"\\(?:[A-Za-z]+|.)", re.S)


@dataclass(eq=False)
class Atom:
    """What no line break divides: its items, where its source starts, and what it is
    (`relation`, `implication`, `sign`, `operator`, `open`, `close`, `bar`, `separator`, or
    None for an operand)."""

    items: list[int]
    start: int
    kind: str | None
    text: str
    rank: int | None = None  # the rank of a line break before it, None where there is none
    box: tuple[float, float, float, float] | None = field(default=None)
    strands: bool = False  # a break before it leaves a short left side alone

    @property
    def weak(self) -> bool:
        return self.rank == SIGN or self.strands


class Line(NamedTuple):
    items: tuple[int, ...]
    dx: float
    dy: float


class Lines(NamedTuple):
    """An equation set on lines: each line's items and how far they move, and the size."""

    lines: tuple[Line, ...]
    width: float
    height: float


def _kind(st: Structure, src: bytes, node: int) -> str | None:
    n = st.syntax[node]
    if n.kind == "ItemAttachComponent":  # what its scripts stand on
        kids = st.children(node)
        inner = st.children(kids[0]) if kids else []
        while len(inner) == 1 and st.syntax[inner[0]].kind in _THROUGH:
            inner = st.children(inner[0])
        return _kind(st, src, inner[0]) if len(inner) == 1 else None
    text = src[n.start:n.end].decode(errors="replace").strip()
    if n.kind == "ItemCurly":
        text = text[1:-1].strip()  # `{=}` alone; a group of more is an operand
        return _word_kind(text) if len(text) == 1 or _COMMAND.fullmatch(text) else None
    command = _COMMAND.match(text)
    if command is None:
        return _word_kind(text)
    name = command.group()
    if sized := _SIZED.match(name):
        side = {"l": "open", "r": "close", "m": None}.get(sized.group(2), False)
        return _word_kind(text[command.end():].strip()) if side is False else side
    if name in ("\\overset", "\\underset"):
        kids = [k for k in st.children(node) if st.syntax[k].kind == "ClauseArgument"]
        inner = st.children(kids[-1]) if kids else []
        return _kind(st, src, inner[0]) if len(inner) == 1 else None
    return _word_kind(name)


def _word_kind(word: str) -> str | None:
    for kind, words in (("relation", _RELATIONS), ("implication", _IMPLICATIONS), ("sign", _SIGNS),
                        ("operator", _OPERATORS), ("open", _OPEN), ("close", _CLOSE), ("bar", _BARS),
                        ("separator", _SEPARATORS)):
        if word in words:
            return kind
    return None


def _command(src: bytes, n) -> str:
    m = _COMMAND.match(src[n.start:n.end].decode(errors="replace").strip())
    return m.group() if m else ""


def _double(bar: Atom) -> bool:
    return "\\|" in bar.text or "Vert" in bar.text


def _enclosed(atoms: list[Atom]) -> list[bool]:
    """Whether each atom stands inside a pair of brackets or bars. A bracket or bar with no
    partner (a conditional's bar, a half-open interval's) encloses nothing."""
    inside = [False] * len(atoms)
    stack: list[int] = []
    for i, a in enumerate(atoms):
        match = None
        if a.kind == "bar" and stack and atoms[stack[-1]].kind == "bar" and _double(atoms[stack[-1]]) == _double(a):
            match = len(stack) - 1
        elif a.kind == "close":
            match = next((k for k in reversed(range(len(stack))) if atoms[stack[k]].kind == "open"), None)
        if match is not None:
            for k in range(stack[match] + 1, i):
                inside[k] = True
            del stack[match:]
        elif a.kind in ("open", "bar"):
            stack.append(i)
    return inside


def atoms_of(st: Structure, source: str) -> list[Atom]:
    """An equation's atoms from left to right, each with the rank of a break before it."""
    src = source.encode()
    of_node: dict[int | None, list[int]] = {}
    holder = None  # an item the typesetter gives no node goes with the item before it
    for i, item in enumerate(st.items):
        holder = item.node if item.node is not None else holder
        of_node.setdefault(holder, []).append(i)

    top = st.children(None)
    while len(top) == 1 and st.syntax[top[0]].kind in ("ScopeRoot", "ItemCurly"):  # braces around it all
        top = st.children(top[0])
    if any(st.syntax[n].kind in CELL_SEPARATORS for n in top):
        return []  # the author's own rows
    atoms: list[Atom] = []
    stack = top[::-1]
    while stack:
        n = stack.pop()
        node = st.syntax[n]
        through = node.kind in _THROUGH or (node.kind == "ItemCmd" and _command(src, node) in _DECLARATIONS)
        if through and not of_node.get(n):
            kids = st.children(n)
            if node.kind == "ItemCmd":
                kids = [k for c in kids if st.syntax[c].kind == "ClauseArgument" for k in st.children(c)]
            stack.extend(kids[::-1])
            continue
        items = sorted(i for m in st.subtree(n) for i in of_node.get(m, ()))
        text = src[node.start:node.end].decode(errors="replace").strip()
        kind = _kind(st, src, n)
        if items or kind == "separator":  # a space, a declaration's argument: nothing to place
            atoms.append(Atom(items, node.start, kind, text, box=_union(st, items)))
    if atoms and of_node.get(None):
        atoms[0].items = sorted([*of_node[None], *atoms[0].items])
        atoms[0].box = _union(st, atoms[0].items)
    _rank(atoms)
    return atoms


def _union(st: Structure, items) -> tuple[float, float, float, float] | None:
    boxes = [st.items[i].ink for i in items if st.items[i].ink is not None]
    if not boxes:
        return None
    return min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes)


def atom_of(st: Structure, items: list[int]) -> Atom:
    """`items` as one atom (a line of a paragraph)."""
    return Atom(items, 0, None, "", box=_union(st, items))


def _rank(atoms: list[Atom]) -> None:
    inside = _enclosed(atoms)
    for i, a in enumerate(atoms):  # `:=` is one relation
        if a.text == ":" and i + 1 < len(atoms) and atoms[i + 1].text == "=":
            a.kind = "relation"
    before = None  # the last atom that draws something
    related = False  # whether this statement has its relation yet
    fresh = None  # the first atom after a separator
    began = None  # where the statement's ink begins
    for i, a in enumerate(atoms):
        if a.kind == "separator" and not inside[i]:
            fresh, before = None, before and a
            if related:
                began = None
                fresh = next((b for b in atoms[i + 1:] if b.kind != "separator"), None)
            continue
        if not a.items:
            continue
        if began is None and a.box:
            began = a.box[0]
        if not inside[i] and before is not None:
            operand = before.kind in (None, "close", "bar")
            if a.kind == "implication":
                a.rank, related, fresh, began = STATEMENT, False, None, None
            elif a.kind == "relation" and before.kind not in ("relation", "implication"):
                if fresh is not None and fresh is not a:
                    fresh.rank, fresh = STATEMENT, None  # a relation on both sides of the separator
                a.rank = RELATION
                a.strands = not related and before.box is not None and before.box[2] - began <= SHORT
            elif a.kind == "sign" and operand:
                a.rank = SIGN
        if a.kind == "relation" and not inside[i]:
            related = True
        before = a
    # `+ \\cdots` at the end does not make a line.
    drawn = [a for a in atoms if a.items]
    if len(drawn) > 1 and drawn[-1].text in _DOTS and drawn[-2].kind == "sign":
        drawn[-2].rank = None
    # Only where the ink left of the break clears the ink right of it: not over a fraction
    # that `\over` made of the whole equation, nor what negative space pulled together.
    right = [float("inf")] * (len(atoms) + 1)
    for i in reversed(range(len(atoms))):
        right[i] = min(right[i + 1], atoms[i].box[0]) if atoms[i].box else right[i + 1]
    left = float("-inf")
    for i, a in enumerate(atoms):
        if a.rank is not None and left > right[i] + TOUCH:
            a.rank = None
        if a.box:
            left = max(left, a.box[2])


def stated(atoms: list[Atom], source: str, breaks) -> list[int] | str:
    """The atoms the author's `breaks` start lines at, each the TeX a line begins with, in
    order; or the one that begins no atom after the line before it."""
    src = source.encode()
    starts, k = [], 1
    for tex in breaks:
        want = "".join(tex.split()).encode()
        k = next((i for i in range(k, len(atoms))
                  if atoms[i].items and b"".join(src[atoms[i].start:].split()).startswith(want)), None)
        if not want or k is None:
            return tex
        starts.append(k)
        k += 1
    return starts


def _starts_flush(atoms: list[Atom], k: int) -> bool:
    """Whether a line starting at atom `k` starts a statement of its own, not a continuation."""
    return k == 0 or (atoms[k].rank == STATEMENT and atoms[k].kind != "implication")


def _extent(atoms: list[Atom], a: int, b: int) -> tuple[float, float, float, float]:
    boxes = [x.box for x in atoms[a:b] if x.box]
    if not boxes:
        return 0.0, 0.0, 0.0, 0.0
    return min(x[0] for x in boxes), min(x[1] for x in boxes), max(x[2] for x in boxes), max(x[3] for x in boxes)


class _Choices:
    """Every way to break `atoms` on lines within `width`, by what each costs: its weak breaks
    (at a sign, or stranding a short left side), its lines, its breaks at a plain relation.

    `below[s, e]`, for a line of the atoms `s` to `e`, maps the cost of the breaks after
    that line's start to how far under its baseline the last line then ends, at the least. A
    cost that a smaller one goes no lower than is left out: nothing chooses it."""

    def __init__(self, atoms: list[Atom], width: float):
        n = len(atoms)
        self.atoms, starts = atoms, [0] + [i for i in range(1, n) if atoms[i].rank is not None] if n else []
        self.lines: dict[int, list] = {n: []}  # from each start: (end, floor, top) of the lines there may be
        self.below: dict[tuple[int, int], dict] = {}
        for s in reversed(starts):
            room = width - (0.0 if _starts_flush(atoms, s) else INDENT)
            self.lines[s] = []
            for e in [x for x in [*starts, n] if x > s]:
                x0, y0, x1, y1 = _extent(atoms, s, e)
                if x1 - x0 > room + 1e-6:
                    break
                best = {(0, 0, 0): -y0} if e == n else {}
                for after, _, top in self.lines[e]:
                    for cost, depth in self.below[e, after].items():
                        cost = tuple(map(sum, zip(cost, self.step(e))))
                        best[cost] = min(best.get(cost, float("inf")), _drop(y0, top) + depth)
                if best:
                    self.lines[s].append((e, y0, y1))
                    kept = self.below[s, e] = {}
                    for cost in sorted(best):
                        if best[cost] < min(kept.values(), default=float("inf")) - 1e-9:
                            kept[cost] = best[cost]
        self.first = self.lines[0] if n else []

    def step(self, e: int) -> tuple[int, int, int]:
        """What a break before atom `e` costs."""
        return int(self.atoms[e].weak), 1, int(self.atoms[e].rank == RELATION)

    def starts(self, cost, height: float) -> list[int]:
        """The breaks of that cost within `height`, the first lines as full as they can be."""
        out, s, y0 = [], 0, None
        while True:
            for e, floor, top in reversed(self.lines[s]):
                left = height - (top if y0 is None else _drop(y0, top))
                if cost in self.below[s, e] and self.below[s, e][cost] <= left + 1e-6:
                    break
            if e == len(self.atoms):
                return out
            out.append(e)
            cost, height, s, y0 = tuple(a - b for a, b in zip(cost, self.step(e))), left, e, floor


def _drop(floor: float, top: float) -> float:
    """From a line's baseline to the next one's, for ink that ends at `floor` and begins at `top`."""
    return max(LEADING + top - floor, BASELINE)


def choose(atoms: list[Atom], width: float, height: float = float("inf")) -> list[int] | None:
    """The atoms that start a line so that every line is within `width` and all of them within
    `height`; None where no breaking is. The fewest weak breaks, then the fewest lines, then
    the fewest at a plain relation; among equals the fullest first lines."""
    c = _Choices(atoms, width)
    costs = [cost for e, _, top in c.first for cost, depth in c.below[0, e].items() if top + depth <= height + 1e-6]
    return c.starts(min(costs), height) if costs else None


def least_height(atoms: list[Atom], width: float) -> float | None:
    """The height of the lowest breaking within `width`; None where there is none."""
    c = _Choices(atoms, width)
    return min((top + depth for e, _, top in c.first for depth in c.below[0, e].values()), default=None)


def set_lines(atoms: list[Atom], starts: list[int], *, indent: float = INDENT, leading: float = LEADING) -> Lines:
    """The equation with a line starting at each of `starts`: lines spaced by their ink, the
    first where it stands, a continuation indented from its left edge."""
    edges = [0, *starts, len(atoms)]
    left, floor, right, top = _extent(atoms, 0, edges[1])
    lines, baseline = [], 0.0
    for a, b in zip(edges, edges[1:]):
        x0, y0, x1, y1 = _extent(atoms, a, b)
        x = left + (0.0 if _starts_flush(atoms, a) else indent)
        if a:
            baseline = min(floor - leading - y1, baseline - BASELINE)
            floor, right = baseline + y0, max(right, x + x1 - x0)
        lines.append(Line(tuple(i for at in atoms[a:b] for i in at.items), x - x0, baseline))
    return Lines(tuple(lines), right - left, top - floor)


def words(st: Structure, source: str) -> list[tuple[int, int | None]]:
    """A text's or a paragraph's words: each one's first item, and the byte of the space
    before it (None for the first of a line the author or the typesetter began)."""
    src = source.encode()
    items = _words_of(st)
    formula: dict[int, int] = {}
    for f, n in enumerate(st.syntax):
        if n.kind == FORMULA:
            formula.update({k: f for k in st.subtree(f)})
    out: list[tuple[int, int | None]] = []
    last = None
    for i, item in enumerate(items):
        if item.source is None:
            continue
        if last is None:
            out.append((i, None))
        else:
            gap = src[last.source[1]:item.source[0]]
            same = last.node in formula and formula[last.node] == formula.get(item.node)
            if b"\n" in gap and not st.syntax:  # a text's own line; in a paragraph's source it is a space
                out.append((i, None))
            elif not same and (spaces := [k for k, c in enumerate(gap) if c in b" \t\n"]):
                out.append((i, last.source[1] + spaces[-1]))
        last = item
    return out


def _words_of(st: Structure) -> tuple:
    """The items its lines are made of: a text's letters, without the lines under and through some, which follow them."""
    return st.items if st.syntax else tuple(it for it in st.items if not it.rule)


def wrap(st: Structure, found: list[tuple[int, int | None]], width: float) -> list[int]:
    """The words (their indices in `found`) that start a line when each line takes the
    words that fit in `width`; a word longer than that has a line of its own."""
    ends = [i for i, _ in found[1:]] + [len(_words_of(st))]
    starts, x = [], None
    for k, ((first, space), end) in enumerate(zip(found, ends, strict=True)):
        box = _union(st, range(first, end))
        if space is None or x is None:
            x = box[0] if box else 0.0
        elif box and box[2] - x > width + 1e-6:
            starts.append(k)
            x = box[0]
    return starts


__all__ = ["Atom", "Line", "Lines", "atom_of", "atoms_of", "choose", "least_height", "set_lines", "stated", "words", "wrap"]
