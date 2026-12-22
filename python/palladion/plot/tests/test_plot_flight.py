"""`c2p` and `n2p` in expressions: a mark that flies from a plot to a number line needs no
map of the author's own (the adaptive layout design, section 1)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.mobject import Vector

from .test_coords import ev


def both(p, t: float, u: float) -> np.ndarray:
    """`p` with the first tracker at `t` and the second at `u`."""
    def value(e):
        if not isinstance(e, X.Expr):
            return float(e)
        if e.op == X.Op.Read:
            return {"t": t, "u": u}[keys[id(e)]]
        if not e.args:
            return ev(e, 0.)
        return ev(X.Expr(e.op, e.type, tuple(X.lift(value(a)) for a in e.args)), 0.)

    keys = p[1]
    return np.array([value(c) for c in p[0]])


def test_a_mark_flies_from_a_plot_to_a_number_line_in_any_order_of_factors() -> None:
    ax = P.Axes(x_range=(0, 2), y_range=(0, 1, .5), x_length=5, y_length=4).shift(P.LEFT)
    line = P.NumberLine(x_range=(0, 1, .5), length=6).shift(2 * P.DOWN)
    t, u = (P.ValueTracker(0., key=k) for k in "tu")
    s, w = t.value, u.value
    names = {id(s): "t", id(w): "u"}
    f = 1 - s / 4
    forms = [ax.c2p(s, f) * (1 - w) + line.n2p(f) * w,
             (1 - w) * ax.c2p(s, f) + w * line.n2p(f),
             ax.c2p(s, f) + w * (line.n2p(f) - ax.c2p(s, f)),
             (1 - w) * ax.c2p(1, .75) + w * line.n2p(f)]
    for form in forms:
        assert isinstance(form, np.ndarray) and len(form) == 3
    for tt, uu in ((0., 0.), (1., 0.), (1., .5), (1., 1.)):
        want = ax.c2p(tt, 1 - tt / 4) * (1 - uu) + line.n2p(1 - tt / 4) * uu
        for form in forms[:3]:
            np.testing.assert_allclose(both((form, names), tt, uu), want, atol=1e-12)
    P.Dot().move_to(forms[1])


@pytest.mark.parametrize("op", ["__add__", "__sub__", "__mul__", "__truediv__"])
def test_a_value_and_a_live_point_combine_in_either_order(op) -> None:
    import operator
    f = getattr(operator, op)
    s = P.ValueTracker(1., key="s").value
    v = Vector([s, 2., 0.5])
    got = f(s, v)
    assert isinstance(got, Vector)
    for g, c in zip(got, v, strict=True):
        assert ev(g, 3.) == pytest.approx(f(3., ev(c, 3.)))
