"""Manim's updater suspension (C3 AD7): while an animation plays, the properties of its
subjects' families that follow an expression (`always`, a `live` read) stop following
it, and follow it again from the animation's end. The lowering is V1's `Clip.release`:
the animation's clip of such a property is released (it holds nothing from its end), and
a property it does not write is held at its current value by a released clip over the
play (under the default frame clock, the animation's own interval: a direct member of a
Parallel is frozen over its own run, not the Parallel's). Not covered: a path whose
points follow an expression (its geometry would need holding), a named difference."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import timeline as TL
from palladion.ir import schema_fb as fb
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, RED
from palladion.timeline.animation import Animation, Change

from .test_animate import Played, _affine, _draws, square
from .wiremodel import Model

P = fb.PropertyId


def pair():
    """`a` kept above `b` by an updater, `b` at (3.5, 0.5): `a` at (3.5, 1.75)."""
    a = square().set_fill(RED, opacity=1.0).set_stroke(width=0)
    b = square(at=(3.0, 0.0)).set_fill(BLUE, opacity=1.0).set_stroke(width=0)
    a.always.next_to(b, C.UP)
    return a, b


def keyed(anim, key: str):
    anim.key = key
    return anim


def releases(scene, a, prop) -> list[bool]:
    model = Model(scene.to_wire())
    pl_order = Played(scene).order
    return [c.release for c in model.clips(pl_order.index(a.node), prop)]


def centres(pld_ir, scene, a, b, frames, *leaves, spans=None) -> dict:
    """The engine's centre of `a` at each frame, in scene units (the view fitted at frame 0
    on the model's points of `a` and `b`; intervals laid out back to back from `leaves`, or
    at `spans`, label -> frames)."""
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    pl = Played(scene, *leaves).watch(a, b)
    for label, span in (spans or {}).items():
        pl.spans[pl.model.labels.index(label)] = span

    def engine(frame):
        return [(np.c_[pl.local[id(h)][:, :2], np.ones(len(pl.local[id(h)]))] @ _affine(d).T)[:, :2]
                for d, h in zip(_draws(pld_ir, frame), (a, b), strict=True)]

    m0 = np.concatenate([pl.points(h, 0)[:, :2] for h in (a, b)])
    e0 = np.concatenate(engine(0))
    V, *_ = np.linalg.lstsq(np.c_[e0, np.ones(len(e0))], m0, rcond=None)  # frame units -> scene
    out = {}
    for f in frames:
        ea = engine(f)[0]
        pa = np.c_[ea, np.ones(len(ea))] @ V
        out[f] = tuple((pa.min(axis=0) + pa.max(axis=0)) / 2)
    return out


def near(got: dict, want: dict) -> None:
    """The engine's centres against exact ones, within f32's reach in frame units."""
    assert got.keys() == want.keys()
    for f in want:
        np.testing.assert_allclose(got[f], want[f], atol=1e-4, err_msg=f"frame {f}")


def three_steps(second):
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b1"),
                               keyed(a.animate(rate_func=linear).shift(C.LEFT), "a1"),
                               keyed(second(a, b), "x2"))
    return s, a, b


def test_the_clip_of_a_property_that_follows_an_expression_is_released() -> None:
    s, a, _ = three_steps(lambda a, b: b.animate(rate_func=linear).shift(C.DOWN))
    assert releases(s, a, P.Translation) == [True]


def test_a_released_property_follows_its_expression_again_from_the_clips_end(pld_ir) -> None:
    s, a, b = three_steps(lambda a, b: b.animate(rate_func=linear).shift(C.DOWN))
    got = centres(pld_ir, s, a, b, (15, 45, 60, 75), "b1", "a1", "x2")
    # before: above b; during: from where it was, a metre left over the play; from its end,
    # above b again (b at (4.5, 0.5) at 60, (4.5, 0) at 75)
    near(got, {15: (4.0, 1.75), 45: (4.0, 1.75), 60: (4.5, 1.75), 75: (4.5, 1.25)})


def test_a_second_released_clip_starts_from_the_expression_not_the_first_clips_end(pld_ir) -> None:
    s, a, b = three_steps(lambda a, b: a.animate(rate_func=linear).shift(C.DOWN))
    assert releases(s, a, P.Translation) == [True, True]
    got = centres(pld_ir, s, a, b, (75, 90), "b1", "a1", "x2")
    near(got, {75: (4.5, 1.25), 90: (4.5, 1.75)})


def test_a_chain_releases_only_the_property_that_follows_an_expression() -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(a.animate.shift(C.LEFT).set_fill(opacity=0.5))
    assert releases(s, a, P.Translation) == [True] and releases(s, a, P.FillOpacity) == [False]


@pytest.mark.parametrize("group", [TL.Parallel, TL.AnimationGroup])
def test_a_property_the_animation_does_not_write_is_held_over_the_play(pld_ir, group) -> None:
    # Manim suspends the subject's updaters for the play (an AnimationGroup: for the group's)
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = group(keyed(a.animate(run_time=0.5).set_fill(opacity=0.5), "a0"),
                       keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b0"))
    assert releases(s, a, P.Translation) == [True]
    got = centres(pld_ir, s, a, b, (10, 20, 30), spans={group.__name__: (0, 30)} if group is TL.AnimationGroup
                  else {"a0": (0, 15), "b0": (0, 30)})
    held, follows = (3.5, 1.75), {20: (3.5 + 20 / 30, 1.75), 30: (4.5, 1.75)}
    near(got, {10: held, 20: follows[20] if group is TL.Parallel else held, 30: follows[30]})


def test_an_animation_that_does_not_suspend_updating_writes_no_release() -> None:
    class Follow(Animation):
        suspend_mobject_updating = False  # as Manim's UpdateFromFunc, ChangingDecimal, MoveAlongPath

        def changes(self):
            return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]

    assert Animation.suspend_mobject_updating is True and TL.AnimationGroup.suspend_mobject_updating is True
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(Follow(a))
    assert releases(s, a, P.Translation) == [] and releases(s, a, P.Opacity) == [False]


class _Unsuspending(Animation):
    """Writes its subjects' translation toward `to` and opacity toward 0.5, suspending
    nothing (as Manim's `MoveAlongPath`, `UpdateFromFunc`)."""

    suspend_mobject_updating = False

    def __init__(self, mob, to, **kwargs):
        super().__init__(mob, **kwargs)
        self.to = to

    def changes(self):
        n = self.mobjects[0].node
        return [Change(n, "translation", lambda p, cur: tuple(c + p * (t - c) for c, t in zip(cur, self.to))),
                Change(n, "opacity", lambda p, cur: (cur[0] + p * (0.5 - cur[0]),))]


def test_an_animation_that_does_not_suspend_updating_writes_no_clip_on_a_followed_property(pld_ir) -> None:
    """The design owner's ruling: Manim runs an updater after the animation's frame, so a
    property that follows an expression keeps following it, during the play and after;
    a property that follows nothing takes the ordinary held clip."""
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(keyed(_Unsuspending(a, (0.0, -2.0, 0.0)), "u"),
                               keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b1"))
    assert releases(s, a, P.Translation) == [] and releases(s, a, P.Opacity) == [False]
    got = centres(pld_ir, s, a, b, (15, 45, 60), "u", "b1")
    near(got, {15: (3.5, 1.75), 45: (4.0, 1.75), 60: (4.5, 1.75)})  # above b throughout


def test_whether_a_property_follows_is_decided_for_the_whole_property() -> None:
    """A translation whose x follows an expression and whose y is a number, under an
    animation that suspends nothing and sets the whole point (Manim's `MoveAlongPath`):
    no clip is written on any component, so y stays where it was authored too.

    Manim decides by what the updater sets, after the animation's frame: an updater that
    places the object (`move_to((tracker, 1, 0))`, `next_to`, `always_redraw`) sets every
    component, so the move is overwritten whole and y stays at 1; one that sets x alone
    (`set_x(tracker)`) leaves y to the move, which then walks the path in y. (Measured on
    Manim CE 0.20.1: a dot on `Line((-2, -1, 0), (2, 1, 0))` under `MoveAlongPath`, at
    half time, is at y = 1 under the first updater and y = 0 under the second.) Both are
    authored here as the same value, x an expression and y a number, so the one cannot
    be told from the other; deciding for the whole property equals Manim for the first,
    the updater that places the object, and the second is a named difference (y held
    where Manim moves it). Golden `v5_movement` holds the first case under
    `MoveAlongPath`."""
    from palladion import mobject as M

    t = M.ValueTracker(-1.0)
    a = square()
    a.node.translation = (t.value, 1.0, 0.0)
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Parallel(_Unsuspending(a, (2.0, -1.0, 0.0)), t.animate.set_value(1.5))
    assert releases(s, a, P.Translation) == []


# -- suspension spans planned together ------------------------------------------------------------
def test_two_animations_of_a_followed_object_in_a_parallel_hold_it_once(pld_ir) -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.Parallel(keyed(a.animate(run_time=0.5).set_fill(opacity=0.5), "f"),
                                           keyed(a.animate.set_stroke(opacity=0.5), "w")),
                               keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b1"))
    assert releases(s, a, P.Translation) == [True]
    got = centres(pld_ir, s, a, b, (10, 20, 29, 45), "w", "b1", spans={"suspension": (0, 30)})
    # held over the union of the two (to 1 s), then above b again
    near(got, {10: (3.5, 1.75), 20: (3.5, 1.75), 29: (3.5, 1.75), 45: (4.0, 1.75)})


def test_a_succession_nested_two_groups_deep_is_left_to_its_own_leaves(pld_ir) -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    inner = TL.AnimationGroup(TL.Succession(a.animate(run_time=0.5).set_fill(opacity=0.5)))
    s.timeline = TL.AnimationGroup(inner, b.animate(rate_func=linear).shift(C.RIGHT), key="g")
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_a_frozen_visibility_predicate_leaves_presence_live(pld_ir) -> None:
    from palladion import mobject as M

    t = M.ValueTracker(1)
    a, b = pair()
    a.node.visible = t.value > 0.5  # an authored predicate that follows the tracker

    class Hide(Animation):
        def removes(self):
            return list(self.mobjects)

    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Parallel(a.animate(run_time=2).set_fill(opacity=0.5), Hide(b, a, run_time=1))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    assert [len(pld_ir.entities(f)) for f in (15, 29, 30, 45)] == [2, 2, 0, 0]


def test_a_brief_animation_that_may_take_a_frame_keeps_its_released_clip() -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(a.animate(run_time=0.025).shift(C.LEFT))
    assert releases(s, a, P.Translation) == [True]
    s.timeline = TL.Sequential(a.animate(run_time=0.01).shift(C.LEFT))
    assert releases(s, a, P.Translation) == []


# -- the node's effective suspension, runtime inputs, a path's points ----------------------------
class SteadyTrim(Animation):
    """Does not suspend updating, and writes its subject's `trim_end` through the compiler
    on its own interval (`_write_clips`)."""

    suspend_mobject_updating = False

    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "trim_end", to=(0.2,), during=interval)


class Fade(Animation):
    def changes(self):
        return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]


