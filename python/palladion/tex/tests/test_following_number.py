"""A following number as a handle (C3 V6 M2 part 2): its glyph nodes, the value tracker
that is the one key of its value, and that at every value its nodes draw what a constant
number of that value draws, where that number draws it.

Values are resolved in Python: every read of a tracker is replaced by the tracker's
base value, so a node's `Choice` and `Translation` are numbers, and the item it draws and
where follow. `test_following_built.py` checks the same through the engine."""

from __future__ import annotations

import math
import random
import warnings

import numpy as np
import pytest

from palladion.core import Glyph, Tracker
from palladion.core.nodes import ReadTarget
from palladion.glyphs.typeset import UnseenColorWarning
from palladion.expr import Expr, Op, param, replace_leaves, time
from palladion.mobject import ValueTracker, VGroup
from palladion.mobject.plain_reads import deepcopy_at_line
from palladion.tex import DecimalNumber, Integer, Variable
from palladion.tex.digits import NUMBERS, rounded
from palladion.tex import MathTex
from palladion.theme.colors import BLUE, RED, interpolate_color
from palladion.theme.constants import ORIGIN, RIGHT, UP


def resolve(e, memo=None):
    """`e` with every read of a tracker's value replaced by the tracker's base value,
    recursively, folded to a number."""
    if not isinstance(e, Expr):
        return float(e)
    memo = {} if memo is None else memo

    def leaf(x):
        if x.op != Op.Read:
            return None
        t = x.owner
        assert isinstance(t, ReadTarget) and t.channel == "property" and isinstance(t.node, Tracker), t
        key = (id(t.node), t.component)
        if key not in memo:
            memo[key] = resolve(t.node.base("value")[t.component], memo)
        return memo[key]

    out, = replace_leaves([e], leaf)
    return float(out)


def drawn(d, placed: bool = False) -> list[tuple[str, float, float]]:
    """What each glyph node of `d` draws, as `(text, ink left, ink bottom)` in the
    number's coordinates (with `placed`, moved by its node's translation), left to right:
    of a constant, every glyph; of a following number, the item each node's choice
    selects, none at the empty choice."""
    em = d.node.style.font_size
    src = d.node.source.encode()
    st = d._structure
    keys = st.keys()
    by_key = {k: i for i, k in enumerate(keys)}
    out, memo = [], {}
    for g in d._glyphs:
        n: Glyph = g.node
        c = n.base("choice")
        c = resolve(c, memo) if c is not None else 0.0
        choices = [(n.source_range[0], n.source_range[1], n.ordinal), *n.alternates]
        if not (math.isfinite(c) and c == int(c) and 0 <= c < len(choices)):
            continue
        item = st.items[by_key[choices[int(c)]]]
        if item.ink is None:
            continue
        tx, ty, _ = (resolve(v, memo) for v in n.base("translation"))
        out.append((src[item.source[0]:item.source[1]].decode(), item.ink[0] * em + tx, item.ink[1] * em + ty))
    if placed:
        ox, oy, _ = (resolve(c) for c in d.node.base("translation"))
        out = [(t, x + ox, y + oy) for t, x, y in out]
    return sorted(out, key=lambda r: (r[1], r[2]))


def same(a, b, tol=1e-9) -> None:
    assert [r[0] for r in a] == [r[0] for r in b], (a, b)
    for (_, x0, y0), (_, x1, y1) in zip(a, b, strict=True):
        assert abs(x0 - x1) <= tol and abs(y0 - y1) <= tol, (a, b)


VALUES = [0.0, 3.14159, -2.5, 12.345, -0.004, -0.005, 0.005, 999999.994, 1234.5, -987654.321, 0.35, 7.0,
          100000.0, 99.995, -1.0, 2.675, 1e-12]


