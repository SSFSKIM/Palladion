"""Curves in space: how near the tube is to its curve, that it is closed and faces outwards, and drawing it on."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import is_expr
from palladion.three_d import tubes
from palladion.three_d.coloring import grid_points

from .test_axes import _Now


def skin(p, t, n, open_=False) -> None:
    """Every edge between two triangles that run it opposite ways, every normal on its triangles' side."""
    _, w = np.unique((p / 1e-7).round(), axis=0, return_inverse=True)
    w = w.reshape(-1)[t]
    edges = np.vstack([w[:, [0, 1]], w[:, [1, 2]], w[:, [2, 0]]])
    k = edges.max() + 1
    if not open_:
        assert (np.sort(edges[:, 0] * k + edges[:, 1]) == np.sort(edges[:, 1] * k + edges[:, 0])).all()
    face = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    face /= np.linalg.norm(face, axis=1, keepdims=True)
    assert (n[t].sum(1) * face).sum(1).min() > 0


def helix(a):
    return np.stack([np.cos(a), np.sin(a), a / 4], -1)


def test_a_tube_is_closed_and_as_thick_as_said():
    p, t, n = tubes.tube(helix(np.linspace(0, 12, 400)), 0.1, 24)
    skin(p, t, n)
    near = helix(np.linspace(0, 12, 20001))
    far = np.array([np.linalg.norm(near - q, axis=1).min() for q in p[::37]])
    assert far.max() < 0.1001 and np.percentile(far, 5) > 0.098


@pytest.mark.parametrize("closed", [False, True])
def test_corners_stay_round(closed):
    corners = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0), (1, 1, 1), (0.9, 0.9, 0.2), (0, 1, 0.5)], float)
    p, t, n = tubes.tube(corners, 0.05, 24, closed)
    assert np.allclose(np.linalg.norm(n, axis=1), 1)
    ends = np.vstack([corners, corners[:1]]) if closed else corners
    line = np.vstack([a + np.linspace(0, 1, 2000)[:, None] * (b - a) for a, b in zip(ends, ends[1:])])
    assert max(np.linalg.norm(line - q, axis=1).min() for q in p[::7]) < 0.0501
    for before, corner, after in zip(corners, corners[1:], corners[2:]):  # the outside of a corner is a ball's
        out = 2 * corner - before - after
        tip = corner + 0.05 * out / np.linalg.norm(out)
        assert np.linalg.norm(p - tip, axis=1).min() < 0.01


@pytest.mark.parametrize("closed", [False, True])
def test_no_part_of_a_tube_stands_within_another_at_a_corner(closed):
    corners = np.array([(0, 0, 0), (2, 0, 0), (2, 2, 0), (1, 2, 1), (-1, 1, 1)], float)
    p, t, n = tubes.tube(corners, 0.1, 32, closed)
    ends = np.vstack([corners, corners[:1]]) if closed else corners
    gone = np.full(len(p), np.inf)
    for a, b in zip(ends, ends[1:]):
        s = np.clip((p - a) @ (b - a) / ((b - a) @ (b - a)), 0, 1)
        gone = np.minimum(gone, np.linalg.norm(p - a - s[:, None] * (b - a), axis=1))
    assert gone.min() > 0.1 - 1e-9
    volume = (np.cross(p[t[:, 0]], p[t[:, 1]]) * p[t[:, 2]]).sum() / 6
    assert volume > 0
    face = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    assert ((n[t].sum(1) * face).sum(1) > -1e-9).all()


def test_the_smooth_curve_through_points():
    a = np.linspace(0, 2 * math.pi, 24, endpoint=False)
    ring, at = tubes.bent(np.stack([np.cos(a), np.sin(a), 0 * a], -1), True, 1e-4)
    assert np.abs(np.linalg.norm(ring, axis=1) - 1).max() < 2e-4 and len(ring) > 60 and at[-1] < 24
    square = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0)], float)
    assert np.allclose(tubes.bent(square, False, 1e-4)[0], square)
    straight = P.Curve3D([(0, 0, 0), (1, 0.1, 0), (2, 0, 0)], smooth=False, thickness=.02)
    assert len(straight._line[0]) == 3


