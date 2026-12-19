"""Manim's updater suspension (C3 AD7): while an animation plays, the properties of its
subjects' families that follow an expression (`always`, a `live` read) stop following
it, and follow it again from the animation's end. The lowering is V1's `Clip.release`:
the animation's clip of such a property is released (it holds nothing from its end), and
a property it does not write is held at its current value by a released clip over the
play (under the default frame clock, the animation's own interval: a direct member of a
Parallel is frozen over its own run, not the Parallel's). A path whose points follow an
expression is held whole by a released identity warp, where what its points read may move
during the play (`Compiler._moves_during`)."""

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


def suspended(a, *items):
    """`items` with `a`'s updating suspended around them (`SuspendUpdating(a)` before,
    `ResumeUpdating(a)` after): Manim then draws the plays of `a` from copies born
    suspended, which this build's freeze is; without it, a play whose copy runs `a`'s
    follow is refused by name (FOLLOW_ON_PLAY_COPY, `animation/copies.py`)."""
    from palladion import ResumeUpdating, SuspendUpdating

    return (SuspendUpdating(a), *items, ResumeUpdating(a))


def refused_on_copies(scene) -> str:
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError) as got:
        scene.to_wire()
    assert got.value.code == "FOLLOW_ON_PLAY_COPY", str(got.value)
    return str(got.value)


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


def three_steps(second, plays_a: bool = False):
    """b moves, then a shifts (its target's copy carries the shift, which Manim's follow on that
    copy puts back: suspended around it), then `second`, suspended around it where it plays a."""
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    x2 = keyed(second(a, b), "x2")
    s.timeline = TL.Sequential(keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b1"),
                               *suspended(a, keyed(a.animate(rate_func=linear).shift(C.LEFT), "a1")),
                               *(suspended(a, x2) if plays_a else (x2,)))
    return s, a, b


def test_a_shift_of_a_follower_its_copies_follow_is_refused() -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(a.animate(rate_func=linear).shift(C.LEFT))
    assert "itself writes" in refused_on_copies(s)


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
    s, a, b = three_steps(lambda a, b: a.animate(rate_func=linear).shift(C.DOWN), plays_a=True)
    assert releases(s, a, P.Translation) == [True, True]
    got = centres(pld_ir, s, a, b, (75, 90), "b1", "a1", "x2")
    near(got, {75: (4.5, 1.25), 90: (4.5, 1.75)})


def test_a_chain_releases_only_the_property_that_follows_an_expression() -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(*suspended(a, a.animate.shift(C.LEFT).set_fill(opacity=0.5)))
    assert releases(s, a, P.Translation) == [True] and releases(s, a, P.FillOpacity) == [False]


@pytest.mark.parametrize("group", [TL.Parallel, TL.AnimationGroup])
def test_a_property_the_animation_does_not_write_is_held_over_the_play(pld_ir, group) -> None:
    # Manim suspends the subject's updaters for the play (an AnimationGroup: for the group's)
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = group(keyed(a.animate(run_time=0.5).set_fill(opacity=0.5), "a0"),
                       keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b0"))
    assert "writes while the play may run" in refused_on_copies(s)  # a's copies follow b as it moves
    a0 = keyed(a.animate(run_time=0.5).set_fill(opacity=0.5), "a0")
    b0 = keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b0")
    # suspended around the play (an item stands only between root children); a0's finish
    # resumes a inside it, as Manim's `Animation.finish` does whoever suspended it
    s.timeline = TL.Sequential(*suspended(a, group(a0, b0)))
    assert releases(s, a, P.Translation) == [True]
    got = centres(pld_ir, s, a, b, (10, 20, 30), spans={group.__name__: (0, 30)} if group is TL.AnimationGroup
                  else {"a0": (0, 15), "b0": (0, 30)})
    held, follows = (3.5, 1.75), {20: (3.5 + 20 / 30, 1.75), 30: (4.5, 1.75)}
    near(got, {10: held, 20: follows[20] if group is TL.Parallel else held, 30: follows[30]})


def _unsuspending_shift(a):
    """`.animate` told not to suspend, writing the translation `a`'s follow writes (down 2) and its fill
    opacity, which follows nothing: an exact class the copies' rule admits so (`copies.NON_SUSPENDING`)."""
    return a.animate(suspend_mobject_updating=False).shift(C.DOWN * 2).set_opacity(0.5)


def test_an_animation_that_does_not_suspend_updating_writes_no_release() -> None:
    assert Animation.suspend_mobject_updating is True and TL.AnimationGroup.suspend_mobject_updating is True
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    # writes only its fill opacity, which follows nothing; the followed translation takes no release
    s.timeline = TL.Sequential(a.animate(suspend_mobject_updating=False).set_opacity(0.5))
    assert releases(s, a, P.Translation) == [] and releases(s, a, P.FillOpacity) == [False]


def _refused_as_unplaced(scene, cls: str) -> None:
    """An author's subclass of the timeline's Animation drawing a follower: refused by name, by the
    copies' rule (`PLAY_COPIES_UNMODELLED`), which takes no author's class for a built-in one."""
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError) as got:
        scene.to_wire()
    assert got.value.code == "PLAY_COPIES_UNMODELLED", str(got.value)
    assert f"{cls} is an author's subclass of Animation" in str(got.value)


