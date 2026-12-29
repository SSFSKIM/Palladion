"""`Rows` and `Copies`: what a script says of many things of one kind, and what the package then holds."""

from __future__ import annotations

import copy
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core.tests.test_lights import package
from palladion.core.tests.test_paints import kind_of, nodes_of
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.tests.test_field import sample_times
from palladion.theme.colors import srgb_to_linear
from palladion.timeline.presence import _exprs_of, _read_targets

X = P.expr
AT = np.array([(1., 2., 3.), (-1., 0., 0.), (4., 0., 2.)])


def columns(rows) -> dict:
    return {c.name: c for c in rows.table.columns}


def value(e, t: float = 0.0) -> float:
    """An expression at a moment, each table where it stands from the start."""
    stood = X.replace_leaves((e,), lambda x: X.lift(x.owner.node.base("value")) if x.op == X.Op.Read else None)
    return float(X.replace_leaves(stood, lambda x: X.const(t) if x.op == X.Op.Time else None)[0])


def refused(code: str, match: str):
    return pytest.raises(DiagnosticError, match=f"(?s){code}.*{match}")


def test_each_array_is_a_column() -> None:
    rows = P.Rows(place=AT, turn=[0, np.pi, 1], size=.5, tint=[P.RED, "#00ff00", P.BLUE], heat=[3, 4, 5])
    got = columns(rows)
    assert len(rows) == 3
    assert [(c.kind, c.width) for c in got.values()] == [("place", 3), ("turn", 4), ("number", 1), ("color", 3), ("number", 1)]
    assert np.allclose(got["turn"].values[1], (0, 0, 1, 0), atol=1e-7) and got["size"].values.tolist() == [[.5]] * 3
    assert np.allclose(got["tint"].values[1], (0, 1, 0))
    assert columns(P.Rows(place=AT[:, :2]))["place"].values.shape == (3, 3)
    assert columns(P.Rows(3, place=(0, 0, 1)))["place"].values.tolist() == [[0, 0, 1]] * 3
    assert np.allclose(columns(P.Rows(place=AT, turn=P.turn(np.array([0, 1, 2.]), P.RIGHT)))["turn"].values[:, 1:3], 0)


def test_one_turn_is_all_rows_also_where_there_are_four() -> None:
    four = np.zeros((4, 3))
    one = P.turn(.7, P.RIGHT)
    assert np.allclose(columns(P.Rows(place=four, turn=one))["turn"].values, one) and columns(P.Rows(place=AT, turn=one))["turn"].values.shape == (3, 4)
    assert np.allclose(columns(P.Rows(place=four, turn=[0, 1, 2, 3]))["turn"].values, P.turn(np.arange(4.)))
    with refused("TABLE_INVALID", "four angles or one turn"):
        P.Rows(place=four, turn=[0, 0, 0, 1])
    for tint in ([P.ManimColor([1, 0, 0, .3])] * 4, lambda r: P.ManimColor([1, 0, 0, .3])):
        with refused("TABLE_INVALID", "lets light through"):
            P.Rows(place=four, tint=tint)


def test_a_function_is_worked_out_for_every_row_and_reads_the_others() -> None:
    rows = P.Rows(place=lambda r: (r.far, 0, X.time() + r.number), far=lambda r: 2 * r.heat, heat=[1., 2., 3.], shown=lambda r: r.far > 3,
                  tint=lambda r: P.interpolate_color(P.RED, P.BLUE, r.number / r.count))
    got = columns(rows)
    assert {n: (c.kind, c.width, c.formula is None) for n, c in got.items()} == {
        "heat": ("number", 1, True), "far": ("number", 1, False), "place": ("place", 3, False), "shown": ("whole", 1, False), "tint": ("color", 3, False)}
    with refused("TABLE_INVALID", "worked out from itself: a reads b reads a"):
        P.Rows(3, a=lambda r: r.b, b=lambda r: r.a)
    with refused("TABLE_INVALID", "no column 'zz'"):
        P.Rows(3, a=lambda r: r.zz)
    with refused("TABLE_INVALID", "place 3, size 2"):
        P.Rows(place=AT, size=[1, 2])
    with refused("TABLE_INVALID", "how many rows"):
        P.Rows(a=lambda r: r.number)
    with refused("TABLE_INVALID", "already"):
        P.Rows(number=[1, 2])


