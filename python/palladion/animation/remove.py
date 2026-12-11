"""Manim's `Scene.remove` at a time on the timeline (C3 V5): `Remove(*mobjects)`.

Manim's `self.remove(m)` between two plays takes `m` off the scene's lists, so it is drawn
no more and its updaters are called no more; an object that is not on is left as it is.
Here it is a leaf of length 0 that takes its subjects off at its instant (`removes`), puts
nothing on, suspends nothing and writes no clip. It stands only between two children of
the scene's root `Sequential`, where the instant between two plays is. `scene.remove` on
the scene itself edits its state at the start, wherever the call is written.

Named difference: `Remove()` with no subjects raises `TypeError`, where Manim's
`scene.remove()` with none is a no-op.
"""

from __future__ import annotations

from palladion.timeline.animation import _handles_only

from ._base import ManimAnimation


class Remove(ManimAnimation):
    """Takes `mobjects` off the scene's lists at its instant: Manim's `Scene.remove(*mobjects)`
    between two plays. Removing an object that is not on changes nothing."""

    def __init__(self, *mobjects, key: str | None = None):
        if not mobjects:
            raise TypeError("Remove takes at least one mobject")
        _handles_only(mobjects, "Remove")
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
        super().__init__(mobject, run_time=0.0, remover=True, suspend_mobject_updating=False, key=key)
        self._subjects_given = tuple(mobjects)  # as written, in order: V3's model reads them

    def changes(self) -> list:
        return []

    def introduces(self):
        return ()

    def removes(self):
        return self._subjects_given  # what is given, nothing more: Manim's split of a listed group is V3's

    def _text(self) -> str:
        return f"Remove({', '.join(map(repr, self._subjects_given))})"

    def _plan(self, compiler) -> None:
        from .updaters import _Clock, _placed

        _placed(_Clock(compiler), self, ValueError)


__all__ = ["Remove"]