@pytest.mark.parametrize("make", [
    lambda v: DecimalNumber(v),
    lambda v: DecimalNumber(v, num_decimal_places=3, include_sign=True),
    lambda v: DecimalNumber(v, num_decimal_places=0, group_with_commas=False, unit=r"\\text{m}"),
    lambda v: DecimalNumber(v, show_ellipsis=True, unit="^\\circ"),
    lambda v: Integer(v),
], ids=["default", "signed3", "unit", "dots-raised", "integer"])
def test_each_value_draws_what_a_constant_draws(fake, make) -> None:
    """Constructed with an expression, the number is Manim's made at the value it starts
    from and set to the value at every frame (`add_updater(lambda m: m.set_value(f()))`):
    at each value, what its nodes draw and where equals a constant number made at the
    start and set to that value, the critical point of edge_to_fix kept (Manim's
    `DecimalNumber.set_value`; the pinned release keeps the left edge on every frame)."""
    tracker = ValueTracker(0.0)
    d = make(tracker.get_value())
    assert d.value_tracker is not None and d._follow is not None
    rng = random.Random(5)
    fmt = d._follow.fmt
    for v in VALUES + [rng.uniform(-1e5, 1e5) for _ in range(20)]:
        if rounded(NUMBERS, v, fmt.places)[0] >= 10.0 ** (fmt.int_slots + fmt.places):
            continue  # outside the slots: a mark (test_out_of_range_shows_a_mark)
        tracker.set_value(v)
        c = make(0.0)
        c.set_value(v)
        same(drawn(d), drawn(c))


def test_an_expression_given_to_the_constructor_is_the_constant_then_set_value(fake) -> None:
    """The constructor's form and the form a translation writes by hand (a constant made at
    the start, placed, then `set_value(expr)`) are one number: the same anchor, edge and
    slots, and the same place once both are moved alike."""
    tracker = ValueTracker(5.0)
    d = DecimalNumber(tracker.get_value(), num_decimal_places=2).move_to(2 * RIGHT + UP)
    c = DecimalNumber(5.0, num_decimal_places=2).move_to(2 * RIGHT + UP)
    c.set_value(tracker.get_value())
    assert d._follow.anchor == c._follow.anchor and d._follow.edge == c._follow.edge
    assert d._follow.fmt == c._follow.fmt
    for v in (5.0, 1.0, -1.0, 12.25):
        tracker.set_value(v)
        same(drawn(d, placed=True), drawn(c, placed=True))


def test_set_value_of_an_expression_keeps_the_edge(fake) -> None:
    """`set_value(expr)` on a placed constant: at every value the number draws what the
    constant's own `set_value(v)` draws, the critical point of edge_to_fix kept."""
    for edge in ((-1, 0, 0), (1, 0, 0), (0, 1, 0), (1, -1, 0)):
        tracker = ValueTracker(0.0)
        d = DecimalNumber(-12.5, edge_to_fix=np.array(edge, dtype=float)).shift(2 * RIGHT + UP).scale(1.5)
        d.set_value(tracker.get_value())
        for v in VALUES:
            tracker.set_value(v)
            c = DecimalNumber(-12.5, edge_to_fix=np.array(edge, dtype=float)).shift(2 * RIGHT + UP).scale(1.5)
            c.set_value(v)
            same(drawn(d), drawn(c))
            assert np.allclose(d.node.base("translation"), c.node.base("translation"))


def test_the_value_tracker_is_the_one_key(fake) -> None:
    """`get_value()` is a read of the value tracker's component 0; `set_value` before the
    timeline writes its base; every register is reached from it."""
    d = DecimalNumber(time())
    v = d.value_tracker
    got = d.get_value()
    assert got.op == Op.Read and got.owner.node is v.node and got.owner.component == 0
    d.set_value(4.25)
    assert v.node.base("value")[0] == 4.25 and d.get_value().owner.node is v.node
    same(drawn(d), drawn(DecimalNumber(0.0).set_value(4.25)))  # made at time's start, 0, its edge kept
    i = Integer(time())
    assert isinstance(i.get_value(), Expr)


