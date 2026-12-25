"""A shape made of numbers alone, against the longer way to the same: an arc by its three steps, and a constructor's
arguments looked at by their types."""

from __future__ import annotations

import json
import math
import os
import subprocess
import sys

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.expr import _nodes
from palladion.geometry import _params, arc, polygram
from palladion.mobject import VMobject
from palladion.mobject import manim_math as mm

ARCS = [
    dict(), dict(radius=2), dict(radius=-1.5), dict(radius=0.0), dict(radius=0.1, arc_center=(.1, .2, .3)),
    dict(start_angle=-0.0, angle=1), dict(start_angle=0.0, angle=1), dict(start_angle=0, angle=1.0),
    dict(angle=-P.TAU, arc_center=np.array([1, 2, 3])),
    dict(num_components=2), dict(num_components=30, radius=np.float64(1 / 3), arc_center=-7.7 * P.UP), dict(angle=0.0),
    dict(radius=float("inf")), dict(radius=1e308, arc_center=(1e308, 0, 0)), dict(arc_center=(-0.0, 0.0, -0.0)),
]


@pytest.mark.parametrize("kwargs", ARCS, ids=str)
def test_an_arc_of_numbers_is_its_three_steps(monkeypatch, kwargs) -> None:
    with np.errstate(all="ignore"):
        got = [P.Arc(**kwargs) for _ in range(2)]  # the second from the kept unit arc
        monkeypatch.setattr(arc.Arc, "_made_of_numbers", lambda self: False)
        want = P.Arc(**kwargs)
    for a in got:
        assert a._pts.tobytes() == want._pts.tobytes() and a._pts.dtype == want._pts.dtype
        assert np.array_equal(a.node.points, want.node.points, equal_nan=True) and np.array_equal(a.node.verbs, want.node.verbs)
        assert vars(a).keys() == vars(want).keys()


def test_an_arc_of_equal_numbers_of_another_kind_is_the_same_arc() -> None:
    """What the kept arcs are told apart by: 1 is 1.0 there, and 0.0 is -0.0."""
    for start in (0, 0.0, -0.0, np.float64(-0.0), 1, 1.0, np.float64(1)):
        for angle in (0, 0.0, -0.0, 3, 3.0, -3, np.float64(-3)):
            arc._UNIT_ARCS.clear()
            alone = P.Arc(start_angle=start, angle=angle)._pts.tobytes()
            for first in (int(start), float(start), -0.0 if start == 0 else start):
                for turn in (int(angle), float(angle), -0.0 if angle == 0 else angle):
                    arc._UNIT_ARCS.clear()
                    P.Arc(start_angle=first, angle=turn)
                    assert P.Arc(start_angle=start, angle=angle)._pts.tobytes() == alone


def test_an_arc_without_end_is_told_of_each_time() -> None:
    for _ in range(2):
        with pytest.warns(RuntimeWarning, match="invalid value"):
            P.Arc(angle=float("inf"))


def test_an_arc_that_is_edited_leaves_the_next_as_it_was() -> None:
    first = P.Circle()
    was = first._pts.copy()
    first.shift(P.UP).scale(3)
    first._pts[:] = 9
    assert np.array_equal(P.Circle()._pts, was)


@pytest.mark.parametrize("name", ["scale", "shift", "_set_pre_positioned_points", "set_anchors_and_handles"])
def test_an_arc_whose_class_takes_a_step_its_own_way(name) -> None:
    asked = []

    def step(self, *args, **kwargs):
        asked.append(name)
        return getattr(super(Mine, self), name)(*args, **kwargs)

    Mine = type("Mine", (P.Arc,), {name: step})
    P.Arc()  # the unit arc is known
    assert np.array_equal(Mine()._pts, P.Arc()._pts) and asked


def _grown(*groups, **kwargs):
    """The Polygram a subpath at a time, as Manim makes it: a class of its own steps takes the longer way."""
    class Grown(P.Polygram):
        def start_new_path(self, point):
            return super().start_new_path(point)

    return Grown(*groups, **kwargs)


