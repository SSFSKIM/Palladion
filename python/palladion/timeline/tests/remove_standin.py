"""A stand-in for V5's `Remove` (`palladion.animation.remove`, on its own head) where this
checkout has none: Manim's `Scene.remove` between plays as V5 writes it, a leaf of length
0 that takes its subjects as given off at its instant (`removes`), puts nothing on,
suspends nothing and keeps `_subjects_given`. `install` puts it in V5's module's place for
a test; with V5's class present, that class is used. Import this module as
`palladion.timeline.tests.remove_standin` (its methods' module names the SDK's package, as
V5's do)."""

from __future__ import annotations

import sys

from palladion.timeline.animation import Animation


class Remove(Animation):
    introducer, remover = False, True
    suspend_mobject_updating = False

    def __init__(self, *mobjects, key: str | None = None):
        if not mobjects:
            raise TypeError("Remove takes at least one mobject")
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
        super().__init__(mobject, run_time=0, key=key)
        self._subjects_given = tuple(mobjects)

    def introduces(self):
        return ()

    def removes(self):
        return self._subjects_given


def install(monkeypatch) -> type:
    """V5's `Remove` where importable, else this stand-in in its module's place; the table
    built again either way (`listpresence.table`, whose row exists only where it imports).
    Returns the class."""
    from palladion.timeline import listpresence as LP

    assert __name__ == "palladion.timeline.tests.remove_standin", __name__
    try:
        from palladion.animation.remove import Remove as real
    except ImportError:
        monkeypatch.setitem(sys.modules, "palladion.animation.remove", sys.modules[__name__])
        real = Remove
    monkeypatch.setattr(LP, "_TABLE", None)
    return real
