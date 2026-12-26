"""What a frame needs of a scene (core/reach.py), and the clips that wait to be traced."""

from __future__ import annotations

import pytest

from palladion.core import Scene
from palladion.core import nodes as N
from palladion.core import reach
from palladion.core import timing as T
from palladion.expr import Op


def _box(**kw) -> N.Path:
    return N.Path([0, 1, 1, 4], [[-1, -1], [1, -1], [0, 1]], **kw)


def _scene(seconds: int, *nodes) -> tuple:
    """A scene of `nodes`, and an interval for each of its seconds."""
    s = Scene(fps=10)
    beats = [s.beat(1) for _ in range(seconds)]
    s.timeline = s.seq(*beats)
    s.add(*nodes)
    return s, beats


def _reached(s, frame: int) -> reach.Reached:
    r = reach.Reached(s, reach.interval_frames(s, None)[0], frame)
    r.shown()
    r.run()
    return r


def _kept(r, *clips) -> list:
    return [id(c) in r.clips for c in clips]


def test_what_ended_and_what_has_not_begun_are_left_out_but_for_what_holds() -> None:
    a, gone = _box(), _box()
    s, beats = _scene(4, a, gone)
    moves = [a.tween("translation", start=(0., 0., 0.), to=(float(i), 0., 0.), during=b) for i, b in enumerate(beats)]
    gone.visible = False
    r = _reached(s, 25)
    assert _kept(r, *moves) == [False, False, True, False]
    assert id(gone) not in r.nodes and id(a) in r.nodes


def test_a_stop_without_opacity_is_where_a_light_on_a_shape_ends() -> None:
    inner, rim, lamp, a = N.GradientStop(), N.GradientStop(), N.FormLamp(), _box()
    rim.opacity = 0.0
    form = N.Form([N.FormPiece("swell", (0, 0))], [(0, 0, 0, 1)])
    paint = N.FormPaint(form, N.FormLight(lamp, N.StopList(inner, rim)))
    a.add(form, paint)
    a.fill_paint = N.PaintUse(paint)
    s, _ = _scene(1, lamp, a)
    r = _reached(s, 0)
    assert id(inner) in r.nodes and id(rim) in r.nodes


def test_a_warp_starts_from_its_outline_and_place_then() -> None:
    a = _box()
    s, (first, second, third) = _scene(3, a)
    moved = a.tween("translation", start=(0., 0., 0.), to=(1., 0., 0.), during=first)
    warp = a.warp(lambda p, x, y: (x * (1 + p), y), during=second)
    back = a.tween("translation", start=(1., 0., 0.), to=(0., 0., 0.), during=third)
    assert _kept(_reached(s, 29), moved, warp, back) == [True, True, True]


def test_a_change_starts_from_a_base_that_reads_another() -> None:
    a, b = _box(), _box()
    s, (first, second, third) = _scene(3, a, b)
    b.opacity = a.read("opacity")
    faded = a.tween("opacity", start=1., to=.5, during=first)
    half = b.progress("opacity", lambda p, o: (o * (1 - p / 2),), during=second)
    again = a.tween("opacity", start=1., to=1., during=third)
    assert _kept(_reached(s, 29), faded, half, again) == [True, True, True]


def test_a_step_starts_from_a_base_that_reads_another() -> None:
    a, b = _box(), _box()
    s, (first, second, third) = _scene(3, a, b)
    b.opacity = a.read("opacity")
    faded = a.tween("opacity", start=1., to=.5, during=first)
    stepped = b.step("opacity", lambda x: (x.value[0] * .9,), during=second)
    again = a.tween("opacity", start=1., to=1., during=third)
    assert _kept(_reached(s, 25), faded, stepped, again) == [True, True, True]


def test_a_long_chain_of_changes_that_start_from_one_another() -> None:
    a = _box()
    s = Scene(fps=10)
    beats = [s.beat(.1) for _ in range(3000)]
    s.timeline = s.seq(*beats)
    s.add(a)
    clips = [a.progress("opacity", lambda p, o: (o * (1 - p / 9),), during=b) for b in beats]
    assert all(_kept(_reached(s, 2999), *clips))


def test_a_spring_that_starts_later_is_kept_for_a_read_of_later_still() -> None:
    a, b, dot = _box(), _box(), _box()
    s, (first, second) = _scene(2, dot)
    spring = dot.spring("translation", target=(1., 0., 0.), during=second, stiffness=40., damping=6.)
    b.translation = tuple(dot.read("translation", i) for i in range(3))
    s.add(a, b)
    N.draw(b, N.Captured(N.OutlineEnd(a), N.OutlineEnd(b, 1, at_end=True), s.timeline, (1., 0., 0., 0.)))
    assert _kept(_reached(s, 5), spring) == [True]