def test_stretches_make_the_same_tube():
    line, _ = tubes.bent(helix(np.linspace(0, 6, 40)) * (1, 1, 2), False, 1e-4)
    start, rest, pieces = tubes.stretches(line, 0.05, 24)
    skin(*start, open_=True)
    skin(*rest, open_=True)
    assert len(rest[0]) + len(start[0]) == len(tubes.tube(line, 0.05, 24)[0]) + 25
    whole = tubes.tube(line, 0.05, 24)[0]
    points = np.vstack([start[0], *(s.shape[0] @ s.turn.T + s.place for s in pieces)])
    for q in whole[::53]:
        assert np.linalg.norm(points - q, axis=1).min() < 1e-9
    assert [s.first for s in pieces[1:]] == [s.last for s in pieces[:-1]] and pieces[-1].last == len(line) - 1
    for s in pieces:
        skin(*s.shape, open_=True)
        assert s.shape[0][:, 2].min() > -0.03


def test_a_stretch_that_is_half_drawn_lies_on_its_curve():
    # A wide arc and a line that turns sideways between far points: drawn on, a piece is as short along z as it has come.
    arc = 3 * np.stack([np.sin(np.linspace(0, 2, 60)), np.cos(np.linspace(0, 2, 60)), 0 * np.linspace(0, 2, 60)], 1)
    _, _, pieces = tubes.stretches(arc, 0.007, 12)
    assert 10 < len(pieces) < 60
    for s in pieces:
        for part in (0.1, 0.5, 0.9):
            line = s.shape[0].reshape(-1, 3)[:-1] * (1, 1, part) @ s.turn.T + s.place
            away = np.abs(np.linalg.norm(line, axis=1) - 3)
            assert away.max() < 0.007 + 0.6 / 270, (s.first, part)
    straight = np.linspace((0, 0, 0), (4, 1, 0), 50)
    assert len(tubes.stretches(straight, 0.007, 12)[2]) == 1


def test_how_many_stretches_does_not_follow_a_curve_s_size():
    helix_of = lambda turns, size: tubes.bent(size * np.stack([np.cos(t := np.linspace(0, turns * math.tau, 60 * turns)), np.sin(t), t / 20], 1),  # noqa: E731
                                              False, 1e-4 * size)[0]
    counts = [len(tubes.stretches(helix_of(3, size), 0.01 * size, 6)[2]) for size in (8, 100, 1000)]
    assert counts[1] == counts[2] <= counts[0] < 400, counts
    far = np.linspace((0, 0, 0), (9000, 100, 0), 50_000)
    assert len(tubes.stretches(far, 1, 6)[2]) == 1
    # Of very many corners a piece takes several together, and the pieces still end in one another.
    rng = np.random.default_rng(1)
    walk = np.cumsum(rng.normal(size=(3000, 3)), 0)
    pieces = tubes.stretches(walk, 0.02, 6)[2]
    assert 200 < len(pieces) <= 600
    assert [s.first for s in pieces[1:]] == [s.last for s in pieces[:-1]] and pieces[-1].last == 2999
    assert all(np.isfinite(s.turn).all() and s.first < s.last for s in pieces)


def surface(curve, values=()) -> np.ndarray:
    """The points of a formula's tube, by the values its trackers are given."""
    node = curve.node
    swap = {id(t.node): v for t, v in values}

    def leaf(e):
        if e.op != X.Op.Read:
            return None
        v = swap.get(id(e.owner.node))
        return X.const(float(_Now().value(e, None) if v is None else v))

    return grid_points(node, X.replace_leaves(node.components, leaf))


@pytest.mark.parametrize("curve", [
    lambda t: (X.cos(t), X.sin(t), t / 4), lambda t: (t, 0, X.sqrt(t)), lambda t: (0, 0, -t), lambda t: (t, t * t, X.sin(3 * t)),
    lambda t: (X.sin(t) + 2 * X.sin(2 * t), X.cos(t) - 2 * X.cos(2 * t), -X.sin(3 * t))])