def test_a_row_read_from_elsewhere_is_what_it_is_at_each_moment() -> None:
    rows = P.Rows(place=lambda r: (r.heat, r.number, X.time() * r.heat), heat=[1., 2., 3.], numbers=[7, 8, 9])
    assert [value(X.lift(v), 2.0) for v in rows[8].place] == [2, 8, 4]
    with pytest.raises(IndexError):
        rows[1]
    of = P.ValueTracker(1.2)
    plain = P.Rows(heat=[1., 2., 4.], beside=lambda r: P.Rows(heat=[5., 6., 7.])[0].heat + r.heat)
    e = plain[of.value].beside
    assert [t.node for t in X.reads_in([e])] and not any(x.op == X.Op.Column for x in X.leaves(e))
    held = X.replace_leaves((e,), lambda x: X.const(1.2) if x.op == X.Op.Read else None)[0]
    assert float(held) == 7.0


def test_samples_are_read_between_moments_and_kept_where_a_row_is_gone() -> None:
    at = np.arange(12.).reshape(4, 1, 3) * np.array([1., 2.]).reshape(1, 2, 1)
    there = np.array([[1, 1], [1, 1], [1, 0], [1, 0]], bool)
    rows = P.Rows.from_samples(2, dict(place=at, turn=np.zeros((4, 2))), there=there, size=[1, 2], double=lambda r: 2 * r.place[0])
    assert [s.count for s in rows.table.samples] == [2, 2]
    assert [value(rows[0].place[0], t) for t in (0, .25, 1, 9)] == pytest.approx([0, 1.5, 6, 9])
    assert value(rows[1].place[0], 1.5) == pytest.approx(6) and value(rows[0].double, .25) == pytest.approx(3)
    slow = P.Rows.from_samples(2, dict(place=at), time=X.time() / 2)
    assert value(slow[0].place[0], 1) == pytest.approx(3)
    t = np.arange(4) / 2
    fall = P.Rows.from_samples(2, dict(place=(t**2)[:, None, None] * np.ones((4, 1, 3)), velocity=(2 * t)[:, None, None] * np.ones((4, 1, 3))))
    assert value(fall[0].place[2], .75) == pytest.approx(.5625)
    flat = P.Rows.from_samples(2, dict(place=np.zeros((4, 2, 2)), velocity=np.ones((4, 2, 2)), turn=np.zeros((4, 2)), spin=np.arange(24.).reshape(4, 2, 3)))
    assert {c.name: c.width for c in flat.table.columns} == {"place": 3, "velocity": 3, "turn angle": 1, "spin": 1, "turn": 4}
    assert value(X.lift(flat[1].place[2]), .5) == 0 and flat.table.samples[0].values["spin"].reshape(-1)[:2].tolist() == [2, 5]
    round_ = P.Rows.from_samples(2, dict(turn=np.broadcast_to(P.turn(1., P.OUT), (5, 3, 4)), spin=np.zeros((5, 3, 3))))
    assert value(round_[1].turn[2], .3) == pytest.approx(np.sin(.5))
    with refused("TABLE_INVALID", "disagree"):
        P.Rows.from_samples(2, dict(place=at, size=np.zeros((3, 2))))


def test_where_rows_stand_along_their_samples_is_set_animated_and_followed(pld_ir, tmp_path) -> None:  # noqa: F811
    at = np.arange(4.)[:, None, None] * np.array([[1., 0, 0], [0, 2, 0]])
    birds, x = P.Rows.from_samples(1, dict(place=at)), P.ValueTracker(.5)
    field = P.Copies(P.Cube(1), birds)
    s = P.Scene(fps=10)
    s.add(field, P.Dot([birds.time, birds[0].place[0], 0]))
    s.play(birds.animate.set(time=3), x.animate.set_value(1))
    birds.time = x.value
    s.play(birds.animate.set(time=0))
    s.wait(1)
    assert value(X.lift(birds[1].place[1]), 2) == 4 and value(P.Rows.from_samples(1, dict(place=at), time=1.5)[0].place[0]) == 1.5
    assert [n.KindType() for n in nodes_of(s)].count(fb.NodeKind.Table) == 1
    (tmp_path / "f.wire").write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", tmp_path / "f.wire", "-o", tmp_path / "f.pldn"], check=True, capture_output=True)
    at_frame = np.array(sample_times(pld_ir, tmp_path / "f.pldn", "Table"))
    assert at_frame[0] == 0 and (np.diff(at_frame[:10]) > 0).all() and 2.5 < at_frame[9] < 3  # to the last, by the first line
    assert at_frame[10] == 1 and (np.diff(at_frame[10:20]) < 0).all() and (at_frame[20:] == 0).all()  # from x's, by the second
    again = field.copy()
    assert again.rows is birds and again.node.table is birds.node  # it shows the same rows
    own = birds.copy()
    own.time = 2
    assert own.node is not birds.node and P.Copies(P.Cube(1), own).node.table is own.node
    still = P.Rows(place=AT)
    with refused("TABLE_INVALID", "stands still and has no time"):
        still.time = 1
    with refused("TABLE_INVALID", "one finite number of seconds"):
        birds.time = np.nan
    with pytest.raises(TypeError, match="rows draw nothing by themselves"):
        s.play(P.FadeIn(birds))


