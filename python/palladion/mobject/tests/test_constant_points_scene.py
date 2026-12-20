"""Live reads of points in a scene (`constant_points`, C3 V3): what builds and what the
compile refuses.

A read of a shape whose geometry only moves builds, and a dot that follows it is where the
release's updater reads it at every frame (`follow.py` in
`docs/doperpowers/ledgers/2026-12-13-p1-c3-v3-points-constant-runs/`, whose `follow.json` is
`constant_points_follow.json` here). Every change of the geometry the read cannot follow is
refused when the scene is compiled, at the read's line, naming what changes it.
"""

from __future__ import annotations

import copy
import json
import re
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
            "get_end": lambda: number_line.live.get_end()}),  # its `n2p` is not served (below)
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
    _at_line(text, "get_start", _start)  # the read's own line


def _start(line):
    return line.live.get_start()


def test_a_still_scene_proves_its_reads() -> None:
    line = _line()
    dot = P.Dot().move_to(line.live.get_end())
    line.put_start_and_end_on(P.LEFT, P.UP)
    scene = Scene(fps=10)
    scene.add(line, dot)
    with pytest.raises(NotImplementedError, match="the path the scene draws for it is not those points"):
        scene.to_wire()


def test_a_node_with_equality_and_no_hash_is_named_by_identity() -> None:
    """The proof looks up every node a wire writes: a core node that defines `__eq__`
    without a hash breaks neither the scene nor the read it serves."""
    from palladion.core import Group
    from palladion.mobject import Mobject

    class Same(Group):
        def __eq__(self, other):
            return isinstance(other, Same)

        __hash__ = None

    line = _line()
    dot = P.Dot().move_to(line.live.get_end())
    scene = Scene(fps=10)
    scene.add(dot, line, Mobject(Same(key="a")), Mobject(Same(key="b")))
    scene.timeline = Sequential(P.Rotate(line, 1.2, run_time=1))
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


def test_a_read_through_a_member_keeps_its_refusal() -> None:
    """An arrow's end is its tip's start, a member's points: not served (a warp of the tip
    alone would change it while the arrow's own points stay)."""
    with pytest.raises(NotImplementedError, match="get_end of <ArrowTriangleFilledTip>.live reads its points"):
        P.Arrow(P.LEFT, P.RIGHT).live.get_end()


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
                    "the path the scene draws for it is not those points", after=edit)
    assert text.rstrip().endswith("before the read Fix: Write the form the message names instead, which builds today.")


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


# -- the high read's cases (each was served and drew a point the release does not) ---------------
OLD_REFUSAL = "reads its points as the engine has them|reads or edits the control points"


def _at_line(text: str, method: str, fn) -> None:
    """The refusal names the read and the line it was made on (`fn`'s body's first line), as
    MANIM_FORM_UNSUPPORTED."""
    head = f"{__file__}:{fn.__code__.co_firstlineno + 1}: MANIM_FORM_UNSUPPORTED: {method} reads "
    assert text.startswith(head), text[:200]


def test_a_morph_of_an_owner_refuses_a_read_of_what_it_draws() -> None:
    a = P.Axes(tips=False, axis_config={"include_ticks": False}, x_length=4, y_length=2)

    def read():
        return a.x_axis.live.get_end()

    dot = P.Dot().move_to(read())
    scene = Scene(fps=10)
    scene.add(a, dot)
    scene.timeline = Sequential(P.ReplacementTransform(a, a.copy().shift(P.UP)))
    with pytest.raises(NotImplementedError, match=CHANGES + "ReplacementTransform .*morphs it") as raised:
        scene.to_wire()
    _at_line(str(raised.value), "get_end", read)


def _edited_line():
    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    a.put_start_and_end_on(P.LEFT, P.UP)
    return a, d, read


DRAWS_OTHER = "the path the scene draws for it is not those points"


def test_the_core_route_with_handles_proves_the_read() -> None:
    a, d, read = _edited_line()
    s = Scene(fps=10)
    s.core.add(a.node)
    s.add(d)
    with pytest.raises(NotImplementedError, match=DRAWS_OTHER) as raised:
        s.to_wire()
    _at_line(str(raised.value), "get_end", read)


def test_the_core_route_alone_proves_the_read() -> None:
    a, d, read = _edited_line()
    s = Scene(fps=10)
    s.core.add(a.node, d.node)
    with pytest.raises(NotImplementedError, match=DRAWS_OTHER) as raised:
        s.core.to_wire()
    _at_line(str(raised.value), "get_end", read)


class _Intro(P.AnimationGroup):
    """Introduces a dot that follows a line's end, made when presence first asks."""

    def __init__(self, *members, line=None):
        super().__init__(*members)
        self._line, self._made = line, None

    def introduces(self):
        if self._made is None:
            self._made = [P.Dot().move_to(_intro_read(self._line))]
        return self._made


