"""Solids made from a flat outline: closed, their faces outwards, their volumes the formula's, their edges where they
should be, and what cannot be made refused by name."""

from __future__ import annotations

import math
import os

import numpy as np
import pytest

import palladion as P
from palladion.ir import builder
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import outlines


def solid(m):
    """Its points in the scene, triangles and normals, all its parts together."""
    parts = [s for s in m.get_family() if s.node is not None and not s.node.children]
    points, triangles, normals, first = [], [], [], 0
    for s in parts:
        p, t, n = (np.asarray(a).reshape(-1, 3) for a in s.node.mesh)
        q = np.array(s._point_groups(False)[0][0], float)
        if s.node.parent is not None:
            from palladion.mobject.frame import quaternion_matrix
            R = quaternion_matrix(s.node.parent.rotation)
            q, n = q @ R.T + np.array(s.node.parent.translation, float), n @ R.T
        points.append(q), triangles.append(t.astype(int) + first), normals.append(n)
        first += len(q)
    return np.vstack(points), np.vstack(triangles), np.vstack(normals)


def volume(m) -> float:
    p, t, _ = solid(m)
    a, b, c = (p[t[:, k]] for k in range(3))
    return float((np.cross(a, b) * c).sum() / 6)


def check(m) -> None:
    """Every edge lies between two triangles that run it opposite ways, and every normal looks the way its triangles do."""
    p, t, n = solid(m)
    _, weld = np.unique((p / 1e-7).round(), axis=0, return_inverse=True)
    w = weld.reshape(-1)[t]
    w = w[(w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 2] != w[:, 0])]
    edges = np.vstack([w[:, [0, 1]], w[:, [1, 2]], w[:, [2, 0]]])
    k = edges.max() + 1
    there, back = np.sort(edges[:, 0] * k + edges[:, 1]), np.sort(edges[:, 1] * k + edges[:, 0])
    np.testing.assert_array_equal(there, back)
    np.testing.assert_allclose(np.linalg.norm(n, axis=1), 1, atol=1e-6)
    a, b, c = (p[t[:, j]] for j in range(3))
    face = np.cross(b - a, c - a)
    assert ((face[:, None] * n[t]).sum(-1) > -1e-9).all()


GEAR = [(r * math.cos(a), r * math.sin(a)) for k in range(12) for r, a in
        ((1, k * math.pi / 6 - .16), (1.25, k * math.pi / 6 - .1), (1.25, k * math.pi / 6 + .1), (1, k * math.pi / 6 + .16))]


@pytest.mark.parametrize("outline, area", [
    (lambda: P.Square(2), 4), (lambda: P.Circle(1), math.pi), (lambda: P.Annulus(.5, 1), math.pi * .75),
    (lambda: [(0, 0), (3, 0), (3, 1), (1, 1), (1, 2), (0, 2)], 4), (lambda: P.Star(5), None), (lambda: GEAR, None),
    (lambda: [(0, 0), (0, 2), (2, 0)], 2)], ids=["square", "circle", "ring", "L", "star", "gear", "clockwise"])
@pytest.mark.parametrize("bevel", [0, .04])
def test_an_outline_drawn_up(outline, area, bevel) -> None:
    m = P.Extrusion(outline(), .5, bevel)
    check(m)
    if area is None:
        area = abs(outlines.area(np.asarray(outline().get_vertices() if hasattr(outline(), "get_vertices") else GEAR, float)))
    if not bevel:
        assert volume(m) == pytest.approx(area * .5, rel=2e-3)
    else:
        assert area * .5 * .85 < volume(m) < area * .5
    assert m.get_bottom()[1] == pytest.approx(solid(m)[0][:, 1].min(), abs=1e-6)
    z = solid(m)[0][:, 2]
    assert (z.min(), z.max()) == pytest.approx((0, .5))


def test_it_stands_where_the_outline_is_and_in_its_colour() -> None:
    m = P.Extrusion(P.Square(1, color=P.RED, fill_opacity=1).shift((3, 1, 2)), 2)
    np.testing.assert_allclose(np.array(m.get_center(), float), (3, 1, 3), atol=1e-9)
    assert m.get_color() == P.Cube(color=P.RED).get_color()


