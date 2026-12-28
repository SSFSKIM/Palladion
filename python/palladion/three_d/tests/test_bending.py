"""`bent_by`: what a script says of a thing that bends, and what the package then holds of each surface, copy and rider in it."""

from __future__ import annotations

import math
import os
import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import Group, Light, Node, Surface
from palladion.core import scene as core_scene
from palladion.core.lighting import _Start
from palladion.core.meshes import divided
from palladion.core.tables import Copies
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import bending

X = P.expr
AT = np.array([(0., 0, 0), (1, 2, .5), (-2, 0, 1)])


class At(_Start):
    """The value of what is written at a moment, clips left out: each surface and rider where the authored values have it."""

    def __init__(self, t: float = 0.0, place=None, row=None):
        super().__init__()
        self.t, self.at, self.row = t, place, row

    def value(self, e, frame):
        if e.op == Op.Time:
            return np.float64(self.t)
        if e.op == Op.Param and self.at is not None:
            return np.float64(self.at[e.index])
        if e.op == Op.Column:
            table, c = e.owner.table, e.owner.table.columns[e.owner.column]
            return np.float64(c.values[self.row, e.owner.component]) if c.values is not None else \
                At(self.t, (self.row, self.row, 0), self.row).at_start(c.formula[e.owner.component])
        if e.op == Op.Read and e.owner.channel == "world":
            return self.world(e.owner.node, e.owner.frame)[e.owner.component % 4, e.owner.component // 4]
        return super().value(e, frame)

    def world(self, n, top=None):
        out = np.eye(4)
        while n is not None and n is not top:
            out = self.placed(n) @ out
            n = n.parent
        return out


def written(scene, monkeypatch) -> list[Node]:
    """The nodes of the tree that the wire is written from."""
    kept: list = []

    def keep(self, **_):
        stack = [self.root]
        while stack:
            kept.append(stack.pop())
            stack.extend(kept[-1].children)
        raise KeyboardInterrupt

    with monkeypatch.context() as m:
        m.setattr(core_scene.Scene, "to_wire", keep)
        m.setattr(core_scene.Scene, "_restore", lambda self, saved: None)
        with pytest.raises(KeyboardInterrupt):
            scene.to_wire()
    return kept


def bent(n, p, t: float = 0.0) -> np.ndarray:
    """Where what is at `p` in the space of `n` goes in the scene."""
    to = [At(t, p).at_start(e) for e in n.bend] if n.bend else p
    return (At(t).world(n) @ [*to, 1])[:3]


def surface(nodes, name: str):
    return next(n for n in nodes if isinstance(n, Surface) and n.type_name == name)


def wave(x, y, z):
    return x, y + .1 * z, z + .4 * X.sin(1.2 * x - 3 * X.time())


def by_hand(p, t: float = 0.0):
    x, y, z = p
    return np.array([x, y + .1 * z, z + .4 * math.sin(1.2 * x - 3 * t)])


def test_each_surface_goes_where_the_map_says_in_the_scenes_coordinates(monkeypatch) -> None:
    scene = P.Scene()
    box = P.Box(2, 1, .5).rotate(.4, P.RIGHT).move_to((1, 2, .3))
    sheet = P.ParametricSurface(lambda u, v: (u, v, u * v), u_range=(-1, 1), v_range=(-1, 1)).shift(P.LEFT)
    town = P.Group(box, P.Group(sheet))
    town.bent_by(wave)
    scene.add(town)
    nodes = written(scene, monkeypatch)
    for name in ("Box", "ParametricSurface"):
        n = surface(nodes, name)
        for p in ((.2, -.3, .4), (0, 0, 0)):
            for t in (0, .7):
                before = (At().world(n) @ [*p, 1])[:3]
                assert np.allclose(bent(n, p, t), by_hand(before, t), atol=1e-9)
    assert surface(nodes, "ParametricSurface").shape is None and surface(nodes, "Box").shape is not None


def test_a_bending_goes_along_with_what_is_moved_afterwards(monkeypatch) -> None:
    for alone in (False, True):
        scene = P.Scene()
        box = P.Box(2, 1, .5).move_to((1, 2, .3))
        town = box if alone else P.Group(box)
        at = (.2, -.3, .4)
        n = box.node
        before = (At().world(n) @ [*at, 1])[:3]
        town.bent_by(wave)
        town.rotate(.5, P.OUT, about_point=P.ORIGIN).shift((0, 3, 1))
        scene.add(town)
        c, s = math.cos(.5), math.sin(.5)
        there = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) @ by_hand(before) + (0, 3, 1)
        assert np.allclose(bent(surface(written(scene, monkeypatch), "Box"), at), there, atol=1e-9), alone