def _followed_trim():
    from palladion.mobject import ValueTracker

    a, b = square(), square(at=(2.0, 0.0))
    t = ValueTracker(0.7)
    a.node.trim_end = t.value  # follows the tracker
    return a, b


def test_a_member_that_does_not_suspend_writes_where_its_group_suspends_its_node() -> None:
    a, b = _followed_trim()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.AnimationGroup(SteadyTrim(a), Fade(b))  # the group suspends a over the member's window
    model = Model(s.to_wire())
    clips = model.clips(Played(s).order.index(a.node), P.TrimEnd)
    assert [(c.kind, c.release) for c in clips if c.kind == "tween"] == [("tween", True)]  # its clip, released


def test_a_runtime_input_is_an_expression_a_property_follows() -> None:
    from .test_compile_hooks import Probe

    a = square()
    s = TL.Scene(fps=30)
    x = s.core.runtime_input("x", 0.0, min=-2, max=2)
    a.node.translation = (x, 0.0, 0.0)
    s.add(a)
    probe = Probe(a)
    s.timeline = TL.Sequential(probe, a.animate.shift(C.UP))
    assert releases(s, a, P.Translation) == [True, True]  # the probe's hold, the shift: then the input again
    assert probe.answer is True


def test_a_warp_of_a_path_whose_points_follow_an_expression_is_released() -> None:
    from palladion.mobject import ValueTracker, VMobject

    from .test_compile_hooks import Bend

    t = ValueTracker(1.0)
    a = VMobject(expression_points=True).set_points_as_corners([[0, 0, 0], [t.get_value(), 0, 0], [1, 1, 0]])
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(Bend(a))
    assert releases(s, a, P.Geometry) == [True]