def test_an_authors_animation_that_does_not_suspend_a_follower_is_refused() -> None:
    class Follow(Animation):
        suspend_mobject_updating = False  # as Manim's UpdateFromFunc, ChangingDecimal, MoveAlongPath

        def changes(self):
            return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]

    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(Follow(a))
    _refused_as_unplaced(s, "Follow")


def test_animate_takes_the_release_s_suspend_mobject_updating() -> None:
    """Manim's `_AnimationBuilder.build` sets each `.animate(...)` argument on the animation
    it builds (mobject.py:3373), so `.animate(suspend_mobject_updating=False)` suspends
    nothing, as an animation whose class does not suspend: the followed translation keeps
    following (no clip), where the default holds it over the play and releases it; the
    property the chain writes takes its ordinary clip either way."""
    def built(anim_of):
        a, b = pair()
        anim = anim_of(a)
        s = TL.Scene(fps=30)
        s.add(a, b)
        s.timeline = TL.Sequential(anim)
        return anim, releases(s, a, P.Translation), releases(s, a, P.FillOpacity)

    off, off_t, off_f = built(lambda a: a.animate(suspend_mobject_updating=False).set_fill(opacity=0.5))
    on, on_t, on_f = built(lambda a: a.animate.set_fill(opacity=0.5))
    assert off.suspend_mobject_updating is False and off._suspends_nodes() == []
    assert on.suspend_mobject_updating is True
    assert (off_t, off_f) == ([], [False]) and (on_t, on_f) == ([True], [False])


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
    s.timeline = TL.Sequential(keyed(_unsuspending_shift(a), "u"),
                               keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b1"))
    assert releases(s, a, P.Translation) == [] and releases(s, a, P.FillOpacity) == [False]
    got = centres(pld_ir, s, a, b, (15, 45, 60), "u", "b1")
    near(got, {15: (3.5, 1.75), 45: (4.0, 1.75), 60: (4.5, 1.75)})  # above b throughout


def test_an_authors_unsuspending_animation_of_a_followed_property_is_refused() -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(keyed(_Unsuspending(a, (0.0, -2.0, 0.0)), "u"))
    _refused_as_unplaced(s, "_Unsuspending")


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
    refused_on_copies(s)  # a's copies follow b as it moves
    inner = TL.AnimationGroup(TL.Succession(a.animate(run_time=0.5).set_fill(opacity=0.5)))
    s.timeline = TL.Sequential(*suspended(a, TL.AnimationGroup(inner, b.animate(rate_func=linear).shift(C.RIGHT),
                                                               key="g")))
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


def test_a_brief_animation_that_may_take_a_frame_of_a_follower_is_refused_on_its_copies() -> None:
    """A play of one frame is asked as any other (C3 V5's copies rule): a 0.025 s shift of the
    follower writes the place its target's copy follows, so it is refused by name; no admitted form
    writes a released clip of a followed property within one frame. One no frame shows builds, and
    writes no clip."""
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(a.animate(run_time=0.025).shift(C.LEFT))
    assert "itself writes" in refused_on_copies(s)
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


# -- a path's points held where what they read may move (`Compiler._moves_during`) --------------
def _held(scene, handle) -> bool:
    """Whether `scene` builds with the points of the handle keyed "held" held: a released clip
    of its geometry (a node the play introduces is found by its key; `handle` names it)."""
    model = Model(scene.to_wire())
    got = [c.release for c in model.clips(model.node("held"), P.Geometry)]
    assert all(got), got
    return bool(got)


def _faded_beside(target, beside, *, run_time=0.8, mobjects=(), after=()):
    """`target` faded in over `run_time` beside `beside`, in one play under Manim's clock."""
    import palladion as PL

    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(*mobjects)
    s.timeline = TL.Sequential(TL.Parallel(PL.FadeIn(target, run_time=run_time), beside), *after)
    return s


def _follows_again(name: str) -> str:
    return f"what {name} follows and FadeIn does not write would follow again from FadeIn's end"


@pytest.mark.parametrize("moves", [True, False])
def test_a_path_ending_at_a_dashed_line_is_held_where_the_dash_phase_moves(moves) -> None:
    """The dashes are cut before a box is taken: a phase that moves moves the line's ends."""
    import palladion as PL

    t = PL.ValueTracker(0.0)
    line = PL.DashedLine(C.LEFT, C.RIGHT)
    line.node.dash_offset = t.get_value()
    end = np.array([line.node.read_box("points", 3), 1.0, 0.0], dtype=object)
    arrow = PL.Arrow(np.zeros(3), end, buff=0, key="held")
    beside = t.animate(run_time=0.8).set_value(0.5) if moves else TL.Wait(0.8)
    s = _faded_beside(arrow, beside, mobjects=(line,))
    assert _held(s, arrow) is moves


@pytest.mark.parametrize("moves", [True, False])
def test_a_path_ending_at_a_traced_curve_is_held_where_the_curves_shape_moves(moves) -> None:
    import palladion as PL

    k = PL.ValueTracker(1.0)
    graph = PL.FunctionGraph(lambda x: k.get_value() * x, x_range=[-1, 1])
    end = np.array([1.5, graph.node.read_box("points", 4), 0.0], dtype=object)
    arrow = PL.Arrow(np.zeros(3), end, buff=0, key="held")
    beside = k.animate(run_time=0.8).set_value(2.0) if moves else TL.Wait(0.8)
    s = _faded_beside(arrow, beside, mobjects=(graph,))
    assert _held(s, arrow) is moves


def test_a_short_item_reading_an_objects_place_builds_while_only_its_member_moves() -> None:
    """A world transform is the object's and its parents': its member's move leaves it, so the
    short fade holds nothing that moves and builds; a read of the member's place is refused."""
    import palladion as PL

    for read, ok in (("owner", True), ("member", False)):
        a, b = PL.Square(), PL.Circle().shift(2 * C.RIGHT)
        a.add(b)
        at = (a if read == "owner" else b).node.read_world(12)
        line = PL.Line(np.zeros(3), np.array([at, 1.0, 0.0], dtype=object), key="held")
        s = _faded_beside(line, b.animate(run_time=1).shift(C.RIGHT), run_time=0.5, mobjects=(a,))
        if ok:
            assert not _held(s, line)
        else:
            with pytest.raises(NotImplementedError, match=_follows_again("Line 'held'")):
                s.to_wire()


def test_a_value_followed_through_another_object_moves_only_where_its_source_moves() -> None:
    """A dot placed by a tracker that a later play moves stands still under the short fade of
    a line reading it, which builds; beside the tracker's move the fade is refused."""
    import palladion as PL

    for later in (True, False):
        t = PL.ValueTracker(0.0)
        dot = PL.Dot()
        dot.node.translation = (t.get_value(), 0.0, 0.0)
        line = PL.Line(np.zeros(3), np.array([dot.node.read("translation", 0), 1.0, 0.0], dtype=object),
                       key="held")
        move = t.animate(run_time=1).set_value(1.0)
        if later:
            s = _faded_beside(line, TL.Wait(1), run_time=0.5, mobjects=(dot,), after=(move,))
            assert not _held(s, line)
        else:
            s = _faded_beside(line, move, run_time=0.5, mobjects=(dot,))
            with pytest.raises(NotImplementedError, match=_follows_again("Line 'held'")):
                s.to_wire()


def test_a_path_reading_whether_another_object_shows_is_held_over_its_removal() -> None:
    """Presence steps the other object's visibility at the shorter FadeOut's end, inside the fade;
    a removal in a later play leaves a short fade beside a wait nothing that moves, and it builds."""
    import palladion as PL

    for later in (False, True):
        other = PL.Square()
        line = PL.Line(np.zeros(3), np.array([other.node.read("visible", 0), 1.0, 0.0], dtype=object), key="held")
        if later:
            s = _faded_beside(line, TL.Wait(1.0), run_time=0.5, mobjects=(other,),
                              after=(PL.FadeOut(other, run_time=0.5),))
            assert not _held(s, line)
        else:
            s = _faded_beside(line, PL.FadeOut(other, run_time=0.5), run_time=1.0, mobjects=(other,))
            assert _held(s, line)


def test_a_path_reading_a_flex_items_place_is_held_as_its_flow_may_move_it() -> None:
    """A flow's lengths (a gap that varies) and its poses move its items, poses on another branch
    of the flow included: a path reading an item's place is held, as the evaluator counts it."""
    import palladion as PL

    a, b = PL.Square(), PL.Circle()
    box = PL.Flex(a, b)
    line = PL.Line(np.zeros(3), np.array([b.node.read_world(12), 1.0, 0.0], dtype=object), key="held")
    s = _faded_beside(line, TL.Wait(1.0), run_time=1.0, mobjects=(box,))
    assert _held(s, line)


def _scale_to(mobject, to, *, rate=None, suspends: bool = True, run_time: float = 0.5):
    """An animation tweening `mobject`'s node `scale` to `to` through the compiler over its
    own interval (`rate` its rate; with `to` zero, what `ShrinkToCenter` leaves in force),
    written without reading the points; with `suspends` False it does not suspend updating."""

    class ScaleTo(Animation):
        suspend_mobject_updating = suspends

        def _write_clips(self, compiler, interval) -> None:
            compiler.tween(self.mobject.node, "scale", to=to, during=interval,
                           **({} if rate is None else {"rate": rate}))

    return ScaleTo(mobject, run_time=run_time)


class ShiftWarp(Animation):
    """Writes its own warp of its subject's points (a shift right by its progress)."""

    def _write_clips(self, compiler, interval) -> None:
        compiler.warp(self.mobject.node, lambda p, x, y: (x + p, y), during=interval)


def _scaled_arrow(scale, play: str = "fade", *, rotation=None, then=None, before=lambda a, g: (),
                  after=lambda a, g: (), beside=None, with_it=lambda a, g: (), exact: bool = False):
    """An Arrow whose end follows a tracker, keyed "held", its node's scale set to `scale`
    (None: unset) and its rotation to `rotation`, then `then(arrow)` (an author's change
    before the play), played by `play` ("fade", "indicate" of a
    group holding it, "grow", "grow there and back" or "warp", a `ShiftWarp`) beside the
    tracker's move (and the plays `with_it(arrow, group)` makes), after the plays
    `before(arrow, group)` makes and before those
    `after(arrow, group)` makes; `beside(arrow, group)` makes an animation started with
    `before`'s and run beside them and the play (on the default clock: under Manim's, a
    sequence below a parallel play is refused; so with `exact`)."""
    import palladion as PL
    from palladion.rate import there_and_back

    t = PL.ValueTracker(-0.25)
    arrow = PL.Arrow(np.zeros(3), np.array([0.0, t.get_value(), 0.0], dtype=object), buff=0, key="held")
    if scale is not None:
        arrow.node.scale = scale
    if rotation is not None:
        arrow.node.rotation = rotation
    if then is not None:
        then(arrow)
    g = PL.VGroup(arrow)
    move = t.animate(run_time=0.8).set_value(-0.5)
    s = TL.Scene(fps=30, frame_clock="manim") if beside is None and not exact else TL.Scene(fps=30)
    if play == "fade":
        it = PL.FadeIn(arrow, run_time=0.8)
    elif play == "grow":
        it = PL.GrowArrow(arrow, run_time=0.8)
    elif play == "grow there and back":
        it = PL.GrowArrow(arrow, run_time=0.8, rate_func=there_and_back)
    elif play == "warp":
        s.add(g)
        it = ShiftWarp(arrow, run_time=0.8)
    else:  # Indicate of a group holding it (of the Arrow itself it is refused: the tip follows an expression)
        s.add(g)
        it = PL.Indicate(g, run_time=0.8)
    plays = TL.Sequential(*before(arrow, g), TL.Parallel(it, *with_it(arrow, g), move), *after(arrow, g), TL.Wait(0.2))
    s.timeline = plays if beside is None else TL.Parallel(beside(arrow, g), plays)
    return s


def _no_warning(scene) -> bool:
    """Whether `scene` holds its arrow's points, with `PointsNotHeldWarning` an error."""
    import warnings

    from palladion.timeline.compile import PointsNotHeldWarning

    with warnings.catch_warnings():
        warnings.simplefilter("error", PointsNotHeldWarning)
        return _held(scene, None)


@pytest.mark.parametrize("play", ["fade", "indicate", "grow"])
def test_a_path_whose_frame_is_a_number_other_than_zero_is_held(play) -> None:
    for scale in (None, (2.0, 2.0, 1.0)):
        assert _no_warning(_scaled_arrow(scale, play))


@pytest.mark.parametrize("case", ["own clip ends at zero", "shrunk after", "indicated before", "chained to one",
                                  "turned about z", "card root an expression", "scaled beside it"])
def test_what_the_frame_does_where_the_capture_does_not_see_it_leaves_the_path_held(case) -> None:
    """The capture sees the frame as the play starts: not the clips of the plays starting
    with it (its own, or a sibling's), or clips after it."""
    import palladion as PL

    if case == "own clip ends at zero":
        s = _scaled_arrow(None, "grow there and back")
    elif case == "shrunk after":
        s = _scaled_arrow(None, "fade", after=lambda a, g: (_scale_to(a, (0.0, 0.0, 1.0)),))
    elif case == "indicated before":  # there and back: it ends where it started
        s = _scaled_arrow(None, "indicate", before=lambda a, g: (PL.Indicate(g, run_time=0.5),))
    elif case == "scaled beside it":  # a sibling suspending it, scaling it from the same instant (on the default
        # clock: under Manim's, two writers of what the arrow draws in one root child are refused)
        s = _scaled_arrow(None, "indicate", exact=True,
                          with_it=lambda a, g: (_scale_to(a, (2.0, 2.0, 1.0), run_time=0.8),))
    elif case == "chained to one":
        s = _scaled_arrow(None, "indicate", before=lambda a, g: (
            _scale_to(a, (0.0, 0.0, 1.0)), _scale_to(a, (1.0, 1.0, 1.0))))
    elif case == "turned about z":
        s = _scaled_arrow(None, "fade", rotation=(0.0, 0.0, 0.7071067811865476, 0.7071067811865476))
    else:  # its frame is below the card's root (captures.cpp embedding_frame)
        from palladion.mobject.embed import InWorld

        k = PL.ValueTracker(1.0)
        t = PL.ValueTracker(-0.25)
        arrow = PL.Arrow(np.zeros(3), np.array([0.0, t.get_value(), 0.0], dtype=object), buff=0, key="held")
        card = InWorld(PL.VGroup(arrow))
        card.node.scale = (k.get_value(), k.get_value(), 1.0)
        s = TL.Scene(fps=30, frame_clock="manim")  # faded in: what a card scaled by an expression holds is not moved
        s.timeline = TL.Sequential(TL.Parallel(PL.FadeIn(card, run_time=0.8),
                                               t.animate(run_time=0.8).set_value(-0.5)), TL.Wait(0.2))
    assert _no_warning(s)


@pytest.mark.parametrize("case", ["zero base", "zeroed before", "chained to zero", "expression", "edge-on",
                                  "running as it starts"])
def test_a_path_whose_frame_may_not_invert_as_the_play_starts_follows_and_is_named(case) -> None:
    """The build does not prove that the frame the identity warp captures the points in can
    be inverted: the path is left following, as before the hold, and named."""
    import palladion as PL
    from palladion.timeline.compile import PointsNotHeldWarning

    zero = lambda a, g: (_scale_to(a, (0.0, 0.0, 1.0)),)  # noqa: E731
    if case == "zero base":
        s = _scaled_arrow((0.0, 0.0, 1.0))
    elif case == "zeroed before":
        s = _scaled_arrow(None, "indicate", before=zero)
    elif case == "chained to zero":  # from 2 toward -2 at half its rate: it ends at zero, not -0.5
        s = _scaled_arrow(None, "indicate", before=lambda a, g: (
            _scale_to(a, (2.0, 2.0, 1.0)), _scale_to(a, (-2.0, -2.0, 1.0), rate=lambda p: 0.5 * p)))
    elif case == "expression":
        k = PL.ValueTracker(1.0)
        s = _scaled_arrow((k.get_value(), k.get_value(), 1.0))
    elif case == "edge-on":  # its y turned into depth
        s = _scaled_arrow(None, rotation=(0.5, 0.5, 0.5, 0.5))
    else:  # from 1 to -1 over a second, crossing zero as the play starts at its middle
        s = _scaled_arrow(None, "indicate", before=lambda a, g: (TL.Wait(0.5),),
                          beside=lambda a, g: _scale_to(a, (-1.0, -1.0, 1.0), suspends=False, run_time=1.0))
    with pytest.warns(PointsNotHeldWarning, match=r"Indicate|FadeIn") as got:
        assert not _held(s, None)
    text = str(got[0].message)
    assert "'held'" in text and "follows what it reads while" in text, text


@pytest.mark.parametrize("case", ["zero base", "expression", "edge-on"])
def test_the_named_fix_as_worded_has_the_path_held(case) -> None:
    """The warning's fix as worded: scale 1 and no rotation, settled before the play."""
    import palladion as PL

    k = PL.ValueTracker(1.0)
    scale, rotation = {"zero base": ((0.0, 0.0, 1.0), None), "expression": ((k.get_value(), k.get_value(), 1.0), None),
                       "edge-on": (None, (0.5, 0.5, 0.5, 0.5))}[case]

    def fix(arrow) -> None:
        arrow.node.scale = (1.0, 1.0, 1.0)
        arrow.node.rotation = (0.0, 0.0, 0.0, 1.0)

    assert _no_warning(_scaled_arrow(scale, rotation=rotation, then=fix))


def test_a_play_that_writes_the_points_itself_is_not_named() -> None:
    """The warning names only a hold that would be written: a play warping the points
    itself holds them its own way, whatever the scale."""
    import palladion as PL

    import warnings

    from palladion.timeline.compile import PointsNotHeldWarning

    k = PL.ValueTracker(1.0)
    s = _scaled_arrow((k.get_value(), k.get_value(), 1.0), "warp")
    with warnings.catch_warnings():
        warnings.simplefilter("error", PointsNotHeldWarning)
        model = Model(s.to_wire())
    assert model.clips(model.node("held"), P.Geometry)  # its own warp


def _evaluated_points(pld_ir, scene, name: str) -> list[list[float]]:
    """The points of the node keyed "held" as the engine evaluates it at each of the scene's
    frames (`pld-ir evaluate`), an empty list where its path is empty."""
    import json
    import subprocess

    built = pld_ir.build(scene, name)
    assert built.returncode == 0, built.stderr
    package = str(pld_ir.tmp / f"{name}.pldn")
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", package], capture_output=True, text=True,
                                     check=True).stdout)
    node = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "held")
    out = subprocess.run([pld_ir.exe, "evaluate", package], capture_output=True, text=True)
    assert out.returncode == 0, out.stderr
    return [[float.fromhex(v) for v in json.loads(line)["nodes"][node]["geometry"].get("points", [])]
            for line in out.stdout.splitlines()]


