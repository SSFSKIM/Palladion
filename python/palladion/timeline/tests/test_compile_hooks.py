"""The compile's hooks for animations (C3 AD5, AD7): `Animation._plan(compiler)` before
any clip is written, with `Compiler.may_change_during`; `Animation._check(compiler)`
after, with `Compiler.writers`, `before` and `held`."""

from __future__ import annotations

import pytest

from palladion import expr as X
from palladion import mobject as M
from palladion import timeline as TL
from palladion.core import Group as CoreGroup
from palladion.core import Tracker
from palladion.rate import linear
from palladion.theme import UP
from palladion.timeline.animation import Animation, Change


def path(key: str) -> M.VMobject:
    return M.VMobject(key=key).set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0]])


class Log(Animation):
    """Records when the compile asks it, into `log`."""

    def __init__(self, mob, name: str, log: list, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.name, self.log = name, log

    def _plan(self, compiler) -> None:
        self.log.append(("plan", self.name))

    def changes(self):
        self.log.append(("changes", self.name))
        return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]

    def _check(self, compiler) -> None:
        self.log.append(("check", self.name))


def test_plan_runs_before_any_clip_and_check_after_for_every_leaf_and_member_in_authored_order() -> None:
    x, y = M.Mobject(Tracker(key="x")), M.Mobject(Tracker(key="y"))
    log: list = []
    s = TL.Scene(fps=30)
    s.add(x, y)
    s.timeline = TL.Sequential(Log(x, "a", log), TL.Parallel(TL.LaggedStart(Log(x, "b", log), Log(y, "c", log)),
                                                              Log(y, "d", log)))
    s.to_wire()
    phases = [p for p, _ in log]
    assert [n for p, n in log if p == "plan"] == ["a", "b", "c", "d"]
    assert [n for p, n in log if p == "check"] == ["a", "b", "c", "d"]
    assert phases.index("changes") > max(i for i, p in enumerate(phases) if p == "plan")
    assert min(i for i, p in enumerate(phases) if p == "check") > max(i for i, p in enumerate(phases)
                                                                       if p == "changes")


class Probe(Animation):
    """Asks, before emission, whether its subject's node may change while it plays."""

    def __init__(self, mob, **kw):
        super().__init__(mob, **kw)
        self.answer = None

    def _plan(self, compiler) -> None:
        self.answer = compiler.may_change_during(self.mobject.node, self)


class Fade(Animation):
    def changes(self):
        return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]


def _probe(timeline_of, follows: bool = False) -> bool:
    """Probe(a) in `timeline_of(probe, a, b)`, with a and b on the scene (and a following b
    when `follows`)."""
    a, b = path("a"), path("b")
    if follows:
        a.always.next_to(b, UP)  # a's translation follows an expression
    s = TL.Scene(fps=30)
    s.add(a, b)
    probe = Probe(a)
    s.timeline = timeline_of(probe, a, b)
    s.to_wire()
    return probe.answer


def test_may_change_during_asks_the_tree_whether_another_leaf_may_overlap() -> None:
    assert _probe(lambda p, a, b: TL.Sequential(Fade(a), p, Fade(a))) is False  # wholly before, wholly after
    assert _probe(lambda p, a, b: TL.Parallel(p, Fade(b))) is False  # another node
    assert _probe(lambda p, a, b: TL.Parallel(p, Fade(a).at(5.0))) is True  # the tree does not order them
    assert _probe(lambda p, a, b: TL.LaggedStart(p, Fade(a))) is True
    # Overlapping members share a capture; at a full lag the first member has settled.
    assert _probe(lambda p, a, b: TL.LaggedStart(Fade(a), p, lag_ratio=.5)) is True
    assert _probe(lambda p, a, b: TL.LaggedStart(Fade(a), p, lag_ratio=1)) is False
    assert _probe(lambda p, a, b: TL.Succession(Fade(a), p)) is False  # a Succession's member starts on its own
    assert _probe(lambda p, a, b: TL.Sequential(TL.Wait(1), p)) is False


def test_may_change_during_sees_an_ancestor_and_a_followed_transform() -> None:
    a = path("a")
    owner = M.Owner(CoreGroup(key="o"), a)
    s = TL.Scene(fps=30)
    s.add(owner)
    probe = Probe(a)
    s.timeline = TL.Parallel(probe, Fade(owner))  # the owner's node draws a's
    s.to_wire()
    assert probe.answer is True
    assert _probe(lambda p, a, b: TL.Sequential(p), follows=True) is True
    assert _probe(lambda p, a, b: TL.Sequential(p)) is False