class SteadyStart(SteadyTrim):
    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "trim_start", to=(0.1,), during=interval)


def _tween_releases(s, a, prop) -> list:
    model = Model(s.to_wire())
    return [c.release for c in model.clips(Played(s).order.index(a.node), prop) if c.kind == "tween"]


def test_the_effective_suspension_is_asked_once_per_write_and_twice_is_fine() -> None:
    a, b = _followed_trim()
    a.node.trim_start = a.node.trim_end * 0.0  # follows the tracker too
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.AnimationGroup(SteadyTrim(a), SteadyStart(a), Fade(a))
    assert _tween_releases(s, a, P.TrimEnd) == [True] and _tween_releases(s, a, P.TrimStart) == [True]


def test_a_suspender_pinned_elsewhere_may_still_overlap_and_is_refused() -> None:
    """A pin need not keep the two apart (the solve places it): only the tree's order proves
    them disjoint, and the clip is refused rather than guessed."""
    a, b = _followed_trim()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Parallel(SteadyTrim(a), Fade(a).at(5.0))
    with pytest.raises(NotImplementedError, match="suspends"):
        s.to_wire()


@pytest.mark.parametrize("timeline", [
    lambda a, b: TL.LaggedStart(SteadyTrim(a), Fade(b)),  # the group suspends a after the member's clip
    lambda a, b: TL.Parallel(SteadyTrim(a), Fade(a, run_time=2))],  # the sibling outlasts it
    ids=["lagged member", "longer sibling"])
