"""Solids as objects: where Python says they are, against the points they are drawn by, live or not."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import meshes
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject.frame import quaternion_matrix


class _At(X._Eval):
    """An expression where every tracker holds its base."""

    def value(self, e, frame):
        if e.op == Op.Read:
            v = e.owner.node.base("value")  # a tracker
            v = v[e.owner.component] if isinstance(v, tuple) else v
            return self.value(v, frame) if isinstance(v, X.Expr) else np.float64(v)
        return super().value(e, frame)


def now(v):
    return np.array([float(_At().value(c, None)) if isinstance(c, X.Expr) else float(c) for c in np.ravel(np.asarray(v, object))])


def drawn(mob) -> np.ndarray:
    """The points the engine draws, by the node's transform as it documents it."""
    node = mob.node
    q, size, place = now(node.rotation), now(node.scale), now(node.translation)
    a = float(now(node.angle)[0])
    turn = quaternion_matrix(q) @ np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])
    return node.mesh[0].reshape(-1, 3) * size @ turn.T + place


MADE = {
    "sphere": lambda k: P.Sphere(radius=k(1.3)), "dot": lambda k: P.Dot3D((k(1), 2, 0.5)),
    "box": lambda k: P.Box(k(1), 2, k(0.5)), "cube": lambda k: P.Cube(k(1.5)), "prism": lambda k: P.Prism((3, k(2), 1)),
    "cylinder": lambda k: P.Cylinder(k(0.5), 2, direction=(1, 1, 0)), "cone": lambda k: P.Cone(0.7, k(1.2), direction=(k(0.3), 0, 1)),
    "torus": lambda k: P.Torus(1, 0.3).scale(k(1.4)), "line": lambda k: P.Line3D((0, k(1), 0), (2, 0, k(1))), "down": lambda k: P.Line3D((0, 0, k(1)), (0, 0, k(-1))),
}


def _edits(rng):
    for _ in range(4):
        kind = rng.integers(4)
        if kind == 0:
            v = rng.normal(size=3)
            yield lambda m, v=v: m.shift(v)
        elif kind == 1:
            angle, axis = rng.uniform(-3, 3), rng.normal(size=3)
            yield lambda m, a=angle, u=axis: m.rotate(a, axis=u, about_point=(0.3, -0.2, 0.1))
        elif kind == 2:
            k = rng.uniform(0.3, 2)
            yield lambda m, k=k: m.scale(k, about_point=(0, 1, 0))
        else:
            p = rng.normal(size=3)
            yield lambda m, p=p: m.move_to(p)


@pytest.mark.parametrize("name", MADE)
def test_a_live_solid_is_the_plain_one_at_that_value(name):
    """Sizes and ends that follow a tracker, through any edits, stand where the same numbers do."""
    rng = np.random.default_rng(len(name))
    for _ in range(12):
        plain, live = MADE[name](float), MADE[name](lambda v: P.ValueTracker(v).value)
        for i, edit in enumerate(_edits(rng)):
            edit(plain), edit(live)
            a, b = drawn(plain), drawn(live)
            if len(a) == len(b):
                assert np.abs(a - b).max() < 3e-3, i  # a box of points, and of the round thing they stand for
            else:  # another number of sides
                assert np.abs(a.min(0) - b.min(0)).max() < 1e-2 and np.abs(a.max(0) - b.max(0)).max() < 1e-2
            corner = now(live.get_corner((1, -1, 1)))
            assert np.abs(corner - (b[:, 0].max(), b[:, 1].min(), b[:, 2].max())).max() < 2e-3, i


@pytest.mark.parametrize("name", MADE)
def test_reads_are_of_the_points_drawn(name):
    rng = np.random.default_rng(7 + len(name))
    for _ in range(6):
        mob = MADE[name](float)
        for edit in _edits(rng):
            edit(mob)
        p = drawn(mob)
        lo, hi = p.min(0), p.max(0)
        assert np.abs(mob.get_center() - (lo + hi) / 2).max() < 1e-9
        assert np.abs(np.array([mob.width, mob.height, mob.depth]) - (hi - lo)).max() < 1e-9
        assert np.abs(mob.get_corner((1, -1, 1)) - (hi[0], lo[1], hi[2])).max() < 1e-9


