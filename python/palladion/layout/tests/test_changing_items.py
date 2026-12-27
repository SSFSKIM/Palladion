"""What changes with a value as an item of a layout (`layout/rooms.py`): a number that says how far it goes, a
`P.Readout`, and a group that holds one. The item is its room, so nothing in the layout moves with the value."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.rooms import changing, set_evenly
from palladion.layout.tests.test_group_items import centre, handed
from palladion.layout.tests.test_item_animations import drawn, films, same_picture  # noqa: F401
from palladion.layout.tests.test_number_items import measured, read  # noqa: F401
from palladion.mobject.membership import held, item_group
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
TOP = 180.


def number(v, **more):
    return P.DecimalNumber(v.value if isinstance(v, P.ValueTracker) else v,
                           **{"value_range": (0, TOP), "num_decimal_places": 0, "font_size": 36, **more})


def readout(v):
    return P.Readout("angle ", number(v), "°")


def named(v):
    """A group as an author arranges one: the number last."""
    return P.VGroup(P.Text("mean", font_size=30), number(v, num_decimal_places=1)).arrange(P.RIGHT)


def stacked(v):
    return P.VGroup(P.Text("the angle", font_size=30), readout(v), P.Square(.3)).arrange(P.DOWN, buff=.1)


CHANGING = {"number": number, "readout": readout, "group": named, "group of a readout": stacked}
changing_items = pytest.mark.parametrize("make", CHANGING.values(), ids=list(CHANGING))


def stage(r, v):
    """Items of a layout, two of them changing; the same for the same `r`."""
    out = [r.choice([lambda: P.Text("a line", font_size=32), lambda: P.Square(.5),
                     lambda: P.VGroup(P.Text("ab"), P.Circle(.2)).arrange(P.RIGHT)])() for _ in range(2)]
    for _ in range(2):
        m = r.choice(list(CHANGING.values()))(v)
        if r.random() < .4:
            m.scale(r.uniform(.6, 1.4))
        if r.random() < .2:
            m.rotate(P.PI / 2)
        out.insert(r.randint(0, len(out)), m)
    return out


def laid_out(r, items):
    align = r.choice(["start", "center", "end", "baseline"])
    how = r.randrange(4)
    if how == 0:
        return P.Flex(*items, gap=.2, align=align)
    if how == 1:
        return P.Flex(*items, direction="column", gap=.2, align=align, padding=r.choice([0, .2]))
    if how == 2:
        return P.Grid(*items, columns=2, column_gap=.3, row_gap=.2, align=align)
    return P.Flex(items[0], P.Flex(*items[1:], direction="column", gap=.1), gap=.3, align=align)


def alone(m):
    """An item outside any layout, its numbers' digits of one width as a layout sets them."""
    set_evenly(m)
    return m


def leaf_slots(box) -> np.ndarray:
    """The slot of each item that is no layout itself, where the scene has it."""
    slots = box.base_slots()
    return np.array([s[:4] for m, s in slots if not isinstance(m, (P.Flex, P.Grid))])


def sweep(v):
    return P.Sequential(*[v.animate(run_time=.5).set_value(x) for x in (100., TOP, 0., 88.)])


def rooms(items) -> np.ndarray:
    """Where each item may draw: the room of one that changes, and what is read of any other."""
    def room(m):
        g = item_group(m)
        read(m)  # its room is kept as it is read
        a = np.array([read(h) for h in held(g) if h is not g.line and not (isinstance(h, P.DecimalNumber) and changing(h))])
        return np.concatenate([a[:, :2].min(axis=0), a[:, 2:].max(axis=0)])

    return np.array([room(m) if changing(m) else read(m) for m in items])


def inside(film, slots) -> None:
    for k in range(len(film.frames)):
        for b in drawn(film, k)[:, :4]:
            # The line of a text is measured by its font's heights, which a "d" stands over a little.
            assert min(max((s[:2] - b[:2]).max(), (b[2:] - s[2:]).max()) for s in slots) < .05, (k, b)


