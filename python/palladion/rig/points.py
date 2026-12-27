"""The named points of a figure: its joints, and the marks a drawing on it bends by. Each is an object that draws nothing and
stands where the point is, to be read, followed and attached to like any other."""

from __future__ import annotations

import weakref
from typing import TYPE_CHECKING, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Path
from palladion.ir import schema_fb as fb
from palladion.mobject.handle import Mobject
from palladion.mobject.values import as_point
from palladion.theme import constants as C
from palladion.timeline.animation import Change

from .reads import NONE3, current_value, now

if TYPE_CHECKING:
    from .posed import Posed


class Place(Mobject):
    """A named point of a figure (`_owner`, whose `_places` it is in)."""

    _BOUNDARY_ANCHORS = PLACES_ITSELF = _SETS_VALUES = True

    def __init__(self, rig: "Posed", name: str, at: Sequence[float]):
        whose = getattr(getattr(rig, "node", None), "key", None)
        super().__init__(Path([fb.PathVerb.MoveTo], [(0.0, 0.0)], type_name="Joint", label=name if whose is None else f"{name} of {whose}"))  # for messages
        self.name = name
        self._rig = weakref.ref(rig)
        self.node.fill_opacity = self.node.stroke_opacity = 0.0
        self.node._follows = name  # nothing but its expressions (`reads.write`), whatever is played
        self.node.translation = (float(at[0]), float(at[1]), 0.0)

    def __repr__(self) -> str:
        return f"<{type(self).__name__} {self.name!r}>"

    @property
    def rig(self) -> "Posed":
        """The figure; of a copy that the script's account of the film keeps (`copying.shadowing`), still the figure itself."""
        return self._rig()

    def _where_now(self) -> tuple[float, float, float]:
        """Its place in the figure's coordinates and its turn, at this line of the script."""
        rig = self.rig
        rig._settle()
        node = rig._places[self.name].node
        return tuple(now((*node.base("translation")[:2], node.base("angle")), f"where {self!r} is").tolist())

    def _point_groups(self, anchors: bool) -> list:
        x, y, _ = self._where_now()
        return [(np.array([[x, y, 0.0]]), NONE3)]

    def _has_own_points(self) -> bool:
        return True

    def _held_with(self) -> list:
        return [self.rig]

    def add_updater(self, update_function, index=None, call_updater=False):
        raise NotImplementedError(self.rig._by_values(self))

    # It has no paint, and what paints the figure passes it by.
    def _set_paint(self, name: str, value) -> None:
        pass

    # -- going to a point ------------------------------------------------------------------
    def reach(self, target) -> "Place":
        """Puts the hand or the foot on `target`, a point or an object, and keeps it there; the elbow or the knee bends by
        itself. `girl["right hand"].animate.reach(handle.live.get_center())` goes there over a time and then stays on the handle
        wherever it goes. A plain point stays where it is in the scene, whatever the figure does. Out of reach, the limb goes
        nearly straight towards it. A mark goes there as it is."""
        self.rig._reach(self, target)
        return self

    def release(self) -> "Place":
        """Lets go: it is where the pose has it."""
        self.rig._release(self)
        return self

    def _recorded(self, builder, changes: list, goes=None) -> list:
        """A chain that reaches: a point it is given in the scene is where it is as the chain begins. A hand that reaches for
        nothing yet has its new goal at once, and goes there by how much it reaches; one that is on something goes over. `goes`:
        how far it has at a progress of the play, unless as the play does."""
        got = self.rig._itself._hands.get(self.name)
        if got is None:
            return changes
        much, goals = got
        shares, places = {id(share.node) for _, share, _ in goals}, {id(at.node) for *_, at in goals if at is not None}
        far = goes or builder.alpha
        for i, c in enumerate(changes):
            if id(c.node) in shares:
                on = much.node.read("value", 0, captured=True)
                changes[i] = Change(c.node, c.prop, lambda p, cur, on=on: (X.where(on > 0.0, cur[0] + (1.0 - cur[0]) * far(p), 1.0), 0.0),
                                    destination=c.destination)
            elif goes is not None and c.node is much.node:
                changes[i] = Change(c.node, c.prop, lambda p, cur, end=c.destination: (cur[0] + (end[0] - cur[0]) * far(p), 0.0),
                                    destination=c.destination)
            elif id(c.node) in places:
                changes[i] = Change(c.node, c.prop, lambda p, cur, end=c.destination: end, destination=c.destination)
        return changes