def test_a_copy_of_copies_stands_by_the_same_rows_and_a_figures_own_go_with_it() -> None:
    at = np.arange(4.)[:, None, None] * np.array([[1., 0, 0], [0, 2, 0]])

    class Flock(P.Group):
        def __init__(self, sky):
            super().__init__()
            self.sky, self.birds = sky, P.Rows.from_samples(1, dict(place=at))
            self.add(P.Copies(P.Cube(1), self.birds), P.Dot([self.birds[1].place[1], self.sky[0].place[0], 0]))

    stars = P.Rows.from_samples(1, dict(place=at))
    field, flock = P.Copies(P.Cube(1), stars), Flock(stars)
    s = P.Scene(fps=10)
    s.add(field, flock)
    for line in range(3):
        if line:
            s.play(stars.animate.set(time=line), flock.birds.animate.set(time=line))
        if line == 2:
            s.play(field.animate.shift(P.UP), flock.animate.shift(P.UP))
        again, other = field.copy(), flock.copy()
        assert again.rows is stars and again.node.table is stars.node
        assert other.sky is stars and other.birds is not flock.birds
        assert other[0].rows is other.birds and other[0].node.table is other.birds.node
        assert {r.node for r in _read_targets(_exprs_of(other[1].node))} == {other.birds.node, stars.node}


def test_the_rows_of_a_figures_copy_are_worked_out_from_what_is_the_copys() -> None:
    class Flock(P.Group):
        def __init__(self):
            super().__init__()
            self.k, self.map = P.ValueTracker(0), P.Field.from_samples(1, np.arange(4.)[:, None] * [1., 10.], x=(0, 1), time=0)
            self.nests = P.Rows(2, place=lambda r: (0, 0, self.k.value))
            self.birds = P.Rows(3, place=lambda r: (self.k.value * r.number, self.map(r.number, at=self.map.time), self.nests[0].place[2]))
            self.flight = P.Copies(P.Cube(1), self.birds)
            self.add(self.flight)

    one = Flock()
    other = one.copy()
    names = [_read_targets([e for r in (f.birds, f.nests) for e in r.table.expressions()]) for f in (one, other)]
    assert [{r.node for r in x} for x in names] == [{f.k.node, f.map.node} for f in (one, other)]
    s = P.Scene(fps=10)
    dots = [P.Dot(f.flight[1].get_center()) for f in (one, other)]
    s.add(one, other, *dots)
    s.play(other.k.animate.set_value(3), other.map.animate.set(time=2))
    assert [tuple(d.get_center()) for d in dots] == [(0, 0, 0), (3, 20, 3)]
    s.to_wire()


def test_what_stands_at_one_of_the_copies_is_read_after_a_play_where_that_has_come_to() -> None:
    k, s = P.ValueTracker(0), P.Scene(fps=10)
    many = P.Copies(P.Cube(1), P.Rows(3, place=lambda r: (k.value * r.number, 1, 0)))
    dot = P.Dot(many[1].get_center())
    s.add(many, dot)
    s.play(k.animate.set_value(2))
    assert tuple(dot.get_center()) == (2, 1, 0)
    s.play(many.animate.shift(P.UP))
    assert tuple(dot.get_center()) == (2, 2, 0)
    many.shift(P.RIGHT)
    assert tuple(dot.get_center()) == (3, 2, 0)
    s.to_wire()


def test_rows_copied_with_what_stands_by_them_are_its_rows_in_any_order() -> None:
    rows = P.Rows.from_samples(1, dict(place=np.arange(4.)[:, None, None] * [[1., 0, 0]]))
    field = P.Copies(P.Cube(1), rows)
    for c, r in (copy.deepcopy([field, rows]), reversed(copy.deepcopy([rows, field]))):
        assert r is not rows and c.rows is r and c.node.table is r.node