def test_the_part_first_then_the_whole_line_after_line(monkeypatch) -> None:
    scene = P.Scene()
    inner = P.Group(P.Box(1, 1, 1).shift(P.RIGHT))
    outer = P.Group(inner)
    outer.bent_by(lambda x, y, z: (2 * x, y, z))
    outer.bent_by(lambda x, y, z: (x, y, z + x))
    inner.bent_by(lambda x, y, z: (x + 1, y, z))
    scene.add(outer)
    n = surface(written(scene, monkeypatch), "Box")
    assert np.allclose(bent(n, (.5, 0, 0)), (5, 0, 5))  # 1.5, then 2.5, then 5


def test_straight_again_and_bit_by_bit(monkeypatch) -> None:
    scene = P.Scene()
    box = P.Box(1, 1, 1)
    town = P.Group(box)
    scene.add(town)
    scene.play(town.animate.bent_by(wave), run_time=1)
    town.bent_by(None)
    scene.wait(1)
    nodes = written(scene, monkeypatch)
    n = surface(nodes, "Box")
    assert np.allclose(bent(n, (.2, .3, .4)), (.2, .3, .4))  # before the play
    shares = [m for m in nodes if m.type_name == "Tracker" and m.clips("value")]
    assert len(shares) == 1 and len(shares[0].clips("value")) == 2
    share, = shares
    for c in share.clips():
        share.drop_clip(c)
    share.value = (.5, 0)
    assert np.allclose(bent(n, (.2, .3, .4), .3), (np.array((.2, .3, .4)) + by_hand((.2, .3, .4), .3)) / 2)


def test_what_is_never_bent_costs_nothing(monkeypatch) -> None:
    scene = P.Scene()
    town = P.Group(P.Box(1, 1, 1))
    town.bent_by(wave)
    town.bent_by(None)
    scene.add(town)
    n = surface(written(scene, monkeypatch), "Box")
    assert n.bend == () and n.shape is None


def test_riders_keep_their_shape_and_turn_with_the_ground(monkeypatch) -> None:
    turn = lambda x, y, z: (x * X.cos(x) - z * X.sin(x), y, x * X.sin(x) + z * X.cos(x))  # noqa: E731
    scene = P.Scene()
    tower = P.Group(P.Box(.2, .2, 1).move_to((1, 0, .5)), P.Sphere(radius=.2).move_to((1, 0, 1.2)))
    lamp = P.Mobject(Light(kind="rectangle", size=(.2, .2)))
    lamp.shift((0, 0, 2))
    town = P.Group(P.Box(3, 3, .1), tower, lamp)
    town.bent_by(turn, stiff=tower)
    scene.add(town)
    nodes = written(scene, monkeypatch)
    ones = [next(n for n in nodes if n is m.node) for m in (*tower, lamp)]
    for n in ones:
        assert isinstance(n.parent, Group) and not getattr(n, "bend", ())
        W = At().placed(n.parent)
        assert np.allclose(W[:3, :3] @ W[:3, :3].T, np.eye(3), atol=1e-6) and np.linalg.det(W[:3, :3]) > 0
    assert np.allclose(At().placed(ones[0].parent), At().placed(ones[1].parent), atol=1e-9)  # one piece
    # At x = 0 this map turns by nothing and leaves the lamp's place, but leans it by its slope: x to z, by how far up it is.
    assert np.allclose(At().world(ones[2])[:3, 3], (0, 0, 2), atol=1e-9)
    held = np.array((1, 0, (.5 + 1.2) / 2))
    x, y, z = held
    to = (x * math.cos(x) - z * math.sin(x), y, x * math.sin(x) + z * math.cos(x))
    assert np.allclose((At().placed(ones[0].parent) @ [*held, 1])[:3], to, atol=1e-6)


