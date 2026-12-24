"""A rig on the SDK: a figure whose joints carry its parts, and whose poses are values.

`P.Rig` is a group with joints. **The controls of a pose are `ValueTracker`s that belong to it**, one for each thing somebody
has said something of, so `.animate`, a line after a play, `copy()` and a read at a line hold for them as for any value. **Its
joints are objects that draw nothing** and stand where the joints are, worked out from the controls once a frame
(`Skeleton.solve`). **Its parts follow the joints**: what lies on one joint is in a group with that joint's place and turn;
what bends along a chain has its outlines made `LinearPath`s, in place, so that a part keeps its node, its paint and its place in
its drawing. Whatever moves the figure as a whole moves its node.

The expressions are made again when a new control or a new reach is spoken of (`Rig._settle`), before anything reads them."""

from __future__ import annotations

import math
import weakref
from typing import Iterable, Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.core import LinearPath, Path
from palladion.core.linear import AT_REST, outline_columns
from palladion.ir import schema_fb as fb
from palladion.mobject.handle import Mobject, is_view, settling
from palladion.mobject.membership import _PROBE, _affine, owner_of
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, point
from palladion.mobject.vmobject import VMobject
from palladion.theme import constants as C

from .bend import TOLERANCE, bendable
from .chain import Chain, outline
from .pose import Controls, Pose
from .skeleton import Moves, Skeleton, _list

_NONE3 = (None, None, None)


def now(values, what: str) -> np.ndarray:
    """Expressions as numbers: at the line of the script that asks, else as the film begins."""
    from palladion.plot.regions import at_base
    from palladion.timeline.script_state import current

    state = current()
    return at_base(values, what) if state is None else at_base(values, what, state._left_at, state._when)


def _write(node, prop: str, value) -> None:
    """A property's new expression, on the node and on what stands for it in the script's own account of the film."""
    from palladion.timeline.script_state import current

    setattr(node, prop, value)
    state = current()
    if state is not None and (shadow := state.memo.get(id(node))) is not None:
        setattr(shadow, prop, value)


class _Pair(ValueTracker):
    """Two numbers that go together: a point's x and y, or one column of a bend."""

    def __init__(self, x=0.0, y=0.0):
        super().__init__(0.0)
        self._set_tracked((fold(x), fold(y)))

    def _of(self, components: tuple):
        return point((*components, 0.0))

    def set_value(self, value):
        self._set_tracked((fold(value[0]), fold(value[1])))
        return self


class Joint(Mobject):
    """A joint of a rig, `girl["right hand"]`: a point that goes where the joint goes and turns with it, and draws nothing. It is
    read, followed and attached to like any object. `.animate.rotate(a)` turns what hangs from it."""

    _BOUNDARY_ANCHORS = True

    def __init__(self, rig: "Rig", name: str, at: Sequence[float]):
        super().__init__(Path([fb.PathVerb.MoveTo], [(0.0, 0.0)], type_name="Joint"))
        self.name = name
        self._rig = weakref.ref(rig)
        self.node.fill_opacity = self.node.stroke_opacity = 0.0
        self.node.translation = (float(at[0]), float(at[1]), 0.0)

    def __repr__(self) -> str:
        return f"<Joint {self.name!r}>"

    @property
    def rig(self) -> "Rig":
        return self._rig()

    # -- where it is ---------------------------------------------------------------------
    def _point_groups(self, anchors: bool) -> list:
        self.rig._settle()
        x, y = now(self.node.base("translation")[:2], f"{self!r}")
        return [(np.array([[x, y, 0.0]]), _NONE3)]

    def _has_own_points(self) -> bool:
        return True

    def get_angle(self):
        """How far what hangs from it has turned from how it was drawn, counterclockwise."""
        self.rig._settle()
        return float(now([self.node.base("angle")], f"{self!r}")[0])

    # -- what is done to it --------------------------------------------------------------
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

    def _refused(self, *_args, **_kwargs):
        raise TypeError(f"{self!r} goes where its limb takes it: turn it (`rotate`), pose the figure (`set_pose`), or let a hand "
                        "or a foot go to a point (`reach`)")

    shift = move_to = next_to = to_edge = to_corner = scale = stretch = align_to = _refused

    # It has no paint, and what paints the figure passes it by.
    def _set_paint(self, name: str, value) -> None:
        pass


