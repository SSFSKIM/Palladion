"""`Remove`: takes its subjects off the screen at once, whichever of them are on it.

Manim's `Scene.remove` between two plays (`scene/scene.py` of Manim CE 0.20.1) as an item of the
timeline: what `scene.remove(x)` and `scene.clear()` play after a play. It writes no clip and
suspends nothing; taking off what is not on screen is no mistake here, as it is none there."""

from __future__ import annotations

from palladion.timeline.animation import _handles_only

from ._base import ManimAnimation


class Remove(ManimAnimation):
    def __init__(self, *mobjects, key: str | None = None, out_of=None):
        """`out_of`: an object drawn as one and what is in it no more: these, and what they took the place of."""
        if not mobjects:
            raise TypeError("Remove takes at least one mobject")
        _handles_only(mobjects, "Remove")
        from palladion.mobject import Group

        super().__init__(mobjects[0] if len(mobjects) == 1 else Group(*mobjects), run_time=0.0, remover=True,
                         suspend_mobject_updating=False, key=key)
        self._subjects_given = tuple(mobjects)
        if out_of is not None:
            self._grows = out_of[0], (), None, out_of[1:]

    def removes(self):
        return self._subjects_given


__all__ = ["Remove"]
