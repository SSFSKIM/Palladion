"""A number that follows a value: its composed source, its registers, and the one place
its encoding lives (C3 AD9, AD10; V6 M2).

The form (V6's execution file, M2, decided 2026-12-08): a following number is one
`Equation` whose source the SDK composes to hold every glyph its format and range can
show (`compose`): per digit slot the ten digits, then the sign, the point, the
separators, the ellipsis, the unit and the two range marks, each in its own group so
it is its own item. Where the build sets these items does not matter: each glyph node
is translated from where the build set its item to where Manim's arrangement puts it
(`arrangement.lay_out` on expressions, with `Tracker` nodes as registers,
`TrackerRegisters`).

`ChoiceEncoding` turns "slot j shows digit d" into node properties: the glyph node that
draws one of a declared list (`Glyph.alternates` and its `Choice`, schema version 18)
and the exact remainder (`K1.g`'s `Mod`) are both on trunk, and `ChoiceEncoding.encode`
is the one place the encoding is written.
"""

from __future__ import annotations

import dataclasses
from dataclasses import dataclass

import math

from palladion.core import Tracker

from .arrangement import GLYPHS, Cell, Even, Layout, lay_even, lay_out
from .digits import ABOVE, BELOW, EXPRESSIONS, MINUS, PLUS, NumberFormat
from .structure import Structure

# What each role shows, as TeX: a digit is its own character.
TEXT = {("sign", MINUS): "-", ("sign", PLUS): "+", ("mark", ABOVE): ">", ("mark", BELOW): "<", "separator": ",",
        "point": ".", "dots": r"\dots"}


# In a number of an author's own face: figures of one width where the face has them, and each character by itself,
# as a slot shows it, so none drawn into the next (a face for code draws `><` as one).
FEATURES = {"tnum": 1, "liga": 0, "calt": 0, "kern": 0}


def words(family: str) -> dict:
    """What a text in the face `family` has for what is written otherwise in TeX. Noto Serif has no minus: its
    dash is as heavy as its digits, and the minus it would borrow is a sans's."""
    minus = "\N{EN DASH}" if family == "Noto Serif" else "\N{MINUS SIGN}"
    return {"-": minus, r"\dots": "\N{HORIZONTAL ELLIPSIS}"}


def group(tex: str) -> str:
    """A glyph's own group: its item is its own and a unit's leading `^` has an empty base."""
    return "{" + tex + "}"


@dataclass(frozen=True)
class Composition:
    """A following number's source and, per candidate, the byte span of its TeX in it:
    `("digit", slot, d)`, `("sign", MINUS | PLUS)`, `("mark", ABOVE | BELOW)`,
    `("separator", slot)` (after that slot), `("point",)`, `("dots",)`, `("unit",)`."""

    source: str
    spans: dict


def compose(fmt: NumberFormat, words: dict | None = None) -> Composition:
    """The source of a number that can show every value `fmt` declares: per digit slot
    (reading order) the ten digits, then the declared signs, the point, the
    separators, the ellipsis, the unit, and the marks `>` and `<`. With `words` it is a text's (`words()`)."""
    out, spans = bytearray(), {}

    def put(key, tex: str) -> None:
        a, b, c = (b"", words.get(tex, tex).encode(), b"") if words else (b"{", tex.encode(), b"}")
        out.extend(a)
        spans[key] = (len(out), len(out) + len(b))
        out.extend(b + c)

    slots = fmt.slots()
    for i in range(len(slots)):
        for d in range(10):
            put(("digit", i, float(d)), str(d))
    if fmt.negatives:
        put(("sign", MINUS), TEXT["sign", MINUS])
    if fmt.include_sign:
        put(("sign", PLUS), TEXT["sign", PLUS])
    if fmt.places > 0:
        put(("point",), TEXT["point"])
    for i, s in enumerate(slots):
        if s.separator_after:
            put(("separator", i), TEXT["separator"])
    if fmt.show_ellipsis:
        put(("dots",), TEXT["dots"])
    if fmt.unit is not None:
        put(("unit",), fmt.unit.lstrip() if words else fmt.unit)  # so that what is before it has its own advance
    put(("mark", ABOVE), TEXT["mark", ABOVE])
    put(("mark", BELOW), TEXT["mark", BELOW])
    return Composition(out.decode(), spans)