def test_a_function_s_tube(curve):
    made = P.Curve3D(curve, t_range=(0, 5), thickness=0.05)
    p = made._points()
    nu, nv = made.node.samples
    assert len(p) == nu * nv
    line = np.array([[float(c) for c in curve(float(t))] for t in np.linspace(0, 5, 20001)])
    far = np.array([np.linalg.norm(line - q, axis=1).min() for q in p[nv * 3:(nu - 3) * nv:29]])
    assert far.max() < 0.0506 and far.min() > 0.047
    grid = p.reshape(nu, nv, 3)
    step = np.linalg.norm(np.diff(grid, axis=0), axis=2)[3:-3]
    along = np.linalg.norm(np.diff(grid.mean(1), axis=0), axis=1)[3:-3]
    assert (step.max(1) - along).max() < 0.06  # its rings do not spin against each other
    u, v = (np.diff(grid, axis=0)[:, :-1], np.diff(grid, axis=1)[:-1])
    out = grid[:-1, :-1] - grid[:-1, :-1].mean(1, keepdims=True)
    assert ((np.cross(u, v) * out).sum(2)[3:-3] > 0).all()


def test_a_function_that_follows_a_value_and_one_that_needs_numbers():
    k = P.ValueTracker(1)
    live = P.Curve3D(lambda t: (t, 0, k.value * t), t_range=(0, 1), thickness=0.01)
    top = surface(live, [(k, 3.0)])[:, 2].max()
    assert 3 < top < 3.02
    with pytest.raises(TypeError, match="live"):
        live.get_center()
    plain = P.Curve3D(lambda t: (math.cos(t), math.sin(t), 0), t_range=(0, math.pi), thickness=.02)
    assert plain.node.mesh is not None and np.allclose(plain.width, 2.04, atol=0.01)
    grown = P.Curve3D(lambda t: (t, 0, 0), t_range=(0, k.value), thickness=.02)
    assert np.allclose(surface(grown, [(k, 2.0)])[:, 0].max(), 2.02, atol=0.01)


def test_drawing_on():
    made = P.Curve3D(lambda t: (t, X.sin(t), 0), t_range=(0, 4), thickness=.02)
    box = made.width
    points = P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0), (2, 1, 0)], thickness=0.1)
    scene = P.Scene(fps=10)
    scene.play(P.Create(made), P.Create(points), P.Create(P.Line3D((0, 0, 0), (0, 0, 2))), P.Create(P.Arrow3D()),
               P.Create(P.ParametricSurface(lambda u, v: (u, v, u * v))), P.Create(P.ThreeDAxes()))
    wire = scene.to_wire()
    assert scene.to_wire() == wire
    assert made.width == box and np.allclose(points.width, 2.2)
    first, last = made._shares
    half = surface(made, [(first, 0.0), (last, 0.5)])
    assert np.allclose(half[:, 0].max(), 2.02, atol=0.02)
    assert len(points._stretches) == 3 and [round(b, 6) for _, b, _ in points._stretches] == [0.333333, 0.666667, 1]


def test_a_tube_has_what_lies_over_a_solid_and_has_it_as_it_is_drawn_on():
    scarf = P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)], color=P.RED, sheen=.8, sheen_roughness=.4)  # no word of a tube needed
    assert scarf.sheen_roughness == .4 and np.allclose(scarf.node.base("sheen"), .8)
    plain = P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)], thickness=.1)
    scene = P.Scene(fps=10)
    scene.play(P.Create(scarf), P.Create(plain))
    scene.play(plain.animate.set(coat=1, sheen="#ff0000"))
    scene.to_wire()
    parts = [m[-1] for m in scarf._stretches] + [scarf._rest]
    assert parts and all(is_expr(p.base("sheen")[0]) and is_expr(p.base("sheen_roughness")) for p in parts)
    for part in [plain._rest, *(p for _, _, p in plain._stretches)]:
        for name in ("coat", "sheen"):
            value = part.base(name) if name == "coat" else part.base(name)[0]
            assert is_expr(value) and value.owner.node is plain.node and value.owner.property == plain.node.read(name).owner.property
    with pytest.raises(TypeError, match="'shine'"):
        P.Curve3D([(0, 0, 0), (1, 0, 0)], shine=1)


def test_a_closed_solid_is_not_drawn_on():
    scene = P.Scene()
    scene.play(P.Create(P.Sphere()))
    with pytest.raises(NotImplementedError, match="GrowFromCenter"):
        scene.to_wire()