def test_copies_ride_by_their_places_and_turns(monkeypatch) -> None:
    scene = P.Scene()
    at = np.array([(0., 0, 0), (1, 2, .5), (-2, 0, 1)])
    turns = P.turn(np.array([0, .5, 1.]), P.UP)
    trees = P.Copies(P.Cone(.1, .4), P.Rows(place=at, turn=turns)).shift(P.RIGHT)
    wood = P.Group(trees)
    k = .3
    wood.bent_by(lambda x, y, z: (x * X.cos(k) + z * X.sin(k), y, z * X.cos(k) - x * X.sin(k)))  # a turn, which it is to find again
    scene.add(wood)
    n = next(n for n in written(scene, monkeypatch) if isinstance(n, Copies))
    columns = {c.name: c for c in n.table.columns}
    assert columns["place"].values is not None and n.by["place"] != "place"
    q = P.turn(k, P.UP)
    for row in range(3):
        value = lambda word: np.array([At(row=row).at_start(e) for e in columns[n.by[word]].formula])  # noqa: E731, B023
        x, y, z = at[row] + (1, 0, 0)
        there = np.array((x * math.cos(k) + z * math.sin(k), y, z * math.cos(k) - x * math.sin(k)))
        assert np.allclose(value("place") + (1, 0, 0), there, atol=1e-9)
        want = P.turn(k + [0, .5, 1.][row], P.UP)
        assert min(np.abs(value("turn") - want).max(), np.abs(value("turn") + want).max()) < 1e-6, q


def test_one_copy_is_seen_where_it_has_gone(monkeypatch) -> None:
    """By a field, though two are made of the same rows; also where it is asked before the line that bends it."""
    scene = P.Scene()
    rows = P.Rows(place=np.array([(0., 0, 0), (1, 2, .5)]))
    one, other, still = (P.Copies(P.Cone(.1, .4), rows) for _ in range(3))
    balls = [scene.camera.label(P.Square(side_length=.1), at=f[1]) for f in (one, other, still)]
    a, b = P.Group(one), P.Group(other)
    a.bent_by(lambda x, y, z: (x, y, z + 3))
    b.bent_by(lambda x, y, z: (x, y, z + 5))
    there = [scene.camera.label(P.Square(side_length=.1), at=(1, 2, .5 + up)) for up in (3, 5, 0)]
    dot = P.Sphere(radius=.1)
    dot.always.move_to(one[1].get_center())
    scene.add(a, b, still, *balls, *there, dot)
    nodes = written(scene, monkeypatch)
    assert not any(e.op == Op.Column for n in nodes for v in n.stated_properties().values() if isinstance(v, tuple) for e in bending._reads(v))
    place = lambda h: [float(At().at_start(X.lift(v))) for v in h.node.stated_properties()["translation"]]  # noqa: E731
    assert np.allclose(place(dot), (1, 2, 3.5))
    for ball, at in zip(balls, there, strict=True):
        assert np.allclose(place(ball), place(at), atol=1e-9)


def test_a_copy_that_nothing_bends_is_read_as_before() -> None:
    P.Group(P.Box(1, 1, 1)).bent_by(wave)
    field = P.Copies(P.Cone(.1, .4), P.Rows(place=np.array([(1., 2, 3)])))
    assert [float(At().at_start(X.lift(v))) for v in field[0].get_center()] == [1, 2, 3]
    bare = P.Copies(P.Cone(.1, .4), P.Rows(size=[1., 2.]))
    P.Group(bare).bent_by(wave)
    assert all(isinstance(v, X.Expr) for v in bare[1].get_center())  # rows that say no place are at the origin, which is bent too


def test_what_is_copied_may_be_a_bent_group(monkeypatch) -> None:
    scene = P.Scene()
    thing = P.Group(P.Box(.2, .2, 1), P.Sphere(radius=.2))
    thing.bent_by(lambda x, y, z: (x + z * z, y, z))
    scene.add(P.Copies(thing, P.Rows(place=AT)))
    n = next(n for n in written(scene, monkeypatch) if isinstance(n, Copies))
    assert len([c for c in n.children if any(isinstance(m, Surface) for m in bending._below(c))]) == len(n.children) == 1
    assert sum(bool(getattr(m, "bend", ())) for m in bending._below(n)) == 2


def test_what_lies_on_a_thing_keeps_its_own_bend(monkeypatch):
    scene = P.Scene()
    host = P.Box(3, 3, .1).bent_by(wave)
    rows = P.Rows.on(host, 2, lean=[.25, .5])
    blade = P.Mesh([(0, 0, 0), (.2, .1, .4), (.1, 0, 0)], [(0, 1, 2)])
    scene.add(host, P.Copies(lambda r: blade.bent_by(lambda x, y, z: (x + r.lean * z, y, z)), rows))
    shape = surface(written(scene, monkeypatch), "Mesh")
    for k in range(2):
        now = At(.3, (.2, .1, .4), k)
        assert [now.at_start(e) for e in shape.bend] == pytest.approx((.3 + .1 * k, .1, .4))


