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
from typing import Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject, is_view, settling
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold
from palladion.timeline.stepped import Stepped

from .bend import TOLERANCE, Marks, bendable
from .chain import Chain
from .loose import Stage, bone
from .parts import Bent, Carried, Limb, bend, map_of, outline_of, outlines
from .points import Joint, Mark
from .pose import Controls, Pose
from .reads import Pair, all_captured, current_value, now, place_of, taken, write
from .skeleton import SIDES, Moves, Placed, Reach, Skeleton, _cos, _list, _sin, hanging
from .spring import Spring, following
from .stance import answer
from .walk import Limbs, Sole


class Rig(Owner):
    """A figure with joints. `joints`: a place for each name, in the picture. `chains`: each a name and the joints along it, every
    joint hanging from the one before: `{"arm": "chest shoulder elbow hand"}`. `sides`: the chains there are two of; the figure
    faces us, a joint typed at positive x is its left one, and the right one is its mirror picture. `profile="right"`: it is
    seen from the side, looking there.

    `loose`: the chains that hang and come after, `{"tail": P.Spring(1.6, .25)}`, which feel the figure go through the scene.
    `alive`: how much the body does by itself, 0 for nothing: it breathes while it stands, and leans against a raised arm, the head
    a little late; 1 as a calm person does.

    `add(part, on=...)` puts a part on a joint, with which it goes whole, on a chain, along which it bends, or on marks (`mark`), by
    which it bends. What is added later lies on top. `girl["right hand"]` is a joint, to read, to follow and to turn;
    `girl.pose({...})` a pose, a value to name, mix and go to: `girl.animate.set_pose(UP)`, `P.Act(girl, {.5: UP, 1.2: girl.rest})`."""

    def __init__(self, *, joints: Mapping[str, Sequence[float]], chains: Mapping[str, str | Sequence[str]] | None = None,
                 sides: Iterable[str] = (), profile: str | None = None, loose: Mapping[str, Spring] | None = None, alive: float = 0.0,
                 sole: Sole | None = None, key: str | None = None):
        self.skeleton = Skeleton(joints, chains, sides, profile=profile)
        self._controls = Controls(self.skeleton)
        #: A tenth of a pixel of a 4K frame that the figure fills.
        self._tolerance = min(TOLERANCE, max(np.ptp(list(self.skeleton.rest.values()), axis=0).max(), 1e-3) / 21600)
        self._said: dict = {}  # a control's value, for those something has been said of
        self._columns: dict = {}  # a way of bending, and the values that its parts bend by: (a chain or marks, which of them)
        self._marks: dict[str, _Hung] = {}
        self._drawn: dict[str, Mobject] = {}  # its parts that have a name
        self.alive, self._late = float(alive), {}  # what the body does by itself, and the values in it that come after
        self._steps: dict[str, ValueTracker] = {}  # a walk's numbers, those that any walk of it has moved
        self._hands: dict[str, tuple] = {}  # a hand's or a foot's reach: how much, and its goals (where, the share, a point's own value)
        self._bends: dict[str, int | None] = {}
        self._walks: list = []  # its walks as they were written (`acting.Walk`)
        self._sole, self._limbs = sole, None
        self._places: dict[str, Joint | Mark] = {}
        super().__init__(GroupNode(key=key, type_name="Rig"))
        for n in self.skeleton.order:
            self._places[n] = Joint(self, n, self.skeleton.rest[n])
        self._loose = {j: (i, how) for c, how in (loose or {}).items() for name in self._sided(c)
                       for i, j in enumerate(j for j in self.skeleton.find(name) if self.skeleton.parent[j]) if self._springs(c, how)}
        self._swings = {j: tuple(self._own(ValueTracker(0.0)) for _ in range(3)) for j in self._loose}
        self._bind()
        self._members_changed()

    # -- what it is made of --------------------------------------------------------------
    def _bind(self) -> None:
        for j in self._places.values():
            j._rig = j._parents[id(self)] = weakref.ref(self)

    def _placed_members(self) -> list:
        return [*self._submobjects, *self.__dict__.get("_places", {}).values()]

    def _copied(self) -> None:
        super()._copied()
        if SHADOW[0]:  # it stands for the figure where the script is, and what it says is read from the figure's own values
            for j in self._places.values():
                j._parents[id(self)] = weakref.ref(self)
            return
        self._bind()
        for m in self._submobjects:
            for h in m.get_family():
                if (b := h.__dict__.get("_bent")) is not None:
                    h._bent = b.to(self) if b.by() is not None and isinstance(b.by(), Rig) else b
        self._unsettled = True

    def _sided(self, chain: str) -> list[str]:
        """A chain's name, or those of the two there are of it."""
        two = [f"{side} {chain}" for side in SIDES if f"{side} {chain}" in self.skeleton.chains]
        if not two:
            self.skeleton.find(chain)
        return two or [chain]

    @staticmethod
    def _springs(name: str, how) -> bool:
        if not isinstance(how, Spring):
            raise TypeError(f"loose: {name!r} hangs on a P.Spring(frequency, damping_ratio), not {how!r}")
        return True

    def __getitem__(self, name):
        """`girl["right hand"]`, a joint or a mark; `girl["mouth"]`, a part by its name; `girl["right arm"]`, the parts on a chain; a
        number counts parts."""
        if not isinstance(name, str):
            return super().__getitem__(name)
        for among in (self._places, self._drawn):
            if (j := among.get(name)) is not None:
                return j
        if name not in self.skeleton.chains:
            self._unknown(name)
        from palladion.mobject.collection import VGroup

        return VGroup(*(m for m in self._submobjects if m.__dict__.get("_on") == name))

    def _unknown(self, name):
        try:
            self.skeleton.find(name)
        except KeyError as e:
            more = "".join(f"; the {what} are {_list(among)}" for what, among in (("marks", self._marks), ("named parts", self._drawn)) if among)
            raise KeyError(e.args[0] + more) from None
        raise KeyError(f"{name!r} is no joint, mark, chain or named part")

    def mark(self, places: Mapping[str, Sequence[float]] | None = None, *, on, loose: Spring | None = None, **more) -> "Rig":
        """Gives the figure marks, places by which a drawing on it bends: `boy.mark({"front hem": (.2, .5), "back hem": (-.2, .5)},
        on="hips")`, then `boy.add(tunic, on=("collar", "front hem", "back hem"))`. They go with the joint they are on; `on={"hips": .4,
        "left knee": .6}` goes by so much with each. `loose`: they come after it on a spring, as the tips of hair do. A mark is moved
        out of its place there (`boy["front hem"].animate.shift(...)`, in a pose `{"front hem": (.1, 0)}`) or put on a point (`reach`)."""
        places = {**(places or {}), **more}
        by = {on: 1.0} if isinstance(on, str) else {n: float(w) for n, w in dict(on).items()}
        for n in by:
            if n not in self._places:
                self._unknown(n)
        if not math.isclose(sum(by.values()), 1.0, abs_tol=1e-6):
            raise ValueError(f"mark: it goes by a share with each of what it is on, together 1, not {by}")
        if loose is not None:
            self._springs(next(iter(places), "a mark"), loose)
        for n, p in places.items():
            if n in self._places or n in self.skeleton.chains or n in self._drawn:
                raise ValueError(f"the figure has {n!r} already: a pose would not say which it means")
            late = () if loose is None else (self._own(Pair(*p[:2])), self._own(ValueTracker(0.0)), self._own(ValueTracker(0.0)))
            self._marks[n] = _Hung((float(p[0]), float(p[1])), by, loose, late)
            self._places[n] = Mark(self, n, p)
        self._controls.marks = tuple(self._marks)
        self._bind()
        self._unsettled = True
        self._members_changed()
        return self

    def add(self, *mobjects, on=None, name: str | None = None, round: float | Sequence[float] | None = None) -> "Rig":
        """Puts `mobjects` on a joint, a chain or marks of the figure, over what it has. They are where they are drawn while the
        figure stands as it was drawn. `name`: what the figure and its poses call the part. `round`: how far to either side of a
        chain's joints what lies there is round, instead of all along the bones."""
        parts = [m for m in mobjects if not getattr(m, "_VALUE", False)]
        if not parts:
            return super().add(*mobjects)
        if on is None:
            raise ValueError(f"{type(self).__name__}.add: say what the part goes with, `on=` a joint ({_list(self.skeleton.rest)}) or "
                             f"a chain, along which it bends ({_list(self.skeleton.chains)})")
        self._assert_valid_submobjects(parts)
        if name is not None and (len(parts) > 1 or name in self._drawn or name in self._places and name != on or name in self.skeleton.chains):
            raise ValueError(f"name={name!r}: " + ("a name is one part's" if len(parts) > 1 else "the figure has something of that name"))
        if isinstance(on, str) and on in self._places:
            if limbs := [m for m in parts if isinstance(m, Limb)]:
                raise ValueError(f"{limbs[0]!r} bends along a chain, and {on!r} is a point: on= one of {_list(self.skeleton.chains)}")
            held = Carried(self._places[on], self._rest(on), *parts)
            held._on = on
            super().add(held)
        elif isinstance(on, str):
            if on not in self.skeleton.chains:
                self._unknown(on)
            self._add_bent(parts, on, lambda points: self._along(on, round, points))
            for m in parts:
                m._on = on
        else:
            names = tuple(on)
            for n in names:
                if n not in self._places:
                    self._unknown(n)
            self._add_bent(parts, names, lambda _: self._by_marks(names))
        for m in parts:
            self._drawings(m, name or (on if isinstance(on, str) and on in self._places else None))
        if name is not None:
            self._drawn[name] = parts[0]
        return self

    def _drawings(self, part, name: str | None) -> None:
        """A part made of several drawings is in the figure's poses, by its name or by the joint it lies on."""

    def _rest(self, name: str) -> tuple[float, float]:
        return self._marks[name].at if name in self._marks else self.skeleton.rest[name]

    def _joints_along(self, chain: str) -> tuple[str, ...]:
        """The joints a drawing on a chain bends about: its own, and what they hang from where that makes one bone."""
        s = self.skeleton
        own = s.find(chain)
        return own if len(own) > 1 else (s.parent[own[0]], *own)

    def _add_bent(self, parts: Sequence[Mobject], on, way_for) -> None:
        for m in parts:
            for h in m.get_family():
                if isinstance(h, Limb) and not len(h._pts):
                    if not isinstance(on, str):
                        raise ValueError(f"{h!r} bends along a chain, not by marks: on= one of {_list(self.skeleton.chains)}")
                    h._along(Chain([self.skeleton.rest[j] for j in self._joints_along(on)], across=np.max(h.limb_width) / 2))
        super().add(*parts)
        paths = [(h, *outline_of(h), *map_of(h, self)) for m in parts for h in outlines(m)]
        paths = [(h, verbs, pts @ M.T + t, M, t) for h, verbs, pts, M, t in paths]
        how = way_for(np.concatenate([p for _, _, p, *_ in paths]) if paths else np.zeros((0, 2)))
        way, values = self._columns[how]
        moves = way.poses() if isinstance(way, Chain) else None
        columns = [(v.node.read("value", 0), v.node.read("value", 1)) for v in values]
        for h, verbs, pts, M, t in paths:
            shape = bendable(verbs, pts, way, moves=moves, tolerance=self._tolerance)
            bend(h, Bent(self, how, M, t), shape, shape.weights, columns)

    def _along(self, chain: str, round, points: np.ndarray) -> tuple:
        """The way to bend along a chain what reaches as far across it as these points do."""
        names = self._joints_along(chain)
        rest = [self.skeleton.rest[j] for j in names]
        plain = Chain(rest, round=round)
        s, d = plain.place(points) if len(points) else (np.zeros(0), np.zeros(0))
        across = [float(np.abs(d[np.abs(s - at) <= h]).max(initial=0.0)) for at, h in zip(plain.start[1:-1], plain.round)]
        for how, (way, _) in self._columns.items():
            if how[0] == chain and np.array_equal(way.asked, plain.asked) and \
                    all(.9 * a <= b <= 1.4 * a + .02 * r for a, b, r in zip(across, way.across, plain.lengths)):
                return how
        way = Chain(rest, round=round, across=across)
        nodes = [self._places[j].node for j in names]
        return self._new_way(chain, way, way.moves([(n.read("translation", 0), n.read("translation", 1)) for n in nodes]))

    def _by_marks(self, names: tuple[str, ...]) -> tuple:
        how = next((h for h in self._columns if h[0] == names), None)
        if how is not None:
            return how
        way, nodes = Marks({n: self._rest(n) for n in names}), [self._places[n].node for n in names]
        return self._new_way(names, way, [(n.read("translation", 0) - float(x), n.read("translation", 1) - float(y)) for n, (x, y) in zip(nodes, way.rest)])

    def _new_way(self, on, way, moves) -> tuple:
        how = on, sum(h[0] == on for h in self._columns)
        self._columns[how] = way, [self._own(Pair(x, y)) for x, y in moves]
        return how

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """Points of a part that bends, at this line of the script."""
        self._settle()
        way, values = self._columns[how]
        moves = now([v for t in values for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)
        return points + way.weights(points) @ moves

    @property
    def _itself(self) -> "Rig":
        """The figure, of a view of it in an `.animate` chain: what it keeps is kept there."""
        return self.__dict__.get("_real", self)

    def _own(self, value: ValueTracker) -> ValueTracker:
        self.trackers = (*self.trackers, value)
        return value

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
        if self._said:
            out |= dict(zip(self._said, now([current_value(v) for v in self._said.values()], "the pose").tolist()))
        return Pose(out, self._controls)

    def set_pose(self, pose: Pose | Mapping) -> "Rig":
        """Goes to the pose; what it doesn't name stays. `girl.animate.set_pose(UP)` goes there over a time."""
        pose = pose if isinstance(pose, Pose) else self.pose(pose)
        self._mine(pose)
        for c, v in pose.items():
            if c in self._itself._said or v != self._controls.value_at_rest(c):
                self._edit(self, c, lambda _, v=v: v)
        return self

    def _mine(self, pose: Pose) -> None:
        if pose.of is not self._controls:
            raise ValueError(f"the pose is another figure's: make it with this one's `pose({{...}})`, {self!r}")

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
            t.set_value(how(fold(t.node.base("value")[0])) if not taken() else how(float(now([t.get_value()], "a joint's turn")[0])))

    # -- the expressions -----------------------------------------------------------------
    _unsettled = True

    def _settle(self) -> None:
        """The joints follow what has been said of the figure so far."""
        real = self._itself
        if not real._unsettled:
            return
        real._unsettled = False

        stage, s = real._stage(), real.skeleton

        def loose(j, i, how):
            def turned(up, lies):
                nodes = [t.node for t in real._swings[j]]
                turn, writes = bone(nodes, i, s.bone(j), (up.x, up.y), up.turn, how, stage, lies, put=write)
                stepped = Stepped(writes)
                for n in nodes:
                    n._stepped = stepped
                return turn

            return turned

        def keep(kind, name, v):
            if all(isinstance(fold(x), float) for x in v):
                v = tuple(map(fold, v))
            node = real._places[name].node
            if kind == "place":
                write(node, "translation", (*v, 0.0))
                return node.read("translation", 0), node.read("translation", 1)
            write(node, "angle", v[0])
            return (node.read("angle"),)

        with settling():
            placed = s.placed(real._moves(), keep=keep, loose={j: loose(j, *how) for j, how in real._loose.items()})
            for n, m in real._marks.items():
                placed[n] = Placed(*keep("place", n, real._mark_at(n, m, placed, stage)), 0.0)

    def _stage(self) -> Stage:
        """Where the figure's coordinates are in the scene, whose air and whose down what is loose on it feels."""
        a, b, c, d, x, y = (self.node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
        det = a * d - b * c
        size = X.where(abs(det) > 1e-12, det, 1.0)
        return Stage(lambda p, q: (a * p + c * q + x, b * p + d * q + y), lambda p, q: ((d * p - c * q) / size, (a * q - b * p) / size),
                     X.where(det < 0, -1.0, 1.0) * X.arctan2(-c, d))

    def _mark_at(self, name: str, m: "_Hung", placed: Mapping[str, Placed], stage: Stage) -> tuple:
        """Where a mark is: with what it is on, moved in it as the pose says, on what it reaches for, and after all that if it is loose."""
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        ox, oy = (read(self._said[name, k]) if (name, k) in self._said else 0.0 for k in ("x", "y"))
        x = y = 0.0
        for on, share in m.by.items():
            j, (rx, ry) = placed[on], self._rest(on)
            dx, dy, c, s = m.at[0] - rx + ox, m.at[1] - ry + oy, _cos(j.turn, X), _sin(j.turn, X)
            x, y = x + share * (j.x + c * dx - s * dy), y + share * (j.y + s * dx + c * dy)
        if name in self._hands:
            much, goals = self._hands[name]
            to = m.at
            for there, share, _ in goals:
                to = tuple(a + (b - a) * read(share) for a, b in zip(to, there))
            x, y = (a + (b - a) * read(much) for a, b in zip((x, y), to))
        if m.loose is None:
            return x, y
        carried, *late = m.late
        write(carried.node, "value", (x, y))
        x, y = read(carried, 0), read(carried, 1)
        size = float(np.ptp(list(self.skeleton.rest.values()), axis=0).max()) or 1.0
        limit = .05 * size if m.loose.limit is None else m.loose.limit
        there, off = stage.out(x, y), []
        far = X.sqrt(abs(self.node.read_world(0) * self.node.read_world(5) - self.node.read_world(1) * self.node.read_world(4))) * 2.0 * size
        for t, to in zip(late, there):
            write(t.node, "value", (to, 0.0))
            t.node._stepped = Stepped(lambda dt, n=t.node, to=to: [(n, following(to, frequency=m.loose.frequency, damping_ratio=m.loose.damping_ratio, dt=dt, far=far))])
            off.append(read(t) - to)
        dx, dy = stage.inwards(*off)
        d = X.sqrt(dx * dx + dy * dy + 1e-18) / limit
        k = X.tanh(d) / d
        return x + dx * k, y + dy * k

    def _moves(self) -> Moves:
        """All that is said of the figure: its pose, a walk's numbers on it, and what its hands and feet reach for."""
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        out = Moves.said({c: read(v) for c, v in self._said.items()})
        if self._steps or self.alive and self._stands_alive():
            limbs = self.limbs
            out = out + limbs.said(limbs.still() | {n: read(v) for n, v in self._steps.items()}, alive=X.time() if self.alive else None, much=self.alive)
        if self.alive and self._stands_alive() and self.limbs.back and self.limbs.arm_chains:
            out = out + answer(self.skeleton, out.turn, back=self.limbs.back, arms=self.limbs.arm_chains, much=self.alive, late=self._after)
        held = {r.end: r for r in out.reaches}
        for end, (much, goals) in self._hands.items():
            if end in self._marks:
                continue
            to = self.skeleton.rest[end]
            for there, share, _ in goals:  # each over those before it
                to = tuple(a + (b - a) * read(share) for a, b in zip(to, there))
            mine = Reach(end, to, weight=read(much), bend=self._bends.get(self._elbow(end), self._side(end)),
                         turn=0.0 if self._limbs is not None and any(end == leg[2] for leg in self._limbs.legs) else None)
            held[end] = mine if (walks := held.get(end)) is None else _both(walks, mine)
        return Moves(out.turn, out.swing, out.stretch, out.shift, tuple(held.values()), out.at)

    def _stands_alive(self) -> bool:
        """Whether it has what breathes and leans, a body on two legs."""
        try:
            return self.limbs is not None
        except ValueError:
            return False

    def _after(self, name: str, value):
        """A value of the body's own doing, as it comes after on a spring."""
        value = fold(value)
        if not isinstance(value, X.Expr):
            return value
        got = self._late.get(name)
        if got is None:
            got = self._late[name] = self._own(ValueTracker(0.0))
        write(got.node, "value", (value, 0.0))
        return Spring(*{"lean": (2.0, .55), "head": (1.6, .45)}[name]).after(got.node, value)

    @property
    def limbs(self) -> Limbs:
        """Which of its chains are its legs, its arms and its back."""
        if self._limbs is None:
            self._limbs = Limbs(self.skeleton)
        return self._limbs

    def _step(self, name: str) -> ValueTracker:
        got = self._steps.get(name)
        if got is None:
            got = self._steps[name] = self._own(ValueTracker(self.limbs.still()[name]))
            self._unsettled = True
        return got

    # -- its hands and feet --------------------------------------------------------------
    def _side(self, end: str):
        """Where the elbow goes when nobody says: an arm's of a figure that faces us hangs, any other limb's stays on the side it
        was drawn on."""
        try:
            arms = self.limbs.arms
        except ValueError:
            return None
        s = self.skeleton
        return hanging(s.side[end]) if not s.profile and any(end == a[2] for a in arms) else None

    def _elbow(self, end: str) -> str | None:
        """The joint that bends as `end` reaches."""
        up = self.skeleton.parent.get(end)
        return None if up is None or self.skeleton.parent[up] is None else up

    def _hand(self, end: str) -> tuple:
        got = self._hands.get(end)
        if got is None:
            if end not in self._marks:
                Skeleton.solve(self.skeleton, reaches=[Reach(end, self.skeleton.rest[end])], m=np)  # which says why it can't
            got = self._hands[end] = self._own(ValueTracker(0.0)), []
            self._unsettled = True
        return got

    def _reach(self, via: Joint, target) -> None:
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

    def _release(self, via: Joint) -> None:
        much, _ = self._hand(via.name)
        (via._vs.view(much) if is_view(via) else much).set_value(0.0)

    def _shift_mark(self, via: Mark, v) -> None:
        """Moves a mark by a way of the scene, told in what it is on as that is turned."""
        captured = is_view(via)
        dx, dy = (a - b for a, b in zip(self._inwards(v, captured), self._inwards((0.0, 0.0), captured)))
        self._settle()
        c = s = 0.0
        for on, share in self._marks[via.name].by.items():
            node = self._places[on].node
            turn = node.read("angle", captured=True) if captured else float(now([node.base("angle")], f"how {on!r} is turned")[0])
            c, s = c + share * _cos(turn, X), s + share * _sin(turn, X)
        size = c * c + s * s
        for k, by in (("x", (c * dx + s * dy) / size), ("y", (c * dy - s * dx) / size)):
            self._edit(via, (via.name, k), lambda at, by=by: at + by)

    def _inwards(self, p, captured: bool) -> tuple:
        """A point of the scene in the figure's coordinates: a plain one as the figure stands where it is said, or as the
        animation that says it begins; one that follows something, on every frame."""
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

    def _hand_over(self) -> None:
        super()._hand_over()
        self._settle()


class _Hung(NamedTuple):
    """A mark of the figure: where it was drawn, by how much it goes with each joint, and how it comes after that."""

    at: tuple[float, float]
    by: Mapping[str, float]
    loose: Spring | None
    late: tuple = ()


def _both(walks: Reach, own: Reach) -> Reach:
    """A foot that a walk holds on the ground and that somebody has reach for something: the one said last has it by how much it
    reaches."""
    much = 1 - (1 - walks.weight) * (1 - own.weight)
    share = X.where(much > 1e-9, own.weight / X.maximum(much, 1e-9), 1.0)
    mix = lambda a, b: a + (b - a) * share  # noqa: E731
    return Reach(walks.end, tuple(mix(a, b) for a, b in zip(walks.to, own.to)), weight=much,
                 bend=walks.bend if own.bend is None else mix(walks.bend, own.bend), soft=mix(walks.soft, own.soft),
                 turn=walks.turn * (1 - share), cut=walks.cut)


__all__ = ["Rig", "Limb", "Joint", "Mark"]
