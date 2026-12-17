"""Manim's `Add` (C3 V5): puts its subjects on screen and changes nothing.

Ported from `manim/animation/animation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `Add` is an introducer whose begin,
interpolate and finish do nothing, of length 0 unless a run time is given; here it is
a leaf of that length that introduces its subjects at its start (AD5's presence) and
writes no clip. Several subjects are one collection, as Manim's `Group(*mobjects)`.
"""

from __future__ import annotations

from palladion.timeline.animation import _handles_only

from ._base import ManimAnimation


class Add(ManimAnimation):
    """Puts `mobjects` on screen at once (or at the start of `run_time`, which it then holds).

    Manim's `Add` takes the base keywords and its `begin`, `finish` and
    `clean_up_from_scene` do nothing: it suspends no updater (what follows an expression
    keeps following it while an `Add` with a run time plays) and removes nothing, whatever
    `suspend_mobject_updating` and `remover` say, and here they change nothing either."""

    def __init__(self, *mobjects, run_time=0.0, **kwargs):
        if not mobjects:
            raise TypeError("Add() names nothing, where Manim's Add() puts an empty Group on the scene, which draws "
                            "nothing. Name the mobjects to put on: Add(m).")
        _handles_only(mobjects, "Add")
        self._subjects_given = tuple(mobjects)  # as written, in order: V3's model reads them
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
        super().__init__(mobject, run_time=run_time, introducer=True, **kwargs)
        self.suspend_mobject_updating = False

    def removes(self):
        return ()


__all__ = ["Add"]
