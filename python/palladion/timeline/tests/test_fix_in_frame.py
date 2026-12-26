"""`mob.fix_in_frame()`: held where it stands on screen while the 2D camera moves, over the picture."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline import view as V

from .wiremodel import Model

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def plate(key="plate", **more):
    return P.Square(side_length=1, key=key, **more).to_corner(P.UL)


def scene():
    s = P.Scene(fps=10)
    dot = P.Dot(key="dot", z_index=5)
    s.add(dot)
    return s, dot


def zoom(s):
    s.play(s.camera.frame.animate.scale(.5).shift(P.RIGHT))


def tops(s) -> list[str]:
    m = Model(s.to_wire())
    return [m.keys[i] or m.types[i] for i, p in enumerate(m.parents) if p == 0]


def test_it_is_the_same_at_every_frame_while_the_picture_moves(tmp_path, pld_ir):  # noqa: F811
    s, _ = scene()
    held = plate(stroke_width=6).fix_in_frame()
    s.play(P.FadeIn(held))
    zoom(s)
    ev = _run(s, tmp_path, pld_ir)
    last = len(ev.frames)
    after, before = ev.node("plate", last - 1), ev.node("plate", 10)
    assert after["visible"] and after["world"] == before["world"]
    assert after["properties"]["stroke_scale"] == before["properties"]["stroke_scale"]
    assert ev.node("dot", last - 1)["world"] != ev.node("dot", 10)["world"]


@pytest.mark.parametrize("moves", [True, False])
def test_it_stands_over_the_picture_whether_the_camera_moves_or_not(moves):
    s, dot = scene()
    held = plate().fix_in_frame()
    later = P.Dot(key="later", z_index=9)
    s.play(P.FadeIn(held))
    s.play(P.FadeIn(later))
    if moves:
        zoom(s)
    assert tops(s) == [V.VIEW_TYPE, "plate"]
    assert held.z_index == 0


def test_a_scene_that_holds_nothing_emits_what_it_did(monkeypatch):
    s, _ = scene()
    s.play(P.FadeIn(plate()))
    wire = s.to_wire()
    monkeypatch.setattr(V, "emit", lambda scene, compiler=None: None)
    assert s.to_wire() == wire


def test_a_group_holds_what_it_has_and_what_joins_it():
    s, _ = scene()
    a, b, c = plate("a"), plate("b"), plate("c")
    group = P.VGroup(a, P.VGroup(b)).fix_in_frame()
    group.add(c)
    s.play(P.FadeIn(group))
    zoom(s)
    assert tops(s) == [V.VIEW_TYPE, "a", "b", "c"]
    copy = group.copy()
    s, _ = scene()
    s.add(copy)
    zoom(s)
    assert len(tops(s)) == 4


@pytest.mark.parametrize("about", [
    lambda m: P.Create(P.SurroundingRectangle(m)), lambda m: P.FadeIn(P.BackgroundRectangle(m)),
    lambda m: P.Create(P.Underline(m)), lambda m: P.Create(P.Cross(m)), lambda m: P.FadeIn(P.Brace(m)),
    lambda m: P.Circumscribe(m), lambda m: P.Flash(m), lambda m: P.FocusOn(m), lambda m: P.Indicate(m),
    lambda m: m.animate.shift(P.DOWN), lambda m: P.FadeOut(m), lambda m: P.Transform(m, P.Circle()),
], ids="rectangle background underline cross brace circumscribe flash focus indicate shift out transform".split())
@pytest.mark.parametrize("first", [True, False], ids=["held first", "held after"])
def test_what_is_made_about_it_is_held_with_it(about, first):
    s, _ = scene()
    held = plate()
    if first:
        held.fix_in_frame()
    play = about(held)
    if not first:
        held.fix_in_frame()
    s.play(P.FadeIn(held))
    s.play(play)
    zoom(s)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    assert [m.keys[i] for i, p in enumerate(m.parents) if p == view and m.keys[i]] == ["dot"]


def in_picture(s) -> list:
    """What the camera carries, by key or type, but for what is only numbers and draws nothing."""
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    return [m.keys[i] or m.types[i] for i, p in enumerate(m.parents) if p == view and m.types[i] not in ("Tracker", "Field")]


def square(x):
    return x * x / 4


def of_axes(*skip):
    """What each public method of the axes that draws or labels something is given, after `(axes, a plot on them)`."""
    given = {
        "plot": lambda f, a, g: f(square), "plot_bars": lambda f, a, g: f([1, 2], at=[1, 2]),
        "plot_line_graph": lambda f, a, g: f([0, 1, 2], [1, 2, 1]), "plot_implicit_curve": lambda f, a, g: f(lambda x, y: x - y),
        "plot_parametric_curve": lambda f, a, g: f(lambda t: (t, t, 0), t_range=(0, 1)),
        "plot_polar_graph": lambda f, a, g: f(lambda t: 1 + t / 9, [0, 1]),
        "plot_field": lambda f, a, g: f(P.Field(np.ones((3, 3)), x=(0, 4), y=(0, 4))),
        "plot_derivative_graph": lambda f, a, g: f(g), "plot_antiderivative_graph": lambda f, a, g: f(g),
        "get_area": lambda f, a, g: f(g, (0, 1)), "get_riemann_rectangles": lambda f, a, g: f(g, (0, 1), dx=.5),
        "get_graph_label": lambda f, a, g: f(g, "f", x_val=1, dot=True), "get_T_label": lambda f, a, g: f(1, g, label="T"),
        "get_tangent_line": lambda f, a, g: f(1, g), "get_secant_line": lambda f, a, g: f(1, 2, g),
        "get_secant_slope_group": lambda f, a, g: f(1, g, dx=.5), "get_vertical_lines_to_graph": lambda f, a, g: f(g, (0, 1), 3),
        "get_line_from_axis_to_point": lambda f, a, g: f(0, a.c2p(1, 1)), "get_lines_to_point": lambda f, a, g: f(a.c2p(1, 1)),
        "get_horizontal_line": lambda f, a, g: f(a.c2p(1, 1)), "get_vertical_line": lambda f, a, g: f(a.c2p(1, 1)),
        "get_axis_labels": lambda f, a, g: f(), "get_x_axis_label": lambda f, a, g: f("x"),
        "get_y_axis_label": lambda f, a, g: f("y"), "get_vector": lambda f, a, g: f((1, 1)),
        "get_coordinate_labels": lambda f, a, g: f(), "get_radian_label": lambda f, a, g: f(.25),
    }
    return {k: v for k, v in given.items() if k not in skip}


LINE = {"get_tick": lambda f, a, g: f(1), "get_tick_marks": lambda f, a, g: f(), "get_labels": lambda f, a, g: f(),
        "get_number_mobject": lambda f, a, g: f(1), "get_number_mobjects": lambda f, a, g: f(1, 2)}
OF_ITSELF = {"get_axes", "get_axis", "get_x_axis", "get_y_axis", "get_z_axis"}  # its own parts
NUMBERS = {"get_origin", "get_x_unit_size", "get_y_unit_size", "get_start", "get_end", "get_length", "get_unit_size",
           "get_unit_vector", "get_tick_range"}  # points and lengths, no objects
RANGES = (0, 4), (0, 4)
MAKERS = {
    "Axes": (lambda: P.Axes(*RANGES), of_axes("get_vector", "get_coordinate_labels", "get_radian_label")),
    "NumberPlane": (lambda: P.NumberPlane(*RANGES, lines="manim"), of_axes("get_coordinate_labels", "get_radian_label")),
    "ComplexPlane": (lambda: P.ComplexPlane(*RANGES, lines="manim"), of_axes("get_radian_label")),
    "PolarPlane": (lambda: P.PolarPlane(4, 6), {**of_axes("plot_implicit_curve"),  # which it has never drawn
                                                "get_coordinate_labels": lambda f, a, g: f()[1]}),  # the rest is on its axis
    "NumberLine": (lambda: P.NumberLine((0, 4)), LINE),
    "BarChart": (lambda: P.BarChart([1, 2, 3]), {"plot_bars": lambda f, a, g: f([3, 2, 1]), "get_bar_labels": lambda f, a, g: f()}),
    "Bars": (lambda: P.Axes(*RANGES).plot_bars([1, 2], at=[1, 2]), {"get_bar_labels": lambda f, a, g: f()}),
}


@pytest.mark.parametrize("which", MAKERS)
def test_what_held_axes_draw_and_label_is_held_with_them(which):
    """Every public method that gives an object, so one that is new is asked for here."""
    make, given = MAKERS[which]
    cls = type(make())
    found = {n for k in cls.__mro__ if k.__module__.startswith("palladion.plot") for n, f in vars(k).items()
             if n.startswith(("plot", "get_")) and callable(f)}
    if which == "NumberLine":
        found.discard("get_vector")  # of a line it is a difference of points
    elif which == "PolarPlane":
        found.discard("plot_implicit_curve")
    assert found - OF_ITSELF - NUMBERS == given.keys()
    loose, held = [], []
    for first in (True, False):
        for name, ask in given.items():
            s, _ = scene()
            ax = make()
            g = ax.plot(square) if "plot" in given else None
            if first:
                ax.fix_in_frame()
            made = ask(getattr(ax, name), ax, g)
            if not first:
                ax.fix_in_frame()
            assert isinstance(made, P.Mobject), name
            s.add(made)
            zoom(s)
            if in_picture(s) != ["dot"]:
                loose.append((name, first))
            s, _ = scene()
            s.add(ask(getattr(ax_free := make(), name), ax_free, ax_free.plot(square) if g is not None else None))
            zoom(s)
            if len(in_picture(s)) < 2:  # of axes that are not held it is the picture's
                held.append(name)
    assert not loose and not held


def test_the_curve_and_its_area_stay_on_screen_with_their_axes(tmp_path, pld_ir):  # noqa: F811
    s, _ = scene()
    ax = P.Axes(*RANGES, within=P.Area(2, 0, 6, 3)).fix_in_frame()
    curve = ax.plot(square, key="curve")
    s.add(ax, curve, ax.get_area(curve, (0, 2)))
    zoom(s)
    ev = _run(s, tmp_path, pld_ir)
    assert ev.node("curve", len(ev.frames) - 1)["world"] == ev.node("curve", 0)["world"]


def lines():
    return P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)


@pytest.mark.parametrize("make", [
    lambda m: P.DashedVMobject(m), lambda m: P.Cutout(m, P.Circle(.2)), lambda m: P.Cutout(P.Square(4), m),
    lambda m: P.TangentLine(m, .3), lambda m: P.CurvesAsSubmobjects(m), lambda m: P.LabeledDot(m),
    lambda m: P.Line(m, P.Dot(P.RIGHT).fix_in_frame()), lambda m: P.Arrow(m, P.Dot(3 * P.RIGHT).fix_in_frame()),
    lambda m: P.SurroundingRectangle(P.DashedVMobject(m)), lambda m: P.LabelColumn([(m, P.Text("a"))]),
    lambda m: P.CurveLabels([(m, P.Text("a"))], P.Area(-7, -4, 7, 4))],
    ids="dashed cutout hole tangent curves labelled line arrow about-dashed column labels".split())
def test_a_shape_made_of_another_is_held_with_it(make):
    s, _ = scene()
    s.add(make(P.Circle(1).fix_in_frame()))
    zoom(s)
    assert in_picture(s) == ["dot"]
    s, _ = scene()
    s.add(P.Angle(*(m.fix_in_frame() for m in lines())))
    zoom(s)
    assert in_picture(s) == ["dot"]


def test_what_a_held_shape_is_given_is_held_with_it():
    s, _ = scene()
    line = P.Line(P.LEFT, P.RIGHT).fix_in_frame().add_tip()
    s.add(line.add(P.Text("a", key="a")))
    zoom(s)
    assert in_picture(s) == ["dot"]


def test_a_line_from_a_held_object_to_the_picture_is_of_the_picture():
    s, dot = scene()
    s.add(P.Line(plate().fix_in_frame(), dot, key="line"))
    zoom(s)
    assert in_picture(s) == ["dot", "line"]


def test_two_that_are_held_turn_into_one_another():
    for change in (P.ReplacementTransform, P.FadeTransform, P.TransformFromCopy):
        s, _ = scene()
        a, b = plate("a").fix_in_frame(), P.Circle(key="b").fix_in_frame()
        s.play(P.FadeIn(a))
        s.play(change(a, b))
        zoom(s)
        assert {"a", "b"} <= set(tops(s))


def test_a_counter_of_the_picture_shows_the_pictures_value(tmp_path, pld_ir):  # noqa: F811
    s, dot = scene()
    count = P.DecimalNumber(dot.live.get_x(), key="count").to_corner(P.UR).fix_in_frame()
    s.add(count)
    s.play(dot.animate.shift(P.RIGHT))
    zoom(s)
    _run(s, tmp_path, pld_ir)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    assert m.parents[m.node("count")] == 0
    frames = {r.Frame() for r in m.reads if r.Node() == m.node("dot") and r.Channel() != 0}
    assert frames == {view}  # its place in the picture, not on screen


@pytest.mark.parametrize("change", [P.ReplacementTransform, P.TransformFromCopy, P.FadeTransform])
@pytest.mark.parametrize("which", [0, 1])
def test_a_change_across_the_camera_is_refused(change, which):
    s, _ = scene()
    pair = plate("a"), P.Circle(key="b")
    pair[which].fix_in_frame()
    s.play(P.FadeIn(pair[0]))
    s.play(change(*pair))
    with pytest.raises(NotImplementedError, match=r"held in the frame .*Call fix_in_frame\(\) on both, or on neither"):
        s.to_wire()


def test_what_follows_across_the_camera_is_refused():
    s, dot = scene()
    held = plate().fix_in_frame()
    held.always.next_to(dot, P.UP)
    s.add(held)
    with pytest.raises(NotImplementedError, match="'plate' is placed by where Dot 'dot' stands"):
        s.to_wire()


def test_what_cannot_be_held():
    s, _ = scene()
    s.add(P.NumberPlane().fix_in_frame())
    with pytest.raises(NotImplementedError, match='lines="manim"'):
        s.to_wire()
    s, _ = scene()
    row = P.Flex(plate("a"), plate("b"), key="row")
    row[0].fix_in_frame()
    s.add(row)
    with pytest.raises(NotImplementedError, match="'a' is held in the frame .* 'row', which holds it, is not"):
        s.to_wire()


def test_it_is_no_change_to_play_and_after_a_play_it_holds_from_the_line():
    s, _ = scene()
    held = plate()
    with pytest.raises(NotImplementedError, match="on a line of its own"):
        held.animate.fix_in_frame()
    s.play(P.FadeIn(held))
    held.fix_in_frame()
    zoom(s)
    m = Model(s.to_wire())
    [of] = [m.comp.Nodes(i) for i in range(m.comp.NodesLength()) if m.comp.Nodes(i).WorldLength()]
    assert of.WorldLength() == 1 and of.World(0).Stands() == 2 and of.World(0).AsSeen()


def test_the_names_manim_has_lead_here():
    s, _ = scene()
    with pytest.raises(Exception, match=r"write `mob.fix_in_frame\(\)`"):
        s.add_fixed_in_frame_mobjects(plate())
    with pytest.raises(NotImplementedError, match=r"write `mob.fix_in_frame\(\)`"):
        s.camera.frame.add(plate())


def test_over_a_3d_scene_it_is_flat_as_it_was():
    from palladion.core import Surface

    s, _ = scene()
    mesh = Surface(positions=np.zeros((3, 3)), indices=np.array([[0, 1, 2]]))
    mesh.key = "mesh"
    s.core.root.add(mesh)
    s.add(plate().fix_in_frame())
    drawn = [t for t in tops(s) if "default_" not in t]  # the lamps and the camera of a scene that states none
    assert drawn[-1] == "plate" and V.VIEW_TYPE not in drawn


@pytest.mark.parametrize("solids", [False, True])
@pytest.mark.parametrize("when", ["effect first", "caption first", "after a play"])
def test_it_stands_beside_an_effect_of_the_camera_whose_value_moves(when, solids):
    """Whichever comes first, and with the camera still: the build stopped, naming the effect."""
    from palladion.shader.tests.test_effects import grade

    s, v = P.Scene(fps=10), P.ValueTracker(0)
    held = plate().fix_in_frame()
    if when == "after a play":
        s.wait(.2)
    if when == "caption first":
        s.add(held)
    s.camera.add_effects(grade(amount=v.value))
    s.add(P.Cube(key="cube") if solids else P.Dot(key="dot"), *([held] if when != "caption first" else []))
    s.play(v.animate.set_value(1))
    m = Model(s.to_wire())
    shown = [i for i, k in enumerate(m.keys) if k == "plate"]
    assert len(shown) == 1 and m.parents[shown[0]] == 0 and "ShaderEffect" in m.types
    assert s.to_wire(at=.1) and s.to_wire(at=1)
