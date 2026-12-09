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

What waits: turning "slot j shows digit d" into node properties needs the glyph node
that draws one of a declared list (`AD9`'s `Choice`, not on trunk) and the exact
remainder (`K1.g`'s `Mod`). `ChoiceEncoding` is that step; it says which items each
node names today and raises when asked to emit, so a number given an expression
raises at the author's line and never silently shows a constant.
"""

from __future__ import annotations

import dataclasses
from dataclasses import dataclass

from palladion.core import Tracker
from palladion.expr import call_site

from .digits import ABOVE, BELOW, MINUS, PLUS, NumberFormat
from .structure import Structure

# What each role shows, as TeX: a digit is its own character.
TEXT = {("sign", MINUS): "-", ("sign", PLUS): "+", ("mark", ABOVE): ">", ("mark", BELOW): "<", "separator": ",",
        "point": ".", "dots": r"\dots"}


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


def compose(fmt: NumberFormat) -> Composition:
    """The source of a number that can show every value `fmt` declares: per digit slot
    (reading order) the ten digits, then the declared signs, the point, the
    separators, the ellipsis, the unit, and the marks `>` and `<`."""
    out, spans = bytearray(), {}

    def put(key, tex: str) -> None:
        b = tex.encode()
        out.extend(b"{")
        spans[key] = (len(out), len(out) + len(b))
        out.extend(b + b"}")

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
        put(("unit",), fmt.unit)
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
    trackers, in the order they are evaluated, are `trackers`."""

    def __init__(self):
        self.trackers: list[Tracker] = []

    def __call__(self, name: str, a, b):
        t = Tracker(key=name, label=name)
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
    default format is 12 glyph nodes and 11 registers.

    Until the glyph choice member and `K1.g`'s `Mod` are on a trunk V6 builds on,
    `emit` raises: no other encoding stands in for this one."""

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

    def emit(self, number, value, fmt: NumberFormat) -> None:
        """Declares `number`'s nodes for `value` and writes their `Choice` and
        `Translation`: waits for the glyph choice member and `K1.g`."""
        file, line = call_site()
        raise NotImplementedError(
            f"{file}:{line}: {type(number).__name__} of an expression shows the value at every frame with one glyph "
            f"node per digit slot whose Choice selects the digit: that waits for the glyph choice member (AD9) and "
            f"K1.g's Mod, which are not on this trunk yet. Until then give it a number (its value at that point).")


CHOICE = ChoiceEncoding()

__all__ = ["Composition", "compose", "items_by_candidate", "TrackerRegisters", "ChoiceNode", "ChoiceEncoding",
           "CHOICE", "TEXT", "group"]