@pytest.mark.parametrize("make, says", [
    (lambda: P.Curve3D([(0, 0, 0)]), "two points"), (lambda: P.Curve3D([(0, 0, 0), (1, 0, 0)], closed=True), "three points"),
    (lambda: P.Curve3D(lambda t: (t, 0, X.log(t))), "no finite value at 0"), (lambda: P.Curve3D(lambda t: (t, 0, 0), t_range=(1, 1)), "different"),
    (lambda: P.Curve3D([(0, 0, 0), (math.nan, 0, 0)]), "point 1"), (lambda: P.Curve3D(lambda t: (t, 0, 0), thickness=0), "above 0")])
def test_what_it_cannot_be_is_named(make, says):
    with pytest.raises(DiagnosticError, match=says):
        make()


def test_a_tube_says_how_far_along_and_how_far_round_each_point_lies():
    line = np.array([(0, 0, 0), (1, 0, 0), (1, 3, 0)], float)
    tube = tubes.tube(line, 0.1, 24)
    p, uv = np.asarray(tube[0]), tube.uvs.reshape(-1, 2)
    assert (uv.min(), uv.max()) == (0, 1)
    whole = 4.2  # with its two round ends
    second = (p[:, 1] > .2) & (p[:, 1] < 3)
    assert np.allclose(uv[second, 0], (0.1 + 1 + p[second, 1]) / whole)
    a, b, c = (p[tube[1][:, k]] for k in range(3))
    ua, ub, uc = (uv[tube[1][:, k]] for k in range(3))
    # Seen from outside u and v lie as x and y do.
    (x, y), (z, w) = (ub - ua).T, (uc - ua).T
    side = x * w - y * z
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    assert (side[area > 1e-6] >= -1e-15).all() and (side > 0).mean() > .6  # those of a corner turn on the spot
    # Drawn on in pieces, each says where it lies on the whole.
    start, rest, pieces = tubes.stretches(line, 0.1, 24)
    assert start.uvs.reshape(-1, 2)[:, 0].max() == rest.uvs.reshape(-1, 2)[:, 0].min() == 0.1 / whole
    assert np.isclose(pieces[-1].shape.uvs.reshape(-1, 2)[:, 0].min(), 1.1 / whole)


def test_v_comes_round_on_a_closed_tube_that_turns():
    t = np.linspace(0, 2 * np.pi, 200, endpoint=False)
    knot = np.stack([np.sin(t) + 2 * np.sin(2 * t), np.cos(t) - 2 * np.cos(2 * t), -np.sin(3 * t)], -1)
    tube = tubes.tube(knot, 0.1, 24, True)
    p, uv = np.asarray(tube[0]).reshape(-1, 25, 3), tube.uvs.reshape(-1, 25, 2)
    assert uv[0, 0, 0] == 0 and uv[-1, 0, 0] == 1
    for j in range(24):
        k = int(np.argmin(np.linalg.norm(p[0, :24] - p[-1, j], axis=1)))
        assert np.isclose((uv[-1, j, 1] - uv[0, k, 1] + .5) % 1, .5)


def test_a_curve_wears_an_image_and_is_drawn_on_in_it():
    red = P.ImagePaint(np.full((4, 4, 3), (200, 30, 30), np.uint8))
    through = P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)], color=red)
    with pytest.raises(Exception, match="thickness=.1"):
        P.Curve3D([(0, 0, 0), (1, 0, 0)], .2)
    for curve in (through, P.Curve3D(lambda t: (t, t * t, 0), color=red, roughness=.2), P.Line3D(color=red)):
        assert [m.kind for m in curve.node.maps] == ["color"]
    through._in_stretches()
    assert all(part.maps == through.node.maps and part.uvs is not None for part in through.node.children if part.KIND == through.node.KIND)


def test_drawing_on_a_shader_tube_does_not_add_an_incompatible_layer():
    from palladion.shader.tests.test_materials import marble

    wire = P.Curve3D([(0, 0, 0), (1, 0, 0)], thickness=.1, material=marble())
    scene = P.Scene()
    scene.play(P.Create(wire))
    scene.to_wire()
    for part in [wire._rest, *(p for _, _, p in wire._stretches)]:
        assert part.shader is not None and not {"coat", "coat_roughness", "sheen", "sheen_roughness"}.intersection(part.stated_properties())
