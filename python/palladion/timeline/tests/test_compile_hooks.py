"""The compile's hooks for animations (C3 AD5, AD7): `Animation._plan(compiler)` before
any clip is written, with `Compiler.may_change_during`; `Animation._check(compiler)`
after, with `Compiler.writers`, `before` and `held`."""

from __future__ import annotations

import pytest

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
    # inside a lagged group a captured read is taken at the group's start: a member before
    # this one in the group may change the node between that start and this member's end
    assert _probe(lambda p, a, b: TL.LaggedStart(Fade(a), p, lag_ratio=1)) is True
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