def test_a_live_read_is_the_box_and_stays_short():
    r = P.ValueTracker(0.7)
    ball = P.Sphere(radius=r.value)
    for _ in range(5):
        ball.move_to((1, 2, 3)).scale(1.1).rotate(0.4, axis=P.UP)
    assert np.allclose(now(ball.get_center()), (1, 2, 3))
    assert np.allclose(now([P.Sphere(radius=r.value).width]), 1.4)
    assert np.allclose(now(P.Box(r.value, 1, 2).shift(P.UP).get_corner((1, 1, 1))), (0.35, 1.5, 1))


def test_a_line_and_an_arrow_know_their_ends():
    a, b = np.array((0.5, -1, 2)), np.array((2, 1, 1.0))
    for made in (P.Line3D(a, b), P.Arrow3D(a, b)):
        made.shift((1, 0, 0)).rotate(0.7, axis=(1, 2, 3), about_point=P.ORIGIN)
        turn = P.Line3D(a + (1, 0, 0), b + (1, 0, 0)).rotate(0.7, axis=(1, 2, 3), about_point=P.ORIGIN)
        assert np.allclose(made.get_start(), turn.get_start()) and np.allclose(made.get_end(), turn.get_end())
    assert np.allclose(P.Arrow3D(a, b).get_start(), a) and np.allclose(P.Arrow3D(a, b).get_end(), b)
    t = P.ValueTracker(2)
    live = P.Arrow3D(a, (t.value, 1, 1))
    assert np.allclose(now(live.get_end()), b) and np.allclose(now(live.get_start()), a)


def test_a_short_arrow_keeps_its_form():
    arrow = P.Arrow3D((0, 0, 0), (0, 0, 0.3))
    assert arrow.tip.depth == pytest.approx(0.15) and arrow.depth == pytest.approx(0.3)


def test_like_solids_share_a_mesh():
    many = [P.Sphere(radius=0.3 + 0.001 * i) for i in range(5)] + [P.Sphere(radius=0.3).copy()]
    assert len({id(m.node.mesh[0]) for m in many}) == 1
    scene = P.Scene()
    scene.add(*many)
    scene.wait(1)


def test_what_shows_its_far_side_draws_it():
    ball = P.Sphere()
    assert not ball.node.double_sided and not P.Sphere(opacity=1).node.double_sided and P.Sphere(opacity=0.5).node.double_sided
    assert not ball.set_opacity(1).node.double_sided and ball.set_opacity(0.4).node.double_sided
    for make in (lambda: P.Sphere(), lambda: P.Arrow3D(), lambda: P.SolidOfRevolution([(1, 0), (2, 0), (1, 1), (1, 0)])):
        faded, seen, wire = make(), make(), P.Scene()
        wire.add(faded, seen)
        wire.play(P.FadeOut(faded), seen.animate.set_opacity(0.5))
        wire.to_wire()
        assert not any(m.node.double_sided for m in faded.get_family() if hasattr(m.node, "double_sided"))
        assert all(m.node.double_sided for m in seen.get_family() if hasattr(m.node, "double_sided"))
    t = P.ValueTracker(1)
    for angle in (1, t.value):
        glass = P.SolidOfRevolution([(1, 0), (2, 0), (1, 1), (1, 0)], angle=angle, opacity=0.3)
        assert all(m.node.opacity == 0.3 and m.node.double_sided for m in glass.submobjects)


CLOSED = {**{name: lambda make=make, **kw: make(**kw) for name, make in (
    ("sphere", P.Sphere), ("dot", P.Dot3D), ("box", P.Box), ("cube", P.Cube), ("prism", P.Prism), ("cylinder", P.Cylinder), ("cone", P.Cone),
    ("torus", P.Torus), ("line", P.Line3D), ("arrow", P.Arrow3D))},
    "rounded": lambda **kw: P.Box(bevel=.1, **kw), "extrusion": lambda **kw: P.Extrusion(P.Circle(), **kw),
    "turned": lambda **kw: P.SolidOfRevolution([(1, 0), (2, 0), (1, 1), (1, 0)], **kw)}


