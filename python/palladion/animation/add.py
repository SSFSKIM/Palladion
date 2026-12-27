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
            raise TypeError("Add takes at least one mobject")
        _handles_only(mobjects, "Add")
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
            if mobject.trackers:  # a value is put on the scene as an object is, and belongs to none of them
                mobject.trackers = ()
                mobject._set_members(list(dict.fromkeys(mobjects)))
        super().__init__(mobject, run_time=run_time, introducer=True, **kwargs)
        self.suspend_mobject_updating = False

    def removes(self):
        return ()


class Joins(Add):
    """Gives `into`, an object drawn as one, more parts, before its part `before` (None: after them all). They come on with
    this where `into` is `shown`, and else when that does."""

    def __init__(self, into, *mobjects, before=None, shown: bool = True):
        super().__init__(*mobjects)
        self.introducer, self.remover = shown, not shown  # what it does not show, it keeps hidden
        self._grows = into, mobjects, before, ()

    def removes(self):
        return self.mobjects if self.remover else ()


def lists(item) -> bool:
    """Whether `item` puts what it was given on the scene's lists: one that brings it on, or an `Add` of what is
    there (`timeline.regroup`)."""
    return getattr(item, "introducer", False) or isinstance(item, Add) and "_subjects_given" in vars(item)


class _Say(ManimAnimation):
    """Says something of `mobject` at a moment (`Item._said`) and changes nothing else."""

    def __init__(self, mobject, *says):
        super().__init__(mobject, run_time=0.0, suspend_mobject_updating=False)
        self._says = [(what, mobject, value) for what, value in says]


def listed(method: str, *mobjects):
    """What `scene.<method>(*mobjects)` does at a moment of the timeline: an item, or None where it does nothing."""
    from .remove import Remove

    if not mobjects:
        return None
    if method in ("remove", "clear"):
        return Remove(*mobjects)
    if method == "replace":
        from palladion.morph.transform import ReplacementTransform

        return ReplacementTransform(*mobjects, run_time=0)
    if method in ("remove_foreground_mobjects", "remove_foreground_mobject"):
        return _Say(Add(*mobjects).mobject, ("foreground", False))
    said = {"add": [("order", "last")], "bring_to_front": [("beside", None), ("order", "front")],
            "bring_to_back": [("foreground", None), ("beside", None), ("order", "back")],
            "add_foreground_mobjects": [("order", "last"), ("foreground", True)],
            "add_foreground_mobject": [("order", "last"), ("foreground", True)]}[method]
    item = Add(*mobjects)
    item._subjects_given = tuple(mobjects)
    # The foreground lists each by itself.
    item._says = [(what, h, value) for what, value in said for h in (mobjects if what == "foreground" else [item.mobject])]
    return item


__all__ = ["Add"]