def test_shapes_side_by_side_and_one_within_the_hole_of_another() -> None:
    m = P.Extrusion(P.VGroup(P.Annulus(1, 2), P.Circle(.5), P.Square(1).shift((4, 0, 0))), 1)
    check(m)
    assert volume(m) == pytest.approx(math.pi * 3 + math.pi / 4 + 1, rel=2e-3)


def test_what_lies_on_a_filled_shape_makes_no_hole_in_it() -> None:
    square, dot, eye = P.Square(4), P.Circle(1), P.Annulus(.2, .5)
    for shown, area in ((P.Group(square, dot), 16), (P.Group(square, square.copy()), 16), (P.Group(dot, square, eye), 16),
                        (P.Group(P.Annulus(1.5, 2), eye), math.pi * (4 - 2.25 + .25 - .04))):
        m = P.Extrusion(shown, .5)
        check(m)
        assert volume(m) == pytest.approx(area * .5, rel=2e-3)


def test_a_line_within_a_line_is_a_hole_only_where_the_shape_is_drawn_with_one() -> None:
    def rings(*halves):
        return P.Polygram(*([(r, r, 0), (-r, r, 0), (-r, -r, 0), (r, -r, 0)][::1 if r > 0 else -1] for r in halves))
    for halves, area in (((2, -1), 12), ((2, 1), 16), ((2, 1, -.5), 16), ((2, -1, .5), 13), ((-2, 1, -.5), 13)):
        assert volume(P.Extrusion(rings(*halves), 1)) == pytest.approx(area), halves


def test_a_depth_that_follows_a_value_stretches_it_up_from_its_plane() -> None:
    t = P.ValueTracker(2)
    m = P.Extrusion(P.Square(1), t.value)
    from palladion.layout.ink import _Over  # noqa: F401  its numbers are the engine's; here its place is what is asked
    assert [float(c) for c in m.node.translation] == [0, 0, 0]
    assert float(np.asarray(m.node.mesh[0]).reshape(-1, 3)[:, 2].max()) == 1


@pytest.mark.parametrize("make, said", [
    (lambda: P.Extrusion([(0, 0), (1, 1), (1, 0), (0, 1)], 1), "cross.*a solid of each"),
    (lambda: P.Extrusion([(0, 0), (1, 1), (2, 2)], 1), "no area"),
    (lambda: P.Extrusion(P.Square(), 1, bevel=.6), "half its depth"),
    (lambda: P.Extrusion(GEAR, 1, bevel=.3), "rounded by more than about 0.1"),
    (lambda: P.Extrusion(P.Text("A"), 1), "outlines of letters"),
    (lambda: P.Extrusion(P.Square(), P.ValueTracker(1).value, bevel=.1), "stretch the rounding"),
    (lambda: P.Extrusion(P.Square().rotate(1, axis=P.UP), 1), "differ in z"),
    (lambda: P.Extrusion(P.FunctionGraph(lambda x: x * P.ValueTracker(1).value), 1), "follow a value"),
    (lambda: P.SolidOfRevolution(P.Circle(1), axis=P.UP), "both sides of the axis"),
    (lambda: P.SolidOfRevolution(P.Circle(1).shift(2 * P.RIGHT), axis=P.UP, angle=7), "whole turn"),
    (lambda: P.SolidOfRevolution(P.Square(), axis=(0, 1, 1)), "turn the solid")],
    ids=["a bow tie", "a line", "a deep bevel", "a wide bevel", "letters", "a live depth", "a tilted one", "a live graph", "both sides",
         "too far", "a slanted axis"])
def test_what_cannot_be_made_is_refused(make, said) -> None:
    with pytest.raises(DiagnosticError, match=said):
        make()


HALF = [(0, -1), (1, 0), (0, 1)]  # a double cone


