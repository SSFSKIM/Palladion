"""The record of the script's calls on handles (`updaters._Event`): what a producer of
Manim's calls before the first play reads from it."""

from __future__ import annotations

import palladion as P
from palladion.animation import updaters as U


def test_calls_are_ordered_across_handles_and_carry_what_manim_calls_at_the_line():
    d, s = P.Dot(), P.Square()
    c = P.Dot()
    s.add(c)

    def f(m, dt):
        pass

    d.add_updater(f, call_updater=True)
    s.suspend_updating()
    s.resume_updating(recursive=True)
    d.remove_updater(f)
    add, remove = U._events(d)
    suspend, resume = U._events(s)
    assert add.n < suspend.n < resume.n < remove.n
    assert add.call and not remove.call
    assert [e.n for e in U._events(c)] == [suspend.n, resume.n]  # a family's events share their call's place
    assert resume.top is s and U._events(c)[1].top is s and resume.recursive


class _Stepper(P.Dot):
    def step(self, m, dt):
        pass


def test_a_method_rebound_to_a_copy_keeps_the_record():
    """A method bound to the handle is rebound to the copy (`_events`), its record kept."""
    d = _Stepper()
    d.add_updater(d.step, call_updater=True)
    (e,) = U._events(d.copy())
    (orig,) = U._events(d)
    assert e.fn.__self__ is not d and (e.n, e.call, e.kind) == (orig.n, True, "add")
