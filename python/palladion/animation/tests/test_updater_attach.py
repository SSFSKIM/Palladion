"""Manim's updater names on the handle and on the timeline (C3 V5, the updater emitter's
attach surface): `add_updater`, `remove_updater`, `clear_updaters`, `suspend_updating` and
`resume_updating` are the handle's own methods, with Manim's signatures, edits of the
object at the scene's start; `AddUpdater`, `RemoveUpdater` and `ClearUpdaters` are the
timeline's items for the same during the scene. What they record is read by the emitter
at the compile. The other updater names (`update`, `get_updaters`, ...) still raise their
idiom."""

from __future__ import annotations

import pytest

from palladion import Dot, Square, VGroup
from palladion.animation import updaters
from palladion.compat.idioms import IdiomError
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from .updater_seams import emitting, hooks  # noqa: F401  (a fixture)

NAMES = ("add_updater", "remove_updater", "clear_updaters", "suspend_updating", "resume_updating")


def _shift(m, dt):
    m.shift(C.RIGHT * dt)


@pytest.mark.parametrize("name", NAMES)
def test_the_name_is_the_handles_own_method(name) -> None:
    from palladion.mobject.handle import Mobject

    assert name in Mobject.__dict__


def test_add_updater_returns_the_handle(emitting) -> None:
    d = Dot()
    assert d.add_updater(_shift) is d
    assert d.remove_updater(_shift) is d and d.clear_updaters() is d
    assert d.suspend_updating() is d and d.resume_updating() is d


@pytest.mark.parametrize("name", ["update", "get_updaters", "get_family_updaters", "has_time_based_updater"])
def test_the_other_updater_names_still_raise_their_idiom(name) -> None:
    with pytest.raises(IdiomError):
        getattr(Dot(), name)


def test_the_compile_calls_the_emitter_through_the_handles_hooks(monkeypatch) -> None:
    """V3's compile calls `Mobject._plan_updaters` and `_emit_updaters` once each per
    compile, which the emitter fills with `updaters.plan` and `updaters.emit`."""
    calls = []
    for name in ("plan", "emit"):
        real = getattr(updaters, name)
        monkeypatch.setattr(updaters, name, lambda c, h, real=real, name=name: (calls.append(name), real(c, h)))
    d = Dot()
    d.add_updater(_shift)
    s = Scene()
    s.add(d)
    s.timeline = Sequential(Wait(0.5))
    s.to_wire()
    assert calls == ["plan", "emit"]


def test_call_updater_runs_it_now_as_a_base_edit(emitting) -> None:
    d = Dot()
    d.add_updater(lambda m: m.move_to((2.0, 1.0, 0.0)), call_updater=True)
    assert tuple(d.get_center()) == (2.0, 1.0, 0.0)
    e = Dot()
    e.add_updater(_shift, call_updater=True)  # the zero step: nothing moves
    assert tuple(e.get_center()) == (0.0, 0.0, 0.0)


def test_call_updater_reads_every_value_as_authored_at_its_line(emitting) -> None:
    """Manim's call at the line reads the tracker's value there, a number: the base it
    writes does not follow the tracker afterwards."""
    from palladion import ValueTracker

    tr = ValueTracker(1.0)
    d = Dot()
    d.add_updater(lambda m: m.move_to(C.RIGHT * tr.get_value()), call_updater=True)
    from palladion.expr import Expr

    assert not any(isinstance(v, Expr) for v in d.get_center()) and tuple(d.get_center()) == (1.0, 0.0, 0.0)


def test_resume_updating_runs_the_attached_updaters_once_with_a_zero_step(emitting) -> None:
    d = Dot()
    d.add_updater(lambda m: m.set_x(3.0))
    d.suspend_updating()
    d.resume_updating()
    assert d.get_center()[0] == 3.0


def test_the_handles_calls_take_no_point_of_the_timeline() -> None:
    for name in NAMES:
        with pytest.raises(TypeError):
            getattr(Dot(), name)(*((_shift,) if "updater" in name and "clear" not in name else ()), at=None)


