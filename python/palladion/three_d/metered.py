"""`P.measured_exposure(clock)`: the exposure under which the clock is a middle grey, measured when the scene is built and held.

It is a number, not a rule that the picture follows: a run builds the scene, has the daemon measure it as `--measure-exposure`
does (`runner/exposure.py`), and puts what it found into the package, which is then as any other. So in the script it is a value
that nobody knows yet: a tracker with a constant that the build finds."""

from __future__ import annotations

import contextlib
import itertools
import linecache
import math
import sys

from palladion.expr import _internal, call_site
from palladion.mobject.tracker import ValueTracker

ASKED: list[Asked] = []  # by this process, in the order of the script


class Asked:
    """One exposure that is measured."""

    def __init__(self, thing, at: float | None, site):
        self.thing, self.at, self.site = thing, at, site
        self.tracker = ValueTracker(0.0)
        self.tracker.node.found_at_build = True
        self.words = _words() + ("" if thing is None else f" of a {type(thing).__name__}")  # by which a later run knows it again

    @property
    def number(self) -> float:
        return float(self.tracker.base)

    @number.setter
    def number(self, v: float) -> None:
        self.tracker.node.value = (v, 0.0)

    def called(self) -> str:
        """What it is of, and where the script asks."""
        name = "" if self.thing is None else " of the things" if isinstance(self.thing, (list, tuple)) else f" of the {type(self.thing).__name__}"
        where = f" at {self.site[0].rsplit('/', 1)[-1]}:{self.site[1]}" if self.site[1] else ""
        return f"P.measured_exposure(){name}{where}"


def _words() -> str:
    """The call as the script has it: `measured_exposure(clock, at=4)`."""
    f = sys._getframe(1)
    while f is not None and _internal(f.f_code.co_filename):
        f = f.f_back
    if f is not None:
        line, last, begin, end = next(itertools.islice(f.f_code.co_positions(), f.f_lasti // 2, None), (None,) * 4)
        lines = linecache.getlines(f.f_code.co_filename, f.f_globals)[line - 1:last] if line and last else []
        if lines and begin is not None and end is not None:  # columns are counted in bytes
            whole = [x.encode() for x in lines]
            whole[-1] = whole[-1][:end]
            whole[0] = whole[0][begin:]
            return " ".join(b"".join(whole).decode(errors="replace").split()).removeprefix("P.")
    return "measured_exposure"


def names(asked: list[Asked]) -> list[str]:
    """Each by its words, those with the same ones told apart by their order."""
    seen: dict[str, int] = {}
    out = []
    for a in asked:
        seen[a.words] = seen.get(a.words, 0) + 1
        out.append(a.words if seen[a.words] == 1 else f"{a.words} #{seen[a.words]}")
    return out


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
    ASKED.append(asked)
    if (before := kept().numbers.get(names(ASKED)[-1])) is not None:  # most likely what it is again: then the scene is built once
        asked.number = before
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
