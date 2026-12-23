"""Where labels stand beside curves, on numbers: every promise of `beside`, checked another way."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.layout.beside import CLOSER, Curve, Mark, NoPlace, Wish, choose, evenly

ROOM = (0., 0., 9., 6.)
SIZE = (.6, .3)
BUFF = .12


def curve(name, f, low=.5, high=8.5, reach=.025):
    x = np.linspace(low, high, 500)
    return Curve(name, evenly(np.column_stack([x, f(x)]), ROOM), reach)


def far(at, size, points) -> float:
    """From a box to the nearest of `points`, one by one."""
    best = math.inf
    for p in points:
        best = min(best, math.hypot(*(max(abs(p[k] - at[k]) - size[k] / 2, 0.) for k in (0, 1))))
    return best


def check(curves, at, sizes, marks=(), room=ROOM, closest=2):
    least = BUFF * CLOSER[closest][0]
    for i, (c, a, size) in enumerate(zip(curves, at, sizes)):
        assert room[0] - 1e-9 <= a[0] - size[0] / 2 and a[0] + size[0] / 2 <= room[2] + 1e-9
        assert room[1] - 1e-9 <= a[1] - size[1] / 2 and a[1] + size[1] / 2 <= room[3] + 1e-9
        gaps = [far(a, size, np.concatenate(o.runs)) - o.reach for o in curves]
        assert least - .01 <= gaps[i] <= 3 * BUFF, (c.name, gaps)
        assert all(g > gaps[i] and g >= least - .01 for j, g in enumerate(gaps) if j != i), (c.name, gaps)
        for m in marks:
            assert far(a, size, m.points) - m.reach >= least - .01, (c.name, m.name)
        for j, (b, other) in enumerate(zip(at, sizes)):
            if j != i:
                assert any(abs(a[k] - b[k]) >= (size[k] + other[k]) / 2 for k in (0, 1)), (c.name, curves[j].name)


def place(curves, sizes=None, marks=(), wishes=None, room=ROOM, **more):
    sizes = sizes or [SIZE] * len(curves)
    at = choose(curves, sizes, room, list(marks), BUFF, wishes or [Wish()] * len(curves), **more)
    check(curves, at, sizes, marks, room, more.get("closest", 2))
    return np.array(at)


def arcs(*tops, low=.5):
    """Throws from one point: each comes down where another one may."""
    return [curve(f"top {t}", lambda x, t=t, w=w: low + 4 * t * (x - .5) * (w - (x - .5)) / w ** 2, high=.5 + w)
            for t, w in tops]


FAMILIES = {
    "arcs": arcs((.5, 6), (1.7, 7.5), (3., 8), (4.6, 5)),
    "decays": [curve(f"k{k}", lambda x, k=k: .6 + 4.5 * np.exp(-k * (x - .5) / 8)) for k in (1, 2, 4, 8)],
    "growth": [curve(f"k{k}", lambda x, k=k: .5 + .25 * np.exp(k * (x - .5) / 8)) for k in (1, 2, 3)],
    "waves": [curve("sin", lambda x: 3 + 2 * np.sin(x)), curve("cos", lambda x: 3 + 2 * np.cos(x))],
    "bells": [curve(f"s{s}", lambda x, s=s: .5 + 1.2 / s * np.exp(-((x - 4.5) / s) ** 2 / 2)) for s in (.3, .6, 1.2)],
    "lines": [curve("a", lambda x: 1 + .5 * x), curve("b", lambda x: 5 - .4 * x), curve("c", lambda x: 0 * x + 3)],
}


@pytest.mark.parametrize("name", FAMILIES)
def test_every_label_stands_beside_its_own_curve_and_clear_of_the_rest(name):
    place(FAMILIES[name])


def test_random_families_keep_the_promise_or_are_refused():
    rng, placed = np.random.default_rng(3), 0
    for _ in range(20):
        curves = [curve(f"c{k}", lambda x, a=a: 3 + a[0] * np.sin(a[1] * x + a[2]) + a[3] * (x - 4.5) / 8)
                  for k, a in enumerate(np.column_stack([rng.uniform(.2, 2, 4), rng.uniform(.2, 2, 4), rng.uniform(0, 6, 4),
                                                         rng.uniform(-2, 2, 4)]))]
        try:
            place(curves)
            placed += 1
        except NoPlace:
            pass
    assert placed >= 14


def test_curves_that_rise_and_come_down_are_named_at_their_crests_on_one_side():
    curves = FAMILIES["arcs"]
    at = place(curves)
    for c, a in zip(curves, at):
        run = np.concatenate(c.runs)
        crest = run[run[:, 1].argmax()]
        assert a[1] > crest[1] and abs(a[0] - crest[0]) < 1.3, c.name
    lone, = place(curves[2:3])  # the widest, about x = 4.5
    assert abs(lone[0] - 4.5) < .1


def test_other_curves_are_named_near_their_ends():
    for name in ("growth", "lines"):
        for a in place(FAMILIES[name]):
            assert a[0] > 7, name


def test_a_curve_with_no_crest_among_arcs_stands_with_them():
    fall = curve("fall", lambda x: 5.4 - .08 * (x - .5) ** 2)
    at = place([curve("near", lambda x: 1 + 3 * np.exp(-((x - 4.5) / 2) ** 2)), curve("low", lambda x: .5 + np.exp(
        -((x - 4.5) / 2) ** 2)), fall])
    assert 3 < at[2][0] < 7


def test_the_author_says_where_and_on_which_side():
    c = [curve("k", lambda x: 1 + .4 * x)]
    for at, x in (("start", .5), ("end", 8.5), (.5, 4.5), (0., .5)):
        assert abs(place(c, wishes=[Wish(at)])[0][0] - x) <= .75
    for side in ((0., 1., 0.), (0., -1., 0.)):
        a, = place(c, wishes=[Wish(.5, side[:2])])
        assert (a[1] - (1 + .4 * a[0])) * side[1] > 0
    with pytest.raises(NoPlace) as e:
        place(c, wishes=[Wish("crest")])
    assert e.value.blocks[0][0] == "crest"


def test_a_label_wide_or_high_keeps_the_same_gap():
    c = [curve("k", lambda x: 1 + .4 * x)]
    for size in ((2., .3), (.3, 1.2), (.1, .1)):
        place(c, sizes=[size])


def test_what_is_named_is_kept_clear_of():
    c = [curve("k", lambda x: 1 + .4 * x)]
    free, = place(c)
    line = Mark("a line", evenly(np.array([(free[0], 0.), (free[0], 6.)]), ROOM)[0])
    note = Mark("a note", boxes=np.array([[free[0] - 1, free[1] - 1, free[0] + 1, free[1] + 1]]))
    square = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1.)]) * 2 + free
    fill = Mark("a square", evenly(np.vstack([square, square[:1]]), ROOM)[0], fills=[square])
    for mark in (line, note, fill):
        at, = place(c, marks=[mark])
        if len(mark.boxes) or mark.fills:
            half = 1 if len(mark.boxes) else 2
            assert np.abs(at - free).max() > half, mark.name


def test_nothing_stands_between_a_label_and_its_curve():
    """A line just above the curve: the label goes below, not past the line."""
    c = [curve("k", lambda x: 0 * x + 3)]
    line = Mark("a line", evenly(np.array([(0., 3.06), (9., 3.06)]), ROOM)[0])
    assert place(c, marks=[line])[0][1] < 3


def test_a_label_with_no_place_is_named_with_what_is_in_its_way():
    close = [curve(n, lambda x, d=d: 3 + d + .1 * x) for n, d in (("low", 0), ("middle", .3), ("high", .6))]
    with pytest.raises(NoPlace) as e:
        place(close)
    assert e.value.which == 1 and {n for n, _ in e.value.blocks[:2]} == {"low", "high"} and not e.value.alone


def test_labels_with_places_of_their_own_but_not_together():
    room = (0., 0., 1., 1.)
    pair = [Curve(n, evenly(np.array(p), room), 0.) for n, p in (("a", [(0., .02), (1., .02)]), ("b", [(0., .98), (1., .98)]))]
    with pytest.raises(NoPlace) as e:
        place(pair, sizes=[(.95, .42)] * 2, room=room)
    assert e.value.alone


def test_a_pole_is_not_a_curve_to_keep_clear_of_far_outside():
    x = np.linspace(.5, 8.5, 2000)
    runs = [r for part in np.split(x, [1000]) for r in evenly(np.column_stack([part, 3 + 1 / (part - 4.5001)]), ROOM)]
    assert all(np.abs(r).max() < 10 for r in runs)
    place([Curve("1/x", runs)])


def test_the_same_picture_has_the_same_labels():
    np.testing.assert_array_equal(place(FAMILIES["arcs"]), place(FAMILIES["arcs"]))
