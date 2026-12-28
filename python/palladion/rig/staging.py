"""What a figure does with the stances it was drawn in (`stances`): which of its parts have a drawing for which, how these are bent, and how they go over into one another."""

from __future__ import annotations

import copy
import math
import warnings
from dataclasses import dataclass, field, replace
from functools import reduce
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.expr import call_site
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from .chain import Chain
from .bend import Bendable
from .drawn import Drawings
from .head import Acting
from .meets import Lies, Toward, _picture, rows
from .parts import Bent, Carried, Limb, NoOutline, bend, dots, map_of, outline_of, outlines
from .places import GROUND
from .passing import Joined, Laid, Mixture, Over, Side, _painted, as_outline, cut, going_over
from .posed import Posed
from .pose import TURN
from .reads import Pair, _script, now, write
from .skeleton import SIDES, Moves, Placed, Reach, _near
from .skin import Added, OnJoint
from .stances import AROUND, Between, Chooser, Stance, _features, _round, _turned, halfway, of_stance, own_stance, pose_of, stance
from .trunk import Trunk
from .under import End, Under, hidden_end, squares_of
from .views import ACROSS, DOWN, FACES, MIRRORED, OF, Frame, Views

#: What a figure's poses call the drawings of all its parts at once.
ALL = "drawing"
#: What a part's only drawing is called where the figure has another half.
FIRST = "as drawn"
#: How long before its moment a drawing that a pose names begins to come, in seconds.
COMES = .2
#: Where more than this share of two drawings has no place in the other however they are bent, a drawing is missing between them.
APART = .4
#: By which share of the way to its place on the ground a foot is held out of the ground.
SOON_DOWN = .1


class Staged(NamedTuple):
    """A part of a figure that has a drawing for each of several stances: `names`, as it calls them, and of which stance each is, None for the figure's own."""

    part: Drawings
    names: tuple
    stances: tuple


@dataclass
class Ending:
    """A drawing of a stance that ends at the last joint of a chain, for what may be put on that joint, over it: how it bends, with and without what it goes toward others, and those of its paths that go to their like by themselves (`passing.Over.twins`), its paths, each with how it was drawn and its outline, the
    last two joints, the chain, how much of its stance there is, and what lies over it; `hidden`: how much of each place is out of sight under that, and the squares it is told on, None
    where nothing is; `under`: the ways it bends by then."""

    how: tuple
    twins: dict[int, tuple]
    bends: tuple
    paths: Sequence[tuple]
    joints: tuple[str, str]
    chain: Chain
    share: object
    over: list
    hidden: tuple | None = None
    under: dict = field(default_factory=dict)


@dataclass
class Mixed:
    """A part whose drawings are mixed point by point: the way it bends by, those of each drawing and which of the chooser's stances each is of, its paths as they were drawn, and what is told
    between the drawings' values and the way's."""

    how: tuple
    ways: list
    order: list
    paths: list
    between: list


class Declared(NamedTuple):
    """What was said of a stance: the places its drawings show; the pose they were made for, by its controls, where that was said; the joints that alone count for how near the figure is to it; how
    far it is good; and from which side it is seen, None from where the figure was drawn. From it follows how all of the figure stands there (`Stages._stances`)."""

    places: dict
    pose: dict | None
    by: tuple[str, ...] | None
    good: float | None
    turn: float | None


class Farthest(NamedTuple):
    """A moment of an act at which a figure is far from all that it was drawn in: at which second, `far` from the nearest stance as a share of the figure's size, by
    how its bones lie, which that is (None: its own drawing), where its joints are then, as `drawn` takes them, and how it is turned, of one that turns."""

    time: float
    far: float
    nearest: str | None
    places: dict
    turn: float | None