class TrimTo(Animation):
    """Writes a path's `trim_end` to `value`, and refuses to share it with another writer
    the tree does not order against it: what a check of V5's is written as."""

    def __init__(self, mob, value: float, seen: dict | None = None, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.value, self.seen = value, seen if seen is not None else {}

    def changes(self):
        v = self.value
        return [Change(self.mobject.node, "trim_end", lambda p, cur: (cur[0] + (v - cur[0]) * p,))]

    def _check(self, compiler) -> None:
        node = self.mobject.node
        writers = compiler.writers(node, "trim_end")
        self.seen["writers"] = writers
        self.seen[self.value] = compiler.held(node, "trim_end", at=self)
        others = [w for w in writers if w is not self and not compiler.before(w, self)
                  and not compiler.before(self, w)]
        if others:
            raise ValueError(f"{type(others[0]).__name__} writes trim_end beside TrimTo")


def test_check_refuses_an_overlapping_writer_and_reads_what_the_property_holds() -> None:
    a = path("a")
    seen: dict = {}
    s = TL.Scene(fps=30)
    s.add(a)
    first, second = TrimTo(a, 0.5, seen), TrimTo(a, 0.8, seen)
    s.timeline = TL.Sequential(first, TL.Wait(1), second)
    s.to_wire()
    assert seen["writers"] == [first, second]
    assert seen[0.5] == (1.0,) and seen[0.8] == (0.5,)  # the base, then what the first left
    s.timeline = TL.Parallel(TrimTo(a, 0.5), TrimTo(a, 0.8).at(0.5))
    with pytest.raises(ValueError, match="writes trim_end beside TrimTo"):
        s.to_wire()


def test_writers_are_a_groups_members_and_held_is_none_where_unknown() -> None:
    a, b = path("a"), path("b")
    seen: dict = {}
    s = TL.Scene(fps=30)
    s.add(a, b)
    member = TrimTo(a, 0.5, seen)
    s.timeline = TL.Sequential(TL.LaggedStart(member, Fade(b)), TrimTo(a, 0.3, seen))
    s.to_wire()
    assert seen["writers"][0] is member and len(seen["writers"]) == 2
    assert seen[0.3] == (0.5,)  # after the group: what its clip ends on
    t = M.ValueTracker(0.7)
    a.node.trim_end = t.value  # an expression: no number at compile
    s.timeline = TL.Sequential(TrimTo(a, 0.5, seen))
    s.to_wire()
    assert seen[0.5] is None


# -- a clip that is not a Change: `Compiler.warp`, `Animation._write_clips`, `Animation.during` --------
class Bend(Animation):
    """Warps its subject's path by `x + k·p·y` over its own interval, through the compiler,
    and records the interval it was given before its changes were asked for."""

    def __init__(self, mob, k: float = 1.0, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.k = k

    def changes(self):
        self.seen_during = self.during
        return []

    def _write_clips(self, compiler, interval) -> None:
        self.wrote_on = interval
        compiler.warp(self.mobject.node, lambda p, x, y: (x + self.k * p * y, y), during=interval)


def _labels_of_warps(model, key: str) -> list:
    from palladion.ir import schema_fb as fb

    return [model.labels[c.interval] for c in model.clips(model.node(key), fb.PropertyId.Geometry)]


def test_warp_writes_a_geometry_clip_for_the_animation_being_compiled() -> None:
    from .wiremodel import Model

    a = path("a")
    s = TL.Scene(fps=30)
    s.add(a)
    bend = Bend(a, key="bend")
    s.timeline = TL.Sequential(bend)
    model = Model(s.to_wire())
    assert _labels_of_warps(model, "a") == ["bend"]
    assert bend.seen_during is bend.wrote_on  # assigned before changes() was asked for
    t = M.Mobject(Tracker(key="t"))
    s = TL.Scene(fps=30)
    s.add(t)
    s.timeline = TL.Sequential(Bend(t))
    with pytest.raises(TypeError, match="Bend.*no geometry to warp"):
        s.to_wire()


def test_members_of_a_lagged_group_each_warp_on_their_own_interval() -> None:
    from .wiremodel import Model

    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    wa, wb = Bend(a, key="wa"), Bend(b, key="wb")
    s.timeline = TL.LaggedStart(wa, wb, lag_ratio=0.5, key="g")
    model = Model(s.to_wire())
    assert _labels_of_warps(model, "a") == ["wa"] and _labels_of_warps(model, "b") == ["wb"]
    assert wa.seen_during is wa.wrote_on and wb.seen_during is wb.wrote_on


class Dim(Animation):
    """Writes its subject's opacity through the compiler on its own interval (a clip of its
    own the engine evaluates today, where a warp is not yet)."""

    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "opacity", to=(0.5,), during=interval)


def test_a_members_own_interval_is_placed_at_its_lag(pld_ir) -> None:
    from .test_timeline import by_label

    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.Wait(1), TL.LaggedStart(Dim(a, key="da"), Dim(b, key="db"), lag_ratio=0.5,
                                                          key="g"))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    spans = by_label(pld_ir.spans())
    assert spans["g"] == (30, 75) and spans["da"] == (30, 60) and spans["db"] == (45, 75)


