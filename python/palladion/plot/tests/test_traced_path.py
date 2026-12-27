"""`TracedPath` (plot/trail.py, timeline/trails.py): the drawn line, read from built packages."""

from __future__ import annotations

import json
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.ink import middle
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.core import nodes as N
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import trails

FPS = 30


def _num(v) -> float:
    return float.fromhex(v) if isinstance(v, str) else float(v)


class Film:
    """What each frame of a built scene draws: a trail's vertices, and where a node is."""

    def __init__(self, scene, build, tmp_path):
        built = build(scene)
        assert built.returncode == 0, built.stderr
        self.read(built.args[0], tmp_path / "scene.pldn")

    def read(self, exe, path):
        self.nodes = json.loads(subprocess.run([exe, "dump", str(path)], capture_output=True, text=True,
                                               check=True).stdout)["composition"]["nodes"]
        got = subprocess.run([exe, "evaluate", str(path)], capture_output=True, text=True)
        assert got.returncode == 0, got.stderr
        self.frames = [json.loads(line)["nodes"] for line in got.stdout.splitlines()]
        read = container.read(path.read_bytes())
        baked = fb.ScenePackage.GetRootAs(read.ir, 0).Baked()
        self.lines = []
        for i in range(baked.TrailsLength() if baked is not None else 0):
            t = baked.Trails(i)
            data = next(x for x in read.resources[t.Path().Index()]
                        if isinstance(x, (bytes, bytearray, memoryview)) and len(x) > 40)
            self.lines.append((self.nodes[t.Node()]["id"],
                               fb.PathData.GetRootAs(data, 0).PointsAsNumpy().reshape(-1, 2)))

    def at(self, frame: int, key: str) -> dict:
        return self.frames[frame][str(next(n["id"] for n in self.nodes if n.get("key") == key))]

    def place(self, frame: int, key: str) -> np.ndarray:
        """The node's origin in the scene, the centre of the shapes placed here."""
        return np.array([_num(self.at(frame, key)["world"][i]) for i in (12, 13)])

    def pieces(self, frame: int) -> list:
        """The vertices on screen of each piece of line drawn, in the scene's coordinates."""
        out = []
        for node, points in self.lines:
            n = self.frames[frame][str(node)]
            g = n["geometry"]
            if g["kind"] == "Trail" and g["last"] and n["visible"]:
                w = [_num(x) for x in n["world"]]
                p = points[g["first"] - 1:g["last"] + 1]
                out.append(p @ np.array([[w[0], w[1]], [w[4], w[5]]]) + [w[12], w[13]])
        return out

    def end(self, frame: int, k: int = -1) -> np.ndarray:
        return self.pieces(frame)[k][-1]


@pytest.fixture
def laid_out(release, tmp_path, pld_ir):  # noqa: F811
    """A scene built with the layout stage, which places a row's items."""
    def film(scene):
        built = Film.__new__(Film)
        built.read(pld_ir, _run(scene, tmp_path, pld_ir).package)
        return built

    return film


@pytest.fixture
def film(pld_ir_build, tmp_path):
    return lambda scene: Film(scene, pld_ir_build, tmp_path)


def start(at=(2.0, 0.0), **kw):
    """A scene, and a dot drawn about its node's origin, so that the node's place is its centre."""
    dot = P.Dot(key="dot")
    dot.node.translation = (*at, 0.0)
    return P.Scene(fps=FPS), dot, P.TracedPath(dot, stroke_color=P.YELLOW, **kw)


def under(f: Film, frames=None, key: str = "dot", k: int = -1) -> None:
    for i in range(2, len(f.frames)) if frames is None else frames:
        np.testing.assert_allclose(f.end(i, k), f.place(i, key), atol=1e-9, err_msg=f"frame {i}")


# -- the line, and what never needs an edit -------------------------------------------------------


def test_the_line_ends_under_the_point_at_every_frame_and_a_whole_turn_closes(film) -> None:
    s, dot, trail = start()
    s.add(trail, dot)
    s.play(P.Rotate(dot, P.TAU, about_point=P.ORIGIN, run_time=1, rate_func=P.linear))
    s.wait(0.5)
    f = film(s)
    under(f)
    line, = f.pieces(45)
    np.testing.assert_allclose(line[[0, -1]], [[2, 0], [2, 0]], atol=1e-9)
    np.testing.assert_allclose(np.hypot(*line.T), 2, atol=1e-9)
    assert len(f.pieces(10)[0]) == 11  # the line drawn so far, a vertex a frame


