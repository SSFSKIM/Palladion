"""The compile's surface for the updater emitter (C3 AD7, AD13; owner V3): `freeze_spans`
(what the freeze holds, and what a stepped property's split goes around), `live`, and the
two calls that hand the emitter the scene's handles. Nothing on trunk uses them, so the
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


def test_the_holds_the_freeze_writes_are_exactly_freeze_spans_gaps(monkeypatch) -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    first, second = Fade(a), Fade(a)  # two leaves of one Parallel: unordered, starting together
    probe = _Asks(b, "_check", lambda c: (c.freeze_spans(a.node, "trim_end"), c.freeze_spans(a.node, "trim_end")))
    s.timeline = TL.Sequential(probe, TL.Parallel(first, second, Fade(a, run_time=2)))
    written = _recording_gaps(monkeypatch)
    s.to_wire()
    once, again = probe.got
    assert once == again and all(x[1] is y[1] for x, y in zip(once, again))  # one gap, one interval
    assert [items for items, _ in once] and all(len(items) == 3 for items, _ in once)  # the group's shared gap
    held = [(p, d) for p, i, d in written if any(x is first for x in i)]
    assert [p for p, _ in held] == ["trim_start", "trim_end"]  # one hold per property over the group, in order
    assert held[1][1] is once[0][1]  # what the freeze held is what freeze_spans gave
    assert held[0][1] is not held[1][1]  # an interval per property, as the freeze made them


def test_a_stepped_property_keeps_its_gaps_in_freeze_spans_and_gets_no_hold() -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    fade = Fade(a)

    def ask(c):
        c.stepped(a.node, "trim_end")
        return None

    probe = _Asks(b, "_plan", ask)
    late = _Asks(b, "_check", lambda c: c.freeze_spans(a.node, "trim_end"))
    s.timeline = TL.Sequential(probe, fade, late)
    assert _holds(s, a) == {"trim_start": [True], "trim_end": []}
    assert [(items, iv) for items, iv in late.got] == [((fade,), late.got[0][1])] and len(late.got) == 1


def test_freeze_spans_before_the_leaves_clips_are_written_is_an_internal_error() -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(_Asks(b, "_plan", lambda c: c.freeze_spans(a.node, "trim_end")), Fade(a))
    with pytest.raises(RuntimeError, match="the freeze is planned before the leaves' clips are written"):
        s.to_wire()


def test_a_property_declared_live_for_an_item_is_not_written_by_it_nor_held_for_it() -> None:
    def opacity_clips(declare):
        a, b = _two_followed()
        s = TL.Scene(fps=30)
        s.add(a, b)
        fade = Fade(a)
        probe = _Asks(b, "_plan", lambda c: declare(c, a, fade))
        late = _Asks(b, "_check", lambda c: c.freeze_spans(a.node, "trim_end"))
        s.timeline = TL.Sequential(probe, fade, late)
        from palladion.ir import schema_fb as fb

        from .test_animate import Played
        from .wiremodel import Model

        model = Model(s.to_wire())
        i = Played(s).order.index(a.node)
        return len(model.clips(i, fb.PropertyId.Opacity)), late.got

    plain, spans = opacity_clips(lambda c, a, fade: None)
    assert plain == 1 and len(spans) == 1  # the fade's opacity clip; trim_end held for it
    live, spans = opacity_clips(lambda c, a, fade: (c.live(a.node, "opacity", fade), c.live(a.node, "trim_end", fade)))
    assert live == 0 and spans == []  # the updater's value shows; nothing frozen for that item
    other, _ = opacity_clips(lambda c, a, fade: c.live(a.node, "fill_opacity", fade))
    assert other == 1  # a declaration for a property the item does not write changes nothing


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
        late = _Asks(b, "_check", lambda c: c.freeze_spans(a.node, "trim_end"))
        s.timeline = TL.Sequential(probe, play, late)
        model = Model(s.to_wire())
        clips = model.clips(Played(s).order.index(a.node), fb.PropertyId.TrimEnd)
        return [c.release for c in clips], late.got

    assert trim_end(None) == ([True], [])  # its own clip, released; nothing else frozen (it writes it)
    for scope in ("leaf", "play"):  # on the leaf, or on the Parallel that holds it: live, and not frozen
        assert trim_end(scope) == ([], []), scope


def test_a_writer_after_freeze_spans_was_asked_is_an_internal_error() -> None:
    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)

    def ask_then_write(c):
        c.freeze_spans(a.node, "trim_end")
        c.tween(a.node, "trim_start", to=(0.2,), during=c.intervals[id(fade)])

    fade = Fade(a)
    s.timeline = TL.Sequential(fade, _Asks(b, "_check", ask_then_write))
    with pytest.raises(RuntimeError, match="after the freeze was planned"):
        s.to_wire()
