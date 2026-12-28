"""`cup.attach_to(hand)` and `cup.detach()`: from a moment on, one thing goes along with another as if held by it, until it is
let go (`timeline.carried` writes that, and `timeline.script_state` has a line read it)."""

from __future__ import annotations

import weakref

import numpy as np

from palladion.ir.diagnostics import DiagnosticError

from ._base import ManimAnimation

# What draws and goes along from the film's start -> (what was named to, if that is still there; with what; what draws that, the first
# of which it goes by; how that lay; the line).
FIRST: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
# What draws and goes along since some line -> what that line named: what goes along, and with what. Hands take a group as the whole that it is.
NAMED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


class AttachRefused(DiagnosticError, NotImplementedError):
    """One thing can't go along with another (MANIM_FORM_UNSUPPORTED)."""

    def __init__(self, why: str, site):
        super().__init__("MANIM_FORM_UNSUPPORTED", why, *site[:2])


class Attach(ManimAnimation):
    """From where this plays, `mobject` goes along with `to`; with None it goes along with nothing any more."""

    def __init__(self, mobject, to=None):
        super().__init__(mobject, run_time=0.0, suspend_mobject_updating=False)
        self._attach = mobject, to

    def _handles(self) -> list:
        return [h for h in self._attach if h is not None]


def holder(h):
    """The object by whose place, turn and size one goes that goes along with `h`: `h`, or of a group the first that draws; None
    where nothing does."""
    return next(tops(h), None)


def tops(h):
    """What draws `h`: itself, or of a group each that does by itself."""
    stack = [h]
    while stack:
        x = stack.pop()
        if x.node is not None:
            yield x
        else:
            stack += reversed(x._submobjects)


def before_the_film(h, to, site) -> None:
    """`h.attach_to(to)`, or `h.detach()` (None), before the first play: each that draws `h` has it, whoever holds that by then."""
    for x in tops(h):
        FIRST.pop(x, None)
        if to is not None:
            FIRST[x] = weakref.ref(h), to, None, place(holder(to)), site


def place(h) -> tuple[list, list]:
    """How `h`, which draws, lies in the scene before the film, told in two ways, each of which stays the same where the other needn't: where it stands and the points that it and its parts are
    made of, which a text's letters come into only as something asks for them; and the points of all of it in the scene, which a drawing has still that is laid flat for a play that tilts it."""
    from palladion.timeline.settled import _world

    stands = lambda x: [_world(x, 4 * col + row) for row in range(3) for col in range(4)]  # noqa: E731
    made, seen = stands(h), []
    for x in h.get_family():
        made += np.ravel(np.asarray(getattr(x.node, "points", ()), object)).tolist()
        if x.node is not None:
            try:
                p = np.ravel(np.asarray(x._own_points(), object)).tolist()
            except TypeError:  # copies that a function or samples put where they are have no place together
                p = []
            seen += p or stands(x)
    return tuple([float(v) if isinstance(v, (int, float)) else None for v in its] for its in (made, seen))


def _same(was: list, now: list) -> bool:
    return len(now) == len(was) and all(None in (a, b) or abs(a - b) <= 1e-9 for a, b in zip(was, now))


def from_the_start(h) -> tuple | None:
    """`(what `h`, which draws, goes along with from the film's start, what draws that then, the line that says so)`. First asked
    before the first play: what a play or a later line puts in a group is not in it then."""
    if (got := FIRST.get(h)) is None:
        return None
    named, to, its, was, site = got
    its = its or [x for x in to.get_family() if x.node is not None]
    now = place(its[0])
    if not any(map(_same, was, now)):
        raise AttachRefused(f"{h if named() is None else named()!r}.attach_to({to!r}) is written before the first play, and the second was moved, turned or sized "
                            "after that, before it too: the two go along from the film's start. Write that line once both stand "
                            "in their places", site)
    FIRST[h] = named, to, its, was, site
    return to, its, site


def goes_by_itself(node) -> str | None:
    """What moves `node`, or what it is in, whatever the script says of it: "cloth", "many" (each of many copies, a rope's rods too),
    "loose" (a thing of a `P.Loose`); None where nothing does."""
    if vars(node).get("cloth") is not None:
        return "cloth"
    while node is not None:
        if (loose := vars(node).get("loose")) is not None:
            return "loose" if loose.copied is None else "many"
        node = node.parent
    return None


def attached(h, to) -> Attach:
    """The item of `h.attach_to(to)`, or of `h.detach()` (None), at its line."""
    from palladion.expr import call_site
    from palladion.mobject.handle import Mobject

    site = call_site()
    if to is not None and not isinstance(to, Mobject):
        raise TypeError(f"{h!r}.attach_to(...) takes the object that it goes along with, and was given {to!r}" + (
            ". What the camera's moves leave in place is held by `x.fix_in_frame()`" if "Camera" in type(to).__name__ else ""))
    if to is not None:
        if holder(to) is None:
            raise AttachRefused(f"{h!r}.attach_to(...) was given {to!r}, which draws nothing, so it has no place to go by", site)
        mine, its = ({id(x) for x in m.get_family()} for m in (h, to))
        if id(holder(to)) in mine or id(h) in its:
            raise AttachRefused(f"{h!r}.attach_to({to!r}): one of the two is a part of the other, and goes with it as it is", site)
        NAMED.update({x: (weakref.ref(h), weakref.ref(to)) for x in tops(h)})
    return Attach(h, to)


__all__ = ["Attach"]