def test_a_clip_on_a_followed_property_inside_a_longer_suspension_is_refused(timeline) -> None:
    a, b = _followed_trim()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = timeline(a, b)
    with pytest.raises(NotImplementedError, match="suspends"):
        s.to_wire()


@pytest.mark.parametrize("timeline", [
    lambda a, b: TL.Parallel(SteadyTrim(a), Fade(a)),  # a sibling: not a suspension proved to span it
    lambda a, b: TL.Parallel(SteadyTrim(a, run_time=2), Fade(a)),  # the writer outlasts the suspender
    lambda a, b: TL.Parallel(SteadyTrim(a), Fade(a).at(0)),  # one instant, named two ways
    lambda a, b: TL.Parallel(SteadyTrim(a), TL.Succession(Fade(a, run_time=2), run_time=0.5))],
    ids=["sibling", "writer outlasts", "pinned at its start", "retimed succession"])
def test_a_non_suspending_writer_beside_a_suspender_it_may_overlap_is_refused(timeline) -> None:
    a, b = _followed_trim()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = timeline(a, b)
    with pytest.raises(NotImplementedError, match="suspends"):
        s.to_wire()


def test_a_non_suspending_writer_disjoint_from_every_suspender_writes_nothing() -> None:
    a, b = _followed_trim()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(Fade(a), SteadyTrim(a), Fade(a))
    assert _tween_releases(s, a, P.TrimEnd) == []


def test_suspenders_are_found_by_node_not_by_scanning_every_leaf(monkeypatch) -> None:
    from palladion.timeline import compile as Cm

    calls = [0]
    for name in ("_holds", "_before"):
        orig = getattr(Cm.Compiler, name)

        def counted(self, a, b, orig=orig):
            calls[0] += 1
            return orig(self, a, b)

        monkeypatch.setattr(Cm.Compiler, name, counted)

    def work(n: int) -> int:
        from palladion.mobject import ValueTracker

        a = square()
        t = ValueTracker(0.5)
        a.node.opacity = t.value  # follows the tracker
        s = TL.Scene(fps=30)
        s.add(a)
        s.timeline = TL.Sequential(*[Fade(a, run_time=1 / 30) for _ in range(n)])
        calls[0] = 0
        s.to_wire()
        return calls[0]

    small, large = work(100), work(400)
    assert large <= 5 * small  # linear in the fades, not quadratic


class _Asks(Fade):
    """A fade that asks, from its plan, who suspends `ask`'s node (`Compiler.suspenders`),
    and records in `_WRITTEN` the interval its own clips are written over."""

    def __init__(self, mob, ask, **kwargs):
        super().__init__(mob, **kwargs)
        self.ask, self.got = ask, None

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        self.got = compiler.suspenders(self.ask.node, "opacity")
        self.compiler = compiler

    def emit(self, compiler, interval) -> None:
        _WRITTEN[id(self)] = interval
        super().emit(compiler, interval)


_WRITTEN: dict = {}


class _Logged(Fade):
    def emit(self, compiler, interval) -> None:
        _WRITTEN[id(self)] = interval
        super().emit(compiler, interval)


def test_suspenders_names_each_suspending_item_with_the_interval_its_clips_are_written_over() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    s = TL.Scene(fps=30)
    s.add(a, b)
    probe = _Asks(a, a, run_time=0.5)
    beside, other = _Logged(a), _Logged(b)
    not_suspending = _Unsuspending(a, (1.0, 0.0, 0.0))
    play = TL.Parallel(beside, not_suspending)
    s.timeline = TL.Sequential(probe, play, other)
    _WRITTEN.clear()
    s.to_wire()
    assert [x for x, _ in probe.got] == [probe, beside]  # not `other` (b's), not the unsuspending writer
    for item, span in probe.got:  # under the default clock: the animation's own interval, as an anchor pair
        assert span is _WRITTEN[id(item)]
    assert probe.got[1][1] is not probe.compiler.intervals[id(play)]  # the member's own, not its play's
    assert probe.compiler.suspenders(b.node) == [(other, _WRITTEN[id(other)])]


def test_suspenders_gives_a_succession_member_its_own_window_not_the_successions() -> None:
    from palladion.rate import smooth

    a = square()
    s = TL.Scene(fps=30)
    s.add(a)
    first, second = Fade(a, run_time=0.5), Fade(a, run_time=0.5)
    probe = _Asks(a, a, run_time=0.5)
    s.timeline = TL.Sequential(probe, TL.Succession(first, second, rate_func=smooth))
    s.to_wire()
    members = {id(m): iv for *_, m, iv in probe.compiler.remapped}
    assert set(members) == {id(first), id(second)}  # a rate function other than linear remaps them
    spans = dict((id(x), iv) for x, iv in probe.got)
    assert spans[id(first)] is members[id(first)] and spans[id(second)] is members[id(second)]