@pytest.mark.parametrize("motions", [
    lambda d: [d.animate(run_time=0.5).shift(P.UP), d.animate(run_time=0.5).shift(P.LEFT)],
    lambda d: [d.animate(run_time=0.2).shift(P.LEFT), P.Wait(0.3), d.animate(run_time=1).shift(P.UP)],
    lambda d: [P.MoveAlongPath(d, P.Circle(2.0), run_time=0.6), P.Rotate(d, -P.PI, about_point=P.ORIGIN, run_time=0.4)],
])
def test_other_motions_need_no_change_of_the_trail_in_either_notation(film, motions) -> None:
    played, dot, trail = start()
    played.add(trail, dot)
    for m in motions(dot):
        played.play(m)
    f = film(played)
    under(f)

    s, dot, trail = start()
    s.add(trail, dot)
    s.timeline = P.Sequential(*motions(dot))
    g = film(s)
    for i in range(2, len(f.frames)):
        np.testing.assert_allclose(g.pieces(i)[0], f.pieces(i)[0], atol=1e-9)


def test_what_can_be_traced(film) -> None:
    s = P.Scene(fps=FPS)
    a, b, t = P.Dot(P.LEFT), P.Dot(P.RIGHT), P.ValueTracker(0)
    ax = P.Axes(x_range=(0, 4), y_range=(0, 4), tips=False)
    g = ax.plot(lambda x: x * x / 4)
    rod = P.Line(a.live.get_center(), b.live.get_center())
    of = [P.TracedPath(p) for p in (a, a.live.get_right(), a.get_center, lambda: a.get_center() + P.UP, rod,
                                    ax.live.i2gp(t.value, g.live), a.live.get_center)]
    s.add(t, ax, g, rod, a, b, *of)
    s.play(a.animate.shift(P.UP), b.animate.shift(2 * P.UP), t.animate.set_value(2))
    f = film(s)
    want = [(-1, 1), (-0.92, 1), (-1, 1), (-1, 2), (0, 1.5), ax.c2p(2, 1)[:2], (-1, 1)]
    np.testing.assert_allclose([line[-1] for line in f.pieces(30)], want, atol=1e-6)


# -- when -------------------------------------------------------------------------------------------


def test_it_traces_from_where_it_comes_on_and_goes_on_while_faded_out(film) -> None:
    s, dot, trail = start()
    s.add(dot)
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    s.play(P.FadeIn(trail, run_time=0.2), dot.animate(run_time=0.5).shift(P.LEFT))
    s.play(P.FadeOut(trail, run_time=0.2))
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    s.play(P.FadeIn(trail, run_time=0.2))
    f = film(s)
    assert not any(f.pieces(i) for i in (0, 10, 14))
    np.testing.assert_allclose(f.pieces(20)[0][0], (2, 1), atol=1e-9)
    assert not f.pieces(45)
    under(f, range(17, 36))
    under(f, range(53, 58))
    assert any(np.allclose(p, (1, 1.5), atol=0.1) for p in f.pieces(57)[0])  # what it traced unseen


def test_until_ends_the_line_which_stays(film) -> None:
    s, dot, trail = start()
    up = dot.animate(run_time=0.5).shift(P.UP)
    s.add(trail, dot)
    s.play(up)
    s.play(dot.animate(run_time=0.5).shift(P.LEFT))
    assert trail.until(up.end) is trail  # after the play too
    f = film(s)
    under(f, range(2, 16))
    np.testing.assert_allclose(f.end(29), (2, 1), atol=1e-9)

    s, dot, trail = start()
    s.add(trail.until(0.5), dot)
    s.play(dot.animate(rate_func=P.linear).shift(P.UP))
    np.testing.assert_allclose(film(s).end(30), (2, 0.5), atol=1e-9)


def test_until_before_the_trail_comes_on_is_refused(pld_ir_build) -> None:
    s, dot, trail = start()
    s.add(dot)
    up = dot.animate.shift(P.UP)
    s.play(up)
    s.play(P.Add(trail))
    trail.until(up.end)
    s.play(dot.animate.shift(P.UP))
    with pytest.raises(trails.TraceRefused, match="it would draw nothing"):
        pld_ir_build(s)


# -- where: in a group --------------------------------------------------------------------------------