def _copied(monkeypatch, at, faces, many: int) -> int:
    """How many triangles a mesh is cut into that is copied for so many rows and bends by them."""
    scene = P.Scene()
    blade = P.Mesh(at, faces)
    rows = P.Rows(place=np.zeros((many, 3)), lean=np.linspace(0, 1, many))
    scene.add(P.Copies(lambda r: blade.copy().bent_by(lambda x, y, z: (x + r.lean * z * z, y, z)), rows))
    return len(next(n for n in written(scene, monkeypatch) if isinstance(n, Surface)).shape.constant.indices)


@pytest.mark.parametrize("many, edges", [(5, 64), (4000, 16), (100000, 16)])
def test_copies_that_bend_by_their_rows_are_few_triangles_together(monkeypatch, many, edges) -> None:
    at, faces = np.array([(0, 0, 0), (.3, 0, 0), (0, 0, .4)]), np.array([(0, 1, 2)])
    assert _copied(monkeypatch, at, faces, many) == len(divided(at, faces, [], .5 / edges)[1])


def test_of_very_many_copies_the_mesh_stays_as_its_author_divided_it(monkeypatch) -> None:
    up = np.linspace(0, 1, 7)
    at = np.concatenate([np.c_[-.02 * np.ones(7), 0 * up, up], np.c_[.02 * np.ones(7), 0 * up, up]])
    faces = np.array([t for k in range(6) for t in ((k, k + 7, k + 8), (k, k + 8, k + 1))])
    assert _copied(monkeypatch, at, faces, 60000) == 12
    assert _copied(monkeypatch, at, faces, 4000) > 60


def test_each_thing_is_cut_as_fine_as_its_own_bend_asks(monkeypatch) -> None:
    scene = P.Scene()
    near, far = P.Group(P.Box(1, 1, 1)), P.Group(P.Box(1, 1, 1).shift(100 * P.RIGHT))
    for g in (near, far):
        g.bent_by(lambda x, y, z: (x, y, z + x * x))
    scene.add(near, far)
    assert all(len(n.shape.constant.indices) > 1000 for n in written(scene, monkeypatch) if isinstance(n, Surface))


def test_the_turn_of_a_slope() -> None:
    rng = np.random.default_rng(1)
    for i in range(40):
        q = rng.normal(size=4)
        q /= np.linalg.norm(q)
        R = np.array([[float(v) for v in r] for r in bending._matrix(tuple(q))])
        S = rng.normal(size=(3, 3)) * .3
        S = np.eye(3) + (S + S.T) / 2
        if np.linalg.eigvalsh(S).min() < .2:
            continue
        got = np.array([float(X.lift(v)) for v in bending.turned([tuple(c) for c in (R @ S).T])])
        assert min(np.abs(got - q).max(), np.abs(got + q).max()) < 3e-4  # a hundredth of a pixel on what is 40 across
    # What leaves z out, turns it over, or takes everything away: no turn. What lays x and y into one: as far to the one as to the other.
    for z in (0., -1.):
        assert np.allclose([float(X.lift(v)) for v in bending.turned([(1., 0., 0.), (0., 1., 0.), (0., 0., z)])], (0, 0, 0, 1), atol=1e-6)
    assert np.allclose([float(X.lift(v)) for v in bending.turned([(0., 0., 0.)] * 3)], (0, 0, 0, 1))
    one = [float(X.lift(v)) for v in bending.turned([(1., 0., 0.), (1., 0., 0.), (0., 0., 1.)])]
    assert np.allclose(one, (0, 0, -math.sin(math.pi / 8), math.cos(math.pi / 8)), atol=1e-4)


def test_who_looks_at_a_bent_thing_sees_it_where_it_is(monkeypatch) -> None:
    scene = P.Scene()
    ball = P.Sphere(radius=.5).move_to((1, 0, 0))
    town = P.Group(ball)
    town.bent_by(lambda x, y, z: (x, y, z + 3))
    follower = P.Sphere(radius=.1)
    follower.always.move_to(ball)
    within = P.Sphere(radius=.1)
    within.always.move_to(ball)
    town.add(within)
    scene.add(town, follower)
    nodes = written(scene, monkeypatch)
    outside, inside = (next(n for n in nodes if n is m.node) for m in (follower, within))
    asked = lambda n: {e.owner.node for e in bending._reads(n.stated_properties()["translation"])}  # noqa: E731
    assert asked(outside) == {ball.node}  # the engine's box is the bent ball's
    (twin,) = asked(inside)  # which is bent afterwards itself, so it goes by the ball at rest
    assert twin is not ball.node and np.allclose(At().world(twin), At().world(ball.node))
    shape, = twin.children
    assert np.array_equal(shape.mesh[0], ball.node.mesh[0]) and not shape.bend and shape.shape is None
    assert twin.parent.base("visible") == 0


