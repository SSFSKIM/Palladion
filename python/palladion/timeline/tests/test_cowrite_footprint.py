"""The nested co-write check (`Compiler._nested_cowrites`) runs after the checks, so it takes a
leaf's changes from what the compile recorded when it asked them (`Compiler.changes_of`) in
place of calling `changes()` again. Across the co-write shapes the suite builds (the nested
pairs of test_nested_cowrite, the flat-form siblings of test_clock_t's group pairs, and the
covered fades), the compile asked every leaf the check reaches, and the recorded nodes are
exactly those its `changes()` names, so the footprint, and with it what the check warns on,
is the one `changes()` gave."""

from __future__ import annotations

import warnings

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import cowrites


def _cells():
    return P.VGroup(*[P.Square(side_length=0.5).move_to([0.5 * i, 0.5 * j, 0]) for i in range(3) for j in range(3)])


def _triples(fade_last):
    g = _cells()
    lag = P.LaggedStart(*[c.animate.set_fill(opacity=0.35) for c in g], lag_ratio=0.15, run_time=1.3)
    fade = P.FadeIn(g, run_time=1.3)
    return [g], TL.Sequential(TL.Parallel(lag, fade) if fade_last else TL.Parallel(fade, lag), TL.Wait(0.5))


def _remover():
    a, b = P.Square(), P.Circle()
    return [a, b], TL.Sequential(P.AnimationGroup(P.Succession(P.FadeOut(b), TL.Wait(1)), P.Indicate(b, run_time=2)))


def _apart(form):
    a, b = P.Square(), P.Circle()
    if form == "group":
        play = P.AnimationGroup(P.Succession(TL.Wait(1), P.FadeOut(b)), P.Indicate(b, run_time=1))
    else:
        play = TL.Parallel(TL.Sequential(TL.Wait(1), P.FadeOut(b)), P.Indicate(b, run_time=1))
    return [a, b], TL.Sequential(play)


def _flat():
    a, b = P.Square(), P.Circle()
    return [a, b], TL.Sequential(TL.Parallel(P.FadeOut(b), P.Indicate(b)))


def _member():
    a, b = P.Square(), P.Circle()
    g = P.VGroup(a, b)
    return [g], TL.Sequential(TL.Parallel(P.LaggedStart(P.Indicate(a), P.Indicate(b)), g.animate.shift(P.UP)))


def _mp(compose):
    sq = P.Square(side_length=1.0)
    path = P.Line(P.LEFT * 2, P.RIGHT * 2)
    fade, move = P.FadeIn(sq, run_time=1), P.MoveAlongPath(sq, path, run_time=1)
    play = TL.Parallel(P.LaggedStart(fade), move) if compose else TL.Parallel(P.LaggedStart(move), fade)
    return [], TL.Sequential(play, TL.Wait(0.5))


def _pair(pair, window):
    d = P.Dot()
    if pair == "replace":
        first = P.ReplacementTransform(d, P.Dot(P.UP))
        last = P.ReplacementTransform(d, P.Dot(2 * P.RIGHT))
    else:
        first = (P.FadeIn if pair == "in-out" else P.FadeOut)(d, run_time=.5 if window == "covered" else 1)
        last = P.FadeOut(d, run_time=.5 if window == "short" else 1)
    return [d], TL.Sequential(P.AnimationGroup(first, last, lag_ratio=.5 if window == "stagger" else 0), TL.Wait(.5))


def _cover(case):
    d = P.Dot()
    pair = {"out_out_same": lambda: (P.FadeOut(d), P.FadeOut(d)),
            "out_out_covered": lambda: (P.FadeOut(d, run_time=.5), P.FadeOut(d)),
            "fill_out_same": lambda: (d.animate.set_fill(opacity=.3), P.FadeOut(d))}[case]()
    return [d], TL.Sequential(P.AnimationGroup(*pair), TL.Wait(.5))


SHAPES = {
    "triples": lambda: _triples(True), "triples_rev": lambda: _triples(False), "remover": _remover,
    "apart_group": lambda: _apart("group"), "apart_parallel": lambda: _apart("parallel"), "flat": _flat,
    "member": _member, "mp_compose": lambda: _mp(True), "mp_overwrite": lambda: _mp(False),
    **{f"pair_{p}_{w}": (lambda p=p, w=w: _pair(p, w))
       for p in ("in-out", "out-out") for w in ("same", "covered", "stagger", "short")},
    "pair_replace_same": lambda: _pair("replace", "same"), "pair_replace_stagger": lambda: _pair("replace", "stagger"),
    **{f"cover_{c}": (lambda c=c: _cover(c)) for c in ("out_out_same", "out_out_covered", "fill_out_same")},
}