def _intro_read(line):
    return line.live.get_end()


def test_a_read_made_while_presence_runs_is_proved_where_the_wire_is_written() -> None:
    a = P.Line(P.LEFT, P.RIGHT)
    scene = Scene(fps=10)
    scene.add(a)
    scene.timeline = Sequential(_Intro(P.Wait(1), line=a), P.Uncreate(a, rate_func=P.linear))
    with pytest.raises(NotImplementedError, match=CHANGES + "Uncreate .*writes its trim_") as raised:
        scene.to_wire()
    _at_line(str(raised.value), "get_end", _intro_read)


def _alias(line):
    # copy.copy now creates an independent drawing. An author can still
    # explicitly give a second handle the same raw node.
    other = P.Line(P.LEFT, P.RIGHT)
    other.node = line.node
    return other


def test_a_second_handle_sharing_the_node_that_edits_it_is_refused() -> None:
    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    b = _alias(a)
    b.put_start_and_end_on(P.LEFT, P.UP)
    scene = Scene(fps=10)
    scene.add(b, d)
    with pytest.raises(NotImplementedError, match=DRAWS_OTHER) as raised:
        scene.to_wire()
    _at_line(str(raised.value), "get_end", read)


def test_an_edit_of_the_nodes_points_is_refused() -> None:
    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    a.node.points[-2] = 3
    scene = Scene(fps=10)
    scene.add(a, d)
    with pytest.raises(NotImplementedError, match=DRAWS_OTHER) as raised:
        scene.to_wire()
    _at_line(str(raised.value), "get_end", read)


def test_a_family_wide_read_of_a_group_keeps_its_refusal() -> None:
    """A group's centre of mass reads its members (one empty, which gains points later, or one
    taken out and put back): not served."""
    b = P.VMobject()
    g = P.VGroup(P.Line(P.LEFT, P.RIGHT), b)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        g.live.get_center_of_mass()
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        P.VGroup(P.Line(P.LEFT, P.RIGHT), P.Line(P.UP, 3 * P.UP)).live.get_center_of_mass()


def test_a_read_of_a_line_with_tips_or_through_a_stale_view_keeps_its_refusal() -> None:
    a = P.Line(P.LEFT, P.RIGHT)
    v = a.live
    a.add_tip()
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        v.get_end()  # made before the tip
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        a.live.get_end()  # its end is the tip's
    b = P.Line(P.LEFT, P.RIGHT)
    b.add_tip()
    b.add_tip(at_start=True)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        b.live.get_start()


UNTRUSTED = "the scene plays a replacement that is not the SDK's own "


class _Swap(P.AnimationGroup):
    """A group that declares its own replacement: `b` takes `a`'s slot."""

    def __init__(self, *members, pair=()):
        super().__init__(*members)
        self._pair = pair

    def replaces(self):
        return [self._pair]


def test_a_group_that_declares_its_own_replacement_refuses_the_read() -> None:
    a, b = P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    scene = Scene(fps=10)
    scene.add(a, d)
    scene.timeline = Sequential(_Swap(P.Wait(1), pair=(b, a)))
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_Swap at .* declares its own `replaces`\)") as raised:
        scene.to_wire()
    assert "Make the swap with the SDK's transforms" in str(raised.value)
    _at_line(str(raised.value), "get_end", read)


MULTI = json.loads(Path(__file__).with_name("constant_points_multi_subpath.json").read_text())


def test_a_proportion_of_a_path_of_two_subpaths_keeps_its_refusal() -> None:
    """The release's walk flips sides at the gap as the path moves (`multi_subpath.py`: at
    progress 0.4 it reads x = 1.4, at 0.3 and 0.5 the other side): not served."""
    xs = [float.fromhex(row[0]) for row in MULTI["point_from_proportion(0.5)"]]
    assert xs[4] > 1 and xs[3] < 0 and xs[5] < 0  # the golden: the choice of side the SDK does not serve
    p = P.VMobject()
    p.set_points_as_corners([2 * P.LEFT, P.LEFT])
    p.start_new_path(P.RIGHT)
    p.add_line_to(2 * P.RIGHT)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        p.live.point_from_proportion(0.5)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        p.live.get_end()


def test_a_path_with_depth_keeps_its_refusal() -> None:
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        P.Line(P.LEFT, P.RIGHT).shift(P.OUT).live.get_end()


def test_a_read_made_while_a_wire_is_written_fails_the_wire() -> None:
    from palladion.core import scene as core_scene

    a = P.Line(P.LEFT, P.RIGHT)

    def late(_scene):
        a.live.get_end()

    s = Scene(fps=10)
    s.add(a)
    core_scene.WIRE_CHECKS.append(late)
    try:
        with pytest.raises(RuntimeError, match="get_end reads the points of .* live while a wire is being written"):
            s.to_wire()
    finally:
        core_scene.WIRE_CHECKS.remove(late)