def test_rows_that_are_moved_say_what_to_move() -> None:
    def rows():
        return P.Rows(place=AT)

    for moved in (lambda s, r: r.shift(P.UP), lambda s, r: s.play(r.animate.shift(P.UP))):
        s, r = P.Scene(fps=10), rows()
        s.add(P.Copies(P.Cube(1), r))
        with pytest.raises(Exception, match="rows draw nothing by themselves.*P.Copies"):
            moved(s, r)
            s.to_wire()


def test_copies_are_one_node_that_names_its_table() -> None:
    rows = P.Rows(place=AT, tint=[P.RED, P.GREEN, P.BLUE], size=[1, 2, 3], which=[0, 1, 0])
    field = P.Copies(lambda r: [P.Sphere(color=r.tint, roughness=.1 * r.number), P.Group(P.Cube(), P.Cube())], rows)
    s = P.Scene()
    s.add(field)
    s.wait(1)
    got = nodes_of(s)
    kinds = [n.KindType() for n in got]
    assert kinds.count(fb.NodeKind.Copies) == 1 and kinds.count(fb.NodeKind.Table) == 1
    c = kind_of(got[kinds.index(fb.NodeKind.Copies)], fb.Copies)
    names = [x.name for x in rows.table.columns]
    assert c.Table() == kinds.index(fb.NodeKind.Table)
    assert [c.Place(), c.Turn(), c.Size(), c.Shown(), c.Which()] == [names.index("place"), 0xFFFFFFFF, names.index("size"), 0xFFFFFFFF, names.index("which")]


def test_their_box_holds_them_all() -> None:
    rows = P.Rows(place=AT, size=[1, 2, 1])
    field = P.Copies(P.Cube(1), rows)
    assert (field.width, field.depth, field.height) == pytest.approx((6.5, 3.5, 4.5))
    field.shift(P.RIGHT)
    assert field.get_center() == pytest.approx((2.25, .75, 1.25))
    moving = P.Copies(P.Cube(1), P.Rows(3, place=lambda r: (r.number, 0, X.time())))
    with pytest.raises(TypeError, match="no one place"):
        moving.get_center()


def test_what_copies_cannot_be_is_said_by_name() -> None:
    rows = P.Rows(place=AT)
    for code, said, make in (("COPIES_INVALID", "have position", lambda: P.Copies(P.Cube(), P.Rows(position=AT))),
                             ("COPIES_INVALID", "2 things", lambda: P.Copies([P.Cube(), P.Sphere()], rows)),
                             ("COPIES_INVALID", "'size' is one number", lambda: P.Copies(P.Cube(), P.Rows(place=AT, size=AT[:, :2]))),
                             ("NOT_DRAWN_YET", "'delay'", lambda: P.Copies(P.Cube(), P.Rows(place=AT, delay=[0, 1, 2]))),
                             ("COPIES_INVALID", r"field\[1\].set_color.*r.number == 1", lambda: P.Copies(P.Cube(), rows)[1].set_color(P.RED))):
        with refused(code, said):
            make()
    with pytest.raises(TypeError, match="P.Rows"):
        P.Copies(P.Cube(), AT)


def test_a_surfaces_colour_may_follow_a_value() -> None:
    v = P.ValueTracker(0.5)
    ball = P.Sphere(color=P.interpolate_color(P.RED, P.BLUE, v.value))
    now = X.replace_leaves(ball.node.base("base_color"), lambda x: X.const(.5) if x.op == X.Op.Read else None)
    assert [float(c) for c in now] == pytest.approx(srgb_to_linear(P.interpolate_color(P.RED, P.BLUE, .5)))


def test_a_fill_reads_a_row_that_reads_another_table() -> None:
    from palladion.core.lighting import _OfRow

    nodes = P.Rows(size=[1., 2., 3.])
    edges = P.Rows(start=[2, 0], size=lambda r: nodes[r.start].size)
    at = [c.name for c in edges.table.columns].index("size")
    assert [float(_OfRow(edges.table, r).read(at, 0)) for r in range(2)] == [3, 1]


def test_a_mesh_may_let_light_through() -> None:
    glass = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)], opacity=.5)
    assert np.allclose(glass.node.base("opacity"), .5)


