"""The label column's arithmetic, its orders and its refusals. Films are in test_columns_built.py."""

import dataclasses
import itertools
import math
import random

import numpy as np
import pytest

import palladion as P
from palladion.layout.areas import Area
from palladion.layout.columns import apart, apart_live, stacked
from palladion.mobject import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures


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
    column = P.LabelColumn(list(zip([(0, .9), (0, 5), (1.9, -4)], boxes(3))), within=area, gap=.1)
    # The third mark comes near the area, so all three stand past it, still inside.
    np.testing.assert_allclose(middles(column), [(2.8, .3, 0), (2.8, .8, 0), (2.8, -.8, 0)], atol=1e-9)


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


@pytest.mark.parametrize("side, mark, area", [
    (P.RIGHT, (2.8, 0), Area(2, -1, 3.5, 1, "ends")), (P.LEFT, (-2.8, 0), Area(-3.5, -1, -2, 1, "ends")),
    (P.UP, (0, 2.8), Area(-1, 2, 1, 3.5, "ends"))])
def test_a_lane_that_would_cover_its_marks_is_refused_with_the_shortfall(side, mark, area):
    """The mark is at 2.8, the labels stand .3 past it and are .8 long: .4 more than there is."""
    with pytest.raises(ValueError, match=r"'ends' is 0.40 too (narrow|short).*2.80.*a smaller buff"):
        P.LabelColumn([(mark, boxes(1, .8, .8)[0])], side, within=area, buff=.3)


def test_labels_of_marks_at_one_height_keep_the_given_order():
    column = P.LabelColumn(list(zip([(0, 1), (0, 1 + 1e-13), (0, 1 - 1e-13)], boxes(3))))
    heights = [m[1] for m in middles(column)]
    assert heights == sorted(heights, reverse=True)
    beside = P.LabelColumn(list(zip([(1, 0), (1, 0)], boxes(2))), side=P.UP)
    assert middles(beside)[0][0] < middles(beside)[1][0]


class Digits(FakeStructures):
    """Digits whose widths and heights all differ."""

    def _get(self, request):
        got, src = super()._get(request), request.source
        def ink(it):
            c, (x0, y0, x1, y1) = src[it.source[0]:it.source[1]], it.ink
            return (x0, y0, x0 + .2 + .03 * int(c), y1 + .01 * int(c)) if c.isdigit() else it.ink
        return dataclasses.replace(got, items=tuple(dataclasses.replace(it, ink=ink(it)) for it in got.items))


@pytest.fixture
def digits():
    with using_measure_provider(Digits()):
        yield


@pytest.mark.parametrize("low, high", [(0, 9999), (-250, 40), (0, 7), (-9, 120000)])
def test_the_room_kept_for_a_number_holds_every_value_of_its_range(digits, low, high):
    """The widest value found by trying them, against what the column keeps."""
    from palladion.layout.columns import _extent

    t = P.ValueTracker(1.)
    n = P.DecimalNumber(t.value, value_range=(low, high), num_decimal_places=0)
    tried = {int(v) for v in np.linspace(low, high, 400)} | {low, high, *(
        s * int(d * k) for d in "123456789" for k in range(1, 7) for s in (1, -1) if low <= s * int(d * k) <= high)}
    made = [P.DecimalNumber(v, num_decimal_places=0) for v in tried]
    for dim in (0, 1):
        most = max(float(m.length_over_dim(dim)) for m in made)
        kept = _extent(n, dim)
        assert most - 1e-9 <= kept <= most * 1.35, (dim, most, kept)
    scaled = P.VGroup(P.DecimalNumber(t.value, value_range=(low, high), num_decimal_places=0).scale(.5))
    assert _extent(scaled, 0) == pytest.approx(.5 * _extent(n, 0))
    need = _extent(n, 0)
    with pytest.raises(ValueError, match="has a width of"):
        P.LabelColumn([((0, 0), n)], within=Area(1, -1, 1 + need - .01, 1), buff=.1)


def test_a_number_that_does_not_say_how_far_it_goes_is_refused(digits):
    t = P.ValueTracker(1.)
    for label in (P.DecimalNumber(t.value), P.VGroup(P.Square(), P.DecimalNumber(t.value))):
        with pytest.raises(ValueError, match=r"value_range=\(low, high\)"):
            P.LabelColumn([((0, 0), label)])
    P.LabelColumn([((0, 0), P.DecimalNumber(3))])