# -- the bounded read's cases --------------------------------------------------------------------
def test_a_join_whose_anchors_differ_keeps_its_refusal() -> None:
    """Two curves 0.8 apart far from the origin are one subpath by the drawing's tolerance,
    which draws the second from the first's end: not served."""
    p = P.VMobject()
    p.set_points_as_corners([99999 * P.RIGHT, 100000 * P.RIGHT])
    p.start_new_path(100000.8 * P.RIGHT)
    p.add_line_to(100000.8 * P.RIGHT + P.UP)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        p.live.points


def test_a_number_lines_n2p_keeps_its_refusal() -> None:
    """`n2p` folds the range and scaling, Python state the proof does not hold, into the ends
    it reads: not served, a change of the range after the read included."""
    a = P.NumberLine(x_range=[-1, 1, 1], length=2, include_ticks=False)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        a.live.n2p(1)
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        P.NumberLine(x_range=[-3, 3, 1], length=5).live.n2p(1.5)
    assert a.live.get_end() is not None  # its ends, read themselves, are served


def test_an_override_dressed_as_the_sdks_read_keeps_its_refusal() -> None:
    import functools

    class Ends(P.Line):
        which = -1

        @functools.wraps(P.Line.get_end)
        def get_end(self):
            return self.points[self.which]

    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        Ends(P.LEFT, P.RIGHT).live.get_end()


# -- the wire's second stage, and the wire's proof alone -----------------------------------------
WRITTEN = "the path written for it is not those points"


def test_an_edit_after_the_proof_while_the_wire_is_written_is_refused() -> None:
    """A check of the first stage that runs after the proof and edits a proved path: the
    bytes written are compared."""
    from palladion.core import scene as core_scene

    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    s = Scene(fps=10)
    s.core.add(a.node, d.node)

    def edit(_scene):
        a.node.points[-2] = 3.0

    core_scene.WIRE_CHECKS.append(edit)
    try:
        with pytest.raises(NotImplementedError, match=WRITTEN) as raised:
            s.core.to_wire()
    finally:
        core_scene.WIRE_CHECKS.remove(edit)
    _at_line(str(raised.value), "get_end", read)


def test_a_trail_resolver_that_edits_a_proved_path_is_refused() -> None:
    from palladion.core import Scene as CoreScene
    from palladion.core import StepTrail, Tracker

    s = CoreScene(fps=30)
    span = s.beat(0.5)
    s.timeline = span
    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    t = Tracker()
    t.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=span)

    def resolver(fps):
        a.node.points[-2] = 3.0
        return 1

    s.add(StepTrail(t, t, resolver=resolver))  # written before the line: its resolver runs first
    s.add(a.node, d.node)
    with pytest.raises(NotImplementedError, match=WRITTEN) as raised:
        s.to_wire()
    _at_line(str(raised.value), "get_end", read)


def _wire_only(monkeypatch) -> list:
    """The compile's early proof suppressed (its facts still handed on), and a record of the
    refusals the wire's proof raises."""
    from palladion.mobject import constant_points

    monkeypatch.setattr(constant_points, "_prove_early", lambda root, done: None)
    raised = []
    real = constant_points.check_wire

    def check_wire(scene):
        try:
            return real(scene)
        except NotImplementedError as e:
            raised.append(e)
            raise

    monkeypatch.setattr(constant_points, "check_wire", check_wire)
    return raised


def _owner_morph():
    a = P.Axes(tips=False, axis_config={"include_ticks": False}, x_length=4, y_length=2)
    d = P.Dot().move_to(a.x_axis.live.get_end())
    scene = Scene(fps=10)
    scene.add(a, d)
    scene.timeline = Sequential(P.ReplacementTransform(a, a.copy().shift(P.UP)))
    return scene, CHANGES + "(ReplacementTransform .*morphs it|a morph of the scene draws from it or to it)", a


def _group_swap():
    a, b = P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)
    d = P.Dot().move_to(a.live.get_end())
    scene = Scene(fps=10)
    scene.add(a, d)
    scene.timeline = Sequential(_Swap(P.Wait(1), pair=(b, a)))
    return scene, UNTRUSTED + r"\(_Swap at .* declares its own `replaces`\)", a


def _shared_node():
    a = P.Line(P.LEFT, P.RIGHT)
    d = P.Dot().move_to(a.live.get_end())
    b = _alias(a)
    b.put_start_and_end_on(P.LEFT, P.UP)
    scene = Scene(fps=10)
    scene.add(b, d)
    scene.timeline = Sequential(P.Wait(1))
    return scene, DRAWS_OTHER, a  # the handle read, kept alive as an author's name keeps it


def _node_edit():
    a = P.Line(P.LEFT, P.RIGHT)
    d = P.Dot().move_to(a.live.get_end())
    a.node.points[-2] = 3
    scene = Scene(fps=10)
    scene.add(a, d)
    scene.timeline = Sequential(P.Wait(1))
    return scene, DRAWS_OTHER, a


