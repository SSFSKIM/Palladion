"""`scene.camera.labels`, `thing.point_at` and how names come on: what a script says, and what the build is then asked for."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core.tests.test_lights import package
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.mobject.frame import map_live
from palladion.mobject.membership import to_scene
from palladion.timeline.tests.conftest import pld_ir  # noqa: F401

D = P.DEGREES


class Letters:
    """Every letter half an em wide and seven tenths high."""

    def ink_box(self, request):
        return 0.0, 0.0, .5 * len(request.source), .7


@pytest.fixture(autouse=True)
def measured():
    before = P.current_theme()
    with using_measure_provider(Letters()):
        yield
    P.set_theme(before)


def refused(match: str):
    return pytest.raises(DiagnosticError, match=f"(?s)NAMES_INVALID.*{match}")


def asked(scene) -> list:
    """The entries of names in the scene's package, and its nodes."""
    c = package(scene).Composition()
    return [c.Names(i) for i in range(c.NamesLength())], c


def at(point) -> list:
    """A point that follows a thing which nothing moves."""
    worlds: dict = {}

    def world(e):
        if e.op != X.Op.Read or e.owner.channel != "world":
            return None
        h = next(m for m in OF if m.node is e.owner.node)
        if id(h) not in worlds:
            (a, _), = to_scene(h, map_live(h.node, np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)])))
            worlds[id(h)] = np.vstack([(a[1:] - a[0]).astype(float), a[0].astype(float)])
        c, r = divmod(e.owner.component, 4)
        return X.const(float(worlds[id(h)][c, r]))

    return [float(X.replace_leaves((X.lift(c),), world)[0]) for c in point]


OF: list = []  # the things that `at` is asked about

def test_a_script_of_a_few_lines_asks_the_build_for_all_of_it() -> None:
    s = P.Scene()
    ball, cube = P.Sphere(radius=.5).shift(2 * P.LEFT), P.Cube(1).shift(2 * P.RIGHT)
    s.add(ball, cube)
    names = s.camera.labels({ball: "Ball", cube.point_at((.5, 0, 0)): "Side", (1, 2, 3): "There", (ball, cube): "Both"}, hidden_opacity=.3)
    s.add(names)
    s.wait(1)
    (entry,), c = asked(s)
    assert entry.NamesLength() == 4 and entry.Stand() == fb.NameStand.Margins and entry.KeepsHidden()
    assert list(entry.AreaAsNumpy()) == pytest.approx([-7.11 + .3, -3.7, 7.11 - .3, 3.7], abs=.01)
    ball_at, cube_at = (entry.Names(i).Places(0).Node() for i in (0, 1))
    assert {c.Nodes(i).KindType() for i in (ball_at, cube_at)} == {fb.NodeKind.Surface} and ball_at != cube_at
    assert set(entry.AroundAsNumpy()) == {ball_at, cube_at}
    first, side, there, both = (entry.Names(i) for i in range(4))
    assert first.Places(0).Node() == ball_at and first.Places(0).Point() is None
    assert [side.Places(0).Point().X(), side.Places(0).Point().Y()] == pytest.approx([.5, 0]) and side.Places(0).Node() == cube_at
    assert c.Nodes(there.Places(0).Node()).KindType() == fb.NodeKind.Group and there.Places(0).Point() is not None
    assert [both.Places(i).Node() for i in range(both.PlacesLength())] == [ball_at, cube_at]
    planned = {t.Node() for i in range(c.TracksLength()) for t in [c.Tracks(i)] if t.Clips(0).ContentType() == fb.ClipContent.StepClip}
    want = {x for n in (first, side, there, both) for x in (n.At(), n.Show(), *(y for i in range(n.PlacesLength()) for y in (n.Places(i).End(), n.Places(i).Seen())))}
    assert planned == want and len(want) == 8 + 10