@pytest.mark.parametrize("change", [
    lambda g: g.animate.scale(0.5),
    lambda g: g.animate.scale(0.5).shift(P.UP + P.RIGHT),
    lambda g: g.animate.to_corner(P.UL),
    lambda g: P.Rotate(g, 1.0),
    lambda g: P.Indicate(g),
    lambda g: P.FadeOut(g, shift=P.UP, scale=0.5),
])
def test_a_group_carries_the_line_and_the_next_ink_lands_under_the_point(film, change) -> None:
    s, dot, trail = start()
    box = P.Square(2.0, key="box")
    g = P.VGroup(box, dot, trail)
    s.add(g)
    s.play(P.Rotate(dot, P.PI, about_point=P.ORIGIN, run_time=0.5))
    s.play(change(g))
    if not isinstance(change(P.Square()), P.FadeOut):
        s.play(dot.animate(run_time=0.5).shift(P.DOWN))
    f = film(s)
    under(f, range(2, len(f.frames) - 1))

    def held(i) -> np.ndarray:  # the first half turn, in the box's own coordinates
        w = [_num(x) for x in f.at(i, "box")["world"]]
        return (f.pieces(i)[0][:15] - [w[12], w[13]]) @ np.linalg.inv(np.array([[w[0], w[1]], [w[4], w[5]]]))

    for i in (20, 30, 40):
        np.testing.assert_allclose(held(i), held(15), atol=1e-9)


@pytest.mark.parametrize("intro", [P.Create, P.GrowFromCenter, P.FadeIn])
def test_an_introduction_of_the_group_leaves_no_scribble(film, intro) -> None:
    s, dot, trail = start()
    s.play(intro(P.VGroup(P.Square(), dot, trail), run_time=0.5))
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    f = film(s)
    under(f, range(3, 31))
    np.testing.assert_allclose(f.pieces(14)[0], np.broadcast_to(f.place(14, "dot"), f.pieces(14)[0].shape), atol=1e-9)


# -- jumps, a line that dissolves, paint ---------------------------------------------------------------


def test_a_change_made_at_once_lifts_the_pen(film) -> None:
    s, dot, trail = start()
    s.add(trail, dot)
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    s.play(dot.animate(run_time=0).move_to(3 * P.LEFT))
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    before, after = film(s).pieces(30)
    np.testing.assert_allclose(before[[0, -1]], [(2, 0), (2, 1)], atol=1e-9)
    np.testing.assert_allclose(after[[0, -1]], [(-3, 0), (-3, 1)], atol=1e-9)


def test_a_dissolving_line_keeps_its_last_seconds_and_goes(film) -> None:
    s, dot, trail = start((0.0, 0.0), dissipating_time=0.2)
    s.add(trail, dot)
    s.play(dot.animate(rate_func=P.linear).shift(P.RIGHT))
    s.wait(0.5)
    f = film(s)
    assert len(f.pieces(20)[0]) == 6  # five segments, a frame each: Manim's rule for 0.2 s
    np.testing.assert_allclose(f.pieces(20)[0][[0, -1], 0], [15 / 30, 20 / 30], atol=1e-9)
    np.testing.assert_allclose(np.ptp(f.pieces(40)[0], axis=0), 0, atol=1e-9)


def test_its_paint_changes_as_any_stroke(film) -> None:
    s, dot, trail = start(stroke_width=6, stroke_opacity=0.5)
    s.add(trail, dot)
    s.play(dot.animate.shift(P.UP), trail.animate.set_stroke(P.RED, width=2))
    f = film(s)
    line = f.lines[0][0]

    def paint(i) -> tuple:
        p = f.frames[i][str(line)]["properties"]
        return [round(_num(v if not isinstance(v, list) else v[0]), 6)
                for v in (p["stroke_width"], p["stroke_opacity"])]

    assert paint(0) == [0.06, 0.5] and paint(29)[0] < 0.021


def test_a_line_begins_and_goes_on_where_the_frames_show_the_point(film) -> None:
    for wait in (0, 0.5):  # the path begins elsewhere: at frame 0, and with a line already there
        s, dot, trail = start()
        s.add(trail, dot)
        if wait:
            s.wait(wait)
        s.play(P.MoveAlongPath(dot, P.Circle(1), rate_func=P.linear))
        f = film(s)
        under(f)
        np.testing.assert_allclose(np.hypot(*f.pieces(len(f.frames) - 1)[-1].T), 1, atol=1e-3)