SQUARE = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)]
GROUPS = [
    [SQUARE], [SQUARE, np.array([(3, 0, 0), (4, 0, 1), (3.5, 2, 0)])], [[(1, 2, 3)]], [[(0, 0, 0)], SQUARE],
    [SQUARE, [(0, 0, 0), (0, -1, 0), (-1, 0, 0)]],  # starts where the last ends: one subpath
    [SQUARE[:3], [(1e-7, 0, 0), (0, -1, 0), (-1, 0, 0)]], [[(-0.0, 1 / 3, -0.0), (1e300, 1, 1), (1e-300, 2, 2)]],
    [[P.UP, P.LEFT * np.float64(.1), P.RIGHT / 7], (P.DOWN, P.DL)], [[(0, 0, 0), (1, 1), (2, 0)]],  # a point in the plane
]


@pytest.mark.parametrize("groups", GROUPS, ids=range(len(GROUPS)))
def test_a_polygram_of_numbers_is_its_groups_one_by_one(groups) -> None:
    got, want = P.Polygram(*groups, fill_opacity=.5), _grown(*groups, fill_opacity=.5)
    # and what follows it: another subpath, a line on, a turn
    for grow in (lambda m: m, lambda m: m.start_new_path((5, 5, 0)), lambda m: m.add_points_as_corners([(6, 5, 0), (6, 6, 0)]),
                 lambda m: m.rotate(.3)):
        grow(got), grow(want)
        assert got._pts.tobytes() == want._pts.tobytes() and got._pts.dtype == want._pts.dtype
        assert got.node.points.tobytes() == want.node.points.tobytes() and np.array_equal(got.node.verbs, want.node.verbs)
        assert (got._breaks, got._alias) == (want._breaks, want._alias)
    assert vars(got).keys() == vars(want).keys()


def test_a_polygram_with_a_corner_that_moves_takes_the_longer_way() -> None:
    moving = [(X.time(), 0, 0), (4, 0, 0), (3, 1, 0)]
    for groups in ([SQUARE, moving], [moving, SQUARE], [moving]):
        got, want = P.Polygram(*groups), _grown(*groups)
        assert np.array_equal(got.node.verbs, want.node.verbs) and len(got.node.points) == len(want.node.points)
        assert all(repr(a) == repr(b) for a, b in zip(got.node.points, want.node.points, strict=True))
    for wrong in ([SQUARE, []], [[0, 0, 0]], [[("a", 0, 0)]]):
        with pytest.raises(Exception) as a:
            P.Polygram(*wrong)
        with pytest.raises(Exception) as b:
            _grown(*wrong)
        assert (type(a.value), str(a.value).replace("Grown", "Polygram")) == (type(b.value), str(b.value).replace("Grown", "Polygram"))


def test_a_polygram_keeps_what_its_class_drew_before_its_groups() -> None:
    class Ruled(P.Polygram):
        def generate_points(self):
            self.start_new_path((-1, 0, 0)).add_points_as_corners([(-2, 0, 0)])

    line, square = Ruled(), P.Polygram(SQUARE)
    assert len(line._pts) == 4 and np.array_equal(Ruled(SQUARE)._pts, np.vstack([line._pts, square._pts]))


def test_a_polygram_is_written_to_its_node_once_for_all_its_groups(monkeypatch) -> None:
    lower, written = VMobject._lower, []
    monkeypatch.setattr(VMobject, "_lower", lambda self: written.append(len(self._pts)) or lower(self))
    P.Polygram(SQUARE)
    one = len(written)
    written.clear()
    dots = P.Polygram(*[[(x, y, 0), (x + .1, y, 0), (x, y + .1, 0)] for x in range(10) for y in range(10)])
    assert len(written) == one and len(dots.node.verbs) == 400