def _core_and_handles():
    a, d, _ = _edited_line()
    s = Scene(fps=10)
    s.core.add(a.node)
    s.add(d)
    return s, DRAWS_OTHER, a


def _still():
    a, d, _ = _edited_line()
    s = Scene(fps=10)
    s.add(a, d)
    return s, DRAWS_OTHER, a


@pytest.mark.parametrize("make", [_owner_morph, _group_swap, _shared_node, _node_edit, _core_and_handles, _still],
                         ids=lambda f: f.__name__.strip("_"))
def test_the_wires_proof_alone_refuses_what_the_compile_would(make, monkeypatch) -> None:
    raised = _wire_only(monkeypatch)
    scene, match, _read = make()
    with pytest.raises(NotImplementedError, match=match):
        scene.to_wire()
    assert len(raised) == 1 and re.search(match, str(raised[0]))  # refused by the wire's proof


# -- replacements trusted only from the SDK's own code, by identity (C3's ruling) ----------------
class _LateSwap(P.AnimationGroup):
    """Declares a replacement only once presence has asked what it introduces."""

    def __init__(self, *members, pair=()):
        super().__init__(*members)
        self._pair = pair

    def introduces(self):
        self.swap = True
        return []

    def replaces(self):
        return [self._pair] if getattr(self, "swap", False) else []


def _swapped(item_of):
    """A read of `a` and an item from `item_of(a, b)` that may swap `b` into `a`'s slot."""
    a, b = P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    scene = Scene(fps=10)
    scene.add(a, d)
    scene.timeline = Sequential(item_of(a, b))
    return scene, read


def test_a_replaces_set_on_the_instance_serves_no_read() -> None:
    def swap_of(a, b):
        swap = _LateSwap(P.Wait(1), pair=(b, a))
        swap.replaces = swap.replaces  # an attribute of its own, which no compile may cache over
        return swap

    scene, read = _swapped(swap_of)
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_LateSwap at .* carries a `replaces` set on the "
                       "instance") as raised:
        scene.to_wire()
    _at_line(str(raised.value), "get_end", read)


class _Retarget(P.AnimationGroup):
    """Its pair is a list, which its `introduces()` points at the read line."""

    def __init__(self, *members, pair, to):
        super().__init__(*members)
        self._pair, self._to = pair, to

    def introduces(self):
        self._pair[1] = self._to
        return []

    def replaces(self):
        return [self._pair]


def test_a_pair_mutated_by_introduces_serves_no_read() -> None:
    scene, read = _swapped(lambda a, b: _Retarget(P.Wait(1), pair=[b, P.Square()], to=a))
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_Retarget at .* declares its own `replaces`"):
        scene.to_wire()


class _Late(Animation):
    def __init__(self, run_time, pair):
        super().__init__(run_time=run_time)
        self._pair = pair

    def replaces(self):
        return [self._pair]


class _SwapsAMember(P.AnimationGroup):
    """Answers its members' replacements, then swaps a member that replaces the read line."""

    def __init__(self, *members, late):
        super().__init__(*members)
        self._late = late

    def replaces(self):
        out = super().replaces()
        self.animations[0] = self._late
        return out


def test_a_member_swapped_in_while_replacements_are_read_serves_no_read() -> None:
    scene, read = _swapped(lambda a, b: _SwapsAMember(P.Wait(1), late=_Late(1, (b, a))))
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_SwapsAMember at .* declares its own `replaces`"):
        scene.to_wire()


class _Copying(_Swap):
    """Keeps a copy of itself, taken while a compile runs."""

    kept: list = []

    def introduces(self):
        _Copying.kept.append(copy.copy(self))
        return []

    def replaces(self):
        return [self._pair] if self._pair else []


def test_a_copy_taken_during_a_compile_carries_nothing_of_it() -> None:
    from palladion.core import scene as core_scene

    group, kept = P.AnimationGroup(P.Wait(1)), []
    first = Scene(fps=10)
    first.add(P.Line(P.LEFT, P.RIGHT))
    first.timeline = Sequential(group, _Copying(P.Wait(1), pair=()))

    def keep(_scene):
        kept.append(copy.copy(group))

    core_scene.WIRE_CHECKS.append(keep)
    try:
        first.to_wire()
    finally:
        core_scene.WIRE_CHECKS.remove(keep)
    assert "replaces" not in vars(kept[0]), "a copy of the SDK's group carries the compile's replacements"
    late = _Copying.kept.pop()
    assert "replaces" not in vars(late)
    a, b = P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)
    late._pair = (b, a)  # its own replacement now names the line read

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    second = Scene(fps=10)
    second.add(a, d)
    second.timeline = Sequential(late)
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_Copying at .* declares its own `replaces`"):
        second.to_wire()