def test_one_copy_is_named_as_any_thing() -> None:
    s = P.Scene()
    field = P.Copies(P.Sphere(radius=.2), P.Rows(place=[(-1, 0, 0), (0, 0, 0), (1, 0, 0)]))
    s.add(field, s.camera.labels({field[-1]: "This one", field: "All"}))
    (entry,), c = asked(s)
    one, every = (entry.Names(i).Places(0) for i in range(2))
    assert one.Node() == every.Node() and c.Nodes(one.Node()).KindType() == fb.NodeKind.Copies
    assert one.Copy() == 2 and every.Copy() == 0xFFFFFFFF and one.Point() is None


def test_a_line_that_is_drawn_is_named_at_its_middle_wherever_it_goes() -> None:
    from palladion.three_d.labels import _spot_on

    k = P.ValueTracker(2)
    path = P.Curve3D(lambda t: (t, 0, t * t), (0, 2), stroke_width=3).shift((0, 0, 1))
    edge = P.Line3D((0, 1, 0), (0, 3, 0), stroke_width=3)
    live = P.Curve3D(lambda t: (t, k.value * t, 0), (0, 2), stroke_width=3)
    s = P.Scene()
    s.add(path, edge, live)
    s.add(s.camera.labels({path: "Path", edge: "Edge", live: "Live", edge.point_at((0, 1, 0)): "Start"}))
    (entry,), c = asked(s)
    places = [entry.Names(i).Places(0) for i in range(4)]
    kinds = [c.Nodes(p.Node()).KindType() for p in places]
    assert kinds == [fb.NodeKind.Group] * 3 + [fb.NodeKind.Lines]  # a spot in the scene, and no place of the frame
    assert all(p.Point() is not None for p in places)
    OF[:] = path, edge
    assert at(_spot_on(path, path._middle())) == pytest.approx([1, 0, 2])
    assert at(_spot_on(edge, edge._middle())) == pytest.approx([0, 2, 0]) == at(edge.point_at((0, 2, 0)))
    assert isinstance(live._middle()[1], X.Expr)
    with pytest.raises(DiagnosticError, match="follows a value"):
        P.Line3D((0, 0, 0), (0, k.value, 0), stroke_width=3).point_at((0, 0, 0))


def test_lines_of_rows_are_named_in_the_middle_of_one_that_shows_and_samples_by_a_row() -> None:
    x = np.array([0, 50, 1, 2, 3, 4, 90.])
    several = P.Lines(P.Rows(place=np.stack([x, x, x], 1), line=[0, 0, 1, 1, 1, 1, 1], shown=[1, 1, 1, 1, 1, 0, 1]))
    assert several._middle() == (2, 2, 2)
    birds = P.Rows.from_samples(10, {"place": np.stack([np.eye(3), np.eye(3) + 1])})
    s = P.Scene()
    s.add(moving := P.Lines(birds))
    with pytest.raises(TypeError, match=r"Lines.*samples.*rows\[1\]\.place"):
        s.camera.labels({moving: "Flock"})
    s.camera.labels({birds[1].place: "Flock"})


def test_only_what_shows_is_asked_for_and_in_the_order_it_was_made() -> None:
    s = P.Scene()
    a, b, c = (P.Sphere(radius=.3).shift(x * P.RIGHT) for x in (-2, 0, 2))
    s.add(a, b, c)
    first, second = s.camera.labels({a: "A", b: "B"}), s.camera.labels({c: "C"}, beside=True, around=c)
    s.play(P.FadeIn(second))
    s.play(P.FadeIn(first["B"]))
    entries, _ = asked(s)
    assert [(e.NamesLength(), e.Stand()) for e in entries] == [(1, fb.NameStand.Margins), (1, fb.NameStand.Beside)]
    assert [e.AroundLength() for e in entries] == [2, 1]
    s.camera.labels({a: "never shown"})
    assert len(asked(s)[0]) == 2