class _OwnTrim(Animation):
    """Suspends updating, and writes its subject's `trim_end` through the compiler on its
    own interval (`_write_clips`): in a lagged group, a member placed at its lag."""

    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "trim_end", to=(0.2,), during=interval)


def test_suspenders_gives_a_lagged_groups_member_as_its_group_over_the_groups_own_span() -> None:
    """A member of a lagged group that writes clips of its own is placed on an interval of
    its own, but what suspends its node is the group, over the group's leaf interval: in
    Manim the group suspends its members' objects from its own begin to its own finish
    (`AnimationGroup.begin`, `finish`), which is the span `freeze_unwritten` holds."""
    a, b = square(), square(at=(2.0, 0.0))
    s = TL.Scene(fps=30)
    s.add(a, b)
    member = _OwnTrim(a)
    group = TL.LaggedStart(member, Fade(b), lag_ratio=0.5)
    probe = _Asks(b, a, run_time=0.5)
    s.timeline = TL.Sequential(probe, group)
    s.to_wire()
    c = probe.compiler
    assert any(m is member for m, _ in c.member_clips)  # placed on its own interval
    leaf = dict((id(x), iv) for x, iv in c.leaves)[id(group)]
    assert [(x, iv) for x, iv in probe.got] == [(group, leaf)]  # the group, over its leaf interval
    assert all(x is not member for x, _ in probe.got) and leaf is not c.intervals[id(member)]


def _two_followed():
    """`a` with its trim's start and end both following a tracker, and `b` beside it."""
    from palladion.mobject import ValueTracker

    a, b = square(), square(at=(2.0, 0.0))
    t = ValueTracker(0.7)
    a.node.trim_start = t.value * 0.1
    a.node.trim_end = t.value
    return a, b


class _Steps(Fade):
    """A fade of `b` that declares, from its plan, `a`'s `prop` stepped (`Compiler.stepped`),
    as the updater emitter does."""

    def __init__(self, mob, a, prop, **kwargs):
        super().__init__(mob, **kwargs)
        self.a, self.prop = a, prop

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        compiler.stepped(self.a.node, self.prop)


def _holds(s, a) -> dict:
    model = Model(s.to_wire())
    i = Played(s).order.index(a.node)
    return {name: [c.release for c in model.clips(i, prop)] for name, prop in
            (("trim_start", P.TrimStart), ("trim_end", P.TrimEnd))}


def test_without_stepped_the_freeze_holds_each_followed_property_under_a_suspending_leaf() -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(Fade(b), Fade(a))
    assert _holds(s, a) == {"trim_start": [True], "trim_end": [True]}  # one released hold each, as on trunk


def test_a_stepped_property_gets_no_hold_and_the_nodes_other_followed_properties_keep_theirs() -> None:
    from palladion.mobject import ValueTracker

    a, b = _two_followed()
    b.node.trim_end = ValueTracker(0.6).value  # the same property, followed, on another node
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(_Steps(b, a, "trim_end"), Fade(a))
    assert _holds(s, a) == {"trim_start": [True], "trim_end": []}  # the emitter's split is trim_end's freeze
    assert _holds(s, b)["trim_end"] == [True]  # declared per node: b's, which the fade of b suspends, is held


def test_stepped_after_the_freeze_has_planned_is_an_internal_error(monkeypatch) -> None:
    from palladion.timeline import compile as Cm

    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(Fade(a))
    orig = Cm.Compiler.never_on_screen

    def late(self):  # the first pass after freeze_unwritten
        self.stepped(a.node, "trim_end")
        return orig(self)

    monkeypatch.setattr(Cm.Compiler, "never_on_screen", late)
    with pytest.raises(RuntimeError, match="declared stepped after freeze_unwritten planned its holds"):
        s.to_wire()


# -- a nested group's explicit `group=`, as the release builds an AnimationGroup's group --------
# The release's runs: docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-nested-group-runs/ (nested_succession.out,
# nested_group.out: Manim CE 0.20.1, 10 fps, the updater's calls on the object itself). An AnimationGroup with no
# `group=` suspends Group(member.mobject for each non-introducing member), and a nested group's
# `mobject` is its own group, `group=` included; a Succession's `begin` suspends nothing itself.
def _nested_play(inner, **outer):
    """`Sequential(Wait(.5), AnimationGroup(inner, **outer), Wait(.5))` at 10 fps: the group plays
    frames 5 to 15."""
    from palladion.timeline.composition import AnimationGroup

    group = AnimationGroup(inner, key="outer", **outer)
    return group, TL.Sequential(TL.Wait(0.5), group, TL.Wait(0.5))