def _frame_case(case: str):
    """The scene of one frame case end to end, and the frame its play starts at (30 fps)."""
    import palladion as PL

    if case == "edge-on":
        return _scaled_arrow(None, rotation=(0.5, 0.5, 0.5, 0.5)), 0
    if case == "zero base":
        return _scaled_arrow((0.0, 0.0, 1.0)), 0
    if case == "chained to zero":
        return _scaled_arrow(None, "indicate", before=lambda a, g: (
            _scale_to(a, (2.0, 2.0, 1.0)), _scale_to(a, (-2.0, -2.0, 1.0), rate=lambda p: 0.5 * p))), 30
    if case == "turned about z":
        return _scaled_arrow(None, rotation=(0.0, 0.0, 0.7071067811865476, 0.7071067811865476)), 0
    from palladion.core import Camera
    from palladion.mobject import InWorld, Mobject

    k = PL.ValueTracker(1.0)
    t = PL.ValueTracker(-0.25)
    arrow = PL.Arrow(np.zeros(3), np.array([0.0, t.get_value(), 0.0], dtype=object), buff=0, key="held")
    card = InWorld(PL.VGroup(arrow))
    card.node.scale = (k.get_value(), k.get_value(), 1.0)
    camera = Camera()
    camera.translation = (0.0, 0.0, 5.0)
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(Mobject(camera))
    s.timeline = TL.Sequential(TL.Parallel(PL.FadeIn(card, run_time=0.8), t.animate(run_time=0.8).set_value(-0.5)),
                               TL.Wait(0.2))
    return s, 0