@pytest.mark.parametrize("seed", range(32))
def test_everything_drawn_at_any_value_is_in_a_slot_and_where_it_is_read(seed, films) -> None:  # noqa: F811
    def made():
        r = random.Random(seed)
        v = P.ValueTracker(r.choice([0., 5., 42., 180.]))
        return r, v, stage(r, v)

    r, v, items = made()
    box = laid_out(r, items)
    inside(films(sweep(v), box), rooms(items))

    r, v, items = made()
    box = laid_out(r, items)
    for m in items:
        if r.random() < .3:
            m.shift((r.uniform(-.2, .2), r.uniform(-.2, .2), 0))
    turn, size = r.choice([0, 0, P.PI / 2]), r.choice([1, 1, .7])
    box.scale(size).rotate(turn).shift((.4, -.3, 0))
    _, w, free = made()
    for m, x in zip(free, items, strict=True):
        alone(m).scale(size).rotate(turn).move_to(centre(x))
    same_picture(films(sweep(v), box), films(sweep(w), *free))


@pytest.mark.parametrize("of", [lambda n: n, lambda n: P.VGroup(P.Text("mean"), n).arrange(P.RIGHT)], ids=["alone", "in a group"])
def test_the_room_is_that_of_the_widest_value(of) -> None:
    def slots(n):
        return leaf_slots(P.Flex(of(n), P.Text("next"), gap=.2))

    widest = slots(number(100, value_range=None))
    for start in (0., 7., 100.):  # 100 is the one value of three digits, and none has a sign
        room = slots(number(P.ValueTracker(start), value_range=(0, 100)))
        np.testing.assert_allclose(room[:, [1, 3]], widest[:, [1, 3]], atol=.02)
        more = np.ptp(room[:, [0, 2]], axis=1) - np.ptp(widest[:, [0, 2]], axis=1)
        assert 0 <= more[0] < .07 and abs(more[1]) < 1e-6  # each digit has the room of the widest


@pytest.mark.parametrize("grid", [False, True], ids=["flex", "grid"])
def test_its_digits_stand_on_the_baseline_of_the_row(grid, films) -> None:  # noqa: F811
    v = P.ValueTracker(11.)
    items = P.Text("H", font_size=60), number(v), readout(v).scale(.7), P.MathTex("1")
    row = P.Grid(*items, columns=4, column_gap=.2, align="baseline") if grid else P.Flex(*items, gap=.2, align="baseline")
    lines = [s.baseline for _, s in row.base_slots()]
    np.testing.assert_allclose(lines, lines[0], atol=1e-6)
    first = drawn(films(P.Wait(.1), row), 0)
    low = first[first[:, 0].argsort()][:, 1]
    np.testing.assert_allclose(low[[0, 1, 2, -1]], lines[0], atol=.012)


def test_a_cell_named_by_an_area(films) -> None:  # noqa: F811
    v = P.ValueTracker(5.)
    line, n, words = readout(v), number(v), P.Text("words")
    g = P.Grid(width=8., height=4., columns=(5., "1fr"), areas=["eq side", "foot side"])
    g.add(line, n, words).layout(line, area="side").layout(n, area="foot").layout(words, area="eq")
    slots = {id(m): s for m, s in g.base_slots()}
    assert slots[id(line)].x0 >= 1. > slots[id(n)].x0 and slots[id(n)].y1 <= slots[id(words)].y0 + 1e-6
    inside(films(sweep(v), g), rooms([line, n, words]))


def test_a_card_in_an_area_of_the_page_holds_changing_lines(films) -> None:  # noqa: F811
    """scene 31's card, `P.Flex(rolled, mean)`: its lines stand still at every value, inside the area."""
    v, area = P.ValueTracker(5.), P.Area(1., -2., 4.5, 2.)
    lines = readout(v), named(v), P.Text("words that are too long for one line of this area", font_size=30)
    card = area.place(P.Flex(*lines, direction="column", gap=.3), align=P.LEFT)
    where = rooms(lines)
    assert (where[:, :2] >= [1. - .01, -2.]).all() and (where[:, 2:] <= [4.5 + .01, 2.]).all()
    assert (where[:-1, 1] - where[1:, 3] > .2).all()
    inside(films(sweep(v), card), where)


# -- played -----------------------------------------------------------------------------------------------

def pair(make, r=None):
    """A layout of three items, the middle one changing, and the same objects free where it put them."""
    def items(v):
        return P.Text("first", font_size=36), make(v), P.Rectangle(width=1.5, height=.5)

    v, w = P.ValueTracker(5.), P.ValueTracker(5.)
    box = P.Flex(*items(v), direction="column", gap=.3).shift((-1.5, .3, 0))
    free = P.VGroup(*[alone(m).move_to(centre(x)) for m, x in zip(items(w), box, strict=True)])
    return (box, v), (free, w)