def test_a_rod_between_two_that_bend_with_it(monkeypatch) -> None:
    scene = P.Scene()
    a, b = P.Sphere(radius=.2), P.Sphere(radius=.2).shift(2 * P.RIGHT)
    whole = P.Group(a, b, P.Line3D(a.live.get_center(), b.live.get_center()))
    scene.add(whole)
    scene.play(b.animate.shift(P.UP), run_time=1)
    whole.bent_by(wave)
    nodes = written(scene, monkeypatch)
    rod = next(n for n in nodes if n is whole[2].node)
    asked = {e.owner.node for v in rod.stated_properties().values() for e in bending._reads(v)}
    assert asked and not asked & {a.node, b.node}


def test_a_mesh_is_cut_finer_without_gaps() -> None:
    scene_box = P.Box(1, 1, 1).node.mesh
    points, tri = scene_box[0].reshape(-1, 3), scene_box[1].reshape(-1, 3)
    p, t, (n,) = divided(points, tri, [scene_box[2].reshape(-1, 3)], .13)
    edge = np.linalg.norm(p[t] - p[np.roll(t, 1, 1)], axis=2)
    assert edge.max() <= .13 and len(t) > 500
    area = lambda p, t: np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1).sum() / 2  # noqa: E731
    assert area(p, t) == pytest.approx(area(points, tri))
    turned = lambda p, t: np.einsum("ij,ij->", np.cross(p[t[:, 1]], p[t[:, 2]]), p[t[:, 0]]) / 6  # noqa: E731
    assert turned(p, t) == pytest.approx(turned(points, tri))
    _, name = np.unique(p.round(12), axis=0, return_inverse=True)  # every side of a triangle has another on it, the other way
    ends = np.concatenate([name.reshape(-1)[t[:, [i, (i + 1) % 3]]] for i in range(3)])
    assert {tuple(e) for e in ends} == {tuple(e[::-1]) for e in ends}
    assert np.allclose(np.linalg.norm(n, axis=1), 1)
    same = divided(points, tri, [None], 99.)
    assert np.array_equal(same[1], tri) and same[2] == [None]


def test_what_is_wrong_is_said() -> None:
    town = P.Group(P.Box(1, 1, 1))
    with pytest.raises(TypeError, match="give it a function"):
        town.bent_by(3)
    with pytest.raises(ValueError, match="gives 2 numbers"):
        town.bent_by(lambda x, y, z: (x, y))
    with pytest.raises(ValueError, match="is no part of"):
        town.bent_by(wave, stiff=P.Box(1, 1, 1))
    with pytest.raises(TypeError, match="nothing stiff"):
        town.bent_by(None, stiff=town[0])
    with pytest.raises(TypeError, match="is a drawing"):
        P.Square().bent_by(wave)
    from palladion.core.fields import Axis, FieldColumn, SampledField

    ground = SampledField(Axis(3, 0, 1), Axis(3, 0, 1))
    height = FieldColumn(ground, ground.constant("height", np.zeros((3, 3))).name)
    with pytest.raises(DiagnosticError, match="BEND_UNSUPPORTED.*SampledTable"):
        town.bent_by(lambda x, y, z: (x, y, z + height.at(x, y)))
    town.bent_by(lambda x, y, z: (x, y, z * height.at(1, 1)))  # one number for all of it


def test_what_is_cut_open_is_not_bent_yet(monkeypatch) -> None:
    def scene(whole: bool):
        ball, box = P.Sphere(), P.Box()
        ball.cut_by(P.HalfSpace(P.RIGHT))
        s = P.Scene()
        s.add(P.Group(ball, box).bent_by(lambda x, y, z: (x, y, z + x), stiff=ball if whole else None))
        return s

    with pytest.raises(DiagnosticError, match="BEND_UNSUPPORTED.*cut open"):
        written(scene(False), monkeypatch)
    written(scene(True), monkeypatch)  # it goes along in one piece