def items_by_candidate(composition: Composition, structure: Structure) -> dict:
    """Which items of the typeset composition each candidate is: candidate key ->
    item indices, in the typesetter's order. Every item belongs to exactly one
    candidate (AD9: a node for every item or none), and a digit, a sign and a mark
    are one item each, since a slot draws one item at a time. Only the unit may be no
    item (`unit=""`, a space)."""
    found: dict = {k: [] for k in composition.spans}
    for i, it in enumerate(structure.items):
        owners = [k for k, (a, b) in composition.spans.items() if it.source is not None and a <= it.source[0]
                  and it.source[1] <= b and it.source[0] < it.source[1]]
        if len(owners) != 1:
            raise ValueError(f"item {i} of the number's source {composition.source!r} (range {it.source}) belongs to "
                             f"{len(owners)} of its candidates, not one")
        found[owners[0]].append(i)
    for k, idx in found.items():
        if (not idx and k != ("unit",)) or (k[0] in ("digit", "sign", "mark") and len(idx) != 1):
            raise ValueError(f"{k} of the number's source {composition.source!r} is {len(idx)} items; a digit, a sign "
                             "and a mark are one each, and every candidate at least one")
    return found


class TrackerRegisters:
    """`arrangement.lay_out`'s store for expressions: each register is a `Tracker`
    node whose base value is the two expressions, and what follows reads it. The
    trackers, in the order they are evaluated, are `trackers`; each is labelled with
    its register's name and has no key, so two numbers' registers never share an
    identity.

    They are worked out at the opening of the film's frame (`Node.at_opening`): the number is one
    number in a frame, however fast it counts, whatever the shutter and in a layer of any time,
    and what moves it as a whole still moves within the frame."""

    def __init__(self):
        self.trackers: list[Tracker] = []

    def __call__(self, name: str, a, b):
        t = Tracker(label=name)
        t.at_opening = True
        t.value = (a, b)
        self.trackers.append(t)
        return t.read("value", 0), t.read("value", 1)


@dataclass(frozen=True)
class ChoiceNode:
    """A glyph node of a following number: `role` and `slot` as `arrangement.Placed`
    has them, and the items it can draw by what they show (`(state, item index)`; one
    entry with state None for a glyph with one form)."""

    role: str
    slot: int
    items: tuple