PLAYED = {
    "the item moved and sized": lambda s, w, v: (s.play(w[1].animate.shift((1, 1, 0)).scale(.5)), s.play(v.animate.set_value(TOP))),
    "the whole moved and sized": lambda s, w, v: (s.play(w.animate.shift((1, 0, 0)).scale(.7, about_point=P.ORIGIN), v.animate.set_value(TOP))),
    "shown and gone": lambda s, w, v: (s.play(P.FadeOut(w[1])), s.play(v.animate.set_value(70.)), s.play(P.FadeIn(w[1], shift=P.UP)),
                                       s.play(P.FadeOut(w))),
    "marked": lambda s, w, v: (s.play(P.Indicate(w[1])), s.play(P.Indicate(w[1]), v.animate.set_value(100.))),
    "a read after the value changed": lambda s, w, v: (
        s.play(v.animate.set_value(TOP)), s.play(P.FadeIn(P.Dot().next_to(w[1], P.RIGHT)), P.FadeIn(P.Dot().next_to(w[2], P.LEFT)))),
    "a read after another moved": lambda s, w, v: (
        s.play(w[2].animate.shift((2, 0, 0))), s.play(P.FadeIn(P.Dot().next_to(w[1], P.RIGHT)), P.FadeIn(P.Dot().next_to(w[2], P.LEFT)))),
    "a read of another after the whole moved": lambda s, w, v: (
        s.play(w.animate.shift((2, 1, 0))), s.play(P.FadeIn(P.Dot().next_to(w[0], P.RIGHT)), P.FadeIn(P.Dot().next_to(w[2], P.LEFT)))),
    "followed": lambda s, w, v: (
        (d := P.Dot()).always.next_to(w[1], P.LEFT), s.play(P.FadeIn(d)), s.play(w[1].animate.shift(P.UP)), s.play(v.animate.set_value(TOP))),
}


@pytest.mark.parametrize("act", PLAYED.values(), ids=list(PLAYED))
@changing_items
def test_it_plays_in_a_layout_as_it_does_outside(make, act, films) -> None:  # noqa: F811
    found = []
    for whole, v in pair(make):
        s = P.Scene(fps=8)
        s.add(whole)
        act(s, whole, v)
        found.append(films.of(s))
    same_picture(*found)


def said_of(m):
    """The upper right corner of `m` as the script reads it, or None where the read is refused."""
    try:
        return read(m)[2:]
    except (DiagnosticError, NotImplementedError):  # what a play left turned, or moved by a box that changes
        return None


@pytest.mark.parametrize("holder", [P.VGroup, lambda *m: P.Flex(*m, gap=.2), lambda *m: P.Grid(*m, columns=1, row_gap=.2)],
                         ids=["free", "flex", "grid"])
@pytest.mark.parametrize("seed", [*range(20), 50, 76])
def test_what_is_read_after_any_plays_is_what_is_drawn(seed, holder, pld_ir, tmp_path) -> None:  # noqa: F811
    """The corner read of each text, square and readout after each play, against a dot that follows it."""
    r, v = random.Random(seed), P.ValueTracker(5.)
    item = r.choice([readout, stacked, named])(v)
    whole = holder(P.Text("first", font_size=36), item, P.Square(.5))
    s = P.Scene(fps=8)
    s.add(whole)
    parts = [m for m in whole.get_family() if isinstance(m, (P.Text, P.Square, P.Readout))]
    for i, m in enumerate(parts):
        s.add(P.Dot(key=f"live{i}").move_to(m.live.get_corner(P.UR)))
    said = []
    for _ in range(5):
        t = r.choice([whole, item, *parts])
        to, k, x = (r.uniform(-1, 1), r.uniform(-1, 1), 0), r.uniform(.6, 1.5), r.choice([0., 42., 100., TOP])
        r.choice([lambda: s.play(v.animate(run_time=.5).set_value(x)), lambda: s.play(t.animate(run_time=.5).shift(to)),
                  lambda: s.play(t.animate(run_time=.5).scale(k), v.animate(run_time=.5).set_value(x)),
                  lambda: s.play(P.Rotate(t, P.PI / 2, run_time=.5)), lambda: s.play(P.Indicate(t, run_time=.5)),
                  lambda: s.play(t.animate(run_time=.5).scale(k, about_point=to))])()
        said.append([said_of(m) for m in parts])
        s.wait(.25)
    ev = _run(s, tmp_path, pld_ir)
    assert holder is P.VGroup or said[0][0] is not None
    for n, corners in enumerate(said):
        for i, at in enumerate(corners):
            if at is not None:
                there = [float.fromhex(x) for x in ev.node(f"live{i}", 6 * n + 5)["world"][12:14]]
                np.testing.assert_allclose(there, at, atol=2e-3, err_msg=f"{parts[i]!r} after play {n + 1}")