def test_a_copy_has_a_bending_of_its_own(monkeypatch) -> None:
    scene = P.Scene()
    town = P.Group(P.Box(1, 1, 1))
    town.bent_by(lambda x, y, z: (x, y, z + 1))
    other = town.copy().shift(P.RIGHT * 3)
    town.bent_by(None)
    scene.add(town, other)
    boxes = [n for n in written(scene, monkeypatch) if isinstance(n, Surface)]
    assert sorted(tuple(np.round(bent(n, (0, 0, 0)), 9)) for n in boxes) == [(0, 0, 0), (3, 0, 1)]


def test_after_a_play_it_begins_there_and_a_copy_too(monkeypatch) -> None:
    scene = P.Scene()
    box = P.Box(1, 1, 1)
    town = P.Group(box)
    scene.add(town)
    scene.play(town.animate.shift(P.RIGHT), run_time=1)
    town.bent_by(lambda x, y, z: (x, y, z + x))
    scene.wait(1)
    other = town.copy()
    scene.add(other)
    scene.play(town.animate.shift(P.UP), run_time=1)
    nodes = written(scene, monkeypatch)
    assert sum(bool(n.bend) for n in nodes if isinstance(n, Surface)) == 2
    single = P.Scene()
    ball = P.Box(1, 1, 1)
    single.add(ball)
    single.play(ball.animate.shift(P.RIGHT), run_time=1)
    ball.bent_by(lambda x, y, z: (x, y, z + x))  # whose x is 1 at its middle there
    single.wait(1)
    n = surface(written(single, monkeypatch), "Box")
    share = next(e.owner.node for e in bending._reads(n.bend) if e.owner.channel == "property")
    for c in share.clips():
        share.drop_clip(c)
    share.value = (1.0, 0)
    to = [At(0, (0, 0, 0)).at_start(e) for e in n.bend]
    assert np.allclose(to, (0, 0, 1))


def test_a_bent_crowd_is_looked_at_all_at_once(monkeypatch):
    """What the automatic lamps ask of a bent crowd's rows is worked out for all of them together, and is what each alone gives."""
    from palladion.core import lighting

    def scene(count: int):
        s, much = P.Scene(), P.ValueTracker(1.0)
        rows = P.Rows(place=[(.01 * k, .3 * (k % 7), 0) for k in range(count)])
        s.add(P.Group(P.Copies(P.Cone(.1, .4), rows)).bent_by(lambda x, y, z: (x, y + much.value * X.sin(x), z + .1 * X.exp(X.cos(y) / (1 + x * x)))))
        return s

    asked, value = [0], lighting._Start.value
    monkeypatch.setattr(lighting._Start, "value", lambda self, e, frame: asked.__setitem__(0, asked[0] + 1) or value(self, e, frame))
    steps = []
    for count in (8, 256):
        asked[0] = 0
        wire = scene(count).to_wire()
        steps.append(asked[0])
    assert steps[1] < 1.2 * steps[0]
    monkeypatch.setattr(lighting._OfRows, "tell", lambda self, column, component: None)
    asked[0] = 0
    each = scene(256).to_wire()  # but for the last bits of a number, as they are added up in another order
    assert len(each) == len(wire) and sum(a != b for a, b in zip(each, wire, strict=True)) <= 4
    assert asked[0] > 10 * steps[1]


def test_copies_ride_on_a_curve_of_numbers(tmp_path) -> None:
    exe = Path(os.environ.get("PALLADION_PLD_IR") or Path(__file__).parents[4] / "build/release/cpp/ir/pld-ir")
    if not exe.is_file():
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    heights = X.SampledTable(-3, 3, [float(v) for v in np.sin(np.linspace(-3, 3, 60))])
    s, v = P.Scene(), P.ValueTracker(0)
    crowd = P.Copies(P.Cone(.1, .4), P.Rows(place=[(k * .5 - 2, 0, 0) for k in range(9)]))
    s.add(P.Group(crowd).bent_by(lambda x, y, z: (x, y, z + v.value * X.sampled(heights, x))))
    s.play(v.animate.set_value(1))
    (tmp_path / "scene.wire").write_bytes(s.to_wire())
    said = subprocess.run([str(exe), "build", str(tmp_path / "scene.wire"), "-o", str(tmp_path / "scene.pldn")], capture_output=True, text=True)
    assert said.returncode == 0, said.stdout + said.stderr