class Joint(Place):
    """A joint of a rig, `girl["right hand"]`: a point that goes where the joint goes and turns with it, and draws nothing. It is
    read, followed and attached to like any object. `.animate.rotate(a)` turns what hangs from it."""

    def get_angle(self):
        """How far what hangs from it has turned from how it was drawn, counterclockwise."""
        return self._where_now()[2]

    def rotate(self, angle, axis=C.OUT, about_point=None, about_edge=None, **kwargs):
        """Turns what hangs from the joint by `angle`, as a pose says it: a left arm and a right one are both raised by a positive
        one."""
        if about_point is not None or about_edge is not None or tuple(np.asarray(axis, float)) != (0, 0, 1) or kwargs:
            raise TypeError(f"{self!r} turns about itself, in the picture's plane: rotate(angle)")
        self.rig._edit(self, (self.name, "turn"), lambda v: v + angle)
        return self

    def set_angle(self, angle, about_point=None):
        """The joint's turn in a pose, a number or a value it follows."""
        if about_point is not None:
            raise TypeError(f"{self!r} turns about itself: set_angle(angle)")
        self.rig._edit(self, (self.name, "turn"), lambda v: angle)
        return self

    @property
    def bend(self):
        """The side an elbow or a knee goes to while its hand or foot reaches, 1 left of the way from the shoulder to the hand
        and -1 right; None where nobody has said it, and set to None the side it goes to by itself."""
        got = self.rig._itself._bends.get(self.name)
        said, side = (0.0, 0.0) if got is None else now([current_value(t) for t in got], f"the side of {self!r}").tolist()
        return side if said else None

    @bend.setter
    def bend(self, side) -> None:
        if side is not None and side not in (-1, 1):
            raise ValueError(f"bend: 1, -1 or None, not {side!r}")
        self.rig._bend_to(self, side)

    def _refused(self, *_args, **_kwargs):
        raise TypeError(f"{self!r} goes where its limb takes it: turn it (`rotate`), pose the figure, `set_pose({{{self.name!r}: "
                        "{{'shift': (0, .1)}}}})`, or let a hand or a foot go to a point (`reach`)")

    shift = move_to = next_to = to_edge = to_corner = scale = stretch = align_to = _refused


class Mark(Place):
    """A mark of a drawing on a figure, `boy["front hem"]`: a place by which the drawing bends. It goes with what it is on, and
    `shift`, `move_to` and what goes by them take it out of its place there; `reach` keeps it on a point."""

    def shift(self, *vectors) -> "Mark":
        for v in vectors:
            self.rig._shift_mark(self, as_point(v, "shift"))
        return self

    def move_to(self, point_or_mobject, aligned_edge=C.ORIGIN, coor_mask=(1, 1, 1)) -> "Mark":
        p = point_or_mobject.get_center() if isinstance(point_or_mobject, Mobject) else as_point(point_or_mobject, "move_to")
        here = self.get_center()
        return self.shift(tuple((a - b) * k for a, b, k in zip(p, here, coor_mask)))

    def _refused(self, *_args, **_kwargs):
        raise TypeError(f"{self!r} is a point of a drawing, which has no size and no turn: `shift` it, `move_to` a place, or have it "
                        "`reach` one and stay there")

    rotate = scale = stretch = set_angle = _refused


__all__ = ["Joint", "Mark"]
