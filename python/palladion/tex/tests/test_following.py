"""A number that follows a value (C3 V6 M2, `following.py`): the expression form equals
the number form, its registers, its composed source on the library, and the refusal
until the glyph choice member and K1.g are on trunk."""

from __future__ import annotations

import math
import random

import numpy as np
import pytest

from palladion.expr import Expr, Op, const, runtime_input, time
from palladion.mobject.typeset import TypesetRequest
from palladion.tex import DecimalNumber, Integer, Variable
from palladion.tex.arrangement import GLYPHS, lay_out
from palladion.tex.digits import NUMBERS, ExprOps, NumberFormat
from palladion.tex.following import CHOICE, TrackerRegisters, compose, items_by_candidate

BOXES = {g: (0.15 + 0.011 * i, 0.30 + 0.007 * ((i * 5) % 9)) for i, g in enumerate(GLYPHS)}
BOXES["-"], BOXES[","], BOXES["."] = (0.2, 0.02), (0.06, 0.15), (0.05, 0.05)


def evaluated(name, a, b):
    """The evaluator's order, in Python: a register's value is computed before what reads it."""
    return const(float(a)), const(float(b))


# The remainder supplied by the number backend, on the constant operands the
# expression form has when its value is a constant.
WITH_FMOD = ExprOps(remainder=lambda a, b: const(NUMBERS.mod(float(a), float(b))))


def random_format(rng) -> tuple[NumberFormat, dict]:
    p = rng.choice([0, 1, 2, 3])
    fmt = NumberFormat(places=p, int_slots=rng.choice([1, 3, 4, 6, 7]), negatives=rng.random() < 0.7,
                       include_sign=rng.random() < 0.4, group_with_commas=rng.random() < 0.7,
                       show_ellipsis=rng.random() < 0.3, unit=rng.choice([None, "u", "^u"]))
    return fmt, {"anchor": rng.choice([None, (0.3, -1.2)]),
                 "edge": rng.choice([(-1, 0), (1, 0), (0, 0), (-1, 1), (1, -1), (0, -1)])}


def test_the_expression_form_equals_the_number_form() -> None:
    """Over random formats and values (in range, out of it, ties, signs), every glyph's
    state, presence and place in the expression form, its registers evaluated in order
    with the remainder supplied by the number backend, equals the number form's."""
    rng = random.Random(11)
    compared = 0
    for _ in range(150):
        fmt, place = random_format(rng)
        top = 10.0 ** fmt.int_slots
        for _ in range(12):
            v = rng.choice([rng.uniform(-top, top) * rng.random() ** 3, round(rng.uniform(-top, top), fmt.places),
                            (rng.randrange(1000) + 0.5) / 10 ** fmt.places, -0.004, 0.0, top - 0.004, -top * 1.5,
                            top * 7])
            want = lay_out(NUMBERS, v, fmt, BOXES, buff=0.048, unit_gap=0.19, **place)
            got = lay_out(WITH_FMOD, const(v), fmt, BOXES, buff=0.048, unit_gap=0.19, store=evaluated, **place)
            for w, g in zip(want.placed, got.placed, strict=True):
                assert (w.role, w.slot) == (g.role, g.slot)
                for a, b in ((w.state, g.state), (w.shown, g.shown), (w.x, g.x), (w.y, g.y)):
                    b = float(b) if isinstance(b, Expr) else b
                    assert (a == b) or (a is None and b is None), (v, fmt, w, g)
            assert [float(c) for c in got.box] == list(want.box)
            compared += 1
    assert compared == 1800


def leaves(e: Expr) -> set[int]:
    out, stack, seen = set(), [e], set()
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        if not x.args:
            out.add(x.op)
        stack.extend(x.args)
    return out


def test_registers_hold_the_shared_arithmetic() -> None:
    """The default format keeps 11 registers (Tracker nodes, two components each, the
    value read only by the first), and every glyph's place and state reads registers and
    constants only. The remainder here is an opaque leaf: this checks the shape of the
    programs, not their values."""
    slots = iter(range(10 ** 6))
    opaque = ExprOps(remainder=lambda a, b: runtime_input(next(slots)))
    regs = TrackerRegisters()
    layout = lay_out(opaque, time(), NumberFormat(), BOXES, buff=0.048, anchor=(0.0, 0.0), store=regs)
    assert [t.key for t in regs.trackers] == ["R0", *(f"S{i}" for i in range(8)), "Rh", "Rl"]
    assert all(len(t.value) == 2 for t in regs.trackers)
    reads_time = [t.key for t in regs.trackers if any(isinstance(c, Expr) and c.has_time and Op.Time in leaves(c)
                                                     for c in t.value)]
    assert reads_time == ["R0"]
    for p in layout.placed:
        for e in (p.state, p.shown, p.x, p.y):
            if isinstance(e, Expr):
                assert leaves(e) <= {Op.Read, Op.Const}, (p, leaves(e))