class Stages:
    """A figure's stances and what of it is drawn in them; a part of `figure.Rig`."""

    def _begin_stances(self) -> None:
        self._declared: dict[str, Declared] = {}
        self._solved: dict[str, Stance] | None = None  # how all of the figure stands in each, until it has another joint or mark
        self._staged: dict[str, Staged] = {}
        self._bends_by: dict[str, set] = {}  # and the joints and marks by which its drawings bend
        self._of_sides: dict[str, dict[str, list]] = {}  # of a figure that turns: what is on the left limb and on the right one, and what keeps its place in the order of painting
        self._choosers: dict[str, Chooser] = {}
        self._by_nearness: dict[object, Chooser] = {}  # how near the figure is to each of those it is posed in, by which its marks go (None), and to each side it is seen from, by how what it is asked of is turned
        self._moved_by: dict[tuple, tuple] = {}  # of a way of bending in a stance: the joints it goes by, and how far past the last of them
        self._views: Views | None = None  # where its joints are in depth, of one that is drawn from other sides too
        self._flat: dict[str, tuple] = {}  # where they are in the plane in which it is posed, and how far turned
        self._sides: dict[tuple, tuple] = {}  # of a way of bending, of one that turns: how far round its paint has gone from where it was drawn, and the joints and marks that it goes by
        self._facing: dict[Frame, Pair] = {}  # the sine and the cosine of its turn, and of those of its parts that are turned by themselves
        self._one_sided: list[tuple] = []  # what is on one side of it only: its nodes, and a joint that it goes with
        self._overs: dict[str, ValueTracker] = {}  # whether a hand is seen from the other side, -1, or as it was drawn, 1
        self._middles: dict[str, tuple] = {}  # where the middle of a part is, of those that have a drawing for each side
        self._pairs_of: list[tuple] = []  # what is on one of two limbs, whose place in the order of painting goes by that: its nodes, a joint of it, whether it is the left one, whether it is first as drawn, and the place of the other's
        self._went: tuple | None = None  # how far it has gone over the paper on its feet, and how far on these alone
        self._walked: dict[tuple, tuple] = {}  # of each walk that the script has come past, the same: `{(the script's state, the walk): (across, up, on its feet)}`
        self._found: dict[tuple, Over] = {}  # of a part and two of its stances: how its drawings go over into one another
        self._ends: dict[tuple, Ending] = {}  # of a part that lies along a chain, and a stance: how that drawing ends at the last joint
        self._apart: dict[str, dict] = {}  # of a part whose drawings each have a way of their own, by the stance: that way, the paths, each with how it was drawn and its outline, and by which ways it goes toward the others
        self._joins: dict[tuple, tuple] = {}  # of such a part and a stance: the way made of all these, and of what goes to its like by itself, by its number
        self._mixed: dict[str, Mixed] = {}  # and the parts whose drawings are mixed
        self._bodies: dict[str, np.ndarray] = {}  # how its body has gone with its limbs as it stands in each stance (`_body_in`)
        self._goes_on_by: dict[str, tuple] = {}  # and the values of that from there on, where a stance has a limb out of its place on the body
        self._lines: dict[str, tuple] = {}  # a way through joints and marks of any chains, by how it is said

    # -- what is said ----------------------------------------------------------------------
    def drawn(self, name: str, places: Mapping[str, Sequence[float]] | Mobject | None = None, *, made_for: Mapping | str | Sequence[str] | None = None,
              good: float | None = None, turn: float | None = None):
        """Says how the figure stands in the drawings called `name`: `hedda.drawn("sit", {"hips": (-.4, .45), "right knee": (.6, .5), ...})`, a place for each joint and
        mark that they show, in the figure's own coordinates and in one size with what it was made of, `"knee"` for both; or a layer of dots. A part then has a drawing for it,
        `hedda.add(P.Drawings({"stand": coat, "sit": seated}), on="body")`, which is bent from there; those that are called otherwise are bent from how the figure itself was drawn.

        Which is seen follows from how near the figure stands to each; a pose may say it, `{"coat": "sit"}` of a part, `{"drawing": "sit"}` of all, and
        `{"coat": None}` leaves it to the figure again. `made_for`: the pose that the drawings were made for, `drawn("bent", made_for={"right elbow": 1.8})`, whose joints alone
        count for that; the joints are where it has them, but for those that `places` has elsewhere. Beside places it may be the names alone, "right knee"; without it all that stand
        otherwise here count. `good`: up to which share of
        the way to the next stance its drawings are good, less than half for one that lies pressed on something. `hedda.pose("sit")` is the pose they were drawn in.

        `turn`: these are drawn from another side, of the figure standing as in its first ones: 0 at us, 1.57 to positive x, as a head's. A pose then says how it is turned,
        `{"turn": .4}`, and it acts and walks as before, seen from there: `boy.drawn("front", {"hips": (0, 1.9), "left hand": (.7, 1.2), ...}, turn=0)`.
        Say this of all its sides before any part is added."""
        if not isinstance(name, str) or not name:
            raise TypeError(f"drawn: the stance is called by a name, not {name!r}")
        if name in self._declared:
            raise ValueError(f"drawn: the figure has a stance {name!r} already")
        if name in self._controls.names():
            raise ValueError(f"drawn: {name!r} is something of the figure already: a pose would not say which it means")
        if isinstance(places, Mobject):
            places = dots(places, None)
        if good is not None and not 0 < good < 1:
            raise ValueError(f"drawn({name!r}, good=...): the share of the way to the next stance up to which its drawings are good, between 0 and 1, not {good!r}")
        by = pose = None
        if isinstance(made_for, Mapping):
            if turn is not None:
                raise ValueError(f"drawn({name!r}, turn=..., made_for=...): what is drawn from another side is of the figure standing as in its first drawing: leave out made_for=")
            by = tuple(dict.fromkeys(j for n in made_for for j in self._controls.named(n)))
            pose, places = self._made_for(name, made_for), places or {}
        elif made_for is not None:
            by = tuple(j for n in ([made_for] if isinstance(made_for, str) else made_for) for j in self.skeleton.find(n))
        if places is None:
            raise ValueError(f"drawn({name!r}): say where the joints are in these drawings, `{{\"hips\": (0, .5), ...}}`, or for which pose they were made, `made_for={{\"right elbow\": 1.8}}`")
        there = {**self.skeleton.rest, **self._marks}
        # As they are now: the caller's own lists may go on to say another drawing.
        places = {a: (float(p[0]), float(p[1])) for n, p in places.items() for a in ([n] if n in there or f"left {n}" not in there else [f"left {n}", f"right {n}"])}
        if turn is not None:
            self._drawn_from(name, places, turn, good)
        self._declared[name] = Declared(places, pose, by, good, turn)
        self._forget_stances()
        try:
            self._tell_poses()
            st = self._stances[name]
            if turn is None and (moved := [m for m, by in st.off.items() if math.hypot(*by) > 1e-9]) and self._is_as_drawn(st):
                raise ValueError(f"drawn({name!r}): {moved[0]!r} is elsewhere there, and the figure stands as in its own drawing, so nothing tells when it goes there: say where the joints are "
                                 "that are elsewhere, or how far one is turned, `made_for={\"head\": .3}`")
        except Exception:
            del self._declared[name]
            self._forget_stances()
            raise
        return self

    def _tell_poses(self) -> None:
        """Has the stances be poses by their names."""
        poses = {n: self._pose_in(n) for n in self._stances}
        every = [c for c in dict.fromkeys(c for p in poses.values() for c in p) if isinstance(c[1], str) and c[1] != "soft"]
        # What one of them says the others say too: from lying to sitting a paw comes back to where it stands.
        self._controls.stances = {n: {**{c: self._controls.value_at_rest(c) for c in every}, **p} for n, p in poses.items()}

    def _makes_its_other_half(self) -> None:
        """Of a figure drawn from several sides, a stance for each that is across from one and that nobody drew: the mirror picture of that."""
        v = self._views
        if v is None or v.halved:
            return
        v.halved = True
        for of, turn in v.sides().items():
            if abs(math.sin(turn)) > math.sin(ACROSS) and v.across_from(turn, v.sides()) is ...:
                name = MIRRORED if of is None else f"{of} {MIRRORED}"
                if name in self._declared or name in self._controls.names():
                    raise ValueError(f"{name!r} is what a figure of several sides calls the mirror picture of {'its first drawing' if of is None else repr(of)}: give this another name")
                v.mirrors[name] = of
                self._declared[name] = Declared({}, None, None, None if of is None else self._declared[of].good, -turn)
        if v.mirrors:
            self._forget_stances()
            self._tell_poses()

    def _with_other_half(self, part: Drawings, on) -> None:
        """Gives a part that has drawings from some sides those from across, of which it has none: each turned over."""
        v = self._views
        sides, stands = v.sides(), lambda n: n if n in self._declared else None  # its name for the figure's own drawing is any
        has = {stands(n): n for n in part.names if stands(n) in sides}
        more = {name: has[of] for name, a in sides.items() if name not in has and name is not None and (of := v.across_from(a, {n: sides[n] for n in has})) is not ...}
        if more:
            A, b = map_of(part, self)
            part._across(more, {n: float((self._stance(stands(of)).rest[self.skeleton.root][0] - b[0]) / A[0, 0]) for n, of in more.items()})

    def _from_both_sides(self, part: Mobject, on) -> Mobject:
        """What is drawn once and lies on the body is a drawing of the figure's first side, which has another half (`_with_other_half`). A limb's bends to the other side by its joints, and what a
        joint carries is turned over whole (`_turns_over`)."""
        joints = (on,) if isinstance(on, str) and on in self._places else self._along(on) if isinstance(on, str) else on
        by = {c for n in joints for c in (self._marks[n].by if n in self._marks else (n,))}
        back = {*self.skeleton.chains.get(self.skeleton.back, ())}
        if isinstance(part, Posed | Limb) or len(joints) < 2 or not by <= back or self._within(part) is not None or any(isinstance(h, Posed) for h in part.get_family()):
            return part
        return Drawings({FIRST: part})

    def _stance_on(self, name, on) -> Stance:
        """How the figure stands in what is drawn of a stance on `on`: what lies on one limb is, in the mirror picture of a side, that limb's own drawing turned over."""
        if self._views is None or name not in self._views.mirrors or not (isinstance(on, str) and on.startswith(tuple(f"{a} " for a in SIDES))):
            return self._stance(name)
        return self._views.mirrored(name, self._marks_on(), self._stance(None))[1]

    @property
    def _stances(self) -> dict[str, Stance]:
        """How all of the figure stands in the drawings of each stance, as it is made by now: worked out when it is first asked for."""
        if self._solved is None:
            try:
                legs = self.limbs.legs
            except ValueError:
                legs = ()
            marks, s, self._solved = self._marks_on(), self.skeleton, {}
            for n, d in self._declared.items():
                posed = None if d.pose is None else s.placed(Moves.said(d.pose), np)
                self._solved[n] = self._views.mirrored(n, marks, own_stance(s, marks))[0] if self._views is not None and n in self._views.mirrors else self._views.stance(n, marks) \
                    if d.turn is not None else stance(
                    n, s, d.places, marks, d.by, d.good, legs, posed, () if d.pose is None else [j for j, what in d.pose if what == "turn"])
            for n in [*self._solved] if self._trunk is not None else ():
                self._solved[n] = self._with_body(self._solved[n], marks)
        return self._solved

    def _body_in(self, name) -> np.ndarray:
        """What the values of its body are as the figure stands in a stance (`trunk.Trunk.taken`), as what carries the limbs is turned there. The drawings of it show that already."""
        if name not in self._bodies:
            trunk, s, by = self._trunk, self.skeleton, {}
            out = np.zeros((sum(n != "" for n, _ in trunk.names), 2))
            if name in self._declared and self._declared[name].turn is None:
                moves = Moves.said({c: v for c, v in self._pose_in(name).items() if c[0] in s.rest and isinstance(c[1], str)})

                def keep(kind, joint, v):
                    if kind == "moved":
                        by[joint] = v
                    return v

                at = s.placed(moves, np, keep=keep)
                for i, ((n, _), v) in enumerate(zip(trunk.names, trunk.taken(moves, by, at, np)[:len(out)])):
                    out[i] = _turned(v, -at[trunk.pairs[n].on].turn)
            self._bodies[name] = np.where(np.abs(out) < 1e-9, 0.0, out)
        return self._bodies[name]

    def _with_body(self, st: Stance, marks: Mapping[str, tuple]) -> Stance:
        """A stance whose marks are where the body has them, going with its limbs. A place that was said stays."""
        goes = self._body_in(st.name)
        if not goes.any() or not (on := [m for m, (_, by) in marks.items() if self._on_body({*by})]):
            return replace(st, alone=st.off)
        rest, off, alone = {**st.rest}, {**st.off}, {**st.off}
        turned = [_turned(v, st.turn[self._trunk.pairs[n].on]) for (n, _), v in zip(self._trunk.names, goes)]
        for m, way in zip(on, self._trunk.weights([marks[m][0] for m in on])[:, :len(goes)] @ turned):
            by = [(share, st.turn[n]) for n, share in marks[m][1].items()]
            c, k = (sum(share * f(a) for share, a in by) for f in (math.cos, math.sin))
            own = np.array([c * way[0] + k * way[1], c * way[1] - k * way[0]]) / (c * c + k * k)
            if m in st.told:
                alone[m] = tuple((np.array(off.get(m, (0.0, 0.0))) - own).tolist())
            else:
                rest[m], off[m], alone[m] = tuple((way + st.rest[m]).tolist()), tuple(own.tolist()), (0.0, 0.0)
        return replace(st, rest=rest, off=off, alone=alone)

    def _forget_stances(self) -> None:
        """The figure has another stance or mark: how it stands in each is worked out anew, and what went by that."""
        self._solved = None
        self._bodies.clear()
        gone = {id(v) for c in self._by_nearness.values() for v in c.values}
        self._by_nearness, self._unsettled = {}, True
        if gone:
            self.trackers = tuple(t for t in self.trackers if id(t) not in gone)

    def _on_ground(self, name: str, at: tuple) -> tuple:
        """A foot that is put down is as high as it was said to be, and higher where a toe would go into the ground as it turns."""
        turn = self._said.get((name, "turn"))
        return at if turn is None else (at[0], X.maximum(at[1], self._goes[1] + self._over_ground(name, self.skeleton.side[name] * turn.node.read("value", 0))))

    def _over_ground(self, name: str, turned):
        """How high a foot is at least that is `turned`, so that neither it nor a toe is below where any drawing has it."""
        s, c, k = self.skeleton, X.cos(turned), X.sin(turned)
        at = [np.subtract(s.rest[j], s.rest[name]).tolist() for j in s._down(name)]
        stood = [(s.rest[name][1], 0.0), *((st.rest[name][1], st.turn[name]) for st in self._stances.values() if st.view is None and name in st.told)]
        return reduce(X.maximum, [min(y + math.sin(a) * u + math.cos(a) * v for y, a in stood) - (k * u + c * v) for u, v in at])

    def _longer(self, leg: Sequence[str], says: Mapping, y):
        """How high a leg's own angles have its foot, which is at `y`: a leg that is on the way to be as long as it is drawn in a stance doesn't push its foot into the ground."""
        foot = leg[-1]
        if (foot, ("on", GROUND)) not in self._said or not any(c[1] == "stretch" for c in says):
            return y
        short = self.skeleton.placed(Moves.said({c: v for c, v in says.items() if c[1] != "stretch"}))[foot]
        return X.maximum(y, X.minimum(short.y, self._over_ground(foot, short.turn)))

    def _until_put_down(self, held: dict) -> None:
        """While a foot goes over from where its leg has it to a place on the ground, or back, no toe goes into the ground either. Of one that goes to no such place just then nothing is changed."""
        for name in [n for n in held if (n, ("on", GROUND)) in self._said]:
            r, (x, y) = held[name], held[name].to
            goes = self._said[name, "reach"].node.read("value", 0) * self._said[name, ("on", GROUND)].node.read("value", 0)
            low = self._goes[1] + self._over_ground(name, self.skeleton.side[name] * (0.0 if r.turn is None else r.turn))
            held[name] = replace(r, to=(x, y + X.clip(goes / SOON_DOWN, 0.0, 1.0) * (X.maximum(y, low) - y)))

    def _made_for(self, name: str, pose: Mapping) -> dict:
        """The controls of a pose that drawings are made for."""
        said, s = dict(self.pose(pose)), self.skeleton
        if odd := next((c for c in said if c[0] not in s.rest or c[1] not in ("turn", "swing", "stretch", "x", "y")), None):
            raise ValueError(f"drawn({name!r}, made_for=...): a drawing is made for how the joints are turned, not for {odd[0]!r}: say where they are in it, {{\"hips\": (0, .5), ...}}")
        at = s.placed(Moves.said(said), np)
        try:
            feet = [leg[-1] for leg in self.limbs.legs]
        except ValueError:
            feet = []
        if odd := next((f for f in feet if math.dist(at[f][:2], s.rest[f]) > 1e-6 and not any(c[0] in _leg(s, f) for c in said)), None):
            raise ValueError(f"drawn({name!r}, made_for=...): the feet stay where they stand while the body moves, so the legs bend: say where {odd!r} and the knees are, {{\"right knee\": (.6, .5), ...}}")
        return said

    def _drawn_from(self, name: str, places: Mapping, turn: float, good: float | None) -> None:
        """A stance that is seen from another side."""
        if self._staged:
            raise ValueError(f"drawn({name!r}, turn=...): where the figure's joints are in depth follows from all its sides: say them before `add` puts its first drawings on it")
        if odd := next((n for n in places if n not in self.skeleton.rest and n not in self._marks), None):
            raise ValueError(f"drawn({name!r}): {odd!r} is no joint and no mark of the figure: {_near(odd, (*self.skeleton.rest, *self._marks))}")
        if self._lands:
            raise ValueError(f"drawn({name!r}, turn=...): its {next(iter(self._lands))!r} lands on things (`lands`), which are where they are seen, not where it is posed: "
                             "a chain lands on a figure that is seen from one side")
        if self._views is not None and self._views.halved:  # what was made of the sides there were
            for n in self._views.mirrors:
                del self._declared[n], self._controls.stances[n]
            self._views.mirrors, self._views.halved = {}, False
        if self._views is None:
            try:
                legs = self.limbs.legs
            except ValueError:
                legs = ()
            self._views = Views(self.skeleton, legs)
            self._controls.view, self._controls.turned = self._views.own, {j + OF: j for j in self._views.parts}
            self._facing[()] = self._own(Pair(self.skeleton.profile, 0.0))
            self._flat = {j: (self._own(Pair(*at)), self._own(ValueTracker(0.0))) for j, at in self.skeleton.rest.items()}
        self._views.tell(name, turn, places, good)
        # How far its shoulders and its hips are from the back's line is known now, and with a twist they go round so far.
        s = self.skeleton
        s.carries = {top: c._replace(wide=wide) if (wide := (abs(self._views.across[c.tops[0]]) + abs(self._views.across[c.tops[1]])) / 2) > 1e-6 else c for top, c in s.carries.items()}
        self._trunk = Trunk.of_figure(s)

    def _marks_on(self) -> dict:
        return {n: (m.at, m.by) for n, m in self._marks.items()}

    def _stance(self, name) -> Stance:
        got = self._stances.get(name)
        return own_stance(self.skeleton, self._marks_on()) if got is None else got

    def _pose_in(self, name: str) -> dict:
        """The controls that have the figure stand as in a stance. Its legs stand by themselves: a foot that is elsewhere there
        is put there, on the ground that the figure stands on, or, in the air, where it is from the hips."""
        s, st, d = self.skeleton, self._stances[name], self._declared[name]
        if st.view is not None:
            return {(TURN, "view"): st.view}
        if d.pose is not None and not d.places:  # it is that pose, and nothing has to be found out
            return dict(d.pose)
        says = pose_of(s, st)
        try:
            legs = self.limbs.legs
        except ValueError:
            return says
        ground = min(s.rest[j][1] for leg in legs for j in s._down(leg[-1]))
        for leg in legs:
            foot = leg[-1]
            if not any(j in st.told for j in leg if j != s.root) or foot not in st.told:
                continue
            for j in leg:
                if j != s.root:
                    for what in ("turn", "swing", "stretch", "x", "y") if j == leg[-3] else ("swing", "turn") + ("x", "y") * (j != foot):
                        says.pop((j, what), None)
            if (up := s.parent[leg[-3]]) is not None:  # a hip is out of its place, and the leg isn't turned by that
                x, y = _turned(np.subtract(st.rest[leg[-3]], st.rest[up]), -st.turn[up]) - s.bone(leg[-3])
                says |= {(leg[-3], "x"): s.side[leg[-3]] * float(x), (leg[-3], "y"): float(y)}
            if abs(st.turn[foot]) > 1e-6:
                says[foot, "turn"] = s.side[foot] * _round(st.turn[foot])
            x, y = st.rest[foot]
            hip, knee = leg[-3:-1]
            long = sum(math.dist(st.rest[b], st.rest[j]) for b, j in ((hip, knee), (knee, foot)))
            says |= {(foot, "reach"): 1.0, (foot, "soft"): float(np.clip(1 - math.dist(st.rest[hip], st.rest[foot]) / long, 1e-4, Reach.soft))}
            leg_long = math.hypot(*s.bone(knee)) + math.hypot(*s.bone(foot))
            if min(st.rest[j][1] for j in s._down(foot)) - ground <= .35 * leg_long:  # it stands there, whatever the body does
                on, by = GROUND, (x, y)
            else:
                on, c, k = s.root, math.cos(st.turn[s.root]), math.sin(st.turn[s.root])
                x, y = np.subtract(st.rest[foot], st.rest[s.root])
                by = c * x + k * y, c * y - k * x
            says |= {(foot, ("on", on)): 1.0, (foot, ("by x", on)): float(by[0]), (foot, ("by y", on)): float(by[1])}
        if self._trunk is not None:  # a knot on the belt goes with the body's near side, and is where it was said all the same
            for j, by in self._trunk.riding(s.shifts(Moves.said({c: v for c, v in says.items() if isinstance(c[1], str)}))).items():
                if j in st.told:
                    says |= {(j, k): says.get((j, k), 0.0) - float(v) for k, v in zip("xy", by)}
        return says

    def farthest(self, act, count: int = 3) -> list[Farthest]:
        """The moments of an act, or of poses at their seconds as an act takes them, at which the figure is farthest from any of its drawings, the farthest first: which to
        have drawn next, and how it stands there. `for f in hedda.farthest({0: HANGS, 1.1: "sit"}): print(f)`."""
        from .acting import Act

        act = act if isinstance(act, Act) else Act(self, act)
        if act._rig is not self:
            raise ValueError(f"farthest: the act is of {act._rig!r}, not of this figure")
        moves = {self._value(c).node.read("value", 0).owner: way for c, way in act._ways.items()}
        self._settle()
        s = self.skeleton
        places, _, view = self._stands_now()
        root, turned = self._places[s.root].node, self._flat[s.root][1].node.read("value", 0) if self._views is not None else None
        exprs = [v for j in s.order for v in places[j]] + [root.read("angle") if turned is None else turned, view, *self._goes]
        seconds = np.linspace(0, act.seconds, max(2, math.ceil(act.seconds * 24) + 1))
        stances = [self._stance(n) for n in (None, *self._stances)]
        # An arm that waves needs no drawing: what counts are the bones by which these drawings bend, and those that tell the stances apart.
        by = {n for names in self._bends_by.values() for n in names}
        by = {c for n in by for c in (self._marks[n].by if n in self._marks else (n,))} | {n for c in self._choosers.values() for b in c.between.values() for pair in b.bones for n in pair}
        bones = [(s.parent[j], j) for j in s.order if s.parent[j] is not None and (j in by or not by) and s.bone(j) != (0, 0)]
        size = float(np.ptp(list(s.rest.values()), axis=0).max())
        views = [0.0 if self._views is None else self._views.of(st) for st in stances]
        drawn = [_features(s, st, bones, v) for st, v in zip(stances, views)]
        found = []
        for t in seconds:
            v = now(exprs, "how the figure stands", instead={read: float(way(t)) for read, way in moves.items()})
            at, (turn, seen, gx, gy) = v[:-4].reshape(-1, 2), v[-4:]
            stands = {j: (float(x - gx), float(y - gy)) for j, (x, y) in zip(s.order, at)}
            f = np.concatenate([*(_turned(np.subtract(stands[j], stands[p]), -turn) for p, j in bones), [seen * AROUND * size]])
            far = [float(np.linalg.norm(f - d)) / size / max(1, len(bones)) ** .5 for d in drawn]
            k = int(np.argmin(far))
            if self._views is not None:  # it is drawn as it stood at first, from that side
                stands = {j: self._views.seen(j, float(seen)) for j in s.order}
            found.append(Farthest(float(t), far[k], stances[k].name, stands, float(seen) if self._views is not None else None))
        tops = [f for i, f in enumerate(found) if f.far >= max(g.far for g in found[max(0, i - 3):i + 4]) and f.far > .01]
        tops = [f for i, f in enumerate(tops) if not i or f.time - tops[i - 1].time > .15]
        return sorted(tops, key=lambda f: -f.far)[:count]

    # -- a part with a drawing for each ------------------------------------------------------
    def _by_stance(self, part) -> bool:
        return isinstance(part, Drawings) and any(n in self._declared for n in part.names)

    def _through(self, on: str) -> tuple | None:
        """The joints and marks of a way that is said by them one after another, "neck chest right hip"; None for what is no such way."""
        if on in self._lines:
            return self._lines[on]
        words, out = on.split(), []
        while words:
            n = next((k for k in range(len(words), 0, -1) if " ".join(words[:k]) in self._places), None)
            if n is None:
                return None
            out.append(" ".join(words[:n]))
            words = words[n:]
        if len(out) < 2:
            return None
        self._lines[on] = tuple(out)
        return self._lines[on]

    def _along(self, chain: str) -> tuple:
        """The joints, and marks, that what lies on a chain or on a way through some goes by."""
        return self._lines.get(chain) or self.skeleton.along(chain)

    def _to_foot(self, names: tuple, st: Stance | None) -> tuple:
        """The joints that a limb seen from another side bends at. Its foot goes on past the last of them as it is drawn there: as it turns toward us the toes
        come nearer to the heel over the paper, which no bend at the ankle does. From right across it is as in the figure's own drawing."""
        if st is None or st.view is None or self._views.mirrors.get(st.name, ...) is None:
            return names
        try:
            foot = next((leg[-1] for leg in self.limbs.legs if leg[-1] in names[2:-1]), None)
        except ValueError:
            return names
        return names if foot is None else names[:names.index(foot) + 1]

    def _of_way(self, chain: str) -> set:
        """The joints of the figure that move it."""
        if chain in self._lines:
            return {n for n in self._lines[chain] if n in self.skeleton.rest}
        return {*(self.skeleton.own[chain] or self.skeleton.chains[chain])}

    def _as_in(self, st: Stance | None):
        """The skeleton as it stands in the drawings of a stance."""
        return self.skeleton if st is None or st.name is None else of_stance(self.skeleton, st)

    def _trunk_in(self, st: Stance | None) -> Trunk | None:
        """How the figure's body goes with its limbs in the drawings of a stance. How its middle bows is for the drawing it was made of: in another it is as it was drawn there."""
        if self._trunk is None or st is None or st.name is None:
            return self._trunk
        if st.view is not None:  # from there it is its own drawing that shows how it goes round
            return None
        out = Trunk(self._as_in(st))
        return out if out.names == tuple(n for n in self._trunk.names if n != ("", "bow")) else None

    def _add_staged(self, part: Drawings, on, name: str, round, alike: bool = True) -> None:
        """Puts a part on the figure that has a drawing for each of several stances, each bent from its own. `alike`: of one drawn from several sides it looks so from across too."""
        if name in self._staged or name in self._sets:
            raise ValueError(f"{name!r} has drawings already: give these a name of their own, `add(..., name=...)`")
        self._makes_its_other_half()
        own = [n for n in part.names if n not in self._declared]
        if len(own) > 1:
            raise ValueError(f"{part!r}: of the drawings {own[0]!r} and {own[1]!r} neither is called as a stance, so both would be of the figure as it was made; "
                             f"say `drawn({own[1]!r}, ...)`, how it stands there")
        if part._row is not None or part._keys is not None:
            raise ValueError(f"{part!r}: drawings of stances are bent by the figure's joints and marks; give them without along= and marks=")
        blend = part._each_by_itself()
        if self._views is not None and alike:
            self._with_other_half(part, on)
        it = Staged(part, part.names, tuple(n if n in self._declared else None for n in part.names))
        if self._views is not None:
            its = part._ones.get(next((n for n, st in zip(it.names, it.stances) if st is None), it.names[0]), part)
            self._middles[name] = tuple(map(float, its.get_center()[:2]))
        Posed.add(self, part)
        self._staged[name], self._bends_by[name] = it, set()
        if blend:
            self._add_blended(it, on, name, round)
        else:
            self._add_apart(it, on, name, round)
        c = self._controls
        c.drawings[name], c.left = it.names, (*c.left, name)
        every = dict.fromkeys(n for s in self._staged.values() for n in s.names)
        c.drawings[ALL], c.left = tuple(every), tuple(dict.fromkeys((*c.left, ALL)))
        self._drawn[name] = part
        self._of_a_side(part, on, it)
        if self._views is not None and not alike:
            self._one_sided.append((nodes_of(part), self._last_of(on)))
        self._unsettled = True

    def _add_blended(self, it: Staged, on, name: str, round) -> None:
        """Has drawings with the same points be one drawing: each is bent from its own stance, and the points are so much of each as there is of its stance."""
        part, (A, b) = it.part, map_of(it.part, self)
        chooser = self._choosers[name] = Chooser(self, it.stances)
        order = [chooser.names.index(st) for st in it.stances]
        for n, i in zip(it.names, order):
            write(part._weights[n].node, "value", (chooser.share_of(i), 0.0))
        paths = [(h, {n: [c @ A.T + b for c in curves[n]] for n in it.names}, closed, A @ M, A @ t + b) for h, curves, closed, M, t in part._curves]
        ways = []
        for n, st in zip(it.names, it.stances):
            drawn = self._drawn_so((h, *as_outline([*map(cut, curves[n])], closed), M, t, h.node.widths) for h, curves, closed, M, t in paths)
            ways.append(self._way_in(drawn, on, round, self._stance_on(st, on), it))
            self._bends_by[name] |= {*self._moved_by[ways[-1]][0]}
        self._mixed[name] = Mixed((on, sum(h[0] == on for h in self._columns)), ways, order, paths, [])
        self._mix(name)
        self._bending += [h for h, *_ in paths]

    def _mix(self, name: str, put=setattr) -> None:
        """Has a part be so much of each of its drawings as there is of its stance, as these bend by now."""
        it, m, chooser = self._staged[name], self._mixed[name], self._choosers[name]
        read = lambda v, i: v.node.read("value", i)  # noqa: E731
        self._drop(m.between)
        m.between = []
        values = [v for share in map(chooser.share_of, m.order[1:]) for v in ((share, 0.0), (0.0, share))]
        for how, i in zip(m.ways, m.order):
            share = chooser.share_of(i)
            m.between += (told := [self._own(Pair(share * read(v, 0), share * read(v, 1))) for v in self._columns[how][1]])
            values += [tuple(read(p, c) for c in (0, 1)) for p in told]
        pieces = 18 if any(how in self._falls for how in m.ways) else 6  # what hangs bends in less room than a back
        paths = [[as_outline([cut(c, pieces) for c in curves[n]], closed) for n in it.names] for _, curves, closed, *_ in m.paths]
        first, *others = (np.concatenate([of[i][1] for of in paths]) for i in range(len(it.names)))
        self._set_way(m.how, Mixture(first, [p - first for p in others], [self._columns[how][0] for how in m.ways]), [self._own(Pair(*v)) for v in values])
        for (h, curves, _, M, t), of in zip(m.paths, paths):
            verbs, points = of[0]
            columns = np.concatenate([*(p - points for _, p in of[1:]), *(rows(verbs, p, self._columns[w][0]) for (_, p), w in zip(of, m.ways))], axis=1)
            shape = Bendable(verbs, points, np.full(sum(map(len, curves[it.names[0]])), pieces, np.uint32), np.zeros((0, 0)))
            bend(h, Bent(self, m.how, M, t), shape, columns, [tuple(read(v, i) for i in (0, 1)) for v in self._columns[m.how][1]], put=put)

    def _add_apart(self, it: Staged, on, name: str, round) -> None:
        """Has each of a part's drawings be bent from its own stance and go toward the others, and one of them be seen."""
        part, laid = it.part, {}
        for n, st in zip(it.names, it.stances):
            laid[st] = self._bends_in([part._ones[n]], on, round, self._stance_on(st, on), it)
            self._bends_by[name] |= {*self._moved_by[laid[st][0]][0]}
            if self._views is not None:
                self._sides[laid[st][0]] = 0.0, self._moved_by[laid[st][0]][0]
        chooser = self._choosers[name] = Chooser(self, it.stances)
        for n, st in zip(it.names, it.stances):
            one = part._ones[n]
            one.visible, one.node.layer_opacity = chooser.there(chooser.names.index(st))
        for i, k in chooser.pairs:
            a, b = chooser.names[i], chooser.names[k]
            laid[a][2][b], laid[b][2][a], over = self._over(laid[a], laid[b], a, b)
            self._found[name, a, b] = over
            if over.lasts:
                chooser.proven[i, k] = over.lasts
            if over.apart > APART:
                self._say_missing(name, it, a, b, over)
        self._apart[name] = laid
        self._join(name)
        if isinstance(on, str) and on in self._places:
            self._covers(on, laid)

    def _bend_anew(self, changed: set) -> None:
        """What is made of ways of bending that have changed is made of them again."""
        for name, laid in self._apart.items():
            if any(how in changed for how, *_ in laid.values()):
                self._join(name, write)
        for name, m in self._mixed.items():
            if not changed.isdisjoint(m.ways):
                self._mix(name, write)

    def _join(self, name: str, put=setattr) -> None:
        """Has each of a part's drawings go toward those of the other stances, as all of them bend by now, and end under what is on its last joint."""
        laid, chooser = self._apart[name], self._choosers[name]
        for (st, (how, paths, towards)) in laid.items():
            new, twins, i = how, {}, chooser.names.index(st)
            if towards:
                self._joins[name, st] = new, twins = self._goes_toward(how, paths, [(chooser.names.index(o), *self._as_bent(how, laid[o][0], *to)) for o, to in towards.items()], chooser, i,
                                                                       self._joins.get((name, st)), put)
                if self._views is not None:
                    gone = sum((chooser.much(i, chooser.names.index(o)) * self._round_by(name, st, o) for o in towards), 0.0)
                    for of in (new, *twins.values()):
                        self._sides[of] = fold(gone), self._moved_by[how][0]
            names, tip, _ = self._moved_by[how]
            own = _alone(self._columns[how][0])
            if isinstance(own, Chain) and tip is None:
                # Where one goes over into the other both are of one shape, which the turn of a head doesn't change.
                share = X.clip(1.0 - 2.0 * sum((chooser.much(i, chooser.names.index(o)) for o in towards), 0.0), 0.0, 1.0) if towards else 1.0
                had = self._ends.get((name, st))
                e = self._ends[name, st] = Ending(new, twins, how, paths, names[-2:], own, share * share * (3.0 - 2.0 * share), *(([],) if had is None else (had.over, had.hidden, had.under)))
                if e.hidden is not None:
                    self._end_under(e, self._stance_on(st, e.how[0]))

    def _as_bent(self, how: tuple, other: tuple, to: Toward, halves: Sequence[np.ndarray], twins: Mapping[int, Toward]) -> tuple:
        """A way that goes toward another drawing, by how the two bend now. What has come to these since it was found, threads by which they hang, is as it was drawn where they change
        places."""
        ways = [self._columns[w][0] for w in (how, other)]
        own, others = (np.concatenate([h, np.zeros((len(way) - len(h), 2))]) for h, way in zip(halves, ways))
        if to.other is not ways[1]:
            to, twins = copy.copy(to), {n: copy.copy(t) for n, t in twins.items()}
            for t in (to, *twins.values()):
                t.other, t.halfway = ways[1], (own / 2, np.concatenate([np.eye(2) / 2, others @ to.M.T / 2]))
        return to, other, (own, others), twins

    def _round_by(self, name: str, a, b) -> float:
        """How much farther round the drawing of the stance `a` has what a part shows than that of `b`."""
        return self._found[name, a, b].round if (name, a, b) in self._found else -self._found[name, b, a].round

    def _over(self, a: tuple, b: tuple, of_a, of_b) -> tuple:
        """How the drawings of two stances go toward each other, each with how both are bent where they are halfway."""
        stances = self._stance(of_a), self._stance(of_b)
        at, turn = halfway(self.skeleton, *stances, self._marks_on())
        if self._views is not None:
            at = self._views.halfway(*stances, at, self._marks_on())
        sides, moved = [], []
        for how, paths, _ in (a, b):
            moved.append(self._moved_to(how, at, turn, stances[len(moved)], stances))
            sides.append(Side(self._columns[how][0], moved[-1], [(h, shape) for h, _, shape in paths]))
        over = going_over(*sides, self._known_in_both(sides, [how for how, *_ in (a, b)], stances))
        return (over.one, (moved[0], moved[1]), over.twins[0]), (over.other, (moved[1], moved[0]), over.twins[1]), over

    def _known_in_both(self, sides: Sequence[Side], hows: Sequence[tuple], stances: Sequence[Stance]) -> list[tuple]:
        """The marks that both of two drawings show, each where the one and where the other has it as they lie there: these places are the same."""
        out = []
        names = [{*self._moved_by[how][0]} for how in hows]
        boxes = [(p.min(0), p.max(0)) for p in (np.concatenate([shape.points for _, shape in s.shows]) for s in sides)]
        for m, hung in self._marks.items():
            if not all(st.name is None or m in st.told for st in stances) or not all(m in among or among & {*hung.by} for among in names):
                continue
            places = np.array([st.rest[m] for st in stances])
            if all(np.all(low <= p) and np.all(p <= high) for p, (low, high) in zip(places, boxes)):
                out.append(tuple(p + (s.way.weights(p[None]) @ s.moved)[0] for p, s in zip(places, sides)))
        return out

    def _say_missing(self, name: str, it: Staged, a, b, over: Over) -> None:
        """Two drawings that are too far from each other to become one shape: which one is missing, and how the figure stands in it."""
        one, other = (it.names[it.stances.index(n)] for n in (a, b))
        at, _ = halfway(self.skeleton, *(self._stance(n) for n in (a, b)), self._marks_on())
        if self._views is not None:
            turn = sum(self._views.of(self._stance(n)) for n in (a, b)) / 2
            stands = f"seen from halfway between the two, `drawn(\"...\", {{...}}, turn={turn:.2f})`"
        else:
            told = [j for j in self.skeleton.order if any(j in self._stance(n).told for n in (a, b))]
            stands = "halfway between the two, `drawn(\"...\", {" + ", ".join(f'"{j}": ({at[j][0]:.2f}, {at[j][1]:.2f})' for j in told) + "})`"
        warnings.warn_explicit(f"{self!r}: the drawings {one!r} and {other!r} of its {name!r} are too far from each other to go over into one another: {over.apart:.0%} of them has "
                               f"no place in the other{'' if over.where is None else ', most of it near ({:.2f}, {:.2f})'.format(*over.where)}. One is missing between them, of the figure as it "
                               f"stands {stands}", UserWarning, *call_site())

    def _moved_to(self, how, at: Mapping, turn: Mapping, st: Stance, between: Sequence[Stance]) -> np.ndarray:
        """The values of a way of bending of a stance where the joints and marks are at these places, halfway between two."""
        names, tip, turned = self._moved_by[how]
        way = self._columns[how][0]
        own = _alone(way)
        if isinstance(own, OnJoint):
            moved = own.moved((*at[names[0]], turn.get(names[0], 0.0) - turned))
        elif isinstance(own, Chain):
            places = [at[n] for n in names]
            if tip is not None:
                a = turn.get(names[-1], 0.0) - turned
                c, s = np.cos(a), np.sin(a)
                places.append((places[-1][0] + tip[0] * c - tip[1] * s, places[-1][1] + tip[0] * s + tip[1] * c))
            moved = own.moved(places)
        else:
            moved = np.array([at[n] for n in names]) - own.rest
        more = np.zeros((len(way) - len(own), 2))
        while isinstance(way, Added) and not isinstance(way.second, Trunk):
            way = way.first
        if isinstance(way, Added) and (goes := sum(self._body_in(b.name) for b in between) / 2 - self._body_in(st.name)).any():
            its = [_turned(v, turn[self._trunk.pairs[n].on]) for (n, _), v in zip(self._trunk.names, goes)]
            more[:len(its)] = its
            if not isinstance(own, OnJoint | Chain):  # a drawing goes through its marks, and what the body does there is in where they are
                on = [i for i, n in enumerate(names) if n in self._marks or n in self.skeleton.limbs()]
                moved[on] -= way.second.weights(own.rest)[on, :len(its)] @ its
        return np.concatenate([moved, more])

    def _goes_toward(self, how, paths: Sequence[tuple], towards: Sequence[tuple], chooser: Chooser, i: int, had: tuple | None, put) -> tuple:
        """Has the drawings of a stance go toward those of others: `towards`, of each its number, the way there, how that one is bent, how both are halfway, and the ways of what goes to its like
        by itself. Gives the names of the way that is made of it and of theirs, `had` where they have some."""
        from .figure import _poses

        way, values = self._columns[how]
        read = lambda v: tuple(v.node.read("value", c) for c in (0, 1))  # noqa: E731
        much = [chooser.much(i, k) for k, *_ in towards]
        left = 1.0 - sum(much, 0.0)
        out = [self._own(Pair(*(left * v for v in read(p)))) for p in values]
        for share, (_, to, others, *_) in zip(much, towards):
            out += [self._own(Pair(*v)) for v in to.moves(share, [read(p) for p in self._columns[others][1]])]
        new, twins = had or ((how[0], sum(h[0] == how[0] for h in self._columns)), {})
        for n in (None, *sorted({n for *_, them in towards for n in them})):  # all of it, and what goes to its like by itself, by the same values
            if n is not None:
                twins.setdefault(n, (how[0], sum(h[0] == how[0] for h in self._columns)))
            self._set_way(new if n is None else twins[n], Joined(way, [them.get(n, to) for _, to, _, _, them in towards], _poses(way), [halves for *_, halves, _ in towards]), out)
        for of in (new, *twins.values()):
            if its := [(h, d) for k, (h, d, _) in enumerate(paths) if twins.get(k, new) == of]:
                self._bend(its, of, put=put)
        return new, twins

    def _covers(self, on: str, part) -> None:
        """What ends at the joint `on` in a drawing of a stance goes on under what is put there now: it stays under that (`under`). `part`: what goes on the joint whole, or how it is laid
        for each of the stances it has a drawing for."""
        if not (ends := {key: e for key, e in self._ends.items() if e.joints[-1] == on}):
            return
        if isinstance(part, Mapping):
            shows = {st: ([Laid(h, shape) for h, _, shape in paths], self._stance_on(st, on).rest[on], self._stance(st).turn.get(on, 0.0)) for st, (_, paths, _) in part.items()}
        else:
            x, y, turned = self._places[on]._where_now()
            shows = {None: ([p for m in part if not isinstance(m, Posed) for p in self._painted_there(m)], (x, y), turned)}
        for (_, st), e in ends.items():
            its, (x, y), turned = shows.get(st) or next(iter(shows.values()))
            if not its:
                continue
            stance = self._stance_on(st, on)
            at = np.array(stance.rest[on], float)
            c, s = np.cos(a := stance.turn.get(on, 0.0) - turned), np.sin(a)
            R = np.array([[c, -s], [s, c]])
            e.over.extend((Lies(OnJoint((0, 0)), np.zeros((3, 2)), R, at - R @ (x, y)), p) for p in its)
            places = np.concatenate([lies.there(p.shape.points) for lies, p in e.over])
            way = self._columns[e.how][0]
            low, cell, size = squares_of(places)
            drawn = _painted(Side(way, np.zeros((len(way), 2)), ()), [Laid(h, shape) for h, _, shape in e.paths])
            v, u = np.mgrid[:size[1], :size[0]] + .5
            squares = np.stack([low[0] + u * cell, low[1] + v * cell], -1).reshape(-1, 2)
            seen = drawn(squares).reshape(size[1], size[0])
            much = hidden_end(e.chain.place, e.chain.start, seen, _picture(e.over, low, cell, size)[..., 3], low, cell)
            if much is not None:
                e.hidden = much, squares
                self._end_under(e, stance)

    def _end_under(self, e: Ending, stance: Stance) -> None:
        """Has a drawing whose end is out of sight under what is on its last joint bend so that it stays there."""
        (bends, by), on = self._columns[e.bends], e.joints[-1]
        end, joint = End(e.hidden[0], np.array(stance.rest[on], float), bends, e.hidden[1]), self._places[on].node
        placed = joint.read("translation", 0), joint.read("translation", 1), joint.read("angle") - stance.turn.get(on, 0.0)
        goes = [self._own(Pair(*v)) for v in end.moves(placed, [tuple(p.node.read("value", i) for i in (0, 1)) for p in by], e.share)]
        for how in (e.how, *e.twins.values()):
            way, values = self._columns[how]
            under = e.under.setdefault(how, (how[0], sum(h[0] == how[0] for h in self._columns)))
            self._set_way(under, Under(way, end), [*values, *goes])
            if how in self._sides:
                self._sides[under] = self._sides[how]
            if its := [(h, d) for k, (h, d, _) in enumerate(e.paths) if e.twins.get(k, e.how) == how]:
                self._bend(its, under, put=write)

    def _painted_there(self, part: Mobject) -> list[Laid]:
        """What a part shows that is put on a joint whole, where it is now. What goes by a value of its own has no one outline that a drawing under it could end by, and is carried as it is."""
        out = []
        for h in outlines(part):
            try:
                (verbs, points), (M, t) = outline_of(h), map_of(h, self)
            except NoOutline:
                continue
            points = points @ M.T + t
            out.append(Laid(h, Bendable(verbs, points, np.ones(1, np.uint32), np.zeros((len(points), 3))), (M, t)))
        return out

    def _off_there(self, mark: str) -> tuple:
        """How far a mark is out of its place on what carries it, as the drawings of the stances have it in which the figure is posed, by how near it is to each."""
        return self._by_stances("alone", mark, False)

    def _by_stances(self, what: str, of: str, seen: bool, frame: Frame = ()) -> tuple:
        """What the stances say of a joint or a mark, by how near the figure is to each: those it is posed in, or the sides it is `seen` from, where it is turned as `frame`."""
        x = y = 0.0
        if not any(any(getattr(st, what).get(of, ())) for st in self._stances.values() if (st.view is not None) is seen):
            return x, y
        by = self._among(frame if seen else None)
        for i, n in enumerate(by.names):
            if (off := getattr(self._stance(n), what).get(of)) is not None and any(off):
                share = by.share_of(i)
                x, y = x + share * off[0], y + share * off[1]
        return x, y

    def _among(self, frame: Frame | None) -> Chooser:
        """How near the figure is to each of the stances it is posed in, which may speak of different joints (None), or to each of the sides it is seen from, of what is turned as `frame`."""
        if frame not in self._by_nearness:
            seen = frame is not None
            its = [n for n, st in self._stances.items() if (st.view is not None) is seen and (seen or not self._is_as_drawn(st))]
            self._by_nearness[frame] = Chooser(self, (None, *its), beside=not seen)
        return self._by_nearness[frame]

    def _is_as_drawn(self, st: Stance) -> bool:
        """Whether the figure stands in a stance as in its own drawing, by all that tells how near it is to that one."""
        return Between(self.skeleton, self._stance(None), st, self._loose).alike

    def _stands_now(self) -> tuple:
        """Where its joints are in the plane in which it is posed, how far what hangs from a joint is turned there, and to where the figure is turned."""
        s = self.skeleton
        if self._views is None:
            return {j: tuple(self._places[j].node.read("translation", i) for i in (0, 1)) for j in s.rest}, lambda j: self._places[j].node.read("angle"), 0.0
        return {j: tuple(at.node.read("value", i) for i in (0, 1)) for j, (at, _) in self._flat.items()}, lambda j: self._flat[j][1].node.read("value", 0), self._turned_to()

    # -- seen from other sides ---------------------------------------------------------------
    def _turned_to(self, frame: Frame = ()):
        """To where the figure is turned, or what of it goes by some of its parts. The one place that says it."""
        said = self._said.get((TURN, "view"))
        whole = self._views.own if said is None else said.node.read("value", 0)
        return sum((share * self._said[part, "view"].node.read("value", 0) for part, share in frame), whole)

    def _frame_of(self, j: str) -> Frame:
        """By which of its parts, of those that are turned by themselves, what hangs from a joint is turned."""
        return self._of_said(self._views.frame(j))

    def _of_said(self, frame: Frame) -> Frame:
        return tuple((part, share) for part, share in frame if (part, "view") in self._said)

    def _last_of(self, on) -> str:
        """The last joint that what lies on `on` goes with."""
        return self._joint_under(on if isinstance(on, str) and on in self._places else (self._along(on) if isinstance(on, str) else on)[-1])

    def _joint_under(self, name: str) -> str:
        """The joint that a mark goes with the most, on whatever other marks it is; of a joint itself."""
        while name in self._marks:
            name = max(self._marks[name].by.items(), key=lambda b: b[1])[0]
        return name

    def _faces(self, frame: Frame) -> tuple:
        """The sine and the cosine of a turn."""
        if frame not in self._facing:
            self._facing[frame] = self._own(Pair())
        return tuple(self._facing[frame].node.read("value", i) for i in (0, 1))

    def _sideways(self, j: str):
        """How much is seen of what goes sideways in the plane in which it is posed, with what hangs from a joint."""
        return self.skeleton.profile * self._faces(self._frame_of(j))[0]

    def _gone_as_seen(self) -> tuple | None:
        """What keeps how far it has gone over the paper, of one that poses turn: it goes to where it is turned just then; and how far on its feet alone."""
        if self._went is None and (TURN, "view") in self._said:
            self._went = self._own(Pair()), self._own(Pair())
        if self._went is not None:  # the film finds it frame by frame, and a line of the script by the walks that it has come past
            for t, says in zip(self._went, (self._gone_now, lambda: (self._gone_now()[2], 0.0))):
                t.node._says_now = says
        return self._went

    def _gone_now(self) -> tuple:
        """How far it has gone over the paper on its feet by this line of the script, across and up, and how far on these alone."""
        state = _script()
        over = [by for (of, _), by in self._walked.items() if of == id(state)]
        return tuple(sum(by[i] for by in over) for i in (0, 1, 2))

    def _seen_from(self, placed: Mapping[str, Placed], moves: Moves, put) -> dict:
        """Where the joints are seen that are at `placed` in the plane in which the figure is posed, by `moves`."""
        s, v, at = self.skeleton, self._views, moves.at
        frames = {j: self._frame_of(j) for j in s.order}
        for frame in dict.fromkeys(((), *frames.values())):
            turn = self._turned_to(frame)
            self._faces(frame)
            write(self._facing[frame].node, "value", (X.sin(turn), X.cos(turn)))
            self._among(frame).write(self, view=turn)
        sine, cosine = self._faces(())
        gone = at
        if (TURN, "view") in self._said:
            went, had = (t.node for t in self._gone_as_seen())
            on = s.profile * (at[0] - had.read("value", 0))
            step = Stepped(lambda dt: [(went, lambda n: (n.value[0] + on * sine, n.value[1] - DOWN * on * cosine)), (had, lambda n: (at[0], 0.0))])
            went._stepped = had._stepped = step
            gone = went.read("value", 0), at[1] + went.read("value", 1)
        out, root = {}, s.rest[s.root][0]
        ahead = {j: s.profile * (p.x - at[0] - root) for j, p in placed.items()}
        seen = self._apart_seen(ahead, frames) if any(frames.values()) else {j: (f * sine + v.across[j] * cosine, (f - v.forward(j)) * cosine) for j, f in ahead.items()}
        there, fix = {}, {}
        for j, p in placed.items():
            (aside, near), (x, y) = seen[j], self._by_stances("out", j, True, frames[j])
            there[j] = root + gone[0] + aside + x, p.y - at[1] + gone[1] - DOWN * near + y
        self._as_posed = (placed, there) if any(frames.values()) else None
        hips = self._hips_aside()
        for j, p in placed.items():
            place, angle = there[j], s.profile * p.turn * self._faces(frames[j])[0]
            if hips is not None and (much := self._goes_aside(j)):
                place = place[0] + much * hips, place[1]
            if (by := fix.get(j)) is not None:
                place, angle = (place[0] + by[0], place[1] + by[1]), angle + by[2]
            elif (up := s.parent[j]) in fix and up in self._told_at:  # what hangs from a hand goes and turns with it
                by = fix[j] = fix[up]
                (x, y), c, k = (a - b for a, b in zip(there[j], there[up])), X.cos(by[2]), X.sin(by[2])
                place, angle = (out[up].x + c * x - k * y, out[up].y + k * x + c * y), angle + by[2]
            place = put("place", j, place)
            for limb in self._bent_in_picture(placed, moves, place, j, hips) if self._told_at else ():
                angle = angle + limb.pop(j, 0.0)
                fix |= limb
            out[j] = Placed(*place, *put("angle", j, (angle,)))
        return out

    def _apart_seen(self, ahead: Mapping[str, object], frames: Mapping[str, Frame]) -> dict:
        """How far aside each joint is seen, and how much nearer than at rest, of a figure whose parts are turned each by its own number: each bone goes the way in which what carries it is
        turned, and a foot stands where it would if all of the figure were turned as that is."""
        s, v, out = self.skeleton, self._views, {}

        def goes(f, a, rest, frame) -> tuple:
            sine, cosine = self._faces(frame)
            return f * sine + a * cosine, (f - rest) * cosine

        for j in s.order:
            p = s.parent[j]
            if p is None or j in v.feet:
                out[j] = goes(ahead[j], v.across[j], v.forward(j), frames[j] if p else ())
            else:
                out[j] = tuple(a + b for a, b in zip(out[p], goes(ahead[j] - ahead[p], v.across[j] - v.across[p], v.forward(j) - v.forward(p), frames[p])))
        for hip, knee, foot in v.legs:  # a knee goes halfway with the foot, from where the hip would have it
            if frames[hip] != frames[foot]:
                there = goes(ahead[foot] - ahead[knee], v.across[foot] - v.across[knee], v.forward(foot) - v.forward(knee), frames[hip])
                out[knee] = tuple(k + .5 * (f - k - b) for k, f, b in zip(out[knee], out[foot], there))
        return out

    def _side_of(self, how) -> object:
        return how if how in self._sides else None

    def _lamp(self, how) -> Callable[[Sequence, bool], tuple] | None:
        """A figure that turns turns under its lamp, which stays where it is. The light on a drawing is worked out where that was drawn, and there its lamp is farther round by as much as its
        paint has gone round from there (`passing.Over.round`), about the middle of the part. So where one side takes the other's place the two are lit alike."""
        turned, names = self._sides.get(how, (None, ()))
        if not isinstance(turned, X.Expr):
            return super()._lamp(how) if turned is None else None

        def its(place, far: bool) -> tuple:
            middle = 0.0 if far else sum(self._places[n].node.read("translation", 0) for n in names) / len(names)
            (x, y, near), k, s = place, X.cos(turned), X.sin(turned)
            return (fold(k * (x - middle) + s * near + middle), y, fold(k * near - s * (x - middle))), 1.0

        return its

    def _of_a_side(self, part: Mobject, on, it: Staged | None = None) -> None:
        """Of two limbs the one that is nearer to us is before the body: where a figure turns round, what is on the one has the place in the order of painting that
        the other's has, and the other way round. `it`: of a part that has a drawing for each of several stances, of which each has the place it needs."""
        side = next((a for a in SIDES if isinstance(on, str) and on.startswith(a + " ")), None)
        if self._views is None or side is None:
            return
        top, limbs = on if on in self._places else self._along(on)[0], self.skeleton.limbs()  # the shoulder or the hip: one limb is before the other as what carries both is turned
        while self.skeleton.parent[top] in limbs:
            top = self.skeleton.parent[top]
        there = Owner(GroupNode(type_name="Place"))  # it keeps the place, whatever else has it
        Posed.add(self, there)
        both = self._of_sides.setdefault(on[len(side):], {a: [] for a in SIDES})
        both[side].append((part, it, there))
        if len(both[SIDES[0]]) != len(both[SIDES[1]]):
            return
        left, right = (both[a][-1] for a in SIDES)
        first = self._views.nearer(self._views.own) == (SIDES[0],)
        for (m, its, _), (_, _, theirs), is_left in ((left, right, True), (right, left, False)):
            is_first = is_left == first
            if its is not None and its.part.apart is not None:
                for n, st in zip(its.names, its.stances):
                    near = SIDES[not is_left] in self._views.nearer(self._views.of(self._stance(st)))
                    if near != is_first:
                        node = its.part._ones[n].node
                        node.paint_order = node.beside(theirs.node, behind=near)
                continue
            self._pairs_of.append((nodes_of(m), top, is_left, is_first, theirs.node))
            self._order_of(*self._pairs_of[-1])

    def _order_of(self, nodes: Sequence, joint: str, is_left: bool, is_first: bool, theirs) -> None:
        aside = self._faces(self._frame_of(joint))[0] * (-1 if is_left else 1)  # more than nothing where it is the nearer one
        for node in nodes:
            write(node, "paint_order", X.where(aside > -FACES if not is_first else aside < -FACES, float(node.beside(theirs, behind=not is_first)), 0.0))

    def _turns_over(self) -> None:
        """What a joint carries whole, a hand or a buckle, is seen as in a mirror from the other side, as all that the figure does is there. A face has sides of its own, and a
        hat goes by it."""
        for held, j in self._whole_things():
            if j not in self._overs:
                self._overs[j] = self._own(ValueTracker(1.0))
            write(self._overs[j].node, "value", (X.where(self._sideways(j) < -1e-6, -1.0, 1.0), 0.0))
            if held._over is None:
                held.goes_over(self._overs[j], write)

    def _whole_things(self) -> list[tuple]:
        """What its joints carry whole, and which joint each."""
        faces = {held._joint.name for held in self._submobjects if isinstance(held, Carried) and any(isinstance(m, Acting) for m in held.get_family())}
        return [(held, j) for held in self._submobjects if isinstance(held, Carried) and held.alike and (j := self._joint_under(held._joint.name)) not in faces]

    def _shown(self, j: str):
        """How what is on a joint is seen beside it: a hand that is drawn whole as it was drawn, 1, or as in a mirror, -1, however far the figure is turned, and so are its palm and any mark on it;
        else as far as the plane is turned to the picture in which the figure is posed."""
        return X.where(self._sideways(j) < -1e-6, -1.0, 1.0) if self._is_whole(j) else self._sideways(j)

    def _is_whole(self, j: str) -> bool:
        """Whether a joint is a hand or a foot that is drawn whole."""
        return self._views is not None and j in self.skeleton.ends and any(j == on for _, on in self._whole_things())

    def _part_turned(self, name: str) -> Frame:
        """By which of its parts a drawing on it is turned: what lies on the body by where the middle of it is, what lies on a limb by the end of that, a leg by the foot that stands."""
        v, limbs = self._views, self.skeleton.limbs()
        by = {c for n in self._bends_by[name] for c in (self._marks[n].by if n in self._marks else (n,))}
        on = [j for j in self.skeleton.order if j in by]
        if ends := [j for j in on if j in limbs]:
            sides = {next((a for a in SIDES if j.startswith(a + " ")), None) for j in ends}
            if len(sides) == 1 and len(ends) == len(on) or not (on := [j for j in on if j not in limbs]):
                return v.frame(next((j for j in ends if j in v.feet), ends[-1]) if len(sides) == 1 else v.s.root)
        low, over = on[0], v.part_of(on[-1])
        return v.between(low, over, self._middles[name]) if low != over else v.frame(low)

    def _twisted_by(self, name: str, moves: Moves):
        """How much farther round what is drawn on its body is seen as that is turned about its back, the left shoulder forward: a chest from the side shows some of its front."""
        s, out = self.skeleton, 0.0
        if not {*self._bends_by[name]}.isdisjoint(s.limbs()):
            return out
        for part, share in self._part_turned(name):
            for pair in (pair for pair, c in s.carries.items() if c.on == part):
                out = out - share * s.twisted(moves, pair)
        return out

    def _write_stances(self, moves: Moves) -> None:
        """Which drawings are seen follows from how the figure stands and from what its poses say of them."""
        if None in self._by_nearness:
            self._by_nearness[None].write(self)
        if self._views is not None and any((part, "view") in self._said for part in self._views.parts):
            for of in self._pairs_of:
                self._order_of(*of)
        if self._views is not None:
            self._turns_over()
        for nodes, joint in self._one_sided:  # a patch on one hip isn't there from the other side
            its = self._among(self._frame_of(joint))
            across = [its.there(i)[0] for i, n in enumerate(its.names) if n in self._views.mirrors]
            for node in nodes if across else ():
                write(node, "visible", ~reduce(lambda a, b: a | b, across))
        read = lambda t: t.node.read("value", 0)  # noqa: E731
        for name, it in self._staged.items():
            words: list[dict] = [{}, {}]
            for part, word in zip((ALL, name), words):
                for n in self._controls.drawings[part]:
                    st = n if n in self._declared else None
                    if (t := self._said.get((part, ("drawing", n)))) is not None and st in it.stances:
                        word[st] = word.get(st, 0.0) + read(t)
            self._choosers[name].write(self, words, None if self._views is None else self._turned_to(self._of_said(self._part_turned(name))) + self._twisted_by(name, moves))


def nodes_of(part: Mobject) -> list:
    """What is drawn of a part, each with its place in the order of painting: a group of several has none of its own."""
    return [part.node] if part.node is not None else [n for m in part._submobjects for n in nodes_of(m)]


def _alone(way):
    """A drawing's own way, without what the body it lies on does to it and how it hangs."""
    while isinstance(way, Added):
        way = way.first
    return way


def _leg(s, foot: str) -> tuple[str, ...]:
    """The joints that turn a leg."""
    out, j = [], foot
    while j is not None and j != s.root:
        out, j = [*out, j], s.parent[j]
    return tuple(out)


__all__ = ["ALL", "COMES", "Farthest", "Staged", "Stages", "nodes_of"]
