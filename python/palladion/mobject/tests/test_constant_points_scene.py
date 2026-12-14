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
    assert text.startswith(f"get_start at {__file__}:{_start.__code__.co_firstlineno + 1} ")  # the read's own line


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


# -- the high read's cases (each was served and drew a point the release does not) ---------------
OLD_REFUSAL = "reads its points as the engine has them|reads or edits the control points"


def _at_line(text: str, method: str, fn) -> None:
    """The refusal names the read and the line it was made on (`fn`'s body's first line)."""
    assert text.startswith(f"{method} at {__file__}:{fn.__code__.co_firstlineno + 1} "), text[:200]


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


def test_a_copy_sharing_the_node_that_edits_it_is_refused() -> None:
    import copy

    a = P.Line(P.LEFT, P.RIGHT)

    def read():
        return a.live.get_end()

    d = P.Dot().move_to(read())
    b = copy.copy(a)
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
    with pytest.raises(NotImplementedError, match=CHANGES + "_Swap .*morphs it") as raised:
        scene.to_wire()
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
        with pytest.raises(RuntimeError, match="get_end at .* while a wire is being written"):
            s.to_wire()
    finally:
        core_scene.WIRE_CHECKS.remove(late)


# -- the bounded read's cases --------------------------------------------------------------------
class _LateSwap(P.AnimationGroup):
    """Declares a replacement only once presence has asked what it introduces."""

    def __init__(self, *members, pair=()):
        super().__init__(*members)
        self._pair, self.asked = pair, 0

    def introduces(self):
        self.swap = True
        return []

    def replaces(self):
        self.asked += 1
        return [self._pair] if getattr(self, "swap", False) else []


def test_a_replacement_resolves_once_for_presence_and_the_proof() -> None:
    """The compile reads each `replaces()` once: the proof and presence see the same pairs
    (here none, so `a` stays drawn and the read of it holds), whatever a later call says."""
    a, b = P.Line(P.LEFT, P.RIGHT), P.Line(P.DOWN, P.UP)
    d = P.Dot().move_to(a.live.get_end())
    swap = _LateSwap(P.Wait(1), pair=(b, a))
    scene = Scene(fps=10)
    scene.add(a, d)
    scene.timeline = Sequential(swap)
    scene.to_wire()
    assert swap.asked == 1 and "replaces" not in vars(swap)  # one resolution, and the cache gone after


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
    return scene, CHANGES + "_Swap .*morphs it", a


def _shared_copy():
    import copy

    a = P.Line(P.LEFT, P.RIGHT)
    d = P.Dot().move_to(a.live.get_end())
    b = copy.copy(a)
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


@pytest.mark.parametrize("make", [_owner_morph, _group_swap, _shared_copy, _node_edit, _core_and_handles, _still],
                         ids=lambda f: f.__name__.strip("_"))
def test_the_wires_proof_alone_refuses_what_the_compile_would(make, monkeypatch) -> None:
    raised = _wire_only(monkeypatch)
    scene, match, _read = make()
    with pytest.raises(NotImplementedError, match=match):
        scene.to_wire()
    assert len(raised) == 1 and re.search(match, str(raised[0]))  # refused by the wire's proof