class _Fixed(P.AnimationGroup):
    """A `replaces` no compile can set: a read-only property."""

    @property
    def replaces(self):
        return lambda: []


def test_a_read_only_replaces_compiles_and_serves_no_read() -> None:
    plain = Scene(fps=10)
    plain.add(P.Line(P.LEFT, P.RIGHT))
    plain.timeline = Sequential(_Fixed(P.Wait(1)))
    plain.to_wire()  # nothing is installed on an item, so nothing fails to install
    scene, read = _swapped(lambda a, b: _Fixed(P.Wait(1)))
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_Fixed at .* declares a property `replaces`"):
        scene.to_wire()


def test_the_sdks_own_replacements_are_trusted_and_read_once() -> None:
    """A morph of the SDK, in an SDK group: trusted, its pairs a frozen tuple, read once per
    compile whatever later asks say."""
    from palladion.timeline import replacements as R

    a, b = P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)
    rt = P.ReplacementTransform(b, P.Square())
    g = P.AnimationGroup(P.Wait(1), rt)
    assert R.judge(g) == ("group", None) and R.judge(rt) == ("morph", None)
    assert R.judge(P.Wait(1))[1] is None
    table = R.Replacements()
    table.admit([g, rt])
    assert table.untrusted == []
    got = table.of(g)
    assert isinstance(got, tuple) and all(isinstance(p, tuple) for p in got)
    g.animations.append(_Late(1, (b, a)))  # a member added after the first ask: the answer holds
    assert table.of(g) is got and table.untrusted == []


# -- the written stage checks what the renderer applies (C3's ruling) ---------------------------
def _trail_scene(edit):
    """A core scene whose trail's resolver runs `edit(line)` after the proof, while the
    wire is written (before the line's node is), with a read of the line."""
    from palladion.core import Scene as CoreScene
    from palladion.core import StepTrail, Tracker

    s = CoreScene(fps=30)
    span = s.beat(0.5)
    s.timeline = span
    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    t = Tracker()
    t.step("value", lambda st: (st.value[0] + st.dt, 0.0), during=span)

    def resolver(fps):
        edit(a)
        return 1

    s.add(StepTrail(t, t, resolver=resolver))  # written before the line: its resolver runs first
    s.add(a.node, d.node)
    return s, read


def test_a_trim_set_after_the_proof_is_refused_from_the_bytes() -> None:
    def edit(a):
        a.node.trim_end = 0.5

    s, read = _trail_scene(edit)
    with pytest.raises(NotImplementedError, match="its trim_end written is 0.5 .*while the wire was being written") as raised:
        s.to_wire()
    _at_line(str(raised.value), "get_end", read)


def test_a_dash_added_after_the_proof_is_refused_from_the_bytes() -> None:
    from palladion.core import scene as core_scene
    from palladion.core.nodes import Dash

    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    s = Scene(fps=10)
    s.add(a, d)
    s.timeline = Sequential(P.Wait(1))

    def dash(_scene):
        a.node.dash = Dash()

    core_scene.WIRE_CHECKS.append(dash)
    try:
        with pytest.raises(NotImplementedError, match="it is written dashed") as raised:
            s.to_wire()
    finally:
        core_scene.WIRE_CHECKS.remove(dash)
    _at_line(str(raised.value), "get_end", read)


def _warp_owner(owner, span):
    owner.warp(lambda p, x, y: (x, y + 0.2 * p * x), during=span)


def _trim_owner(owner, span):
    owner.tween("trim_end", to=0.5, during=span)


def _parented(edit):
    """A core scene where a check of the wire's first stage, after the proof, runs
    `edit(parent node, span)` on the path above a read line, and the read's function."""
    from palladion.core import Scene as CoreScene

    s = CoreScene(fps=10)
    span = s.beat(1.0)
    s.timeline = span
    a, above = P.Line(P.LEFT, P.RIGHT, key="line"), P.Line(P.DOWN, P.UP)
    above.node.add(a.node)

    def read():
        return a.live.get_end()

    d = P.Dot(key="dot").move_to(read())
    s.add(above.node, d.node)

    def late(_scene):
        edit(above.node, span)

    return s, read, late


@pytest.mark.parametrize("edit, what", [
    (_warp_owner, "the Line above it has a track of its geometry written"),
    (_trim_owner, "the Line above it has a track of its trim_end written"),
], ids=["warp", "trim"])
def test_a_geometry_track_on_the_parent_added_after_the_proof_is_refused(edit, what) -> None:
    from palladion.core import scene as core_scene

    s, read, late = _parented(edit)
    core_scene.WIRE_CHECKS.append(late)
    try:
        with pytest.raises(NotImplementedError, match=what) as raised:
            s.to_wire()
    finally:
        core_scene.WIRE_CHECKS.remove(late)
    _at_line(str(raised.value), "get_end", read)


