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
from dataclasses import replace
from typing import Callable, Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.copying import SHADOW
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from .bend import TOLERANCE, Marks, bendables
from .chain import Chain
from .drawn import Drawings
from .head import Face
from .loose import Stage, bone
from .paces import Legs
from .parts import Bent, Carried, Limb, bend, bent_by, dots, map_of, outline_of, outlines, part_called
from .places import is_place
from .points import Joint, Mark
from .pose import Controls, Pose
from .posed import Posed
from .reads import Pair, by_itself, now, write
from .sheet import Sheet, in_reach
from .skeleton import SIDES, Moves, Placed, Reach, Skeleton, _cos, _list, _sin, hanging
from .spring import Spring, following
from .stance import answer
from .walk import Limbs, Sole


class Rig(Posed):
    """A figure with joints. `joints`: a place for each name, in the picture. `chains`: each a name and the joints along it, every
    joint hanging from the one before: `{"arm": "chest shoulder elbow hand"}`. `sides`: the chains there are two of; the figure
    faces us, a joint typed at positive x is its left one, and the right one is its mirror picture. `profile="right"`: it is
    seen from the side, looking there.

    `loose`: the chains that hang and come after, `{"tail": P.Spring(1.6, .25)}`, which feel the figure go through the scene.
    `sole`: a foot's shape as the ground meets it, how high the ankle is over it and how far it goes from there back to the heel and
    forward to the ball; as legs have it unless given. `alive`: how much the body does by itself, 0 for nothing: it breathes while it stands, and leans against a raised arm, the head
    a little late; 1 as a calm person does.

    `add(part, on=...)` puts a part on a joint, with which it goes whole, on a chain, along which it bends, or on marks (`mark`), by
    which it bends. What is added later lies on top. `girl["right hand"]` is a joint, to read, to follow and to turn;
    `girl.pose({...})` a pose, a value to name, mix and go to: `girl.animate.set_pose(UP)`, `P.Act(girl, {.5: UP, 1.2: girl.rest})`.

    `art`: a picture of parts (`P.SVGMobject`, `P.trace`), whose parts stay where they are in it, one over another. `joints` may then be
    a layer of the drawing that holds a dot for each, by name, and isn't drawn. `parts`: what goes with a joint or a chain,
    `{"back": ["body", "chest-fur"], "head": "head"}`; without it, the parts that are called as the joints and chains are."""

    def __init__(self, art: Mobject | None = None, *, joints: Mapping[str, Sequence[float]] | Mobject,
                 chains: Mapping[str, str | Sequence[str]] | None = None, sides: Iterable[str] = (), profile: str | None = None,
                 parts: Mapping[str, str | Mobject | Sequence] | None = None, loose: Mapping[str, Spring] | None = None, alive: float = 0.0,
                 sole: Sole | Sequence[float] | None = None, key: str | None = None, **layer):
        if isinstance(joints, Mobject):
            joints = dots(joints, art)
        self.skeleton = Skeleton(joints, chains, sides, profile=profile)
        self._begin(Controls(self.skeleton))
        #: A tenth of a pixel of a 4K frame that the figure fills.
        self._tolerance = min(TOLERANCE, max(np.ptp(list(self.skeleton.rest.values()), axis=0).max(), 1e-3) / 21600)
        self._columns: dict = {}  # a way of bending, and the values that its parts bend by: (a chain or marks, which of them)
        self._marks: dict[str, _Hung] = {}
        self._drawn: dict[str, Mobject] = {}  # its parts that have a name
        self.alive, self._late = float(alive), {}  # what the body does by itself, and the values in it that come after
        self._breath: tuple | None = None  # the time and how much, by which it breathes
        self._steps: dict[str, ValueTracker] = {}  # a walk's numbers, those that any walk of it has moved
        self._along_chain: dict[str, list] = {}  # the parts on each chain
        self._bending: list = []  # the paths it bends
        self._sets: dict[str, Drawings] = {}  # its parts that are several drawings, by what its poses call them
        self._bends: dict[str, tuple] = {}  # the side an elbow or a knee goes to, where somebody has said it: whether, and which
        self._walks: list = []  # its walks as they were written (`acting.Walk`)
        self._sole, self._limbs = sole if sole is None or isinstance(sole, Sole) else Sole(*sole), None
        super().__init__(key=key, **layer)
        if art is not None:
            super().add(art)
        for n in self.skeleton.order:
            self._places[n] = Joint(self, n, self.skeleton.rest[n])
        self._loose = {j: (i, how) for c, how in (loose or {}).items() for name in self._sided(c)
                       for i, j in enumerate(j for j in self.skeleton.find(name) if self.skeleton.parent[j]) if self._springs(c, how)}
        self._swings = {j: tuple(self._own(ValueTracker(0.0)) for _ in range(3)) for j in self._loose}
        self._bind()
        self._members_changed()
        if art is not None:
            self._take(art, parts)

    # -- what it is made of --------------------------------------------------------------
    _TYPE = "Rig"
    _KEPT = (*Posed._KEPT, "_marks", "_steps", "_bends", "_late", "_breath")

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0]:
            for h in self._bending:
                bent_by(h, h._bent.to(self))

    def _sided(self, chain: str) -> list[str]:
        """A chain's name, or those of the two there are of it."""
        two = [f"{side} {chain}" for side in SIDES if f"{side} {chain}" in self.skeleton.chains]
        if not two:
            self.skeleton.find(chain)
        return two or [chain]

    def _take(self, art: Mobject, parts: Mapping | None) -> None:
        """Puts the parts of a picture on the joints and chains they go with."""
        if parts is None:
            parts = {n: found for n in (*self.skeleton.chains, *self.skeleton.rest) if (found := part_called(art, n)) is not None}
        for on, which in parts.items():
            which = [which] if isinstance(which, (str, Mobject)) else list(which)
            self.add(*(art[w] if isinstance(w, str) else w for w in which), on=on)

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
            from palladion.mobject.names import element, named, walk

            if any(element(m) is not None for m, _ in walk(self)):
                return named(self, name)
            self._unknown(name)
        from palladion.mobject.collection import VGroup

        return VGroup(*self._along_chain.get(name, ()))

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
        """Puts `mobjects` on a joint, a chain or marks of the figure, over what it has; a part of a picture it was made of stays in
        its place there. What goes on a joint stays where it is seen and goes with the joint from then on. What bends is taken
        as it is drawn for the figure as that was drawn. `name`: what the figure and its poses call the part. `round`: how far to either
        side of a chain's joints what lies there is round, instead of all along the bones."""
        parts = [m for m in mobjects if not getattr(m, "_VALUE", False)]
        if not parts:
            return super().add(*mobjects)
        if on is None:
            raise ValueError(f"{type(self).__name__}.add: say what the part goes with, `on=` a joint ({_list(self.skeleton.rest)}) or "
                             f"a chain, along which it bends ({_list(self.skeleton.chains)})")
        self._assert_valid_submobjects(parts)
        if name is not None and (len(parts) > 1 or name in self._drawn or name in self.skeleton.chains or
                                 name in self._places and name != on and not isinstance(parts[0], Drawings)):  # an arm's drawings go by the hand's name
            raise ValueError(f"name={name!r}: " + ("a name is one part's" if len(parts) > 1 else "the figure has something of that name"))
        if isinstance(on, str) and on in self._places:
            if limbs := [m for m in parts if isinstance(m, Limb)]:
                raise ValueError(f"{limbs[0]!r} bends along a chain, and {on!r} is a point: on= one of {_list(self.skeleton.chains)}")
            self._carry(parts, on)
        elif isinstance(on, str):
            if on not in self.skeleton.chains:
                self._unknown(on)
            self._add_bent(parts, on, lambda points: self._along(on, round, points))
            self._along_chain.setdefault(on, []).extend(parts)
        else:
            names = tuple(on)
            for n in names:
                if n not in self._places:
                    self._unknown(n)
            self._add_bent(parts, names, lambda _: self._by_marks(names))
        for m in parts:
            if isinstance(m, Drawings):
                self._poses_drawings(m, name or (on if isinstance(on, str) and on in self._places else None))
            elif isinstance(m, Face):
                self._poses_face(m, name or "face", on)
        if name is not None:
            self._drawn[name] = parts[0]
        return self

    def _within(self, part: Mobject) -> Mobject | None:
        """What holds a part that the figure has already, in a picture it was made of."""
        return next((h for h in self.get_family() if any(m is part for m in h._submobjects)), None)

    def _carry(self, parts: Sequence[Mobject], on: str) -> None:
        """Puts parts on a joint: those the figure doesn't have together over the rest, each of the others where it lies."""
        new = [m for m in parts if self._within(m) is None]
        for m in parts:
            if (holder := self._within(m)) is None:
                continue
            held = Carried(self._places[on], *map_of(m, self, own=False))
            holder._set_members([held if h is m else h for h in holder._submobjects])
            held.add(m)
        if new:
            held = Carried(self._places[on])
            super().add(held)
            held.add(*new)

    def _poses_drawings(self, part: Drawings, name: str | None) -> None:
        """A part made of several drawings is in the figure's poses, by its name or by the joint it lies on."""
        c, row = self._controls, part._row
        if name is None:
            return
        if name in self._sets:
            raise ValueError(f"{name!r} has drawings already: give these a name of their own, `add(..., name=...)`")
        if row is not None and row[0] in ("turn", "stretch") and name in self.skeleton.rest:
            raise ValueError(f"a pose of {name!r} says the joint's own {row[0]}: give the drawings that stand along {row[0]!r} a name of their own, "
                             f"`add(..., on={name!r}, name=\"face\")`")
        self._sets[name] = part
        c.drawings[name] = part.names
        if row is not None:
            c.rows[name] = row

    def _poses_face(self, face: Face, name: str, on) -> None:
        """A face is in the figure's poses: `{"face": {"happy": 1, "turn": .2}}`, and its features by their own names, `{"mouth": "oh"}`."""
        c, own = self._controls, face._controls
        if taken := {name, *own.drawings, *own.pairs} & {*c.drawings, *c.pairs, *c.whole, *self._places, *self.skeleton.chains}:
            what = name if name in taken else sorted(taken)[0]
            raise ValueError(f"the figure has {what!r} already: a pose would not say which it means" +
                             ("; give this one another name, `add(..., name=...)`" if name in taken and len(taken) == 1 else ""))
        whole, = own.whole
        c.drawings |= own.drawings
        c.pairs |= own.pairs
        c.whole[name], c.parts[name], c.numbers[name] = own.whole[whole], own.parts[whole], own.numbers[whole]
        self._sets |= dict.fromkeys((name, *own.drawings), face)
        self._drawn[name] = face
        if face._collar is not None and isinstance(on, str) and (up := self.skeleton.parent.get(on)):
            face._stand_on(self._places[up], self._places[on])

    def _followed(self, via) -> str:
        joint = f"`figure[{via.name!r}].set_angle(v)`" if isinstance(via, Joint) else "a joint's `set_angle(v)`"
        return f"{joint}, a hand or a mark that is told to `reach(x.live.get_center())`"

    # The drawings of a part keep their own values.
    def _set_of(self, control) -> tuple:
        part = self._itself._sets.get(control[0]) if isinstance(control[1], tuple) and not is_place(control[1]) else None
        return part, None if part is None else (part._calls(control[0]), control[1])

    def _has(self, control) -> bool:
        part, own = self._set_of(control)
        return part is None or part._has(own)

    def _value(self, control) -> ValueTracker:
        part, own = self._set_of(control)
        return super()._value(control) if part is None else part._value(own)

    def _all_said(self) -> dict:
        real = self._itself
        return real._said | {(n, c[1]): t for n, part in real._sets.items() for c, t in part._said.items() if c[0] == part._calls(n)}

    def _whole_pose(self, says: dict) -> dict:
        c = self._controls
        for n in self._sets:
            if n in c.drawings and n not in c.rows and all((n, ("drawing", d)) in says for d in c.drawings[n][1:]):
                says[n, ("drawing", c.drawings[n][0])] = 1.0 - sum(says[n, ("drawing", d)] for d in c.drawings[n][1:])
        return says

    def _rest(self, name: str) -> tuple[float, float]:
        return self._marks[name].at if name in self._marks else self.skeleton.rest[name]

    def _joints_along(self, chain: str) -> tuple[str, ...]:
        """The joints a drawing on a chain bends about: its own, and what they hang from where that makes one bone."""
        s = self.skeleton
        own = s.find(chain)
        return own if len(own) > 1 else (s.parent[own[0]], *own)

    def _add_bent(self, parts: Sequence[Mobject], on, way_for) -> None:
        if odd := next((h for m in parts for h in m.get_family() if isinstance(h, Posed) and (not isinstance(h, Drawings) or h._paths and h._keys is None)), None):
            raise ValueError(f"{odd!r} moves by itself and can't be bent besides: put it on a joint or a mark, which carries it whole" +
                             ("; drawings along a limb are bent toward one another by `marks=`" if isinstance(odd, Drawings) else ""))
        by_marks = [h for m in parts for h in m.get_family() if isinstance(h, Drawings) and h._keys is not None]
        if by_marks and not isinstance(on, str):
            raise ValueError(f"{by_marks[0]!r} is bent by marks of its own: put it on a joint, or along a chain")
        for m in parts:
            for h in m.get_family():
                if isinstance(h, Limb) and not len(h._pts):
                    if not isinstance(on, str):
                        raise ValueError(f"{h!r} bends along a chain, not by marks: on= one of {_list(self.skeleton.chains)}")
                    h._along(Chain([self.skeleton.rest[j] for j in self._joints_along(on)], across=np.max(h.limb_width) / 2))
        super().add(*(m for m in parts if self._within(m) is None))
        theirs = {id(p[0]) for d in by_marks for p in d._paths}
        paths = [(h, *outline_of(h), *map_of(h, self)) for m in parts for h in outlines(m) if id(h) not in theirs]
        paths = [(h, verbs, pts @ M.T + t, M, t) for h, verbs, pts, M, t in paths]
        reach = [p for _, _, p, *_ in paths]
        for d in by_marks:
            A, b = map_of(d, self)
            reach += [pts @ A.T + b for _, _, _, pts, *_ in d._paths]
        how = way_for(np.concatenate(reach) if reach else np.zeros((0, 2)))
        for d in by_marks:
            d._on_limb(self, how, self._joints_along(on)[1:])
        way, values = self._columns[how]
        moves = way.poses() if isinstance(way, Chain) else None
        columns = [(v.node.read("value", 0), v.node.read("value", 1)) for v in values]
        shapes = bendables([(verbs, pts) for _, verbs, pts, *_ in paths], way, moves=moves, tolerance=self._tolerance)
        for (h, _, _, M, t), shape in zip(paths, shapes):
            bend(h, Bent(self, how, M, t), shape, shape.weights, columns)
            self._bending.append(h)

    def _along(self, chain: str, round, points: np.ndarray) -> tuple:
        """The way to bend along a chain what reaches as far across it as these points do."""
        names = self._joints_along(chain)
        rest = [self.skeleton.rest[j] for j in names]
        if np.size(round) not in (1, len(names) - 2):
            raise ValueError(f"round: what lies on {chain!r} bends at {_list(names[1:-1])}: give one number, or {len(names) - 2} of them")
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

    def _lies(self, how) -> tuple:
        return how[0], how

    def _sheet(self, how) -> Sheet:
        way, values = self._columns[how]
        values = [(v.node.read("value", 0), v.node.read("value", 1)) for v in values]
        if isinstance(way, Chain):  # a forearm over its own upper arm
            return Sheet(way, values, way.poses(), lambda p: way.place(p)[0])
        return Sheet(way, values, in_reach(way))

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """Points of a part that bends, at this line of the script."""
        self._settle()
        way, values = self._columns[how]
        moves = now([v for t in values for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)
        return points + way.weights(points) @ moves

    # -- its pose ------------------------------------------------------------------------
    def pose(self, says: Mapping | None = None, **more) -> Pose:
        """A pose: `{"right elbow": angle}` turns what hangs from a joint, a chain's name bends the chain by so much in all,
        `{"back": {"stretch": .7}}` makes its bones that long. It names only what it moves."""
        return self._controls.pose(says, **more)

    # -- the expressions -----------------------------------------------------------------
    def _write_out(self) -> None:
        """The joints follow what has been said of the figure so far."""
        stage, s = self._stage(), self.skeleton

        def loose(j, i, how):
            def turned(up, lies):
                nodes = [t.node for t in self._swings[j]]
                turn, writes = bone(nodes, i, s.bone(j), (up.x, up.y), up.turn, how, stage, lies, put=write)
                stepped = Stepped(writes)
                for n in nodes:
                    n._stepped = stepped
                return turn

            return turned

        def keep(kind, name, v):
            if all(isinstance(fold(x), float) for x in v):
                v = tuple(map(fold, v))
            node = self._places[name].node
            if kind == "place":
                write(node, "translation", (*v, 0.0))
                return node.read("translation", 0), node.read("translation", 1)
            write(node, "angle", v[0])
            return (node.read("angle"),)

        placed = s.placed(self._moves(), keep=keep, loose={j: loose(j, *how) for j, how in self._loose.items()})
        for n, m in self._marks.items():
            placed[n] = Placed(*keep("place", n, self._mark_at(n, m, placed, stage)), 0.0)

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
        x, y = self._reached(name, (x, y))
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
            t.node._stepped = Stepped(lambda dt, n=t.node, to=to: following(n, to, frequency=m.loose.frequency, damping_ratio=m.loose.damping_ratio, dt=dt, far=far))
            off.append(read(t) - to)
        dx, dy = stage.inwards(*off)
        d = X.sqrt(dx * dx + dy * dy + 1e-18) / limit
        k = X.tanh(d) / d
        return x + dx * k, y + dy * k

    def _moves(self) -> Moves:
        """All that is said of the figure: its pose, a walk's numbers on it, and what its hands and feet reach for."""
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        s, posed = self.skeleton, {c: read(v) for c, v in self._said.items() if c[0] in self.skeleton.rest}
        out = Moves.said(posed)
        if self._steps or self.alive and self._stands_alive():
            limbs = self.limbs
            if self.alive and self._breath is None:
                self._breath = tuple(self._own(by_itself(v, 0.0)) for v in (X.time(), self.alive))
            clock, much = map(read, self._breath) if self.alive else (None, 0.0)
            out = out + limbs.said(limbs.still() | {n: read(v) for n, v in self._steps.items()}, alive=clock, much=much)
        if self.alive and self._stands_alive() and self.limbs.back and self.limbs.arm_chains:
            out = out + answer(self.skeleton, out.turn, back=self.limbs.back, arms=self.limbs.arm_chains, much=self.alive, late=self._after)
        held, high = self._standing(posed, out.at)
        if high is not None:
            free = 1 - next((r.weight for r in out.reaches if r.end in held), 0.0)  # a walk's hips are its own affair
            x, y = out.shift[s.root]
            out.shift[s.root] = x, y + free * (high(x, y) - y)
        for r in out.reaches:
            held[r.end] = _over(held[r.end], r) if r.end in held else r
        flat = {leg[2] for leg in self._limbs.legs} if self._limbs is not None else ()

        def hold(end: str, to, much) -> None:
            mine = Reach(end, to, weight=much, bend=self._side_said(end), turn=0.0 if end in flat else None)
            held[end] = mine if (before := held.get(end)) is None else _both(before, mine)

        for end in [c[0] for c in self._said if c[1] == "reach" and c[0] not in self._marks]:
            hold(end, *self._placing(end))
        for end, (much, _) in self._hands.items():
            if end in self._marks:
                continue
            to = s.rest[end]
            for there, share in self._goals(end):  # each over those before it
                to = tuple(a + (b - a) * share for a, b in zip(to, there))
            hold(end, to, read(much))
        return Moves(out.turn, out.swing, out.stretch, out.shift, tuple(held.values()), out.at)

    def _standing(self, posed: Mapping, at) -> tuple[dict[str, Reach], Callable | None]:
        """What keeps the feet where they stand while a pose moves the body they hang from: each is where its leg's own angles have it with the
        body as it was drawn. `at`: how far a walk has taken the figure. And how high the hips come, of what a pose shifts them by: no
        higher than the legs reach."""
        s, own = self.skeleton, ("turn", "swing", "stretch", "x", "y")
        moved = {j for j, what in posed if what in own}
        try:
            legs = self.limbs.legs if moved else ()
        except ValueError:
            return {}, None
        out, tops = {}, []
        for hip, knee, ankle in legs:
            up, over = s.parent[hip], (hip, "x") in posed or (hip, "y") in posed
            while up is not None:
                over, up = over or up in moved, s.parent[up]
            if not over:
                continue
            leg = {c: v for c, v in posed.items() if c[0] in (hip, knee, ankle) and c[1] not in ("x", "y")}
            stood = s.placed(replace(Moves.said(leg), at=at))
            foot, full = stood[ankle], sum(math.hypot(*s.bone(j)) * posed.get((j, "stretch"), 1.0) for j in (knee, ankle))
            slack = X.clip(1 - _far(stood[hip].x - foot.x, stood[hip].y - foot.y) / full, 1e-3, .06)
            bend = self._side_said(ankle)
            if bend is None:  # the side its own angles have it bent to
                way = (foot.x - stood[hip].x) * (stood[knee].y - stood[hip].y) - (foot.y - stood[hip].y) * (stood[knee].x - stood[hip].x)
                bend = X.where(abs(way) > 1e-6 * full * full, X.where(way > 0, 1.0, -1.0), s.drawn_side(ankle))
                if not s.profile:  # of somebody who faces us the knees come towards us as the body goes down, and a little out
                    down = X.clip(-posed.get((s.root, "y"), 0.0) / (.12 * self.limbs.leg), 0.0, 1.0)
                    bend = bend + (.3 * s.side[ankle] - bend) * down * down * (3 - 2 * down)
            out[ankle] = Reach(ankle, (foot.x, foot.y), bend=bend, soft=slack, turn=foot.turn * s.side[ankle],
                               cut=-math.pi if isinstance(self.limbs, Legs) else Reach.cut)
            if s.parent[hip] == s.root:
                above = lambda hip, x, foot=foot, full=full: foot.y + _far(full, 0.0, less=hip.x + x - foot.x) - hip.y  # noqa: E731
                tops.append((above, X.maximum(above(stood[hip], 0.0), 1e-5 * full), s.solve({s.root: posed.get((s.root, "turn"), 0.0)}, at=at)[hip]))

        def high(x, y):
            """The hips' shift upwards, slowly stopping as a leg comes to be straight."""
            for above, drawn, hip in tops:
                left = above(hip, x) - y
                y = y + left - X.where(left > drawn, left, drawn * X.exp(X.minimum(left / drawn - 1, 0.0)))
            return y

        return out, high if tops and ((s.root, "x") in posed or (s.root, "y") in posed) else None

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
            self._limbs = Legs.of_figure(self.skeleton) or Limbs(self.skeleton)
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

    def _bend_to(self, via: Joint, side: int | None) -> None:
        """Has the elbow or the knee `via` go to a side from this line on; None: the one it goes to by itself."""
        end = next((n for n in self.skeleton.rest if self._elbow(n) == via.name), None)
        if end is None:
            raise ValueError(f"{via!r} is no elbow or knee: `bend` is the side the joint between two bones goes to")
        self._before_edit(via)
        itself = self._itself
        if via.name not in itself._bends:
            itself._bends[via.name] = self._own(ValueTracker(0.0)), self._own(ValueTracker(float(side or 1)))
            itself._unsettled = True
        said, to = itself._bends[via.name]
        self._seen(via, said).set_value(float(side is not None))
        if side is not None:
            self._seen(via, to).set_value(float(side))

    def _side_said(self, end: str):
        """The side the elbow or the knee goes to, `Reach.bend`: what somebody has said, by how much it holds, over its own."""
        own, got = self._side(end), self._bends.get(self._elbow(end))
        if got is None:
            return own
        said, to = (t.node.read("value", 0) for t in got)
        if callable(own):
            return lambda x, y, m: (lambda v: v + (to - v) * said)(own(x, y, m))
        own = self.skeleton.drawn_side(end)
        return own + (to - own) * said

    def _elbow(self, end: str) -> str | None:
        """The joint that bends as `end` reaches."""
        up = self.skeleton.parent.get(end)
        return None if up is None or self.skeleton.parent[up] is None else up

    def _round(self, name: str) -> tuple | None:
        if name in self._marks or (elbow := self._elbow(name)) is None:
            return None
        at = [fold(v) for v in self._places[self.skeleton.parent[elbow]].get_center()[:2]]
        return None if any(isinstance(v, X.Expr) for v in at) else tuple(map(float, at))

    def _may_be_on(self, name: str, on: str) -> None:
        moved = {name} if name in self._marks else set(self.skeleton._down(self._elbow(name)))
        stands, seen = [on], set()
        while stands:
            n = stands.pop()
            if n in moved:
                raise ValueError(f"{name!r} can't be at {on!r}, which goes where it goes" if on != name else f"{name!r} can't be at itself")
            if n not in seen:
                seen.add(n)
                stands += self._marks[n].by if n in self._marks else ()

    def _way_of(self, name: str) -> tuple:
        turn = self._places[name].node.read("angle")
        return X.cos(turn), X.sin(turn)

    def _may_reach(self, end: str) -> None:
        if end not in self._marks:
            self.skeleton.solve(reaches=[Reach(end, self.skeleton.rest[end])], m=np)  # which says why it can't

    def _turned(self, name: str, captured: bool) -> tuple:
        c = s = 0.0
        for on, share in self._marks[name].by.items():
            node = self._places[on].node
            turn = node.read("angle", captured=True) if captured else float(now([node.base("angle")], f"how {on!r} is turned")[0])
            c, s = c + share * _cos(turn, X), s + share * _sin(turn, X)
        return c, s


class _Hung(NamedTuple):
    """A mark of the figure: where it was drawn, by how much it goes with each joint, and how it comes after that."""

    at: tuple[float, float]
    by: Mapping[str, float]
    loose: Spring | None
    late: tuple = ()


def _far(x, y, less=0.0):
    """How long (x, y) is; `less`: what the side of it is that lies across, the other then."""
    return X.sqrt(X.maximum(x * x + y * y - less * less, 1e-12))


def _over(stands: Reach, walks: Reach) -> Reach:
    """A foot that stands, and that a walk has by how much it holds it."""
    share = walks.weight
    mix = lambda a, b: a + (b - a) * share  # noqa: E731
    side = stands.bend if walks.bend is None else walks.bend if stands.bend is None or callable(walks.bend) else mix(stands.bend, walks.bend)
    return Reach(stands.end, tuple(map(mix, stands.to, walks.to)), bend=side, soft=mix(stands.soft, walks.soft),
                 turn=stands.turn if walks.turn is None else mix(stands.turn, walks.turn), cut=walks.cut)


def _both(walks: Reach, own: Reach) -> Reach:
    """A foot that a walk holds on the ground and that somebody has reach for something: the one said last has it by how much it
    reaches."""
    much = 1 - (1 - walks.weight) * (1 - own.weight)
    share = X.where(much > 1e-9, own.weight / X.maximum(much, 1e-9), 1.0)
    side = own.bend if own.bend is None or walks.bend is None or callable(own.bend) else walks.bend  # of an arm: the same
    mix = lambda a, b: a + (b - a) * share  # noqa: E731
    return Reach(walks.end, tuple(mix(a, b) for a, b in zip(walks.to, own.to)), weight=much,
                 bend=side if callable(side) or side is None else walks.bend if own.bend is None else mix(walks.bend, own.bend), soft=mix(walks.soft, own.soft),
                 turn=None if walks.turn is None else walks.turn * (1 - share), cut=walks.cut)


__all__ = ["Rig", "Limb", "Joint", "Mark"]