@pytest.mark.parametrize("kind", sorted(updaters.ITEMS))
def test_the_items_are_named_in_one_place_and_exported(kind) -> None:
    import palladion

    name = updaters.ITEMS[kind]
    cls = getattr(palladion, name)
    assert cls is getattr(updaters, name) and cls.__name__ == name and cls.kind == kind
    assert cls.__dict__.get("_no_play") is True  # V3's scene-list model plays no updater item
    assert set(updaters.LATER_ITEMS.values()) == {"SuspendUpdating", "ResumeUpdating"}
    assert not any(hasattr(palladion, n) for n in updaters.LATER_ITEMS.values())


def test_the_items_take_manims_arguments_with_its_defaults() -> None:
    from palladion import AddUpdater, ClearUpdaters, RemoveUpdater

    d = Dot()
    a = AddUpdater(d, _shift)
    assert (a.mobject, a.update_function, a.index, a.run_time) == (d, _shift, None, 0.0)
    assert AddUpdater(d, _shift, 0).index == 0
    assert RemoveUpdater(d, _shift).update_function is _shift
    assert ClearUpdaters(d).recursive is True and ClearUpdaters(d, False).recursive is False
    with pytest.raises(TypeError, match="AddUpdater takes a function"):
        AddUpdater(d, 3)


def test_a_copy_keeps_the_updaters(emitting) -> None:
    """Manim's copy keeps `updaters`: the record is in the handle's attributes, which
    `copy()` carries (a new list holding the same entries)."""
    d = Dot()
    d.add_updater(_shift)
    c = d.copy()
    assert updaters._attached_now(c) == [_shift]
    c.clear_updaters()
    assert updaters._attached_now(d) == [_shift] and updaters._attached_now(c) == []


def test_the_record_is_manims_list_at_the_scenes_start(emitting) -> None:
    def f(m):
        pass

    def g(m):
        pass

    d = Dot()
    d.add_updater(f)
    d.add_updater(g, index=0)
    assert updaters._attached_now(d) == [g, f]
    d.add_updater(f)
    d.remove_updater(f)
    assert updaters._attached_now(d) == [g]
    d.suspend_updating()
    assert updaters._attached_now(d) == []
    d.resume_updating()
    assert updaters._attached_now(d) == [g]


def test_clear_and_suspend_reach_the_members_with_recursive(emitting) -> None:
    a, b = Dot(), Square()
    g = VGroup(a, b)
    a.add_updater(_shift)
    b.add_updater(_shift)
    g.suspend_updating()
    assert updaters._attached_now(a) == [] and updaters._attached_now(b) == []
    g.resume_updating()
    g.clear_updaters(recursive=False)
    assert updaters._attached_now(a) == [_shift]
    g.clear_updaters()
    assert updaters._attached_now(a) == [] and updaters._attached_now(b) == []


class _Rover(Dot):
    def roll(self, m, dt):
        m.shift(C.RIGHT * dt)


def test_a_fresh_bound_method_removes_its_updater(emitting) -> None:
    """Manim's `remove_updater` matches by `==`: `r.roll is r.roll` is False, `==` True
    (C3's run, docs/doperpowers/ledgers/2026-12-11-p1-c3-updater-path-runs/)."""
    r = _Rover()
    r.add_updater(r.roll)
    r.remove_updater(r.roll)
    assert updaters._attached_now(r) == []


def test_a_copy_of_a_bound_method_updater_is_bound_to_the_copy(emitting) -> None:
    """Manim's copy deep-copies the updaters, so a method bound to the object is bound to
    the copy (`c.copy().updaters[0].__self__ is copy`)."""
    r = _Rover()
    r.add_updater(r.roll)
    c = r.copy()
    (fn,) = updaters._attached_now(c)
    assert fn.__self__ is c and fn.__func__ is _Rover.roll
    (fn,) = updaters._attached_now(r)
    assert fn.__self__ is r