def test_default_format_node_count(fake) -> None:
    """The default format: 12 glyph nodes, 11 registers and the value tracker, and every
    item of the composed source named once over the nodes, by key or as an alternate."""
    d = DecimalNumber(time())
    assert len(d._glyphs) == 12 and len(d._follow.registers) == 11
    named = []
    for g in d._glyphs:
        n = g.node
        named.append((n.source_range[0], n.source_range[1], n.ordinal))
        named.extend(n.alternates)
    assert sorted(named) == sorted(d._structure.keys())
    assert all(g.node.parent is d.node for g in d._glyphs)


def test_out_of_range_shows_a_mark(fake) -> None:
    tracker = ValueTracker(0.0)
    d = DecimalNumber(tracker.get_value(), value_range=(0, 99))
    tracker.set_value(123.0)
    assert "".join(r[0] for r in drawn(d)) == ">99.99"
    tracker.set_value(-3.0)
    assert "".join(r[0] for r in drawn(d)) == "<0.00"


def test_set_value_out_of_range_widens(fake) -> None:
    d = DecimalNumber(time(), value_range=(0, 9))
    d.set_value(-12345.678)
    assert d._follow.fmt.int_slots == 5 and d._follow.fmt.negatives
    same(drawn(d), drawn(DecimalNumber(0.0).set_value(-12345.678)))  # its edge kept where it was made


def test_variable_follows_its_tracker(fake) -> None:
    v = Variable(2.5, "x")
    assert v.value.value_tracker is v.tracker
    edge = v.value.get_left()
    for x in (0.0, 13.75, -400.125):
        v.tracker.set_value(x)
        c = Variable(x, "x")
        same(drawn(v.value, placed=True), drawn(c.value, placed=True))
    assert v.value.get_left() is not None and edge is not None


def test_a_plain_box_read_answers_the_value_as_it_stands(fake) -> None:
    """A placement written with the scene reads the number as Manim made it: its box at the
    value as it stands now, so `VGroup(label, number).move_to(p)` does not make the label
    follow the number's width (the pinned release reads the box once, when it is placed)."""
    tracker = ValueTracker(5.0)
    d = DecimalNumber(tracker.get_value())
    c = DecimalNumber(5.0)
    for read in ("get_left", "get_right", "get_top", "get_bottom", "get_center"):
        got = getattr(d, read)()
        assert not any(isinstance(x, Expr) for x in got), read
        assert np.allclose(np.asarray(got, dtype=float), getattr(c, read)(), atol=1e-12), read
    label, label_c = MathTex("x"), MathTex("x")
    VGroup(label, d).arrange(RIGHT).move_to(2 * UP)
    VGroup(label_c, DecimalNumber(5.0)).arrange(RIGHT).move_to(2 * UP)
    assert np.allclose(np.asarray(label.get_center(), dtype=float), label_c.get_center(), atol=1e-12)
    left, right = np.asarray(d.get_left(), dtype=float), np.asarray(d.get_right(), dtype=float)
    tracker.set_value(-123.5)  # the base moves: a plain read is of the value as it now stands, its left edge kept
    assert np.allclose(np.asarray(d.get_left(), dtype=float), left, atol=1e-12)
    c = DecimalNumber(5.0)
    c.set_value(-123.5)
    assert np.isclose(float(d.get_right()[0]) - right[0], float(c.get_right()[0]) - float(DecimalNumber(5.0).get_right()[0]),
                      atol=1e-12)


