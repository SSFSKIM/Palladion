"""Plays of a figure whose parts are turned, stretched and leaned, in any order (`mobject/form.py`, `timeline/stands.py`).

Each figure has parts in layers inside layers and in groups. Where every corner is at every frame is worked out apart from
the SDK, with matrices, and a read after each play is held against that. A stretch takes every point straight to where it
goes; a turn stays a turn, and in one chain with stretches each goes by the same share."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.core.nodes import Group as CoreGroup
from palladion.glyphs.structure import TypesetToolProvider
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads, using_measure_provider
from palladion.mobject.owner import Owner
from palladion.timeline.animation import Animation, Change

FPS = 10
CORNERS = np.array([[0, 0], [2, 0], [.5, 1.2]])
ONE = np.eye(2)


class Figure(Owner):
    """Objects that one transform carries, as one figure."""

    def __init__(self, *members):
        super().__init__(CoreGroup(), *members)


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _smooth(p):
    s = 1 / (1 + np.exp(5.))
    return min(max((1 / (1 + np.exp(-10 * (p - .5))) - s) / (1 - 2 * s), 0), 1)


def _map(linear=ONE, place=(0, 0)):
    out = np.eye(3)
    out[:2, :2], out[:2, 2] = linear, place
    return out


def _about(linear, c):
    return _map(linear, c - linear @ c)


def _turn(a):
    return np.array([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]])


def _to(m, points):
    return points @ m[:2, :2].T + m[:2, 2]


def _middle(points):
    return (points.min(0) + points.max(0)) / 2


# -- the way of a chain -------------------------------------------------------------------------------------------
def _way(edits):
    """`[(kind, linear map or angle, about)]`, in the order written, as `share -> map`."""
    whole, turned, steps, first = np.eye(3), 0., [], None
    for kind, value, c in edits:
        if kind == "shift":
            whole = _map(place=value) @ whole
            continue
        first = c - whole[:2, 2] if first is None else first
        linear = _turn(value) if kind == "turn" else value
        turned += value if kind == "turn" else 0
        if kind != "turn" and steps and steps[-1][0] != "turn":
            steps[-1] = kind, linear @ steps[-1][1]
        else:
            steps.append((kind, value))
        whole = _about(linear, c) @ whole
    A, b = whole[:2, :2], whole[:2, 2]
    if all(kind != "turn" for kind, _ in steps):
        return lambda r: _map(ONE + r * (A - ONE), r * b)  # straight
    size = np.sqrt(abs(np.linalg.det(A)))
    size = next((k for k in (size, -size) if np.allclose(A, k * _turn(turned))), None)
    if size is not None:  # a turn and an even size about one point
        c = np.linalg.solve(ONE - A, b) if abs(np.linalg.det(ONE - A)) > 1e-9 else first
        return lambda r: _map(place=r * (A @ c + b - c)) @ _about((1 + r * (size - 1)) * _turn(r * turned), c)

    def way(r):
        linear = ONE
        for kind, v in steps:
            linear = (_turn(r * v) if kind == "turn" else ONE + r * (v - ONE)) @ linear
        return _map(linear, first + r * (A @ first + b - first) - linear @ first)

    return way


def _along(m, arc):
    """The way of `m` with each point on its arc: aside of the straight way by a turn about the middle of the arc's circle."""
    aside = (ONE + _turn(np.pi / 2) / np.tan(arc / 2)) / 2

    def way(r):
        gone = (ONE - _turn(r * arc)) @ aside
        return _map(ONE + gone @ (m[:2, :2] - ONE), gone @ m[:2, 2])

    return way