def _held(monkeypatch, s, node) -> tuple[list, list]:
    """`(holds, suspenders)` of one compile: each span the freeze writes on `node`'s followed
    properties, as `(prop, items, (start frame, end frame))`, and the items `suspenders` names
    for `node` (both read while compiling). The solved route: the tree proves no frame for a
    group holding a Succession."""
    from palladion.timeline import compile as Cm

    written, named = [], []
    real = Cm.Compiler._gaps

    def gaps(self, n, prop, holds):
        for items, during in real(self, n, prop, holds):
            if n is node:
                named[:] = [it for it, _ in self.suspenders(node)]
                written.append((prop, items, (self.solved_frame(during, "start"), self.solved_frame(during, "end"))))
            yield items, during

    monkeypatch.setattr(Cm.Compiler, "_gaps", gaps)
    s.to_wire()
    return written, named


def test_a_nested_successions_group_is_suspended_over_the_outer_groups_play(monkeypatch, needs_solver) -> None:
    """nested_succession.out "plain": `d`'s updater runs with a nonzero step on frames 1-4 and 16-19 only,
    with zero steps at 0, 5, 15 and 20: the outer group suspends `d`, the Succession's group,
    over frames 5 to 15. The freeze holds each followed property of `d` over one span whose
    frames are 5 and 15, and `suspenders` names the outer group."""
    from palladion.timeline.composition import Succession

    d, b = _two_followed()
    s = TL.Scene(fps=10)
    s.add(d, b)
    group, s.timeline = _nested_play(Succession(TL.Wait(1), group=d))
    held, named = _held(monkeypatch, s, d.node)
    assert named == [group]
    assert held == [("trim_start", (group,), (5, 15)), ("trim_end", (group,), (5, 15))]


def test_a_nested_animation_groups_group_replaces_its_members_in_the_outer_groups_family(monkeypatch,
                                                                                      needs_solver) -> None:
    """nested_group.out "plain": with `AnimationGroup(AnimationGroup(MoveAlongPath(x, path), group=y))`,
    `y`'s updater runs on frames 1-4 and 16-19 only (suspended over 5 to 15) and `x`'s on every
    frame 1-19 (MoveAlongPath does not suspend, and `x` is not in the outer group's group, which
    is Group(y)). The freeze holds `y` over frames 5 to 15 and holds nothing of `x`."""
    from palladion.animation.movement import MoveAlongPath
    from palladion.timeline.composition import AnimationGroup

    x, _ = _two_followed()
    y, path = _two_followed()
    s = TL.Scene(fps=10)
    s.add(x, y, path)
    group, s.timeline = _nested_play(AnimationGroup(MoveAlongPath(x, path), group=y))
    assert _held(monkeypatch, s, x.node) == ([], [])  # no hold of x's followed trim: not suspended
    held, named = _held(monkeypatch, s, y.node)
    assert named == [group]
    assert held == [("trim_start", (group,), (5, 15)), ("trim_end", (group,), (5, 15))]


def _kw(base):
    """`base` taking Manim's base keywords (`suspend_mobject_updating`, ...), as the library's
    groups do (`ManimGroup`)."""
    from palladion.animation._base import ManimGroup

    return type(f"Kw{base.__name__}", (ManimGroup, base), {})


def _KwGroup(*a, **k):
    from palladion.timeline.composition import AnimationGroup

    return _kw(AnimationGroup)(*a, **k)


def _KwSuccession(*a, **k):
    from palladion.timeline.composition import Succession

    return _kw(Succession)(*a, **k)


@pytest.mark.parametrize(("inner_on", "outer_on", "held"), [
    (True, True, True), (False, True, True), (True, False, False), (False, False, False)])
def test_a_nested_successions_group_follows_the_outer_groups_suspension_alone(inner_on, outer_on, held) -> None:
    """nested_succession.out: `d` is suspended over 5 to 15 in "plain" and "inner_off", and runs on every
    frame in "outer_off" and "both_off" (Succession.begin suspends nothing of its own)."""
    d = square()
    inner = _KwSuccession(TL.Wait(1), group=d, suspend_mobject_updating=inner_on)
    outer = _KwGroup(inner, suspend_mobject_updating=outer_on)
    assert (d.node in outer._suspends_nodes()) is held


@pytest.mark.parametrize(("leaf_on", "inner_on", "outer_on", "x_held", "y_held"), [
    (False, True, True, False, True),  # "plain"
    (True, True, True, True, True),  # "leaf_on": the leaf's own suspension holds x
    (False, False, True, False, True),  # "inner_off": the outer group's group is still Group(y)
    (False, True, False, False, True),  # "outer_off": the inner group suspends y itself
    (False, False, False, False, False)])  # "inner_outer_off"
def test_a_nested_animation_groups_group_against_the_releases_suspension_flags(leaf_on, inner_on, outer_on,
                                                                              x_held, y_held) -> None:
    """nested_group.out's five variants: which of `x` and `y` the outer group's play suspends."""
    from palladion.animation.movement import MoveAlongPath

    x, y, path = square(), square(at=(2.0, 0.0)), square(at=(0.0, 2.0))
    inner = _KwGroup(MoveAlongPath(x, path, suspend_mobject_updating=leaf_on), group=y,
                     suspend_mobject_updating=inner_on)
    nodes = _KwGroup(inner, suspend_mobject_updating=outer_on)._suspends_nodes()
    assert ((x.node in nodes), (y.node in nodes)) == (x_held, y_held)


