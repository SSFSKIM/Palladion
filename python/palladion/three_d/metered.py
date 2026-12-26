"""`P.measured_exposure(clock)`: the exposure under which the clock is a middle grey, measured when the scene is built and held.

It is a number, not a rule that the picture follows: a run builds the scene, has the daemon measure it as `--measure-exposure`
does (`runner/exposure.py`), and puts what it found into the package, which is then as any other. So in the script it is a value
that nobody knows yet: a tracker with a constant that the build finds."""

from __future__ import annotations

import contextlib
import math

from palladion.expr import call_site
from palladion.mobject.tracker import ValueTracker

ASKED: list[Asked] = []  # by this process, in the order of the script: by it a run knows again what an earlier one measured


class Asked:
    """One exposure that is measured."""

    def __init__(self, thing, at: float | None, site):
        self.thing, self.at, self.site = thing, at, site
        self.tracker = ValueTracker(0.0)
        self.tracker.node.found_at_build = True

    @property
    def number(self) -> float:
        return float(self.tracker.base)

    @number.setter
    def number(self, v: float) -> None:
        self.tracker.node.value = (v, 0.0)

    def called(self) -> str:
        """What it is of, and where the script asks."""
        name = "" if self.thing is None else f" of the {type(self.thing).__name__}" if not isinstance(self.thing, (list, tuple)) else " of the things"
        where = f" at {self.site[0].rsplit('/', 1)[-1]}:{self.site[1]}" if self.site and self.site[1] else ""
        return f"P.measured_exposure(){name}{where}"


def measured_exposure(thing=None, *, at: float | None = None):
    """The exposure, in stops, that makes `thing` a middle grey, for a lit 3D scene:

        scene.camera.exposure = P.measured_exposure(clock)          # the clock is a middle grey
        scene.camera.exposure = P.measured_exposure(face) - 1.5     # by candlelight: a stop and a half under one
        scene.camera.animate.set(exposure=P.measured_exposure(window, at=6))   # as an eye gets used to the window

    It is measured while the scene is built, and is one number for the whole scene: nothing pumps as things move. A run prints
    it, so that it can be written in its place, and keeps it beside the script in `scene.exposure.json`: with that file an
    unchanged scene has the same exposure on any machine, and one that can't draw can build it. Without `at`, seconds from the scene's start, it is the median of five
    moments spread over the scene, of those at which the thing is seen. Without a thing it is of what is in focus, or else the
    middle of the frame. `thing` is an object or a list of them; what is drawn flat has no light on it, and is refused."""
    from palladion.runner.exposure import _drawn, kept

    if thing is not None and not _drawn(thing):
        raise TypeError(f"P.measured_exposure({thing!r}): an object that is drawn, or a list of them")
    if at is not None:
        if isinstance(at, bool) or not isinstance(at, (int, float)) or not math.isfinite(at) or at < 0:
            raise ValueError(f"P.measured_exposure(at={at!r}): seconds from the scene's start, a number of 0 or more")
        at = float(at)
    asked = Asked(thing, at, call_site())
    before = kept().numbers
    if len(ASKED) < len(before):  # most likely what it is again: then the scene is built once
        asked.number = before[len(ASKED)]
    ASKED.append(asked)
    return asked.tracker.value


@contextlib.contextmanager
def placing(scene):
    """The places of the nodes in the wire of `scene` that is written within, where the script asks for a measured exposure: a
    dict, by the node's id, filled when the wire is written."""
    from palladion.core import scene as core

    of, found = getattr(scene, "core", scene), {}

    def written(scene, _wire, places) -> None:
        if scene is of and ASKED:
            found.clear()
            found.update(places)

    core.WRITTEN_CHECKS.append(written)
    try:
        yield found
    finally:
        core.WRITTEN_CHECKS.remove(written)


def wanted(places: dict) -> list[Asked]:
    """The exposures to measure that the scene whose nodes are in `places` reads."""
    return [a for a in ASKED if id(a.tracker.node) in places]


__all__ = ["measured_exposure"]