class _OnJoint(Owner):
    """What lies on a joint and goes with it, whole."""

    def __init__(self, joint: Joint, rest: Sequence[float], *mobjects: Mobject):
        node = GroupNode(type_name="OnJoint")
        self._joint, self._rest = joint, (float(rest[0]), float(rest[1]), 0.0)
        super().__init__(node)
        for m in mobjects:
            m.shift(-np.array(self._rest))
        self.add(*mobjects)
        node.translation = (*(joint.node.read("translation", i) for i in (0, 1)), 0.0)
        node.angle = joint.node.read("angle")

    def _member_groups(self, member, groups: list) -> list:
        x, y = now(self._joint.node.base("translation")[:2], "a part's place")
        a = float(now([self._joint.node.base("angle")], "a part's turn")[0])
        c, s = math.cos(a), math.sin(a)
        M, t = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]]), np.array([x, y, 0.0])
        out = []
        for pts, off in groups:
            if any(o is not None for o in off):
                return super()._member_groups(member, groups)
            out.append((np.asarray(pts, float) @ M.T + t, _NONE3))
        return out


class Limb(VMobject):
    """A plain limb: `width` across it at even places along its chain, smooth between them, with round ends. It has its shape
    once it is on a chain, `girl.add(P.Limb(width=(.34, .27, .2), color=NAVY), on="left leg")`."""

    def __init__(self, width: float | Sequence[float] = .3, *, color=None, at: Sequence[float] | None = None, ends=(True, True),
                 fill_opacity=1.0, stroke_width=0.0, **kwargs):
        self.limb_width, self.limb_at, self.limb_ends = width, at, ends
        super().__init__(color=color, fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)

    def _along(self, chain: Chain) -> None:
        verbs, points = outline(chain, self.limb_width, at=self.limb_at, ends=self.limb_ends)
        cubic, pen = [], None
        for v, p in _curves(verbs, points):
            if v == fb.PathVerb.MoveTo:
                pen = p[0]
            else:
                a = pen
                b, c, d = p if v == fb.PathVerb.CubicTo else (a + (p[0] - a) / 3, a + (p[0] - a) * 2 / 3, p[0])
                cubic += [a, b, c, d]
                pen = d
        self._set_points(np.c_[np.array(cubic), np.zeros(len(cubic))])


def _curves(verbs, points):
    i, takes = 0, {fb.PathVerb.MoveTo: 1, fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3}
    for v in verbs:
        if v != fb.PathVerb.Close:
            yield v, np.asarray(points[i:i + takes[v]], float)
            i += takes[v]


class Bent:
    """What bends an outline: `way`, and the map from the outline's own coordinates to the figure's, in which the way is."""

    def __init__(self, way, M: np.ndarray, t: np.ndarray):
        self.way, self.M, self.t = way, M, t

    def posed(self, path: VMobject) -> np.ndarray:
        """The path's points in the figure's pose at this line, in the path's own coordinates."""
        rows = path._pts
        moves = now([v for v in path.node.terms[1][1]], repr(path)).reshape(-1, 2)
        out = np.array(rows, dtype=float)
        out[:, :2] += self.way.weights(rows[:, :2] @ self.M.T + self.t) @ moves
        return out


