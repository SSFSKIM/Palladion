"""What holds loose things to each other, to what they touch, or to the air: `P.Hinge` and `P.Tether`, given to `P.Loose(..., joints=...)`."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import Node, bakes
from palladion.mobject.frame import linear_of, numbers
from palladion.mobject.handle import Mobject

from .solids import _refuse


class Hinge:
    """Holds one thing to another where they are as the run begins: `P.Hinge(door, frame, at=(0, 0, 1), axis=P.UP)` lets it turn about `axis` through `at` alone,
    and without an axis it turns any way there, as a shoulder does. Without a second thing it hangs from that place itself, `P.Hinge(sign, at=nail)`. A place is
    in the scene's coordinates. One of the two is loose; the other is loose too, or named in touches=.

    `slows` is how much of its turning is lost a second, `bears` how many kilograms hanging from it tear it off; without it nothing does. The two don't
    touch each other while it holds, unless `meets=True`."""

    def __init__(self, thing, to=None, *, at, axis=None, slows: float = .2, bears: float | None = None, meets: bool = False):
        self.things, self.at = (_thing(thing, "Hinge"), None if to is None else _thing(to, "Hinge")), _place(at, "Hinge", "at")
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
    run begins, or than `length`. It may go slack. Without `at` or `to` it is the thing's middle. `bears` is how many kilograms hanging from it tear it."""

    def __init__(self, thing, other=None, *, at=None, to=None, length: float | None = None, bears: float | None = None):
        self.things = _thing(thing, "Tether"), None if other is None else _thing(other, "Tether")
        if other is None and to is None:
            _refuse("P.Tether(thing): to what? Name another thing, or give to= a place of the scene")
        self.at, self.to = (None if p is None else _place(p, "Tether", name) for p, name in ((at, "at"), (to, "to")))
        self.length, self.bears = (None if v is None else _amount(v, "Tether", name) for v, name in ((length, "length"), (bears, "bears")))

    def _joint(self, a: Mobject, b: Mobject | None) -> bakes.Joint:
        at, to = (np.array([float(v) for v in m.get_center()]) if p is None else p for p, m in ((self.at, a), (self.to, b)))
        far = float(np.linalg.norm(at - to))
        return _joint(a, b, at[None], to[None], slack=max(far if self.length is None else self.length, 1e-9), bears=self.bears, eases=.6, meets=True)


def _joint(a: Mobject, b: Mobject | None, at: np.ndarray, to: np.ndarray, *, bears: float | None, **kw) -> bakes.Joint:
    if hasattr(b, "_rod_at"):  # a rope: by the rod that is nearest to there
        node, row, _ = b._rod_at(to.mean(0))
        return bakes.Joint(a.node, node, np.hstack([_own(a.node, at), np.array([b._in_rod(row, p) for p in to])]), b_row=row, bears=0. if bears is None else max(bears * 9.81, 1e-9), **kw)
    return bakes.Joint(a.node, None if b is None else b.node, np.hstack([_own(a.node, at), _own(a.node.parent if b is None else b.node, to)]), bears=0. if bears is None else max(bears * 9.81, 1e-9), **kw)


def _own(node: Node | None, places: np.ndarray) -> np.ndarray:
    """Places of the scene in the space of a node, as it stands when it is made loose."""
    chain = []
    while node is not None:
        chain.append(node)
        node = node.parent
    for n in reversed(chain):
        if not isinstance(n.__dict__.get("_props", {}), dict) or not hasattr(type(n), "translation"):
            continue
        if any(n.clips(p) for p in ("translation", "rotation", "angle", "scale")) or not numbers(n):
            raise NotImplementedError(f"P.Loose(joints=...): {n.type_name} is moved by a play or by a value before it hangs from anything, which is not done yet: say what holds what before the first play")
        places = (places - np.array([float(v) for v in n.base("translation")])) @ np.linalg.inv(linear_of(n).astype(float)).T
    return places


def _thing(m, what: str) -> Mobject:
    if not isinstance(m, Mobject):
        _refuse(f"P.{what}({m!r}): a thing of the scene")
    return m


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