def test_a_name_is_found_by_its_words_its_part_or_its_place() -> None:
    s = P.Scene()
    a, b = P.Sphere(), P.Cube()
    spot, words = b.point_at((1, 0, 0)), P.Text("Corner")
    names = s.camera.labels({(a, b): "Both", spot: words})
    assert names["Both"] is names[a] is names[(a, b)] is names[0]
    assert names["Corner"] is names[spot] is names[words] is names[1]
    assert len(names["Both"].leaders) == 2 and names["Corner"].leader is names["Corner"].leaders[0]
    with pytest.raises(KeyError, match="Boths.*'Both'"):
        names["Boths"]


def test_a_point_of_a_thing_is_said_as_the_thing_was_made() -> None:
    ball = P.Sphere((1, 0, 0), 2)
    rod = P.Cylinder(.5, 4, direction=P.RIGHT)
    arrow = P.Arrow3D((0, 0, 0), (0, 0, 2)).shift(P.RIGHT)
    OF[:] = ball, rod, arrow
    assert at(ball.point_at((1, 0, 2))) == pytest.approx([1, 0, 2])
    assert ball.point_at((1, 0, 2))._on[1] == pytest.approx((0, 0, 1))
    assert at(rod.point_at((2, 0, .5))) == pytest.approx([2, 0, .5])
    rod.shift((0, 0, 1)).rotate(90 * D, axis=P.OUT, about_point=P.ORIGIN)
    assert at(rod.point_at((2, 0, .5))) == pytest.approx([0, 2, 1.5])
    assert at(arrow.point_at((0, 0, 2))) == pytest.approx([1, 0, 2])
    assert P.Line3D(ball.point_at((3, 0, 0)), rod.point_at((2, 0, 0))).node is not None  # a point like any other
    with pytest.raises(DiagnosticError, match="follows a value"):
        P.Sphere(radius=P.ValueTracker(1).value).point_at((0, 0, 1))
    with refused("three numbers"):
        ball.point_at((P.ValueTracker(1).value, 0, 0))


def test_names_come_on_one_after_another_each_part_by_part() -> None:
    s = P.Scene()
    things = [P.Sphere(radius=.2).shift(x * P.RIGHT) for x in range(6)]
    s.add(*things)
    names = s.camera.labels({t: f"name {i}" for i, t in enumerate(things)})
    one, all_ = P.FadeIn(names[0]), P.FadeIn(names)
    assert one.run_time == pytest.approx(.3 + 2 / 12) and all_.run_time == pytest.approx(.3 + 12 / 12)
    assert P.FadeIn(names, run_time=2).run_time == 2 and P.FadeIn(names, lag_ratio=0).run_time == 1
    s.play(all_)
    label = names[1]
    c = package(s).Composition()
    drawn_on = {t.Node() for i in range(c.TracksLength()) if (t := c.Tracks(i)).Property() == fb.PropertyId.TrimEnd}
    assert len(drawn_on) == 2 * 6  # each leader and its edge
    rows = all_._staged
    steps = {id(m): k for m, _, k in rows}
    assert [steps[id(m)] for m in (label.dot, label.leader, label.label)] == [2, 3, 4]
    share = lambda k, t: float(all_.alpha(t / all_.run_time, k, 13))  # noqa: E731
    assert share(3, 3 / 12) == 0 and 0 < share(3, 3 / 12 + .15) < 1 and share(3, 3 / 12 + .3) == pytest.approx(1)


def test_what_names_cannot_be_is_said_by_name() -> None:
    s = P.Scene()
    ball = P.Sphere()
    for match, make in (("no names", lambda: s.camera.labels({})),
                        ("0 to 1", lambda: s.camera.labels({ball: "a"}, hidden_opacity=2)),
                        ("one of the two", lambda: s.camera.labels({ball: "a"}, beside=True, on=True)),
                        ("an area", lambda: s.camera.labels({ball: "a"}, within=(1, 2, 3, 4))),
                        ("a group of 2 things", lambda: s.camera.labels([(P.Group(P.Sphere(), P.Cube()), "a")])),
                        ("give a thing of the scene", lambda: s.camera.labels({"heart": "a"})),
                        ("keep clear of", lambda: s.camera.labels({ball: "a"}, around="ball")),
                        ("two things", lambda: (lambda w: s.camera.labels([(ball, w), (ball, w)]))(P.Text("a")))):
        with refused(match):
            make()