def test_a_motion_that_carries_on_does_not_part_the_line(film) -> None:
    s, dot, trail = start()
    s.add(trail, dot)
    s.play(dot.animate(run_time=0.3).shift(P.UP))
    s.play(P.Rotate(dot, 1.0, about_point=P.ORIGIN, run_time=0.3))
    s.play(P.Indicate(dot, run_time=0.3))
    s.play(dot.animate(run_time=0.3).move_to(P.LEFT))
    assert len(film(s).lines) == 1


def test_moving_the_line_aside_at_once_lifts_the_pen(film) -> None:
    s, dot, trail = start()
    s.add(dot, trail)
    s.play(dot.animate(run_time=0.5, rate_func=P.linear).shift(P.RIGHT))
    s.play(trail.animate(run_time=0).shift(P.UP))
    s.play(dot.animate(run_time=0.5, rate_func=P.linear).shift(P.RIGHT))
    before, after = film(s).pieces(30)
    np.testing.assert_allclose(before[:, 1], 1, atol=1e-9)
    np.testing.assert_allclose(after[:, 1], 0, atol=1e-9)


@pytest.mark.parametrize("intro", [lambda t: P.GrowFromCenter(t), lambda t: P.FadeIn(t, scale=0.5),
                                   lambda t: P.FadeIn(t, shift=P.UP)])
def test_a_trail_brought_on_by_itself_stays_at_a_dot_that_rests(film, intro) -> None:
    for wait in (0, 0.5):
        s, dot, trail = start()
        s.add(dot)
        if wait:
            s.wait(wait)
        s.play(intro(trail))
        s.wait(0.2)
        f = film(s)
        last = f.pieces(len(f.frames) - 1)[0]
        assert np.ptp(last, axis=0)[0] < 1e-6 and abs(last[-1] - (2, 0)).max() < 1e-6


# -- what reads the line --------------------------------------------------------------------------------


def test_a_label_can_follow_its_box(film) -> None:
    s, dot, trail = start()
    label = P.Square(0.2, key="label")
    label.always.next_to(trail, P.UP, buff=0.1)
    s.add(trail, dot, label)
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    s.play(dot.animate(run_time=0.5).shift(2 * P.RIGHT))
    f = film(s)
    np.testing.assert_allclose([f.place(i, "label") - f.place(0, "label") for i in (15, 30)], [(0, 1), (1, 1)],
                               atol=1e-6)


def test_its_box_is_that_of_the_line_drawn(film) -> None:
    def label(build, **kw):
        s, dot, trail = start((0.0, 0.0), **kw)
        mark = P.Dot(key="mark")
        s.add(dot, trail, mark)
        build(s, dot, trail, mark)
        f = film(s)
        return f, f.place(len(f.frames) - 1, "mark")

    # placed before there is a line: at the point
    _, at = label(lambda s, d, t, m: s.play(m.animate.next_to(t, P.UP, buff=0.42)))
    np.testing.assert_allclose(at, (0, 0.5), atol=1e-6)

    # a line that dissolves: what is left of it
    def follow(s, dot, trail, mark):
        s.play(dot.animate(rate_func=P.linear).shift(4 * P.RIGHT))
        s.wait(0.5)
        s.play(mark.animate.move_to(trail))

    _, at = label(follow, dissipating_time=0.2)
    np.testing.assert_allclose(at, (4, 0), atol=1e-6)

    # one turned in its group: its own extent, not a turned box's
    def turned(s, dot, trail, mark):
        s.play(dot.animate(run_time=0.5).shift(P.RIGHT + P.UP))
        s.play(P.Rotate(P.VGroup(dot, trail), P.PI / 4, about_point=P.ORIGIN))
        s.play(mark.animate.move_to(trail))

    f, at = label(turned)
    line = f.pieces(len(f.frames) - 1)[0]
    np.testing.assert_allclose(at, (line.min(0) + line.max(0)) / 2, atol=1e-6)


def test_python_has_no_points_or_place_of_a_line_that_grows() -> None:
    s, dot, trail = start()
    g = P.VGroup(P.Square(), dot, trail)
    g.move_to(P.ORIGIN)  # before the scene plays there is no line
    for read in (trail.get_center, lambda: trail.width, trail.get_start, lambda: trail.points):
        with pytest.raises(DiagnosticError, match="grows as the scene plays"):
            read()
    with pytest.raises(NotImplementedError, match="grows as the scene plays"):
        trail.live.get_end()
    s.add(g)
    s.play(dot.animate.shift(P.UP))
    for read in (g.get_center, lambda: P.Dot().next_to(g), lambda: P.SurroundingRectangle(trail)):
        with pytest.raises(DiagnosticError, match="Read it without the trail"):
            read()
    assert trail.get_stroke_width() == 2
    np.testing.assert_allclose(dot.get_center()[:2], np.array(dot.base.get_center())[:2] + (0, 1), atol=1e-9)