def test_a_member_that_warps_is_refused_where_the_group_remaps_its_time() -> None:
    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.LaggedStart(Bend(a), Bend(b), lag_ratio=0.5, rate_func=lambda t: t * t)
    with pytest.raises(NotImplementedError, match="linear rate"):
        s.to_wire()


def test_members_own_intervals_are_frames_of_the_groups_clock(pld_ir) -> None:
    """Two members of 0.02 s, one after the other: the group is one frame at 30 fps (0.04 s,
    rounded); each member's interval is its start and end on that clock, so the group does
    not grow past its frame."""
    from .test_timeline import by_label

    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.LaggedStart(Dim(a, run_time=0.02, key="da"), Dim(b, run_time=0.02, key="db"),
                                              lag_ratio=1, key="g"), TL.Wait(1, key="after"))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    spans = by_label(pld_ir.spans())
    assert spans["after"][0] == 1 and spans["da"] == (0, 1) and spans["db"][1] <= 1


def test_a_uniformly_retimed_linear_group_places_its_members_scaled(pld_ir) -> None:
    from .test_timeline import by_label

    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.LaggedStart(Dim(a, key="da"), Dim(b, key="db"), lag_ratio=0.5, run_time=3, key="g")
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    spans = by_label(pld_ir.spans())
    assert spans["da"] == (0, 60) and spans["db"] == (30, 90)  # 1.5 s of members over 3 s: twice as long


class DimGroup(TL.AnimationGroup):
    """A group that writes a clip of its own besides its members'."""

    def _write_clips(self, compiler, interval) -> None:
        self.wrote_on = interval
        compiler.tween(self.animations[0].mobject.node, "stroke_width", to=(1.0,), during=interval)


def test_a_nested_group_that_writes_its_own_clips_writes_them() -> None:
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    inner = DimGroup(Fade(a), key="inner")
    s.timeline = TL.LaggedStart(Fade(b), inner, lag_ratio=0.5, key="g")
    model = Model(s.to_wire())
    clips = model.clips(model.node("a"), fb.PropertyId.StrokeWidth)
    assert [model.labels[c.interval] for c in clips] == ["inner"]


class Eased(Animation):
    """Tweens a path's `trim_end` to 0 under `rate_func`, as a Change's tween (`via="change"`)
    or through `compiler.tween`."""

    def __init__(self, mob, via: str, **kw):
        super().__init__(mob, **kw)
        self.via = via

    def changes(self):
        from palladion.core import FROM_CURRENT

        if self.via != "change":
            return []
        return [Change(self.mobject.node, "trim_end", lambda p, cur: (cur[0] * (1 - self.rate_func(p)),),
                       tween=(FROM_CURRENT, (0.0,), self.rate_func))]

    def emit(self, compiler, interval) -> None:
        super().emit(compiler, interval)
        if self.via == "compiler":
            compiler.tween(self.mobject.node, "trim_end", to=(0.0,), during=interval, rate=self.rate_func)


@pytest.mark.parametrize("via", ["change", "compiler"])
def test_held_is_where_an_eased_tween_ends(via) -> None:
    a = path("a")
    seen: dict = {}
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(Eased(a, via, rate_func=lambda p: p / 2), TrimTo(a, 0.9, seen))
    s.to_wire()
    assert seen[0.9] == (0.5,)  # the engine holds the tween at its rate's end: halfway


class Direct(Animation):
    """Writes a clip on the node itself, beside the compiler."""

    def emit(self, compiler, interval) -> None:
        self.mobject.node.tween("trim_end", to=0.2, during=interval)


def test_held_is_none_beside_a_clip_the_compiler_did_not_write() -> None:
    a = path("a")
    seen: dict = {}
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(Direct(a), TrimTo(a, 0.5, seen), TrimTo(a, 0.7, seen))
    s.to_wire()
    assert seen[0.5] is None and seen[0.7] is None


def test_writers_lists_only_what_was_written() -> None:
    class Steady(TrimTo):
        suspend_mobject_updating = False  # on a followed property it writes nothing

    a = path("a")
    t = M.ValueTracker(0.7)
    a.node.trim_end = t.value  # follows the tracker
    seen: dict = {}
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(Steady(a, 0.2, seen))
    s.to_wire()
    assert seen["writers"] == []


