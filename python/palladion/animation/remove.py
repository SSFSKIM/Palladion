"""Manim's `Scene.remove` at a time on the timeline (C3 V5): `Remove(*mobjects)`.

Manim's `self.remove(m)` between two plays takes `m` off the scene's lists, so it is drawn
no more and its updaters are called no more; an object neither on the lists nor inside an
entry of them is left as it is. Here it is a leaf of length 0 that takes off at its instant
what the lists hold of its subjects' families there (`removes`, from V3's
`Compiler.on_lists`), puts nothing on, suspends nothing and writes no clip. It stands only
as a direct child of the scene's root `Sequential`, with no `.at` or `.until`: first, last,
sole, or next to another, its instant is one between plays. The camera's frame is passed over: Manim's frame draws nothing. `scene.remove` on the
scene itself edits its state at the start, wherever the call is written.

Named differences: `Remove()` with no subjects raises `TypeError`, where Manim's
`scene.remove()` with none is a no-op; where the scene-list model does not reach it, the
subjects go off as given (`Remove`), which today is every scene holding a class off the
model's table or two edits with no proven order, wherever they sit; a member listed on its
own goes off with its subject (`Remove`).
"""

from __future__ import annotations

import weakref

from palladion.timeline.animation import _handles_only

from ._base import ManimAnimation


NOT_REACHED = "the scene-list model does not reach it"  # `Remove._as_given` where it took the subjects as given


class Remove(ManimAnimation):
    """Takes `mobjects` off the scene's lists at its instant: Manim's `Scene.remove(*mobjects)`
    between two plays.

    It takes off the handles of each subject's family (the subject and its members) whose
    stretch on Manim's lists ends at this item's begin (`Compiler.on_lists`): a subject the
    lists do not hold, itself or inside a listed entry, takes nothing off, as Manim's
    `self.remove` does nothing then. The answer is made at the item's plan, or at the first
    ask in a compile before it (`_removes_in`).

    Named differences: where the scene-list model does not reach this item, what the lists
    hold here is not known, and the subjects go off as given, with their members. Today
    the model takes its stops, for a class off its table and for two edits with no proven
    order, before the timeline, wherever they sit: in a scene with either, `Remove` takes
    its subjects as given. A member of a
    subject that is also listed on its own goes off with the subject, where Manim keeps it
    listed: presence takes a handle off with every node below it (`presence`'s `remove`),
    so no answer of `removes` can keep a member drawn under a subject taken off."""

    def __init__(self, *mobjects, key: str | None = None):
        from palladion.plot.camera import CameraFrame

        if not mobjects:
            raise TypeError("Remove() names nothing, where Manim's scene.remove() is a no-op. Name the mobjects to "
                            "take off: Remove(m).")
        self._written = mobjects  # as the author wrote them, the frame included: the item's text
        mobjects = tuple(m for m in mobjects if not isinstance(m, CameraFrame))  # Manim's frame draws nothing (V7)
        _handles_only(mobjects, "Remove")
        if len(mobjects) <= 1:
            super().__init__(*mobjects, run_time=0.0, remover=True, suspend_mobject_updating=False, key=key)
        else:
            from palladion.mobject import Group

            super().__init__(Group(*mobjects), run_time=0.0, remover=True, suspend_mobject_updating=False,
                             key=key)
        self._subjects_given = tuple(mobjects)  # as written, in order, the frame left out: V3's model reads them
        self._as_given = None  # why the last compile took the subjects as given (`_removes_in`), else None

    def changes(self) -> list:
        return []

    def introduces(self):
        return ()

    def removes(self):
        """What the last compile's plan found the lists hold of the subjects' families here
        (`_removes_in`); before any, the subjects as given."""
        got = self.__dict__.get("_narrowed")
        return self._subjects_given if got is None else got[1]

    def _removes_in(self, compiler) -> tuple:
        """`removes` in `compiler`'s compile, made at the first ask there (`_plan`, or a morph's
        plan before it): where the scene-list model reached this item's begin
        (`Compiler.model_reached`), the handles of the subjects' families whose span on the
        lists ends at an `Edge` of this item, "begin" (none, Manim's no-op); else the subjects
        as given (`_as_given` says why)."""
        got = self.__dict__.get("_narrowed")
        if got is not None and got[0]() is compiler:
            return got[1]
        out = self._subjects_given
        try:
            out = self._on_the_lists(compiler)
        finally:
            self._narrowed = (weakref.ref(compiler), out)
        return out

    def _on_the_lists(self, compiler) -> tuple:
        from palladion.timeline.animation import played

        from .schedule import _is_edge, on_lists

        me = played(self)
        self._as_given = None
        if not compiler.model_reached(me, "begin"):
            self._as_given = NOT_REACHED
            return self._subjects_given
        seen, asked = set(), []
        for s in self._subjects_given:
            for h in s.get_family():
                if id(h) not in seen:
                    seen.add(id(h))
                    asked.append((h, on_lists(compiler, h)))
        return tuple(h for h, got in asked if any(
            _is_edge(sp.off) and played(sp.off.item) is me and sp.off.at == "begin" for sp in got.spans))

    def _text(self) -> str:
        return f"Remove({', '.join(map(repr, self._written))})"

    def _plan(self, compiler) -> None:
        self._refuse_misplaced(compiler)
        self._removes_in(compiler)

    def _refuse_misplaced(self, compiler) -> None:
        """Refused (`ValueError`) anywhere but as a direct child of the scene's root
        `Sequential` with no `.at` or `.until` (first, last, sole, or next to another): an
        instant between plays. A wrapper's stand-in is placed as the wrapper."""
        from .schedule import _placed_under

        place = compiler.places.get(id(self))  # the compiler's index of the tree: no walk of the timeline
        parent = place.parent if place is not None else None
        # a wrapper's stand-in (a `ChangeSpeed`'s) takes the wrapper's place: it stands inside the wrapper
        parent = next((w for w in compiler.__dict__.get("_wrappers", ()) if compiler.stood.get(id(w)) is self),
                      parent)
        _placed_under(compiler.items[0], parent, self, ValueError)


__all__ = ["Remove"]