def test_a_transform_track_on_the_parent_added_after_the_proof_is_followed(pld_ir, tmp_path) -> None:
    """Tracks the allow-list keeps (the parent's translation and angle), added after the
    proof: the dot that follows the read stays on the drawn end at every frame."""
    from palladion.core import scene as core_scene

    def move(above, span):
        above.tween("translation", to=(1.0, 0.5, 0.0), during=span)
        above.tween("angle", to=1.0, during=span)

    s, _read, late = _parented(move)
    core_scene.WIRE_CHECKS.append(late)
    try:
        ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    finally:
        core_scene.WIRE_CHECKS.remove(late)
    assert len(ev.frames) >= 10
    moved = False
    for k in range(len(ev.frames)):
        end = ev.points("line", k)[-1]
        np.testing.assert_allclose(_centre(ev, "dot", k)[:2], end[:2], rtol=0, atol=1e-9, err_msg=f"frame {k}")
        moved |= not np.allclose(end[:2], [1.0, 0.0])
    assert moved  # the parent's tracks moved the line, and the dot with it


class _Unhashable:
    """A `replaces` descriptor that defines equality and so has no hash (as a dataclass's)."""

    def __init__(self, pairs=()):
        self.pairs = pairs

    def __eq__(self, other):
        return isinstance(other, _Unhashable)

    __hash__ = None

    def __get__(self, obj, owner=None):
        return self if obj is None else (lambda: list(self.pairs))


class _Described(P.Wait):
    replaces = _Unhashable()


def test_an_unhashable_replaces_compiles_and_serves_no_read() -> None:
    plain = Scene(fps=10)
    plain.add(P.Line(P.LEFT, P.RIGHT))
    plain.timeline = Sequential(_Described(1))
    plain.to_wire()  # no read: the scene compiles as written
    scene, read = _swapped(lambda a, b: _Described(1))
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_Described at .* declares its own `replaces`"):
        scene.to_wire()


class _SwapsAtCheck(P.Wait):
    """Inherits the SDK's `replaces`, then sets one of its own on the instance at `_check`,
    after the compile's indexing has judged it."""

    def __init__(self, *args, pair, **kw):
        super().__init__(*args, **kw)
        self._pair = pair

    def _check(self, compiler) -> None:
        super()._check(compiler)
        self.replaces = lambda: [self._pair]


def test_a_replaces_set_at_check_serves_no_read() -> None:
    scene, read = _swapped(lambda a, b: _SwapsAtCheck(1, pair=(b, a)))
    with pytest.raises(NotImplementedError, match=UNTRUSTED + r"\(_SwapsAtCheck at .* carries a `replaces` set on "
                       "the instance") as raised:
        scene.to_wire()
    _at_line(str(raised.value), "get_end", read)


def test_presence_draws_a_replaces_set_at_check() -> None:
    """Presence reads the swap the item declares when it is resolved, as it does a group's
    own `replaces`, not the SDK's `replaces` the item had at indexing."""
    from palladion.timeline.tests.listdiff import Read, solve
    from palladion.timeline.tests.wiremodel import Model

    def drawn(item_of) -> list:
        a, b = P.Line(P.LEFT, P.RIGHT, key="a"), P.Line(P.DOWN, P.UP, key="b")
        scene = Scene(fps=10)
        scene.add(a)
        scene.timeline = Sequential(item_of(a, b))
        model = Model(scene.to_wire())
        return Read(model, solve(model, 10)).drawn(5)

    at_check = drawn(lambda a, b: _SwapsAtCheck(1, pair=(b, a)))
    assert at_check == drawn(lambda a, b: _Swap(P.Wait(1), pair=(b, a)))
    assert at_check != drawn(lambda a, b: P.Wait(1))


class _WritesAnother(P.Wait):
    """Writes the wire of another core scene from its `_check`, during the outer compile."""

    def __init__(self, *args, inner, **kw):
        super().__init__(*args, **kw)
        self.inner, self.wire = inner, None

    def _check(self, compiler) -> None:
        super()._check(compiler)
        self.wire = self.inner.to_wire()


def test_a_core_scene_written_during_another_compile_proves_its_own_reads() -> None:
    from palladion.core import Scene as CoreScene

    inner = CoreScene(fps=10)
    inner.timeline = inner.beat(1.0)
    line = P.Line(P.LEFT, P.RIGHT, key="line")
    d = P.Dot(key="dot").move_to(line.live.get_end())
    inner.add(line.node, d.node)
    outer = Scene(fps=10)
    outer.add(P.Square())
    writer = _WritesAnother(1, inner=inner)
    outer.timeline = Sequential(writer)
    outer.to_wire()
    assert writer.wire  # the inner scene's read was served: no compile of its own was running


