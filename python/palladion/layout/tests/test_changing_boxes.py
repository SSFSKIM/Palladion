"""The boxes of a layout that holds a changing item (`layout/rooms.py`): the layout's own, which is read, placed
and followed, is that of the same layout holding a rectangle as large as the item's room, in every scene, read in
Python and taken from the built package."""

from __future__ import annotations

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import rooms
from palladion.layout.fitting import _grown
from palladion.layout.tests.test_number_items import measured, read  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
TOP = 1000.


def number(v, **more):
    return P.DecimalNumber(v.value, **{"value_range": (0, TOP), "num_decimal_places": 0, "font_size": 36, **more})


def readout(v):
    return P.Readout("n ", number(v))


def named(v):
    return P.VGroup(P.Text("Speed", font_size=30), number(v)).arrange(P.RIGHT)


def nested(v):
    return P.VGroup(readout(v), P.VGroup(P.Square(.3), number(v, num_decimal_places=1))).arrange(P.DOWN, buff=.1)


CHANGING = {"number": number, "readout": readout, "group": named, "group in a group": nested}


def still(m):
    """The same object with a rectangle where each number and each readout in it has its room."""
    if isinstance(m, (P.Readout, P.DecimalNumber)):
        rooms.set_evenly(m)
        x0, y0, x1, y1 = read(m) if isinstance(m, P.Readout) else _grown(m)
        return P.Rectangle(width=x1 - x0, height=y1 - y0).move_to(((x0 + x1) / 2, (y0 + y1) / 2, 0))
    return P.VGroup(*map(still, m)) if type(m) is P.VGroup else m


def both(scene, pld_ir, tmp_path, keys):  # noqa: F811
    """`scene(change)`, built with the changing items and with what stands still for them: where each of `keys`
    is drawn in the two, at each frame, and what the two said."""
    found = []
    for k, change in enumerate((lambda m: m, still)):
        s = P.Scene(fps=4)
        (tmp_path / str(k)).mkdir()
        said = scene(s, change)
        ev = _run(s, tmp_path / str(k), pld_ir)
        found.append((np.array([[(p := ev.points(key, f)).min(axis=0), p.max(axis=0)] for key in keys
                                for f in range(len(ev.frames))]), said))
    return found


def same_boxes(scene, pld_ir, tmp_path, keys=("a", "at"), tol=1e-3) -> None:  # noqa: F811
    (one, said), (two, meant) = both(scene, pld_ir, tmp_path, keys)
    np.testing.assert_allclose(one, two, atol=tol, err_msg=str(getattr(scene, "done", "")))
    if said is not None:
        known = [(a, b) for a, b in zip(said, meant, strict=True) if a is not None and b is not None]
        assert said[0] is not None
        np.testing.assert_allclose(*zip(*known), atol=tol)


def followed(s, box, side=P.LEFT) -> None:
    s.add(box)
    d = P.Dot(key="at")
    d.always.next_to(box, side)
    s.add(d)


@pytest.mark.parametrize("make", CHANGING.values(), ids=list(CHANGING))
@pytest.mark.parametrize("before", [lambda m: m, lambda m: m.to_edge(P.UP), lambda m: m.shift((-2, 0, 0)), lambda m: m.scale(.6)],
                         ids=["as made", "at an edge", "shifted", "sized"])
def test_where_an_item_stood_before_says_nothing_of_the_box(make, before, pld_ir, tmp_path) -> None:  # noqa: F811
    def scene(s, change):
        v = P.ValueTracker(5.)
        box = P.Flex(P.Square(1., key="a"), change(before(make(v))), direction="column").to_edge(P.DOWN)
        followed(s, box)
        s.play(v.animate.set_value(TOP), run_time=.5)
        s.play(box.animate.scale(.5), run_time=.5)
        return read(box)

    same_boxes(scene, pld_ir, tmp_path)


@pytest.mark.parametrize("make", [number, readout, named], ids=["number", "readout", "group"])
@pytest.mark.parametrize("align", [P.RIGHT, P.DL], ids=["right", "corner"])
def test_a_card_with_padding_and_a_size_is_read_whole(make, align, pld_ir, tmp_path) -> None:  # noqa: F811
    def scene(s, change):
        v = P.ValueTracker(5.)
        box = P.Flex(P.Square(.5, key="a"), change(make(v).shift((-2, 0, 0))), direction="column", padding=.5, width=4.)
        P.Area(1, -2, 6, 2).place(box, align=align)
        s.add(box, P.SurroundingRectangle(box, buff=0, key="at"))
        s.wait(.25)
        return [*read(box), box.width, box.height]

    same_boxes(scene, pld_ir, tmp_path)


