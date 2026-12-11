"""Manim's `Scene.remove` at a time on the timeline (C3 V5): `Remove(*mobjects)`.

Manim's `self.remove(m)` between two plays takes `m` off the scene's lists, so it is drawn
no more and its updaters are called no more; an object neither on the lists nor inside an
entry of them is left as it is. Here it is a leaf of length 0 that takes its subjects off
at its instant (`removes`), puts nothing on, suspends nothing and writes no clip. It stands
only between two children of the scene's root `Sequential`, where the instant between two
plays is. The camera's frame is passed over, as `Scene.remove` passes it. `scene.remove` on
the scene itself edits its state at the start, wherever the call is written.

Named differences: `Remove()` with no subjects raises `TypeError`, where Manim's
`scene.remove()` with none is a no-op; a subject not on the lists, itself or inside a
listed entry, is taken off with its members (`Remove`).
"""

from __future__ import annotations

from palladion.timeline.animation import _handles_only

from ._base import ManimAnimation


class Remove(ManimAnimation):
    """Takes `mobjects` off the scene's lists at its instant: Manim's `Scene.remove(*mobjects)`
    between two plays.

    Named difference: a subject that is not on the scene's lists, itself or inside a listed
    entry, is taken off with its members where Manim's `self.remove` does nothing (a
    `VGroup(f)` made of an `f` added alone); until presence reads the lists."""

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

    def changes(self) -> list:
        return []

    def introduces(self):
        return ()

    def removes(self):
        return self._subjects_given  # what is given, nothing more: Manim's split of a listed group is V3's

    def _text(self) -> str:
        return f"Remove({', '.join(map(repr, self._written))})"

    def _plan(self, compiler) -> None:
        from .updaters import _Clock, _placed

        _placed(_Clock(compiler), self, ValueError)


__all__ = ["Remove"]