@pytest.mark.parametrize("shape", sorted(SHAPES))
def test_each_leaf_the_nested_check_reaches_has_exactly_its_changes_nodes(shape, monkeypatch) -> None:
    added, timeline = SHAPES[shape]()
    seen: list = []
    warn = cowrites.warn_composed

    def capture(compiler):
        seen.append(compiler)
        return warn(compiler)

    monkeypatch.setattr(cowrites, "warn_composed", capture)
    s = TL.Scene(fps=30)
    s.add(*added)
    s.timeline = timeline
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        s.to_wire()  # every shape builds on the exact clock: a refusal fails here
    assert seen, "the exact clock's co-write pass ran"
    compiler, reached = seen[-1], 0
    for child in compiler._root_children()[0]:
        units: list = []
        compiler._cowrite_units(child, units, written=True)
        for u in units:
            x = u["x"]
            named = {id(c.node) for c in x.changes()}
            asked = compiler.changes_of.get(id(x))
            assert asked is not None, (shape, type(x).__name__, "never asked")
            assert set(asked) == named, (shape, type(x).__name__, len(asked), len(named))
            assert set(u["fp"]) == set(compiler._footprint(x)), (shape, type(x).__name__)
            reached += 1
    assert reached >= 2, shape


def test_rebuilding_a_group_keeps_its_record_to_each_compile(monkeypatch) -> None:
    """The record of the members' changes is the compiler's alone: rebuilding a group that holds
    a ChangeSpeed (a fresh stand-in each build) records the same number of leaves every time,
    leaves nothing on the authored group, and keeps no earlier compiler alive."""
    import gc
    import weakref

    seen: list = []
    warn = cowrites.warn_composed

    def capture(compiler):
        seen.append(compiler)
        return warn(compiler)

    monkeypatch.setattr(cowrites, "warn_composed", capture)
    a, b = P.Square(), P.Circle()
    group = P.AnimationGroup(P.ChangeSpeed(a.animate.shift(P.UP), speedinfo={.5: 2.}), P.FadeIn(b))
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(group)
    sizes, gone, keys = [], [], []
    for _ in range(3):
        s.to_wire()
        keys.append(set(vars(group)))  # a build's own caches, the same each build
        compiler = seen.pop()
        sizes.append(len(compiler.changes_of))
        gone.append(weakref.ref(compiler))
        del compiler
    gc.collect()
    assert sizes[0] >= 2 and len(set(sizes)) == 1, sizes
    assert keys[0] == keys[-1] and not any("change" in k for k in keys[-1]), keys
    assert all(r() is None for r in gone[:-1]), [r() is None for r in gone]


def test_an_animation_that_asks_a_helper_group_records_only_its_own(monkeypatch) -> None:
    """The record holds only what the compile itself asked: an animation whose changes() asks
    a helper group's changes (members of its own, outside the timeline) leaves the outer
    record with exactly the outer timeline's leaves. (The compile asks every timeline item to
    prepare before any clip, so a helper made of library animations, or a second compile,
    inside the first is not one it supports.)"""
    from palladion import mobject as M
    from palladion.core import Tracker
    from palladion.rate import linear
    from palladion.timeline.animation import Animation, Change

    class Plain(Animation):
        def __init__(self, mob, **kw):
            super().__init__(mob, rate_func=linear, **kw)

        def changes(self):
            return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]

    class Probe(Plain):
        def __init__(self, mob, helper, **kw):
            super().__init__(mob, **kw)
            self.helper = helper

        def changes(self):
            assert self.helper.changes()  # the helper's members name nodes, under no record
            return super().changes()

    seen: list = []
    warn = cowrites.warn_composed

    def capture(compiler):
        seen.append(compiler)
        return warn(compiler)

    monkeypatch.setattr(cowrites, "warn_composed", capture)
    x, b = M.Mobject(Tracker(key="x")), P.Circle()
    helper = P.AnimationGroup(Plain(M.Mobject(Tracker(key="h1"))), Plain(M.Mobject(Tracker(key="h2"))))
    probe, fade = Probe(x, helper), P.FadeIn(b)
    s = TL.Scene(fps=30)
    s.add(x, b)
    s.timeline = TL.Sequential(TL.Parallel(probe, fade))
    s.to_wire()
    assert set(seen[-1].changes_of) == {id(probe), id(fade)}, len(seen[-1].changes_of)


def _nested_named(timeline, *added) -> list:
    from palladion.timeline.cowrites import PlayComposedWarning

    s = TL.Scene(fps=30)
    s.add(*added)
    s.timeline = timeline
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        s.to_wire()
    return [w.message.text for w in got if isinstance(w.message, PlayComposedWarning)
            and "at once in the play at" in w.message.text]