def test_a_nested_succession_without_group_keeps_its_members_to_their_own_leaves() -> None:
    """The composite's named difference, kept: a Succession with no `group=` adds nothing to
    the outer group's family (its members suspend from their own leaves, not the group's start),
    where the release's group holds them from the outer group's start."""
    from palladion.timeline.composition import AnimationGroup, Succession

    a, b = square(), square(at=(2.0, 0.0))
    nodes = AnimationGroup(Succession(Fade(a)), Fade(b))._suspends_nodes()
    assert a.node not in nodes and b.node in nodes


# introducing.out: an introducing member is no part of the release's group (`AnimationGroup.__init__` gathers
# `anim.mobject` only `if not anim.is_introducer()`), a wrapper's flag counting though what it holds gives the group
def _introducing(which, introducer, d, x):
    from palladion.animation.indication import Blink
    from palladion.animation.speedmodifier import ChangeSpeed
    from palladion.timeline.composition import Succession

    if which == "Blink":  # a Succession of 1.5 s that suspends nothing itself
        return Blink(x, group=d, introducer=introducer)
    return ChangeSpeed(Succession(TL.Wait(1), group=d), {0: 1}, introducer=introducer)


@pytest.mark.parametrize(("which", "introducer", "frames"), [
    ("Blink", True, None), ("Blink", False, (5, 20)), ("ChangeSpeed", True, None), ("ChangeSpeed", False, (5, 15))])
def test_an_introducing_member_leaves_its_group_out_of_the_outer_groups_family(monkeypatch, needs_solver, which,
                                                                               introducer, frames) -> None:
    """introducing.out: in `AnimationGroup(Blink(x, group=d, introducer=True))` `d`'s updater runs on every frame
    1-24 but 5 and 20 (the group's ends, zero steps), and in `AnimationGroup(ChangeSpeed(Succession(Wait(1),
    group=d), {0: 1}, introducer=True))` on 1-19 but 5 and 15: `d` is not suspended. Not introducing, `d` is
    suspended over the group's play, 5 to 20 and 5 to 15. The freeze holds `d` exactly there."""
    d, x = _two_followed()
    s = TL.Scene(fps=10)
    s.add(x, d)
    group, s.timeline = _nested_play(_introducing(which, introducer, d, x))
    held, named = _held(monkeypatch, s, d.node)
    if frames is None:
        assert (held, named) == ([], [])
    else:
        assert named == [group]
        assert held == [("trim_start", (group,), frames), ("trim_end", (group,), frames)]


def _plain_introducing(which, introducer, d, path):
    from palladion.animation.fading import FadeIn
    from palladion.animation.movement import MoveAlongPath
    from palladion.animation.rotation import Rotate

    if which == "leaf":  # a leaf that does not suspend itself; its non-introducing twin a Rotate
        return FadeIn(d, suspend_mobject_updating=False) if introducer else Rotate(d, suspend_mobject_updating=False)
    return _KwGroup(MoveAlongPath(d, path), introducer=introducer, suspend_mobject_updating=False)


@pytest.mark.parametrize(("which", "introducer", "frames"), [
    ("leaf", True, None), ("leaf", False, (5, 15)), ("nested group", True, None), ("nested group", False, (5, 15))])
def test_an_introducing_member_that_does_not_suspend_itself_is_no_part_of_the_outer_groups_family(
        monkeypatch, needs_solver, which, introducer, frames) -> None:
    """introducing.out: `AnimationGroup(FadeIn(d, suspend_mobject_updating=False))` and
    `AnimationGroup(AnimationGroup(MoveAlongPath(d, path), introducer=True, suspend_mobject_updating=False))`
    leave `d`'s updater running on 1-19 but 5 and 15 (zero steps): nothing suspends `d`. Their non-introducing
    twins (`Rotate(d, suspend_mobject_updating=False)`, the nested group without `introducer`) suspend it over
    5 to 15, through the outer group's group. The freeze holds `d` exactly there."""
    d, path = _two_followed()
    s = TL.Scene(fps=10)
    s.add(d, path)
    group, s.timeline = _nested_play(_plain_introducing(which, introducer, d, path))
    held, named = _held(monkeypatch, s, d.node)
    if frames is None:
        assert (held, named) == ([], [])
    else:
        assert named == [group]
        assert held == [("trim_start", (group,), frames), ("trim_end", (group,), frames)]


