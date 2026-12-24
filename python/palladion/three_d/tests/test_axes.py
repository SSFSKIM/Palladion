"""Axes in space: the map between their numbers and the scene, and words that stay beside them whoever looks."""

import math
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.mobject.frame import quaternion_matrix

from .test_turning import film, pld_ir  # noqa: F401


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
    (lambda: P.ThreeDAxes(x_range=(0, 1, 2, 3)), "low, high"), (lambda: P.ThreeDAxes(axis_config={"stroke_width": 3}), "stroke_width"),
    (lambda: P.ThreeDAxes(z_length=0), "above 0")])
def test_what_they_cannot_be_is_named(make, says):
    with pytest.raises((DiagnosticError, ValueError), match=says):
        make()


def test_the_guides_scene_is_the_example_the_gate_draws():
    root = Path(__file__).resolve().parents[4]
    guide = (root / "docs/authoring.md").read_text().split("## A scene in 3D")[1].split("```python\n")[1].split("```")[0]
    example = (root / "examples/disc_method/scene.py").read_text().replace("  # noqa: E402", "")
    assert example.replace('if __name__ == "__main__":\n    P.run(scene)', "P.run(scene)").endswith(guide)
