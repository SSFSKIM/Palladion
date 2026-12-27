"""`P.Stage` (C7): a set beside the scene, which only views show."""

import json
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.core import Light
from palladion.animation.tests.golden import Evaluated
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import RecordedBoxes, using_measure_provider

from .test_inset import composition, views


def spaces(comp):
    """The nodes of the package that are Spaces, by index, with their backgrounds."""
    out = {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.KindType() == fb.NodeKind.Group:
            g = fb.Group()
            g.Init(n.Kind().Bytes, n.Kind().Pos)
            if (s := g.Space()) is not None:
                out[i] = None if s.Background() is None else (s.Background().X(), s.Background().Y(), s.Background().Z())
    return out


def under(comp, i, top):
    while i >= 0 and i != top:
        i = comp.Nodes(i).Parent()
    return i == top


def of_kind(comp, kind):
    return [i for i in range(comp.NodesLength()) if comp.Nodes(i).KindType() == kind]


def test_a_set_in_3d_beside_a_flat_scene(pld_ir):
    s = P.Scene(fps=60)
    ball = P.Sphere(radius=.6)
    cell = P.Stage(ball, background="#204060")
    s.add(P.Circle(), inside := P.View(cell, width=5).to_corner(P.UR), P.Dot(inside.project(ball)))
    s.play(s.camera.frame.animate.scale(.5), ball.animate.shift(P.OUT), cell.camera.animate.orbit(30 * P.DEGREES))
    comp = composition(s)
    (room, behind), = spaces(comp).items()
    (_, v), = views(comp)
    assert np.allclose(behind, (0x20 / 255, 0x40 / 255, 0x60 / 255)) and comp.Nodes(room).Parent() == 0
    assert [v.Sees().Only(i) for i in range(v.Sees().OnlyLength())] == [room]
    camera, = of_kind(comp, fb.NodeKind.Camera)
    lamps = of_kind(comp, fb.NodeKind.Light)
    assert v.Camera() == camera and lamps  # the ones that a scene has which names none
    assert all(under(comp, i, room) for i in (camera, *lamps, *of_kind(comp, fb.NodeKind.Surface)))
    assert comp.ViewGroup() != 0xFFFFFFFF and not under(comp, room, comp.ViewGroup())  # the scene's 2D camera is nothing to it
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_each_has_its_own_light(pld_ir):
    s = P.Scene(fps=60)
    lit, plain = P.Stage(P.Box(1, 1, 1), P.Mobject(Light(kind="directional"))), P.Stage(P.Box(1, 1, 1))
    s.add(P.Box(1, 1, 1), P.View(lit, width=4).to_edge(P.LEFT), P.View(plain, width=4).to_edge(P.RIGHT))
    s.wait(1)
    comp = composition(s)
    rooms = list(spaces(comp))
    assert len(rooms) == 2
    lamps = of_kind(comp, fb.NodeKind.Light)
    counts = [sum(under(comp, i, r) for i in lamps) for r in rooms]
    assert min(counts) == 1 and max(counts) > 1 and len(lamps) == sum(counts) + max(counts)  # and the scene's
    assert comp.Camera() != 0xFFFFFFFF and not any(under(comp, comp.Camera(), r) for r in rooms)
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_the_light_that_a_scene_is_named_is_for_a_stage_without_lamps_of_its_own():
    def suns(stage):
        s = P.Scene(fps=60, light="evening")
        s.add(P.Box(1, 1, 1), P.View(stage, width=4))
        s.wait(1)
        comp = composition(s)
        [room] = spaces(comp)
        lamps = 0
        for i in of_kind(comp, fb.NodeKind.Light):
            light = fb.Light()
            light.Init(comp.Nodes(i).Kind().Bytes, comp.Nodes(i).Kind().Pos)
            lamps += under(comp, i, room) and light.Kind() in (fb.LightKind.Directional, fb.LightKind.Rectangle, fb.LightKind.Ball)
        return lamps

    assert suns(P.Stage(P.Box(1, 1, 1), sky="clear")) == len(P.ClearSky().suns) == 1  # the sun of its sky alone
    assert suns(P.Stage(P.Box(1, 1, 1), sky="#88aacc")) == suns(P.Stage(P.Box(1, 1, 1))) > 1


def test_a_window_on_a_flat_one(pld_ir):
    s = P.Scene(fps=60)
    thing, window = P.Dot((1, 0, 0)), P.Rectangle(width=4, height=2)
    flat = P.Stage(thing, window)
    part = P.View(window, width=6).move_to((3, 0, 0))
    mark = P.Dot(part.project(thing))
    mark.node.key = "mark"
    s.add(part, mark)
    s.play(window.animate(rate_func=P.linear).shift(P.RIGHT))
    s.play(P.ReplacementTransform(thing, other := P.Square(.2).move_to((1, 1, 0))))
    flat.add(P.Circle(.2))
    comp = composition(s)
    (room, _), = spaces(comp).items()
    (_, v), = views(comp)
    assert v.Camera() == 0xFFFFFFFF and comp.Nodes(v.Frame()).Parent() == comp.Nodes(room).Parent()
    assert v.Sees().ButLength() == 1 and under(comp, v.Sees().But(0), room)  # the window
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)

    def at(t):
        points = film.points("mark", round(t * 60))
        return (points.min(0) + points.max(0))[:2] / 2

    assert np.allclose(at(0), (4.5, 0), atol=1e-4) and np.allclose(at(1), (3, 0), atol=1e-4)