@pytest.mark.parametrize("make, want", [
    (lambda a: P.SolidOfRevolution(HALF, angle=a), 2 * math.pi / 3),
    (lambda a: P.SolidOfRevolution(P.Circle(.5).shift(2 * P.RIGHT), axis=P.UP, angle=a), 2 * math.pi**2 * 2 * .25),
    (lambda a: P.SolidOfRevolution(P.Annulus(.2, .5).shift(2 * P.LEFT), axis=P.UP, angle=a), 2 * math.pi**2 * 2 * .21),
    (lambda a: P.SolidOfRevolution([(0, 1), (2, 1)], axis=P.RIGHT, angle=a), 2 * math.pi),
    (lambda a: P.SolidOfRevolution([(1, 3), (3, 3)], axis=P.RIGHT, angle=a, about_point=(0, 2, 0)), 2 * math.pi),
    (lambda a: P.SolidOfRevolution(P.Arc(1, -P.PI / 2, P.PI), axis=P.UP, angle=a), 4 * math.pi / 3)],
    ids=["a lathe", "a ring", "a hollow ring", "a line about x", "beside the origin", "a ball"])
@pytest.mark.parametrize("angle", [P.TAU, 2.])
def test_a_profile_turned(make, want, angle) -> None:
    m = make(angle)
    check(m)
    assert volume(m) == pytest.approx(want * angle / P.TAU, rel=4e-3)


def test_the_volume_under_a_graph() -> None:
    graph = P.FunctionGraph(lambda x: 2 + np.sin(3 * x), x_range=(-1, 2))
    m = P.SolidOfRevolution(graph, axis=P.RIGHT)
    check(m)
    x = np.linspace(-1, 2, 100001)
    assert volume(m) == pytest.approx(math.pi * np.trapezoid((2 + np.sin(3 * x))**2, x), rel=2e-3)
    assert len(m[0].node.mesh[0]) // 3 < 80_000


def test_the_profile_turns_out_of_where_it_is_drawn() -> None:
    line = P.Line((1, 1, 0), (3, 2, 0))
    p = solid(P.SolidOfRevolution(line, axis=P.RIGHT, angle=1.))[0]
    for corner in ((1, 1, 0), (3, 2, 0), (1, 0, 0), (3, 0, 0)):
        assert np.linalg.norm(p - corner, axis=1).min() < 1e-9
    turned = np.array((3, 2 * math.cos(1), 2 * math.sin(1)))
    assert np.linalg.norm(p - turned, axis=1).min() < 1e-9


@pytest.mark.parametrize("profile", [lambda: P.Circle(.5).shift(2 * P.RIGHT), lambda: GEAR_SIDE, lambda: P.Annulus(.2, .5).shift(
    2 * P.RIGHT), lambda: P.CubicBezier((0, -1, 0), (3, -1, 0), (1, 2, 0), (1, 1, 0))],
    ids=["a circle", "corners", "with a hole", "a curve"])
def test_an_angle_that_follows_a_value_sweeps_the_same_solid(profile) -> None:
    """The sides as formulas against the points of the solid of a fixed angle, and both cut faces."""
    from palladion.three_d.coloring import grid_points

    turned = P.ValueTracker(2.)
    live, fixed = P.SolidOfRevolution(profile(), angle=turned.value), solid(P.SolidOfRevolution(profile(), angle=2.))[0]
    sides = [m for m in live.get_family() if type(m).__name__ == "_Sweep"]
    assert len(sides) < 14 and len(live.get_family()) == 1 + len(sides) + 2
    points = []
    for m in sides:
        m.node.components = P.expr.trace(lambda u, v, m=m: tuple(_at_two(c, u, v) for c in m.node.components), 2)
        points.append(grid_points(m.node))
    points = np.vstack(points)
    for some, others in ((points, fixed), (fixed[::7], points)):
        far = np.array([np.linalg.norm(others - q, axis=1).min() for q in some[::5]])
        assert far.max() < .1


GEAR_SIDE = [(1, 0), (2, 0), (2, .5), (1.5, .5), (1.5, 1), (1, 1), (1, 0)]


def _at_two(e, u, v):
    from palladion import expr as X

    e, = X.substitute((e,), {0: u, 1: v})
    return X.replace_leaves((e,), lambda leaf: X._lift(2.) if leaf.op == X.Op.Read else leaf)[0]


