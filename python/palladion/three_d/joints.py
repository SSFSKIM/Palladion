"""What holds loose things to each other, to what they touch, or to the air: `P.Hinge` and `P.Tether`, given to `P.Loose(..., joints=...)`."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import Node, bakes
from palladion.core.properties import LINEAR, linear_part
from palladion.mobject import at_line
from palladion.mobject.frame import is_live
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import owner_of

from .copies import Copies
from .solids import _refuse


class Hinge:
    """Holds one thing to another where they are as the run begins: `P.Hinge(door, frame, at=(0, 0, 1), axis=P.UP)` lets it turn about `axis` through `at` alone,
    and without an axis it turns any way there, as a shoulder does. Without a second thing it hangs from that place itself, `P.Hinge(sign, at=nail)`. A place is
    in the scene's coordinates. One of the two is loose; the other is loose too, or named in touches=.

    `slows` is how much of its turning is lost a second, `bears` how many kilograms hanging from it tear it off; without it nothing does. The two don't
    touch each other while it holds, unless `meets=True`."""

    def __init__(self, thing, to=None, *, at, axis=None, slows: float = .2, bears: float | None = None, meets: bool = False):
        self.things, self.at = _two(thing, to, "Hinge"), _place(at, "Hinge", "at")
        self.axis = None if axis is None else _place(axis, "Hinge", "axis")
        if self.axis is not None and not np.linalg.norm(self.axis) > 0:
            _refuse(f"P.Hinge(axis={axis!r}): it has no direction")
        self.slows, self.bears, self.meets = _amount(slows, "Hinge", "slows"), None if bears is None else _amount(bears, "Hinge", "bears"), bool(meets)

    def _joint(self, a: Mobject, b: Mobject | None) -> bakes.Joint:
        at = self.at[None]
        if self.axis is not None:
            wide = .25 * max(float(a.width), float(a.height), float(a.depth))
            at = self.at + np.array([[-1.], [1.]]) * wide * self.axis / np.linalg.norm(self.axis)
        return _joint(a, b, at, at, slows=self.slows, bears=self.bears, meets=self.meets)


class Tether:
    """A rope that isn't seen: `P.Tether(lamp, beam, at=(0, 0, 2), to=(0, 0, 3))` holds the place `at` of a thing no further from the place `to` of another, or of the scene, than it is as the
    run begins, or than `length`. It may go slack. Without `at` or `to` it is the thing's middle, of a rope half way along it. `bears` is how many kilograms hanging from it tear it."""

    def __init__(self, thing, other=None, *, at=None, to=None, length: float | None = None, bears: float | None = None):
        self.things = _two(thing, other, "Tether")
        if other is None and to is None:
            _refuse("P.Tether(thing): to what? Name another thing, or give to= a place of the scene")
        self.at, self.to = (None if p is None else _place(p, "Tether", name) for p, name in ((at, "at"), (to, "to")))
        self.length, self.bears = (None if v is None else _amount(v, "Tether", name) for v, name in ((length, "length"), (bears, "bears")))

    def _joint(self, a: Mobject, b: Mobject | None) -> bakes.Joint:
        at, to = ((m._half_way() if hasattr(m, "_half_way") else np.array([float(v) for v in m.get_center()])) if p is None else p for p, m in ((self.at, a), (self.to, b)))
        far = float(np.linalg.norm(at - to))
        return _joint(a, b, at[None], to[None], slack=max(far if self.length is None else self.length, 1e-9), bears=self.bears, eases=.6, meets=True)


def _joint(a: Mobject, b: Mobject | None, at: np.ndarray, to: np.ndarray, *, bears: float | None, **kw) -> bakes.Joint:
    if hasattr(b, "_held_at"):  # a rope: by the rod that is nearest to there
        node, kw["b_row"], there = b._held_at(to)
    else:
        node = None if b is None else b.node
        there = _own(a.node.parent if b is None else node, to)
    return bakes.Joint(a.node, node, np.hstack([_own(a.node, at), there]), bears=0. if bears is None else max(bears * 9.81, 1e-9), **kw)


def _stand(node: Node | None) -> list[tuple[np.ndarray, np.ndarray]]:
    """How a node and what it lies in put a place of its own space into the scene, one after the other, as they stand when it is made loose."""
    out = []
    while node is not None:
        if (stands := _stands(node)) is None:
            raise NotImplementedError(f"P.Loose(joints=...): {node.type_name} is moved by a play or by a value before it hangs from anything, which is not done yet: say what holds what before the first play")
        out.append(stands)
        node = node.parent
    return out


def _stands(node: Node) -> tuple[np.ndarray, np.ndarray] | None:
    """How a node is turned, skewed and sized, and its place, in numbers; None where a play or a value says it."""
    names = (*LINEAR, "translation")
    if any(node.clips(p) or is_live(*np.ravel(node.base(p))) for p in names):
        return None
    turn, angle, skew, scale, place = (np.ravel(node.base(p)).astype(float).tolist() for p in names)
    return np.array(linear_part(turn, angle[0], skew, scale)), np.array(place)


def _own(node: Node | None, places: np.ndarray) -> np.ndarray:
    """Places of the scene in the space of a node."""
    for L, t in reversed(_stand(node)):
        places = (places - t) @ np.linalg.inv(L).T
    return places


def _in_scene(node: Node | None, places: np.ndarray) -> np.ndarray:
    """Places of a node's own space in the scene."""
    for L, t in _stand(node):
        places = places @ L.T + t
    return places


def _before_a_play(what: str, *things: Mobject | None) -> None:
    """A joint is there from a run's beginning, so it is told where its things stood then: refuses those that the film has, or something that they lie in."""
    if (state := at_line.script()) is None:
        return
    for m in things:
        above = m
        while above is not None:
            if state.holds(above) is not None:
                _refuse(f"{what}: a play before this line has {m!r} already, and what holds things together holds them from the beginning. Say it before the first play that shows "
                        "them, with held= what is to be let go later, by release")
            above = owner_of(above) if above.node is not None else None


def _two(thing, other, what: str) -> tuple[Mobject, Mobject | None]:
    for m in (thing,) if other is None else (thing, other):
        if not isinstance(m, Mobject):
            _refuse(f"P.{what}({m!r}): a thing of the scene")
        if isinstance(m, Copies):
            _refuse(f"P.{what}({m!r}): of copies none is held by itself yet. Make those that are to be held things of their own")
    if thing is other:
        _refuse(f"P.{what}({thing!r}, {other!r}): it holds a thing to another, not to itself. Leave the second out, and it is held to a place of the scene")
    return thing, other


def _place(p, what: str, name: str) -> np.ndarray:
    try:
        v = np.array([float(x) for x in p])
    except (TypeError, ValueError):
        v = np.zeros(0)
    if v.shape != (3,) or not np.isfinite(v).all():
        _refuse(f"P.{what}({name}={p!r}): x, y, z")
    return v


def _amount(v, what: str, name: str) -> float:
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not (math.isfinite(v) and v >= 0):
        _refuse(f"P.{what}({name}={v!r}): a number not below 0")
    return float(v)


__all__ = ["Hinge", "Tether"]