def _custom():
    from palladion import mobject as M
    from palladion.core import Tracker
    from palladion.rate import linear
    from palladion.mobject.handle import family_nodes
    from palladion.timeline.animation import Animation, Change

    class Reach(Animation):
        """Acts on a tracker of its own and writes another object's opacity: what it writes
        is known only from its changes."""

        def __init__(self, mob, target, **kw):
            super().__init__(mob, rate_func=linear, **kw)
            self.reached = family_nodes([target], "Reach")

        def changes(self):
            return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.reached]

    return M, Tracker, Reach


def test_a_grouped_member_whose_changes_are_a_helper_groups_has_the_groups_whole_footprint() -> None:
    """A member of a group returning a helper group's changes carries `by` naming the helper's
    members, not its own: the record cannot attribute them, so every member of the group has
    the group's whole footprint, and the overlap with a later FadeIn of what it writes warns."""
    M, Tracker, Reach = _custom()

    class Borrow(Reach):
        def __init__(self, mob, helper, **kw):
            super().__init__(mob, mob, **kw)
            self.helper = helper

        def changes(self):
            return self.helper.changes()

    sq = P.Square()
    t, u = M.Mobject(Tracker(key="t")), M.Mobject(Tracker(key="u"))
    helper = P.AnimationGroup(Reach(u, sq))
    group = P.AnimationGroup(Borrow(t, helper))
    named = _nested_named(TL.Sequential(TL.Parallel(group, P.FadeIn(sq)), TL.Wait(0.5)), sq, t, u)
    assert len(named) == 1, named


def test_a_group_that_rebuilds_its_changes_gives_its_members_its_whole_footprint() -> None:
    """A group subclass that rebuilds its changes drops `by`: every member has the group's whole
    footprint, and the overlap with a later FadeIn of what a member writes warns."""
    from palladion.timeline.animation import Change

    M, Tracker, Reach = _custom()

    class Rebuilt(P.AnimationGroup):
        def changes(self):
            return [Change(c.node, c.prop, c.value, tween=c.tween, finish=c.finish) for c in super().changes()]

    sq = P.Square()
    t = M.Mobject(Tracker(key="t"))
    named = _nested_named(TL.Sequential(TL.Parallel(Rebuilt(Reach(t, sq)), P.FadeIn(sq)), TL.Wait(0.5)), sq, t)
    assert len(named) == 1, named


def test_a_group_that_overrides_changes_keeping_by_gives_every_member_the_union(monkeypatch) -> None:
    """The override alone is enough to fall back: a group subclass whose changes() keeps a valid
    `by` still gives each of its two members, writing distinct objects, the union of both."""
    M, Tracker, Reach = _custom()

    class Kept(P.AnimationGroup):
        def changes(self):
            return list(super().changes())

    seen: list = []
    warn = cowrites.warn_composed

    def capture(compiler):
        seen.append(compiler)
        return warn(compiler)

    monkeypatch.setattr(cowrites, "warn_composed", capture)
    a, b = P.Square(), P.Circle()
    t, u = M.Mobject(Tracker(key="t")), M.Mobject(Tracker(key="u"))
    first, second = Reach(t, a), Reach(u, b)
    s = TL.Scene(fps=30)
    s.add(a, b, t, u)
    s.timeline = TL.Sequential(Kept(first, second))
    s.to_wire()
    rec = seen[-1].changes_of
    union = {id(n) for n in a.family_nodes()} | {id(n) for n in b.family_nodes()}
    assert set(rec[id(first)]) == set(rec[id(second)]) == union, (len(rec[id(first)]), len(union))


def test_a_flash_beside_a_fade_of_another_object_is_not_warned() -> None:
    """Flash's members are its lines' flashes, attributed line by line: beside a FadeIn of a
    square in one group, no line is counted as writing the square."""
    sq = P.Square()
    assert not _nested_named(TL.Sequential(P.AnimationGroup(P.Flash(P.ORIGIN), P.FadeIn(sq)), TL.Wait(0.5)), sq)


def test_a_flash_does_not_take_the_plays_warning_from_a_real_pair() -> None:
    """The play's one warning is the shift and the fade of the square, not a flash line."""
    sq = P.Square()
    play = TL.Parallel(P.AnimationGroup(P.Flash(P.ORIGIN), sq.animate.shift(P.UP)), P.FadeIn(sq))
    named = _nested_named(TL.Sequential(play, TL.Wait(0.5)), sq)
    assert len(named) == 1 and ".animate at " in named[0] and "FadeIn at " in named[0], named
