"""`Do(fn, *args, **kwargs)`: a statement of the scene's body between two plays, run by the
stepped bake at its instant (the amendment's section (d)).

Ported in spirit from the statements a Manim scene's `construct` runs between two `play`
calls; Manim has no item for it, and the name is Palladion's own. A `Do` is a leaf of length 0
that writes no clip, puts nothing on or off the screen and suspends nothing, standing only
between two children of the scene's root `Sequential` (the updater items' rule). It is scoped
to Python state a bake reads: a scene that holds one and an updater is a bake scene
(`bake`), whose loop calls `fn(*args, **kwargs)` at the item's solved instant, between the
calls Manim makes before the body and those after, with reads of a handle served as a step's.

Refused: a `Do` in a scene with no updater (it changes nothing any updater reads); inside
`fn`, an edit of a handle's base (`BASE_EDIT_AFTER_TIMELINE`), making or removing a
mobject (`BAKE_MAKES_MOBJECT`), or editing the scheduled timeline (`BAKE_EDITS_TIMELINE`).
Even a prebuilt animation must be placed before the bake runs."""

from __future__ import annotations

from ._base import ManimAnimation


class Do(ManimAnimation):
    """Calls `fn(*args, **kwargs)` at this point of the timeline, between two plays, in the
    stepped bake's loop: the native form (a `ValueTracker` set on the timeline) where a value
    is all it changes, this where it changes Python state an updater reads (an in-place array,
    a helper's method)."""

    _no_play = True  # V3's scene-list model plays no Do: it changes no list

    def __new__(cls, fn, *args, **kwargs):
        from palladion.mobject import at_line

        made = at_line.item_of(fn, args, kwargs)
        return super().__new__(cls) if made is None else made

    def __init__(self, fn, *args, **kwargs):
        if not callable(fn):
            raise TypeError(f"Do takes a function to call, not {type(fn).__name__}")
        super().__init__(run_time=0.0, suspend_mobject_updating=False)
        self.fn, self.args, self.kwargs = fn, args, kwargs

    def changes(self) -> list:
        return []

    def removes(self):
        return ()

    def _text(self) -> str:
        """The item as the author writes it."""
        name = getattr(self.fn, "__name__", None) or repr(self.fn)
        return f"Do({name})"


__all__ = ["Do"]
