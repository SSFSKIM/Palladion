"""Where a number's glyphs go: Manim's arrangement of ink boxes, written once over the
operations (C3 AD10; V6 M2).

Ported from `DecimalNumber._set_submobjects_from_number` and `set_value` of
`manim/mobject/text/numbers.py` in Manim CE 0.20.1 (MIT, licence in MANIM-LICENSE.txt
beside this file), with `Mobject.arrange` and `next_to` reduced to the arithmetic they
do on boxes. Manim makes one mobject per character and:

1. arranges them left to right, `buff = digit_buff_per_font_unit · font_size` apart,
   bottoms aligned; a unit follows `(unit_buff_per_font_unit + digit_buff_per_font_unit)
   · font_size` after the last, bottom aligned too;
2. centres that box on the origin;
3. then, without centring again, moves three things: a minus so that its top is half
   the next glyph's height above the common bottom, each separator down by half its
   own height, and a unit starting with "^" up to the top of the whole.

`set_value` builds the new number at the origin, scales it to the old one's size and
moves the critical point of `edge_to_fix` of its box onto the old one's. Here the
number's frame carries its size, so a new value is laid out at the anchor `A` (that
point in the number's own coordinates): the result does not depend on the values
before it.

`lay_out` runs on numbers for a constant number and on expressions for one that
follows a value. Every value it reads more than once is computed once and stored
through `store(name, a, b)`, which returns what later code reads: for numbers the
values themselves; for expressions the reads of a `Tracker` node used as a register,
since the evaluator compiles each property's program on its own and shares nothing
between two. The registers, in evaluation order:

- `R0` = (N, minus): the rounded magnitude and Manim's minus as 1 or 0 (`digits.rounded`);
- `S0`, `S1`, ... per digit slot in reading order = (its digit or NONE, the cursor
  after it): the cursor is the left end of what follows, from the line's left end;
- `Rh` = (the tallest unmoved glyph's height, the leading digit's height);
- `Rl` = (the line's left end, its common bottom), in the number's coordinates.

The range mark (`>` or `<`, outside the declared slots) is an arranged glyph before
the sign, as a character of the string would be. A NaN value shows nothing.

Recorded and not fixed: with a negative `digit_buff_per_font_unit` the glyphs overlap,
and the centring here is on the cursor's extent, not on the ink's extrema as Manim's
box is (0.02 apart in the review's case).
"""

from __future__ import annotations

from dataclasses import dataclass

from .digits import ABOVE, BELOW, MINUS, NONE, PLUS, NumberFormat, View, rounded

GLYPHS = tuple("0123456789") + ("-", "+", ",", ".", ">", "<", "dots", "unit")


def keep(name: str, a, b):
    """The store of a number: what was computed is what is read."""
    return a, b


@dataclass(frozen=True)
class Placed:
    """One glyph of a number: its role ("mark", "sign", "digit", "separator", "point",
    "dots", "unit"), the slot it belongs to (reading order) or -1, what it shows (a
    digit, the sign or the mark, NONE when nothing; None for a glyph that has one
    form), whether it shows, and the left and bottom of its ink box."""

    role: str
    slot: int
    state: object
    shown: object
    x: object
    y: object


@dataclass(frozen=True)
class Layout:
    placed: tuple[Placed, ...]
    box: tuple  # (left, right, bottom, top), Manim's box over the glyphs after the three moves


def _side(c: float) -> int:
    return -1 if c < 0 else 1 if c > 0 else 0