def test_a_view_on_a_stage_and_one_that_nothing_shows(pld_ir):
    s = P.Scene(fps=60)
    inner = P.Stage(P.Square())
    outer = P.Stage(P.View(inner, width=3), P.Circle())
    unseen = P.Stage(lone := P.Dot())
    s.add(P.View(outer, width=6))
    s.play(lone.animate.shift(P.UP))
    comp = composition(s)
    assert len(spaces(comp)) == 3 and len(views(comp)) == 2
    Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert unseen.camera is unseen.camera


def test_a_view_that_comes_again_among_others(pld_ir):
    """What comes and goes has a place in the order of the scene from moment to moment; the set itself is no picture in it."""
    s = P.Scene(fps=60)
    seen, dot = P.View(P.Stage(P.Sphere(radius=.6)), width=5), P.Dot()
    s.add(seen, dot)
    s.wait(.1)
    s.remove(seen)
    s.wait(.1)
    s.add(seen)
    s.wait(.1)
    s.bring_to_front(dot)
    s.wait(.1)
    comp = composition(s)
    (room, _), = spaces(comp).items()
    (shown,) = of_kind(comp, fb.NodeKind.Footage)
    assert len(views(comp)) == 1 and not under(comp, shown, room)
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_what_a_stage_is_refused_for():
    with pytest.raises(ValueError, match="on no other"):
        P.Stage(P.Stage(P.Dot()))
    with pytest.raises(NotImplementedError, match="through a window"):
        P.Stage(P.Dot()).camera.frame.move_to((1, 0, 0))
    s = P.Scene()
    thing, other = P.Dot(), P.Square()
    s.add(other, P.View(P.Stage(thing), exclude=other, width=3))
    s.wait(1)
    with pytest.raises(DiagnosticError, match="is not on it"):
        s.to_wire()