def test_held_after_a_compiler_tween_with_the_default_rate_and_a_turn_under_a_half_rate() -> None:
    class Plain(Animation):
        def emit(self, compiler, interval) -> None:
            compiler.tween(self.mobject.node, "trim_end", to=(0.3,), during=interval)

    class HalfTurn(Animation):
        def emit(self, compiler, interval) -> None:
            compiler.tween(self.mobject.node, "rotation", to=(0.0, 0.0, 1.0, 0.0), during=interval,
                           rate=lambda p: p / 2)

    class Reads(Animation):
        def _check(self, compiler) -> None:
            node = self.mobject.node
            self.got = (compiler.held(node, "trim_end", at=self), compiler.held(node, "rotation", at=self))

    a = path("a")
    s = TL.Scene(fps=30)
    s.add(a)
    r = Reads(a)
    s.timeline = TL.Sequential(Plain(a), HalfTurn(a), r)
    s.to_wire()
    assert r.got == ((0.3,), None)  # linear by default: its target; a turn's halfway is a slerp, not a lerp


def test_held_after_a_turn_to_a_quaternion_that_is_not_unit_is_the_evaluators() -> None:
    class Turn(Animation):
        def emit(self, compiler, interval) -> None:
            compiler.tween(self.mobject.node, "rotation", to=(0.0, 0.0, 0.0, -2.0), during=interval)

    class Reads(Animation):
        def _check(self, compiler) -> None:
            self.got = compiler.held(self.mobject.node, "rotation", at=self)

    a = path("a")
    s = TL.Scene(fps=30)
    s.add(a)
    r = Reads(a)
    s.timeline = TL.Sequential(Turn(a), r)
    s.to_wire()
    assert r.got == (0.0, 0.0, 0.0, 1.0)  # normalized, and the shortest arc from the identity


def test_held_after_a_turn_to_a_quaternion_that_varies_is_none() -> None:
    s = TL.Scene(fps=30)
    angle = X.time()

    class Turn(Animation):
        def emit(self, compiler, interval) -> None:
            compiler.tween(self.mobject.node, "rotation", to=(0.0, 0.0, angle, 1.0), during=interval)

    class Reads(Animation):
        def _check(self, compiler) -> None:
            self.got = compiler.held(self.mobject.node, "rotation", at=self)

    a = path("a")
    s.add(a)
    r = Reads(a)
    s.timeline = TL.Sequential(Turn(a), r)
    s.to_wire()
    assert r.got is None  # not a number at the compile: no answer, and no read of the input


# -- the transaction restores what the scene reads (`Compiler.outside`) -------------------------
class Grows(Animation):
    """Makes, in `_prepare`, a tracker its subject's opacity reads (through a second
    tracker when `via`), listed by no `_handles()`, and animates the tracker read last."""

    def __init__(self, mob, *, via: bool = False):
        super().__init__(mob, rate_func=linear)
        self.via, self.t = via, None

    def _prepare(self) -> None:
        super()._prepare()
        if self.t is None:
            self.t = M.ValueTracker(0)
            read = self.t.node.read("value", 0)
            if self.via:  # the subject reads a tracker whose value reads this one
                self.middle = Tracker()
                self.middle.value = (read, 0.0)
                read = self.middle.read("value", 0)
            self.mobjects[0].node.opacity = read

    def changes(self):
        return [Change(self.t.node, "value", lambda p, cur: (p, cur[1]))]


@pytest.mark.parametrize("via", [False, True], ids=["read", "read through a tracker"])
def test_a_tracker_the_scene_reads_and_no_item_names_is_restored(via) -> None:
    sq = path("sq")
    s = TL.Scene(fps=10)
    s.add(sq)
    s.timeline = Grows(sq, via=via)
    first = s.to_wire()
    assert s.timeline.t.node.parent is None
    assert s.to_wire() == first  # the tracker keeps no clip of the first compile


class Drives(Animation):
    """Makes, in `_prepare`, a tracker no item lists, and writes it and a clip of its
    subject that reads it: the tracker is reached only by clips this compile writes."""

    def __init__(self, mob):
        super().__init__(mob, rate_func=linear)
        self.t = None

    def _prepare(self) -> None:
        super()._prepare()
        if self.t is None:
            self.t = M.ValueTracker(0)

    def changes(self):
        t = self.t.node
        return [Change(t, "value", lambda p, cur: (p, cur[1])),
                Change(self.mobjects[0].node, "opacity", lambda p, cur: (t.read("value", 0),))]


def test_a_tracker_only_the_compiles_clips_reach_is_restored() -> None:
    sq = path("sq")
    s = TL.Scene(fps=10)
    s.add(sq)
    s.timeline = Drives(sq)
    first = s.to_wire()
    assert s.timeline.t.node.parent is None
    assert s.to_wire() == first


def test_a_tracker_a_failed_compile_wrote_is_restored() -> None:
    sq = path("sq")
    s = TL.Scene(fps=10)
    s.add(sq)
    d = Drives(sq)

    class Fails(Animation):
        def _check(self, compiler) -> None:
            raise RuntimeError("refused after the clips are written")

    s.timeline = TL.Sequential(d, Fails(sq))
    with pytest.raises(RuntimeError, match="refused after"):
        s.to_wire()
    s.timeline = d
    s.to_wire()  # the tracker kept no clip of the failed compile