def test_the_build_places_them(pld_ir) -> None:  # noqa: F811
    s = P.Scene(fps=30)
    cube = P.Cube(2)
    s.add(cube)
    s.camera.set(azimuth=-90 * D, elevation=0)
    marks = [P.Rectangle(width=1, height=.3, fill_opacity=1) for _ in range(2)]
    names = s.camera.labels({cube.point_at((0, -1, 0)): marks[0], cube.point_at((0, 1, 0)): marks[1]}, edge=False)
    s.play(P.FadeIn(names))
    s.play(cube.animate.rotate(180 * D, axis=P.OUT), run_time=3)
    s.wait(1)
    done = pld_ir.build(s)
    assert done.returncode == 0, done.stderr
    assert len([t for t in pld_ir.baked()["tracks"]]) == 2 * 4


def test_a_part_that_is_not_on_the_scene_is_named() -> None:
    s = P.Scene()
    ball = P.Sphere(key="lost")
    s.add(s.camera.labels({ball: "Ball"}))
    s.wait(1)
    with pytest.raises(Exception, match="(?s)what a name leads to.*not on this scene"):
        package(s)


def test_a_still_scene_has_names_too(pld_ir) -> None:  # noqa: F811
    s = P.Scene()
    ball = P.Sphere()
    s.add(ball, s.camera.labels({ball: P.Rectangle(width=1, height=.3, fill_opacity=1)}, edge=False))
    done = pld_ir.build(s)
    assert done.returncode == 0, done.stderr


def test_a_flat_drawing_is_named_where_the_moving_frame_sees_it(pld_ir) -> None:  # noqa: F811
    s = P.Scene()
    square = P.Square(1, fill_opacity=1).shift(2 * P.LEFT)
    s.add(square, s.camera.labels({square: P.Rectangle(width=1, height=.3, fill_opacity=1)}, beside=True, edge=False))
    s.play(s.camera.frame.animate.scale(.5).move_to((-1, 0, 0)), run_time=1)
    done = pld_ir.build(s)
    assert done.returncode == 0, done.stderr


def test_a_point_of_a_scene_of_flat_drawings_is_one_of_the_layout(pld_ir) -> None:  # noqa: F811
    s = P.Scene()
    s.add(P.Square(), s.camera.labels({(1, 1, 0): P.Rectangle(width=1, height=.3, fill_opacity=1)}, edge=False))
    s.wait(1)
    done = pld_ir.build(s)
    assert done.returncode == 0, done.stderr
    (entry,), c = asked(s)
    assert entry.Names(0).Places(0).Node() == 0xFFFFFFFF and entry.Names(0).Places(0).At() != 0xFFFFFFFF
    posed = P.Scene()
    posed.camera.set(distance=10)
    posed.add(P.Cube(), posed.camera.labels({(1, 1, 0): P.Rectangle(width=1, height=.3, fill_opacity=1)}, edge=False))
    posed.wait(1)
    (entry,), c = asked(posed)
    assert entry.Names(0).Places(0).Node() != 0xFFFFFFFF


def test_a_name_goes_with_a_theme_that_changes_and_so_does_what_stands_behind_it() -> None:
    day = P.Theme(ink="#2b1d2f", background="#fdf3da", color="ink")
    s = P.Scene(theme=day)
    ball = P.Sphere()
    s.add(ball, names := s.camera.labels({ball: "Ball"}))
    s.play(s.animate.set_theme(day.but(ink="#f4e7c8", background="#0b1030")))
    behind = names["Ball"]._under[0].node
    assert isinstance(behind.stroke_color[0], X.Expr)
    assert len(asked(s)[0]) == 1