class ChoiceEncoding:
    """The one place where "slot j shows digit d" becomes node properties.

    **The encoding** (`AD9`'s last part; agreed by the schema owner and C1 on
    2026-12-08). Each digit slot is one `Glyph` node of the number's equation whose
    key is the slot's digit 0 and whose `alternates` are its digits 1 to 9, in that
    order, so the node's `Choice` is the digit the slot shows and -1, the empty choice,
    when the slot does not show: the slot register's digit, read directly. The sign is
    one such node over its declared items (the minus, then the plus), the range mark
    one over `>` and `<`; their `Choice` is the index of what they show in that list.
    The separators, the point, the ellipsis's and the unit's items are glyph nodes
    with no alternates, and a separator that does not show has `Choice` -1. Each
    node's `Translation` is where Manim's arrangement puts its glyph (`Placed.x`,
    `Placed.y`) less the ink corner where the build set the chosen item, a `Select`
    over the node's items by its `Choice`, because a glyph node's world is
    `parent · T(origin_k) · local · L(linear_k)` for the item `k` it draws. `Choice` is
    written as steps, never a tween, since a tween passes through non-integers. The
    default format is 12 glyph nodes and 11 registers, and the value tracker the
    first register reads (`numbers.DecimalNumber.value_tracker`): 24 nodes."""

    def nodes(self, fmt: NumberFormat, composition: Composition, structure: Structure) -> list[ChoiceNode]:
        """The nodes a number of `fmt` declares and the items each names, in reading
        order (unit and ellipsis items one node each, moved together)."""
        found = items_by_candidate(composition, structure)
        out = [ChoiceNode("mark", -1, ((ABOVE, found["mark", ABOVE][0]), (BELOW, found["mark", BELOW][0])))]
        signs = [(s, found["sign", s][0]) for s in (MINUS, PLUS) if ("sign", s) in found]
        if signs:
            out.append(ChoiceNode("sign", -1, tuple(signs)))
        for i, s in enumerate(fmt.slots()):
            out.append(ChoiceNode("digit", i, tuple((float(d), found["digit", i, float(d)][0]) for d in range(10))))
            if s.separator_after:
                out.append(ChoiceNode("separator", i, ((None, found["separator", i][0]),)))
            if s.point_after:
                out.append(ChoiceNode("point", i, ((None, found["point",][0]),)))
        for role in ("dots", "unit"):
            out.extend(ChoiceNode(role, -1, ((None, k),)) for k in found.get((role,), ()))
        return out

    def layout_format(self, fmt: NumberFormat, composition: Composition, structure: Structure) -> NumberFormat:
        """The format the arrangement lays out: a unit with no ink takes no place (as in
        Manim, where such a unit has no points), whatever nodes its items have."""
        found = items_by_candidate(composition, structure)
        if fmt.unit is not None and not any(structure.items[i].ink is not None for i in found["unit",]):
            return dataclasses.replace(fmt, unit=None)
        return fmt

    def boxes(self, fmt: NumberFormat, composition: Composition, structure: Structure, em: float) -> dict:
        """The ink width and height of each glyph `lay_out` places (`arrangement.GLYPHS`),
        in units, from the typeset composition: a digit's from the first slot's item, the
        ellipsis's and the unit's over all their items; NaN for a glyph the format never
        shows (whose width no value selects)."""
        found = items_by_candidate(composition, structure)
        out = dict.fromkeys(GLYPHS, (math.nan, math.nan))

        def box(key, idx):
            inks = [structure.items[i].ink for i in idx if structure.items[i].ink is not None]
            if not inks:
                return
            x0, y0 = min(b[0] for b in inks), min(b[1] for b in inks)
            x1, y1 = max(b[2] for b in inks), max(b[3] for b in inks)
            out[key] = ((x1 - x0) * em, (y1 - y0) * em)

        for d in range(10):
            box(str(d), found["digit", 0, float(d)])
        for key, glyph in ((("sign", MINUS), "-"), (("sign", PLUS), "+"), (("mark", ABOVE), ">"),
                           (("mark", BELOW), "<"), (("point",), "."), (("dots",), "dots"), (("unit",), "unit")):
            if key in found:
                box(glyph, found[key])
        seps = [k for k in found if k[0] == "separator"]
        if seps:
            box(",", found[seps[0]])
        return out

    def encode(self, fmt: NumberFormat, composition: Composition, structure: Structure, value, *, em: float,
               buff: float, unit_gap: float, anchor, edge, store) -> tuple[list, Layout]:
        """Each node's properties for a number of `fmt` showing `value` (an F64 `Expr`):
        `[(ChoiceNode, choice, (tx, ty))]` in `nodes`' order, and the layout. `choice`
        is the node's `Choice` (None: always its one item, the base 0); `(tx, ty)` its
        `Translation` in the number's coordinates, units. `store` keeps the registers
        (`TrackerRegisters`); `anchor` and `edge` are `lay_out`'s."""
        nodes = self.nodes(fmt, composition, structure)
        layout = lay_out(EXPRESSIONS, value, self.layout_format(fmt, composition, structure),
                         self.boxes(fmt, composition, structure, em), buff=buff, unit_gap=unit_gap, anchor=anchor,
                         edge=edge, store=store)
        placed = {(p.role, p.slot): p for p in layout.placed}
        ops = EXPRESSIONS
        found = items_by_candidate(composition, structure)

        def corner(idx) -> tuple[float, float]:
            inks = [structure.items[i].ink for i in idx if structure.items[i].ink is not None]
            if not inks:  # a unit item with no ink: moved with the unit's drawn items
                inks = [structure.items[i].ink for i in found["unit",] if structure.items[i].ink is not None] \
                    or [(0.0, 0.0, 0.0, 0.0)]
            return min(b[0] for b in inks) * em, min(b[1] for b in inks) * em

        out = []
        for n in nodes:
            p = placed.get((n.role, n.slot))
            if p is None:  # a unit whose items have no ink takes no place (`layout_format`): named, never drawn
                out.append((n, -1.0, (0.0, 0.0)))
                continue
            if n.role in ("dots", "unit"):
                x0, y0 = corner(found[n.role,])  # the ellipsis and the unit move as one box
                out.append((n, self._choice(n, p), (ops.sub(p.x, x0), ops.sub(p.y, y0))))
                continue
            choice = self._choice(n, p)
            if len(n.items) == 1:
                x0, y0 = corner([n.items[0][1]])
                out.append((n, choice, (ops.sub(p.x, x0), ops.sub(p.y, y0))))
                continue
            corners = [corner([i]) for _, i in n.items]
            tx = ops.sub(p.x, ops.lookup(choice, [c[0] for c in corners]))
            ty = ops.sub(p.y, ops.lookup(choice, [c[1] for c in corners]))
            out.append((n, choice, (tx, ty)))
        return out, layout

    @staticmethod
    def _choice(n: ChoiceNode, p):
        """The `Choice` of a node placed as `p` (None: always its one item, the base 0)."""
        ops = EXPRESSIONS
        if len(n.items) == 1:
            return None if p.shown is True else ops.sel(p.shown, 0.0, -1.0)
        states = [s for s, _ in n.items]
        if states == [float(k) for k in range(len(states))]:
            return p.state  # a digit's choice is the digit; the mark's is ABOVE (0) or BELOW (1)
        choice = -1.0  # the sign over the declared signs, in order
        for k in reversed(range(len(states))):
            choice = ops.sel(ops.eq(p.state, states[k]), float(k), choice)
        return choice

    # -- figures of one width (`arrangement.lay_even`) ---------------------------------------
    def cells(self, fmt: NumberFormat, composition: Composition, structure: Structure, em: float) -> tuple[dict, dict]:
        """`lay_even`'s `cells` and `set_at`, in units: what the font gives each glyph of the typeset
        composition, whose glyphs stand one after another on one baseline, and where its pen was. A glyph
        moves the pen on to where the next one's is. At the end, and before a unit that begins with a space
        (a thin one is a sixth of an em), its ink is taken to stand in the middle of its advance."""
        found = items_by_candidate(composition, structure)
        items, keys, cells, set_at = structure.items, [k for k in composition.spans if found[k]], {}, {}
        for key, after in zip(keys, [*keys[1:], None]):
            role, last = key[0], key[-1]
            pen = items[found[key][0]].origin[0]
            slot = key[1] if role in ("digit", "separator") else -1
            state = last if role in ("digit", "sign", "mark") else None
            set_at.setdefault((role, slot), {})[state] = pen * em
            g = str(int(last)) if role == "digit" else role if role in ("dots", "unit") else TEXT.get(key) or TEXT[role]
            inks = [items[i].ink for i in found[key] if items[i].ink is not None]
            if g in cells or not inks:
                continue
            left, right = min(b[0] for b in inks) - pen, max(b[2] for b in inks) - pen
            wide = left + right if after is None else items[found[after][0]].origin[0] - pen
            if after == ("unit",) and wide > left + right + 0.1 and composition.source.startswith("{"):  # TeX's
                wide = left + right
            cells[g] = Cell(*(round(v, 5) * em for v in (  # a font's own numbers have three places
                wide, left, min(b[1] for b in inks), right, max(b[3] for b in inks))))
        return cells, set_at

    def encode_even(self, fmt: NumberFormat, composition: Composition, structure: Structure, value, *, em: float,
                    spread: float, unit_gap: float, anchor, edge: float, store) -> tuple[list, Even]:
        """`encode` of a number whose digits have one width."""
        cells, set_at = self.cells(fmt, composition, structure, em)
        layout = lay_even(EXPRESSIONS, value, self.layout_format(fmt, composition, structure), cells, set_at,
                          spread=spread, unit_gap=unit_gap, anchor=anchor, edge=edge, store=store)
        placed = {(p.role, p.slot): p for p in layout.placed}
        out = []
        for n in self.nodes(fmt, composition, structure):
            p = placed.get((n.role, n.slot))  # None: a unit with no ink
            out.append((n, -1.0, (0.0, 0.0)) if p is None else (n, self._choice(n, p), (p.x, p.y)))
        return out, layout


CHOICE = ChoiceEncoding()

__all__ = ["Composition", "compose", "items_by_candidate", "TrackerRegisters", "ChoiceNode", "ChoiceEncoding",
           "CHOICE", "TEXT", "words", "group"]
