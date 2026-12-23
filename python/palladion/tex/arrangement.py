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

`lay_even` is the arrangement of a number in a line of words, or in a room a layout keeps for
it: figures of one width, each glyph where the font sets it.

Recorded and not fixed: with a negative `digit_buff_per_font_unit` the glyphs overlap,
and the centring here is on the cursor's extent, not on the ink's extrema as Manim's
box is (0.02 apart in the review's case).
"""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass

from .digits import ABOVE, BELOW, MINUS, NONE, PLUS, NumberFormat, View, digit, rounded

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


# -- figures of one width ------------------------------------------------------------------
@dataclass(frozen=True)
class Cell:
    """What the font gives a glyph of a line, from its pen's place on the baseline: how far it moves
    the pen on, and its ink box."""

    advance: float
    left: float
    bottom: float
    right: float
    top: float


def digit_cell(cells: dict) -> Cell:
    """What every digit's slot takes: the widest advance and, each digit in the middle of it, the box of
    the ink of them all."""
    each = [cells[str(d)] for d in range(10)]
    wide = max(c.advance for c in each)
    return Cell(wide, min((wide - c.advance) / 2 + c.left for c in each), min(c.bottom for c in each),
                max((wide - c.advance) / 2 + c.right for c in each), max(c.top for c in each))


@dataclass(frozen=True)
class Even:
    """`lay_even`'s layout. A `Placed.x` and `y` here are how far a glyph is moved from where the build
    set it. `span` is the line's left and right, by its slots: it changes with how many digits show, not
    with which."""

    placed: tuple[Placed, ...]
    span: tuple
    inked: Callable[[], tuple]

    @property
    def box(self) -> tuple:
        """(left, right, bottom, top) of the ink that shows, as `Layout.box`."""
        return self.inked()


def lay_even(ops, value, fmt: NumberFormat, cells: dict, set_at: dict, *, spread: float = 0.0, unit_gap: float = 0.0,
             anchor=(0.0, 0.0), edge: float = -1.0, store=keep) -> Even:
    """The number `value` shows under `fmt` as a font with figures of one width sets it: every digit in a
    slot as wide as the widest, every other glyph as wide as it is, all on one baseline. `cells` gives the
    `Cell` of each glyph `fmt` can show; `set_at[role, slot]` the x of the pen where the build set the
    glyph's items, one for each state it can show (`{state: x}`); `spread` widens every advance, and
    `unit_gap` stands before the unit. The left (`edge` < 0), the right (> 0) or the middle of the line's
    span is at `anchor`, which is on the baseline.

    All that follows a slot shows whenever the slot does, so each glyph is a constant from the line's end.
    The registers, in evaluation order: `R0` as `lay_out`'s; `R1` = (the digits as one integer within the
    slots, or NONE where nothing shows, the range mark); `Rl` = (the pen at the end of the digits, the
    line's left); `S0`, `S1`, ... = two slots' digits each."""
    add, sub, sel, eq, le = ops.add, ops.sub, ops.sel, ops.eq, ops.le
    slot = digit_cell(cells)

    def wide(g): return (slot if g == "digit" else cells[g]).advance + spread

    n, minus = rounded(ops, value, fmt.places)
    n, minus = store("R0", n, sel(minus, 1.0, 0.0))
    view = View(ops, n, ops.lt(0.5, minus), fmt)
    sign = view.sign
    count, mark = store("R1", sel(view.valid, view.n, NONE), view.mark)
    valid = le(0.0, count)

    slots = fmt.slots()
    on = [valid if s.always else le(10.0 ** s.q, count) for s in slots]
    at, x = {}, 0.0  # each glyph's pen, from the end of the digits
    if fmt.show_ellipsis:
        x -= wide("dots")
        at["dots", -1] = x
    last = x  # after the last digit's slot
    for i, s in reversed(list(enumerate(slots))):
        for role, g, follows in (("point", ".", s.point_after), ("separator", ",", s.separator_after)):
            if follows:
                x -= wide(g)
                at[role, i] = x
        x -= wide("digit")
        at["digit", i] = x
    units = next(i for i, s in enumerate(slots) if s.integer and s.k == 0)
    first = at["digit", units]
    for i in reversed(range(units)):
        first = sel(on[i], at["digit", i], first)

    def of(state, choices, absent):
        """What `choices` holds for the state shown, `absent` where none does."""
        if choices and all(isinstance(v, float) and v == choices[0][1] for _, v in choices):
            return sel(le(0.0, state), choices[0][1], absent)
        out = absent
        for s, v in choices:
            out = sel(eq(state, s), v, out)
        return out

    signs = [(s, cells[g], wide(g)) for s, g in ((MINUS, "-"), (PLUS, "+")) if g in cells]
    marks = [(s, cells[g], wide(g)) for s, g in ((ABOVE, ">"), (BELOW, "<"))]
    before = add(of(mark, [(s, w) for s, _, w in marks], 0.0), of(sign, [(s, w) for s, _, w in signs], 0.0))
    bearing = of(mark, [(s, c.left) for s, c, _ in marks], of(sign, [(s, c.left) for s, c, _ in signs], slot.left))
    start = add(sub(first, before), bearing)
    if fmt.unit is not None:
        at["unit", -1] = unit_gap
        close = unit_gap + cells["unit"].right
    elif fmt.show_ellipsis:
        close = at["dots", -1] + cells["dots"].right
    else:
        close = last - wide("digit") + slot.right
    if edge < 0:
        end, left = store("Rl", sub(anchor[0], start), 0.0)[0], anchor[0]
    else:
        end = anchor[0] - close if edge > 0 else sub(anchor[0], ops.div(add(start, close), 2.0))
        end, left = store("Rl", end, add(end, start))

    base = anchor[1]
    states = [sel(o, digit(ops, count, s.q), NONE) for o, s in zip(on, slots)]
    for i in range(0, len(states), 2):
        pair = store(f"S{i // 2}", states[i], states[i + 1] if i + 1 < len(states) else 0.0)
        states[i:i + 2] = pair[:len(states) - i]

    def moved(role, i, state):
        """How far the glyph shown is from where the build set it."""
        xs = set_at[role, -1 if role == "point" else i]
        if role != "digit":
            return add(end, at[role, i] - xs[None])
        by = [at[role, i] + (slot.advance - cells[str(d)].advance) / 2 - xs[float(d)] for d in range(10)]
        step = (by[9] - by[0]) / 9
        if all(abs(b - (by[0] + d * step)) < 1e-3 * slot.advance for d, b in enumerate(by)):  # set one after another
            return add(add(end, by[0]), ops.mul(state, step) if step else 0.0)
        return add(end, ops.lookup(state, by))

    xs = set_at["mark", -1]
    (_, a, _), (_, b, _) = marks
    placed = [Placed("mark", -1, mark, le(0.0, mark),
                     add(left, sel(eq(mark, ABOVE), -a.left - xs[ABOVE], -b.left - xs[BELOW])), base)]
    if signs:
        xs, to = set_at["sign", -1], 0.0
        for s, c, _ in signs:
            x = of(mark, [(m, w - b.left - xs[s]) for m, b, w in marks], -c.left - xs[s])
            to = x if s == signs[0][0] else sel(eq(sign, s), x, to)
        placed.append(Placed("sign", -1, sign, le(0.0, sign), add(left, to), base))
    for i, s in enumerate(slots):
        placed.append(Placed("digit", i, states[i], le(0.0, states[i]), moved("digit", i, states[i]), base))
        for role, follows in (("separator", s.separator_after), ("point", s.point_after)):
            if follows:
                placed.append(Placed(role, i, None, on[i], moved(role, i, None), base))
    for role, there in (("dots", fmt.show_ellipsis), ("unit", fmt.unit is not None)):
        if there:
            placed.append(Placed(role, -1, None, valid, moved(role, -1, None), base))

    def inked() -> tuple:
        each = [cells[str(d)] for d in range(10)]
        inset = [(slot.advance - c.advance) / 2 for c in each]
        lead = states[units]
        for i in reversed(range(units)):
            lead = sel(on[i], states[i], lead)
        headed = ops.or_(le(0.0, mark), le(0.0, sign))
        l = add(left, sel(headed, 0.0, ops.lookup(lead, [d + c.left - slot.left for d, c in zip(inset, each)])))
        r = add(end, close)
        if fmt.unit is None and not fmt.show_ellipsis:
            r = add(r, ops.lookup(states[-1], [d + c.right - slot.right for d, c in zip(inset, each)]))
        drawn = [(le(0.0, d), ops.lookup(d, [c.bottom for c in each]), ops.lookup(d, [c.top for c in each])) for d in states]
        drawn += [(eq(state, s), c.bottom, c.top) for state, of_it in ((sign, signs), (mark, marks)) for s, c, _ in of_it]
        drawn += [(on[i], cells[","].bottom, cells[","].top) for i, s in enumerate(slots) if s.separator_after][-1:]
        drawn += [(True, cells[g].bottom, cells[g].top) for g, there in (
            (".", fmt.places > 0), ("dots", fmt.show_ellipsis), ("unit", fmt.unit is not None)) if there]
        # Where one does not show, a height that another always passes.
        high, low = min(c.top for c in cells.values()), max(c.bottom for c in cells.values())
        b, t = low, high
        for shown, bottom, top in drawn:
            b, t = ops.min(b, sel(shown, bottom, low)), ops.max(t, sel(shown, top, high))
        return l, r, add(base, b), add(base, t)

    return Even(tuple(placed), (left, add(end, close)), inked)


__all__ = ["GLYPHS", "Placed", "Layout", "Cell", "Even", "digit_cell", "lay_out", "lay_even", "keep"]