def _stands(copies) -> list:
    """Of each copied point of light, in the order of the rows that have one: where it stands at a time, and whether it shows."""
    def at(copy, t: float):
        place, scale = [value(X.lift(v), t) for v in copy.base("translation")], [value(X.lift(v), t) for v in copy.base("scale")]
        x, y, z, w = [value(X.lift(v), t) for v in copy.base("rotation")]
        own = np.array([float(v) for v in copy.children[0].base("translation")]) * scale
        turned = own + 2 * np.cross((x, y, z), np.cross((x, y, z), own) + w * own)
        return tuple(np.round(np.array(place) + turned, 6) + 0.), bool(value(X.lift(copy.base("visible")), t))
    return [lambda t=0., c=c: at(c, t) for c in copies.node.children]


def test_points_of_light_are_copied_each_as_one_on_a_drawing_too() -> None:
    stars = P.Rows(place=AT, light=[1, 40, 300], tint=["#ffffff", P.RED, P.BLUE], late=lambda r: X.time() * r.number)
    s = P.Scene()
    field = P.Copies(lambda r: P.PointSource((0, 0, 1), strength=r.light + r.late, color=r.tint), stars).shift((1, 0, 0))
    beside = P.Dot(field[1].get_center())
    s.add(field, P.Copies(P.PointSource(strength=2), P.Rows(place=AT)), beside)
    s.wait(1)
    assert tuple(beside.get_center()) == tuple(AT[1] + np.array([1, 0, 0]))
    s.to_wire()
    points = [n.children[0] for n in field.node.children]
    assert len(points) == 3 and all(p.density_kind == fb.DensityKind.Point for p in points)
    assert value(X.lift(points[1].base("strength")), .5) == pytest.approx(40.5)
    assert [at() for at in _stands(field)] == [((1, 2, 4), True), ((-1, 0, 1), True), ((4, 0, 3), True)]


def test_a_copied_point_of_light_stands_as_its_row_says() -> None:
    # Sized, then turned, then put at its place; and a row has one only where it says so.
    point = P.PointSource((1, 0, 0))
    turned = P.Copies(point, P.Rows(place=AT, turn=[0, np.pi / 2, 0], size=[1, 2, 1], shown=[1, .3, 0]))
    assert [at() for at in _stands(turned)] == [((2, 2, 3), True), ((-1, 2, 0), True)]
    pair = [P.PointSource((1, 0, 0)), P.PointSource((0, 1, 0))]
    either = P.Copies(pair, P.Rows(place=[(0, 0, 0)] * 4, which=[1, 0, 2, -1]))
    assert [at() for at in _stands(either)] == [((0, 1, 0), True), ((1, 0, 0), True)]
    by_turns = P.Copies(pair, P.Rows(place=[(0, 0, 0)], which=lambda r: X.floor(X.time())))
    assert [[at(t)[1] for at in _stands(by_turns)] for t in (.5, 1.5, 2.5)] == [[True, False], [False, True], [False, False]]


def test_a_copied_point_of_light_is_gone_where_its_row_is() -> None:
    rows = P.Rows.from_samples(1, dict(place=np.zeros((3, 3, 3)) + AT), there=[[1, 1, 0], [1, 0, 0], [1, 1, 0]])
    seen = _stands(P.Copies(P.PointSource(), rows))
    assert [[at(t)[1] for at in seen] for t in (.5, 1.5, 2.)] == [[True, True], [True, False], [True, True]]


def test_a_copied_point_of_light_turns_the_shorter_way() -> None:
    turn = [[(0, 0, np.sin(a / 2), np.cos(a / 2))] for a in np.radians([170, 190])]
    turn[1] = [tuple(-np.array(turn[1][0]))]  # the same turn, said the other way
    got, = P.Copies(P.PointSource((1, 0, 0)), P.Rows.from_samples(1, dict(place=np.zeros((2, 1, 3)), turn=turn))).node.children
    q = np.array([value(X.lift(v), .5) for v in got.base("rotation")])
    assert np.allclose(np.abs(q / np.linalg.norm(q)), (0, 0, 1, 0), atol=1e-6)


def test_a_read_of_a_drawings_place_is_no_read_of_copies() -> None:
    s = P.Scene()
    path = P.VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)])
    beside = P.Dot(tuple(path.node.read_world(12 + k) for k in range(3)))
    s.add(path, beside)
    s.play(path.animate.shift((1, 0, 0)))
    beside.get_center()