def test_its_own_box_follows_the_value_under_always(fake) -> None:
    """Under `always`, the number's own box is read at each instant, as Manim's updater
    re-reads it each frame: what it is moved by follows the value."""
    from palladion.mobject.placement import OWN_READS_LIVE

    tracker = ValueTracker(1.0)
    d = DecimalNumber(tracker.get_value())
    token = OWN_READS_LIVE.set(True)
    try:
        left = d.get_left()
    finally:
        OWN_READS_LIVE.reset(token)
    assert any(isinstance(c, Expr) for c in left)
    for v in (1.0, -123.5, 45678.9):
        tracker.set_value(v)
        c = DecimalNumber(1.0)
        c.set_value(v)
        lx = resolve(left[0]) if isinstance(left[0], Expr) else left[0]
        assert abs(lx - float(c.get_left()[0])) < 1e-9
    d.always.move_to(ORIGIN)
    x = d.node.base("translation")[0]
    assert isinstance(x, Expr)  # moved by its box at each instant


def _trackers_read(e) -> set:
    """The tracker nodes the expression `e` reads, by identity."""
    seen: dict = {}

    def leaf(x):
        if x.op == Op.Read and isinstance(x.owner.node, Tracker):
            seen[id(x.owner.node)] = x.owner.node
        return None

    replace_leaves([e], leaf)
    return set(seen)


def test_a_placement_against_a_point_that_varies_follows_its_own_box(fake) -> None:
    """Placed against a point that follows a value, the number's own box is read at each
    instant, as Manim's updater re-reads it each frame (`add_updater(lambda m:
    m.next_to(p(), LEFT))`): at every value, across a change in its count of digits, it
    draws where a number made at that value and placed there draws."""
    from palladion.theme.constants import LEFT

    tracker, where = ValueTracker(1.0), ValueTracker(0.0)
    d = DecimalNumber(tracker.get_value())
    d.next_to(np.array([where.get_value(), 0.0, 0.0], dtype=object), LEFT)
    for v, x in ((1.0, 0.0), (-123.5, 2.0), (45678.9, -1.5)):
        tracker.set_value(v)
        where.set_value(x)
        c = DecimalNumber(1.0)
        c.set_value(v)
        c.next_to(np.array([x, 0.0, 0.0]), LEFT)
        same(drawn(d, placed=True), drawn(c, placed=True))


def test_a_placement_against_a_live_view_reads_its_own_box_as_always_does(fake) -> None:
    """`d.next_to(sq.live, LEFT)` is `d.always.next_to(sq, LEFT)`: in both the number's own box
    is read at each instant, so what moves it reads its value; against a plain handle it is
    read as it stands, a number."""
    from palladion.geometry import Square
    from palladion.theme.constants import LEFT

    sq = Square()
    tracker = ValueTracker(1.0)
    by_always, by_live, plain = (DecimalNumber(tracker.get_value()) for _ in range(3))
    by_always.always.next_to(sq, LEFT)
    by_live.next_to(sq.live, LEFT)
    plain.next_to(sq, LEFT)
    for d in (by_always, by_live):
        x = d.node.base("translation")[0]
        assert isinstance(x, Expr) and _trackers_read(x), d
    assert not any(isinstance(c, Expr) for c in plain.node.base("translation"))


def test_a_placement_reads_live_only_where_it_can_follow_the_value(fake) -> None:
    """A coordinate given as a 0-d array places any receiver as a number does; a number's depth
    placed by a varying value reads nothing of its layout, so a later widening still builds."""
    from palladion.geometry import Square

    assert float(Square().set_x(np.array(2.0)).get_x()) == 2.0
    d = DecimalNumber(time(), value_range=(0, 9))
    d.set_z(time())
    d.set_value(-12345.678)
    assert d._follow.fmt.int_slots == 5


def test_an_expression_deeper_than_python_evaluates_still_follows(fake) -> None:
    """An expression whose depth exceeds Python's recursion keeps the following form, and a
    plain read of its box answers at each instant."""
    deep = time()
    for k in range(1, 1500):
        deep = deep + time() * k
    d = DecimalNumber(deep)
    assert d._follow is not None
    assert len(d.get_left()) == 3


