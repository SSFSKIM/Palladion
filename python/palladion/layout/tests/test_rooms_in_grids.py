"""A number that changes and says how far, as an entry of a matrix or a table: it keeps the room of its widest value."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.layout.tests.test_item_animations import drawn, films  # noqa: F401
from palladion.layout.tests.test_number_items import measured, read  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def number(value, low=-100, high=100, **more):
    return P.DecimalNumber(value, **{"num_decimal_places": 1, "value_range": (low, high), **more})


GRIDS = {
    "matrix": lambda *m: P.MobjectMatrix([m[:2], m[2:]]),
    "centred matrix": lambda *m: P.MobjectMatrix([m[:2], m[2:]], element_alignment_corner=P.ORIGIN),
    "table": lambda *m: P.MobjectTable([m[:2], m[2:]], include_outer_lines=True),
    "right table": lambda *m: P.MobjectTable([m[:2], m[2:]], arrange_in_grid_config={"col_alignments": "rr"},
                                             include_outer_lines=True),
}


@pytest.mark.parametrize("grid", GRIDS)
def test_a_signed_number_keeps_clear_of_what_stands_beside_it(grid, films):  # noqa: F811
    v = P.ValueTracker(99.)
    cells = P.MathTex("1"), number(v.value), P.MathTex("2"), P.MathTex("-3")
    made = GRIDS[grid](*cells)
    beside = [read(m) for m in (cells[0], cells[2], cells[3])]
    uprights = [read(m) for m in (made.get_brackets() if grid.endswith("matrix") else made.get_vertical_lines())]
    s = P.Scene(fps=30)
    s.add(v, made)
    s.play(v.animate(rate_func=P.linear).set_value(-99.))
    film, right = films.of(s), []
    for f in range(30):
        got = drawn(film, f)[:, :4]
        others = np.array([*beside, *uprights])
        digits = np.array([b for b in got if np.abs(others - b).max(axis=1).min() > .02 and b[3] - b[1] < 1
                           and b[2] - b[0] < 1])
        l, b, r, t = *digits[:, :2].min(axis=0), *digits[:, 2:].max(axis=0)
        for x0, _, x1, _ in others[[0, *range(3, len(others))]]:  # what stands left or right of it
            assert l > x1 + .05 or r < x0 - .05, (f, (l, b, r, t), (x0, x1))
        right.append(r)
    if grid in ("matrix", "right table"):  # aligned by its right edge, which stands still
        assert np.ptp(right) < .03


def test_the_grid_is_as_large_at_every_value_and_as_manims_where_nothing_changes():
    def width(value):
        v = P.ValueTracker(value)
        m = P.MobjectMatrix([[number(v.value), P.MathTex("1")]])
        t = P.MobjectTable([[number(v.value), P.MathTex("1")], [P.MathTex("1"), P.MathTex("1")]])
        return m.width, t.width, t.get_cell((1, 1)).width

    assert width(1.) == pytest.approx(width(-88.))
    still = P.MobjectMatrix([[P.MathTex("1"), P.MathTex("2")]])
    assert still.get_entries()[1].get_right()[0] - still.get_entries()[0].get_right()[0] == pytest.approx(1.3)


def test_columns_stand_further_apart_only_where_the_room_needs_it():
    v = P.ValueTracker(1.)
    wide = P.MobjectMatrix([[P.MathTex("1"), number(v.value, num_decimal_places=2), P.MathTex("2")]])
    a, _, c = (m.get_right()[0] for m in wide.get_entries())
    assert c - a > 2.6 + .1
    small = P.MobjectMatrix([[P.MathTex("1"), number(v.value, -9, 9), P.MathTex("2")]])
    a, _, c = (m.get_right()[0] for m in small.get_entries())
    assert c - a == pytest.approx(2.6)


def test_a_number_with_no_range_is_placed_as_it_stands():
    v = P.ValueTracker(1.)
    m = P.MobjectMatrix([[P.DecimalNumber(v.value), P.MathTex("2")]])
    assert m.get_entries()[0].get_right()[0] - m.get_entries()[1].get_right()[0] == pytest.approx(-1.3)


@pytest.mark.parametrize("grid", GRIDS)
@pytest.mark.parametrize("side", [0, 2], ids=["left", "right"])
def test_a_number_in_a_group_keeps_its_place_in_it(grid, side):
    """It stood over the words before it, by as much as its widest value takes."""
    for value, digit in ((1., .07), (-88.8, .02)):  # a 1 stands in the middle of its slot
        v = P.ValueTracker(value)
        words, n, tail = P.MathTex("x="), number(v.value, edge_to_fix=(P.LEFT, 0, P.RIGHT)[side]), P.MathTex("y")
        group = P.VGroup(words, n, tail).arrange(P.RIGHT)

        def places():
            at = read(words)
            return read(n)[side] - at[0], read(n)[1] - at[1], read(tail)[0] - at[0]

        before = places()
        GRIDS[grid](group, P.MathTex("1"), P.MathTex("2"), P.MathTex("3"))
        assert np.allclose(places(), before, atol=digit), (value, before, places())
        assert read(words)[2] < read(n)[0] and read(n)[2] < read(tail)[0]


@pytest.mark.parametrize("side", [-1, 0, 1])
@pytest.mark.parametrize("face", [{}, {"font": "Noto Serif"}], ids=["TeX", "text"])
def test_a_number_told_which_edge_to_keep_has_it_where_it_stands(side, face):
    def edge():
        l, b, r, _ = read(n)
        return (l, (l + r) / 2, r)[side + 1], b

    n = number(P.ValueTracker(-42.5).value, **face).shift(P.UP)
    before = edge()
    assert n._set_evenly(side=side) is not None or face and side < 0
    assert np.allclose(edge(), before, atol=.02) and n._follow.edge[0] == side