def test_what_takes_the_place_of_a_thing_on_a_stage_stands_on_it(pld_ir):
    s = P.Scene(fps=60)
    c, square, loose = P.Circle(), P.Square(), P.Circle(.3).shift(3 * P.LEFT)
    flat = P.Stage(square, c)
    s.add(loose, P.View(flat, width=5).to_corner(P.UR))
    s.play(P.ReplacementTransform(c, P.Triangle().shift(2 * P.RIGHT)), P.Indicate(square), P.Transform(loose, P.Square(.3)))
    s.play(P.Circumscribe(square), P.FadeOut(loose))
    comp = composition(s)
    (room, _), = spaces(comp).items()
    paths = of_kind(comp, fb.NodeKind.Path2D)
    beside = [i for i in paths if not under(comp, i, room)]
    alone = P.Scene(fps=60)
    alone.add(loose := P.Circle(.3), P.View(P.Stage(P.Square()), width=5))
    alone.play(P.Transform(loose, P.Square(.3)))
    alone.play(P.FadeOut(loose))
    other = composition(alone)
    assert len(beside) == len([i for i in of_kind(other, fb.NodeKind.Path2D) if not under(other, i, *spaces(other))])
    assert len(paths) - len(beside) >= 4  # the circle, what it becomes, the square and what is drawn round it
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_only_some_of_a_stage_under_its_own_lamps(pld_ir):
    s = P.Scene(fps=60)
    ball, box = P.Sphere(), P.Box(1, 1, 1)
    cell = P.Stage(ball, box)
    s.add(P.Box(1, 1, 1), P.View(only=ball, width=4), P.View(cell, width=4))
    s.play(P.TransformFromCopy(P.Circle(), P.Square()))
    comp = composition(s)
    (room, _), = spaces(comp).items()
    (_, v), _ = views(comp)
    seen = [v.Sees().Only(i) for i in range(v.Sees().OnlyLength())]
    lamps = [i for i in of_kind(comp, fb.NodeKind.Light) if under(comp, i, room)]
    assert lamps and set(lamps) < set(seen) and len(seen) == len(lamps) + 1 and all(under(comp, i, room) for i in seen)
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


@pytest.fixture
def measured():
    with using_measure_provider(RecordedBoxes({}, default=(-0.12, -0.02, 0.1, 0.17))):
        yield


def test_its_words_face_its_own_camera(pld_ir):
    from palladion.three_d.facing import Eye, Facing, beside, seen_way

    def place(how):
        s = P.Scene(fps=60)
        ball, name = P.Sphere(), P.Square(side_length=.4, key="word")
        words = Facing(name)  # as an axis has its name
        words._eye = eye = Eye()
        beside(name, eye, (2, 0, 0), seen_way(eye, (0, 0, 0), (2, 0, 0)), .1)
        if how == "stage":
            cell = P.Stage(ball, words)
            s.add(P.View(cell, width=5))
            camera = cell.camera
        else:
            s.add(ball, words)
            camera = s.camera
        s.camera.set(azimuth=10 * P.DEGREES)
        camera.set(azimuth=40 * P.DEGREES)
        s.play(camera.animate(run_time=1).orbit(50 * P.DEGREES))
        e = Evaluated(pld_ir.exe, s, pld_ir.tmp)
        return [e.points("word", f) for f in (0, 30)]

    stage, scene = place("stage"), place("scene")
    assert np.allclose(stage, scene, atol=1e-5) and not np.allclose(scene[0], scene[1], atol=.1)


def test_two_cameras_cannot_have_its_words(measured):
    s = P.Scene(fps=60)
    axes = P.ThreeDAxes(x_range=(-2, 2, 1), y_range=(-2, 2, 1), z_range=(-1, 1, 1), numbers=True)
    cell = P.Stage(axes)
    s.add(P.View(cell, width=4), P.View(P.Camera(distance=9), only=axes, width=4))
    with pytest.raises(ValueError, match="its words face the camera"):
        s.to_wire()
    t = P.Scene(fps=60)
    axes = P.ThreeDAxes(x_range=(-2, 2, 1), y_range=(-2, 2, 1), z_range=(-1, 1, 1), numbers=True)
    cell = P.Stage(axes)
    t.add(P.View(cell, width=4), P.View(P.Camera(distance=9), only=axes, exclude=[a.numbers for a in axes.axes], width=4))
    t.to_wire()


def test_its_camera_is_one_of_a_scene(pld_ir):
    """It travels over the solids of its stage, whatever stands in the scene, and says nothing of the finished picture."""
    s = P.Scene(fps=60)
    cell = P.Stage(P.Sphere())
    s.add(P.View(cell))
    cell.camera.travel(1)
    s.play(cell.camera.animate(run_time=1).orbit(30 * P.DEGREES), cell.camera.animate(run_time=1).set(distance=7))
    Evaluated(pld_ir.exe, s, pld_ir.tmp)
    flat = P.Scene(fps=60)
    cell = P.Stage(P.Square())
    flat.add(P.Sphere(), P.View(cell))
    cell.camera.travel(1)
    with pytest.raises(DiagnosticError, match="travel"):
        flat.to_wire()
    late = P.Scene(fps=60)
    cell = P.Stage(P.Sphere())
    late.add(P.View(cell))
    cell.camera.set(bloom=1)
    with pytest.raises(ValueError, match="bloom of a view's camera"):
        late.to_wire()


