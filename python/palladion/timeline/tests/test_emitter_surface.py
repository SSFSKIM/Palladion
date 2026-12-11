"""The compile's surface for the updater emitter (C3 AD7, AD13; owner V3):
`suspension_spans` (what a step clip's split goes around, clustered by the freeze's own
code), `live`, and the two calls that hand the emitter the scene's handles. Nothing on trunk uses them, so the
tests drive them through probes."""

from __future__ import annotations

import pytest

from palladion import timeline as TL
from palladion.mobject.handle import Mobject
from palladion.timeline import compile as Cm

from .test_animate import square
from .test_suspension import Fade, _holds, _two_followed


class _Asks(Fade):
    """A fade that runs `ask(compiler)` from the hook `when` (`_plan` or `_check`)."""

    def __init__(self, mob, when, ask, **kwargs):
        super().__init__(mob, **kwargs)
        self.when, self.ask, self.got = when, ask, None

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        if self.when == "_plan":
            self.got = self.ask(compiler)

    def _check(self, compiler) -> None:
        super()._check(compiler)
        if self.when == "_check":
            self.got = self.ask(compiler)


def _recording_gaps(monkeypatch) -> list:
    """Records every gap the freeze writes a hold over: `(prop, items, interval)`."""
    written = []
    orig = Cm.Compiler.freeze_unwritten

    def freeze(self):
        gaps = Cm.Compiler._gaps

        def recorded(this, node, prop, holds):
            for items, during in gaps(this, node, prop, holds):
                written.append((prop, items, during))
                yield items, during

        monkeypatch.setattr(Cm.Compiler, "_gaps", recorded)
        try:
            return orig(self)
        finally:
            monkeypatch.setattr(Cm.Compiler, "_gaps", gaps)

    monkeypatch.setattr(Cm.Compiler, "freeze_unwritten", freeze)
    return written


def test_the_freeze_and_suspension_spans_cluster_the_same_leaves_by_the_same_code(monkeypatch) -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    first, second, third = Fade(a), Fade(a), Fade(a, run_time=2)  # one Parallel's: unordered, starting together
    probe = _Asks(b, "_check", lambda c: (c.suspension_spans(a.node, "trim_end"),
                                          c.suspension_spans(a.node, "trim_end")))
    s.timeline = TL.Sequential(probe, TL.Parallel(first, second, third))
    written = _recording_gaps(monkeypatch)
    s.to_wire()
    once, again = probe.got
    assert len(once) == 1 and once[0][0] == (first, second, third)  # the group's one shared span
    assert once[0][1] is again[0][1]  # one span, one interval, however often it is asked
    held = [(p, i) for p, i, _ in written if any(x is first for x in i)]
    assert held == [("trim_start", once[0][0]), ("trim_end", once[0][0])]  # the freeze's groups, in order
    assert all(d is not once[0][1] for _, _, d in written)  # an interval of its own, not the freeze's


def _spans(timeline, ask, mob=None):
    """`ask(compiler)`'s answer from a probe after `timeline`'s items, in a scene of the
    squares `a` and `b` (`mob` builds them where given)."""
    a, b = (mob or (lambda: (square(), square(at=(2.0, 0.0)))))()
    s = TL.Scene(fps=30)
    s.add(a, b)
    probe = _Asks(b, "_check", lambda c: ask(c, a))
    items = timeline(a)
    s.timeline = TL.Sequential(*items, probe)
    s.to_wire()
    return items, probe.got


def test_suspension_spans_take_a_property_that_follows_nothing_and_a_leaf_that_writes_it() -> None:
    (fade,), got = _spans(lambda a: [Fade(a)], lambda c, a: (c.suspension_spans(a.node, "translation"),
                                                             c.suspension_spans(a.node, "opacity")))
    translation, opacity = got
    assert [items for items, _ in translation] == [(fade,)]  # a constant base: the fade still suspends it
    assert [items for items, _ in opacity] == [(fade,)]  # the fade writes opacity: still a suspension
    assert translation[0][1] is opacity[0][1]  # one leaf's span is its own interval