def test_a_pose_of_the_layout_carries_it(films) -> None:  # noqa: F811
    """The poses of a layout holding a readout are those of one holding a rectangle as large as its room."""
    def boxes(first):
        words, other = P.Text("words"), P.Square(.4)
        row = P.Flex(first, words, gap=.2)
        s = P.Scene(fps=8)
        s.add(row)
        s.play(row.animate.layout(gap=.6))
        s.play(row.animate.reorder(words, first))
        s.play(row.animate.add(other))
        s.play(row.animate.layout(first, in_flow=False))
        return films.of(s)

    v = P.ValueTracker(5.)
    line = readout(v)
    x0, y0, x1, y1 = read(line)
    one, two = boxes(line), boxes(P.Rectangle(width=x1 - x0, height=y1 - y0))
    assert len(one.frames) == len(two.frames)
    for k in range(len(one.frames)):
        p, q = drawn(one, k)[:, :4], drawn(two, k)[:, :4]
        same = np.abs(p[:, None] - q[None]).max(axis=-1) < 2e-3
        ((_, room),) = [(i, b) for i, b in enumerate(q) if not same[:, i].any()]  # all but the rectangle is where it was
        left = [b for b, there in zip(p, same.any(axis=1), strict=True) if not there]
        assert left and all((b[:2] > room[:2] - .02).all() and (b[2:] < room[2:] + .02).all() for b in left), k


@pytest.mark.parametrize("act", [
    lambda s, w: s.play(P.ReplacementTransform(w[1], P.Text("other").move_to(centre(w[1])))),
    lambda s, w: s.play(P.FadeTransform(w[1], P.Text("other").move_to(centre(w[1])))),
    lambda s, w: s.play(P.Circumscribe(w[1])), lambda s, w: s.play(P.GrowFromCenter(w[1])),
    lambda s, w: (s.play(w.animate.set_opacity(.3)), s.play(w[1].animate.set_color(P.RED))),
    lambda s, w: s.play(w[1].animate.next_to(w[2], P.RIGHT)), lambda s, w: s.play(P.VGroup(w[0], w[1]).animate.shift(P.RIGHT)),
    lambda s, w: s.play(P.LaggedStart(*[P.FadeIn(m) for m in w], lag_ratio=.5)),
    lambda s, w: s.play(P.FadeIn(P.SurroundingRectangle(w[1])))],
    ids=["replaced", "cross-faded", "circled", "grown", "painted", "put beside", "in another group", "in turn", "boxed"])
@changing_items
def test_the_vocabulary_plays_on_it_as_outside(make, act, films) -> None:  # noqa: F811
    found = []
    for whole, v in pair(make):
        s = P.Scene(fps=8)
        s.add(whole)
        act(s, whole)
        s.play(v.animate.set_value(TOP), run_time=.5)
        found.append(films.of(s))
    same_picture(*found)


def test_the_layout_moves_after_a_readout_in_it_was_transformed(films) -> None:  # noqa: F811
    def make():
        return P.Text("first"), P.Readout("a ", P.Integer(35, font_size=36))

    whole = P.Flex(*make(), direction="column")
    free = P.VGroup(*[m.move_to(centre(x)) for m, x in zip(make(), whole, strict=True)])
    found = []
    for w in (whole, free):
        s = P.Scene(fps=8)
        s.add(w)
        s.play(P.Transform(w[1], P.Text("other").move_to(centre(w[1]))))
        s.play(w.animate.shift((1, 0, 0)))
        found.append(films.of(s))
    same_picture(*found)


# -- the flow, and items that begin to change ---------------------------------------------------------------