def _lifted_then_rotated(subject_of):
    """A line whose end a dot follows, and a second dot whose x is the read's z: the line,
    or the parent `subject_of(line)` returns, is shifted out by 1 and then rotated a quarter
    turn about +x through the origin, each over a second at 10 frames a second."""
    line = P.Line(P.LEFT, P.RIGHT, key="line")
    subject = subject_of(line)
    from palladion.mobject.values import Vector

    dot = P.Dot(key="dot").move_to(line.live.get_end())
    depth = P.Dot(key="depth").move_to(Vector([line.live.get_end()[2], -3.0, 0.0]))
    scene = Scene(fps=10)
    scene.add(subject, dot, depth)
    scene.timeline = Sequential(subject.animate(rate_func=P.linear, run_time=1).shift(P.OUT),
                                P.Rotate(subject, np.pi / 2, axis=P.RIGHT, about_point=P.ORIGIN,
                                         rate_func=P.linear, run_time=1))
    return scene


def _release_end(k: int) -> np.ndarray:
    """The release's `get_end()` of `Line(LEFT, RIGHT)` at frame k of that timeline, worked
    by hand from Manim's math, not recorded: `shift(OUT)` moves the end (1, 0, 0) to
    (1, 0, k/10) under `linear`; then `Rotate` about +x through the origin carries
    (1, 0, 1) by the angle a = (pi/2)(k-10)/10: `Rotate` passes `path_arc_centers=about_point`,
    so the pinned `Transform` takes `path_along_circles` about the origin, which undoes the
    rotation still to come: (1, -sin a, cos a)."""
    if k <= 10:
        return np.array([1.0, 0.0, k / 10])
    a = np.pi / 2 * (k - 10) / 10
    return np.array([1.0, -np.sin(a), np.cos(a)])


def _owner_of(line):
    """A rigid owner whose core group is the line's node's parent: its transform, not the
    line's, moves."""
    from palladion.core import Group
    from palladion.mobject.owner import Owner

    return Owner(Group(key="parent"), line)


@pytest.mark.parametrize("subject_of", [lambda line: line, _owner_of], ids=["the line itself", "a parent of the line"])
def test_a_read_of_a_line_lifted_off_z_0_and_rotated_is_served(subject_of, pld_ir, tmp_path) -> None:
    """A translation's depth on the node or above it is in the one composed world matrix the
    read and the draw both take (the renderer draws a screen path by that matrix's 2D part):
    the read is served, the dot is on the drawn end, and the read's z is the release's."""
    ev = golden.Evaluated(pld_ir.exe, _lifted_then_rotated(subject_of), tmp_path)
    assert len(ev.frames) >= 20
    if subject_of is _owner_of:  # the parent moves, and the line stays where it is in it
        line_node = next(n for n in ev.nodes if str(n["id"]) == ev.ids["line"])
        assert line_node["parent"] >= 0  # an index into the nodes, not a NodeId
        assert str(ev.nodes[line_node["parent"]]["id"]) == ev.ids["parent"]
        local = [ev.node("line", k)["properties"].get("translation") for k in range(21)]
        assert all(t == local[0] for t in local)
    for k in range(21):
        end = ev.points("line", k)[-1]
        want = _release_end(k)
        np.testing.assert_allclose(end[:2], want[:2], rtol=0, atol=1e-6, err_msg=f"drawn end, frame {k}")
        np.testing.assert_allclose(_centre(ev, "dot", k)[:2], end[:2], rtol=0, atol=1e-9, err_msg=f"frame {k}")
        np.testing.assert_allclose(_centre(ev, "depth", k)[0], want[2], rtol=0, atol=1e-6,
                                   err_msg=f"the read's z, frame {k}")



def _card(*children):
    from palladion.core import Group

    return Group(*children, embedding="planar_in_world")


def _screen(*children):
    from palladion.core import Group

    return Group(*children, embedding="screen")


def _plain(*children):
    from palladion.core import Group

    return Group(*children)


# Where the read line's node stands, and whether an in-world card lies above it as the
# renderer reads it (`card_of`: the nearest node from it up that sets an embedding).
PLACES = {
    "on a card": (lambda n: [_card(n)], True),
    "in a group on a card": (lambda n: [_card(_plain(n))], True),
    "on the screen inside a card": (lambda n: [_card(_screen(n))], False),
    "on the screen beside a card": (lambda n: [n, _card(P.Square(key="other").node)], False),
}


def _placed(where, read: bool):
    """A core scene with a perspective camera and the line placed `where`; with `read`, a
    dot on the screen follows the line's end. Returns the scene, the line, and the read."""
    from palladion.core import Camera
    from palladion.core import Scene as CoreScene

    s = CoreScene(fps=10)
    s.timeline = s.beat(1.0)
    line = P.Line(P.LEFT, P.RIGHT, key="line")

    def at_end():
        return line.live.get_end()

    tops = PLACES[where][0](line.node)
    if read:
        tops.append(P.Dot(key="dot").move_to(at_end()).node)
    cam = Camera()
    cam.translation = (0.0, 0.0, 5.0)
    s.add(*tops, cam)
    return s, line, at_end