def test_a_copy_of_the_trail_traces_what_it_does_and_one_of_the_group_its_own_dot(film) -> None:
    s, dot, trail = start()
    g = P.VGroup(dot, trail)
    other = g.copy()
    other[0].node.key = "other"
    s.add(g, other, trail.copy())
    s.play(dot.animate(run_time=0.5).shift(P.UP), other[0].animate(run_time=0.5).shift(P.LEFT))
    f = film(s)
    for k, key in enumerate(("dot", "other", "dot")):
        under(f, key=key, k=k)


# -- what is refused, and what to write -------------------------------------------------------------------


@pytest.mark.parametrize(("target", "error", "match"), [
    (lambda d: d.get_center(), ValueError, "pass the dot itself"),
    (lambda d: P.ValueTracker(1), TypeError, "Give the point it drives"),
    (lambda d: 3, TypeError, "traces an object, a live point"),
    (lambda d: (lambda: 3), TypeError, "not int"),
])
def test_what_is_no_moving_point_is_refused(target, error, match) -> None:
    with pytest.raises(error, match=match):
        P.TracedPath(target(P.Dot()))


@pytest.mark.parametrize("end", [
    lambda t: t.clear_updaters(), lambda t: t.suspend_updating(), lambda t: t.remove_updater(t.update_path),
    lambda t: P.VGroup(t).clear_updaters(),
])
def test_manims_way_to_end_it_names_until(end) -> None:
    with pytest.raises(trails.TraceRefused, match=r"trail\.until\(move\.end\)"):
        end(P.TracedPath(P.Dot()))


def test_until_takes_a_point_in_time() -> None:
    dot = P.Dot()
    with pytest.raises(TypeError, match=r"until\(move\.end\)"):
        P.TracedPath(dot).until(dot.animate.shift(P.UP))
    with pytest.raises(ValueError, match="above 0"):
        P.TracedPath(dot, dissipating_time=-1)


@pytest.mark.parametrize(("change", "match"), [
    (lambda d, t: P.Uncreate(t), "FadeOut"),
    (lambda d, t: P.Uncreate(P.VGroup(d, t)), "FadeOut"),
    (lambda d, t: P.ShowPassingFlash(t), "drawn whole"),
    (lambda d, t: P.ApplyWave(t), "drawn whole"),
    (lambda d, t: P.Transform(t, P.Square()), "FadeOut"),
])
def test_what_a_trail_cannot_do_names_what_to_write(change, match) -> None:
    s, dot, trail = start()
    s.add(trail, dot)
    s.play(dot.animate.shift(P.UP))
    s.play(change(dot, trail))
    with pytest.raises(trails.TraceRefused, match=match):
        s.to_wire()


def test_a_line_that_would_keep_no_segment_is_refused() -> None:
    s, dot, trail = start(dissipating_time=0.01)
    s.add(trail, dot)
    s.play(dot.animate.shift(P.UP))
    with pytest.raises(trails.TraceRefused, match="keeps no segment at 30 fps"):
        s.to_wire()


def test_a_trail_follows_the_middle_of_what_changes_shape(film, pld_ir, tmp_path) -> None:  # noqa: F811
    s, dot, trail = start()
    s.add(trail, dot)
    s.play(dot.animate.shift(P.UP))
    s.play(P.Transform(dot, P.Square()))
    s.play(dot.animate.shift(P.RIGHT))
    f, drawn = film(s), Evaluated(pld_ir, s, tmp_path, name="drawn")
    for i in range(2, len(f.frames)):
        np.testing.assert_allclose(f.end(i), middle(drawn, i, dot)[:2], atol=1e-6, err_msg=f"frame {i}")


