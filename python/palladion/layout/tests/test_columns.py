"""The label column's arithmetic, its orders and its refusals. Films are in test_columns_built.py."""

import itertools
import math
import random

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.layout.areas import Area
from palladion.layout.columns import apart, apart_live, stacked
from palladion.layout.instants import Instants, Unknown


def least_squares(levels, sizes, gap, low, high):
    """The best places by exhaustion: every way to press neighbours together and to hold a
    group at an end, the best among those that fit."""
    n, offsets = len(levels), stacked(sizes, gap)[0]
    best = math.inf, None
    for cuts in itertools.product((False, True), repeat=n - 1):
        groups, start = [], 0
        for i in range(n):
            if i == n - 1 or cuts[i]:
                groups.append(range(start, i + 1))
                start = i + 1
        shifts = []
        for g in groups:
            free = sum(levels[i] - offsets[i] for i in g) / len(g)
            shifts.append((free,) if low is None else (free, low, high - stacked(sizes, gap)[1]))
        for choice in itertools.product(*shifts):
            at = [offsets[i] + s for g, s in zip(groups, choice) for i in g]
            if low is not None and (at[0] - sizes[0] / 2 < low - 1e-9 or at[-1] + sizes[-1] / 2 > high + 1e-9):
                continue
            if any(b - a < (p + q) / 2 + gap - 1e-9 for a, b, p, q in zip(at, at[1:], sizes, sizes[1:])):
                continue
            cost = sum((a - y) ** 2 for a, y in zip(at, levels))
            if cost < best[0]:
                best = cost, at
    return best[1]


def cases(count, longest, seed):
    rng = random.Random(seed)
    for i in range(count):
        n = rng.randint(1, longest)
        levels = [rng.choice((rng.uniform(-3, 3), round(rng.uniform(-2, 2)))) for _ in range(n)]
        if rng.random() < .7:
            levels.sort()
        sizes, gap = [rng.uniform(.1, .6) for _ in range(n)], rng.choice((0., .1, .3))
        need = stacked(sizes, gap)[1]
        low = None if i % 3 == 0 else rng.uniform(-3, 1)
        high = None if low is None else low + need + rng.choice((0., rng.uniform(0, 4)))
        yield levels, sizes, gap, low, high


def test_the_places_are_the_least_squares_ones():
    for levels, sizes, gap, low, high in cases(400, 5, 1):
        offsets, need = stacked(sizes, gap)
        at = apart(levels, offsets) if low is None else apart(levels, offsets, low, high - low - need)
        np.testing.assert_allclose(at, least_squares(levels, sizes, gap, low, high), atol=1e-9)


def test_the_closed_form_gives_the_same_places():
    for levels, sizes, gap, low, high in cases(600, 14, 2):
        offsets, need = stacked(sizes, gap)
        room = () if low is None else (low, high - low - need)
        sums = [0.]
        for y, o in zip(levels, offsets):
            sums.append(sums[-1] + y - o - (room[0] if room else 0.))
        live = [float(v) for v in apart_live(sums, offsets, *room)]
        np.testing.assert_allclose(live, apart(levels, offsets, *room), atol=1e-12)


def dots(*places):
    return [P.Dot((x, y, 0.), key=f"d{i}") for i, (x, y) in enumerate(places)]


def boxes(n, height=.4, width=.8):
    return [P.Rectangle(width=width, height=height, key=f"l{i}") for i in range(n)]


def middles(column):
    return [row.label.get_center() for row in column]


def test_fixed_points_give_numbers():
    """Three marks at one height: given first on top, .5 apart, about that height."""
    column = P.LabelColumn(list(zip([(0, 1), (0, 1), (0, 3)], boxes(3))), gap=.1, buff=.5)
    np.testing.assert_allclose(middles(column), [(.9, 1.25, 0), (.9, .75, 0), (.9, 3, 0)], atol=1e-9)
    assert all(row.leader is not None for row in column)  # one label had to move, so each has a leader
    start, end = column[0].leader.get_start(), column[0].leader.get_end()
    np.testing.assert_allclose((start, end), [(.06, 1, 0), (.44, 1.25, 0)], atol=1e-9)


