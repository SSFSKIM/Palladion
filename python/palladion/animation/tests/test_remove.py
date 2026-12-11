"""`Remove` (C3 V5): Manim's `Scene.remove(*mobjects)` at a time on the timeline, a leaf of
length 0 standing between two children of the scene's root `Sequential` that takes its
subjects off the scene's lists and suspends nothing. Pinned against Manim 0.20.1 through
a real `Scene`: after `self.remove(d)` between two waits, `d` is off `Scene.mobjects`
and its updater is not called; removing an object that is not on changes nothing."""

from __future__ import annotations

from fractions import Fraction

import pytest

from palladion import Add, AddUpdater, Dot, Remove
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline import scenelist as SL

from .test_updater_emit import mover, placed, steps  # noqa: F401  (fixtures)
from .updater_seams import classing, emitting, hooks, suspending  # noqa: F401  (fixtures and theirs)


def _scene(*handles, timeline):
    s = Scene(fps=10)
    s.add(*handles)
    s.timeline = timeline
    return s


def _lists(listed, root) -> list:
    """Manim's scene list after each play of `root`, as V3's model on this base plays it
    (the objects Manim makes itself, a `Wait`'s empty mobject, left out)."""
    return [[m for m in r.mobjects if not isinstance(m, SL.Made)]
            for r in SL.run(SL.SceneList().add(*listed), SL.from_timeline(root))]


def test_remove_takes_its_subjects_off_and_puts_nothing_on():
    a, b = Dot(), Dot()
    r = Remove(a, b)
    assert tuple(r.removes()) == (a, b) and tuple(r.introduces()) == ()
    assert r.run_time == 0 and r.suspend_mobject_updating is False and r.changes() == []
    assert not getattr(type(r), "_no_play", False)
    with pytest.raises(TypeError, match="Remove takes at least one mobject"):
        Remove()


@pytest.mark.parametrize("cls", [Add, Remove])
def test_the_subjects_as_given_are_kept_in_order(cls):
    """V3's model reads the subjects as written (`_subjects_given`), not the `Group` made of
    several."""
    a, b = Dot(), Dot()
    assert cls(a)._subjects_given == (a,)
    got = cls(b, a)._subjects_given
    assert len(got) == 2 and got[0] is b and got[1] is a


def test_the_lists_after_a_remove():
    a, b = Dot(), Dot()
    after = _lists([a, b], Sequential(Wait(0.5), Remove(a), Wait(0.5)))
    assert after[-1] == [b]


def test_removing_an_object_not_on_changes_nothing(emitting):
    a, e = Dot(), Dot()
    root = Sequential(Wait(0.5), Remove(e), Wait(0.5))
    assert _lists([a], root)[-1] == [a]
    _scene(a, timeline=root).to_wire()


REFUSED = (r"^Remove\(<Dot>\) at test_remove\.py:\d+ stands inside Parallel at test_remove\.py:\d+\. Put "
           r"Remove\(<Dot>\) between two children of the scene's root Sequential\.$")


def test_a_remove_off_the_roots_sequential_is_refused_and_the_remedy_builds(emitting):
    d = Dot()
    with pytest.raises(ValueError, match=REFUSED):
        _scene(d, timeline=Sequential(Wait(0.5), Parallel(Remove(d), Wait(0.5)))).to_wire()
    d = Dot()
    _scene(d, timeline=Sequential(Wait(0.5), Remove(d), Wait(0.5))).to_wire()


def test_an_updater_on_a_removed_object_is_cut_at_the_remove(suspending, placed, steps):
    d = Dot()
    d.node.key = "d"
    root = Sequential(Wait(0.5), AddUpdater(d, mover()), Wait(0.5), Remove(d), Wait(0.5))
    _scene(d, timeline=root).to_wire()
    assert placed == [(Fraction(1, 2), 1)]