def test_outside_walks_an_expression_many_trees_share_once(monkeypatch) -> None:
    from palladion.timeline import presence
    from palladion.timeline.compile import Compiler

    walked = [0]
    walk = presence._read_targets

    def counted(exprs, seen=None):  # each call walks an expression once: count what it adds
        seen = set() if seen is None else seen
        before = len(seen)
        out = walk(exprs, seen)
        walked[0] += len(seen) - before
        return out

    monkeypatch.setattr(presence, "_read_targets", counted)
    n, trackers = 300, 600
    z = Tracker()
    shared = z.read("value", 0)
    for k in range(n):  # one expression of about 3n operations, held by every tracker
        shared = shared + z.read("value", 0) * float(k)
    ts = []
    for _ in range(trackers):
        t = Tracker()
        t.value = (shared, 0.0)
        ts.append(t)
    total = ts[0].read("value", 0)
    for t in ts[1:]:
        total = total + t.read("value", 0)
    sq = path("sq")
    sq.node.opacity = total
    s = TL.Scene(fps=10)
    s.add(sq)
    out = Compiler(s).outside()
    assert len(out) == trackers + 1
    # the subject's sum (about 2 per tracker) and the shared expression once, not once per tracker
    assert walked[0] < 3 * trackers + 4 * n, walked[0]


class FollowsTime(Animation):
    """Fades its subject by a detached tracker whose value follows the scene's time, and
    suspends that tracker: the compile holds it, a node no item names and no base reads."""

    def __init__(self, mob, t):
        super().__init__(mob, rate_func=linear)
        self.t = t

    def changes(self):
        t = self.t
        return [Change(self.mobjects[0].node, "opacity", lambda p, cur: (t.read("value", 0) * p,))]

    def _suspends_nodes(self):
        return [*self.subjects(), self.t]


def test_a_tracker_a_suspension_holds_is_restored() -> None:
    from palladion import expr as X

    t = Tracker()
    t.value = (X.time(), 0.0)
    sq = path("sq")
    s = TL.Scene(fps=10)
    s.add(sq)
    s.timeline = FollowsTime(sq, t)
    first = s.to_wire()
    assert t.parent is None
    assert s.to_wire() == first