def test_what_is_put_on_it_after_a_play_stands_there_from_then_on(pld_ir):
    """Whether or not anything there has moved; and what is said there of a thing holds from its line on."""
    s = P.Scene(fps=60)
    ball, gone = P.Square(1, key="ball", fill_opacity=1, fill_color=P.BLUE), P.Square(1, key="gone")
    flat = P.Stage(ball, gone)
    s.add(leaf := P.Circle(key="leaf"), P.View(flat, width=5))
    s.play(leaf.animate(run_time=1).shift(P.RIGHT))
    flat.add(P.Dot(key="late"))
    flat.remove(gone, leaf)  # which is the scene's
    flat.remove(leaf)
    ball.set_fill(P.RED)
    s.play(leaf.animate(run_time=1).shift(P.RIGHT))
    e = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    shown = lambda key, f: e.prop(key, "visible", f)[0]  # noqa: E731 (the stage itself is hidden in the scene)
    assert [shown("late", f) for f in (30, 59, 60, 90)] == [0, 0, 1, 1] and [shown("gone", f) for f in (30, 59, 60, 90)] == [1, 1, 0, 0]
    assert all(e.visible("leaf", f) for f in (30, 90))
    colour = [e.prop("ball", "fill_color", f) for f in (30, 59, 60, 90)]
    assert np.allclose(colour[0], colour[1]) and np.allclose(colour[2], colour[3]) and not np.allclose(colour[1], colour[2], atol=.1)


def test_what_surfaces_send_on_is_measured_for_each_room_and_camera(pld_ir):
    """Once for all the views that see the same so, with all that is there whatever the first of them leaves out."""

    def sent(without: bool):
        s = P.Scene(fps=60)
        ball, box = P.Sphere(radius=.6), P.Box(1, 1, 1, color=P.RED)
        cell, near = P.Stage(ball, box.shift(P.RIGHT)), P.Camera(look_at=P.ORIGIN, distance=4)
        first = P.View(cell, exclude=ball, width=2) if without else P.View(cell, width=2)
        s.add(P.Box(1, 1, 1), first, P.View(cell, width=2), P.View(near, width=2), P.View(near, width=3), P.View(width=2))
        s.wait(.1)
        package = Evaluated(pld_ir.exe, s, pld_ir.tmp).package
        dump = json.loads(subprocess.run([pld_ir.exe, "dump", str(package)], capture_output=True, text=True, check=True).stdout)
        return [g["sent_light"] for g in dump["baked"]["given"]]

    whole, without = sent(False), sent(True)
    assert len(whole) == len(without) == 2 and all(g["places"] and g["lights"] for g in whole)
    assert [g["places"] for g in whole] == [g["places"] for g in without]


@pytest.mark.parametrize("play", [lambda c: c.animate.shift(P.UP), lambda c: c.animate.set_opacity(.5)], ids=["shift", "opacity"])
def test_a_stage_that_was_played_is_seen_by_a_camera_that_nobody_asked_for(pld_ir, play):
    s, cell = P.Scene(fps=60), P.Stage(P.Box(1, 1, 1))
    s.add(P.View(cell, width=4))
    s.play(play(cell), run_time=.2)
    s.wait(.1)
    s.write_wire(pld_ir.tmp / "wire")
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


@pytest.mark.parametrize("thing", [P.Circle, lambda: P.Box(1, 1, 1)], ids=["flat", "solid"])
def test_a_stage_has_no_order_among_what_is_drawn(thing):
    with pytest.raises(ValueError, match="say it of the view that shows it"):
        P.Stage(thing()).set_z_index(3)