@pytest.mark.parametrize("what,call,match", [
    ("select_tex", lambda d: d.select_tex("1"), "select_tex"),
    ("a copy the SDK draws", lambda d: deepcopy_at_line(d, {}, own=False), "same value tracker"),
    ("font_size", lambda d: d.font_size, "font_size"),
    ("slot read", lambda d: d[2].get_center(), "slot of a number that follows"),
    ("slot scale", lambda d: d[2].scale(2), "slot of a number that follows"),
], ids=lambda x: x if isinstance(x, str) else "")
def test_refused_by_name(fake, what, call, match) -> None:
    d = DecimalNumber(time())
    with pytest.raises(NotImplementedError, match=match):
        call(d)


@pytest.mark.parametrize("ask", [lambda v: DecimalNumber(v, include_background_rectangle=True),
                                 lambda v: DecimalNumber(v).add_background_rectangle()], ids=["made with", "added"])
def test_a_background_rectangle_follows_the_box_of_the_value_shown(fake, ask) -> None:
    value = ValueTracker(1.0)
    d = ask(value.value)
    rect = d.background_rectangle
    width = rect.get_right()[0] - rect.get_left()[0]
    for v in (1.0, 12345.0, -7.5):
        value.node.value = (v, 0.0)
        assert resolve(width) == pytest.approx(DecimalNumber(v).width, abs=1e-6)
    assert d.submobjects[0] is rect and rect.get_fill_opacity() == 0.75


def test_a_constant_number_stays_readable_on_its_background_rectangle(fake) -> None:
    """It has the paint a live number's has, whatever the number's own colour; Manim's takes
    the number's, and hides it."""
    d = DecimalNumber(12.5, include_background_rectangle=True, color="#FC6255")
    live = DecimalNumber(ValueTracker(12.5).value, include_background_rectangle=True, color="#FC6255")
    paint = [(r.get_fill_color(), r.get_fill_opacity(), r.get_stroke_width())
             for r in (d.background_rectangle, live.background_rectangle)]
    assert paint[0] == paint[1] and paint[0][0] != d.get_fill_color() and paint[0][1] == 0.75
    assert d.submobjects[0] is d.background_rectangle
    assert d.background_rectangle.width == pytest.approx(DecimalNumber(12.5).width, abs=1e-6)


def test_a_constant_number_with_a_background_rectangle_is_not_made_to_follow(fake) -> None:
    d = DecimalNumber(2.0, include_background_rectangle=True)
    with pytest.raises(NotImplementedError, match="include_background_rectangle"):
        d.set_value(time())


def test_more_refusals_and_rollbacks(fake) -> None:
    import pickle

    from palladion.theme.constants import PI
    from palladion.tex import MathTex
    from palladion.tex.structure import Item, RecordedStructure, Structure

    with pytest.raises(NotImplementedError, match="height="):
        DecimalNumber(time(), height=1)
    d = DecimalNumber(time())
    with pytest.raises(NotImplementedError, match="move the whole number"):
        d[2].shift(RIGHT)
    with pytest.raises(TypeError, match="not saved"):
        pickle.dumps(d)
    d.rotate(PI / 4)
    with pytest.raises(Exception, match="turn"):
        d.get_width() if hasattr(d, "get_width") else d.width
    i = Variable(2.5, "x", var_type=Integer).value
    i.increment_value(1)
    assert i.value_tracker.node.base("value")[0] == 3.0  # 2.5 rounds to 2 (ties to even), then 3


def test_an_inkless_unit_item_is_named_and_never_drawn(fakes) -> None:
    """A provider may give a spacing unit an item with no ink: it is named, draws nothing,
    and takes no place (the review's finding on `encode`)."""
    import dataclasses

    from palladion.mobject import using_measure_provider
    from palladion.tex.structure import Structure

    class InklessUnit(fakes):
        def _get(self, request):
            st = super()._get(request)
            src = request.source.encode()
            items = tuple(dataclasses.replace(it, ink=None) if it.source and src[it.source[0]:it.source[1]] == b"\\,"
                          else it for it in st.items)
            return Structure(items, st.syntax)

    tracker = ValueTracker(12.5)
    with using_measure_provider(InklessUnit()):
        d = DecimalNumber(tracker.get_value(), unit=r"\,")
        same(drawn(d), drawn(DecimalNumber(12.5)))
        unit = [g for g in d._glyphs if g.slot.role == "unit"]
        assert unit and all(resolve(g.node.base("choice")) == -1.0 for g in unit)


