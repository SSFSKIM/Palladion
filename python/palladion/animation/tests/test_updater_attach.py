"""Manim's updater names on the handle (C3 V5, the updater emitter's attach surface):
`add_updater`, `remove_updater`, `clear_updaters`, `suspend_updating` and
`resume_updating` are the handle's own methods, with Manim's signatures and a timeline
point `at=`; what they record is read by the emitter at the compile (`updaters.emit`).
The other updater names (`update`, `get_updaters`, ...) still raise their idiom."""

from __future__ import annotations

import pytest

from palladion import Dot, Square, VGroup
from palladion.animation import updaters
from palladion.compat.idioms import IdiomError
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from .updater_seams import emitting, pending  # noqa: F401  (a fixture)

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


def test_until_the_compile_calls_the_emitter_add_updater_waits_for_it() -> None:
    """Without the compile's call (`Compiler.EMITS_UPDATERS`), an updater would be dropped
    at the build without a word: `add_updater` raises the seam's exception instead."""
    with pytest.raises(updaters.WAITING["emit"]):
        Dot().add_updater(_shift)


@pending("emit", "the compile calls updaters.emit after its leaves' clips are written")
def test_an_updater_builds_through_the_compile_as_it_stands() -> None:
    d = Dot()
    d.add_updater(_shift)
    scene = Scene(fps=10)
    scene.add(d)
    scene.timeline = Sequential(Wait(1))
    scene.to_wire()


def test_call_updater_runs_it_now_as_a_base_edit(emitting) -> None:
    d = Dot()
    d.add_updater(lambda m: m.move_to((2.0, 1.0, 0.0)), call_updater=True)
    assert tuple(d.get_center()) == (2.0, 1.0, 0.0)
    e = Dot()
    e.add_updater(_shift, call_updater=True)  # the zero step: nothing moves
    assert tuple(e.get_center()) == (0.0, 0.0, 0.0)


def test_resume_updating_runs_the_attached_updaters_once_with_a_zero_step(emitting) -> None:
    d = Dot()
    d.add_updater(lambda m: m.set_x(3.0))
    d.suspend_updating()
    d.resume_updating()
    assert d.get_center()[0] == 3.0


def test_at_is_an_items_start_or_end(emitting) -> None:
    w = Wait(1)
    Dot().add_updater(_shift, at=w.end)
    with pytest.raises(TypeError, match="start or .end"):
        Dot().add_updater(_shift, at=1.0)
    with pytest.raises(TypeError, match="start or .end"):
        Dot().remove_updater(_shift, at="later")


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