MOVES = {
    "moved": lambda s, m, v: s.play(m.animate.shift((-2.5, .4, 0))),
    "sized": lambda s, m, v: s.play(m.animate.scale(1.7, about_point=(1, 1, 0)), v.animate.set_value(40.)),
    "turned": lambda s, m, v: s.play(P.Rotate(m, P.PI / 2, about_point=(0, 1, 0))),
    "moved twice": lambda s, m, v: (s.play(m.animate.shift((0, 2, 0))), s.play(m.animate.shift((-3, 0, 0)))),
    "gone and back": lambda s, m, v: (s.play(P.FadeOut(m, shift=P.UP)), s.play(P.FadeIn(m, shift=P.UP))),
}


@pytest.mark.parametrize("make", CHANGING.values(), ids=list(CHANGING))
@pytest.mark.parametrize("act", MOVES.values(), ids=list(MOVES))
def test_a_play_that_moves_the_item_moves_its_room(act, make, pld_ir, tmp_path) -> None:  # noqa: F811
    def scene(s, change):
        v = P.ValueTracker(5.)
        row = P.Flex(P.Square(1.5, key="a"), change(make(v)), gap=1.)
        followed(s, row, P.RIGHT)
        act(s, row[1], v)
        s.play(row.animate.to_edge(P.RIGHT, buff=0))
        s.play(v.animate.set_value(TOP), run_time=.5)

    same_boxes(scene, pld_ir, tmp_path)


def said_of(m):
    """The box of `m` as the script reads it, or None where the read is refused."""
    try:
        return read(m)
    except (DiagnosticError, NotImplementedError):  # a play moved a number, whose digits the script does not know
        return None


def random_scene(seed):
    """A layout with one or two changing items, edited, placed, followed and played; the same for the same `seed`."""
    def scene(s, change):
        r = random.Random(seed)
        v = P.ValueTracker(r.choice([0., 7., 42., TOP]))

        def far(d):
            return (r.uniform(-d, d), r.uniform(-d, d), 0)

        made = [r.choice(list(CHANGING.values()))(v) for _ in range(r.choice([1, 1, 2]))]
        for m in made:
            if r.random() < .6:
                m.shift(far(2))
            if r.random() < .4:
                m.scale(r.uniform(.6, 1.5))
        mine = [change(m) for m in made]
        items = [P.Square(.8, key="a"), P.VGroup(P.Text("ab"), P.Circle(.2)).arrange(P.RIGHT),
                 P.Rectangle(width=1.6, height=.3, key="b")]
        for m in mine:
            items.insert(r.randint(0, len(items)), m)
        look, pad = dict(align=r.choice(["start", "center", "end"])), r.choice([0, 0, .3])
        how = r.choice(["row", "column", "grid", "in a row", "in a grid"])
        if how.startswith("in"):
            holder = P.Flex(*items[1:], direction="column", gap=.1, padding=pad)
            box = P.Flex(items[0], holder, **look) if how == "in a row" else P.Grid(items[0], holder, columns=2, **look)
        elif how == "grid":
            box = P.Grid(*items, columns=2, column_gap=.3, row_gap=.2, padding=pad, **look)
        else:
            box = P.Flex(*items, direction=how, gap=.2, padding=pad, width=None if how == "row" else r.choice([None, 5.]), **look)
        m = mine[0]
        holder = holder if how.startswith("in") and any(m is x for x in holder) else box
        scene.done = done = [how, *(type(x).__name__ for x in made), look["align"]]

        def act(acts):
            done.append(r.choice(list(acts)))
            acts[done[-1]]()

        for edits in ({"leave and join": lambda: (holder.remove(m), holder.add(m)), "invert": lambda: holder.invert(),
                       "out of the flow and in": lambda: (holder.layout(m, in_flow=False), holder.layout(m, in_flow=True))},
                      {"pad": lambda: holder.layout(padding=.4), "scale all": lambda: box.scale(r.uniform(.6, 1.2))},
                      {"to an edge": lambda: box.to_edge(r.choice([P.UP, P.DOWN, P.LEFT])), "shift all": lambda: box.shift(far(1)),
                       "in an area": lambda: P.Area(-7, -4, 7, 4).place(box, align=r.choice([P.LEFT, P.DR]))}):
            if r.random() < .6:
                act(edits)
        if "in an area" not in done and r.random() < .4:  # an area looks at how far a number put off its slot reaches
            act({"shift the item": lambda: m.shift(far(.5))})
        followed(s, box, r.choice([P.LEFT, P.DOWN, P.RIGHT]))
        s.add(P.Dot(key="live").move_to(holder.live.get_corner(P.UR)))
        said = [read(box)]
        for _ in range(3):
            t, to, k = r.choice([m, m, mine[-1], box]), far(1.5), r.uniform(.6, 1.5)
            act({"shift": lambda: s.play(t.animate.shift(to)),
                 "scale": lambda: s.play(t.animate.scale(k, about_point=to), v.animate.set_value(3.)),
                 "turn": lambda: s.play(P.Rotate(t, P.PI / 2, about_point=to)),
                 "value": lambda: s.play(v.animate.set_value(TOP)),
                 "fade": lambda: (s.play(P.FadeOut(m)), s.play(P.FadeIn(m))),
                 "pad in a play": lambda: s.play(holder.animate.layout(padding=.6)),
                 "leave the flow": lambda: s.play(holder.animate.layout(m, in_flow=False)),
                 "scale the whole": lambda: s.play(box.animate.scale(k)),
                 "to the left edge": lambda: s.play(box.animate.to_edge(P.LEFT)),
                 # a number is indicated about its digits, which the rectangle does not have
                 "indicate": lambda: s.play(P.Indicate(m if isinstance(made[0], P.Readout) else box))})
            s.wait(.25)
            said.append(said_of(box))
        return said

    return scene