# -- a lagged group's clock: `Compiler.clock`, `warp` and `tween` on it ----------------------
class Slide(Animation):
    """Writes a warp of its subject on its clock (`Compiler.clock`): `x + 1 + k·q·y` at its
    progress q, whose map at progress 0 is not the identity, so what it shows before its
    window is seen; records the clock it was given."""

    def __init__(self, mob, k: float = 1.0, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.k = k

    def _write_clips(self, compiler, interval) -> None:
        self.clock = compiler.clock(self)
        compiler.warp(self.mobject.node, lambda p, x, y: (x + 1.0 + self.k * p * y, y), during=self.clock)


class DimOnClock(Animation):
    """A tween of its subject's opacity to 0.5 on its clock (a morph's progress clip is a
    tween of `morph_progress`, written the same way)."""

    def __init__(self, mob, **kw):
        super().__init__(mob, rate_func=linear, **kw)

    def _write_clips(self, compiler, interval) -> None:
        self.clock = compiler.clock(self)
        compiler.tween(self.mobject.node, "opacity", to=(0.5,), during=self.clock)


def test_an_animation_outside_a_lagged_group_runs_on_its_own_clock() -> None:
    from fractions import Fraction

    a = path("a")
    s = TL.Scene(fps=30)
    s.add(a)
    slide = Slide(a, key="slide")
    s.timeline = TL.Sequential(TL.Wait(0.5), slide)
    s.to_wire()
    assert slide.clock.interval is slide.during and (slide.clock.start, slide.clock.end) == (Fraction(0), Fraction(1))


def test_a_lagged_members_clock_is_the_groups_with_its_exact_window() -> None:
    from fractions import Fraction

    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    sa, sb = Slide(a, run_time=1), Slide(b, run_time=0.99)
    g = TL.AnimationGroup(sa, sb, lag_ratio=0.51, key="g")
    s.timeline = TL.Sequential(TL.Wait(1), g)
    s.to_wire()
    (s0, e0), (s1, e1) = g.timings
    M_ = Fraction(g.max_end_time)
    assert sa.clock.interval is sb.clock.interval is g.during
    assert (sa.clock.start, sa.clock.end) == (Fraction(s0) / M_, Fraction(e0) / M_)
    assert (sb.clock.start, sb.clock.end) == (Fraction(s1) / M_, Fraction(e1) / M_)
    assert sa.clock.start == 0 and sb.clock.end == 1 and float(sb.clock.start) == pytest.approx(0.51 / 1.5)
    assert sb.clock.start * 45 % 1 != 0  # a lag of a fraction of a frame (15.3 of the group's 45), kept


def _group_alpha(g, member: int, frame: int, g0: int, frames: int) -> float:
    """Manim's alpha of member `member` at `frame`: the group's linear progress there, as
    the member's clip((t - start) / (end - start), 0, 1)."""
    from fractions import Fraction

    start, end = (Fraction(x) for x in g.timings[member])
    t = Fraction(frame - g0, frames) * Fraction(g.max_end_time)
    return float(min(max((t - start) / (end - start), Fraction(0)), Fraction(1)))


def test_a_lagged_members_own_clips_run_on_the_groups_clock_at_a_fractional_lag(pld_ir) -> None:
    """A member starting 15.3 frames into a 45-frame group (fps 30): its warp and its tween
    are written over the group's interval, so it captures and shows its map at progress 0
    from the group's start, and its progress at each frame is the group-clock alpha,
    clamped to its window (exact, not rounded to frames)."""
    from palladion.ir import schema_fb as fb

    from .test_timeline import by_label
    from .wiremodel import Model

    a, b, c = path("a"), path("b"), path("c")
    s = TL.Scene(fps=30)
    s.add(a, b, c)
    sa, sb, dc = Slide(a, run_time=1), Slide(b, run_time=0.99), DimOnClock(c, run_time=0.99)
    g = TL.AnimationGroup(sa, TL.AnimationGroup(sb, dc), lag_ratio=0.51, key="g")
    s.timeline = TL.Sequential(TL.Wait(1, key="before"), g)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    spans = by_label(pld_ir.spans())
    g0, g1 = spans["g"]
    assert (g0, g1) == (30, 75)
    model = Model(s.to_wire())
    solved = [(st, en) for _, st, en in pld_ir.spans()]
    (warp_b,) = model.clips(model.node("b"), fb.PropertyId.Geometry)
    assert model.labels[warp_b.interval] == "g" and solved[warp_b.interval] == (g0, g1)
    x, y = 0.3, 0.7
    for frame in (g0, g0 + 10, g0 + 15, g0 + 16, g0 + 30, g0 + 44, g1):
        q = (frame - g0) / (g1 - g0)
        alpha = _group_alpha(g, 1, frame, g0, g1 - g0)
        got = model.eval(warp_b.outputs[0], (q, x, y))
        assert got == pytest.approx(x + 1.0 + alpha * y, abs=1e-6), frame
        if frame <= g0 + 15:
            assert alpha == 0.0  # before its window: its map at progress 0, shown from the group's start
        opacity = model.value(model.node("c"), fb.PropertyId.Opacity, frame, solved, unset=(1.0,))
        assert opacity[0] == pytest.approx(1.0 - 0.5 * alpha, abs=1e-6), frame


def _follows_a_tracker():
    from palladion.mobject import ValueTracker, VMobject

    t = ValueTracker(1.0)
    return t, VMobject(expression_points=True).set_points_as_corners([[0, 0, 0], [t.get_value(), 0, 0], [1, 1, 0]])


def test_a_clocked_warp_of_followed_geometry_is_checked_on_the_clock_it_writes_on() -> None:
    """The second member's warp of a path whose points follow a tracker is written over
    the group's whole interval, which spans the group's suspension: released, not refused
    as its own shorter window would be."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    _, a = _follows_a_tracker()
    b = path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.LaggedStart(Slide(b), Slide(a), lag_ratio=0.5, key="g", suspend_mobject_updating=True)
    model = Model(s.to_wire())
    (clip,) = model.clips(_index_of(s, a), fb.PropertyId.Geometry)
    assert model.labels[clip.interval] == "g" and clip.release
    # a member that does not use the clock is still checked on its own window
    _, a2 = _follows_a_tracker()
    b2 = path("b2")
    s = TL.Scene(fps=30)
    s.add(a2, b2)
    s.timeline = TL.LaggedStart(Bend(b2), Bend(a2), lag_ratio=0.5, suspend_mobject_updating=True)
    with pytest.raises(NotImplementedError, match="suspends its updating"):
        s.to_wire()


def _index_of(s, mob) -> int:
    from .test_animate import Played

    return Played(s).order.index(mob.node)


class SlideBy(Animation):
    """Warps its subject by `x + f() + p` on its clock, `f` read when the map is traced."""

    def __init__(self, mob, f, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.f = f

    def _write_clips(self, compiler, interval) -> None:
        compiler.warp(self.mobject.node, lambda p, x, y: (x + self.f() + p, y), during=compiler.clock(self))


class DimTo(Animation):
    """Tweens its subject's opacity to `f()` on its clock."""

    def __init__(self, mob, f, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.f = f

    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "opacity", to=(self.f(),), during=compiler.clock(self))


@pytest.mark.parametrize("member", [SlideBy, DimTo], ids=["a warp's map", "a tween's end"])
def test_a_clocked_clip_that_reads_live_state_outside_the_groups_window_is_refused(member) -> None:
    """Manim holds a lagged member's value outside its window (before it, what its begin()
    wrote at the group's start; after, what it wrote last), where a clip over the group's
    interval reads the tracker at every instant: refused, naming the captured read. A
    member with the group's whole window, and a captured read, are written."""
    from palladion.mobject import ValueTracker

    def scene(make_member, lag_ratio=1.0):
        t = ValueTracker(0.0)
        a, b = path("a"), path("b")
        s = TL.Scene(fps=30)
        s.add(a, b, t)
        group = TL.AnimationGroup(Slide(b), make_member(t, a), lag_ratio=lag_ratio)  # the member from 1 s
        s.timeline = TL.Parallel(group, t.animate.set_value(1.0))
        return s

    with pytest.raises(NotImplementedError, match="Parallel") as info:
        scene(lambda t, a: member(a, t.get_value)).to_wire()
    # A captured read is valid in a warp's map, not in a tween's endpoint (PACKAGE_INVALID in pld-ir):
    # the message offers it only where it works.
    assert ("captured" in str(info.value)) == (member is SlideBy), str(info.value)
    if member is SlideBy:
        scene(lambda t, a: member(a, lambda: t.node.read("value", 0, captured=True))).to_wire()
    scene(lambda t, a: member(a, t.get_value), lag_ratio=0.0).to_wire()  # the group's whole window


def test_two_clocked_writes_of_one_property_are_refused_naming_both() -> None:
    """Disjoint windows on one clock are still two clips over the group's interval."""
    a = path("a")
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.AnimationGroup(Slide(a, key="first"), Slide(a, key="second"), lag_ratio=1)
    with pytest.raises(NotImplementedError, match=r"(?s)Slide.*Slide.*Succession"):
        s.to_wire()
    s.timeline = TL.Succession(Slide(a), Slide(a))
    s.to_wire()


class FadesTo(Animation):
    """A change of its subject's opacity (composed into its lagged group's clip)."""

    def __init__(self, mob, **kw):
        super().__init__(mob, rate_func=linear, **kw)

    def changes(self):
        return [Change(n, "opacity", lambda p, cur: (1.0 - 0.5 * p,)) for n in self.subjects()]


@pytest.mark.parametrize("other", ["a sibling's own interval", "the group's clip", "a parallel writer"])
def test_a_clocked_clip_and_another_clip_of_the_property_while_the_group_plays_are_refused(other) -> None:
    """A member's clip on its group's clock covers the group's whole interval: another
    absolute clip of the property while the group plays overlaps it, whatever the windows."""
    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    clocked = DimOnClock(a)
    if other == "a sibling's own interval":
        s.timeline = TL.AnimationGroup(clocked, Dim(a), lag_ratio=1)
        names = r"DimOnClock.*Dim\b"
    elif other == "the group's clip":
        s.timeline = TL.AnimationGroup(Slide(b), clocked, FadesTo(a), lag_ratio=.5)
        names = r"DimOnClock.*AnimationGroup"
    else:
        s.timeline = TL.Parallel(TL.AnimationGroup(Slide(b), clocked, lag_ratio=1), FadesTo(a))
        names = r"DimOnClock.*FadesTo"
    with pytest.raises(NotImplementedError, match=rf"(?s){names}.*Succession or a Sequential"):
        s.to_wire()


def test_a_clocked_clip_beside_writers_the_tree_orders_is_written() -> None:
    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(FadesTo(a), TL.AnimationGroup(Slide(b), DimOnClock(a), lag_ratio=1), Dim(a))
    s.to_wire()
    s.timeline = TL.AnimationGroup(Slide(b), DimOnClock(a), FadesTo(a), lag_ratio=1)
    s.to_wire()


def test_a_clocked_clip_spans_only_the_suspenders_its_interval_covers() -> None:
    """The inner group's clock covers the inner group's window, not the outer group's,
    which suspends the tracker-driven path from its start (frame 0) to its end (frame 90):
    the clip on the inner clock (frames 30-60) does not span it, and is refused."""
    _, a = _follows_a_tracker()
    b = path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    inner = TL.AnimationGroup(Slide(b), Slide(a), lag_ratio=1)
    outer_hold = FadesTo(a, run_time=3)
    outer_hold.suspend_mobject_updating = True
    s.timeline = TL.AnimationGroup(TL.Succession(TL.Wait(1), inner), outer_hold)
    with pytest.raises(NotImplementedError, match="suspends its updating"):
        s.to_wire()


class SlideArray(Animation):
    """A warp on its clock whose map returns an object array holding `f()`, and counts
    the calls of its map."""

    def __init__(self, mob, f, **kw):
        super().__init__(mob, rate_func=linear, **kw)
        self.f, self.calls = f, 0

    def _write_clips(self, compiler, interval) -> None:
        import numpy as np

        def fn(p, x, y):
            self.calls += 1
            return np.array([x + self.f() + p, y], dtype=object)

        compiler.warp(self.mobject.node, fn, during=compiler.clock(self))


def test_the_live_read_check_reads_the_clip_written_and_traces_the_map_once() -> None:
    from palladion.mobject import ValueTracker

    for f, refused in ((lambda t: t.get_value, True), (lambda t: (lambda: 0.5), False)):
        t = ValueTracker(0.0)
        a, b = path("a"), path("b")
        s = TL.Scene(fps=30)
        s.add(a, b, t)
        m = SlideArray(a, f(t))
        s.timeline = TL.AnimationGroup(Slide(b), m, lag_ratio=1)
        if refused:
            with pytest.raises(NotImplementedError, match="reads live"):
                s.to_wire()
        else:
            s.to_wire()
        assert m.calls == 1


class Lighten(Animation):
    """An additive tween of its subject's opacity on its clock."""

    def __init__(self, mob, **kw):
        super().__init__(mob, rate_func=linear, **kw)

    def _write_clips(self, compiler, interval) -> None:
        compiler.tween(self.mobject.node, "opacity", to=(-0.2,), additive=True, during=compiler.clock(self))


def test_an_additive_clocked_tween_beside_another_clip_of_the_property_is_written(pld_ir) -> None:
    a, b = path("a"), path("b")
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.AnimationGroup(Slide(b), Lighten(a), FadesTo(a), lag_ratio=1)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_an_additive_tween_does_not_supply_the_base_of_an_explicit_hold(pld_ir) -> None:
    from palladion import Dot
    from palladion.animation.tests.golden import Evaluated

    t = M.ValueTracker(1.)
    dot = Dot(key="dot")
    dot.node.opacity = t.value
    lighten = Lighten(dot)
    lighten.suspend_mobject_updating = False
    hold = TL.AnimationGroup(TL.Wait(1), group=dot, suspend_mobject_updating=True)
    s = TL.Scene(fps=30)
    s.add(dot)
    s.timeline = TL.Sequential(TL.Parallel(lighten, hold, t.animate(rate_func=linear).set_value(0.4)), TL.Wait(0.1))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert ev.prop("dot", "opacity", 15) == pytest.approx([0.9])  # held 1.0 plus half of -0.2
    assert ev.prop("dot", "opacity", 30) == pytest.approx([0.4])


def test_a_clock_counts_its_whole_frames() -> None:
    """`Clock.frames`: the whole frames its interval spans at the scene's rate, or None
    where the span is not whole frames, a lagged group's clock included (its beat is the
    nearer whole frame, but its run time is what counts)."""
    a, b, c = path("a"), path("b"), path("c")
    s = TL.Scene(fps=30)
    s.add(a, b, c)
    sa, sb = Slide(a, run_time=1), Slide(b, run_time=0.99)
    odd = Slide(c, run_time=0.51)
    s.timeline = TL.Sequential(TL.AnimationGroup(sa, sb, lag_ratio=0.51), odd)
    s.to_wire()
    assert sa.clock.frames == sb.clock.frames == 45  # the group's clock: 1.5 s
    assert odd.clock.frames is None  # its own, 15.3 frames
    whole = Slide(c, run_time=0.5)
    s.timeline = TL.Sequential(whole)
    s.to_wire()
    assert whole.clock.frames == 15
    ga, gb = Slide(a, run_time=1), Slide(b, run_time=0.75)
    s.timeline = TL.Sequential(TL.AnimationGroup(ga, gb, lag_ratio=0.5))  # 1.25 s: 37.5 frames
    s.to_wire()
    assert ga.clock.frames is gb.clock.frames is None
    ea, eb = Slide(a, run_time=0.5), Slide(b, run_time=0.5)
    s.timeline = TL.Sequential(TL.AnimationGroup(ea, eb, lag_ratio=1, run_time=(1, 2)))  # elastic: 1 s is a bound
    s.to_wire()
    assert ea.clock.frames is eb.clock.frames is None


def test_root_child_flattens_sequentials_reached_only_through_sequentials() -> None:
    from palladion.timeline.compile import Compiler

    x, y = subjects = [M.Mobject(Tracker(key=k)) for k in "xy"]
    s = TL.Scene(fps=30)
    s.add(*subjects)
    a, b, w = Slide(x), Slide(y), TL.Wait(0.5)
    par = TL.Parallel(a, b)
    s.timeline = TL.Sequential(TL.Sequential(w, TL.Sequential(par)))
    c = Compiler(s, for_build=False)
    assert c._root_children()[0] == [w, par]
    assert [c.root_child(i) for i in (a, b, par, w, s.timeline)] == [par, par, par, w, w]
    lone = Slide(x)
    s.timeline = lone
    assert Compiler(s, for_build=False).root_child(lone) is lone