def sides(mob) -> list:
    """What the package says of each surface of it: both sides stated, and that it shuts a space in."""
    scene = P.Scene(default_lights=False)
    scene.add(mob)
    scene.wait(1)
    composition = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    out = []
    for node in (composition.Nodes(i) for i in range(composition.NodesLength())):
        if node.KindType() == fb.NodeKind.Surface:
            surface = fb.Surface()
            surface.Init(node.Kind().Bytes, node.Kind().Pos)
            out.append((surface.DoubleSided(), surface.Closed()))
    return out


@pytest.mark.parametrize("name", CLOSED)
def test_a_closed_solid_says_so_until_its_sides_are_stated(name):
    make = CLOSED[name]
    assert set(sides(make())) == {(False, True)}
    assert set(sides(make(double_sided=True))) == {(True, False)}
    assert set(sides(make(double_sided=False))) == {(False, False)}
    assert set(sides(make(opacity=.5))) == {(True, False)}
    assert set(sides(make(opacity=.5, double_sided=False))) == {(False, False)}


def test_the_stated_sides_stay_and_what_is_open_shows_both():
    ball = P.Sphere(double_sided=False)
    assert sides(ball.copy().set_opacity(.5)) == [(False, False)]
    assert sides(P.Cone(show_base=False)) == [(True, False)] and sides(P.Cone(show_base=False, double_sided=False)) == [(False, False)]
    glass = P.ImagePaint(np.full((2, 2, 4), 100, np.uint8))
    assert sides(P.Sphere(color=glass)) == [(True, False)] and sides(P.Sphere(color=glass, double_sided=False)) == [(False, False)]
    swept = lambda **kw: P.SolidOfRevolution([(1, 0), (2, 0), (1, 1), (1, 0)], angle=P.ValueTracker(1).value, **kw)  # noqa: E731
    assert set(sides(swept())) == {(False, True)} and set(sides(swept(double_sided=False))) == {(False, False)}
    assert set(sides(P.Tetrahedron())) == {(True, False), (False, True)}, "its faces, and the balls and rods"


def test_a_side_of_a_solid_has_the_box_round_all_of_it():
    swept = P.SolidOfRevolution([(1, 0), (2, 0), (1, 1), (1, 0)], angle=P.ValueTracker(1).value)
    assert len(swept.submobjects) > 3 and {m.node.closed_box for m in swept.submobjects} == {(-2, -2, 0, 2, 2, 1)}
    tube = P.Curve3D([(0, 0, 0), (2, 0, 0), (2, 3, 0), (2, 3, 1)], thickness=.2)
    low, high = tube._points().min(0), tube._points().max(0)
    assert tube.node.shuts and not tube.node.closed_box
    scene = P.Scene()
    scene.play(P.Create(tube))
    scene.to_wire()
    parts = [tube.node, *(n for n in tube.node.children if n.type_name == "Stretch")]
    assert len(parts) > 3 and all(n.shuts and not n.double_sided for n in parts)
    for n in parts:  # in the tube's space it holds the tube, and is no larger than a turn makes it
        box = np.array(n.closed_box).reshape(2, 3)
        corners = np.array([[box[k >> a & 1][a] for a in range(3)] for k in range(8)])
        own = np.eye(3) if n is tube.node else quaternion_matrix(now(n.rotation))
        at = corners @ own.T + (0 if n is tube.node else now(n.translation))
        assert (at.min(0) <= low + 1e-9).all() and (at.max(0) >= high - 1e-9).all()
        assert np.linalg.norm(np.ptp(box, axis=0)) < 3 * np.linalg.norm(high - low)


def test_what_is_no_solid_says_what_it_did():
    corners, faces = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]
    assert sides(P.Mesh(corners, faces)) == [(False, False)] and sides(P.Mesh(corners, faces, double_sided=True)) == [(True, False)]
    assert sides(P.ParametricSurface(lambda u, v: (u, v, 0))) == [(True, False)]
    # A tube shuts a space in as a solid does.
    assert sides(P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)])) == [(False, True)]
    assert sides(P.Curve3D(lambda t: (X.cos(t), X.sin(t), t), t_range=(0, 3))) == [(False, True)]