def test_variable_leaves_the_label_when_its_value_fails(fakes) -> None:
    from palladion.mobject import using_measure_provider
    from palladion.tex import MathTex

    class RefusesComposed(fakes):
        def structure(self, request):
            if request.source.startswith("{0}{1}"):
                raise RuntimeError("no")
            return super().structure(request)

    with using_measure_provider(RefusesComposed()):
        label = MathTex("x")
        with pytest.raises(Exception, match="no"):
            Variable(1, label)
        assert len(label.submobjects) == 1


def test_a_plain_read_does_not_hold_back_a_widening(fake) -> None:
    """A plain read is of the value as it stood, a number, as Manim's is: a later value
    that needs more slots still builds. A read of the box at each instant (under `always`)
    holds the registers a widening would replace, and refuses it."""
    from palladion.mobject.placement import OWN_READS_LIVE

    d = DecimalNumber(time(), value_range=(0, 9))
    assert not any(isinstance(c, Expr) for c in d.get_left())
    d.set_value(-12345.678)
    assert d._follow.fmt.int_slots == 5
    e = DecimalNumber(time(), value_range=(0, 9))
    token = OWN_READS_LIVE.set(True)
    try:
        e.get_left()
    finally:
        OWN_READS_LIVE.reset(token)
    with pytest.raises(NotImplementedError, match="box was read already"):
        e.set_value(-12345.678)


def test_a_live_colour_reaches_every_digit_and_on_the_numbers_own_node_is_warned_of(fake) -> None:
    """The number's node draws nothing: what is set on it alone would change nothing in the picture."""
    t = ValueTracker(0)
    mixed = interpolate_color(RED, BLUE, t.value)
    d = DecimalNumber(t.value)
    d.set_color(mixed)
    d._hand_over()
    assert all(isinstance(g.node.base("fill_color")[0], Expr) for g in d._glyphs)
    e = DecimalNumber(t.value)
    e.node.fill_color = mixed
    with pytest.warns(UnseenColorWarning, match=r"DecimalNumber: its node's fill_color follows a value, but the node "
                                                r"draws nothing.*`mob\.set_color\(\.\.\.\)`"):
        e._hand_over()


@pytest.mark.parametrize("then", [lambda t: [part.set_color(RED) for part in t], lambda t: t[:].set_color(RED),
                                  lambda t: t.set_color_by_gradient(RED, BLUE)])
def test_letters_coloured_after_a_live_colour_of_the_whole_are_not_warned_of(fake, then) -> None:
    t = ValueTracker(0)
    for text in (MathTex("ab"), MathTex("a", "b")):
        text.set_color(interpolate_color(RED, BLUE, t.value))
        then(text)
        for made in (text, text.copy()):
            with warnings.catch_warnings():
                warnings.simplefilter("error")
                made._hand_over()


def test_the_registers_go_by_the_frame_and_the_value_does_not(fake) -> None:
    """The registers are worked out at the frame's start (`Node.shown_frame`), so all that a frame shows of the number is of
    one value; the value, which other things follow too, goes on."""
    v = ValueTracker(3.0)
    numbers = [DecimalNumber(v.value), Integer(v.value), Variable(1.0, "x").value]
    numbers.append(VGroup(DecimalNumber(v.value)).copy()[0])
    for d in numbers:
        d._declare()
        first, *rest = d._follow.registers
        assert rest and all(t.shown_frame is param(0) and t.own_time is None for t in (first, *rest))
        assert not d.value_tracker.node.keeps_time()
        assert id(d.value_tracker.node) in _trackers_read(first.base("value")[0])