def test_the_first_camera_is_the_frames_whether_it_shows_or_not() -> None:
    hidden, other = N.Camera(), N.Camera()
    hidden.visible = False
    s, _ = _scene(1, hidden, other)
    assert id(hidden) in _reached(s, 5).nodes


def test_a_deferred_clip_is_traced_at_its_first_read_and_ends_as_a_value() -> None:
    n, calls = _box(), []
    _, (during,) = _scene(1, n)

    def turn(p, x, y, z):
        calls.append(p)
        return x + p, y, z * 2

    with N.deferring():
        clip = n.progress("translation", turn, during=during)
        plain = n.tween("opacity", start=1., to=.5, during=during)
    assert not calls and isinstance(clip, N.DeferredClip) and plain.rate is None
    end = clip.ended()
    assert calls == [1.] and type(end) is N.Clip
    params, stack = set(), list(end.expr)
    while stack:
        e = stack.pop()
        params |= {e.index} if e.op == Op.Param else set()
        stack.extend(e.args)
    assert 0 not in params  # the progress
    assert len(clip.expr) == 3 and clip.expr is clip.expr and len(calls) == 2
    assert type(n.progress("translation", turn, during=during)) is N.Clip


def _solves(core) -> tuple:
    from palladion.timeline.solve import solved_frames, tool

    if tool() is None:
        pytest.skip("pld-ir is not built, and it answers the solve")
    asked = solved_frames(core.timing_wire())
    return {id(iv): tuple(x) for iv, x in zip(core._intervals, asked.intervals, strict=True)}, asked.frames


def _pinned_scene(*extra) -> tuple:
    """Two beats in turn, a step at the end of the first and one of a frame at the start of the second; then `extra`."""
    s, (first, second) = _scene(2)
    for point, frames in ((first.end, 0), (second.start, 1)):
        s.constrain(point, s.beat(T.Flicks(frames * s.frame)).start, lo=0, hi=0)
    for more in extra:
        more(s, first, second)
    return s, first


def test_steps_pinned_to_the_timelines_points_need_no_solve() -> None:
    s, first = _pinned_scene()
    got = reach.interval_frames(s, lambda: pytest.fail("solved"))
    assert got == _solves(s) and [got[0][id(iv)] for iv in s._intervals[-2:]] == [(10, 10), (10, 11)]


@pytest.mark.parametrize("extra", [
    lambda s, a, b: s.beat(1),  # pinned to nothing
    lambda s, a, b: s.constrain(a.start, b.start, lo=1, hi=1),  # a requirement of the timeline's own
    lambda s, a, b: s.constrain(a.start, s.beat(1).start, lo=.5, hi=.5),
    lambda s, a, b: s.constrain(a.start, s.beat(1).start, lo=0),
    lambda s, a, b: s.constrain(a.start, s.beat(1).start, hi=0),
    lambda s, a, b: s.constrain(a.start, s.beat(1).end, lo=0, hi=0),
    lambda s, a, b: s.constrain(a.start, s.seq(s.beat(1)).start, lo=0, hi=0),
    lambda s, a, b: [s.constrain(a.start, x.start, lo=0, hi=0) for beat in [s.beat(1)] for x in (beat, s.seq(beat))],
    lambda s, a, b: s.constrain(s._intervals[-1].end, s.beat(1).start, lo=0, hi=0),  # to what is itself pinned
    lambda s, a, b: s.constrain(a.start, s.beat(T.Flicks(7)).start, lo=0, hi=0),  # no whole frame
])
def test_what_is_not_such_a_step_is_solved(extra) -> None:
    s, _ = _pinned_scene(extra)

    class Solved(Exception):
        pass

    def solve():
        raise Solved

    with pytest.raises(Solved):
        reach.interval_frames(s, solve)


def test_an_earlier_solve_serves_what_was_appended_since() -> None:
    """Where only the solve gives the timeline's lengths: the table solved before, and a step pinned after it."""
    s = Scene(fps=10)
    a, b = s.beat(1), s.beat(.5, max=2)
    s.timeline = s.seq(a, b)
    s.constrain(a.start, b.end, lo=1.8)
    known = (*_solves(s), len(s._constraints))
    s.constrain(b.end, s.beat(T.Flicks(s.frame)).start, lo=0, hi=0)
    got = reach.interval_frames(s, lambda: pytest.fail("solved"), lambda: known)
    assert got == _solves(s) and got[0][id(s._intervals[-1])] == (18, 19)
