"""Live reads of points in a scene (`constant_points`, C3 V3): what builds and what the
compile refuses.

A read of a shape whose geometry only moves builds, and a dot that follows it is where the
release's updater reads it at every frame (`follow.py` in
`docs/doperpowers/ledgers/2026-12-13-p1-c3-v3-points-constant-runs/`, whose `follow.json` is
`constant_points_follow.json` here). Every change of the geometry the read cannot follow is
refused when the scene is compiled, at the read's line, naming what changes it.
"""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Animation, Change, Parallel, Scene, Sequential

FOLLOW = json.loads(Path(__file__).with_name("constant_points_follow.json").read_text())
CHANGES = "reads the points of .* as constant geometry .*, and the geometry changes: "
REMEDY = "Read a copy that nothing reshapes"


def _line():
    return P.Line(P.LEFT * 1.5 + P.DOWN * 0.5, P.RIGHT * 2 + P.UP)


def _scenes():
    """The release's three scenes, each read by dots keyed after the read."""
    line = _line()
    circle = P.Circle(radius=0.9).move_to([0.5, 0.2, 0])
    number_line = P.NumberLine(x_range=[-3, 3, 1], length=5)
    return {
        "rotate a line": (line, P.Rotate(line, 1.2, rate_func=P.linear, run_time=1), {
            "get_end": lambda: line.live.get_end(),
            "get_start": lambda: line.live.get_start(),
            "point_from_proportion(0.3)": lambda: line.live.point_from_proportion(0.3),
            "points[1]": lambda: line.live.points[1]}),
        "scale a circle": (circle, circle.animate(rate_func=P.linear, run_time=1).scale(1.6), {
            "point_from_proportion(0.3)": lambda: circle.live.point_from_proportion(0.3),
            "get_anchors()[2]": lambda: circle.live.get_anchors()[2]}),
        "shift a number line": (number_line, number_line.animate(rate_func=P.linear, run_time=1).shift(
            P.UP + P.RIGHT * 0.5), {
            "n2p(1.5)": lambda: number_line.live.n2p(1.5),
            "get_end": lambda: number_line.live.get_end()}),
    }


def _centre(ev, key: str, frame: int) -> np.ndarray:
    pts = ev.points(key, frame)
    return (pts.min(axis=0) + pts.max(axis=0)) / 2


@pytest.mark.parametrize("name", list(FOLLOW))
def test_a_dot_following_a_live_read_is_where_the_releases_updater_reads(name, pld_ir, tmp_path) -> None:
    shape, anim, reads = _scenes()[name]
    dots = {}
    for i, (read, at) in enumerate(reads.items()):
        dots[read] = P.Dot(key=f"d{i}").move_to(at())
    scene = Scene(fps=10)
    scene.add(shape, *dots.values())
    scene.timeline = Sequential(anim)
    ev = golden.Evaluated(pld_ir.exe, scene, tmp_path)
    frames = min(len(ev.frames), 11)
    assert frames >= 10
    for read, dot in dots.items():
        for k in range(frames):
            want = np.array([float.fromhex(x) for x in FOLLOW[name][read][k]])
            np.testing.assert_allclose(_centre(ev, dot.key, k)[:2], want[:2], rtol=0, atol=1e-6,
                                       err_msg=f"{read} at frame {k}")


def _built(read_of, timeline_of, *, add=()):
    """Builds a scene where a dot follows `read_of(line)` and `timeline_of(line)` plays."""
    line = _line()
    dot = P.Dot().move_to(read_of(line))
    scene = Scene(fps=10)
    scene.add(line, dot, *add)
    scene.timeline = Sequential(*timeline_of(line))
    scene.to_wire()
    return line


def test_a_static_line_read_live_builds() -> None:
    _built(lambda l: l.live.get_end(), lambda l: [P.Wait(1)])


@pytest.mark.parametrize("anim", [lambda l: P.FadeIn(l), lambda l: P.Indicate(l), lambda l: P.FadeOut(l),
                                  lambda l: l.animate.set_color(P.RED).shift(P.UP)],
                         ids=["FadeIn", "Indicate", "FadeOut", "animate"])
def test_a_line_whose_transform_or_paint_changes_builds(anim) -> None:
    _built(lambda l: l.live.point_from_proportion(0.4), lambda l: [anim(l)])


def _refused(read_of, timeline_of, match: str, *, after=None):
    line = _line()
    other = P.Circle()
    dot = P.Dot().move_to(read_of(line))
    if after is not None:
        after(line)
    scene = Scene(fps=10)
    scene.add(line, dot, other)
    scene.timeline = Sequential(*timeline_of(line, other))
    with pytest.raises(Exception, match=match) as raised:
        scene.to_wire()
    return str(raised.value)