def test_a_group_with_a_shape_that_changed_scales_about_its_middle(film) -> None:
    s, dot, trail = start()
    sq = P.Square()
    g = P.VGroup(sq, dot, trail)
    s.add(g)
    s.play(P.Transform(sq, P.Circle()), dot.animate.shift(P.UP))
    s.play(g.animate.scale(0.5))
    f = film(s)
    under(f)
    c = np.array([(P.DEFAULT_DOT_RADIUS + 2 - 1) / 2, P.DEFAULT_DOT_RADIUS / 2])  # the circle, the dot and its trail
    np.testing.assert_allclose(f.place(len(f.frames) - 1, "dot"), (c + (2, 1)) / 2, atol=1e-6)


def test_where_a_trail_cannot_be_drawn() -> None:
    for place in (lambda *m: P.Flex(*m), lambda *m: P.InWorld(P.VGroup(*m))):
        s, dot, trail = start()
        s.add(place(dot, trail))
        s.play(dot.animate.shift(P.UP))
        with pytest.raises(trails.TraceRefused):
            s.to_wire()
    s, dot, trail = start()
    s.core.root.add(N.Camera())
    s.add(dot, trail)
    s.play(dot.animate.shift(P.UP))
    with pytest.raises(trails.TraceRefused, match="ParametricFunction"):
        s.to_wire()


def test_a_scene_writes_the_same_bytes_twice() -> None:
    s, dot, trail = start(dissipating_time=0.5)
    s.add(P.VGroup(dot, trail))
    s.play(dot.animate.shift(P.UP))
    assert s.to_wire() == s.to_wire()


def test_the_trace_keeps_the_moved_binding_after_the_clip(film):
    s = P.Scene(fps=FPS)
    t = P.ValueTracker(0.)
    d = P.Dot((t.value, 0., 0.), key="dot")
    s.add(t, P.TracedPath(d), d)
    s.play(t.animate(rate_func=P.linear).set_value(1))
    s.play(d.animate(rate_func=P.linear).shift(P.UP))
    s.play(t.animate(rate_func=P.linear).set_value(2))
    f = film(s)
    under(f)
    np.testing.assert_allclose(f.end(90), [2., 1.], atol=1e-9)


def test_until_a_moment_beside_an_animations_edge_ends_there(film):
    for edge, later, frame in (("end", -.5, 15), ("start", .5, 15), ("end", .2, 36)):
        s, dot, trail = start()
        move = dot.animate(rate_func=P.linear).shift(P.UP)
        s.add(trail, dot)
        s.play(move)
        s.play(dot.animate(rate_func=P.linear).shift(P.UP))
        trail.until(getattr(move, edge) + later)
        f = film(s)
        np.testing.assert_allclose(f.end(59), (2, frame / 30), atol=1e-9)


def test_a_move_shorter_than_a_frame_lifts_the_pen(film):
    s, dot, trail = start()
    s.add(trail, dot)
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    s.play(dot.animate(run_time=0.001).move_to(3 * P.LEFT))
    s.play(dot.animate(run_time=0.5).shift(P.UP))
    before, after = film(s).pieces(29)
    np.testing.assert_allclose(before[-1], (2, 1), atol=1e-9)
    np.testing.assert_allclose(after[0], (-3, 0), atol=1e-9)


@pytest.mark.parametrize("nested", [False, True])
def test_a_layout_changed_at_once_lifts_the_pen(laid_out, nested):
    s = P.Scene(fps=FPS)
    a, b, c = (P.Square(1., key=k) for k in "abc")
    row = P.Flex(a, b, gap=.5)
    trail = P.TracedPath(c if nested else a)
    s.add(P.Flex(row, c, gap=.5) if nested else row, trail)
    s.wait(.5)
    s.play(row.animate(run_time=0).layout(gap=1.) if nested else row.animate(run_time=0).invert())
    s.wait(.5)
    before, after = laid_out(s).pieces(29)
    np.testing.assert_allclose(np.ptp(before, axis=0), 0, atol=1e-9)
    np.testing.assert_allclose(after[0] - before[0], (.25, 0) if nested else (1.5, 0), atol=1e-6)


@pytest.mark.parametrize("run_time", [.5, 0])
def test_a_trail_is_cut_only_where_its_own_row_changes(laid_out, run_time):
    s = P.Scene(fps=FPS)
    a, b, c, d = (P.Square(1., key=k) for k in "abcd")
    row, other = P.Flex(a, b, gap=.5), P.Flex(c, d, gap=.5)
    s.add(row, other, P.TracedPath(a))
    s.wait(.2)
    s.play((other if run_time == 0 else row).animate(run_time=run_time).invert())
    s.wait(.2)
    assert len(laid_out(s).lines) == 1