CENTRES = """
import hashlib, json
import palladion as P
from palladion import expr as E
from palladion.timeline import Scene
def wire(edit):
    arc = P.Arc(radius=1 + E.time(), angle=1.0, key="arc")
    edit(arc)
    dot = P.Dot(key="dot")
    dot.move_to(arc.get_arc_center())
    s = Scene(key="s"); s.add(arc, dot)
    return hashlib.sha256(s.to_wire()).hexdigest()
plain, eq = [], E.eq
def noted(a, b):
    if not any(isinstance(v, E.Expr) and v.has_time for v in (a, b)): plain.append([repr(a), repr(b)])
    return eq(a, b)
E.eq = noted
edits = (lambda a: a, lambda a: a.scale(2), lambda a: a.rotate(.5), lambda a: a.stretch(3, 0),
         lambda a: a.shift(P.UP), lambda a: a.flip())
got = [wire(f) for f in edits]
print(json.dumps([E._nodes.report()["nodes"], plain, got]))
"""


def test_the_centre_of_an_arc_asks_nothing_of_plain_numbers() -> None:
    """Whether its curve's ends meet hangs on what varies, not on two equal numbers being one object."""
    def centre(z0, z1):
        a = P.Arc(radius=1 + X.time(), angle=1.0)
        a._pts[0, 2], a._pts[3, 2] = z0, z1
        return a.get_arc_center()

    zero = 0.0
    one, two = centre(zero, zero), centre(float("0"), float("0"))
    assert all(a is b if isinstance(a, X.Expr) else a == b for a, b in zip(one, two))


def test_the_centre_of_an_arc_is_the_same_from_either_kind_of_nodes() -> None:
    said = {}
    for kind in ("python", "compiled") if _nodes.compiled()[0] is not None else ("python",):
        p = subprocess.run([sys.executable, "-c", CENTRES], capture_output=True, text=True,
                           env={**os.environ, "PALLADION_EXPR_NODES": kind})
        assert p.returncode == 0, p.stderr
        used, plain, said[kind] = json.loads(p.stdout)
        assert used == kind and plain == []
    assert len(set(map(tuple, said.values()))) == 1 and len(set(said["python"])) == 6


def looked_at(monkeypatch) -> list:
    """What a constructor's arguments are asked one by one, as it happens."""
    asked, constants = [], _params._constants
    monkeypatch.setattr(_params, "_constants", lambda v: asked.append(v) or constants(v))
    return asked


def test_plain_arguments_are_not_looked_at_one_by_one(monkeypatch) -> None:
    asked = looked_at(monkeypatch)
    P.Line((0, 0, 0), np.array([1.0, 2, 0]), color="#ff0000"), P.Circle(radius=2), P.Arc(2, angle=np.float64(1))
    assert not asked
    P.Line((0, 0, 0), (1, X.const(2.0), 0))
    assert asked


@pytest.mark.parametrize("make", [
    lambda v: P.Line((0, 0, 0), (1, v, 0)), lambda v: P.Line((0, 0, 0), end=np.array([1, v, 0], dtype=object)),
    lambda v: P.Polygon((0, 0, 0), P.UP, (1, v, 0)), lambda v: P.Arc(v), lambda v: P.Circle(radius=v),
    lambda v: P.Dot((v, 0, 0)), lambda v: P.Line(P.ORIGIN, np.array([1, v, 0], dtype=object).view(np.ndarray)),
])
def test_a_value_among_plain_arguments_is_seen(make) -> None:
    assert make(1 + X.time()).expression_points and not make(X.const(1.0) + 1).expression_points
    assert not make(np.float64(2.0)).expression_points and not make(2).expression_points


def test_arguments_that_do_not_fit_are_refused_by_name() -> None:
    for make, words in ((lambda: P.Arc(1, radius=2), "^multiple values for argument 'radius'$"),
                        (lambda: P.Arc(1, 2, 3, 4, 5, 6), "too many positional arguments"),
                        (lambda: P.Arc(self=1), "'self'")):
        with pytest.raises(TypeError, match=words):
            make()  # in the words of the binding