class Rig(Owner):
    """A figure with joints. `joints`: a place for each name, in the picture. `chains`: each a name and the joints along it, every
    joint hanging from the one before: `{"arm": "chest shoulder elbow hand"}`. `sides`: the chains there are two of; the figure
    faces us, a joint typed at positive x is its left one, and the right one is its mirror picture. `profile="right"`: it is
    seen from the side, looking there.

    `add(part, on=...)` puts a part on a joint, with which it goes whole, or on a chain, along which it bends. What is added
    later lies on top. `girl["right hand"]` is a joint, to read, to follow and to turn; `girl.pose({...})` a pose, a value to name,
    mix and go to: `girl.animate.set_pose(UP)`, `P.Act(girl, {.5: UP, 1.2: girl.rest})`."""

    def __init__(self, *, joints: Mapping[str, Sequence[float]], chains: Mapping[str, str | Sequence[str]] | None = None,
                 sides: Iterable[str] = (), profile: str | None = None, key: str | None = None):
        self.skeleton = Skeleton(joints, chains, sides, profile=profile)
        self._controls = Controls(self.skeleton)
        self._values: dict = {}  # a control's value, for those something has been said of
        self._columns: dict = {}  # a chain's way of bending, and the values its parts bend by
        self._joints: dict[str, Joint] = {}
        super().__init__(GroupNode(key=key, type_name="Rig"))
        for n in self.skeleton.order:
            self._joints[n] = Joint(self, n, self.skeleton.rest[n])
        self._bind()
        self._members_changed()

    # -- what it is made of --------------------------------------------------------------
    def _bind(self) -> None:
        for j in self._joints.values():
            j._rig = j._parents[id(self)] = weakref.ref(self)

    def _placed_members(self) -> list:
        return [*self._submobjects, *self.__dict__.get("_joints", {}).values()]

    def _copied(self) -> None:
        super()._copied()
        self._bind()
        self._unsettled = True

    def __getitem__(self, name):
        """`girl["right hand"]`, a joint; `girl["right arm"]`, the parts on a chain; a number counts parts."""
        if not isinstance(name, str):
            return super().__getitem__(name)
        if (j := self._joints.get(name)) is not None:
            return j
        self.skeleton.find(name)
        from palladion.mobject.collection import VGroup

        return VGroup(*(m for m in self._submobjects if m.__dict__.get("_on") == name))

    def add(self, *mobjects, on: str | None = None) -> "Rig":
        """Puts `mobjects` on a joint or a chain of the figure, over what it has. They are where they are drawn while the figure
        stands as it was drawn."""
        parts = [m for m in mobjects if not getattr(m, "_VALUE", False)]
        if not parts:
            return super().add(*mobjects)
        if on is None:
            raise ValueError(f"{type(self).__name__}.add: say what the part goes with, `on=` a joint ({_list(self.skeleton.rest)}) or "
                             f"a chain, along which it bends ({_list(self.skeleton.chains)})")
        self._assert_valid_submobjects(parts)
        if on in self.skeleton.rest:
            if limbs := [m for m in parts if isinstance(m, Limb)]:
                raise ValueError(f"{limbs[0]!r} bends along a chain, and {on!r} is a joint: on= one of {_list(self.skeleton.chains)}")
            held = _OnJoint(self._joints[on], self.skeleton.rest[on], *parts)
            held._on = on
            return super().add(held)
        self.skeleton.find(on)
        way, values = self._along(on)
        for m in parts:
            for h in m.get_family():
                if isinstance(h, Limb) and not len(h._pts):
                    h._along(way)
            m._on = on
        super().add(*parts)
        for m in parts:
            for h in m.get_family():
                if h.node is not None and h._has_own_points() and not h._owns_members():
                    self._bend(h, way, values)
        return self

    def _joints_along(self, chain: str) -> tuple[str, ...]:
        """The joints a drawing on a chain bends about: its own, and what they hang from where that makes one bone."""
        s = self.skeleton
        own = s.find(chain)
        return own if len(own) > 1 else (s.parent[own[0]], *own)

    def _along(self, chain: str) -> tuple:
        got = self._columns.get(chain)
        if got is None:
            names = self._joints_along(chain)
            way = Chain([self.skeleton.rest[j] for j in names])
            nodes = [self._joints[j].node for j in names]
            moves = way.moves([(n.read("translation", 0), n.read("translation", 1)) for n in nodes])
            values = [self._own(_Pair(x, y)) for x, y in moves]
            got = self._columns[chain] = way, values
        return got

    def _own(self, value: ValueTracker) -> ValueTracker:
        self.trackers = (*self.trackers, value)
        return value

    def _bend(self, path: VMobject, way, values: Sequence[ValueTracker]) -> None:
        if type(path.node) is not Path or not isinstance(path, VMobject):
            raise TypeError(f"{path!r} can't bend along a chain: its outline is no plain path. Put it on a joint, which carries it whole")
        path._fold()
        node, (M, t) = path.node, self._map_of(path)
        pts = np.asarray(node.points, float).reshape(-1, 2)
        size = math.sqrt(abs(np.linalg.det(M))) or 1.0
        b = bendable(node.verbs, pts @ M.T + t, way, moves=way.poses(), tolerance=TOLERANCE)
        Mi = np.linalg.inv(M)
        local = (b.points - t) @ Mi.T
        pairs = []
        for v in values:
            x, y = v.node.read("value", 0), v.node.read("value", 1)
            pairs.append((x, y) if np.array_equal(Mi, np.identity(2)) else
                         (Mi[0, 0] * x + Mi[0, 1] * y, Mi[1, 0] * x + Mi[1, 1] * y))
        for name in ("verbs", "points"):
            node.__dict__.pop(name, None)
        node.__class__ = LinearPath
        node.verbs = b.verbs
        node.terms = tuple(LinearPath._term(k, len(b.points), *term) for k, term in
                           enumerate([(outline_columns(local), AT_REST), (b.weights.astype(np.float32), pairs)]))
        node.pieces = node._cuts(b.pieces)
        path._bent = Bent(way, M, t)

    def _map_of(self, part) -> tuple[np.ndarray, np.ndarray]:
        """From a part's own coordinates to the figure's."""
        groups, h = [(_PROBE.copy(), _NONE3)], part
        from palladion.mobject.frame import Frame

        groups = Frame(part.node).map_groups(groups)
        while (o := owner_of(h)) is not None and o is not self:
            groups, h = o._member_groups(h, groups), o
        (a, off), = groups
        A, b = _affine(a, off)
        return np.asarray(A, float)[:2, :2], np.array([float(v) for v in b[:2]])

    # -- its pose ------------------------------------------------------------------------
    def pose(self, says: Mapping | None = None, **more) -> Pose:
        """A pose: `{"right elbow": angle}` turns what hangs from a joint, a chain's name bends the chain by so much in all,
        `{"back": {"stretch": .7}}` makes its bones that long. It names only what it moves."""
        return self._controls.pose(says, **more)

    @property
    def rest(self) -> Pose:
        """The figure as it was drawn."""
        return self._controls.rest

    def get_pose(self) -> Pose:
        """The pose at this line, every control in numbers."""
        at = self._controls.value_at_rest
        out = {c: at(c) for c in self.rest}
        if self._values:
            out |= dict(zip(self._values, now([v.node.base("value")[0] if (s := _shadow(v)) is None else s for v in self._values.values()],
                                              "the pose").tolist()))
        return Pose(out, self._controls)

    def set_pose(self, pose: Pose | Mapping) -> "Rig":
        """Goes to the pose; what it doesn't name stays. `girl.animate.set_pose(UP)` goes there over a time."""
        pose = pose if isinstance(pose, Pose) else self.pose(pose)
        self._mine(pose)
        for c, v in pose.items():
            if c in self._values or v != self._controls.value_at_rest(c):
                self._edit(self, c, lambda _, v=v: v)
        return self

    def _mine(self, pose: Pose) -> None:
        if pose.of is not self._controls:
            raise ValueError(f"the pose is another figure's: make it with this one's `pose({{...}})`, {self!r}")

    def _value(self, control) -> ValueTracker:
        """The value of a control, from the first time something is said of it."""
        got = self._values.get(control)
        if got is None:
            got = self._values[control] = self._own(ValueTracker(self._controls.value_at_rest(control)))
            self._unsettled = True
        return got

    def _edit(self, via: Mobject, control, how) -> None:
        """Sets a control to `how(its value)`; `via` is the handle the author named, or its view in a chain."""
        t = self._value(control)
        if is_view(via):
            t = via._vs.view(t)
            t.set_value(how(t.get_value()))
        else:
            t.set_value(how(fold(t.node.base("value")[0])) if not _taken(t) else how(float(now([t.get_value()], "a joint's turn")[0])))

    # -- the expressions -----------------------------------------------------------------
    _unsettled = True

    def _settle(self) -> None:
        """The joints follow what has been said of the figure so far."""
        real = self.__dict__.get("_real", self)
        if not real._unsettled:
            return
        real._unsettled = False

        def keep(kind, name, v):
            if all(isinstance(fold(x), float) for x in v):
                v = tuple(map(fold, v))
            node = real._joints[name].node
            if kind == "place":
                _write(node, "translation", (*v, 0.0))
                return node.read("translation", 0), node.read("translation", 1)
            _write(node, "angle", v[0])
            return (node.read("angle"),)

        with settling():
            real.skeleton.placed(real._moves(), keep=keep)

    def _moves(self) -> Moves:
        return Moves.said({c: v.node.read("value", 0) for c, v in self._values.items()})

    def _hand_over(self) -> None:
        super()._hand_over()
        self._settle()


def _taken(t: ValueTracker) -> bool:
    from palladion.timeline.script_state import current

    return current() is not None


def _shadow(t):
    from palladion.timeline.script_state import current

    state = current()
    return None if state is None else state.state(t).node.base("value")[0]


__all__ = ["Rig", "Limb", "Joint"]