@pytest.mark.parametrize("case", ["turned about z", "card root an expression"])
def test_end_to_end_a_frame_the_build_proves_holds_the_points_in_the_engine(case, pld_ir) -> None:
    """The build's mirror of the engine's frame (`_warp_frame`, `_linear`) against the engine:
    where it proves the frame, the engine's hold keeps the points, frozen while what they
    read moves, and they follow again after the play."""
    import warnings

    from palladion.timeline.compile import PointsNotHeldWarning

    scene, start = _frame_case(case)
    with warnings.catch_warnings():
        warnings.simplefilter("error", PointsNotHeldWarning)
        got = _evaluated_points(pld_ir, scene, "proved")
    assert all(got), [k for k, p in enumerate(got) if not p]
    assert got[start + 12] == got[start], (got[start], got[start + 12])
    assert got[start + 27] != got[start]


@pytest.mark.parametrize("case", ["edge-on", "zero base", "chained to zero"])
def test_end_to_end_a_frame_the_build_does_not_prove_is_one_the_engine_cannot_hold(case, pld_ir, monkeypatch) -> None:
    """The mirror against the engine the other way: where the build does not prove the frame,
    the path follows with its points in every frame. With the hold written anyway, the
    engine's identity warp gives its start path back whatever the frame (captures.cpp
    `warp`): the points the following path has as the play starts, held through it."""
    import warnings

    from palladion.timeline import compile as kernel
    from palladion.timeline.compile import PointsNotHeldWarning

    scene, start = _frame_case(case)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", PointsNotHeldWarning)
        got = _evaluated_points(pld_ir, scene, "following")
    assert all(got), [k for k, p in enumerate(got) if not p]
    monkeypatch.setattr(kernel.Compiler, "_frame_unproved", lambda self, node, items: False)
    scene, start = _frame_case(case)
    forced = _evaluated_points(pld_ir, scene, "forced")
    assert forced[start + 12] == forced[start] == got[start], (got[start], forced[start], forced[start + 12])
    assert got[start + 12] != got[start]
