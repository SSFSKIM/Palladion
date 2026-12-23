"""The boxes of a layout that holds a changing item (`layout/rooms.py`): the layout's own, which is read, placed
and followed, is that of the same layout holding a rectangle as large as the item's room, in every scene, read in
Python and taken from the built package."""

from __future__ import annotations

import random
import time
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.fitting import _grown
from palladion.layout.rooms import set_evenly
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
        set_evenly(m)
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
    np.testing.assert_allclose(one, two, atol=tol)
    if said is not None:
        np.testing.assert_allclose(said, meant, atol=tol)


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


def random_scene(seed):
    def scene(s, change):
        r, v = random.Random(seed), P.ValueTracker(random.Random(seed).choice([0., 7., 42., TOP]))

        def far(d):
            return (r.uniform(-d, d), r.uniform(-d, d), 0)

        mine = [r.choice(list(CHANGING.values()))(v) for _ in range(r.choice([1, 1, 2]))]
        for m in mine:
            if r.random() < .6:
                m.shift(far(2))
            if r.random() < .4:
                m.scale(r.uniform(.6, 1.5))
        mine = [change(m) for m in mine]
        items = [P.Square(.8, key="a"), P.VGroup(P.Text("ab"), P.Circle(.2)).arrange(P.RIGHT), P.Rectangle(width=1.6, height=.3, key="b")]
        for m in mine:
            items.insert(r.randint(0, len(items)), m)
        look = dict(align=r.choice(["start", "center", "end"]))
        pad = r.choice([0, 0, .3])
        how = r.randrange(5)
        inner = None
        if how == 0:
            box = P.Flex(*items, gap=.2, padding=pad, **look)
        elif how == 1:
            box = P.Flex(*items, direction="column", gap=.2, padding=pad, width=r.choice([None, 5.]), **look)
        elif how == 2:
            box = P.Grid(*items, columns=2, column_gap=.3, row_gap=.2, padding=pad, **look)
        else:
            inner = P.Flex(*items[1:], direction="column", gap=.1, padding=pad)
            box = (P.Flex if how == 3 else lambda *m, **k: P.Grid(*m, columns=2, **k))(items[0], inner, **look)
        holder, m = inner or box, mine[0]
        if m not in holder.submobjects:
            holder = box
        for _ in range(r.choice([0, 1, 2])):
            r.choice([lambda: m.shift(far(.5)), lambda: box.scale(r.uniform(.6, 1.2)), lambda: holder.layout(padding=.4),
                      lambda: (holder.remove(m), holder.add(m)), lambda: m.scale(1.2, about_point=P.ORIGIN),
                      lambda: (holder.layout(m, in_flow=False), holder.layout(m, in_flow=True)), lambda: holder.invert()])()
        r.choice([lambda: box.to_edge(r.choice([P.UP, P.DOWN, P.LEFT])), lambda: P.Area(-3, -3, 4, 3).place(box, align=r.choice([P.LEFT, P.DR])),
                  lambda: box.shift(far(1)), lambda: None])()
        followed(s, box, r.choice([P.LEFT, P.DOWN, P.RIGHT]))
        s.add(P.Dot(key="live").move_to(holder.live.get_corner(P.UR)))
        said = [read(box)]
        for _ in range(3):
            t = r.choice([m, m, mine[-1], box])
            to, k = far(1.5), r.uniform(.6, 1.5)
            r.choice([lambda: s.play(t.animate.shift(to)), lambda: s.play(t.animate.scale(k, about_point=to), v.animate.set_value(3.)),
                      lambda: s.play(P.Rotate(t, P.PI / 2, about_point=to)), lambda: s.play(v.animate.set_value(TOP)),
                      lambda: (s.play(P.FadeOut(m)), s.play(P.FadeIn(m))), lambda: s.play(holder.animate.layout(padding=.6)),
                      lambda: s.play(holder.animate.layout(m, in_flow=False)), lambda: s.play(box.animate.scale(k)),
                      lambda: s.play(box.animate.to_edge(P.LEFT))])()
            s.wait(.25)
            try:
                said.append(read(box))
            except (DiagnosticError, NotImplementedError):
                said.append(np.full(4, 99.))
        return said

    return scene


@pytest.mark.parametrize("seed", range(24))
def test_a_layout_with_a_changing_item_is_one_with_a_rectangle_for_its_room(seed, pld_ir, tmp_path) -> None:  # noqa: F811
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        same_boxes(random_scene(seed), pld_ir, tmp_path, ("a", "b", "at", "live"), tol=2e-3)


def test_reading_every_item_costs_about_as_much_as_there_are() -> None:
    def seconds(n) -> float:
        v = P.ValueTracker(5.)
        box = P.Flex(*[P.VGroup(P.Text(f"row {k}"), number(v)).arrange(P.RIGHT) for k in range(n)], direction="column")
        box.get_center()
        start = time.perf_counter()
        for m in box:
            P.Arrow(P.ORIGIN, m.get_left())
        return time.perf_counter() - start

    seconds(2)
    few, many = seconds(5), seconds(20)
    assert many < 8 * few + .5, (few, many)


def test_a_base_edit_after_a_play_is_refused_by_name() -> None:
    v = P.ValueTracker(5.)
    n = number(v)
    row = P.Flex(P.Square(1.), n, gap=1.)
    s = P.Scene()
    s.add(row)
    s.play(v.animate.set_value(9.))
    with pytest.raises(DiagnosticError) as e:
        row.remove(n)
    assert e.value.code == "BASE_EDIT_AFTER_TIMELINE"