@pytest.mark.parametrize("seed", range(24))
def test_a_layout_with_a_changing_item_is_one_with_a_rectangle_for_its_room(seed, pld_ir, tmp_path) -> None:  # noqa: F811
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        same_boxes(random_scene(seed), pld_ir, tmp_path, ("a", "b", "at", "live"), tol=2e-3)


def test_a_room_is_measured_once_however_many_items_are_read(monkeypatch) -> None:
    """Reading each row of a live table measures no row again; an edit of one row measures that row alone."""
    measured_rooms = []
    room_of = rooms.room_of
    monkeypatch.setattr(rooms, "room_of", lambda owner, container: measured_rooms.append(owner) or room_of(owner, container))
    v = P.ValueTracker(5.)
    table = P.Flex(*[P.VGroup(P.Text(f"row {k}"), number(v)).arrange(P.RIGHT) for k in range(6)], direction="column")
    table.get_center()
    assert len({id(g) for g in measured_rooms}) == 6
    for edited, edit in ((0, lambda: None), (1, lambda: table[2][1].scale(2)), (6, lambda: v.set_value(2 * TOP))):
        edit()
        table.get_center()
        measured_rooms.clear()
        for m in table:
            P.Arrow(P.ORIGIN, m.get_left())
        assert not measured_rooms
        edit()
        table.get_center()
        assert len({id(g) for g in measured_rooms}) == edited


EDITS = {
    "the value": lambda m, n, v: v.set_value(20000.),
    "what the value reads": lambda m, n, v: v.rate.set_value(500.),
    "the range": lambda m, n, v: setattr(n, "value_range", (0, 1e5)),
    "the size": lambda m, n, v: n.scale(2),
    "a part moved": lambda m, n, v: m[0].shift(P.LEFT),
    "a part painted and moved in a group": lambda m, n, v: m[1][0].set_color(P.RED).shift(P.UP),
    "a shape stretched": lambda m, n, v: m[1][0].stretch(4, 0),
    "a letter": lambda m, n, v: m[0][0].shift(2 * P.LEFT),
    "a part more": lambda m, n, v: m.add(P.Square(.4).next_to(m, P.UP)),
    "a part less": lambda m, n, v: m.remove(m[0]),
    "a number more": lambda m, n, v: m[1].add(number(v).next_to(m, P.DOWN)),
    "a constant number that begins to change": lambda m, n, v: m[2].set_value(v.value),
    "the edge it keeps": lambda m, n, v: setattr(n, "edge_to_fix", P.RIGHT),
}


@pytest.mark.parametrize("edit", EDITS.values(), ids=list(EDITS))
def test_an_edit_after_a_read_changes_the_room_as_if_nothing_had_been_read(edit) -> None:
    """A room is worked out again where, and only where, something it rests on was edited."""
    def box(first):
        v = P.ValueTracker(5.)
        v.rate = P.ValueTracker(1.)
        n = P.DecimalNumber(v.value * v.rate.value, value_range=(0, TOP), num_decimal_places=0, font_size=36)
        m = P.VGroup(P.Text("Speed"), P.VGroup(P.Square(.3), n).arrange(P.RIGHT), P.DecimalNumber(3., value_range=(0, TOP))).arrange(P.RIGHT)
        row = P.Flex(P.Square(1.), P.Flex(m, P.Text("next")), direction="column")
        if first:
            read(row), read(m), read(n)
        edit(m, n, v)
        parts = [x for x in m.get_family() if isinstance(x, (P.Text, P.Square, P.DecimalNumber))]
        return [read(row), *map(read, parts), *(s[:4] for _, s in row[1].base_slots())]

    np.testing.assert_allclose(box(True), box(False), atol=1e-6)


def test_an_item_removed_at_a_line_after_a_play_is_the_pose_a_play_makes(pld_ir, tmp_path) -> None:
    films = []
    for late in (lambda s, row, n: row.remove(n), lambda s, row, n: s.play(row.animate(run_time=0).remove(n))):
        v = P.ValueTracker(5.)
        n = number(v)
        row = P.Flex(P.Square(1.), n, gap=1.)
        s = P.Scene(fps=10)
        s.add(row)
        s.play(v.animate(run_time=.2).set_value(9.))
        late(s, row, n)
        s.wait(.2)
        films.append(s.to_wire())
    assert films[0] == films[1]