def test_a_constructor_without_a_keyword_catch_all() -> None:
    class Bar(VMobject):
        @_params.classified(expression=("length",))
        def __init__(self, length=1.0):
            super().__init__()

    Bar(2.0), Bar(length=2.0)
    with pytest.raises(TypeError, match="^got an unexpected keyword argument 'size'$"):
        Bar(size=2.0)


def test_a_shape_that_takes_points_all_at_once_has_nothing_to_keep() -> None:
    assert VMobject()._takes_points() and not VMobject(expression_points=True)._takes_points()
    moved, parted, held = VMobject(), VMobject(), VMobject()
    moved.node.translation = (1.0, 0.0, 0.0)
    parted.add(VMobject())
    owner = P.InWorld(held)
    assert not any(m._takes_points() for m in (moved, parted, held)) and owner is not None


def _rounded_by_objects(corners, evenly_distribute_anchors, num_components):
    """`round_corners` of numbers as Manim has it: an object for each arc and each line."""
    arcs = [P.ArcBetweenPoints(a, b, angle=turn, num_components=num_components) for a, b, turn in corners]
    if evenly_distribute_anchors:
        curved = [a for a in arcs if len(a.points) > 4]
        average = 1.0 if not curved else \
            sum([a.get_arc_length() for a in curved]) / (sum([len(a.points) for a in curved]) / 4)
    points = []
    arcs = [arcs[-1], *arcs[:-1]]
    for one, after in zip(arcs, [*arcs[1:], arcs[0]]):
        line = P.Line(one.get_end(), after.get_start())
        if evenly_distribute_anchors:
            line.insert_n_curves(math.ceil(line.get_length() / average))
        points += [*one.points, *line.points]
    return np.array(points)


CORNERS = [
    (SQUARE, .2), (SQUARE, -.2), (SQUARE, [.1, .3]), (SQUARE, [.1, -.2, .3, .05]), (SQUARE, 5), ([(0, 0, 0), (3, 0, 0), (1, 2, 0)], .3),
    ([(0, 0, 0), (1, 0, 0), (2, 0, 0), (1, 1, 0)], .1),  # a corner that does not turn
    ([(1, 1, 0), (0, 1, 1), (-1, 0, 0), (0, -2, .5)], .25), ([(0, 0, 0), (1, 2, 0), (.5, .2, 0), (-1, 2, 0)], .1),  # out of the plane, turning in
]


@pytest.mark.parametrize("evenly", [False, True])
@pytest.mark.parametrize(("corners", "radius"), CORNERS, ids=range(len(CORNERS)))
def test_rounded_corners_are_the_arcs_and_the_lines_between_them(monkeypatch, corners, radius, evenly) -> None:
    for components in (2, 5):
        got = P.Polygon(*corners).round_corners(radius, evenly, components)
        with monkeypatch.context() as m:
            m.setattr(polygram, "_corners_of_numbers", _rounded_by_objects)
            want = P.Polygon(*corners).round_corners(radius, evenly, components)
        assert got._pts.tobytes() == want._pts.tobytes() and got.node.points.tobytes() == want.node.points.tobytes()


@pytest.mark.parametrize(("cls", "defaults"), [
    (P.Line, dict(buff=.05)), (P.Line, dict(path_arc=.5)), (P.ArcBetweenPoints, dict(radius=3)), (P.Arc, dict(start_angle=1.0)),
], ids=str)
def test_rounded_corners_have_the_defaults_set_for_lines_and_arcs(monkeypatch, cls, defaults) -> None:
    corners, of_numbers = [], polygram._corners_of_numbers
    with monkeypatch.context() as m:
        m.setattr(polygram, "_corners_of_numbers", lambda c, *rest: corners.extend(c) or of_numbers(c, *rest))
        plain = P.Square().round_corners(.3)._pts
    cls.set_default(**defaults)
    try:
        got, want = P.Square().round_corners(.3)._pts, _rounded_by_objects(corners, False, 2)
    finally:
        cls.set_default()
    assert got.tobytes() == want.tobytes() != plain.tobytes()
    assert P.Square().round_corners(.3)._pts.tobytes() == plain.tobytes()