def test_the_composed_source_names_every_item_once(fake) -> None:
    fmt = NumberFormat(include_sign=True, show_ellipsis=True, unit=r"\text{kg}")
    comp = compose(fmt)
    st = fake.structure(TypesetRequest("math", comp.source))
    nodes = CHOICE.nodes(fmt, comp, st)
    named = [i for n in nodes for _, i in n.items]
    assert sorted(named) == list(range(len(st.items)))
    roles = [(n.role, len(n.items)) for n in nodes]
    assert roles[:2] == [("mark", 2), ("sign", 2)] and roles.count(("digit", 10)) == 8
    default = CHOICE.nodes(NumberFormat(), compose(NumberFormat()), fake.structure(
        TypesetRequest("math", compose(NumberFormat()).source)))
    assert len(default) == 12  # with 11 registers: 23 nodes (the execution file's count)


def test_the_composed_source_on_the_library(tool) -> None:
    """The library sets each candidate of a composed source as its own item(s): a digit,
    a sign and a mark one each."""
    for fmt in (NumberFormat(), NumberFormat(places=0, int_slots=3, negatives=False),
                NumberFormat(include_sign=True, show_ellipsis=True, unit=r"^\circ"),
                NumberFormat(unit=r"\text{M-Units}", group_with_commas=False)):
        comp = compose(fmt)
        st = tool.structure(TypesetRequest("math", comp.source))
        found = items_by_candidate(comp, st)
        assert len(found["dots",]) == 3 if fmt.show_ellipsis else ("dots",) not in found
        assert sum(len(v) for v in found.values()) == len(st.items)


def test_a_number_given_an_expression_waits_for_the_choice_member_and_k1g(fake) -> None:
    for make in (lambda: DecimalNumber(time()), lambda: Integer(time() * 2), lambda: Variable(time(), "x")):
        with pytest.raises(NotImplementedError, match=r"glyph choice member \(AD9\) and K1\.g") as e:
            make()
        assert str(e.value).startswith(__file__)
    d = DecimalNumber(3.25)
    source = d.node.source
    with pytest.raises(NotImplementedError, match="AD9"):
        d.set_value(time())
    assert d.node.source == source and d.get_value() == 3.25
    assert DecimalNumber(const(2.5) * 3).node.source == "{7}{.}{5}{0}"  # a constant expression is a number


def test_variables_tracker_waits(fake) -> None:
    v = Variable(2, "x")
    with pytest.raises(NotImplementedError, match="value tracker") as e:
        v.tracker
    assert str(e.value).startswith(__file__)


def test_box_reads_of_a_constant_are_numbers(fake) -> None:
    d = DecimalNumber(12.5)
    assert isinstance(d.get_left(), np.ndarray) and not any(isinstance(c, Expr) for c in d.get_left())


def test_the_mark_and_nan_agree_in_both_forms() -> None:
    """Below the range without negatives both forms place `<`; NaN shows nothing in either,
    with one box."""
    from palladion.tex.digits import BELOW
    fmt = NumberFormat(int_slots=3, negatives=False, unit="u", show_ellipsis=True, include_sign=True)
    for v in (-1234.0, -999.996, float("-inf")):
        for ops, value, store in ((NUMBERS, v, None), (WITH_FMOD, const(v), evaluated)):
            kw = {"store": store} if store else {}
            mark = next(p for p in lay_out(ops, value, fmt, BOXES, buff=0.048, **kw).placed if p.role == "mark")
            assert float(mark.state) == BELOW and bool(float(mark.shown)), v
    for place in ({"anchor": None}, {"anchor": (0.3, -1.2), "edge": (1, 1)}):
        a = lay_out(NUMBERS, math.nan, fmt, BOXES, buff=0.048, unit_gap=0.19, **place)
        b = lay_out(WITH_FMOD, const(math.nan), fmt, BOXES, buff=0.048, unit_gap=0.19, store=evaluated, **place)
        assert not any(bool(p.shown) for p in a.placed)
        assert not any(bool(float(p.shown)) if isinstance(p.shown, Expr) else p.shown for p in b.placed)
        assert [float(c) for c in b.box] == list(a.box)


def test_an_inkless_unit_has_no_node_and_no_gap(fake) -> None:
    fmt, plain = NumberFormat(unit=""), NumberFormat()
    comp = compose(fmt)
    st = fake.structure(TypesetRequest("math", comp.source))
    nodes = CHOICE.nodes(fmt, comp, st)
    assert not any(n.role == "unit" for n in nodes)
    drawn = CHOICE.layout_format(fmt, comp, st)
    a = lay_out(NUMBERS, 12.5, drawn, BOXES, buff=0.048, unit_gap=0.19)
    b = lay_out(NUMBERS, 12.5, plain, BOXES, buff=0.048, unit_gap=0.19)
    assert a == b


def test_an_inkless_spacing_unit_on_the_library(tool) -> None:
    fmt = NumberFormat(unit=r"\,")
    comp = compose(fmt)
    st = tool.structure(TypesetRequest("math", comp.source))
    assert not any(n.role == "unit" for n in CHOICE.nodes(fmt, comp, st))
    assert CHOICE.layout_format(fmt, comp, st).unit is None