@pytest.mark.parametrize("side, middle", [(P.RIGHT, (.9, 0)), (P.LEFT, (-.9, 0)), (P.UP, (0, .7)), (P.DOWN, (0, -.7))])
def test_each_side(side, middle):
    column = P.LabelColumn([((0, 0), boxes(1)[0])], side)
    np.testing.assert_allclose(middles(column)[0][:2], middle, atol=1e-9)


def test_an_area_bounds_the_column():
    area = Area(2., -1., 3.5, 1., "ends")
    column = P.LabelColumn(list(zip([(0, .9), (0, 5), (2.5, -4)], boxes(3))), within=area, gap=.1)
    # The third mark comes into the area, so all three stand past it, still inside.
    np.testing.assert_allclose(middles(column), [(3.1, .3, 0), (3.1, .8, 0), (3.1, -.8, 0)], atol=1e-9)


def test_labels_that_cannot_fit_are_refused_with_the_numbers():
    area = Area(0., 0., 1., 1., "ends")
    with pytest.raises(ValueError, match=r"3 labels with a gap of 0.12 need a height of 1.44 and the area 'ends' has "
                                         r"1.00, 0.44 too little.*smaller type or a larger area"):
        P.LabelColumn(list(zip([(0, 0)] * 3, boxes(3))), within=area)
    with pytest.raises(ValueError, match=r"gap=0.2, "):
        P.LabelColumn(list(zip([(0, 0)] * 2, boxes(2))), within=area, gap=.3)
    with pytest.raises(ValueError, match=r"a width of 1.20 and the area 'ends' has 1.00"):
        P.LabelColumn([((0, 0), boxes(1, width=1.2)[0])], within=area)


def test_a_row_is_found_by_its_mark_its_label_and_its_place():
    a, b = dots((0, 0), (0, 1))
    first, second = boxes(2)
    column = P.LabelColumn({a: first, b: second})
    assert column[b] is column[second] is column[1] and len(column) == 2
    assert column[b].label is second and second in column[b] and column[b].leader in column[b]
    with pytest.raises(KeyError, match="neither a mark nor a label"):
        column[P.Dot()]


@pytest.mark.parametrize("labels, message", [
    ({}, "at least one label"),
    ([(1., None)], "a label is an object"),
    ([((0, 0), "coal")], r"write P.Text\('coal'\)"),
    ([(1., P.Square())], "a mark is an object or a point"),
    ([((0, math.nan), P.Square())], "finite"),
    ([((0, 0), s := P.Square()), ((0, 1), s)], "for two marks"),
])
def test_what_is_not_a_mark_or_a_label_is_named(labels, message):
    with pytest.raises((TypeError, ValueError), match=message):
        P.LabelColumn(labels)


# -- what Python knows of a frame ----------------------------------------------------------

def test_a_value_at_a_frame_follows_the_clips():
    from palladion.core import FROM_CURRENT, Tracker
    from types import SimpleNamespace

    span = SimpleNamespace
    a, b = Tracker(), Tracker()
    a.value = (2., 0.)
    b.value = (a.read("value") * 10. + X.time(), 0.)
    one, two = span(f=(10, 20)), span(f=(20, 30))
    a.tween("value", start=FROM_CURRENT, to=(4., 0.), during=one)
    a.progress("value", lambda p, x, y: (x + p * p, y), during=two)
    book = Instants(lambda iv: iv.f, 10.)
    got = [book.number(b.read("value"), f) for f in (0, 10, 15, 20, 25, 40)]
    np.testing.assert_allclose(got, [20, 21, 31.5, 42, 45, 54])
    assert book.cuts == {10, 20, 30}


def test_a_value_only_the_build_knows_has_no_answer():
    a = P.Dot()
    a.node.spring("translation", target=(1., 0., 0.), during=None, stiffness=1., damping=1.)
    with pytest.raises(Unknown):
        Instants(lambda iv: (0, 1), 10.).number(a.live.get_center()[0], 0)