def _chain(rng, h, points):
    """A random chain of edits of `h`, which stands at `points`, and its way."""
    arc = rng.choice([None, None, None, 1.4, -2.2])
    out, edits, at = h.animate(run_time=1, **({} if arc is None else {"path_arc": arc})), [], np.eye(3)
    for _ in range(rng.choice([1, 1, 2, 3])):
        kind = rng.choice(["turn", "scale", "stretch", "flip", "matrix", "shift"])
        given = None if rng.random() < .5 else np.array([rng.uniform(-1, 1), rng.uniform(-1, 1)])
        about = {} if given is None else {"about_point": np.array([*given, 0.])}
        c = _middle(_to(at, points)) if given is None else given
        if kind == "shift":
            value = np.array([rng.uniform(-1, 1), rng.uniform(-1, 1)])
            out = out.shift([*value, 0])
        elif kind == "turn":
            value = rng.uniform(-3, 3)
            out = out.rotate(value, **about)
        elif kind == "scale":
            value = rng.uniform(.5, 1.6) * ONE
            out = out.scale(value[0, 0], **about)
        elif kind == "stretch":
            value, axis = np.eye(2), rng.choice([0, 1])
            value[axis, axis] = rng.uniform(.4, 1.8)
            out = out.stretch(value[axis, axis], axis, **about)
        elif kind == "flip":
            value, out = np.diag([-1., 1.]), out.flip(**about)
        else:
            value = ONE + [[rng.uniform(-.6, .6) for _ in range(2)] for _ in range(2)]
            c, out = np.zeros(2) if given is None else given, out.apply_matrix(value, **about)
        edits.append((kind, value, c))
        at = _way(edits)(1.)
    return out, _way(edits) if arc is None else _along(at, arc)


def _figure(rng):
    parts, stands = {}, {}
    for k in "abcde":
        v = np.array([rng.uniform(-3, 3), rng.uniform(-2, 2)])
        parts[k] = P.Polygon(*[[*c, 0] for c in CORNERS], key=k, color=P.RED, fill_opacity=1).shift([*v, 0])
        stands[k] = _map(place=v)
    arm = Figure(parts["a"], parts["b"])
    body, pair = Figure(arm, parts["c"]), P.VGroup(parts["d"], parts["e"])
    named = {**{k: (h, k) for k, h in parts.items()}, "arm": (arm, "ab"), "body": (body, "abc"), "pair": (pair, "de"),
             "all": (P.Group(body, pair), "abcde")}
    return named, stands


@pytest.mark.parametrize("seed", range(40))
def test_every_frame_of_plays_that_turn_stretch_and_lean_parts_and_wholes(pld_ir, tmp_path, seed):
    rng, s = random.Random(seed), P.Scene(fps=FPS)
    named, stands = _figure(rng)
    s.add(named["all"][0])
    plays = []
    for _ in range(3):
        # a part and what holds it at once, the part in the coordinates it is drawn in
        picked = rng.choice([[rng.choice([*named])], ["a", "arm"], ["a", "body"], ["arm", "body"], ["pair", "body"]])
        ways, items = [], []
        for name in picked:
            h, of = named[name]
            item, way = _chain(rng, h, np.concatenate([_to(stands[k], CORNERS) for k in of]))
            items.append(item)
            ways.append((of, way))
        s.play(*items)

        def there(r, before=stands, ways=ways):
            out = dict(before)
            for of, way in ways:
                out.update({k: way(r) @ out[k] for k in of})
            return out

        plays.append(there)
        stands = there(1.)
        for h, of in named.values():
            corner = np.concatenate([_to(stands[k], CORNERS) for k in of]).max(0)
            np.testing.assert_allclose(np.asarray(h.get_corner(P.UR), dtype=float)[:2], corner, atol=1e-6)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    for i, there in enumerate(plays):
        for frame in range(0, FPS, 3):
            now = there(_smooth(frame / FPS))
            for k in "abcde":
                have = ev.points(k, i * FPS + frame)[::4][:3, :2]
                np.testing.assert_allclose(have, _to(now[k], CORNERS), atol=1e-6, err_msg=f"play {i} frame {frame} {k}")


