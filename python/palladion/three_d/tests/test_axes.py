"""Axes in space: the map between their numbers and the scene, and words that stay beside them whoever looks."""

import math
import re
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests import golden
from palladion.core import Lines, Surface, Tracker
from palladion.core.tests.test_default_lights import held, lamps
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.ir.schema_fb import PropertyId
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.mobject.frame import quaternion_matrix
from palladion.theme.colors import srgb_to_linear
from palladion.three_d import lines

from .test_turning import film, pld_ir  # noqa: F401


@pytest.fixture(autouse=True)
def drawn(monkeypatch):
    """What nobody says a width of is a line here: the default from when both renderers draw lines (`lines.DRAWN`)."""
    monkeypatch.setattr(lines, "DRAWN", True)


@pytest.fixture(autouse=True)
def measured():
    with using_measure_provider(RecordedBoxes({"a long name": (-0.9, -0.1, 0.9, 0.15)}, default=(-0.12, -0.02, 0.1, 0.17))):
        yield


def world(node) -> np.ndarray:
    """A node's transform to the scene, by the values its properties have."""
    out = np.identity(4)
    while node is not None and hasattr(node, "translation"):
        a = now(node.angle)[0]
        turn = quaternion_matrix(now(node.rotation)) @ np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])
        m = np.identity(4)
        m[:3, :3], m[:3, 3] = turn * now(node.scale), now(node.translation)
        out, node = m @ out, node.parent
    return out