@pytest.mark.parametrize("where", list(PLACES))
def test_a_read_on_an_in_world_card_keeps_its_refusal_and_one_on_the_screen_is_served(where) -> None:
    """A card's plane flattens what lies below it (frame_snapshot.cpp's `in_card_frame`, then
    the card's projection), so a path there is not drawn by the world transform the read
    takes: the read is refused at its line, by name. A screen path is served, a card beside it
    or around a screen group included."""
    s, _line, read = _placed(where, read=True)
    if PLACES[where][1]:
        with pytest.raises(NotImplementedError, match="it is drawn on an in-world card .*: the drawn path is not its "
                           "points under the transform the read takes. Read a handle drawn on the screen, outside "
                           "the card") as raised:
            s.to_wire()
        _at_line(str(raised.value), "get_end", read)
    else:
        s.to_wire()


@pytest.mark.parametrize("where", list(PLACES))
def test_the_sdks_card_and_the_bytes_card_are_the_renderers(where) -> None:
    """The proof's two readings of 'on a card above it' agree with each other and with the
    renderer's `card_of` over every place: the SDK's (`embed._card_above`, at the read's
    line) and the bytes' (`_Written.on_card`, over the wire)."""
    from palladion.ir import container
    from palladion.ir import schema_fb as fb
    from palladion.mobject import constant_points
    from palladion.mobject.embed import _card_above

    s, line, _read = _placed(where, read=False)
    comp = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0).Composition()
    index = next(i for i in range(comp.NodesLength()) if comp.Nodes(i).Key() == b"line")
    want = PLACES[where][1]
    assert (_card_above(line.node) is not None) == want
    assert constant_points._Written(comp).on_card(index) == want


POINTS_ROW = "root I1 excludes Manim's mutable `.points` array"


@pytest.mark.parametrize("write", [lambda pts: pts.__setitem__((0, 0), 12.0),
                                   lambda pts: pts[0].__setitem__(0, 12.0),
                                   lambda pts: pts.__setitem__(1, [0.0, 0.0, 0.0])],
                         ids=["points[0, 0] = 12", "points[0][0] = 12", "points[1] = ..."])
def test_a_write_into_served_points_raises_the_points_row(write) -> None:
    """Manim's `points` is the object's storage, so `m.points[0, 0] = 12` edits it; a served
    read is the points under the transform at each instant, which no write reaches. The
    write raises the compat table's `points` row, as a static path's read-only points do,
    and does not change nothing in silence (V5's read, #2 comment 7688871073)."""
    from palladion.ir.diagnostics import DiagnosticError

    line = _line()
    pts = line.live.points
    with pytest.raises(DiagnosticError, match=re.escape(POINTS_ROW)):
        write(pts)


def test_a_copy_of_served_points_is_the_authors_and_a_served_read_still_builds() -> None:
    line = _line()
    pts = line.live.points.copy()
    pts[0, 0] = pts[0, 0] + 1  # the author's own array
    dot = P.Dot().move_to(line.live.points[-1])
    scene = Scene(fps=10)
    scene.add(line, dot)
    scene.timeline = Sequential(P.Rotate(line, 1.2, run_time=1))
    scene.to_wire()


def test_set_points_keeps_its_refusal() -> None:
    """Manim's other idiom, `pts = m.points; ...; m.set_points(pts)`, is refused by the same
    row on trunk and here: the head serves reads, not writes."""
    from palladion.ir.diagnostics import DiagnosticError

    line = _line()
    with pytest.raises(DiagnosticError, match=re.escape(POINTS_ROW)):
        line.set_points(np.array(line.points))


def test_a_served_read_and_its_copy_pickle_and_the_copy_is_plain_and_writable() -> None:
    """The served array classes are module-level, so a served array and a copy of it pickle
    (here over numbers: an expression's own pickling is not this head's); every copy is the
    SDK's own array type, writable."""
    import copy
    import pickle

    from palladion.mobject import constant_points
    from palladion.mobject.values import Static, Vector

    live = _line().live.points
    cases = [(constant_points._read_only(np.zeros((2, 3)).view(Static)), Static),
             (constant_points._read_only(Vector([1.0, 2.0, 3.0]).reshape(1, 3).view(Vector)), Vector),
             (live, Vector)]
    for read, plain in cases:
        assert not read.flags.writeable
        copies = [read.copy(), copy.copy(read), copy.deepcopy(read)]
        if read is not live:
            back = pickle.loads(pickle.dumps(read))
            assert type(back) is type(read) and np.array_equal(np.asarray(back), np.asarray(read))
            copies.append(pickle.loads(pickle.dumps(read.copy())))
        for made in copies:
            assert type(made) is plain  # the SDK's own array type of the read: no served machinery
            assert made.flags.writeable
            made[0, 0] = 12.0