def test_plays_in_turn_are_each_written_by_themselves(monkeypatch):
    """What is written at length at the end belongs to its play: no move is taken to overlap another for it."""
    from palladion.timeline import moves

    monkeypatch.setattr(moves.Together, "__init__", lambda *_: pytest.fail("two plays in turn were made one"))
    s, a = P.Scene(fps=FPS), P.Square()
    s.add(P.Layer(a))
    for k in range(4):
        s.play(a.animate.rotate(.3))
        s.play(a.animate.stretch(1.2, 0))
    assert s.to_wire()


# -- cases by hand ------------------------------------------------------------------------------------------------
def _ends(pld_ir, tmp_path, s, *keys):
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    return [ev.points(k, len(ev.frames) - 1)[::4][:, :2] for k in keys]


def test_a_figure_squashed_and_back_has_its_arm_as_it_was_though_that_turned_on(pld_ir, tmp_path):
    s, body, arm = P.Scene(fps=FPS), P.Rectangle(width=2, height=3, key="body"), P.Rectangle(width=.5, height=2, key="arm")
    figure = P.VGroup(body, arm.shift(P.RIGHT * 1.5))
    s.add(figure)
    s.play(P.Rotate(arm, .6))
    s.play(figure.animate.stretch(.7, 1))
    s.play(P.Rotate(arm, .6))
    s.play(figure.animate.stretch(1 / .7, 1))
    corner = np.asarray(arm.get_corner(P.UR), dtype=float)[:2]
    got, = _ends(pld_ir, tmp_path, s, "arm")
    sides = np.linalg.norm(np.diff(got[:4], axis=0), axis=1)
    np.testing.assert_allclose(sides[0], sides[2], atol=1e-6)  # its opposite sides are alike
    np.testing.assert_allclose(corner, got.max(0), atol=1e-6)


def test_a_letter_of_a_text_leans():
    with using_measure_provider(TypesetToolProvider()):
        s, text = P.Scene(fps=FPS), P.Text("abc", key="t")
        s.add(text)
        s.play(P.Rotate(text, .5))
        s.play(text.animate.stretch(2, 0))
        s.play(text[0].animate.apply_matrix([[1, .4], [0, 1]]))
        s.to_wire()


def test_a_value_turns_what_is_stretched_as_it_turns(pld_ir, tmp_path):
    s, t, a = P.Scene(fps=FPS), P.ValueTracker(0.), P.Rectangle(width=2, height=1, key="a")
    a.rotate(t.value)
    s.add(t, a)
    s.play(t.animate(rate_func=P.linear).set_value(1.), a.animate(rate_func=P.linear).stretch(2, 0))
    got, = _ends(pld_ir, tmp_path, s, "a")
    want = np.array([[1, .5], [-1, .5], [-1, -.5], [1, -.5]]) @ _turn(1.).T * [2, 1]
    np.testing.assert_allclose(got[:4], want, atol=1e-6)


def test_what_an_updater_turns_is_stretched_as_it_then_stands(pld_ir, tmp_path):
    s, a = P.Scene(fps=FPS), P.Rectangle(width=2, height=1, key="a")
    a.add_updater(lambda m, dt: m.rotate(dt))
    s.add(a)
    s.wait(.5)
    a.clear_updaters()
    s.play(a.animate.stretch(2, 0))
    try:
        got, = _ends(pld_ir, tmp_path, s, "a")
    except (NotImplementedError, DiagnosticError) as e:
        assert "updater" in str(e)
        return
    assert np.abs(got[:, 0]).max() > 2.


# -- a turn, a stretch and a tilt, whatever plays them and in whatever order ---------------------------------------
X, Z = np.array([1., 0, 0]), np.array([0, 0, 1.])


def _rot(axis, a):
    K = np.cross(np.eye(3), axis)
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


TURN, WIDE, DEEP, TIP = _rot(Z, .5), np.diag([2., 1, 1]), np.diag([1., 1, 2]), _rot(X, .8)


