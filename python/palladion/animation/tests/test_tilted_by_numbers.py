"""What numbers have tilted out of the picture's plane before the first play, and a play, a line or an updater then turns in
space: it is drawn as its points in space are seen, at every frame."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated, Owned
from palladion.mobject.tests.test_figures_as_classes import evaluated
from palladion.tex.tests.conftest import PldIr

RIGHT, UP, OUT = np.eye(3)
TILT = 1.


def turn(axis, angle):
    x, y, z = np.asarray(axis, dtype=float) / np.linalg.norm(axis)
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(angle) * K + (1 - np.cos(angle)) * K @ K


def about(L, centre):
    return lambda X: (X - centre) @ L.T + centre


def twice(X):
    return 2 * X - (X.min(0) + X.max(0)) / 2


def play(*items):
    return lambda s, x: [s.play(i(x) if callable(i) else i, run_time=.4) for i in items]


# How it is turned, and what that does to its points in space, whose middle is `c`.
WAYS = {
    "animate": (play(lambda x: x.animate.rotate(1., axis=RIGHT)), lambda c: about(turn(RIGHT, 1.), c)),
    "back": (play(lambda x: x.animate.rotate(-TILT, axis=RIGHT)), lambda c: about(turn(RIGHT, -TILT), c)),
    "a flip": (play(lambda x: x.animate.flip(RIGHT + UP)), lambda c: about(turn(RIGHT + UP, np.pi), c)),
    "about a point": (play(lambda x: x.animate.rotate(1., axis=UP, about_point=(0, 0, 0))), lambda c: about(turn(UP, 1.), 0)),
    "with a size and a shift": (play(lambda x: x.animate.rotate(1., axis=UP).scale(2).shift(UP)),
                                lambda c: lambda X: twice(about(turn(UP, 1.), c)(X)) + UP),
    "Rotate": (play(lambda x: P.Rotate(x, 1., axis=UP + OUT)), lambda c: about(turn(UP + OUT, 1.), c)),
    "Rotating": (play(lambda x: P.Rotating(x, 1., axis=RIGHT)), lambda c: about(turn(RIGHT, 1.), c)),
    "two one after another": (play(lambda x: x.animate.rotate(1., axis=RIGHT, about_point=x.at),
                                   lambda x: x.animate.rotate(1., axis=UP, about_point=x.at)),
                              lambda c: about(turn(UP, 1.) @ turn(RIGHT, 1.), c)),
    "in the plane first": (play(lambda x: x.animate.rotate(1.), lambda x: x.animate.rotate(1., axis=RIGHT, about_point=x.at)),
                           lambda c: about(turn(RIGHT, 1.) @ turn(OUT, 1.), c)),
    "in the plane then": (play(lambda x: x.animate.rotate(1., axis=RIGHT), lambda x: P.Rotate(x, 1., about_point=x.at)),
                          lambda c: about(turn(OUT, 1.) @ turn(RIGHT, 1.), c)),
    "a line": (lambda s, x: (s.wait(.2), x.rotate(1., axis=RIGHT), s.wait(.2)), lambda c: about(turn(RIGHT, 1.), c)),
    "Do": (lambda s, x: (s.wait(.2), s.play(P.Do(x.rotate, 1., axis=RIGHT)), s.wait(.2)), lambda c: about(turn(RIGHT, 1.), c)),
    "with an entrance": (lambda s, x: (s.play(P.GrowFromCenter(x), run_time=.2), s.play(P.Rotate(x, 1., axis=RIGHT), run_time=.2)),
                         lambda c: about(turn(RIGHT, 1.), c)),
}


def make(kind):
    return {"a square": lambda: P.Square(1.1), "a group": lambda: P.VGroup(P.Square(1.1), P.Square(.3).shift(RIGHT)),
            "a line": lambda: P.Line((-1, -.5, 0), (1, .5, 0)), "an arrow": lambda: P.Arrow((-1, -.5, 0), (1, .5, 0))}[kind]()


def points(ev, x, frame):
    return np.concatenate([ev.points(m.node.key, frame) for m in x.get_family() if m.node is not None])


def keyed(x):
    for i, m in enumerate(x.get_family()):
        if m.node is not None:
            m.node.key = f"m{i}"
    return x


@pytest.mark.parametrize("kind", ["a square", "a group", "a line", "an arrow"])
@pytest.mark.parametrize("way", list(WAYS))
def test_it_is_drawn_as_its_points_in_space_are_seen(tmp_path, pld_ir, way, kind) -> None:
    if kind == "an arrow" and way in ("with a size and a shift", "with an entrance"):
        pytest.skip("an arrow is not sized by a play yet")
    act, what = WAYS[way]
    x = keyed(make(kind).shift((1, .5, 0)).rotate(TILT, axis=RIGHT))
    P0 = np.concatenate([np.asarray(m._pts, dtype=float) for m in x.get_family() if m.node is not None])
    middle = x.at = x.get_center()
    s = P.Scene(fps=10)
    s.add(x)
    act(s, x)
    s.wait(.1)
    ev = evaluated(PldIr(pld_ir, tmp_path), s)
    got = points(ev, x, len(ev.frames) - 1)
    np.testing.assert_allclose(got[:, :2], what(middle)(P0)[:, :2], atol=1e-6)
    if way != "with an entrance":
        np.testing.assert_allclose(points(ev, x, 0)[:, :2], P0[:, :2], atol=1e-6)


def test_what_holds_it_is_turned(tmp_path, pld_ir) -> None:
    x = keyed(P.Square(1.1).rotate(TILT, axis=RIGHT))
    s = P.Scene(fps=10)
    s.add(held := Owned(x))
    s.play(held.animate.rotate(1., axis=RIGHT, about_point=(0, 0, 0)), run_time=.2)
    s.wait(.1)
    ev = evaluated(PldIr(pld_ir, tmp_path), s)
    assert np.ptp(ev.points("m0", 0)[:, 1]) == pytest.approx(1.1 * np.cos(TILT), abs=1e-6)
    assert np.ptp(ev.points("m0", len(ev.frames) - 1)[:, 1]) == pytest.approx(1.1 * abs(np.cos(TILT + 1.)), abs=1e-6)


def test_an_updater_turns_it(tmp_path, pld_ir) -> None:
    x = keyed(P.Square(1.1).rotate(TILT, axis=RIGHT))
    s = P.Scene(fps=10)
    s.add(x)
    x.add_updater(lambda m, dt: m.rotate(2.5 * dt, axis=(1, 0, 0)))
    s.wait(.4)
    ev = Evaluated(pld_ir, s, tmp_path)
    got = [np.ptp(ev.points("m0", f)[:, 1]) for f in range(len(ev.frames))]
    want = [1.1 * abs(np.cos(TILT + .25 * f)) for f in range(len(ev.frames) + 1)]
    assert np.allclose(got, want[:-1], atol=1e-5) or np.allclose(got, want[1:], atol=1e-5), (got, want)


def test_what_no_plane_holds_and_what_a_line_has_go_by_a_value_are_refused_by_name() -> None:
    curl = P.VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 1), (0, 1, 0)])
    s = P.Scene(fps=10)
    s.add(curl)
    s.play(P.Rotate(curl, 1., axis=RIGHT))
    with pytest.raises(NotImplementedError, match=r"Rotate at .*py:\d+ turns <VMobject>.*lie in no one plane. Make it a Curve3D"):
        s.to_wire()
    x, v = P.Square().rotate(TILT, axis=RIGHT), P.ValueTracker(0.)
    s = P.Scene(fps=10)
    s.add(x)
    s.wait(.1)
    x.rotate(v.value, axis=RIGHT)
    s.play(v.animate.set_value(1.))
    with pytest.raises(NotImplementedError, match=r"turns <Square>.*numbers had tilted it before.*Have a value turn it from the start"):
        s.to_wire()


def test_points_of_values_that_numbers_tilted_are_refused_by_name() -> None:
    v = P.ValueTracker(1.)
    x = P.Line((0, 0, 0), (1, v.value, 0)).rotate(TILT, axis=RIGHT)
    s = P.Scene(fps=10)
    s.add(x)
    s.play(P.Rotate(x, 1., axis=RIGHT))
    with pytest.raises(NotImplementedError, match="turns <Line>.*Have a value turn it from the start"):
        s.to_wire()


def test_a_tilt_that_nothing_turns_stays_in_the_points() -> None:
    x, y = P.Square().rotate(TILT, axis=RIGHT), P.Square()
    s = P.Scene(fps=10)
    s.add(x, y)
    s.play(x.animate.shift(RIGHT).stretch(2, 0), P.Rotate(y, 1., axis=RIGHT))
    s.to_wire()
    assert x.node.base("rotation") == (0., 0., 0., 1.) and x.points[0, 2] != 0


# -- what lies on it, and where it is put back -----------------------------------------------------
def corners_of_paint(ev, node, frame):
    """Where the square from (0, 0) to (1, 1) of the coordinates that the fill of `node` counts in is seen."""
    use, W = node.fill_paint, np.reshape([float.fromhex(v) for v in ev.node(node.key, frame)["world"]], (4, 4)).T
    a, b, c, d, e, f = use.placed(node) or (1, 0, 0, 1, 0, 0)
    p = np.array([(a * x + c * y + e, b * x + d * y + f) for x, y in ((0, 0), (1, 0), (0, 1), (1, 1))])
    if use.unit == "box":
        own = np.reshape(node.points, (-1, 2))
        p = own.min(0) + p * np.ptp(own, axis=0)
    return p @ W[:2, :2].T + W[:2, 3]


PAINTS = {
    "from side to side": lambda: P.LinearGradient(P.RED, P.BLUE),
    "in the scene": lambda: P.LinearGradient(P.RED, P.BLUE, start=(0, 0, 0), end=(2, 1, 0)),
    "a picture": lambda: P.ImagePaint(np.full((4, 8, 4), 200, np.uint8)),
    "a picture at a point": lambda: P.ImagePaint(np.full((4, 8, 4), 200, np.uint8), at=(1, .5, 0), width=2),
}


@pytest.mark.parametrize("paint", list(PAINTS))
@pytest.mark.parametrize("tilt", [RIGHT, UP, RIGHT + UP], ids=["about right", "about up", "between"])
def test_its_paint_lies_where_it_did_before_the_turn(tmp_path, pld_ir, paint, tilt) -> None:
    seen = []
    for turned in (False, True):
        x = keyed(P.Rectangle(width=2, height=1).shift((1, .5, 0)).rotate(TILT, axis=tilt))
        x.set_fill(PAINTS[paint](), 1.)
        s = P.Scene(fps=10)
        s.add(x)
        s.wait(.1)
        if turned:
            s.play(x.animate.rotate(1., axis=UP), run_time=.2)
        (tmp_path / str(turned)).mkdir()
        seen.append(corners_of_paint(evaluated(PldIr(pld_ir, tmp_path / str(turned)), s), x.node, 0))
    np.testing.assert_allclose(*seen, atol=1e-6)


@pytest.mark.parametrize("taken", ["at the start", "after a turn", "before the tilt", "of a copy"])
def test_it_is_put_back(tmp_path, pld_ir, taken) -> None:
    flat = P.Square(1.1).shift((1, .5, 0))
    x = keyed(flat.copy())
    home, want = x.placement, flat
    x.rotate(TILT, axis=RIGHT)
    if taken == "at the start":
        home, want = x.placement, x.copy()
    if taken == "of a copy":
        want = x.copy().rotate(.5, axis=UP)
        home = want.placement
    want = np.asarray(want._pts, dtype=float)
    s = P.Scene(fps=10)
    s.add(x)
    s.play(x.animate.rotate(1., axis=UP), run_time=.2)
    if taken == "after a turn":
        home, want = x.placement, None
        s.play(x.animate.rotate(.7, axis=RIGHT).shift(UP), run_time=.2)
    s.play(x.animate.set(placement=home), run_time=.2)
    s.wait(.1)
    ev = evaluated(PldIr(pld_ir, tmp_path), s)
    want = ev.points("m0", 2) if want is None else want
    np.testing.assert_allclose(ev.points("m0", len(ev.frames) - 1)[:, :2], want[:, :2], atol=1e-6)


@pytest.mark.parametrize("then", [None, lambda c: c.animate.shift(RIGHT), lambda c: c.animate.rotate(.5, axis=UP)],
                         ids=["still", "moved", "turned"])
def test_a_copy_made_after_the_turn_is_drawn_as_it_stands(tmp_path, pld_ir, then) -> None:
    x = P.Rectangle(width=2, height=1).rotate(TILT, axis=RIGHT)
    s = P.Scene(fps=10)
    s.add(x)
    s.play(x.animate.rotate(1., axis=UP), run_time=.2)
    c = keyed(x.copy())
    s.add(c)
    if then is not None:
        s.play(then(c), run_time=.2)
    want = np.asarray(c.points, dtype=float)
    s.wait(.1)
    ev = evaluated(PldIr(pld_ir, tmp_path), s)
    np.testing.assert_allclose(ev.points("m0", len(ev.frames) - 1)[:, :2], want[:, :2], atol=1e-6)