def _one_by_one(cubics) -> tuple[np.ndarray, np.ndarray]:
    """The points of `curved` before any is left out, and the ways into them, each curve by itself."""
    points, ways = [], []
    for c in cubics:
        if np.linalg.norm(np.diff(c, axis=0), axis=1).max() <= 1e-9:
            continue
        bend = np.linalg.norm(np.diff(c, 2, axis=0), axis=1).max() * 6
        n = min(200, max(1, math.ceil(math.sqrt(bend * outlines.PIXELS_PER_UNIT / (8 * outlines.OUTLINE_ERROR)))))
        t = np.linspace(0, 1, n + 1)[:, None]
        s = 1 - t
        p = s**3 * c[0] + 3 * s * s * t * c[1] + 3 * s * t * t * c[2] + t**3 * c[3]
        p[0], p[-1] = c[0], c[3]
        d = 3 * (s * s * (c[1] - c[0]) + 2 * s * t * (c[2] - c[1]) + t * t * (c[3] - c[2]))
        flat = np.linalg.norm(d, axis=1) <= 1e-9 * np.linalg.norm(np.ptp(c, 0))
        d[flat] = np.vstack([np.diff(p, axis=0), np.diff(p, axis=0)[-1:]])[flat]
        points.append(p[1:] if points else p)
        ways.append(outlines._unit(d)[1:] if ways else outlines._unit(d))
    return np.vstack(points), np.vstack(ways)


def test_the_curves_of_an_outline_cut_up_at_once_are_cut_as_one_by_one(monkeypatch) -> None:
    rng = np.random.default_rng(5)
    monkeypatch.setattr(outlines, "_needed", lambda p, corner, error: np.ones(len(p), bool))
    for _ in range(40):
        k = int(rng.integers(1, 12))
        ends = np.vstack([rng.normal(size=(k, 2)), [(9.0, 9.0)]])
        c = np.stack([ends[:-1], rng.normal(size=(k, 2)), rng.normal(size=(k, 2)), ends[1:]], 1)
        c[0, 1] = c[0, 0]  # a handle of no length
        if k > 3:
            c[2] = c[2, 0]  # a curve of no length
            c[1, 3], c[3, 0] = c[2, 0], c[2, 0]
        p, ways = _one_by_one(c)
        line = outlines.curved(c, False)
        assert line.points.tobytes() == p.tobytes() and line.arrive.tobytes() == ways.tobytes()


def test_a_point_at_the_very_bound_of_what_may_be_left_out_stays() -> None:
    """Its distance is the bound but for the last bit, which goes by how the length of the way there is rounded."""
    c = [[-0.004218953778376302, -0.008787413926592678], [0.0014063179261254337, 0.0014200523182610128],
         [0.007031589630627169, 0.017663861192194215], [0.012656861335128906, 0.03994401269520693]]
    assert len(outlines.curved(np.array([c]), True).points) == 5


def test_the_compiled_steps_of_an_outline_are_the_sdks_own(monkeypatch) -> None:
    """What `outline_needed`, `outline_ears` and `outline_crossing` decide in the module the build made and in Python."""
    if builder.compiled("outline_ears") is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(str(builder.report()))
        pytest.skip("no compiled writer, or one built before outline_ears")
    rng, compiled, crossed = np.random.default_rng(3), builder.compiled, 0
    for case in range(80):
        n = int(rng.integers(3, 90))
        a = np.sort(rng.uniform(0, 2 * math.pi, n))
        ring = np.column_stack([np.cos(a), np.sin(a)]) * rng.uniform(.5, 2, (n, 1))
        if case % 4 == 0:
            ring = np.round(ring * 4) / 4  # corners in one place, and many on a line
        if case % 7 == 0:
            ring = ring[rng.permutation(n)]  # it crosses itself
        loops = [ring] if case % 3 else [ring, ring[::-1] * .1]
        corner = rng.random(n) < .1
        got = []
        for of in (compiled, lambda name: None):
            monkeypatch.setattr(builder, "compiled", of)
            got.append((outlines._needed(ring, corner, .05).tolist(), outlines.crossing(loops), outlines.triangles(loops).tolist()))
        assert got[0] == got[1], case
        crossed += got[0][1]
    assert 5 < crossed < 60