class Tilt(Animation):
    """Sets how its object is turned, whatever that was."""

    def changes(self):
        q = (np.sin(.4), 0., 0., np.cos(.4))
        return [Change(self.mobjects[0].node, "rotation", lambda p, cur: q)]


class Both(Animation):
    """The changes of two chains."""

    def __init__(self, *items):
        super().__init__(*(m for x in items for m in x.mobjects))
        self.items = items

    def changes(self):
        return [c for x in self.items for c in x.changes()]


class Told(Figure):
    def stretch_then_turn(self):
        self.stretch(2, 0)
        self.submobjects[0].rotate(.5, about_point=P.ORIGIN)
        return self


def _tiny(a, box):
    box.node.scale = (1e-13, 2e-13, 1.)
    return a.animate.rotate(.5)


def _turned_first(a, box):
    a.rotate(.8, axis=P.RIGHT)
    return a.animate.stretch(2, 2)


ENDS = {  # the play of a part `a` of the figure `box`, and what it makes of the sides of `a`
    "groups in a Sequential": (lambda a, box: P.Sequential(P.AnimationGroup(a.animate.rotate(.5)), P.AnimationGroup(a.animate.stretch(2, 0))),
                               WIDE @ TURN),
    "a group": (lambda a, box: P.AnimationGroup(a.animate.rotate(.5), a.animate.stretch(2, 0)), WIDE @ TURN),
    "a lagged group": (lambda a, box: P.AnimationGroup(a.animate.stretch(2, 0), a.animate.rotate(.5), lag_ratio=.5), TURN @ WIDE),
    "one after the other": (lambda a, box: P.LaggedStart(a.animate.rotate(.5), a.animate.stretch(2, 0), lag_ratio=1), WIDE @ TURN),
    "a Succession of a rate": (lambda a, box: P.Succession(a.animate.rotate(.5), a.animate.stretch(2, 0), rate_func=P.smooth), WIDE @ TURN),
    "one amid the other": (lambda a, box: P.Parallel(a.animate.stretch(2, 0), a.animate.rotate(.5).at(.5)), TURN @ WIDE),
    "a part stretched as its figure turns": (lambda a, box: P.Parallel(box.animate.rotate(.5), a.animate.stretch(2, 0)), TURN @ WIDE),
    "a figure stretched, then its part turned, in one chain": (lambda a, box: box.animate.stretch_then_turn(), TURN @ WIDE),
    "two chains one animation returns": (lambda a, box: Both(a.animate.rotate(.5), box.animate.stretch(2, 0)), WIDE @ TURN),
    "a figure next to nothing in size": (_tiny, TURN),
    "a tilt, then a turn": (lambda a, box: P.Sequential(Tilt(a), a.animate.rotate(.5)), TURN @ TIP),
    "a tilt beside a turn": (lambda a, box: P.AnimationGroup(Tilt(a), a.animate.rotate(.5)), TURN @ TIP),
    "a figure tilted, then its part turned": (lambda a, box: P.Sequential(Tilt(box), a.animate.rotate(.5)), TURN @ TIP),
    "a tilt, then a stretch in depth": (lambda a, box: P.Sequential(Tilt(a), a.animate.stretch(2, 2)), DEEP @ TIP),
    "tilted before the film, then stretched in depth": (_turned_first, DEEP),
}


@pytest.mark.parametrize("name", ENDS)
def test_the_sides_end_as_the_maps_in_their_order_say(pld_ir, tmp_path, name):
    s, a = P.Scene(fps=FPS), P.Polygon(*[[*c, 0] for c in CORNERS], key="a")
    box = Told(a, P.Square(key="b").shift(P.RIGHT * 2))
    s.add(box)
    make, linear = ENDS[name]
    play = make(a, box)
    s.wait(1 / FPS)
    s.play(play)
    s.wait(1 / FPS)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    before, after = (np.diff(ev.points("a", f)[::4][:3], axis=0) for f in (0, len(ev.frames) - 1))
    np.testing.assert_allclose(after, before @ linear.T, rtol=0, atol=1e-6 * np.abs(before).max())


