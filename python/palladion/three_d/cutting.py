"""What cuts solids open (`mobject/cuts.py`): `HalfSpace`, all that lies on one side of a plane, and the owner by which a
cutter goes along with what it cuts."""

from __future__ import annotations

import weakref

import numpy as np

from palladion.core.nodes import CutterPlace
from palladion.mobject.frame import Hull, direction_turn, is_live
from palladion.mobject.layer import Layer
from palladion.mobject.owner import Owner
from palladion.mobject.values import as_point
from palladion.theme import constants as C

from .coloring import SurfaceHandle

_POINT = np.zeros(3), np.zeros(0, np.uint32), np.zeros(0)  # where its plane begins: it has no size


class HalfSpace(SurfaceHandle):
    """`HalfSpace(direction, at=point)`: all that lies on that side of the plane through the point, for `x.cut_by(...)` to take
    away: `head.cut_by(P.HalfSpace(P.RIGHT))`. Without `at=` it begins in the middle of what it cuts. It is not drawn. Its
    place is the point, so `plane.animate.shift(4 * P.LEFT)` sweeps it and `P.Rotate(plane, ...)` turns it about there."""

    _HULL = Hull(((0., 0., 0.),))

    def __init__(self, direction=C.RIGHT, at=None, *, key: str | None = None):
        d = as_point(direction, "direction")
        if not is_live(*d) and not np.linalg.norm(d.astype(float)):
            from .solids import _refuse

            _refuse(f"HalfSpace({direction!r}) has no direction: its length is 0")
        from .solids import _direction

        node = CutterPlace(key=key, type_name="HalfSpace")
        node.mesh = _POINT
        node.rotation = tuple(_direction(d, "HalfSpace"))
        super().__init__(node)
        if at is None:
            self._begins_in_middle = True
        else:
            node.translation = tuple(as_point(at, "at"))

    def _frame_edit(self, L, about, v) -> None:
        super()._frame_edit(L, about, v)
        if v is not None:  # it was put somewhere
            self.__dict__.pop("_begins_in_middle", None)

    def _leans(self, L, t) -> bool:
        """Stands it where `x -> L x + t` takes its plane, whatever that does to directions: a plane stays one."""
        node = self.node
        if is_live(*node.base("translation"), *node.base("rotation"), node.base("angle")):
            return False
        from palladion.mobject.frame import linear_of

        normal = np.linalg.inv(L).T @ linear_of(node).astype(float)[:, 2]
        node.translation = tuple(map(float, L @ np.array(node.base("translation"), float) + t))
        node.rotation = direction_turn(normal, float(np.linalg.norm(normal)))
        node.angle, node.scale = 0.0, (1.0, 1.0, 1.0)
        return True


class Holder(Owner):
    """What goes along with `of()`, a solid or an object of solids, and is drawn in its coordinates: a cutter of it, which
    stays where it was drawn as it comes and goes, as what joins a layer does."""

    KEEPS_MEMBERS_PLACED = True
    _members_moving, _between = Layer._members_moving, Layer._between

    def __init__(self, of, scale: tuple):
        node = CutterPlace(type_name="Along")
        if scale != (1.0, 1.0, 1.0):
            node.scale = scale
        self.of = weakref.ref(of)
        super().__init__(node)


__all__ = ["HalfSpace"]