def test_suspension_spans_drop_a_leaf_of_no_frames_and_one_declared_live() -> None:
    def timeline(a):
        return [Fade(a, run_time=0.001), Fade(a), Fade(a)]

    items, got = _spans(timeline, lambda c, a: c.suspension_spans(a.node, "opacity"))
    assert [i for i, _ in got] == [(items[1],), (items[2],)]  # the brief fade is no suspension

    def declared(prop, asked):
        a, b = square(), square(at=(2.0, 0.0))
        s = TL.Scene(fps=30)
        s.add(a, b)
        first, second = Fade(a), Fade(a)
        decl = _Asks(b, "_plan", lambda c: c.live(a.node, prop, first))
        probe = _Asks(b, "_check", lambda c: c.suspension_spans(a.node, asked))
        s.timeline = TL.Sequential(decl, first, second, probe)
        s.to_wire()
        return [i for i, _ in probe.got], first, second

    got, first, second = declared("opacity", "opacity")
    assert got == [(second,)]  # live for that property: the updater runs through it
    got, first, second = declared("opacity", "translation")
    assert got == [(first,), (second,)]  # live for another property: still a suspension of this one
    got, first, second = declared("opacity", None)
    assert got == [(second,)]  # the carrier's form: live for any of its properties
    got, first, second = declared(None, None)
    assert got == [(second,)]  # the carrier's own declaration: its updaters run through `first`
    got, first, second = declared(None, "opacity")
    assert got == [(first,), (second,)]  # which a property's split does not read


def test_a_carriers_live_leaf_leaves_its_cluster_before_the_clustering() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    s = TL.Scene(fps=30)
    s.add(a, b)
    live, frozen = Fade(a), Fade(a, run_time=2)  # one Parallel's: unordered, starting together
    decl = _Asks(b, "_plan", lambda c: c.live(a.node, None, live))
    probe = _Asks(b, "_check", lambda c: (c.suspension_spans(a.node, None), c.suspension_spans(a.node, "opacity"),
                                          next(iv for x, iv in c.leaves if x is frozen)))
    s.timeline = TL.Sequential(decl, TL.Parallel(live, frozen), probe)
    s.to_wire()
    carrier, own, its_own = probe.got
    assert [i for i, _ in carrier] == [(frozen,)] and carrier[0][1] is its_own  # alone, over its own interval
    assert [i for i, _ in own] == [(live, frozen)]  # the property's split keeps the shared cluster


def test_suspension_spans_before_live_is_closed_is_an_internal_error() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(_Asks(b, "_plan", lambda c: c.suspension_spans(a.node, "opacity")), Fade(a))
    with pytest.raises(RuntimeError, match="suspension_spans is asked before `live` is closed"):
        s.to_wire()


def test_a_stepped_property_gets_no_hold_and_keeps_its_suspension() -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    fade = Fade(a)

    def ask(c):
        c.stepped(a.node, "trim_end")
        return None

    probe = _Asks(b, "_plan", ask)
    late = _Asks(b, "_check", lambda c: c.suspension_spans(a.node, "trim_end"))
    s.timeline = TL.Sequential(probe, fade, late)
    assert _holds(s, a) == {"trim_start": [True], "trim_end": []}
    assert [items for items, _ in late.got] == [(fade,)]


def test_a_property_declared_live_for_an_item_is_not_written_by_it_nor_held_for_it() -> None:
    def opacity_clips(declare):
        a, b = _two_followed()
        s = TL.Scene(fps=30)
        s.add(a, b)
        fade = Fade(a)
        probe = _Asks(b, "_plan", lambda c: declare(c, a, fade))
        s.timeline = TL.Sequential(probe, fade)
        from palladion.ir import schema_fb as fb

        from .test_animate import Played
        from .wiremodel import Model

        model = Model(s.to_wire())
        i = Played(s).order.index(a.node)
        return len(model.clips(i, fb.PropertyId.Opacity)), [c.release for c in model.clips(i, fb.PropertyId.TrimEnd)]

    plain, held = opacity_clips(lambda c, a, fade: None)
    assert plain == 1 and held == [True]  # the fade's opacity clip; trim_end held for it
    live, held = opacity_clips(lambda c, a, fade: (c.live(a.node, "opacity", fade), c.live(a.node, "trim_end", fade)))
    assert live == 0 and held == []  # the updater's value shows; nothing frozen for that item
    other, _ = opacity_clips(lambda c, a, fade: c.live(a.node, "fill_opacity", fade))
    assert other == 1  # a declaration for a property the item does not write changes nothing
    carrier, held = opacity_clips(lambda c, a, fade: c.live(a.node, None, fade))
    assert carrier == 1 and held == [True]  # the carrier's declaration: neither `released` nor the freeze reads it