STANDS = {"stretched": lambda box: box.rotate(.4).stretch(2, 0), "tilted": lambda box: box.rotate(.7, axis=P.RIGHT),
          "tilted and stretched": lambda box: box.rotate(.7, axis=P.RIGHT).stretch(1.5, 1)}
MORE = {**STANDS, "flipped": lambda box: box.flip(), "wide": lambda box: box.stretch(2, 0),
        "leaned": lambda box: box.apply_matrix([[1, .6], [0, 1]])}


@pytest.mark.parametrize("move", [(0, 2, 0), (1, .5, 1.5)], ids=["in the plane", "and deeper"])
@pytest.mark.parametrize("since", ["before the film", "by a play"])
@pytest.mark.parametrize("stand", MORE)
def test_a_move_along_an_arc_goes_as_far_aside_whatever_the_figure_stands_as(pld_ir, tmp_path, stand, since, move):
    def film(name, figure):
        s, a = P.Scene(fps=FPS), P.Polygon(*[[*c, 0] for c in CORNERS], key="a")
        box = Figure(a)
        s.add(box)
        if since == "by a play":
            s.play(MORE[stand](box.animate(run_time=1)) if figure else P.Wait(1))
        elif figure:
            MORE[stand](box)
        s.play(a.animate(path_arc=np.pi / 2, run_time=1).shift(move))
        end = np.array(a.get_vertices(), dtype=float)[:3]
        s.wait(1 / FPS)
        (folder := tmp_path / name).mkdir()
        ev = Evaluated(pld_ir.exe, s, folder)
        got = [ev.points("a", f)[::4][:3] for f in range(len(ev.frames))][-FPS - 1:]
        np.testing.assert_allclose(got[-1], end, atol=1e-6)
        return np.array([g - got[0] for g in got])

    np.testing.assert_allclose(film("figure", True), film("free", False), atol=1e-6)


@pytest.mark.parametrize("make", [lambda m: P.Wiggle(m), lambda m: P.SpinInFromNothing(m, angle=2.), lambda m: P.Rotate(m, 1.),
                                  lambda m: P.Rotate(m, 1., axis=P.UP), lambda m: P.Indicate(m), lambda m: P.GrowFromCenter(m)],
                         ids=["Wiggle", "SpinInFromNothing", "Rotate", "Rotate out of the plane", "Indicate", "GrowFromCenter"])
@pytest.mark.parametrize("which", ["the part", "the figure"])
@pytest.mark.parametrize("stand", STANDS)
def test_an_animation_of_a_figure_does_to_it_what_it_does_to_a_shape_by_itself(pld_ir, tmp_path, stand, which, make):
    def shape():
        return P.Polygon(*[[*c, 0] for c in CORNERS], key="a")

    def film(name, figure):
        s, a = P.Scene(fps=FPS), shape()
        box = STANDS[stand](Figure(a)) if figure else a
        s.add(box)
        s.play(make(a if which == "the part" else box), run_time=1)
        s.wait(1 / FPS)
        (folder := tmp_path / name).mkdir()
        ev = Evaluated(pld_ir.exe, s, folder)
        return [ev.points("a", f)[::4][:3] for f in range(len(ev.frames))]

    start = np.array(STANDS[stand](Figure(shape())).submobjects[0].get_vertices(), dtype=float)[:3]
    middle = (start.min(0) + start.max(0)) / 2
    for have, free in zip(film("figure", True), film("free", False), strict=True):
        x, y = np.linalg.solve(np.diff(CORNERS, axis=0), np.diff(free, axis=0))  # a turn and an even size: of X, of Y
        size = np.linalg.norm(x)
        linear = np.array([x, y, np.cross(x, y) / size if size > 1e-9 else 0 * x]).T
        np.testing.assert_allclose(have, middle + (start - middle) @ linear.T, atol=1e-6)
