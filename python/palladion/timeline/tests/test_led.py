"""What takes the place of a member of a group that follows something goes along with the rest of it (`timeline/led.py`): in the
built frames it moves as it does in a layer that follows the same."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.attach import AttachRefused
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.test_transform_owned_build import _run, _world
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline.seats import SeatRefused

R, UP, RIGHT = P.ReplacementTransform, P.UP, P.RIGHT


class Film:
    """Where the outlines of a built film lie."""

    def __init__(self, pld_ir, s):
        self.ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)

    def at(self, key: str, frame: int = -1) -> np.ndarray:
        return self.ev.points(key, frame % len(self.ev.frames))[:, :2]

    def went(self, key: str) -> tuple:
        """How far `key` has gone since the first frame."""
        return tuple(np.round((self.at(key) - self.at(key, 0)).mean(0), 3) + 0.)


def far(ev, key: str) -> tuple:
    return tuple(np.round((_world(ev, key, -1) - _world(ev, key, 0))[:2, 3], 3) + 0.)


def tri(key: str, x: float, y: float, size: float = 1.):
    return P.Polygon(*(np.array([x + size * u, y + size * v, 0.]) for u, v in ((0, 0), (1, 0), (0, .6))), key=key)


def shapes() -> tuple:
    return tri("a", -2, 0), tri("b", 1, 1, .7), tri("y", 2, -1, .6), tri("x", -1, -2, .5)


FOLLOWS = {"beside": lambda g, x, t: g.always.next_to(x, UP), "above": lambda g, x, t: g.shift((0, t.value, 0)),
           "turned": lambda g, x, t: g.rotate(t.value), "sized": lambda g, x, t: g.scale(1 + t.value),
           "turned and shifted": lambda g, x, t: g.rotate(t.value, about_point=P.ORIGIN).shift((0, t.value, 0))}
FILMS = {
    "one": lambda s, a, b, d, go: (s.play(R(a, b), run_time=.1), go(1)),
    "beside the move": lambda s, a, b, d, go: go(1, R(a, b)),
    "faded over": lambda s, a, b, d, go: (s.play(P.FadeTransform(a, b), run_time=.1), go(1)),
    "twice": lambda s, a, b, d, go: (s.play(R(a, b), run_time=.1), go(.5), s.play(R(b, d), run_time=.1), go(1)),
    "there and back": lambda s, a, b, d, go: (s.play(R(a, b), run_time=.1), go(.5), s.play(R(b, a), run_time=.1), go(1)),
    "at the end of a list": lambda s, a, b, d, go: go(1, R(a, b), lag=.5),
}


def told(C, follows: str, line: bool, how: str):
    s = P.Scene(fps=10)
    a, b, y, x = shapes()
    d, t = tri("d", 0, 2, .4), P.ValueTracker(.1)
    g = C(a, y)
    s.add(g, x)
    if not line:
        FOLLOWS[follows](g, x, t)
    s.wait(.1)
    if line:
        FOLLOWS[follows](g, x, t)
        s.wait(.1)

    def go(k, *others, lag=0.):
        its = [*others, x.animate(run_time=.2).shift((k, 2 * k, 0)), t.animate(run_time=.2).set_value(k)]
        s.play(P.LaggedStart(*its, lag_ratio=lag)) if lag else s.play(*its)

    FILMS[how](s, a, b, d, go)
    s.wait(.1)
    return s


@pytest.mark.parametrize("line", [False, True], ids=["from the start", "from a line"])
@pytest.mark.parametrize("follows", FOLLOWS)
def test_it_goes_as_in_a_layer(pld_ir, follows, line) -> None:
    for how in FILMS:
        if how == "faded over" and line:
            continue  # refused of a layer
        group, layer = (Film(pld_ir, told(C, follows, line, how)) for C in (P.VGroup, P.Layer))
        last = {"twice": "d", "there and back": "y"}.get(how, "b")
        for key in ("y", last):
            np.testing.assert_allclose(group.at(key), layer.at(key), atol=2e-3, err_msg=f"{how}: {key}")
        assert np.abs(group.at("y") - group.at("y", 0)).max() > .4


@needs_daemon
@pytest.mark.parametrize("line", [False, True])
@pytest.mark.parametrize("make", [
    lambda a, y, z: P.Flex(a, y), lambda a, y, z: P.Group(P.Flex(a, y), z), lambda a, y, z: P.VGroup(P.VGroup(a, y), z),
    lambda a, y, z: P.VGroup(a, y).copy()], ids=["layout", "layout in a group", "group in a group", "copy"])
def test_so_it_does_in_a_layout_a_nested_group_and_a_copy(measured, tmp_path, pld_ir, make, line) -> None:  # noqa: F811
    s = P.Scene(fps=10)
    a, b, y, x = shapes()
    g = make(a, y, tri("z", 3, 2, .3))
    a = next(m for m in g.get_family() if m.node is not None and isinstance(m, P.Polygon))
    s.add(g, x)
    if not line:
        g.always.next_to(x, UP)
    s.wait(.1)
    if line:
        g.always.next_to(x, UP)
    s.play(R(a, b), run_time=.1)
    s.play(x.animate.shift((0, 1, 0)), run_time=.1)
    s.play(g.animate.shift((.5, 0, 0)), run_time=.1)
    s.play(x.animate.shift((1, 0, 0)), run_time=.1)
    s.wait(.1)
    assert far(_run(s, tmp_path, pld_ir.exe), "b") == (1.5, 1.)


@pytest.mark.parametrize("case", ["itself", "the whole group", "detached", "still", "its own way"])
def test_where_it_does_not(pld_ir, case) -> None:
    s = P.Scene(fps=10)
    a, b, y, x = shapes()
    g = P.VGroup(a, y)
    s.add(g, x)
    (a if case == "itself" else g).always.next_to(x, UP)
    if case == "its own way":
        b.always.next_to(x, P.DOWN)
    s.wait(.1)
    if case == "still":
        s.play(x.animate.shift((0, 1, 0)), run_time=.1)
    s.play(R(g, P.VGroup(b, tri("d", 0, 2))) if case == "the whole group" else R(a, b), run_time=.1)
    if case == "detached":
        b.detach()
    if case != "still":
        s.play(x.animate.shift((0, 1, 0)), run_time=.1)
    s.wait(.1)
    f = Film(pld_ir, s)
    assert f.went("b") == ((0., 1.) if case == "its own way" else (0., 0.))
    assert any("Lead" in str(n) for n in f.ev.nodes) is (case == "detached")  # nothing for a film that needs none


def test_what_is_refused(pld_ir) -> None:
    def tell(first=lambda *_: None, then=lambda *_: None, C=P.VGroup, follow=lambda g, x, t: g.always.next_to(x, UP)):
        s = P.Scene(fps=10)
        a, b, y, x = shapes()
        t, z = P.ValueTracker(0.), tri("z", 3, 2)
        g = C(a, y)
        s.add(g, x, z)
        follow(g, x, t)
        first(a, b, x, z)
        s.play(R(a, b), run_time=.1)
        then(s, g, b)
        s.play(x.animate.shift(UP), t.animate.set_value(1.), run_time=.1)
        Film(pld_ir, s)

    with pytest.raises(AttachRefused, match="something else says where it stands too"):
        tell(lambda a, b, x, z: a.always.next_to(z, UP))
    with pytest.raises(AttachRefused, match="it follows something itself"):
        tell(lambda a, b, x, z: b.shift((0, x.live.get_y(), 0)))
    with pytest.raises(AttachRefused, match="by a value that changes later"):
        tell(then=lambda s, g, b: s.play(g.animate.shift(RIGHT), run_time=.1), follow=lambda g, x, t: g.rotate(t.value))
    with pytest.raises(SeatRefused, match="it would go by both"):
        tell(lambda a, b, x, z: b.always.next_to(z, UP), C=P.Layer)


def test_a_line_does_not_read_where_it_went() -> None:
    s = P.Scene(fps=10)
    a, b, y, x = shapes()
    hand, g = tri("hand", -3, -3), P.VGroup(a, y)
    s.add(g, x, hand)
    g.always.next_to(x, UP)
    s.wait(.1)
    x.attach_to(hand)
    s.play(R(a, b), run_time=.1)
    assert b.get_corner(P.DL)[:2] == pytest.approx((1., 1.))
    s.play(hand.animate.shift(UP), run_time=.1)  # which takes x along, and x the group
    with pytest.raises(DiagnosticError, match="moves what the group of .* follows, in whose place it is"):
        b.get_x()


@needs_daemon
def test_a_formula_in_a_label(measured, tmp_path, pld_ir) -> None:  # noqa: F811
    s = P.Scene(fps=10)
    dot, box = tri("dot", 0, 0, .3), tri("box", 1, 0)
    was, now = P.MathTex("a+b", key="was").next_to(box, UP), P.MathTex("c", "=", "a+b", key="now").move_to((3, 2, 0))
    label = P.VGroup(was, box)
    s.add(label, dot)
    label.always.next_to(dot, UP)
    s.wait(.1)
    s.play(R(was, now), run_time=.1)
    s.play(dot.animate.shift((1, 2, 0)), run_time=.1)
    s.wait(.1)
    assert far(_run(s, tmp_path, pld_ir.exe), "now") == (1., 2.)


# -- a layer that a line has follow something ----------------------------------------------------------
def test_what_comes_into_a_layer_comes_where_it_was_put(pld_ir) -> None:
    s = P.Scene(fps=10)
    a, b, y, x = shapes()
    layer = P.Layer(a, y)
    s.add(layer, x)
    s.wait(.1)
    layer.always.next_to(x, UP)  # by a value from here on, and not a move that a clip draws
    s.wait(.1)
    s.play(R(a, b), run_time=.1)
    s.wait(.1)
    np.testing.assert_allclose(Film(pld_ir, s).at("b").min(0), (1, 1), atol=1e-3)


def test_what_takes_the_place_of_a_part_and_of_what_came_is_in_the_layer(pld_ir) -> None:
    s = P.Scene(fps=10)
    a, b, y, x = shapes()
    d, layer = tri("d", 0, 2, .4), P.Layer(a, y)
    s.add(layer)
    s.play(R(a, b), run_time=.1)
    s.play(R(P.VGroup(b, y), d), run_time=.1)
    s.play(layer.animate.shift(UP), run_time=.1)
    s.wait(.1)
    assert Film(pld_ir, s).went("d") == (0., 1.)