class _Now(X._Eval):
    def value(self, e, frame):
        if e.op != Op.Read:
            return super().value(e, frame)
        r = e.owner
        if r.channel == "world":
            return np.float64(world(r.node)[r.component % 4, r.component // 4])
        v = r.node.current("value") if r.node.type_name == "Tracker" else getattr(r.node, "translation")
        v = v[r.component]
        return self.value(v, frame) if isinstance(v, X.Expr) else np.float64(v)


def now(v) -> np.ndarray:
    return np.array([float(_Now().value(c, None)) if isinstance(c, X.Expr) else float(c) for c in np.ravel(np.asarray(v, object))])


def where(words) -> np.ndarray:
    """The middle of 2D words in the frame."""
    return now(words.get_center())[:2]


def rows(line) -> np.ndarray:
    """The points of what is drawn as lines, in the scene."""
    t, by = line.node.table, {c.name: c for c in line.node.table.columns}
    if (at := by["place"].values) is None:
        def leaf(row):
            return lambda e: X.const(float(e.owner.table.columns[e.owner.column].values[row, e.owner.component])) if e.op == Op.Column else None
        at = np.array([now(X.replace_leaves(by["place"].formula, leaf(k))) for k in range(t.rows)])
    m = world(line.node)
    return at @ m[:3, :3].T + m[:3, 3]


SHOWN = Tracker.DOMAINS["display"]


# -- what they are made of --------------------------------------------------------------------------------------------------------
def test_they_are_a_drawing_in_their_colour_or_rods_by_one_word():
    ax = P.ThreeDAxes(axis_config={"color": P.RED}, z_axis_config={"color": P.BLUE})
    for a, c in zip(ax.axes, (P.RED, P.RED, P.BLUE)):
        assert isinstance(a.line.node, Lines) and isinstance(a.ticks.node, Lines) and a.tip.unlit
        assert a.line.get_stroke_width() == a.ticks.get_stroke_width() == 2.5 and {m.get_color() for m in (a.line, a.ticks, a.tip)} == {c}
        assert np.allclose(rows(a.line)[[0, -1]], np.array([a.get_start(), a._on(a._reach - .22)], float)), "to the foot of its tip"
    rods, thick = P.ThreeDAxes(thickness=.014), P.ThreeDAxes(thickness=.028)
    for a, b in zip(rods.axes, thick.axes):
        assert all(isinstance(m.node, Surface) and not m.unlit for m in (a.line, a.ticks, a.tip))
        assert np.allclose(a.line.node.scale[:2], .014) and np.allclose(b.line.node.scale[:2], .028)
        assert np.allclose((a.tip.node.scale, b.tip.node.scale), ((.07, .07, .22), (.14, .14, .44)))
        assert np.ptp(a.ticks._points(), 0)[:2] == pytest.approx((.11, .11)) and np.ptp(b.ticks._points(), 0)[:2] == pytest.approx((.22, .22))
        assert np.allclose(a.get_end(), b.get_end() - .22 * np.sign(b.get_end().astype(float)).clip(0))
    assert P.ThreeDAxes(stroke_width=4, y_axis_config={"thickness": .03}).y_axis.line.node.scale[0] == .03
    mixed = P.ThreeDAxes(thickness=.03, axis_config={"stroke_width": 1}, x_axis_config={"tick_size": .3})
    assert mixed.x_axis.line.get_stroke_width() == 1 and np.ptp(mixed.x_axis.ticks._points(), 0)[:2] == pytest.approx((.6, .6))
    size = [P.ThreeDAxes(numbers=True, thickness=.014)._plans[0].labels[0].mob.width, P.ThreeDAxes(numbers=True)._plans[0].labels[0].mob.width]
    assert size[0] == size[1]


def test_as_yet_what_nobody_says_a_width_of_is_a_rod(monkeypatch):
    monkeypatch.setattr(lines, "DRAWN", False)
    ax, curve = P.ThreeDAxes(grid=True, axis_config={"color": P.RED}), P.Curve3D(lambda t: (X.cos(t), X.sin(t), t), (0, 3))
    for a in ax.axes:
        assert all(isinstance(m.node, Surface) and not m.unlit and m.get_color() == P.RED for m in (a.line, a.ticks, a.tip))
        assert np.allclose(a.line.node.scale[:2], .014) and a.tip.node.scale[2] == .22
        assert np.ptp(a.ticks._points(), 0)[:2] == pytest.approx((.11, .11))
    assert isinstance(curve.node, Surface) and curve.casts_shadows and not curve.unlit and curve.get_color() == P.PURE_YELLOW
    tube = P.Curve3D(lambda t: (X.cos(t), X.sin(t), t), (0, 3), thickness=.02)
    assert np.allclose(curve._points(), tube._points())
    assert isinstance(P.Curve3D([(0, 0, 0), (1, 0, 1), (1, 2, 0)], roughness=.2).node, Surface)
    # and a word of a line asks for one
    assert isinstance(ax.grid.node, Lines)
    assert all(isinstance(m.node, Lines) for a in P.ThreeDAxes(stroke_width=2.5).axes for m in (a.line, a.ticks))
    assert isinstance(P.ThreeDAxes(y_axis_config={"stroke_width": 1}).y_axis.line.node, Lines)
    for word in ({"stroke_width": 4}, {"emission": P.YELLOW}, {"blend": "plus"}, {"motion_blur": 0}, {"smears": True}, {"cap_style": "round"}):
        assert isinstance(P.Curve3D([(0, 0, 0), (1, 0, 1)], **word).node, Lines)


@pytest.mark.parametrize("azimuth, elevation", [(-math.pi / 2, 0), (-1, .4), (0, .2), (2, -.7), (-math.pi / 2, 1.4)])
def test_a_tick_is_square_to_its_axis_as_it_is_seen_from_any_side(azimuth, elevation):
    ax = P.ThreeDAxes((0, 4), (-2, 2), (0, 3), 4, 4, 3).rotate(.3, axis=(1, 2, 0)).scale(1.3)
    view = P.Camera(look_at=(.4, 0, .5), distance=9, azimuth=azimuth, elevation=elevation)
    ax._seen_by(view)
    eye = now([t.value for t in view._target]) + 9 * now(view._axes()[0])
    for a in ax.axes:
        ends = rows(a.ticks).reshape(-1, 2, 3)
        along = now(a.get_end()) - now(a.get_start())
        for v, (p, q) in zip([v for v in a.get_tick_range() if v], ends, strict=True):
            assert np.allclose((p + q) / 2, now(a.n2p(v)))
            assert np.linalg.norm(q - p) == pytest.approx(2 * .09 * 1.3) and abs((q - p) @ along) < 1e-9
            assert abs((q - p) @ (eye - (p + q) / 2)) < 1e-9, "nothing of it goes away from who looks"


def test_a_grid_rules_the_planes_that_are_named():
    ax = P.ThreeDAxes((-1, 3, 1), (0, 2, 1), (0, 2, .5), 4, 2, 2, grid=True)
    q = rows(ax.grid).reshape(-1, 32, 3)
    want = [(ax.c2p(x, 0, 0), ax.c2p(x, 2, 0)) for x in (-1, 1, 2, 3)] + [(ax.c2p(-1, y, 0), ax.c2p(3, y, 0)) for y in (1, 2)]
    assert np.allclose(q[:, [0, -1]], np.array(want, float)) and ax.node.children[0] is ax.grid.node, "drawn first, so all else lies over it"
    assert ax.grid.get_stroke_width() == 1 and ax.grid.get_color() == P.GREY_C
    ax.rotate(1, axis=P.UP).shift(P.OUT)
    assert np.allclose(rows(ax.grid)[0], ax.c2p(-1, 0, 0).astype(float))
    walls = P.ThreeDAxes((0, 3, 1), (0, 2, 1), (0, 1, 1), 3, 2, 1, grid=("xz", "zy"), thickness=.02)
    assert len(rows(walls.grid)) == 32 * (3 + 1 + 2 + 1) and isinstance(walls.grid.node, Lines)
    assert P.ThreeDAxes().grid is None and P.ThreeDAxes(grid=False).grid is None
    from palladion.plot.scale import LogBase

    log = P.ThreeDAxes((0, 2, 1), (0, 1, 1), (0, 1, 1), grid=True, x_axis_config={"scaling": LogBase()})
    assert np.allclose(rows(log.grid)[0], log.c2p(10, 0, 0)) and np.allclose(rows(log.grid)[32], log.c2p(100, 0, 0))


def test_a_ruled_plane_turns_and_then_grows_about_its_middle(film):  # noqa: F811
    # Without ticks: the engine's box has them as they are drawn, Python's as far as they reach on any side.
    make = lambda: P.ThreeDAxes((-1, 3, 1), (0, 2, 1), (0, 2, 1), 4, 2, 2, grid=("xy", "xz"), axis_config={"include_ticks": False})  # noqa: E731
    ax = make()
    ax.grid.node.key = "grid"
    f = film(ax)(ax.animate.rotate(1., axis=(1, 1, 0)).scale(2.))
    M, place = f.world("grid", 16)
    want = make().rotate(1., axis=(1, 1, 0)).scale(2.).grid
    assert np.allclose(want.node.table.columns[0].values @ M.T + place, rows(want), atol=5e-4)


def test_what_is_said_of_a_stroke_is_said_of_all_of_a_drawn_axis():
    ax = P.ThreeDAxes().set_stroke(P.RED, 4, .5)
    for a in ax.axes:
        assert {m.get_color() for m in (a.line, a.ticks, a.tip)} == {P.RED} and a.line.get_stroke_width() == 4
        assert {m.node.base("opacity") for m in (a.line, a.ticks, a.tip)} == {.5}
    ax.x_axis.set(emission=P.YELLOW, emission_strength=3)
    tip = ax.x_axis.tip
    assert not tip.unlit and tip.emission_strength == ax.x_axis.line.emission_strength == 3 and not any(tip.node.base("base_color"))
    ax.x_axis.set(emission=None)
    assert tip.unlit and tip.get_color() == P.RED and any(tip.node.base("base_color")) and ax.x_axis.line.node.domain == SHOWN
    with pytest.raises(NotImplementedError, match="mesh lines"):
        P.ThreeDAxes(thickness=.02).set_stroke(P.RED, 4)


def test_what_a_tip_s_stroke_is_read_as_is_what_was_said_of_it(film):  # noqa: F811
    ax = P.ThreeDAxes(axis_config={"color": P.RED}).set_opacity(.4)
    tip = ax.x_axis.tip
    assert tip.get_stroke_opacity() == .4 and tip.get_stroke_color() == P.RED
    ax.fade(.5).fade(.5)
    for m in (ax.x_axis.line, ax.x_axis.ticks, tip):
        assert m.node.base("opacity") == pytest.approx(.1)
    other = P.ThreeDAxes(axis_config={"color": P.BLUE}).match_style(ax)
    assert {m.get_color() for a in other.axes for m in (a.line, a.ticks, a.tip)} == {P.RED}
    assert [m.node.base("opacity") for m in (other.x_axis.line, other.x_axis.tip)] == pytest.approx([.1, .1])
    ax.set_opacity(.4)
    tip.node.key, ax.x_axis.line.node.key = "tip", "line"
    f = film(ax)(ax.animate.fade(.5))
    assert np.ravel([f.ev.prop(key, "opacity", len(f.ev.frames) - 1) for key in ("tip", "line")]) == pytest.approx([.2, .2])


def test_a_tip_s_colour_changes_as_its_line_s(film):  # noqa: F811
    ax = P.ThreeDAxes(axis_config={"color": P.BLACK})
    ax.x_axis.tip.node.key, ax.x_axis.line.node.key = "tip", "line"
    f = film(ax)(ax.animate.set_color(P.WHITE))
    for frame in range(len(f.ev.frames)):
        line = f.ev.prop("line", "stroke_color", frame)
        assert f.ev.prop("tip", "base_color", frame) == pytest.approx(srgb_to_linear(tuple(line)), abs=1e-6)


def test_a_fill_and_a_lamp_are_nothing_of_drawn_axes():
    ax = P.ThreeDAxes(grid=True)
    for call in (lambda: ax.set_fill(P.RED), lambda: ax.animate.set_fill(P.RED), lambda: ax.x_axis.set(fill_color=P.RED)):
        with pytest.raises(NotImplementedError, match=r"no inside to fill.*set_color"):
            call()
    assert {m.get_color() for a in ax.axes for m in (a.line, a.tip)} == {P.WHITE}, "nor is a tip painted alone"
    for of in (ax, ax.x_axis.tip):
        with pytest.raises(DiagnosticError, match="no lamp shines"):
            of.set(unlit=False)
    with pytest.raises(DiagnosticError, match="roughness"):
        ax.set(roughness=.1)
    assert all(a.tip.unlit for a in ax.axes)
    ball = P.Sphere(unlit=True)
    P.Group(ax, ball).set(unlit=False)
    assert not ball.unlit and ax.x_axis.tip.unlit
    rods = P.ThreeDAxes(thickness=.014).set(unlit=True)
    assert all(m.unlit for m in (rods.x_axis.line, rods.x_axis.tip))


def test_the_lamps_that_come_by_themselves_stand_as_far_off_as_for_rods():
    def stand(*shown):
        s = P.Scene()
        s.add(*shown)
        return [(held(n, PropertyId.Translation), held(n, PropertyId.Rotation)) for n in lamps(s)]

    lit, rods = (stand(P.Sphere(radius=.3), P.ThreeDAxes(**made)) for made in ({}, {"thickness": .014}))
    assert len(lit) == len(rods) > 1
    for (at, turn), (their, turned) in zip(lit, rods):
        assert np.allclose(at, their, atol=.05 * np.linalg.norm(their)) and np.allclose(turn, turned, atol=.02)
    assert not stand(P.ThreeDAxes()), "and they are no reason to have any"


def test_a_copy_s_ticks_go_by_the_copy():
    ax = P.ThreeDAxes((0, 4), (-2, 2), (0, 3), 4, 4, 3)
    other = ax.copy().rotate(1, axis=(1, 1, 0)).shift((3, 0, 0))
    for a, b in zip(ax.axes, other.axes):
        p, q = rows(b.ticks).reshape(-1, 2, 3)[0]
        assert abs((q - p) @ (now(b.get_end()) - now(b.get_start())).astype(float)) < 1e-9
        assert a.line.node.table is b.line.node.table and a.ticks.node.table is not b.ticks.node.table
        columns = [e.owner.table for f in b.ticks.node.table.expressions() for e in X.leaves(f) if e.op == Op.Column]
        assert columns and all(t is b.ticks.node.table for t in columns)
    ball = P.Dot3D()
    held = P.Group(ball, P.Curve3D(lambda t: ball.live.get_center() * t)).copy()
    read = {e.owner.node for c in held[1].node.table.columns for root in c.formula for e in X.leaves(root) if e.op == Op.Read}
    assert read == {held[0].node}


def test_they_are_drawn_on_with_their_words_and_painted_while_the_scene_plays(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=10)
    ax = P.ThreeDAxes((0, 2), (0, 2), (0, 1), grid=True)
    for name in ("line", "ticks", "tip"):
        getattr(ax.x_axis, name).node.key = name
    ax.grid.node.key = "grid"
    s.add(P.Sphere())
    s.play(P.Create(ax), rate_func=P.linear)
    s.play(ax.animate.set_stroke(P.RED, 5, .5))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    look = lambda key, prop: np.array([ev.prop(key, prop, f) for f in range(len(ev.frames))], float).reshape(len(ev.frames), -1)  # noqa: E731
    first, last = look("ticks", "trim_start")[:, 0], look("ticks", "trim_end")[:, 0]
    assert np.allclose(first + last, 1) and first[0] == .5 and last[10] == 1, "from the axis to both sides"
    for part in ("line", "ticks"):
        assert look(part, "stroke_color")[20] == pytest.approx(tuple(P.RED), abs=1e-6)
        assert look(part, "stroke_width")[20, 0] == pytest.approx(.05)
    assert look("tip", "opacity")[20, 0] == pytest.approx(.5)
    assert look("grid", "stroke_width")[20, 0] == pytest.approx(.05)


def test_the_lamps_that_come_by_themselves_leave_out_what_stands_nobody_knows_where_yet():
    s, ball, arrow = P.Scene(), P.Sphere(), P.Arrow3D()
    arrow.always.move_to(ball.live.get_top())
    s.add(ball, P.Group(arrow))
    assert s.to_wire()


# -- the map ------------------------------------------------------------------------------------------------------------------------
def test_the_map_and_its_inverse():
    rng = np.random.default_rng(2)
    ax = P.ThreeDAxes(x_range=(-1, 5), y_range=(2, 9, 1), z_range=(-3, 0, 1), x_length=6)
    ax.rotate(0.7, axis=(1, 2, 0.5)).scale(1.3).shift((1, -2, 0.4))
    unit = [a.get_unit_size() for a in ax.get_axes()]
    assert np.allclose(unit, (1.3, 1.3 * 10.5 / 7, 1.3 * 6.5 / 3))
    p, q = rng.uniform(-3, 3, (2, 3))
    assert np.allclose(ax.p2c(ax.c2p(*p)), p) and np.allclose(ax.c2p(*ax.p2c(q)), q)
    assert math.isclose(np.linalg.norm(ax.c2p(1, 4, -1) - ax.c2p(2, 4, -1)), unit[0])
    assert np.allclose(ax.c2p(np.array([p, q])), [ax.c2p(*p), ax.c2p(*q)])
    assert np.allclose(ax.c2p(3, 2, 0), ax.x_axis.n2p(3)) and np.allclose(ax.x_axis.p2n(ax.c2p(3, 5, -1)), 3)
    t = P.ValueTracker(4)
    assert np.allclose(now(ax.c2p(t.value, 3, -1)), ax.c2p(4, 3, -1))


def test_they_stand_as_manim_s_do():
    ax = P.ThreeDAxes()
    assert np.allclose(ax.c2p(0, 0, 0), 0) and np.allclose(ax.c2p(6, 5, 4), (5.25, 5.25, 3.25))
    ax = P.ThreeDAxes(x_range=(0, 4), y_range=(0, 2), z_range=(0, 3))
    assert np.allclose(ax.c2p(2, 1, 0), 0) and np.allclose(ax.get_origin(), (-5.25, -5.25, 0))


def test_equal_units():
    ax = P.ThreeDAxes(x_range=(0, 4), y_range=(-2, 2), z_range=(0, 10), equal_units=True)
    assert np.allclose([a.get_unit_size() for a in ax.get_axes()], 0.65)


def test_a_step_that_is_not_given_is_round_and_not_crowded():
    ax = P.ThreeDAxes(x_range=(0, 4), y_range=(0, 1000), z_range=(-2, 2, 0.25))
    assert list(ax.x_axis.get_tick_range()) == [0, 0.5, 1, 1.5, 2, 2.5, 3, 3.5, 4]
    assert len(ax.y_axis.get_tick_range()) == 11 and len(ax.z_axis.get_tick_range()) == 17


def test_words_never_cross_their_axis():
    ax = P.ThreeDAxes(x_range=(0, 4), y_range=(-2, 2), z_range=(0, 3), names=("x", "a long name", "$z$"), numbers=True)
    ax.rotate(0.3, axis=P.RIGHT)
    low = 9.0
    for turn in np.linspace(0, 2 * math.pi, 41):
        view = P.Camera(look_at=(0.4, 0, 0.5), distance=17, azimuth=0.1 + turn, elevation=0.5)
        ax._eye.takes(view)
        for axis, name in zip(ax.get_axes(), (ax.x_name, ax.y_name, ax.z_name)):
            a, b = (now(view.project(p))[:2] for p in axis.get_start_and_end())
            for words in (name, *(axis.numbers or ())):
                half, at = np.array((float(words.width), float(words.height))) / 2, where(words)
                line = a + np.linspace(0, 1, 400)[:, None] * (b - a)
                inside = (np.abs(line - at) < half - 1e-6).all(1)
                assert not inside.any(), (turn, words)
                low = min(low, np.abs(np.cross(np.append(b - a, 0), np.append(at - a, 0))[2]) / np.linalg.norm(b - a))
    assert low < 0.2  # near it, the name in line with it


def test_words_take_the_scene_s_camera_and_stay_out_of_its_box():
    ax = P.ThreeDAxes(names=("x", "y", "z"), numbers=(True, False, {1: "one"}))
    bare = P.ThreeDAxes()
    assert np.allclose([ax.width, ax.depth, *ax.get_center()], [bare.width, bare.depth, *bare.get_center()])
    before = where(ax.x_name)
    scene = P.Scene(camera=P.Camera(azimuth=90 * P.DEGREES, elevation=0.2))
    scene.add(ax)
    scene.to_wire()
    assert np.linalg.norm(where(ax.x_name) - before) > 1
    assert np.allclose(where(ax.x_name)[1], now(scene.camera.project(ax.x_axis.get_end()))[1], atol=0.02)
    assert len(ax.z_axis.numbers) == 1 and ax.y_axis.numbers is None


def test_the_numbers_side():
    def side(azimuth, **kw):
        ax = P.ThreeDAxes(numbers=(True, False, True), **kw)
        view = P.Camera(azimuth=azimuth, elevation=0.4)
        ax._seen_by(view)
        words = ax.x_axis.numbers[2]
        return where(words) - now(view.project(ax.x_axis.n2p(-4)))[:2], where(ax.z_axis.numbers[0])[0]

    assert side(-math.pi / 2)[0][1] < 0 and side(math.pi / 2)[0][1] < 0
    assert side(-math.pi / 2, x_axis_config={"label_direction": P.UP})[0][1] > 0
    assert side(0)[0][0] < 0 and side(0)[1] < 0  # an axis that points at the camera: at its left


def test_a_camera_that_looks_at_a_thing_and_one_that_is_not_stated():
    ax, ball = P.ThreeDAxes(numbers=(True, False, False)), P.Sphere()
    scene = P.Scene()
    scene.add(ax, ball)
    scene.camera.look_at = ball
    scene.camera.azimuth = math.pi / 2
    assert scene.to_wire() and now([ax._sides[0].node.value[0]])[0] == 1  # and -1 as made
    other, plain = ax.copy(), P.Scene()  # another scene, seen as one that states no camera
    other.rotate(P.PI, axis=P.OUT)
    plain.add(other)
    plain.to_wire()
    a, b = (now(P.Camera().project(p))[:2] for p in (other.x_axis.n2p(-4), other.x_axis.n2p(4)))
    for at, words in ((a, other.x_axis.numbers[2]), (b, other.x_axis.numbers[9])):
        assert (where(words) - at)[1] < 0 and np.linalg.norm(where(words) - at) < 0.6


def test_plots_over_a_logarithmic_axis():
    from palladion.plot.scale import LogBase

    ax = P.ThreeDAxes(x_range=(1, 3), y_range=(0, 2), z_range=(0, 1), x_axis_config={"scaling": LogBase()})
    for made in (ax.plot(lambda x: x / 500), ax.plot_surface(lambda x, y: x / 1000)):
        assert np.allclose([made.get_left()[0], made.get_right()[0]], [ax.c2p(10, 0, 0)[0], ax.c2p(1000, 0, 0)[0]], atol=0.03)
    assert np.allclose(ax.plot(lambda x: 1, x_range=(100, 1000)).get_left()[0], ax.c2p(100, 0, 0)[0], atol=0.03)


def test_a_turn_moves_the_lines_and_the_words_stay_upright_beside_them(film):  # noqa: F811
    ax = P.ThreeDAxes(names=(P.Square(0.4, key="name"), None, None), key="ax")
    f = film(ax)(P.Rotate(ax, 1, axis=(1, 1, 0)), ax.animate.scale(0.5).shift(P.UP))
    half, places = 0.5 * ax.x_axis._reach, set()
    for frame in (0, 6, 9, 15, 20, 26):
        M, middle = f.world("name", frame)
        assert np.allclose(M, np.identity(3))
        A, place = f.world("x_axis", frame)
        a, b = (now(f.scene.camera.project(place + A[:, 2] * z))[:2] for z in (half, 2 * half))
        way, out = (b - a) / np.linalg.norm(b - a), middle[:2] - b
        assert abs(way[0] * out[1] - way[1] * out[0]) < 0.02 and 0.2 < way @ out < 0.6
        places.add(tuple(middle.round(3)))
    assert len(places) == 6


def test_plots_are_where_the_map_says():
    ax = P.ThreeDAxes(x_range=(0, 4), y_range=(-2, 2), z_range=(0, 3)).shift((0, 0, 1))
    hill = ax.plot_surface(lambda x, y: x * y / 4)
    corner = hill._points()
    assert np.abs(corner - ax.c2p(4, 2, 2)).sum(1).min() < 1e-9
    curve = ax.plot(lambda x: x / 2 - 1)
    ends = [np.abs(curve._points() - ax.c2p(*p)).max(1).min() for p in ((0, -1, 0), (4, 1, 0))]
    assert max(ends) < 0.03


@pytest.mark.parametrize("make, says", [
    (lambda: P.ThreeDAxes(names=("x", "y")), "three axes"), (lambda: P.ThreeDAxes(x_range=(3, 1)), "low"),
    (lambda: P.ThreeDAxes(x_range=(0, 1, 2, 3)), "low, high"), (lambda: P.ThreeDAxes(axis_config={"tip_shape": 3}), "tip_shape"),
    (lambda: P.ThreeDAxes(z_length=0), "above 0"), (lambda: P.ThreeDAxes(stroke_width=2, thickness=.1), "two widths"),
    (lambda: P.ThreeDAxes(axis_config={"stroke_width": 2, "thickness": .1}), "two widths"), (lambda: P.ThreeDAxes(thickness=0), "thickness"),
    (lambda: P.ThreeDAxes(thickness=P.ValueTracker(.1).value), "thickness.*one shape"), (lambda: P.ThreeDAxes(axis_config={"tick_size": -1}), "tick_size"),
    (lambda: P.ThreeDAxes(grid="xq"), "grid"), (lambda: P.ThreeDAxes(grid=("xy", "xx")), "grid"), (lambda: P.ThreeDAxes(grid=3), "grid")])
def test_what_they_cannot_be_is_named(make, says):
    with pytest.raises((DiagnosticError, ValueError), match=says):
        make()


def test_the_guides_scene_is_the_example_the_gate_draws():
    root = Path(__file__).resolve().parents[4]
    guide = (root / "docs/authoring.md").read_text().split("## A scene in 3D")[1].split("```python\n")[1].split("```")[0]
    example = (root / "examples/disc_method/scene.py").read_text().replace("  # noqa: E402", "")
    assert example.replace('if __name__ == "__main__":\n    P.run(scene)', "P.run(scene)").endswith(guide)


def test_what_the_guide_writes_of_curves_and_axes_can_be_written(monkeypatch):
    monkeypatch.setattr(lines, "DRAWN", False)  # which the guide says
    text = (Path(__file__).resolve().parents[4] / "docs/authoring.md").read_text().split("## A scene in 3D")[1]
    said = [code for word in ("Curves", "Axes") for code in re.findall("`([^`]+)`", text.split(f"\n- **{word}")[1].split("\n")[0])]
    names = dict(P=P, X=X, points=[(0, 0, 0), (1, 0, 1), (1, 2, 0)], a=(0, 0, 0), b=(1, 1, 1), ax=P.ThreeDAxes(grid=True),
                 track=P.Curve3D(lambda t: (t, t * t, 0)), share=P.ValueTracker(.5))
    made = [eval(code, names) for code in said if re.match(r"(P|ax|track)\.", code)]
    assert len(made) == 11 and isinstance(made[0].node, Surface) and isinstance(made[7].x_axis.line.node, Surface)
    assert names["ax"].grid.get_stroke_width() == 1.5