def test_an_unchanging_surface_answers_and_a_changing_one_says_how():
    dish = P.ParametricSurface(lambda u, v: (u, v, u * u + v * v), u_range=(-1, 1), v_range=(-1, 1)).shift((0, 0, 1))
    assert np.allclose(dish.get_center(), (0, 0, 2)) and dish.depth == pytest.approx(2)
    wave = P.ParametricSurface(lambda u, v: (u, v, X.sin(u + X.time())))
    with pytest.raises(TypeError, match=r"live"):
        wave.get_center()


@pytest.mark.parametrize("make, says", [
    (lambda t: P.Sphere(radius=0), "above 0"), (lambda t: P.Box(1, 1, 1, bevel=0.6), "0.5"),
    (lambda t: P.Cylinder(1, 1, bevel=.6), "half its height, 0.5"), (lambda t: P.Cone(1, 1, bevel=.6), "at most 0.414"),
    (lambda t: P.Cone(1, 1, show_base=False, bevel=.1), "leave one"), (lambda t: P.Cylinder(t.value, 1, bevel=.1), "stretch the rounding"),
    (lambda t: P.Box(t, 1, 1, bevel=0.1), "stretch the rounding"), (lambda t: P.Torus(t), "animate its scale"),
    (lambda t: P.Cylinder(direction=(0, 0, 0)), "no direction"), (lambda t: P.Line3D(P.UP, P.UP), "one point"),
    (lambda t: P.Sphere(resolution=2), "at least 3"), (lambda t: P.Cone(height=-1), "above 0")])
def test_what_a_solid_cannot_be_is_named(make, says):
    with pytest.raises(DiagnosticError, match=says) as e:
        make(P.ValueTracker(1).value)
    assert e.value.code == "SOLID_INVALID"


def test_a_surface_drawn_on_to_its_end_is_the_surface() -> None:
    """`tests/parity/authoring` compares what `Create` leaves on screen by all but its formula, and reads this for that."""
    from palladion.three_d.coloring import grid_points

    made = P.ParametricSurface(lambda u, v: (u, v, X.sin(u) * v), u_range=(-1.3, 2.1), v_range=(0.2, 1))
    rest = grid_points(made.node)
    made._reveal(None, lambda p: p)  # its shares hold 0 and 1
    ways = [np.linspace(-1.3, 2.1, made.node.samples[0]), np.linspace(0.2, 1, made.node.samples[1])]
    grid = [(u, v) for u in ways[0] for v in ways[1]]
    assert len(grid) == len(rest)
    for (u, v), at in list(zip(grid, rest))[::97]:
        np.testing.assert_allclose(now(X.substitute(made.node.components, {0: u, 1: v})), at, atol=1e-12)


@pytest.mark.parametrize("solid, sharp, less", [
    (P.Cylinder(1, 2, bevel=.2), 2 * math.pi, 2 * math.pi - 6.18013), (P.Cylinder(1, 2, bevel=1), 2 * math.pi, 2 * math.pi / 3),
    (P.Cone(1, 2, bevel=.1), 2 * math.pi / 3, None), (P.Cone(1, 2, bevel=(math.sqrt(5) - 1) / 2), 2 * math.pi / 3, None)])
def test_a_rounded_rim_is_smooth_and_closed(solid, sharp, less) -> None:
    p, t, n = (a.reshape(-1, 3) for a in solid.node.mesh)
    assert meshes.closed(p, t) and np.allclose(np.linalg.norm(n, axis=1), 1)
    taken = sharp - meshes.volume(p, t)
    assert taken > 0 and (less is None or taken == pytest.approx(less, abs=.006))
    corners = p[t]
    flat = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    flat /= np.linalg.norm(flat, axis=1)[:, None]
    assert np.einsum("ni,nji->nj", flat, n[t]).min() > (.99 if isinstance(solid, P.Cylinder) else .98)
    assert solid.width == pytest.approx(np.ptp(p[:, 0]), abs=1e-3) and solid.node.uvs.min() >= 0 and solid.node.uvs.max() <= 1
