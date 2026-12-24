"""What a rig and a set of drawings share: named points to move and to follow, poses, and values that are theirs from when
something is first said of them.

**A `Posed` is a layer, and everything it does is an expression of its own values.** The author's moves change the values
(`ValueTracker`s it owns); its named points and its drawings follow. The expressions are made again when something new is
spoken of (`_settle`), before anything reads them."""

from __future__ import annotations

import weakref
from typing import Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject, is_view, settling
from palladion.mobject.layer import Layer
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold

from .points import Place
from .pose import Controls, Pose
from .reads import Pair, all_captured, current_value, now, place_of, taken


class Posed(Layer):
    """A layer with named points (`_places`) and controls (`_controls`)."""

    _TYPE = "Posed"
    _SETS_VALUES = True  # what an `.animate` of it says may be of its values alone
    _unsettled = True

    def _begin(self, controls: Controls) -> None:
        """Before the layer is made, which asks for its members."""
        self._controls = controls
        self._said: dict = {}  # a control's value, for those something has been said of
        self._places: dict[str, Place] = {}
        self._hands: dict[str, tuple] = {}  # a point's reach: how much, and its goals (where, the share, a point's own value)

    def _made(self, key) -> GroupNode:
        node = GroupNode(key=key, type_name=self._TYPE)
        node.isolate = True
        return node

    @property
    def _itself(self) -> "Posed":
        """The object, of a view of it in an `.animate` chain: what it keeps is kept there."""
        return self.__dict__.get("_real", self)

    def _own(self, value: ValueTracker) -> ValueTracker:
        self.trackers = (*self.trackers, value)
        return value

    def _bind(self) -> None:
        for j in self._places.values():
            j._rig = j._parents[id(self)] = weakref.ref(self)

    def _placed_members(self) -> list:
        return [*super()._placed_members(), *self.__dict__.get("_places", {}).values()]

    def _copied(self) -> None:
        super()._copied()
        if SHADOW[0]:  # it stands for the object where the script is, and what it says is read from the object's own values
            for j in self._places.values():
                j._parents[id(self)] = weakref.ref(self)
            return
        self._bind()
        self._unsettled = True

    def _settle(self) -> None:
        """Everything of it follows what has been said so far."""
        real = self._itself
        if real._unsettled:
            real._unsettled = False
            with settling():
                real._write_out()

    def _write_out(self) -> None:
        raise NotImplementedError

    def _hand_over(self) -> None:
        super()._hand_over()
        self._settle()

    # -- its pose ------------------------------------------------------------------------
    def pose(self, says: Mapping | str | None = None, **more) -> Pose:
        return self._controls.pose(says, **more)

    @property
    def rest(self) -> Pose:
        """As it was drawn."""
        return self._controls.rest

    def get_pose(self) -> Pose:
        """The pose at this line, every control in numbers."""
        return self._pose_of(self.rest)

    def _pose_of(self, controls) -> Pose:
        """What some of the controls are at this line."""
        at, all_said = self._controls.value_at_rest, self._all_said()
        out, said = {c: at(c) for c in controls}, {c: v for c, v in all_said.items() if c in controls}
        if said:
            out |= dict(zip(said, now([current_value(v) for v in said.values()], "the pose").tolist()))
        return Pose(self._whole_pose(out), self._controls)

    def _whole_pose(self, says: dict) -> dict:
        """The controls' values with those that follow from others."""
        return says

    def _all_said(self) -> dict:
        """The values of the controls that something has been said of."""
        return self._itself._said

    def set_pose(self, pose: Pose | Mapping | str):
        """Goes to the pose; what it doesn't name stays. `girl.animate.set_pose(UP)` goes there over a time."""
        pose = pose if isinstance(pose, Pose) else self.pose(pose)
        self._mine(pose)
        said = self._all_said()
        for c, v in pose.items():
            if self._has(c) and (c in said or v != self._controls.value_at_rest(c)):
                self._edit(self, c, lambda _, v=v: v)
        return self

    def _mine(self, pose: Pose) -> None:
        if pose.of is not self._controls:
            raise ValueError(f"the pose is another figure's: make it with this one's `pose({{...}})`, {self!r}")

    def _has(self, control) -> bool:
        """Whether the control has a value of its own, or what it says follows from the others."""
        return True

    def _value(self, control) -> ValueTracker:
        """The value of a control, from the first time something is said of it."""
        self = self._itself
        got = self._said.get(control)
        if got is None:
            got = self._said[control] = self._own(ValueTracker(self._controls.value_at_rest(control)))
            self._unsettled = True
        return got

    def _edit(self, via: Mobject, control, how) -> None:
        """Sets a control to `how(its value)`; `via` is the handle the author named, or its view in a chain."""
        t = self._value(control)
        if is_view(via):
            t = via._vs.view(t)
            t.set_value(how(t.get_value()))
        else:
            t.set_value(how(fold(t.node.base("value")[0])) if not taken() else how(float(now([t.get_value()], "its value")[0])))

    # -- its named points ----------------------------------------------------------------
    def _rest(self, name: str) -> tuple[float, float]:
        """Where a point was drawn."""
        raise NotImplementedError

    def _hand(self, name: str) -> tuple:
        got = self._hands.get(name)
        if got is None:
            self._may_reach(name)
            got = self._hands[name] = self._own(ValueTracker(0.0)), []
            self._unsettled = True
        return got

    def _may_reach(self, name: str) -> None:
        """Raises where a point can't be put on another."""

    def _reach(self, via: Place, target) -> None:
        much, goals = self._hand(via.name)
        seen = via._vs.view if is_view(via) else lambda t: t
        p = target.get_center() if isinstance(target, Mobject) else as_point(target, "reach")
        share, at = self._own(ValueTracker(0.0)), None
        if any(isinstance(fold(v), X.Expr) and not all_captured(v) for v in p[:2]):  # it stays on what it has come to
            there = self._inwards(p, captured=False)
        else:
            at = self._own(Pair(*self._rest(via.name)))
            seen(at).set_value(self._inwards(p, captured=is_view(via)))
            there = at.node.read("value", 0), at.node.read("value", 1)
        goals.append((there, share, at))
        self._unsettled = True
        seen(share).set_value(1.0)
        seen(much).set_value(1.0)

    def _release(self, via: Place) -> None:
        much, _ = self._hand(via.name)
        (via._vs.view(much) if is_view(via) else much).set_value(0.0)

    def _reached(self, name: str, at: Sequence) -> tuple:
        """A point that stands at `at`, on what it reaches for by how much it does."""
        if name not in self._hands:
            return tuple(at)
        read = lambda t: t.node.read("value", 0)  # noqa: E731
        much, goals = self._hands[name]
        to = self._rest(name)
        for there, share, _ in goals:  # each over those before it
            to = tuple(a + (b - a) * read(share) for a, b in zip(to, there))
        return tuple(a + (b - a) * read(much) for a, b in zip(at, to))

    def _turned(self, name: str, captured: bool) -> tuple:
        """The cosine and the sine by which what a mark is on is turned: 1 and 0 where it is on nothing that turns."""
        return 1.0, 0.0

    def _shift_mark(self, via: Place, v) -> None:
        """Moves a mark by a way of the scene, told in what it is on as that is turned."""
        captured = is_view(via)
        dx, dy = (a - b for a, b in zip(self._inwards(v, captured), self._inwards((0.0, 0.0), captured)))
        self._settle()
        c, s = self._turned(via.name, captured)
        size = c * c + s * s
        for k, by in (("x", (c * dx + s * dy) / size), ("y", (c * dy - s * dx) / size)):
            self._edit(via, (via.name, k), lambda at, by=by: at + by)

    def _inwards(self, p, captured: bool) -> tuple:
        """A point of the scene in its own coordinates: a plain one as it stands where it is said, or as the animation that
        says it begins; one that follows something, on every frame."""
        live = any(isinstance(fold(v), X.Expr) for v in p[:2])
        if not (live or captured):
            from palladion.mobject.membership import scene_affine

            M, t = place_of(self)
            above = scene_affine(self)
            if above is not None:
                A, b = above
                M, t = np.asarray(A, float)[:2, :2] @ M, np.asarray(A, float)[:2, :2] @ t + [float(v) for v in b[:2]]
            return tuple(np.linalg.solve(M, np.asarray(p[:2], float) - t))
        a, b, c, d, x, y = (self.node.read_world(i, captured=captured) for i in (0, 1, 4, 5, 12, 13))
        dx, dy, det = p[0] - x, p[1] - y, a * d - b * c
        return (d * dx - c * dy) / det, (a * dy - b * dx) / det
