"""The updater emitter's tests on V3's compile (C3 AD7, AD13; V5): the marker of a test
that waits on a seam of `palladion.animation.updaters` (`pending`), and the fixtures the
tests name. The seams call V3's landed reads (`Compiler.suspenders`, `suspension_spans`,
`suspended`, `live`, `on_lists`, and `brief`, the ids of intervals of a fixed length that
round to no frames, which `suspension_spans` leaves out), and the emitter fills the
compile's two hooks on import.

- `hooks`, `classing`, `suspending`: name what a test reads; they install nothing.
- `emitting`: `schedule.on_lists` answered for a plain timeline (`on_lists_as_v3`) only
  where `Compiler.on_lists` does not exist.
- `entering`: a test's own `on_lists` answers by handle (`entering[h] = OnLists(...)`),
  given before V3's read."""

from __future__ import annotations

import pytest

from palladion.animation import schedule, updaters
from palladion.animation.updaters import WAITING


def pending(seam: str, why: str = ""):
    """Marks a test that waits for `updaters.<seam>`'s read of V3's compile."""
    return pytest.mark.xfail(strict=True, raises=WAITING[seam],
                             reason=f"waits for updaters' seam {seam!r} (V3){f': {why}' if why else ''}")


@pytest.fixture
def hooks():
    """The compile's two updater hooks, which the emitter fills on import (`_install`)."""


def _covers(handles, h) -> bool:
    return any(h is x or any(h is m for m in x.get_family()) for x in handles)


def _plays(item, child):
    """`(play item, the edge it comes on at, the edge it goes off at)` in order under
    `item`, inside the root child `child`: a Sequential's and a Parallel's leaves, a group
    as one play, a Succession's members (its first on at its begin, a later one at the
    member's set-up, each off at the Succession's end)."""
    from palladion.timeline.animation import Parallel, Sequential, played
    from palladion.timeline.composition import Succession

    E = schedule.Edge
    x = played(item)
    if isinstance(x, (Sequential, Parallel)):
        for k in x.items:
            yield from _plays(k, child)
    elif isinstance(x, Succession):
        for i, k in enumerate(played(k) for k in x.animations):
            if not isinstance(k, updaters._UpdaterItem):
                yield k, E(child, x, "begin") if i == 0 else E(child, k, "setup"), E(child, x, "end")
    elif not isinstance(x, updaters._UpdaterItem):
        yield x, E(child, x, "begin"), E(child, x, "end")


def on_lists_as_v3(compiler, handle):
    """V3's `Compiler.on_lists` for a plain timeline, in its facts, every item and child a
    played stand-in: listed before the timeline, on at `Edge(played(first root child),
    played(root_item), "begin")`; else on at the first play
    of an animation on it (Manim adds every animation's object) or at a replacement's end
    (its target); off at the end of a play that removes it (a group's or a Succession's
    end for a member's removal, a replacement's end for its source)."""
    from palladion.timeline.animation import Sequential, played

    got = compiler.__dict__.get("_on_lists_answers", {}).get(id(handle))
    if got is not None:
        return got
    S, O = schedule.Span, schedule.OnLists
    root = played(compiler.root_item)
    kids = [played(k) for k in root.items] if isinstance(root, Sequential) else [root]
    spans = []
    on = schedule.Edge(kids[0], root, "begin") if kids and _covers(compiler.s._handles, handle) else None
    for child in kids:
        for x, begin, end in _plays(child, child):
            if on is None and _covers(x.mobjects, handle):
                on = begin
            gone = [m for m in x.removes() if m is not None] + [p[1] for p in getattr(x, "replaces", lambda: ())()]
            if on is not None and _covers(gone, handle):
                spans.append(S(on, end))
                on = None
            if on is None and _covers([p[0] for p in getattr(x, "introduces_at_end", lambda: ())()], handle):
                on = end
    if on is not None:
        spans.append(S(on, None))
    return O(tuple(spans), None)


@pytest.fixture
def emitting(monkeypatch, hooks):
    from palladion.timeline import compile as K

    if not hasattr(K.Compiler, "on_lists"):
        monkeypatch.setattr(schedule, "on_lists", on_lists_as_v3)


@pytest.fixture
def entering(monkeypatch, emitting):
    """A test's own answers of `on_lists`, by handle: `entering[h] = OnLists(...)`, given
    before the double's, or V3's read's where it exists."""
    from palladion.timeline import compile as K

    answers: dict = {}
    real = K.Compiler.__init__

    def init(self, *a, **kw):
        real(self, *a, **kw)
        self.__dict__["_on_lists_answers"] = {id(h): v for h, v in answers.items()}

    monkeypatch.setattr(K.Compiler, "__init__", init)
    read = getattr(K.Compiler, "on_lists", None)
    if read is not None:
        def on_lists(self, handle):
            got = self.__dict__.get("_on_lists_answers", {}).get(id(handle))
            return got if got is not None else read(self, handle)

        monkeypatch.setattr(K.Compiler, "on_lists", on_lists)
    return answers


@pytest.fixture
def classing(emitting):
    """V3's `Compiler.suspenders`, read by `schedule.suspenders`."""


@pytest.fixture
def suspending(classing):
    """V3's `Compiler.live` and `Compiler.suspension_spans`, read by `updaters`."""