@changing_items
def test_it_leaves_the_flow_and_joins_again(make, films) -> None:  # noqa: F811
    v, w = P.ValueTracker(5.), P.ValueTracker(5.)
    item, words, free = make(v).shift((1, 2, 0)), P.Text("words"), alone(make(w).shift((1, 2, 0)))
    row = P.Flex(item, words, gap=.2)
    laid, at, middle = leaf_slots(row), (read(item), read(words)), centre(P.Flex(P.Text("words"))[0])
    row.layout(item, in_flow=False)
    same_picture(films(sweep(v), row), films(sweep(w), free, P.Text("words").move_to(middle)))  # where it was put before
    row.layout(item, in_flow=True)
    np.testing.assert_allclose(leaf_slots(row), laid, atol=1e-6)
    np.testing.assert_allclose((read(item), read(words)), at, atol=1e-6)
    row.remove(item)
    assert len(row.base_slots()) == 1
    row.add(item)
    np.testing.assert_allclose(leaf_slots(row)[:, 2] - leaf_slots(row)[:, 0], (laid[:, 2] - laid[:, 0])[::-1], atol=1e-6)


@pytest.mark.parametrize("grouped", [False, True])
def test_a_number_a_play_changes_has_room_for_where_it_goes(grouped, films) -> None:  # noqa: F811
    n = number(7)
    item = P.VGroup(P.Text("n", font_size=36), n).arrange(P.RIGHT) if grouped else n
    row = P.Flex(item, P.Text("next"), gap=.2)
    s = P.Scene(fps=8)
    s.add(row)
    s.play(P.ChangeDecimalToValue(n, 170))
    film = films.of(s)
    last = drawn(film, -1)
    last = last[last[:, 0].argsort()]
    assert len(last) == len(drawn(film, 0)) + 2
    assert all(b[0] - a[2] > .02 for a, b in zip(last, last[1:])), last  # the next word is not under the digits


def test_a_changing_number_added_to_an_item_gives_it_a_room() -> None:
    v = P.ValueTracker(5.)
    g = P.VGroup(P.Text("a"), P.Text("b")).arrange(P.RIGHT)
    row = P.Flex(g, P.Square(.4), gap=.2)
    before = leaf_slots(row)
    n = number(v).next_to(g, P.RIGHT, buff=.3)
    g.add(n)
    after = leaf_slots(row)
    assert after[0][2] - after[0][0] > before[0][2] - before[0][0] + .5
    assert read(n)[0] - read(g[1])[2] == pytest.approx(.3, abs=.01)  # as near as a 5 is to the edge of its slot
    g.remove(n)
    np.testing.assert_allclose(leaf_slots(row), before, atol=1e-6)


# -- what is refused ----------------------------------------------------------------------------------------

@pytest.mark.parametrize("group", [False, True])
def test_a_number_that_says_no_range_is_told_to(group) -> None:
    n = number(P.ValueTracker(5.), value_range=None)
    row = P.Flex(P.VGroup(P.Text("n"), n).arrange(P.RIGHT) if group else n, P.Text("next"), key="row")
    for ask in (row.base_slots, lambda: handed(row)):
        with pytest.raises(NotImplementedError, match=r"Flex 'row' is laid out before any value.*value_range=\(low, high\)"):
            ask()


@changing_items
@pytest.mark.parametrize("member", [dict(grow=1), dict(shrink=1), dict(basis=2.), dict(width=3.), dict(height=1.)])
def test_its_room_is_not_stretched(make, member) -> None:
    item = make(P.ValueTracker(5.))
    with pytest.raises(ValueError, match=f"changes with a value.*takes no {next(iter(member))}"):
        P.Flex(item, P.Text("next")).layout(item, **member)


def test_a_number_that_grows_over_its_neighbour_in_a_group_is_refused() -> None:
    group = P.VGroup(number(P.ValueTracker(5.)), P.Text("km")).arrange(P.RIGHT)
    with pytest.raises(ValueError, match=r"VGroup of 2.*an item of Flex.*grows to.*over Text"):
        handed(P.Flex(group, P.Text("next")))


@pytest.mark.parametrize("make", [readout, number])
def test_one_whose_place_follows_something_is_refused_by_name(make) -> None:
    dot, item = P.Dot(), make(P.ValueTracker(5.))
    item.always.next_to(dot)
    with pytest.raises((DiagnosticError, ValueError), match=r"follows a value.*Leave it out of the layout"):
        handed(dot, P.Flex(item, P.Text("next")))