@pytest.mark.parametrize("anim, what", [
    (lambda l, o: [P.ReplacementTransform(l, o)], "ReplacementTransform .*morphs it"),
    (lambda l, o: [P.ReplacementTransform(o, l)], "ReplacementTransform .*morphs it"),
    (lambda l, o: [P.Create(l)], "Create .*writes its trim_"),
    (lambda l, o: [P.Write(l)], "Write .*writes its trim_"),
    (lambda l, o: [P.ApplyPointwiseFunction(lambda p: p + np.array([0.0, 0.1 * p[0] ** 2, 0.0]), l)],
     "ApplyPointwiseFunction .*writes its geometry"),
    (lambda l, o: [P.ApplyWave(l)], "ApplyWave .*writes its geometry"),
], ids=["morph from it", "morph to it", "Create", "Write", "warp", "wave"])
def test_a_change_of_the_geometry_is_refused_at_the_read(anim, what) -> None:
    text = _refused(_start, anim, CHANGES + what)
    assert REMEDY in text
    assert text.startswith(f"get_start at {__file__}:{_start.__code__.co_firstlineno + 1} ")  # the read's own line


def _start(line):
    return line.live.get_start()


def test_a_still_scene_proves_its_reads() -> None:
    line = _line()
    dot = P.Dot().move_to(line.live.get_end())
    line.put_start_and_end_on(P.LEFT, P.UP)
    scene = Scene(fps=10)
    scene.add(line, dot)
    with pytest.raises(NotImplementedError, match="they changed after that line"):
        scene.to_wire()


def test_a_node_drawn_through_another_handle_is_proved() -> None:
    """The proof follows the node the read took: a second handle on the same node that a
    reveal trims refuses the read made through the first."""
    from palladion.mobject import Mobject

    line = _line()
    dot = P.Dot().move_to(line.live.get_end())
    wrapped = Mobject(line.node)
    scene = Scene(fps=10)
    scene.add(dot, wrapped)
    scene.timeline = Sequential(_Trim(wrapped))
    with pytest.raises(NotImplementedError, match=CHANGES + ".*its trim_end"):
        scene.to_wire()


def test_a_family_with_a_member_not_served_keeps_its_old_refusal_and_keeps_nothing() -> None:
    line = _line()
    path = P.VMobject(expression_points=True).set_points_as_corners([[0, 0, 0], [1, 0, 0]])
    with pytest.raises(NotImplementedError, match="reads its points as the engine has them") as raised:
        P.VGroup(line, path).live.get_center_of_mass()
    assert repr(line) in str(raised.value)
    from palladion.mobject import constant_points

    assert line.node not in constant_points._READS  # the read never returned: nothing to prove


def test_a_member_of_the_read_family_that_changes_is_refused() -> None:
    """An arrow's end is its tip's start: a warp of the tip alone refuses the read of the arrow."""
    arrow = P.Arrow(P.LEFT, P.RIGHT)
    dot = P.Dot().move_to(arrow.live.get_end())
    scene = Scene(fps=10)
    scene.add(arrow, dot)
    scene.timeline = Sequential(P.ApplyWave(arrow.tip))
    with pytest.raises(Exception, match=CHANGES + "ApplyWave .*writes its geometry"):
        scene.to_wire()


class _Unclassified(Animation):
    """A clip of a property no rule classifies (a dash offset)."""

    def changes(self):
        return [Change(self.mobjects[0].node, "dash_offset", lambda p, cur: (p,))]


class _Trim(Animation):
    def changes(self):
        return [Change(self.mobjects[0].node, "trim_end", lambda p, cur: (p,))]


def test_a_write_the_proof_cannot_classify_is_refused() -> None:
    _refused(lambda l: l.live.get_end(), lambda l, o: [_Unclassified(l)], CHANGES + ".*its dash_offset")


@pytest.mark.parametrize("edit", [lambda l: l.put_start_and_end_on(P.LEFT, P.UP),
                                  lambda l: l.apply_function(lambda p: p * 2),
                                  lambda l: l.scale(2)], ids=["points edit", "apply_function", "scale"])
def test_an_edit_of_the_points_after_the_read_is_refused(edit) -> None:
    text = _refused(lambda l: l.live.get_end(), lambda l, o: [P.Wait(1)],
                    "they changed after that line, before the scene was built", after=edit)
    assert text.rstrip().endswith("before the read")


def test_an_expression_path_keeps_its_refusal() -> None:
    path = P.VMobject(expression_points=True).set_points_as_corners([[0, 0, 0], [1, 0, 0]])
    with pytest.raises(NotImplementedError, match="reads its points as the engine has them at each instant"):
        path.live.get_start()


def test_become_and_always_redraw_stay_refused() -> None:
    with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
        _line().become(P.Circle())
    with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
        P.always_redraw(lambda: _line())
    with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
        P.Transform(_line(), P.Circle())


def test_a_captured_read_keeps_its_refusal() -> None:
    from palladion.mobject.animate import at_start

    with pytest.raises(NotImplementedError, match="reads or edits the control points"):
        at_start(_line()).point_from_proportion(0.5)
