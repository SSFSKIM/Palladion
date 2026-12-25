"""A layout is laid out once: what its items are drawn anew as, by lines and plays, stands where it is seen and goes
where the layout goes, and a read says where the film has it."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import LEFT, RIGHT, UP, Transform
from palladion.animation.tests.golden import look
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def sq(side, color="#00ff00"):
    return P.Square(side, color=color, fill_opacity=1, stroke_width=0)


ITEMS = {"a square": lambda: sq(.9), "a text": lambda: P.Text("abc"), "an arrow": lambda: P.Arrow(LEFT, RIGHT),
         "a group": lambda: P.VGroup(sq(.9), sq(.3).shift(RIGHT)), "a number": lambda: P.DecimalNumber(1.5)}
NEW = {"a square": lambda: sq(2., "#0000ff"), "a text": lambda: P.Text("a longer text"),
       "a group": lambda: P.VGroup(sq(2.), sq(.5).shift(2 * RIGHT)), "an arrow": lambda: P.Arrow(2 * LEFT, 2 * RIGHT)}


def box(h) -> list | None:
    """Its middle and its size as this line of the script reads them; None where that says it is not known."""
    try:
        return [float(x) for x in (*h.get_center()[:2], h.width, h.height)]
    except DiagnosticError:
        return None


def drawn_at(ev, where, f=-1) -> bool:
    """Whether what the film draws at a frame inside a box fills it."""
    mid, half = np.array(where[:2]), np.array(where[2:]) / 2
    inside = [np.asarray(q[:4], float) for q, *_ in look(ev, f % len(ev.frames))]
    inside = [q for q in inside if (q[:2] > mid - half - .05).all() and (q[2:] < mid + half + .05).all()]
    return bool(inside) and np.abs(np.min(inside, 0)[:2] - mid + half).max() < .05 and np.abs(
        np.max(inside, 0)[2:] - mid - half).max() < .05


@pytest.mark.parametrize("new", NEW)
@pytest.mark.parametrize("item", ITEMS)
def test_an_item_drawn_anew_goes_where_the_layout_goes(item, new, pld_ir, tmp_path):
    if (item, new) == ("an arrow", "a text"):
        pytest.skip("a filled letter is no morph of a line")
    a, b = sq(.7, "#ff0000"), ITEMS[item]()
    s = P.Scene(fps=10)
    s.add(row := P.Flex(a, b))
    s.wait(.1)
    at = a.get_center()[0]
    b.become(NEW[new]())
    row.shift(UP + RIGHT)
    said = box(a), box(b)
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir.exe)
    assert all(drawn_at(ev, x) for x in said if x is not None)
    if item != "a group":
        assert None not in said and said[0][0] == pytest.approx(at + 1)


@pytest.mark.parametrize("make", [lambda *m: P.Grid(*m, columns=2), lambda *m: P.Flex(*m, direction="column")])
@pytest.mark.parametrize("first", [False, True])
def test_a_layout_moved_before_or_after_an_item_is_drawn_anew(make, first, pld_ir, tmp_path):
    a, b = sq(.7, "#ff0000"), sq(.9)
    s = P.Scene(fps=10)
    s.add(g := make(a, b))
    s.wait(.1)
    if first:
        g.shift(RIGHT)
    s.play(Transform(b, sq(2., "#0000ff")), run_time=.2)
    s.play(g.animate.shift(UP), run_time=.2)
    said = box(a), box(b)
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir.exe)
    assert drawn_at(ev, said[0]) and drawn_at(ev, said[1])


@pytest.mark.parametrize("seed", range(24))
def test_random_changes_of_a_layout_and_its_items(seed, pld_ir, tmp_path):
    r, s = random.Random(seed), P.Scene(fps=10)
    items = [r.choice([sq, sq, lambda x: P.VGroup(sq(x), sq(.3).shift(.7 * RIGHT))])(.5 + .1 * i) for i in range(r.randint(2, 4))]
    how = {"gap": .2, "align": r.choice(["start", "center", "end"])}
    form = r.choice(["row", "column", "grid", "one in another"])
    g = P.Grid(*items, columns=2, align=how["align"]) if form == "grid" else P.Flex(
        P.Flex(*items[:-1], **how), items[-1], direction="column") if form == "one in another" else P.Flex(
        *items, direction=form, **how)
    s.add(g)
    s.wait(.1)
    said, frame, parts = [], 1, [m for x in items for m in x.submobjects]
    for _ in range(r.randint(3, 9)):
        h = r.choice([g, g, *items, *parts])
        what = r.choice(["shift", "scale", "stretch", "become", "Transform", "play"])
        v = np.array([r.randint(-6, 6) / 10, r.randint(-4, 4) / 10, 0])
        if what in ("become", "Transform") and h is not g:
            new = P.Circle(r.randint(5, 12) / 10, fill_opacity=1, stroke_width=0).shift(v)
            parts = [m for m in parts if all(m is not x for x in h.submobjects)]
            if what == "become":
                h.become(new)
            else:
                s.play(Transform(h, new), run_time=.2)
                frame += 2
        elif what == "play":
            s.play(h.animate(run_time=.2).shift(v))
            frame += 2
        elif what in ("scale", "stretch"):
            h.scale(r.choice([.8, 1.25])) if what == "scale" or h is not g else h.stretch(1.25, 0)
        else:
            h.shift(v)
        said += [(frame, x) for x in map(box, items) if x is not None]
        s.wait(.1)
        frame += 1
    ev = _run(s, tmp_path, pld_ir.exe)
    for f, x in said:
        assert drawn_at(ev, x, f), (f, x)


@pytest.mark.parametrize("by", ["a line", "a play"])
def test_an_items_turn_in_a_layout_stretched_before_is_read_as_it_is_drawn(by, pld_ir, tmp_path):
    a, arrow = P.Rectangle(width=.6, height=.3, fill_opacity=1, stroke_width=0), P.Arrow(LEFT, RIGHT)
    s = P.Scene(fps=10)
    s.add(row := P.Flex(a, arrow))
    s.wait(.1)
    arrow.scale(.7)
    row.stretch(.5, 0)
    a.shift(.2 * UP)
    said = box(a)
    s.wait(.1)
    a.rotate(P.PI / 2) if by == "a line" else s.play(a.animate.rotate(P.PI / 2), run_time=.2)
    turned = box(a)
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir.exe)
    assert drawn_at(ev, said, 2) and (turned is None or drawn_at(ev, turned, len(ev.frames) - 1))