def test_rounded_corners_refuse_what_the_arcs_refuse() -> None:
    with np.errstate(all="ignore"), pytest.raises(Exception, match="no points"):
        P.Square().round_corners(.1, components_per_rounded_corner=1)
    with pytest.raises(ValueError, match="shorter"):  # more radii than corners
        P.Triangle().round_corners([.1, .1, .1, .1])
    moving = P.Polygon((0, 0, 0), (X.time(), 1, 0), (2, 0, 0)).round_corners(.1)
    assert moving.expression_points and len(moving._pts) == 24


@pytest.mark.parametrize("make", [
    lambda: P.Arc(angle=2.0), lambda: P.Line((0, 0, 0), (1, 1, 1)), lambda: P.ArcBetweenPoints((0, 1, 0), (2, 0, .5), angle=-1.0),
    lambda: P.Arc(angle=2.0).shift(P.UP).set_points_smoothly([(0, 0, 0), (1, 1, 0), (2, 0, 0)]),
])
@pytest.mark.parametrize("ends", [((1, 2, 0), (3, -1, 0)), ((0, 0, 0), (0, 0, 0)), ((-1, 0, 2), (1, 0, 0)), ((0, 0, 0), (-5, 0, 0))])
def test_a_path_put_on_its_ends_at_once_is_its_three_edits(monkeypatch, make, ends) -> None:
    got = make().put_start_and_end_on(*ends)
    monkeypatch.setattr(VMobject, "_put_at_once", lambda self, *_: False)
    want = make().put_start_and_end_on(*ends)
    assert got._pts.tobytes() == want._pts.tobytes() and got.node.points.tobytes() == want.node.points.tobytes()
    assert np.array_equal(got.sheen_direction, want.sheen_direction) and vars(got).keys() == vars(want).keys()


def test_a_path_whose_class_scales_its_own_way_is_put_by_its_own_scale() -> None:
    asked = []

    class Mine(P.Arc):
        def scale(self, *args, **kwargs):
            asked.append(args)
            return super().scale(*args, **kwargs)

    Mine().put_start_and_end_on((0, 0, 0), (3, 0, 0))
    assert len(asked) > 1  # `Arc` itself and the put


def test_the_smoother_splits_a_path_where_its_joints_do_not_meet() -> None:
    """Every joint at once, by the rule for two points (`numpy.allclose` with Manim's tolerance)."""
    rng = np.random.default_rng(2)
    for scale in (1, 1e-6, 1e5):
        points = rng.uniform(-3, 3, (80, 3)) * scale
        points[4::4] = points[3:-1:4] + rng.choice([0, 1e-7, 1e-6, 3e-5, 1], (19, 3)) * rng.uniform(-1, 1, (19, 3)) * scale
        points[8], points[7, 1], points[40] = points[7], np.nan, np.inf
        points[39] = np.inf
        path = VMobject()._set_points(points)
        want = [n for n in range(4, 80, 4) if not np.allclose(points[n - 1], points[n], atol=1e-6)]
        assert path._parted(points) == want and 0 < len(want) < 19
        assert [n for n in range(4, 80, 4) if not path.consider_points_equals(points[n - 1], points[n])] == want


@pytest.mark.parametrize("closed", [False, True])
@pytest.mark.parametrize("n", [3, 4, 5, 50])
def test_smooth_handles_are_the_rows_swept_as_arrays(n, closed) -> None:
    anchors = np.random.default_rng(n).uniform(-3, 3, (n, 3))
    if closed:
        anchors[-1] = anchors[0]
    got = mm.get_smooth_cubic_bezier_handle_points(anchors)
    want = mm.get_smooth_cubic_bezier_handle_points(anchors.astype(object))  # numpy's rows, one after the other
    assert all(np.array_equal(a, b.astype(float)) for a, b in zip(got, want, strict=True))