def lay_out(ops, value, fmt: NumberFormat, boxes: dict, *, buff: float, unit_gap: float = 0.0, anchor=None,
            edge=(-1.0, 0.0, 0.0), store=keep) -> Layout:
    """Manim's arrangement of the number `value` shows under `fmt`, given each glyph's
    ink width and height (`boxes[g] = (w, h)` for `g` in `GLYPHS`, in units).
    `anchor` None is Manim's constructor (centred on the origin before the moves);
    else the critical point of `edge` of the box is put at `anchor` (x, y); an `edge` whose
    y is None puts the digits' baseline there."""
    def w(g): return boxes[g][0]
    def h(g): return boxes[g][1]
    digit_w = tuple(w(str(d)) for d in range(10))
    digit_h = tuple(h(str(d)) for d in range(10))
    add, sel, eq, le = ops.add, ops.sel, ops.eq, ops.le

    n, minus = rounded(ops, value, fmt.places)
    n, minus = store("R0", n, ops.sel(minus, 1.0, 0.0))  # a register holds numbers
    view = View(ops, n, ops.lt(0.5, minus), fmt)
    mark, sign, valid = view.mark, view.sign, view.valid  # a NaN value shows nothing
    mark_w = sel(eq(mark, ABOVE), w(">") + buff, sel(eq(mark, BELOW), w("<") + buff, 0.0))
    sign_w = sel(eq(sign, MINUS), w("-") + buff, sel(eq(sign, PLUS), w("+") + buff, 0.0))

    slots = fmt.slots()
    reads = []  # per slot: (digit, cursor after, cursor before), as read
    before = add(mark_w, sign_w)
    for i, s in enumerate(slots):
        if i:
            prev, (pd, pafter, _) = slots[i - 1], reads[i - 1]
            before = pafter
            if prev.separator_after:
                before = add(before, sel(le(0.0, pd), w(",") + buff, 0.0))
            if prev.point_after:
                before = add(before, sel(valid, w(".") + buff, 0.0))
        d = view.digit(s)
        step = add(ops.lookup(d, digit_w), buff)
        after = add(before, sel(le(0.0, d), step, 0.0))
        d, after = store(f"S{i}", d, after)
        reads.append((d, after, before))

    dots_x = reads[-1][1]
    end = add(dots_x, sel(valid, w("dots") + buff, 0.0)) if fmt.show_ellipsis else dots_x
    line_w = sel(valid, ops.sub(end, buff), 0.0)
    unit_x = add(line_w, unit_gap) if fmt.unit is not None else None
    width = sel(valid, add(unit_x, w("unit")), line_w) if unit_x is not None else line_w

    tall = [sel(eq(mark, ABOVE), h(">"), sel(eq(mark, BELOW), h("<"), 0.0)), sel(eq(sign, PLUS), h("+"), 0.0)]
    tall += [sel(le(0.0, d), ops.lookup(d, digit_h), 0.0) for d, _, _ in reads]
    tall += [sel(valid, h(g), 0.0) for g, on in ((".", fmt.places > 0), ("dots", fmt.show_ellipsis),
                                                 ("unit", fmt.unit is not None)) if on]
    unmoved = tall[0]
    for t in tall[1:]:
        unmoved = ops.max(unmoved, t)
    integer = [(s, d) for s, (d, _, _) in zip(slots, reads) if s.integer]
    lead = integer[-1][1]  # the units digit, then each higher slot that shows
    for s, d in reversed(integer[:-1]):
        lead = sel(le(0.0, d), d, lead)
    unmoved, lead_h = store("Rh", unmoved, ops.lookup(lead, digit_h))

    minus_on = eq(sign, MINUS)
    seps = [d for s, d in integer if s.separator_after]
    sep_on = le(0.0, seps[-1]) if seps else False  # the lowest separator shows whenever any does
    minus_low = ops.sub(ops.div(lead_h, 2.0), h("-"))  # a moved minus's bottom
    low = ops.min(0.0, ops.min(sel(sep_on, -h(",") / 2, 0.0), sel(minus_on, minus_low, 0.0)))
    high = ops.max(unmoved, sel(sep_on, h(",") / 2, 0.0))  # a moved minus's top is below the leading digit's
    if anchor is None:
        tallest = ops.max(unmoved, ops.max(sel(minus_on, h("-"), 0.0), sel(sep_on, h(","), 0.0)))
        left, bottom = ops.div(width, -2.0), ops.div(tallest, -2.0)
    else:
        ex, ey = _side(edge[0]), None if edge[1] is None else _side(edge[1])
        left = anchor[0] if ex < 0 else ops.sub(anchor[0], width if ex > 0 else ops.div(width, 2.0))
        to = 0.0 if ey is None else low if ey < 0 else high if ey > 0 else ops.div(add(low, high), 2.0)
        bottom = ops.sub(anchor[1], to)
    left, bottom = store("Rl", left, bottom)

    placed = [Placed("mark", -1, mark, ops.not_(eq(mark, NONE)), left, bottom),
              Placed("sign", -1, sign, ops.not_(eq(sign, NONE)), add(left, mark_w),
                     sel(minus_on, add(bottom, minus_low), bottom))]
    for i, (s, (d, after, before)) in enumerate(zip(slots, reads)):
        placed.append(Placed("digit", i, d, le(0.0, d), add(left, before), bottom))
        if s.separator_after:
            placed.append(Placed("separator", i, None, le(0.0, d), add(left, after), add(bottom, -h(",") / 2)))
        if s.point_after:
            placed.append(Placed("point", i, None, valid, add(left, after), bottom))
    if fmt.show_ellipsis:
        placed.append(Placed("dots", -1, None, valid, add(left, dots_x), bottom))
    if fmt.unit is not None:
        raise_to = add(bottom, ops.sub(high, h("unit"))) if fmt.unit_raised else bottom
        placed.append(Placed("unit", -1, None, valid, add(left, unit_x), raise_to))
    return Layout(tuple(placed), (left, add(left, width), add(bottom, low), add(bottom, high)))


__all__ = ["GLYPHS", "Placed", "Layout", "lay_out", "keep"]