def test_live_after_the_leaves_clips_began_is_an_internal_error() -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    fade = Fade(a)
    s.timeline = TL.Sequential(fade, _Asks(b, "_check", lambda c: c.live(a.node, "opacity", fade)))
    with pytest.raises(RuntimeError, match="declared live for Fade after the leaves' clips began"):
        s.to_wire()


def test_the_emitter_is_handed_every_reached_handle_once_per_phase_around_the_leaves_clips(monkeypatch) -> None:
    log = []
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda c, hs: log.append(("plan", list(hs)))))
    monkeypatch.setattr(Mobject, "_emit_updaters", staticmethod(lambda c, hs: log.append(("emit", list(hs)))))
    orig = Cm.Compiler.emit_leaves

    def emit(self):
        log.append(("leaves", None))
        return orig(self)

    monkeypatch.setattr(Cm.Compiler, "emit_leaves", emit)
    a, b = square(), square(at=(2.0, 0.0))
    g = TL.Scene(fps=30)
    g.add(a, b)
    probe = _Asks(a, "_plan", lambda c: log.append(("_plan", None)))
    checked = _Asks(b, "_check", lambda c: log.append(("_check", None)))
    g.timeline = TL.Sequential(probe, checked)
    g.to_wire()
    assert [k for k, _ in log] == ["_plan", "plan", "leaves", "emit", "_check"]
    handed = log[1][1]
    assert handed == log[3][1] and handed[:2] == [a, b]  # Manim's order of the scene's list


def test_live_declared_on_an_item_that_holds_the_writer_neither_writes_nor_freezes_it() -> None:
    from palladion.ir import schema_fb as fb

    from .test_animate import Played
    from .test_suspension import _OwnTrim
    from .wiremodel import Model

    def trim_end(scope):
        a, b = _two_followed()
        s = TL.Scene(fps=30)
        s.add(a, b)
        writer = _OwnTrim(a)  # suspends a and writes its followed trim_end
        play = TL.Parallel(writer)
        probe = _Asks(b, "_plan", lambda c: c.live(a.node, "trim_end", {"leaf": writer, "play": play}[scope])
                      if scope else None)
        late = _Asks(b, "_check", lambda c: [i for i, _ in c.suspension_spans(a.node, "trim_end")])
        s.timeline = TL.Sequential(probe, play, late)
        model = Model(s.to_wire())
        clips = model.clips(Played(s).order.index(a.node), fb.PropertyId.TrimEnd)
        return [c.release for c in clips], late.got, writer

    clips, spans, writer = trim_end(None)
    assert clips == [True] and spans == [(writer,)]  # its own clip, released; it writes it and suspends it
    for scope in ("leaf", "play"):  # on the leaf, or on the Parallel that holds it: live, no suspension
        clips, spans, _ = trim_end(scope)
        assert (clips, spans) == ([], []), scope


def test_suspension_spans_come_in_timeline_order_with_a_remapped_succession_member() -> None:
    from palladion.rate import smooth

    def ordered(timeline):
        a, b = square(), square(at=(2.0, 0.0))
        s = TL.Scene(fps=30)
        s.add(a, b)
        probe = _Asks(b, "_check", lambda c: [i for i, _ in c.suspension_spans(a.node, "opacity")])
        items = timeline(a)
        s.timeline = TL.Sequential(*items[0], probe)
        s.to_wire()
        return items[1], probe.got

    # a Succession under a rate function other than linear: its member is remapped, listed last
    (m1, b1), got = ordered(lambda a: (lambda m1, b1: ([TL.Succession(m1, rate_func=smooth), b1], (m1, b1)))(
        Fade(a), Fade(a)))
    assert got == [(m1,), (b1,)]
    (a1, m1, b1), got = ordered(lambda a: (lambda a1, m1, b1: (
        [TL.Parallel(a1, TL.Succession(m1, rate_func=smooth)), b1], (a1, m1, b1)))(Fade(a), Fade(a), Fade(a)))
    assert got == [(a1, m1), (b1,)]