def test_a_copy_lets_as_much_light_through_as_its_row_says() -> None:
    rows = P.Rows(place=AT, tint=[P.RED, P.GREEN, P.BLUE], share=[.2, .5, 1])
    s = P.Scene()
    s.add(P.Copies(lambda r: P.Sphere(color=r.tint, opacity=r.share), rows))
    s.wait(1)
    ball = next(n for n in nodes_of(s) if n.KindType() == fb.NodeKind.Surface)
    given = {ball.Properties(k).Id(): ball.Properties(k).ValueType() for k in range(ball.PropertiesLength())}
    assert given[fb.PropertyId.Opacity] == given[fb.PropertyId.BaseColor] == fb.Value.ExprRef
    with refused("TABLE_INVALID", "opacity=r.share"):
        P.Rows(place=AT, tint=[P.ManimColor([1, 0, 0, .3])] * 3)


def _fill(scene, **at) -> tuple:
    """What the fill of a scene reads of its surfaces: their area, and their mean colour."""
    c = package(scene, **at).Composition()
    lamps = [n for n in (c.Nodes(i) for i in range(c.NodesLength())) if n.KindType() == fb.NodeKind.Light]
    t, = [t for t in (kind_of(n, fb.Light) for n in lamps) if t.Automatic()]
    m = t.MeanColor()
    return t.Area(), m.X(), m.Y(), m.Z()


@pytest.mark.parametrize("size", [lambda go: lambda r: P.stops({0: 1, go.end: 2}), lambda go: lambda r: 1 - X.time(since=go) * (1 + r.k)])
def test_a_frame_alone_has_the_fill_of_the_film_where_sizes_go_by_a_moment(size, pld_ir) -> None:  # noqa: F811
    s, dot = P.Scene(), P.Cube(1, color=P.RED)
    s.add(dot)
    s.wait(1)
    go = s.play(dot.animate.shift(P.UP))
    s.add(P.Copies(P.Cube(1, color=P.BLUE), P.Rows(place=np.eye(3), k=[0, 1, 2], size=size(go))))
    s.wait(1)
    film = _fill(s)
    assert _fill(s, at=0) == film
    assert film[0] >= 24  # none is left out: a cube has 6 and each of the three as much, or more where it starts larger


def test_a_fill_reads_the_copies_that_lie_on_a_thing() -> None:
    def area(*more):
        s, ball = P.Scene(), P.Sphere(color=P.RED)
        s.add(P.Group(ball, *(m(ball) for m in more)).stretch(-2, 0))
        return _fill(s)

    bare, studded = area(), area(lambda ball: P.Copies(P.Cube(.1, color=P.BLUE), P.Rows.on(ball, 1000)))
    assert studded[0] - bare[0] == pytest.approx(1000 * .06 * 2 ** (2 / 3), rel=.01)  # they grow as the thing's volume does
    assert studded[3] > 2 * bare[3]


def test_far_copies_may_be_fewer_only_where_they_stand_close() -> None:
    """Fur, grass and what stands shoulder to shoulder; not stars, not a few, not drawings, and not what follows a value that nobody knows."""
    rng = np.random.default_rng(3)
    meadow = np.c_[rng.uniform(-3, 3, (9000, 2)), np.zeros(9000)]
    blade = lambda: P.Mesh([(-.02, 0, 0), (.02, 0, 0), (0, 0, .3)], [(0, 1, 2)])  # noqa: E731
    ball = P.Sphere()
    grid = P.Rows(4000, place=lambda r: ((r.number % 50) * .1, X.floor(r.number / 50) * .1, .1 * X.sin(X.time())))
    close = [P.Copies(blade(), P.Rows(place=meadow)), P.Copies(P.Cone(.012, .24), P.Rows.on(ball, 9000)), P.Copies(P.Box(.1, .1, .1), grid)]
    apart = [P.Copies(P.Sphere(radius=.01), P.Rows(place=20 * rng.normal(size=(5000, 3)))), P.Copies(blade(), P.Rows(place=meadow, size=.05)),
             P.Copies(P.Box(), P.Rows(place=meadow[:100])), P.Copies(P.Dot(), P.Rows(place=meadow)), P.Copies(P.Cone(.004, .02), P.Rows.on(ball, 900))]
    assert [c.node.thins for c in close] == [True] * 3 and [c.node.thins for c in apart] == [False] * 5
    scene = P.Scene()
    scene.add(ball, close[1], apart[4])
    scene.wait()
    assert [kind_of(n, fb.Copies).Thins() for n in nodes_of(scene) if n.KindType() == fb.NodeKind.Copies] == [True, False]