# changespeed.out: Manim's ChangeSpeed rebuilds a held group from its members with only `group`, `run_time`,
# `rate_func` and `lag_ratio`, so the group it plays suspends as a group does by default; a held leaf keeps its flag
def _speed(which, d, path=None):
    from palladion.animation.rotation import Rotate
    from palladion.animation.speedmodifier import ChangeSpeed

    if which == "leaf":
        return ChangeSpeed(Rotate(d, suspend_mobject_updating=False), {0: 1})
    return ChangeSpeed(_KwGroup(TL.Wait(1), group=d, suspend_mobject_updating=False), {0: 1},
                       introducer=which == "introducing group")


@pytest.mark.parametrize(("which", "outer", "frames"), [
    ("group", False, (5, 15)), ("introducing group", True, (5, 15)), ("leaf", False, None)])
def test_a_changespeed_suspends_as_the_group_it_plays(monkeypatch, needs_solver, which, outer, frames) -> None:
    """changespeed.out: `ChangeSpeed(AnimationGroup(Wait(1), group=d, suspend_mobject_updating=False), {0: 1})`
    as the play, and the same with `introducer=True` inside an `AnimationGroup`, suspend `d` over 5 to 15
    (its updater runs on 1-4 and 16-19 only); a held leaf that does not suspend,
    `ChangeSpeed(Rotate(d, suspend_mobject_updating=False), {0: 1})`, leaves `d` running on 1-19 but 5 and 15.
    The freeze holds `d` exactly there."""
    from palladion.timeline.composition import AnimationGroup

    d, b = _two_followed()
    s = TL.Scene(fps=10)
    s.add(d, b)
    play = _speed(which, d)
    play = AnimationGroup(play, key="outer") if outer else play
    s.timeline = TL.Sequential(TL.Wait(0.5), play, TL.Wait(0.5))
    held, named = _held(monkeypatch, s, d.node)
    if frames is None:
        assert (held, named) == ([], [])
    else:
        # the outer group, or the root ChangeSpeed (or the held group's stand-in it is played as)
        assert len(named) == 1 and (named[0] is play or (not outer and getattr(named[0], "group", None) is d))
        assert [(p, f) for p, _, f in held] == [("trim_start", frames), ("trim_end", frames)]


def _changespeed_rows(d):
    """changespeed.out's plays, by name."""
    from palladion.animation.rotation import Rotate
    from palladion.animation.speedmodifier import ChangeSpeed
    from palladion.timeline.composition import AnimationGroup, Succession

    def off_group():
        return _KwGroup(TL.Wait(1), group=d, suspend_mobject_updating=False)

    return {
        "outer_introducing_held_off_group": lambda: AnimationGroup(ChangeSpeed(off_group(), {0: 1}, introducer=True)),
        "root_held_off_group": lambda: ChangeSpeed(off_group(), {0: 1}),
        "root_off_group": off_group,
        "root_held_on_group": lambda: ChangeSpeed(AnimationGroup(TL.Wait(1), group=d), {0: 1}),
        "root_held_off_succession": lambda: ChangeSpeed(_KwSuccession(TL.Wait(1), group=d,
                                                                      suspend_mobject_updating=False), {0: 1}),
        "root_held_off_leaf": lambda: ChangeSpeed(Rotate(d, suspend_mobject_updating=False), {0: 1}),
        "root_held_on_leaf": lambda: ChangeSpeed(Rotate(d), {0: 1}),
        "outer_introducing_held_off_leaf": lambda: AnimationGroup(
            ChangeSpeed(Rotate(d, suspend_mobject_updating=False), {0: 1}, introducer=True)),
        # a held Succession at its defaults: the copy's flag is a Succession's, which suspends nothing itself
        "root_held_succession": lambda: ChangeSpeed(Succession(TL.Wait(1), group=d), {0: 1}),
        "outer_held_succession": lambda: AnimationGroup(ChangeSpeed(Succession(TL.Wait(1), group=d), {0: 1})),
        "outer_introducing_held_succession": lambda: AnimationGroup(
            ChangeSpeed(Succession(TL.Wait(1), group=d), {0: 1}, introducer=True)),
    }


@pytest.mark.parametrize(("case", "held"), [
    ("outer_introducing_held_off_group", True), ("root_held_off_group", True), ("root_off_group", False),
    ("root_held_on_group", True), ("root_held_off_succession", False), ("root_held_off_leaf", False),
    ("root_held_on_leaf", True), ("outer_introducing_held_off_leaf", False), ("root_held_succession", False),
    ("outer_held_succession", True), ("outer_introducing_held_succession", False)])
def test_what_a_changespeed_play_suspends_against_the_release(case, held) -> None:
    """changespeed.out's rows: `d` suspended over the play (its updater on 1-4 and 16-19 only) or running
    (on 1-19 but 5 and 15). The play's answer as the compile plays it (`played`, a ChangeSpeed's stand-in)."""
    from palladion.timeline.animation import played

    d = square()
    assert (d.node in played(_changespeed_rows(d)[case]())._suspends_nodes()) is held
