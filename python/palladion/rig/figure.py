"""A rig on the SDK: a figure whose joints carry its parts, and whose poses are values.

`P.Rig` is a group with joints. **The controls of a pose are `ValueTracker`s that belong to it**, one for each thing somebody
has said something of, so `.animate`, a line after a play, `copy()` and a read at a line hold for them as for any value. **Its
joints are objects that draw nothing** and stand where the joints are, worked out from the controls once a frame
(`Skeleton.solve`). **Its parts follow the joints**: what lies on one joint is in a group with that joint's place and turn;
what bends along a chain has its outlines made `LinearPath`s, in place, so that a part keeps its node, its paint and its place in
its drawing. Whatever moves the figure as a whole moves its node.

The expressions are made again when a new control or a new reach is spoken of (`Rig._settle`), before anything reads them."""

from __future__ import annotations

import functools
import math
import weakref
from dataclasses import dataclass, replace
from itertools import count, groupby
from typing import Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.copying import SHADOW, Named
from palladion.mobject.frame import linear_of
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import owner_of
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from . import holding
from .against import Rests
from .bend import TOLERANCE, Marks, bendables, widths_cut
from .breath import Breathes
from .chain import Chain
from .contact import at_first, capsules
from .draped import Drapes
from .drawn import Drawings
from .elbows import Elbows
from .felt import Feels
from .felt import body as felt_by
from .gaze import GAZE
from .hands import DrawnHands
from .hang import LOW, RISE, SHIN, THICK, Falling, Hang, Hem, Legs as Beneath, Threads
from .head import Acting
from .landing import Hung, Lands
from .landing import writes as steps_of
from .loose import Stage, bone
from .paces import Legs
from .parts import AT, Bent, Carried, Limb, all_along, bend, bent_by, dots, edge_of, half_stroke, map_of, outline_of, outlines, part_called, taken_out
from .passing import Joined, Mixture
from .picture import InPicture, Told
from .places import is_place, is_rest
from .points import Joint, Mark
from .pose import FELT, Controls, Pose
from .posed import Posed
from .reads import Pair, by_itself, goes_by, now, write
from .sees import Sees
from .sheet import Sheet, in_reach
from .skeleton import SIDES, Moves, Placed, Reach, Skeleton, _cos, _list, _sin, hanging
from .skin import Added, OnJoint
from .spring import Spring, following
from .staging import ALL, COMES, Stages, nodes_of
from .stance import answer, filled
from .stances import Stance
from .strand import Ribbon
from .trunk import BOWS, VOLUME, Trunk, _up_from
from .under import Under
from .walk import Limbs, Sole, sole_of

#: What a stance has turned over by more than this, the cosine, from how the figure was made hangs there as it was drawn.
UPRIGHT = .7
#: How far past a limb's last joint its drawing goes at least, in shares of the bone there, for that joint to bend it.
END = .25
#: The joints at which a drawing of a limb has two straight bones that meet; and how near one its thickness is taken, in shares of the shorter bone.
HINGES, NEAR = ("elbow", "knee"), .3
#: At which pull on its hands, as a share of its weight, a body hangs altogether; and how much one bows that is pressed together, for each share of its length.
HANGS, PRESSED = .45, 2.5


class Rig(Elbows, DrawnHands, Drapes, Breathes, InPicture, Stages, Feels, Sees, Rests):
    """A figure with joints. `joints`: a place for each name, in the picture. `chains`: each a name and the joints along it, every
    joint hanging from the one before: `{"arm": "chest shoulder elbow hand"}`. `sides`: the chains there are two of; the figure
    faces us, a joint typed at positive x is its left one, and the right one is its mirror picture. `profile="right"`: it is
    seen from the side, looking there. A chain may be a stretch of another, `"fore": "elbow hand"` beside that arm: what lies on it lies on
    the forearm alone, and a pose of it bends that.

    `loose`: the chains that hang and come after, `{"tail": P.Spring(1.6, .25)}`, which feel the figure go through the scene.
    `sole`: a foot's shape as the ground meets it, how high the ankle is over it and how far it goes from there back to the heel and
    forward to the ball; as legs have it unless given. `alive`: how much the body does by itself, 0 for nothing: it breathes while it stands, and leans against a raised arm, the head
    a little late; 1 as a calm person does. `gives`: how much its back bows where its hands carry its weight and where it is pressed together, 1 unless
    said, 0 for a body as stiff as a board.

    `add(part, on=...)` puts a part on a joint, with which it goes whole, on a chain, along which it bends, or on marks (`mark`), by
    which it bends. What is added later lies on top. `girl["right hand"]` is a joint, to read, to follow and to turn;
    `girl.pose({...})` a pose, a value to name, mix and go to: `girl.animate.set_pose(UP)`, `P.Act(girl, {.5: UP, 1.2: girl.rest})`.

    `art`: a picture of parts (`P.SVGMobject`, `P.trace`), whose parts stay where they are in it, one over another. `joints` may then be
    a layer of the drawing that holds a dot for each, by name, and isn't drawn. `parts`: what goes with a joint or a chain,
    `{"back": ["body", "chest-fur"], "head": "head"}`; without it, the parts that are called as the joints and chains are."""

    _BENDS_FAR = True

    def __init__(self, art: Mobject | None = None, *, joints: Mapping[str, Sequence[float]] | Mobject,
                 chains: Mapping[str, str | Sequence[str]] | None = None, sides: Iterable[str] = (), profile: str | None = None,
                 parts: Mapping[str, str | Mobject | Sequence] | None = None, loose: Mapping[str, Spring] | None = None, alive: float = 0.0, gives: float = 1.0,
                 sole: Sole | Sequence[float] | None = None, key: str | None = None, **layer):
        if isinstance(joints, Mobject):
            joints = dots(joints, art)
        self.skeleton = Skeleton(joints, chains, sides, profile=profile)
        self._begin(Controls(self.skeleton))
        self._begin_stances()
        self._begin_rests()
        #: A tenth of a pixel of a 4K frame that the figure fills.
        self._tolerance = min(TOLERANCE, max(np.ptp(list(self.skeleton.rest.values()), axis=0).max(), 1e-3) / 21600)
        self._columns: dict = {}  # a way of bending, and the values that its parts bend by: (a chain or marks, which of them)
        self._marks: dict[str, _Hung] = {}
        self._drawn: dict[str, Mobject] = {}  # its parts that have a name
        self.gives = float(gives)
        self.alive, self._late = float(alive), {}  # what the body does by itself, and the values in it that come after
        self._breath: tuple | None = None  # the time and how much, by which it breathes
        self._steps: dict[str, ValueTracker] = {}  # a walk's numbers, those that any walk of it has moved
        self._along_chain: dict[str, list] = {}  # the parts on each chain
        self._from_one: list[tuple] = []  # parts that were drawn once and are seen from both sides, each with the drawings of it (`_from_both_sides`)
        self._bending: list = []  # the paths it bends
        self._sets: dict[str, Drawings] = {}  # its parts that are several drawings, by what its poses call them
        self._trunk, self._goes_by = Trunk.of_figure(self.skeleton), ()  # its body, which goes with the limbs it carries, and the values of that
        self._on_marks: dict[tuple, tuple] = {}  # by marks: the way that what was drawn for the figure as it was made bends by these
        self._laid: dict[tuple, _Laid] = {}  # what lies along a chain, by that and how round it was asked to be, or by some marks
        self._hangs: dict[str, Hang] = {}  # what somebody has said of how a drawing on a chain hangs past the joint that carries it, the last word last
        self._falls: dict[tuple, Falling] = {}  # what does, by the way it bends
        self._build: _Build | None = None  # what follows from all of it together, None until something reads it and when something has come in
        self._fitted: dict[tuple, _Made] = {}  # what each way of bending was made for
        self._holds: tuple = (), ()  # what its hands and feet are on (`_bears`)
        self._lands: dict[str, tuple] = {}  # of the loose chains that land on things: on what, how high the ground is, and how (`landing.Lands`)
        self._strands: dict = {}  # its chains that hang over things (`draped.Draped`), the ways in which their backs bend, and how many joints of such its hands have taken hold of
        self._behind_how, self._ends_held = set(), 0
        self._bends: dict[str, tuple] = {}  # the side an elbow or a knee goes to, where somebody has said it: whether, and which
        self._walks: list = []  # its walks as they were written (`acting.Walk`)
        self._grips: dict = {}  # what its hands are for what they hold (`hands`)
        self._aims: dict[str, ValueTracker] = {}  # and what each hand's own turn is told against, of those that hold something at some time
        self._on_limbs: dict = {}  # and by what points each hand comes to a limb that it then goes round, `{(hand, the limb): {Follow}}`
        self._on_held: dict[tuple, Pair] = {}  # where a hand is on a thing that some hand holds
        self._kept_as: dict[str, float] = {}  # and of a copy, what the hands are turned against in which the original has something
        self._clasps: list = []  # what its hands have together with others' that they are joined with (`clasp`)
        self._copied_from = weakref.ref(self)  # the figure that a copy was made of, until it is one of its own
        self._turns: Mapping = {}  # how far each joint turns what hangs from it, as the expressions are made
        self._sole, self._limbs = sole if sole is None or isinstance(sole, Sole) else Sole(*sole), None
        super().__init__(key=key, **layer)
        if art is not None:
            super().add(art)
        for n in self.skeleton.order:
            self._places[n] = Joint(self, n, self.skeleton.rest[n])
        # A forearm's or a joint's own spring goes over its arm's, whichever is said first.
        loose = sorted((loose or {}).items(), key=lambda said: not any(map(self.skeleton.own.get, self._sided(said[0]))))
        self._loose = {j: (i, how) for c, how in loose for name in self._sided(c)
                       for i, j in enumerate(j for j in self.skeleton.find(name) if self.skeleton.parent[j]) if self._springs(c, how)}
        self._swings = {j: tuple(self._own(ValueTracker(0.0)) for _ in range(3)) for j in self._loose}
        self._bind()
        self._finds_fingers()
        holding._FIGURES.add(self)
        self._members_changed()
        if art is not None:
            self._take(art, parts)

    # -- what it is made of --------------------------------------------------------------
    _TYPE = "Rig"
    _KEPT = (*Posed._KEPT, "_marks", "_steps", "_bends", "_late", "_breath", "_lands", "_strands", "_aims", "_on_held", "_kept_as", "_copied_from", "_leant")

    def _copied(self) -> None:
        super()._copied()
        if not SHADOW[0]:
            self._owns_none()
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
        if name.endswith(" wrist") and (j := self._places.get(name.removesuffix("wrist") + "hand")) is not None:  # as a solid figure has it: a hand is drawn from there on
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

    def lands(self, chain: str, *, on=None, ground: bool | float = True, rub: float = 1.5, limp: float | None = None, thick: float | None = None) -> "Rig":
        """Has a loose chain land on what is under it and lie there: `hedda.lands("scarf")`, thrown up by a pose, falls over her head and stays until something pulls it off.

        `on`: what it can lie on, by itself the figure's own body, head and arms: names of its parts, joints and chains, and any other object, `on=["head", "coat", cushion]`. It lies on what
        faces up of it, while that is on the scene and shows. What it was drawn on or touching it lies on as the film begins; what it hung before, a scarf before the chest, it isn't held by
        until it has been off it once. `ground`: how high the floor is; True: where the figure's soles are as the film begins; False: none. `rub`: how much it takes to pull it along, 0
        slides, .4 is hair, 1.5 wool on hair; `limp`: how far it hangs there by its whole weight, 1 as cloth and rope, 0 as a tail that keeps its bend; `thick`: how far from its middle it
        lies on things, as wide as it is drawn unless given. It bends round no circle smaller than what is drawn on it lets it."""
        # What each of these is, what is drawn on the chain and which spring turns it are asked when the film is written: more may come.
        things = None if on is None else tuple(v if isinstance(v, str) else Named(v) for v in (on if isinstance(on, (list, tuple)) else (on,)))
        for name in self._sided(chain):
            if any(isinstance(v, str) and v in (chain, name) for v in things or ()):
                raise ValueError(f"lands: {chain!r} can't lie on itself: a strip on one chain has no folds that lie on one another; name what else it lies on")
            joints = self.skeleton.along(name)[1:]
            if not all(j in self._loose for j in joints):
                raise ValueError(f"lands: {name!r} hangs on no spring: Rig(..., loose={{{chain!r}: P.Spring(1.6, .25)}})")
            if self._views is not None:
                raise ValueError(f"lands: {self!r} is drawn from several sides, and what it lies on is where it is seen, not where it is posed: a chain lands on a figure that is seen from one side")
            if rub < 0 or limp is not None and not 0 <= limp <= 1:
                raise ValueError(f"lands: rub is 0 or more and limp between 0 and 1, not {rub} and {limp}")
            self._lands[name] = things, ground, \
                Lands(float(rub), None if limp is None else float(limp), thick)
        self._before_edit(self)
        self._unsettled = True
        return self

    def _lain_on(self, chain: str, on: tuple | None, thick: float = 0.0) -> list:
        """The capsules of what a chain may lie on, in the scene as the film has them. `thick`: how thick it lies."""
        (fixed, *own), limbs = self.skeleton.along(chain), self.skeleton.limbs()

        def moved_by(h) -> set:
            """The joints that a path of the figure goes with."""
            how, holder = getattr(h, "_bent", None), h
            if how is not None and how.by() is self:
                on = how.how[0]
                return {*(on if isinstance(on, tuple) else (on,) if on in self._places else self._along(on)[1:])}
            while holder is not None and not isinstance(holder, Carried):
                holder = owner_of(holder)
            return set() if holder is None else {holder._joint.name}

        drawn = set().union(*map(moved_by, self.get_family()))
        while fixed not in drawn and self.skeleton.parent[fixed]:
            fixed = self.skeleton.parent[fixed]

        def theirs(h) -> bool:
            """Whether a path of the figure belongs to what the chain may lie on: not itself, and when nobody says, no hand, no leg, nothing else that hangs loose
            and not what it hangs from, hair on a head: that carries it already."""
            names, bends = moved_by(h), getattr(h, "_bent", None) is not None
            if not names:
                return False
            if on is None and (names & self._loose.keys() or names == {fixed}):
                return False
            return names.isdisjoint(own) and (on is not None or not names <= limbs or bends and any(n.split()[-1] in ("shoulder", "elbow") for n in names))

        def its_own(m) -> bool:
            while m is not None and m is not self:
                m = owner_of(m)
            return m is self

        paths: dict = {}
        for what in ((self,) if on is None else (self[v] if isinstance(v, str) else v.it for v in on)):
            if isinstance(what, Joint):
                found = [m for held in what.rig.get_family() if isinstance(held, Carried) and held._joint is what for m in held.get_family()]
            else:
                found = what.get_family()
            paths |= {id(m): m for m in found}
        return capsules([h for h in paths.values() if not its_own(h) or theirs(h)], thick, on is not None)

    def _floor(self, ground: bool | float):
        """How high the ground is in the scene as the film begins; None for none."""
        if ground is not True:
            return None if ground is False else ground
        try:
            _, _, ankle = self.limbs.legs[0]
        except (ValueError, IndexError):
            return None  # it stands on nothing
        low = self.skeleton.rest[ankle][1] - (self._sole or sole_of(self.limbs.leg)).ankle
        return at_first(self._stage().out(self.skeleton.rest[ankle][0], low)[1])

    def _wide(self, chain: str, n: int) -> list[float]:
        """How far to either side of a chain what is drawn on it reaches, at the end of each of its bones."""
        out = np.zeros(n)
        for (on, *_), laid in self._laid.items():
            if on == chain:
                out = np.maximum(out, np.resize(laid.takes.across, n))
        return out.tolist()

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
        if self._on_body({*by}):
            self._body_values()
        if self._declared:
            self._forget_stances()
        self._controls.marks = tuple(self._marks)
        self._bind()
        self._build, self._unsettled = None, True
        self._members_changed()
        return self

    def add(self, *mobjects, on=None, name: str | None = None, round: float | Sequence[float] | None = None, hangs=None, alike: bool = True) -> "Rig":
        """Puts `mobjects` on a joint, a chain or marks of the figure, over what it has; a part of a picture it was made of stays in
        its place there. What goes on a joint stays where it is seen and goes with the joint from then on. What bends is taken
        as it is drawn for the figure as that was drawn. Both hold for a figure that was moved, posed or goes by a value before. `name`: what the figure and its poses call the part. `round`: how far to either
        side of a chain's joints what lies there is round, instead of all along the bones. `hangs`: how much of what a drawing on the back has below the hips,
        a coat's skirt, a dress, hangs down and lies on the legs, 1 unless said, 0 goes on straight with the back; or a `P.Spring`, how it swings; or a `P.Hang`.
        `alike`: of a figure drawn from several sides, a part that was drawn from one and not from across from there is seen from there turned over, as in a mirror; False for a patch or a
        pocket that is on one side only."""
        parts = [m for m in mobjects if not getattr(m, "_VALUE", False)]
        if not parts:
            return super().add(*mobjects)
        if on is None:
            raise ValueError(f"{type(self).__name__}.add: say what the part goes with, `on=` a joint ({_list(self.skeleton.rest)}) or "
                             f"a chain, along which it bends ({_list(self.skeleton.chains)})")
        self._assert_valid_submobjects(parts)
        if hangs is not None:
            if not isinstance(on, str) or on not in self.skeleton.chains:
                raise ValueError("hangs: of what lies along a chain, `on=\"body\"`, a part hangs past the joint that carries it; what lies on a joint or on marks has none")
            how = Hang.of(hangs)
            for c in self._sided(on):
                self._may_hang(c, how or Hang())
                self._hangs.pop(c, None)
                self._hangs[c] = how
        if name is not None and (len(parts) > 1 or name in self._drawn or name in self.skeleton.chains or
                                 name in self._places and name != on and not isinstance(parts[0], Drawings)):  # an arm's drawings go by the hand's name
            raise ValueError(f"name={name!r}: " + ("a name is one part's" if len(parts) > 1 else "the figure has something of that name"))
        if not isinstance(on, str):
            on = tuple(on)
            for n in on:
                if n not in self._places:
                    self._unknown(n)
        elif on not in self._places and on not in self.skeleton.chains and self._through(on) is None:
            self._unknown(on)
        for m in parts:
            self._takes(m)
        given = parts
        if self._views is not None:
            self._makes_its_other_half()
        if self._views is not None and alike:
            parts = [self._from_both_sides(m, on) for m in parts]
        if any(map(self._by_stance, parts)) or parts != given:  # each in its turn: what is given later lies over what is given before
            theirs = dict(zip(map(id, parts), given))
            for staged, them in groupby(parts, lambda m: self._by_stance(m) or theirs[id(m)] is not m):
                if not staged:
                    self.add(*them, on=on, round=round, alike=alike)
                    continue
                for m in them:
                    where, own = on if isinstance(on, str) else on[0], theirs[id(m)]
                    called = name or f"{where} drawing"
                    if own is not m:  # to its author it is no set of drawings, of which one alone may have no name
                        self._from_one.append((own, m))
                        called = name or next(n for k in count(1) if (n := f"{where} part {k}") not in self._staged and n not in self._sets)
                    self._add_staged(m, on, called, round, alike)
                    if isinstance(on, str) and on not in self._places:
                        self._along_chain.setdefault(on, []).append(m)
                    if own is not m and name is not None:
                        self._drawn[name] = own
            return self
        if isinstance(on, str) and on in self._places:
            if limbs := [m for m in parts if isinstance(m, Limb)]:
                raise ValueError(f"{limbs[0]!r} bends along a chain, and {on!r} is a point: on= one of {_list(self.skeleton.chains)}")
            self._carry(parts, on, alike)
            self._covers(on, parts)
        elif isinstance(on, str):
            self._add_bent(parts, on, round)
            self._along_chain.setdefault(on, []).extend(parts)
        else:
            self._add_bent(parts, on)
        for m in parts:
            if isinstance(m, Drawings):
                self._poses_drawings(m, name or (on if isinstance(on, str) and on in self._places else None))
            elif isinstance(m, Acting):
                self._poses_face(m, name or "face", on)
            self._of_a_side(m, on)
            if self._views is not None and not alike:
                self._one_sided.append((nodes_of(m), self._last_of(on)))
        if name is not None:
            self._drawn[name] = parts[0]
        return self

    def _takes(self, part: Mobject) -> None:
        """One shape of a picture, a tracing's, comes out of that, and so does each that a group holds. Of what the figure has already each stays where it lies."""
        if self._within(part) is not None:
            return
        if part.node is not None:
            taken_out(part)
            return
        for m in list(part._submobjects):
            self._takes(m)

    def remove(self, *mobjects) -> "Rig":
        """A part that was drawn once goes with its other half."""
        return super().remove(*(next((its for own, its in self._from_one if own is m), m) for m in mobjects))

    def _within(self, part: Mobject) -> Mobject | None:
        """What holds a part that the figure has already, in a picture it was made of."""
        return next((h for h in self.get_family() if any(m is part for m in h._submobjects)), None)

    def _carry(self, parts: Sequence[Mobject], on: str, alike: bool = True) -> None:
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
            held.alike = alike
            super().add(held)
            held.add(*new)

    def _poses_drawings(self, part: Drawings, name: str | None) -> None:
        """A part made of several drawings is in the figure's poses, by its name or by the joint it lies on."""
        c, row = self._controls, part._row
        if name is None:
            return
        if name in c.curls:
            raise ValueError(f"{name!r} has fingers of its own, which poses curl: drawings of the hand besides would be said by the same words; give these a name of their own, `add(..., name=...)`")
        if name in self._sets:
            raise ValueError(f"{name!r} has drawings already: give these a name of their own, `add(..., name=...)`")
        if row is not None and row[0] in ("turn", "stretch") and name in self.skeleton.rest:
            raise ValueError(f"a pose of {name!r} says the joint's own {row[0]}: give the drawings that stand along {row[0]!r} a name of their own, "
                             f"`add(..., on={name!r}, name=\"face\")`")
        self._sets[name] = part
        c.drawings[name] = part.names
        if row is not None:
            c.rows[name] = row
        self._hands_close()

    def _poses_face(self, face: Acting, name: str, on) -> None:
        """A face is in the figure's poses: `{"face": {"happy": 1, "turn": .2}}`, and its features by their own names, `{"mouth": "oh"}`."""
        c, own = self._controls, face._controls
        if taken := {name, GAZE, *own.drawings, *own.pairs} & {*c.drawings, *c.pairs, *c.whole, *self._places, *self.skeleton.chains}:
            what = name if name in taken else sorted(taken)[0]
            raise ValueError(f"the figure has {what!r} already: a pose would not say which it means" +
                             ("; give this one another name, `add(..., name=...)`" if name in taken and len(taken) == 1 else ""))
        whole, = own.whole
        c.drawings |= own.drawings
        c.pairs |= own.pairs
        c.whole[name], c.parts[name], c.numbers[name], c.sees = own.whole[whole], own.parts[whole], own.numbers[whole], name
        self._sets |= dict.fromkeys((name, GAZE, FELT, *own.drawings), face)
        face._among = next(iter(self._places.values()))
        self._drawn[name] = face
        if face._collar is not None and isinstance(on, str) and (up := self.skeleton.parent.get(on)):
            face._stand_on(self._places[up], self._places[on])

    def _followed(self, via) -> str:
        joint = f"`figure[{via.name!r}].set_angle(v)`" if isinstance(via, Joint) else "a joint's `set_angle(v)`"
        return f"{joint}, a hand or a mark that is told to `reach(x.live.get_center())`"

    def _change(self) -> dict:
        them = {n: part._takes_to_change() for n, part in self._sets.items() if isinstance(part, Drawings)}
        return {n: long for n, long in them.items() if long == 0 or long is not None and self._is_a_figure()} | ({} if (face := self._looks()) is None else face._change())

    # The drawings of a part keep their own values.
    def _set_of(self, control) -> tuple:
        part = self._itself._sets.get(control[0]) if control[0] in (GAZE, FELT) or isinstance(control[1], tuple) and not (is_place(control[1]) or is_rest(control[1])) else None
        return part, None if part is None else (part._calls(control[0]), control[1])

    def _has(self, control) -> bool:
        part, own = self._set_of(control)
        return part is None and control[1] != "elbow" or part is not None and part._has(own)  # the word for it is a side for as long as the hand is there (`elbows`)

    def _value(self, control) -> ValueTracker:
        part, own = self._set_of(control)
        return super()._value(control) if part is None else part._value(own)

    def _all_said(self) -> dict:
        real = self._itself
        return real._said | {(n, c[1]): t for n, part in real._sets.items() for c, t in part._said.items() if c[0] == part._calls(n)}

    def _looks(self) -> Acting | None:
        return self._itself._sets.get(GAZE)

    def _whole_pose(self, says: dict) -> dict:
        c = self._controls
        for n in self._sets:
            if n in c.drawings and n not in c.rows and all((n, ("drawing", d)) in says for d in c.drawings[n][1:]):
                says[n, ("drawing", c.drawings[n][0])] = 1.0 - sum(says[n, ("drawing", d)] for d in c.drawings[n][1:])
        return says

    def _rest(self, name: str) -> tuple[float, float]:
        return self._marks[name].at if name in self._marks else self.skeleton.rest[name]

    def _add_bent(self, parts: Sequence[Mobject], on, round=None) -> None:
        if odd := next((h for m in parts for h in m.get_family() if isinstance(h, Posed) and (not isinstance(h, Drawings) or h._paths and h._keys is None)), None):
            raise ValueError(f"{odd!r} moves by itself and can't be bent besides: put it on a joint or a mark, which carries it whole" +
                             ("; drawings along a limb are bent toward one another by `marks=`" if isinstance(odd, Drawings) else ""))
        by_marks = [h for m in parts for h in m.get_family() if isinstance(h, Drawings) and h._keys is not None]
        if by_marks and not isinstance(on, str):
            raise ValueError(f"{by_marks[0]!r} is bent by marks of its own: put it on a joint, or along a chain")
        plain = [h for m in parts for h in m.get_family() if isinstance(h, Limb) and not len(h._pts)]
        if plain and not isinstance(on, str):
            raise ValueError(f"{plain[0]!r} bends along a chain, not by marks: on= one of {_list(self.skeleton.chains)}")
        super().add(*(m for m in parts if self._within(m) is None))
        for h in plain:  # it lies on the bones as they were drawn, wherever the figure is by now
            h._along(Chain([self._rest(j) for j in self._along(on)], across=np.max(h.limb_width) / 2), *map_of(h, self))
        theirs = {id(p[0]) for d in by_marks for p in d._paths}
        paths = self._as_drawn([h for m in parts for h in outlines(m) if id(h) not in theirs])
        if not isinstance(on, str):
            how = self._by_marks(on)
            self._laid.setdefault((on, None), _Laid(how, None, [], [])).paths.extend(paths)
            self._bend(paths, how)
        else:
            sets = []
            for d in by_marks:
                A, b = map_of(d, self)
                sets.append((d, tuple(o for _, o in self._drawn_so((h, verbs, pts @ A.T + b, A @ M, A @ t + b, widths) for h, _, verbs, pts, M, t, widths in d._paths))))
            self._lay(on, round, paths, sets)
        self._build = None
        if self._falls or self._hangs or self._stands_on():
            self._unsettled = True

    def _as_drawn(self, outlines: Sequence[Mobject]) -> list[tuple]:
        """Each path with how it lies on the figure as it is seen now."""
        them = [(h, *outline_of(h), *map_of(h, self)) for h in outlines]
        return self._drawn_so((h, verbs, points @ M.T + t, M, t, h.node.widths) for h, verbs, points, M, t in them)

    def _drawn_so(self, them: Iterable[tuple]) -> list[tuple]:
        """Each path with how it was drawn, `(it, its verbs, its points in the figure's coordinates, the map to these from its own, its stroke's widths)`."""
        size = self._size()
        return [(h, _Drawn(verbs, points, M, t, widths, edge_of(h, M, t), half_stroke(h, widths) / size, isinstance(h, Limb))) for h, verbs, points, M, t, widths in them]

    def _bends_in(self, parts: Sequence[Mobject], on, round, st, own) -> tuple:
        """Has drawings that the figure has already bend from a stance, in a way of their own: the way, and each path with how it was drawn and its outline."""
        paths = self._as_drawn([h for m in parts for h in outlines(m)])
        self._bend(paths, how := self._way_in(paths, on, round, st, own))
        return how, [(h, d, shape) for (h, d), shape in zip(paths, self._last_shapes)], {}

    def _way_in(self, paths: Sequence[tuple], on, round, st, own) -> tuple:
        """The way in which what is drawn in a stance bends from there; `paths`: what of it is so."""
        if isinstance(on, str) and on in self._places:
            way, node, turned = OnJoint(st.rest[on]), self._places[on].node, st.turn.get(on, 0.0)
            moves = way.moves((node.read("translation", 0), node.read("translation", 1), node.read("angle") - turned))
            how = self._new_way(on, way, moves, set(), st=st)
            self._moved_by[how] = (on,), None, turned
            return how
        if isinstance(on, str):
            return self._lay(on, round, paths, (), st, id(own))
        how = self._by_marks(on, st)
        if st.name is None:  # its body may come to bow (`_fit_ways`)
            self._laid[on, None, None, id(own)] = _Laid(how, None, [*paths], [], st)
        return how

    def _size(self) -> float:
        """How large the figure stands at this line, 1 where that follows a value."""
        own = [fold(v) for v in linear_of(self.node)[:2, :2].flat]
        if any(isinstance(v, X.Expr) for v in own):
            return 1.0
        a, b, c, d = map(float, own)
        return abs(a * d - b * c) ** .5 or 1.0

    def _bend(self, paths: Sequence[tuple], how: tuple, put=setattr) -> None:
        """Has outlines bend by a way that the figure keeps."""
        way, values = self._columns[how]
        columns = [(v.node.read("value", 0), v.node.read("value", 1)) for v in values]
        shapes = bendables([(d.verbs, d.points) for _, d in paths], way, moves=None if isinstance(way, Marks) else _poses(way), tolerance=self._tolerance)
        there = set(map(id, self._bending))
        for (h, d), shape in zip(paths, shapes):
            again = h._bent is not None
            bend(h, Bent(self, how, d.M, d.t), shape, shape.weights, columns, put=put)
            if again and d.widths is not None:
                put(h.node, "widths", widths_cut(d.verbs, d.points, d.widths, shape))
            if id(h) not in there:
                self._bending.append(h)
        self._last_shapes = shapes

    def _lay(self, chain: str, round, paths: Sequence[tuple], sets: Sequence[tuple], st=None, own=None) -> tuple:
        """Lays outlines along a chain. **All that lies on one bends in one way**, or a lace would slide on its shoe: a way that does for all, and where
        one comes that needs more, farther across, past the last joint, the others are bent by that way too. `st`: the stance it was drawn in; `own`: whose alone
        the way is, which is then left to bend them. Gives the way."""
        names, rest = self._to_foot(self._along(chain), st), self._rest if st is None else st.rest.__getitem__
        if np.size(round) not in (1, len(names) - 2):
            raise ValueError(f"round: what lies on {chain!r} bends at {_list(names[1:-1])}: give one number, or {len(names) - 2} of them")
        asked = None if round is None else tuple(np.broadcast_to(np.asarray(round, float), (len(names) - 2,)).tolist())
        drawn, had = [d for _, d in paths] + [d for _, of in sets for d in of], self._laid.get(key := (chain, asked) if own is None else (chain, asked, st.name, own))
        takes = _Takes.of(Chain([rest(j) for j in names], round=round), names, drawn, chain.startswith(SIDES) or st is not None and names[-1].startswith(SIDES), len(names) < len(self._along(chain)))
        before, all_sets = ([], sets) if had is None else (had.paths, [*had.sets, *sets])
        if had is None or not had.takes.does(takes):
            takes = takes if had is None else had.takes.and_(takes)
            turned = 0.0 if st is None else st.turn.get(names[-1], 0.0)
            way, moves, tip = self._way_along(names, asked, takes, rest, turned)
            how = self._new_way(chain, way, moves, self._of_way(chain), None if had is None else had.how, st)
            self._moved_by[how] = names, tip, turned
            before = [] if had is None else self._still(had)
            self._bend(before, how, put=write)
            sets = all_sets
        else:
            how, takes = had.how, had.takes
        self._laid[key], self._build = _Laid(how, takes, [*before, *paths], all_sets, st), None
        if own is None:
            self._bend(paths, how)
        for d, _ in sets:
            d._on_limb(self, how, names[1:])
        return how

    def _still(self, laid: "_Laid") -> list[tuple]:
        """The paths laid so that still bend by that."""
        return [(h, d) for h, d in laid.paths if h._bent is not None and h._bent.how == laid.how and h._bent.by() is self]

    def _way_along(self, names: Sequence[str], asked, takes: "_Takes", rest, turned: float = 0.0, keeps: bool = False) -> tuple:
        """The way to bend about joints that are drawn at `rest(name)`, what hangs from the last one `turned`, for what takes so much, its values, and how far past
        the last joint it goes on. `keeps`: as a body keeps its volume."""
        if self._strands and (strand := self._draped(names)) is not None:
            return *self._ribbon(strand, max(*takes.across, 1e-6), strand.front), None
        rest = [rest(j) for j in names]
        nodes = [self._places[j].node for j in names]
        at, tip, across = [(n.read("translation", 0), n.read("translation", 1)) for n in nodes], None, takes.across
        if takes.past:  # a limb's drawing goes on past its last joint, a foot's past where the toes begin: they bend there
            last = np.subtract(rest[-1], rest[-2])
            tip = tuple((last * takes.past / np.hypot(*last)).tolist())
            rest.append((rest[-1][0] + tip[0], rest[-1][1] + tip[1]))
            asked = None if asked is None else (*asked, .8 * min(takes.past, float(np.hypot(*last))))
            angle = nodes[-1].read("angle") - turned if turned else nodes[-1].read("angle")
            (x, y), c, s = at[-1], X.cos(angle), X.sin(angle)
            at.append((x + tip[0] * c - tip[1] * s, y + tip[0] * s + tip[1] * c))
        else:
            across = across[:len(rest) - 2]
        volume = np.interp(np.arange(len(rest)), np.arange(len(VOLUME)), VOLUME) if keeps else .5
        way = Chain(rest, round=asked, across=across, hinges=[k for k in takes.hinges if k < len(rest) - 1], edges=takes.edges[:len(across)], volume=volume)
        return way, way.moves(at), tip

    def _by_marks(self, names: tuple[str, ...], st=None) -> tuple:
        if st is not None and st.view is not None and sum(n in st.told for n in names) >= 2:  # what is hidden from there bends nothing that is drawn there
            names = tuple(n for n in names if n in st.told)
        if st is None and names in self._on_marks:
            return self._on_marks[names]
        how = self._new_way(names, *self._way_through(names, st), st=st)
        self._moved_by[how] = names, None, 0.0
        if st is None:
            self._on_marks[names] = how
        return how

    def _way_through(self, names: tuple[str, ...], st=None) -> tuple:
        """The way to bend by marks, its values, and what of the body it goes by."""
        rest = self._rest if st is None else st.rest.__getitem__
        s, way, nodes = self.skeleton, Marks({n: rest(n) for n in names}), [self._places[n].node for n in names]
        moves = [(n.read("translation", 0) - float(x), n.read("translation", 1) - float(y)) for n, (x, y) in zip(nodes, way.rest)]
        body = {n for n in names if self._on_body({*(self._marks[n].by if n in self._marks else (n,))})} if st is None or st.view is None else set()
        if body:  # what the body does there is in where a mark is, and a drawing goes through its marks
            limbs = s.limbs()
            for i, n in enumerate(names):
                if n in self._marks or n in limbs:
                    moves[i] = tuple(v - by for v, by in zip(moves[i], self._body_goes(rest(n), st)))
        return way, moves, {*s.carriers} if body else set()

    def _on_body(self, joints: set[str]) -> bool:
        """Whether what goes with these joints lies on the body that carries the limbs, and on none of them."""
        return self._trunk is not None and bool(joints & {*self.skeleton.carriers}) and not joints & self.skeleton.limbs()

    def _body_values(self, st=None) -> tuple:
        """The values by which its body goes with the limbs it carries; in the drawings of a stance, on from where they have the limbs already."""
        if not self._goes_by:
            self._goes_by, self._unsettled = tuple(self._own(Pair(0.0, 0.0)) for _ in self._trunk.names), True
        if st is None or not np.any(self._body_in(st.name)):
            return self._goes_by
        if st.name not in self._goes_on_by:
            self._goes_on_by[st.name], self._unsettled = tuple(self._own(Pair(0.0, 0.0)) for _ in self._body_in(st.name)), True
        return self._goes_on_by[st.name]

    def _body_ids(self) -> set[int]:
        """The ids of those values, which all that is drawn on the body shares."""
        return {id(v) for of in (self._goes_by, *self._goes_on_by.values()) for v in of}

    def _body_goes(self, at, st=None) -> tuple:
        """How far the drawing of its body goes with the limbs at a place of it, as it was drawn, in a stance or as the figure was made."""
        x = y = 0.0
        if (trunk := self._trunk_in(st)) is None:
            return x, y
        for w, v in zip(trunk.weights([at])[0].tolist(), self._body_values(st)):
            if abs(w) > 1e-9:
                x, y = x + w * v.node.read("value", 0), y + w * v.node.read("value", 1)
        return x, y

    def _new_way(self, on, way, moves, joints: set[str], how: tuple | None = None, st=None) -> tuple:
        """Keeps a way of bending with its values, under a name; `how`: in the place of the one it had. `joints`: what it goes by. A drawing of the
        body goes besides with the limbs that the body carries (`trunk.Trunk`)."""
        if how is not None:
            falls, body = self._falls.pop(how, None), self._body_ids()
            self._drop([v for v in self._columns[how][1] if id(v) not in body] + ([] if falls is None else [*falls.trackers]))
        how, values = how or (on, sum(h[0] == on for h in self._columns)), [self._own(Pair(x, y)) for x, y in moves]
        trunk = self._trunk_in(st) if self._on_body(joints) else None
        if trunk is not None:
            way, values = Added(way, trunk), [*values, *self._body_values(st)[:len(trunk)]]
        self._columns[how], self._fitted[how] = (way, values), _Made(None, trunk.bowed if trunk is not None else None, False)
        return how

    def _set_way(self, how: tuple, way, values: list) -> None:
        """Keeps a way of bending under a name; the values of the one that had it are gone, those that no way goes by any more."""
        had = self._columns[how][1] if how in self._columns else ()
        self._columns[how] = way, values
        if had:
            used = {id(v) for _, of in self._columns.values() for v in of} | self._body_ids()
            self._drop([v for v in had if id(v) not in used])

    def _drop(self, values: Sequence[ValueTracker]) -> None:
        gone = {id(v) for v in values}
        self.trackers = tuple(t for t in self.trackers if id(t) not in gone)

    # -- what follows from all of it together ---------------------------------------------
    def _stands_on(self) -> tuple:
        """Its legs, if it is upright and stands on them; a bust, whose lowest limbs are its arms, on none."""
        s = self.skeleton
        if s.back is None or not self._stands_alive() or isinstance(self.limbs, Legs) or s.carries and self._trunk is None:
            return ()
        legs, (x, y), (a, b) = self.limbs.legs, s.rest[s.root], s.rest[s.chains[s.back][-1]]
        if self._trunk is None and abs(a - x) > .7 * math.hypot(a - x, b - y) or any(leg[1].split()[-1] == "elbow" for leg in legs):
            return ()
        return legs if all(s.rest[leg[2]][1] < y - .4 * self.limbs.leg for leg in legs) else ()

    def _may_hang(self, chain: str, how: Hang) -> None:
        """Raises where what lies on a chain can't hang so."""
        names = self._along(chain)
        if how.below not in (None, names[0], names[-1]):
            raise ValueError(f"hangs: below={how.below!r} is no end of {chain!r}: what lies past {_list((names[0], names[-1]))} hangs")
        self._lies_on(how)

    def _lies_on(self, how: Hang) -> tuple:
        """The limbs on which what hangs so lies."""
        if how.on is None:
            return self._stands_on()
        return tuple(self.skeleton.limb(c) for name in ((how.on,) if isinstance(how.on, str) else how.on) for c in self._sided(name))

    def _built(self) -> "_Build":
        """What follows from all that lies on the figure and all that has been said of it, whatever came first: which of its drawings hang, from where and on what, and how far its
        soles are under its feet. **Each drawing hangs by its own rest**: what was drawn in one stance hangs together, on the legs as they are there."""
        s, legs, cloths, stood = self.skeleton, self._stands_on(), {}, {}
        for (on, *_), laid in self._laid.items():
            if isinstance(on, str):
                stood.setdefault(_name(laid.elsewhere), (laid.elsewhere, {}))[1].setdefault(on, []).append(laid)
        for st, chains in stood.values():
            while chains:
                chain = next((c for c in reversed(self._hangs) if c in chains), next(iter(chains)))
                names, how = self._along(chain), self._hangs.get(chain)
                # What lies on a stretch of the back hangs with the rest that does from there.
                beside = [c for c in chains if self._along(c)[:2] == names[:2]] if how is None or how.below != names[-1] else [chain]
                laid = [l for c in beside for l in chains.pop(c)]
                if how is None and legs and names[:2] == s.along(s.back)[:2]:
                    how = Hang()
                if how is not None and how.much and (cloth := self._cloth(names, how, [d for l in laid for d in l.drawn(self)], st)) is not None:
                    cloths |= {l.how: cloth for l in laid}
        soles = []
        for leg in legs if cloths else ():
            foot = s.rest[leg[2]][1]
            drawn = min((d.low for (c, *_), l in self._laid.items() if isinstance(c, str) and l.elsewhere is None and leg[2] in (self._lines.get(c) or s.chains[c]) for d in l.drawn(self)), default=math.inf)
            soles.append(foot - drawn if drawn < foot else (self._sole or sole_of(self.limbs.leg)).ankle)
        return _Build(cloths, tuple(soles))

    def _cloth(self, names: Sequence[str], how: Hang, drawn: Sequence["_Drawn"], st: Stance | None = None) -> "_Cloth | None":
        """How what is `drawn` along these joints, in a stance or as the figure was made, hangs there; None where it doesn't go far enough past the one it would hang from, or where that
        is turned over in the drawing: of one that lies or is bent double nothing tells what of it is below the hips by its weight."""
        s, on = self._as_in(st), self._lies_on(how)
        at = names[0] if how.below is None else how.below
        by = names[1] if at == names[0] else at
        up, stood = s.bone(by), self.skeleton.bone(by)
        place, long = s.rest[at], math.hypot(*up)
        if st is not None and up[0] * stood[0] + up[1] * stood[1] < UPRIGHT * long * math.hypot(*stood):
            return None
        if at == names[0] and on and at in _up_from(s, on[0][0]):  # from where the legs begin
            place = place[0], sum(s.rest[leg[0]][1] for leg in on) / len(on)
            long = max(long, s.rest[at][1] + up[1] - place[1])
        thighs = [math.hypot(*s.bone(leg[1])) for leg in on]
        thigh = thighs[0] if on else long
        hem = Hem.of([d.along.reshape(-1, AT, 2) for d in drawn if d.edge is None], place, max(RISE * long, LOW * thigh), [d.edge for d in drawn if d.edge is not None])
        if hem is None or hem.deep <= max(how.reach * thigh, 1e-6):
            return None
        knee = place[1] - sum(s.rest[leg[1]][1] for leg in on) / len(on) if on else 0.0
        if not 0 < knee < hem.deep - (SHIN * math.hypot(*s.bone(on[0][2])) if on else 0.0):
            knee = None
        slow = math.sqrt(max(sum(thighs) / len(thighs) if on else hem.deep, 1e-9) * 1.4 / hem.deep)
        return _Cloth(how, tuple(map(float, place)), hem, knee, on, tuple(self._thick(leg, st) for leg in on), by, min(max(slow, .8), 1.8), st)

    def _thick(self, leg: tuple, st: Stance | None = None) -> float:
        """How far to one side a limb goes along its first bone, by all that is drawn on it: in a stance, or where nothing is there, as the figure was made."""
        s, wide = self._as_in(st), 0.0
        for there in (None,) if st is None else (st, None):
            if wide:
                break
            rest = self._rest if there is None else there.rest.__getitem__
            for (on, asked, *_), laid in self._laid.items():
                if not isinstance(on, str) or _name(laid.elsewhere) != _name(there) or (names := self._to_foot(self._along(on), there))[1:2] != leg[1:2]:
                    continue
                chain = Chain([rest(j) for j in names], round=asked)
                for d in laid.drawn(self):
                    along, across = chain.place(d.along)
                    wide = max(wide, float((np.abs(across) + d.stroke)[(along >= 0) & (along <= chain.start[1])].max(initial=0.0)))
        long = sum(math.hypot(*s.bone(j)) for j in leg[1:])
        return min(max(THICK * long, wide), .2 * long)

    def _gives_way(self) -> bool:
        """Whether its body is one that can bow: upright, on legs, and not told to be stiff."""
        return bool(self._trunk is not None and self._trunk.bows and self.gives and self._stands_on())

    def _bears(self) -> tuple:
        """What can carry its body: of each hand that is on something, what of that isn't the figure itself, the plain place, the points and the goals it has been told to reach for; and
        the feet that aren't on it. A hand on the belt carries nothing, nor does one on what the other hand holds; and where the belt is goes by how the body bows."""
        if not self._hands and not any(is_place(c[1]) for c in self._said):
            return (), tuple(leg[2] for leg in self.limbs.legs)
        s = self.skeleton
        mine = [*(self._places[n].node for n in (*s.limbs(), *(n for n, m in self._marks.items() if self._on_body({*m.by})))), *(t.node for t in self._goes_by)]

        def holds(end: str) -> tuple:
            said = {c[1]: t.node.base("value")[0] for c, t in self._said.items() if c[0] == end}
            plain, points = [said[w] for w in ("at x", "at y") if w in said], [w[1] for w in said if isinstance(w, tuple) and w[0] == "on"]
            free = tuple(p for p in points if not isinstance(p, str) and not goes_by(p.point, mine))
            goals = tuple(there is None or not goes_by(there, mine) for there, _, _ in self._hands.get(end, (None, ()))[1])
            return bool(plain) and not goes_by(plain, mine), free, goals, goes_by(plain, mine) or len(free) < len(points) or not all(goals)

        of = {limb[2]: holds(limb[2]) for limb in (*self.limbs.arms, *self.limbs.legs)}
        hands = tuple((end, plain, free, goals) for _, _, end in self.limbs.arms for plain, free, goals, _ in [of[end]] if plain or free or any(goals))
        return hands, tuple(end for _, _, end in self.limbs.legs if not of[end][3])

    def _fit_ways(self) -> None:
        """Brings the ways its drawings bend by into line with the figure as it now is. What hangs has its threads; a body that something can bow, hands that carry it or somebody who
        presses it, has a value for that; and of one that is pressed or drawn out the belly keeps its volume. Where there is none of it nothing is added.
        A drawing of another stance hangs besides, by its own rest, and has the back as it was drawn there; what goes toward it goes by that (`staging.Stages._join`)."""
        if self._build is None:
            self._build = self._built()
        gives, stretched = self._gives_way(), {c[0] for c in self._said if c[1] == "stretch"}
        self._holds = self._bears() if gives else ((), ())
        if gives and not self._trunk.bowed and (all(self._holds) or self.skeleton.profile and stretched & self._trunk.spine.keys()):
            self._trunk = self._trunk.bowing()
            if self._goes_by:
                self._goes_by = *self._goes_by, self._own(Pair(0.0, 0.0))
        changed = set()
        for (on, asked, *_), laid in [*self._laid.items()]:
            how, had, st, elsewhere = laid.how, self._fitted[laid.how], laid.st, laid.elsewhere is not None
            names = self._to_foot(self._along(on), st) if isinstance(on, str) else on
            body = had.bowed is not None
            made = _Made(self._build.cloths.get(how), (had.bowed if elsewhere else self._trunk.bowed) if body else None,
                         not elsewhere and isinstance(on, str) and body and gives and not stretched.isdisjoint(names[1:]))
            if made == had:
                continue
            rest, turned = (self._rest, 0.0) if st is None else (st.rest.__getitem__, st.turn.get(names[-1], 0.0))
            way, moves = self._way_along(names, asked, laid.takes, rest, turned, keeps=made.keeps)[:2] if isinstance(on, str) else self._way_through(names, st)[:2]
            values = self._columns[how][1][:len(moves)]
            for v, by in zip(values, moves):
                write(v.node, "value", by)
            if body:
                trunk = self._trunk_in(st)
                way, values = Added(way, trunk), [*values, *self._body_values(st)[:len(trunk)]]
            if made.cloth != had.cloth:
                if (falls := self._falls.pop(how, None)) is not None:
                    self._drop(falls.trackers)
                if made.cloth is not None:
                    self._falls[how] = made.cloth.falling(self._as_in(st), self._own)
            if (falls := self._falls.get(how)) is not None:
                way, values = Added(way, falls.threads), [*values, *falls.values]
            self._columns[how], self._fitted[how], self._unsettled = (way, values), made, False
            self._bend(self._still(laid), how, put=write)
            for d, _ in laid.sets:
                d._on_limb(self, how, names[1:])
            if st is not None:
                changed.add(how)
        if changed:
            self._bend_anew(changed)
            self._unsettled = False

    def _ground(self):
        """How high the ground is that it stands on: under the soles as it was drawn, or, where a walk has gone up and down, under the lower of its feet as the walk has them; or
        under a foot that a pose puts lower. One that a pose holds up in the air stands on nothing."""
        read, out = lambda n: self._steps[n].node.read("value", 0) if n in self._steps else 0.0, None  # noqa: E731
        hills = any(w._ground is not None for w in self._walks)
        for side, leg, sole in zip(SIDES, self.limbs.legs, self._build.soles):
            foot = self.skeleton.rest[leg[2]][1] + (read(f"{side} foot y") if hills else 0.0)
            for y in (foot, self._places[leg[2]].node.read("translation", 1)):
                out = y - sole if out is None else X.minimum(out, y - sole)
        return out

    def _lies(self, how) -> tuple:
        return ("behind", how[0]) if how in self._behind_how else how[0], how

    def _sheet(self, how) -> Sheet:
        way, values = self._columns[how]
        values = [(v.node.read("value", 0), v.node.read("value", 1)) for v in values]
        own = way
        while isinstance(own, (Joined, Under, Added)):
            own = own.first if isinstance(own, Added) else own.own
        if isinstance(own, Chain):  # a forearm over its own upper arm
            return Sheet(way, values, _poses(way), lambda p: own.place(p)[0])
        return Sheet(way, values, _poses(way))

    def _posed(self, how, points: np.ndarray, path) -> np.ndarray:
        """Where places of a part that bends are, at this line of the script."""
        self._settle()
        way, values = self._columns[how]
        moves = now([v for t in values for v in t.node.base("value")], f"where {path!r} is").reshape(-1, 2)
        return points + way.weights(points) @ moves

    def _moved(self, path) -> np.ndarray:
        """By the columns that draw it: a place doesn't say which of several drawings in one it is of (`Mixture`)."""
        return path._bent.goes(path)

    # -- its pose ------------------------------------------------------------------------
    def pose(self, says: Mapping | str | None = None, beside: Mapping | None = None, /, **more) -> Pose:
        """A pose: `{"right elbow": angle}` turns what hangs from a joint, a chain's name bends the chain by so much in all,
        `{"back": {"stretch": .7}}` makes its bones that long. It names only what it moves. `"sit"` is how it stands in the drawings called so (`drawn`),
        and `pose("sit", {"back": {"stretch": .8}, "head": .2})` that, squashed, and its head turned by so much from there."""
        return super().pose(says, beside, **more)

    # -- the expressions -----------------------------------------------------------------
    def _hand_over(self) -> None:
        real = self._itself
        if not real._unsettled and real._gives_way() and real._holds != real._bears():
            real._unsettled = True  # what it holds has come to go by the figure since, or no longer does
        super()._hand_over()

    def _settle(self) -> None:
        self._itself._as_edited()
        super()._settle()
        self._settles_others()
        for f in {c[1][1].of.rig._itself for c in self._itself._said if c[1][0] == "round" and isinstance(getattr(c[1][1], "of", None), Joint)}:
            if f._unsettled:  # whose hand or wrist it has hold of; of two who are joined neither comes here twice
                f._settle()

    def _write_out(self) -> None:
        """The joints follow what has been said of the figure so far."""
        self._fit_ways()
        stage, s = self._stage(), self.skeleton

        landing, hung, moves = {j: name for name in self._lands for j in s.along(name)[1:]}, {}, self._moves()
        shift = s.shifts(moves) if landing else {}

        def loose(j, i, how):
            def turned(up, lies):
                nodes = [t.node for t in self._swings[j]]
                turn, writes = bone(nodes, i, s.bone(j), (up.x, up.y), up.turn, how, stage, lies, put=write)
                if j in landing:
                    posed = 0.0
                    if landing.get(p := s.parent[j]) == landing[j]:  # a pose of the joint before it turns this bone on that one
                        posed = s.side[p] * moves.turn.get(p, 0.0)
                    x, y = shift.get(j, (0.0, 0.0))
                    shape = moves.stretch.get(j, 1.0), s.side[j] * x, y, posed
                    as_drawn = all(isinstance(v, (int, float)) and v == own for v, own in zip(shape, (1.0, 0.0, 0.0)))
                    hung.setdefault(landing[j], []).append((s.bone(j), up, lies + posed, nodes, (i, how), None if as_drawn else shape))
                    return turn
                stepped = Stepped(writes)
                for n in nodes:
                    n._stepped = stepped
                return turn

            return turned

        out_by: dict[str, tuple] = {}

        def keep(kind, name, v):
            if all(isinstance(fold(x), float) for x in v):
                v = tuple(map(fold, v))
            node = self._places[name].node
            if kind == "moved":
                out_by[name] = v
                return v
            if kind == "aims":
                if name in self._aims:
                    write(self._aims[name].node, "value", (v[0], 0.0))
                return v
            if self._strands and (hung := self._strand_joint(name)) is not None:
                return self._keeps_hung(hung, kind, v)
            if kind == "place":
                if name in self._loose:
                    v = self._gives(name, v, node.read("angle"))
                write(node, "translation", (*v, 0.0))
                return node.read("translation", 0), node.read("translation", 1)
            write(node, "angle", v[0])
            return (node.read("angle"),)

        def flat(kind, name, v):
            """Where a joint is in the plane in which the figure is posed, of one that is seen from other sides."""
            if kind in ("moved", "aims"):
                return keep(kind, name, v)
            node, n = self._flat[name][kind == "turn"].node, len(v)
            write(node, "value", (*v, 0.0)[:2])
            return tuple(node.read("value", i) for i in range(n))

        placed = s.placed(moves, keep=keep if self._views is None else flat, loose={j: loose(j, *how) for j, how in self._loose.items()})
        aside, stands = lambda j: 1.0, placed
        if self._views is not None:
            placed, aside = self._seen_from(stands, moves, keep), self._sideways
        for name, bones in hung.items():
            on, ground, lands = self._lands[name]
            its, ups, lies, nodes, springs, shapes = map(list, zip(*bones))
            chain = Hung(name, its, (ups[0].x, ups[0].y), ups[0].turn, moves.turn.get(s.along(name)[0], 0.0), lies, nodes, springs, shapes, functools.partial(self._wide, name, len(its)))
            stepped = Stepped(steps_of(chain, stage, tuple(self.node.read_world(i) for i in (0, 1, 4, 5)), functools.partial(self._lain_on, name, on), functools.partial(self._floor, ground), lands))
            for t in (n for three in nodes for n in three):
                t._stepped = stepped
        if self._goes_by:
            sides = [aside(self._trunk.pairs[n].on if n else s.carriers[-1]) for n, _ in self._trunk.names]
            for t, seen, (x, y) in zip(self._goes_by, sides, self._trunk.taken(moves, out_by, stands, bow=self._bows(moves, stands))):
                write(t.node, "value", (x if self._views is None else seen * x, y))
            for name, values in self._goes_on_by.items():
                for t, v, seen, (n, _), (x, y) in zip(values, self._goes_by, sides, self._trunk.names, self._body_in(name).tolist()):
                    a = stands[self._trunk.pairs[n].on].turn
                    c, k = X.cos(a), X.sin(a)
                    there = c * x - k * y, k * x + c * y
                    write(t.node, "value", tuple(v.node.read("value", i) - (there[i] if i or self._views is None else seen * there[i]) for i in (0, 1)))
        for n, m in self._marks.items():
            placed[n] = Placed(*keep("place", n, self._mark_at(n, m, placed, stage, stands, aside)), 0.0)
        self._write_stances(moves)
        for how, falls in self._falls.items():
            way, values = self._columns[how]
            values = [(v.node.read("value", 0), v.node.read("value", 1)) for v in values[:len(way.first)]]

            def base(places, way=way.first, values=values) -> list[tuple]:
                return [tuple(sum((float(w) * v[c] for w, v in zip(row, values) if abs(w) > 1e-9), float(p[c])) for c in (0, 1)) for p, row in zip(np.asarray(places, float), way.weights(places))]

            ground, drawn = None, self._as_in(self._fitted[how].cloth.st)
            if falls.legs.joints and (soles := self._build.soles):  # what was drawn to lie on it farther down does so wherever that is
                lies = min(float(falls.threads.rest[:, :, 1].min()) - min(drawn.rest[leg[2]][1] - sole for leg, sole in zip(self.limbs.legs, soles)), 0.0)
                ground = self._ground() + lies if lies else self._ground()
            at = falls.bone
            (x, y), a, b = drawn.bone(at), placed[self.skeleton.parent[at]], placed[at]
            dx, dy = b.x - a.x, b.y - a.y
            bow = None
            if isinstance(way.first, Added) and way.first.second.bowed:
                b = self._goes_by[-1].node
                bow = (b.read("value", 0), b.read("value", 1)), lambda places, trunk=way.first.second: trunk.weights(places)[:, -1]
            falls.fall(base, X.arctan2(x * dy - y * dx, x * dx + y * dy), a.y, placed, ground, stage, write, bow)
        self._write_strands(stage)

    def _carried(self, placed: Mapping[str, Placed]):
        """What carries it, where it isn't its feet alone: how much of its weight hangs on its hands, 0 to 1, below 0 where it does so to the side of negative x. It
        is as much as its middle is farther out than its feet, against how high up the hands hold."""
        hands, feet = self._holds
        if not hands or not feet:
            return 0.0
        feet, (low, high) = [placed[n] for n in feet], (placed[j] for j in self._trunk.bows)
        middle, stands, floor = (low.x + high.x) / 2, sum(f.x for f in feet) / len(feet), sum(f.y for f in feet) / len(feet)
        apart = abs(feet[0].x - feet[-1].x) / 2 + (self._sole or sole_of(self.limbs.leg)).ball
        off = middle - stands
        out = X.maximum(X.sqrt(off * off + 1e-9) - apart, 0.0)
        bears = 0.0
        for hand in hands:
            bears = X.maximum(bears, sum(much * out / X.maximum(y - floor, .4 * self.limbs.leg) for much, y in self._held_up(*hand)))
        return X.sign(off) * _smooth(bears / HANGS)

    def _held_up(self, end: str, plain: bool, points: tuple, goals: tuple) -> list[tuple]:
        """By how much a hand is on each thing that carries it, and how high that is (`_bears`)."""
        read, out = lambda *c: self._said[c].node.read("value", 0) if c in self._said else 0.0, []  # noqa: E731
        told, there = (self._hands[end][0].node.read("value", 0), self._goals(end)) if end in self._hands else (0.0, [])
        for k, (free, (to, share)) in enumerate(zip(goals, there)):  # each over those before it, and all over where poses have it
            out = [(much * (1 - share), y) for much, y in out]
            if free:
                out.append((told * share if k else told, to[1]))
        if (end, "reach") in self._said:
            poses = read(end, "reach") * (1 - told)
            on = [c[1][1] for c in self._said if c[0] == end and isinstance(c[1], tuple) and c[1][0] == "on"]
            if plain:
                out.append((poses * (1.0 - sum(read(end, ("on", p)) for p in on)), self._inwards((read(end, "at x"), read(end, "at y")), captured=False, live=True)[1]))
            for p in points:
                x, y = p.point
                out.append((poses * read(end, ("on", p)), self._inwards((x + read(end, ("by x", p)), y + read(end, ("by y", p))), captured=False)[1]))
        return out

    def _bows(self, moves: Moves, placed: Mapping[str, Placed]) -> tuple:
        """How far the middle of its body goes out of the line from its hips to its shoulders: down and out where its hands carry it, as anything does that hangs
        between two holds, and back where it is pressed together."""
        t = self._trunk
        if not t.bowed or not self.gives:
            return 0.0, 0.0
        low, high = (placed[j] for j in t.bows)
        x, y = high.x - low.x, high.y - low.y
        much = self._carried(placed)
        if self.skeleton.profile:
            much = much - self.skeleton.profile * PRESSED * t.pressed(moves.stretch)
        if not isinstance(much, X.Expr) and not much:
            return 0.0, 0.0
        much = self.gives * BOWS * X.tanh(much)
        return much * y, -much * x

    def _stage(self) -> Stage:
        """Where the figure's coordinates are in the scene, whose air and whose down what is loose on it feels."""
        a, b, c, d, x, y = (self.node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
        det = a * d - b * c
        size = X.where(abs(det) > 1e-12, det, 1.0)
        return Stage(lambda p, q: (a * p + c * q + x, b * p + d * q + y), lambda p, q: ((d * p - c * q) / size, (a * q - b * p) / size),
                     X.where(det < 0, -1.0, 1.0) * X.arctan2(-c, d))

    def _mark_at(self, name: str, m: "_Hung", placed: Mapping[str, Placed], stage: Stage, stands: Mapping[str, Placed], aside: Callable) -> tuple:
        """Where a mark is: with what it is on, moved in it as the pose says, on what it reaches for, and after all that if it is loose. `stands`: how the figure
        stands in the plane in which it is posed, of which so much is seen `aside`."""
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        ox, oy = (read(self._said[name, k]) if (name, k) in self._said else 0.0 for k in "xy")
        ox, oy = (v + by if isinstance(by, X.Expr) or by else v for v, by in zip((ox, oy), self._off_there(name)))
        x, y = self._by_stances("off", name, True, () if self._views is None else self._frame_of(self._joint_under(name)))
        for on, share in m.by.items():
            in_picture = on in placed and (self._goes_by_told(on) or self._is_whole(on))  # a hand that is at a place, or that is drawn whole, is turned as it is seen
            j, turn, (rx, ry) = placed[on], stands[on].turn if on in stands and not in_picture else placed[on].turn, self._rest(on)
            dx, dy, c, s = m.at[0] - rx + ox, m.at[1] - ry + oy, _cos(turn, X), _sin(turn, X)
            seen = 1.0 if self._views is None else self._shown(self._joint_under(on))
            if in_picture:
                dx = seen * dx
            along = j.x + c * dx - s * dy if self._views is None or in_picture else j.x + seen * (c * dx - s * dy)
            x, y = x + share * along, y + share * (j.y + s * dx + c * dy)
        if self._on_body({*m.by}):
            x, y = (v + by for v, by in zip((x, y), self._body_goes(m.at)))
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
        return self._gives(name, (x + dx * k, y + dy * k), placed[max(m.by, key=m.by.get)].turn)

    def _moves(self) -> Moves:
        """All that is said of the figure: its pose, a walk's numbers on it, and what its hands and feet reach for."""
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        s, posed = self.skeleton, {c: read(v) for c, v in self._said.items() if c[0] in self.skeleton.rest and not is_rest(c[1])}
        pose, own, row = Moves.said(posed), Moves(), None
        told = self._directed()
        if self._steps or (self.alive or told) and self._stands_alive():
            limbs = self.limbs
            if (self.alive or told) and self._breath is None:
                self._breath = tuple(self._own(by_itself(v, 0.0)) for v in (X.time(), self.alive or 1.0))
            clock, much, full = self._breathes(*self._breath) if told else (*(map(read, self._breath) if self.alive else (None, 0.0)), None)
            row = limbs.still() | {n: read(v) for n, v in self._steps.items()}
            own = limbs.said(row, alive=clock, much=much)
            if full is not None and limbs.back:
                own = own + filled(s, full, back=limbs.back, arms=limbs.arm_chains)
        if (face := self._looks()) is not None and self._stands_alive() and self.limbs.back and (felt := face._felt()):
            own = own + felt_by(s, felt, back=self.limbs.back, arms=self.limbs.arm_chains)
        if self.alive and self._stands_alive() and self.limbs.back and self.limbs.arm_chains:
            own = own + answer(self.skeleton, (pose + own).turn, back=self.limbs.back, arms=self.limbs.arm_chains, much=self.alive, late=self._after)
        self._told_at, self._as_posed = {}, None
        if (s.root, "reach") in self._said:  # the hips are at a place, as far as the legs let them
            self._goes = at = (pose + own).at
            to, much = self._placing(s.root)
            if self._views is not None:
                self._told_at[s.root] = Told(to[2:], much, None)
            for i, k in enumerate("xy"):
                was = posed.get((s.root, k), 0.0)
                posed[s.root, k] = was + much * (to[i] - s.rest[s.root][i] - at[i] - was)
            pose = Moves.said(posed)
        rested = self._rested(posed, own, row)
        return self._all_of(posed, pose + own, own, row) if rested is posed else self._all_of(rested, Moves.said(rested) + own, own, row)

    def _all_of(self, posed: Mapping, out: Moves, own: Moves, row: Mapping | None, limbs: Iterable[str] | None = None) -> Moves:
        """What is said of its joints, `posed` by its poses and `out` with what it does by `own`, and what its hands and feet reach for. `limbs`: only those of these, to see how it would stand."""
        read = lambda t, i=0: t.node.read("value", i)  # noqa: E731
        s, self._goes = self.skeleton, out.at
        held, down = self._standing(posed, own, row)
        if down is not None:
            x, y = out.shift.get(s.root, (0.0, 0.0))
            out.shift[s.root] = x, y + down
        flat = {leg[2] for leg in self._limbs.legs} if self._limbs is not None else ()
        self._turns = self._curled(out.turn)
        self._until_put_down(held)

        def hold(end: str, to, much) -> None:
            to, seen = to[:2], to[2:]
            soft = read(t) if (t := self._said.get((end, "soft"))) is not None else Reach.soft
            mine = Reach(end, to, weight=much, soft=soft, bend=None if end in held and end in flat else self._side_said(end),
                         turn=(posed.get((end, "turn"), 0.0) if self._declared else 0.0) if end in flat else None, **self._reaching(end))
            if seen:
                self._told_at[end] = Told(seen, much, mine)
            held[end] = mine if (before := held.get(end)) is None else _both(before, mine)

        for end in [c[0] for c in self._said if c[1] == "reach" and c[0] not in self._marks and c[0] != s.root]:
            if limbs is None or self._goes_free(end, flat, limbs):
                hold(end, *self._placing(end))
        for end, (much, _) in self._hands.items():
            if end in self._marks or limbs is not None and not self._goes_free(end, flat, limbs):
                continue
            to = self._stood(end, s.rest[end])
            for there, share in self._goals(end):  # each over those before it
                to = tuple(a + (b - a) * share for a, b in zip(to, there))
            hold(end, to, read(much))
        self._reached_for = held
        shift = dict(out.shift)
        if self._trunk is not None:  # a knot on the belt goes with the body's near side
            for j, by in self._trunk.riding(s.shifts(out)).items():
                shift[j] = tuple(a + b for a, b in zip(shift.get(j, (0.0, 0.0)), by))
        return Moves(out.turn, out.swing, out.stretch, shift, tuple(held.values()), out.at, out.twist)

    def _standing(self, posed: Mapping, own: Moves, row: Mapping | None) -> tuple[dict[str, Reach], object]:
        """What its legs reach for, and how far the hips come down for that. **The feet stay where they stand whatever a pose does to the body**:
        a foot is where a walk has put it, and besides, as far as no walk holds it, where its leg's own angles have it on the body as it was
        drawn. `own`: what the figure does by itself and on a walk, whose numbers are `row`.

        All of it follows its values without a jump: as it was drawn, or posed by the angles of a leg alone, a leg is as these say; and the hips,
        taken where the legs don't reach, come down as little as that needs, by nothing where no pose has moved the body."""
        read = lambda t: t.node.read("value", 0)  # noqa: E731
        s, walks = self.skeleton, {r.end: r for r in own.reaches}
        try:
            legs = self.limbs.legs
        except ValueError:
            return walks, None
        angled = {j for leg in legs for j in leg if j != s.root}
        leg_own = {c: v for c, v in posed.items() if c[0] in angled and c[1] in ("turn", "swing", "stretch")}
        carries = {j for hip, *_ in legs for j in _up_from(s, hip)}
        moved = any(c not in leg_own and c[0] in carries for c in posed)
        if not (moved or self._steps or self.alive and isinstance(self.limbs, Legs)):
            return walks, None
        row = row or self.limbs.still()
        held, still = row["held"], row["still"]
        bare = replace(own, reaches=())
        now = s.placed(Moves.said(posed) + bare)
        drawn = s.placed(Moves.said(leg_own) + bare) if moved else now
        feet, down = [], 0.0
        for leg in legs:
            hip, knee, ankle = leg
            mine = {c: v for c, v in leg_own.items() if c[0] in leg}
            alone = s.placed(Moves.said(mine)) if mine else {j: Placed(*s.rest[j], 0.0) for j in leg}
            walk = walks.get(ankle) or Reach(ankle, s.rest[ankle], turn=0.0, soft=0.0, bend=0.0)
            if self._declared:
                alone[ankle] = alone[ankle]._replace(y=self._longer(leg, mine, alone[ankle].y))
            to = tuple(w + (1 - held) * (a - r) for w, a, r in zip(walk.to, alone[ankle][:2], s.rest[ankle]))
            stood = to
            if (back := self._set_back.get(ankle)) is not None:  # to push
                to = tuple(v + (1 - held) * by for v, by in zip(to, back))
            l1, l2 = (math.hypot(*s.bone(j)) * leg_own.get((j, "stretch"), 1.0) for j in (knee, ankle))
            feet.append((leg, alone, walk, to, l1, l2))
            if moved:  # no higher than the leg reaches, slowly stopping as it comes to be straight
                room = lambda h, to: to[1] + _far(l1 + l2, 0.0, less=h.x - to[0]) - h.y  # noqa: E731, B023
                was = room(drawn[hip], stood)
                less, slack = room(now[hip], to) - down - was, X.maximum(was, 1e-5 * (l1 + l2))
                by = X.where(less < 0, less + slack * (1 - X.exp(X.minimum(less, 0.0) / slack)), 0.0)
                if self._declared and (t := self._said.get((ankle, "reach"))) is not None:  # one that is put elsewhere doesn't stand here
                    by = (1.0 - t.node.read("value", 0)) * by
                down = down + by
        down = down * still
        out = {}
        for (hip, knee, ankle), alone, walk, to, l1, l2 in feet:
            full, at, (hx, hy, _), (kx, ky, _), (fx, fy, turn) = l1 + l2, now[hip], alone[hip], alone[knee], alone[ankle]
            d, long = _far(to[0] - at.x, to[1] - at.y - down), _far(fx - hx, fy - hy)
            if (ankle, "reach") in self._said and ankle not in self._marks:  # it bends for where the foot comes to be, and falls a little behind before it is straight (`Reach.soft`)
                (gx, gy, *_), much = self._placing(ankle)
                far, soft = _far(gx - at.x, gy - at.y - down), read(t) * full if (t := self._said.get((ankle, "soft"))) is not None else Reach.soft * full
                far = X.where(far <= full - soft, far, full - soft * X.exp((full - soft - X.maximum(far, full - soft)) / X.maximum(soft, 1e-6 * full)))
                d = d + (far - d) * much
            first = float(s.drawn_side(ankle))
            # On the other side where its own angles have it there, or the drawing by a little, and not as the body comes down.
            along = (l1 * l1 - l2 * l2 + d * d) / (2 * d)
            out_by = ((fx - hx) * (ky - hy) - (fy - hy) * (kx - hx)) / long
            side = first * (1 - 2 * _smooth((-first * out_by / X.sqrt(X.maximum(l1 * l1 - along * along, 1e-12 * full * full)) - .3) / .7))
            if not s.profile:  # of somebody who faces us the knees come towards us as the body goes down, and a little out
                side = side + (.3 * s.side[ankle] - side) * _smooth((long - d) / (.12 * full))
            if (got := self._bends.get(knee)) is not None:
                said, to_side = (t.node.read("value", 0) for t in got)
                side = side + (to_side - side) * said
            mix = lambda a, b: a + (b - a) * held  # noqa: E731
            out[ankle] = Reach(ankle, to, bend=mix(side, walk.bend), soft=mix(X.clip(1 - long / full, 1e-5, .06), walk.soft),
                               turn=walk.turn + (1 - held) * turn * s.side[ankle], cut=-math.pi,
                               eases=(long, .03 * full * (1 - held) * X.clip(1.5 - (1 - long / full) / .02, 0.0, 1.0)))
        return out, down if moved else None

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
        return Spring(*{"lean": (2.0, .55), "head": (1.6, .45), "twist": (2.4, .6)}[name]).after(got.node, value)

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
            if name == "fist":
                self._hands_close()
        return got

    def _hands_close(self) -> None:
        """The hands on its arms' ends that have a drawing for it are closed as a walk says."""
        if (much := self._steps.get("fist")) is not None:
            for *_, hand in self.limbs.arms:
                if isinstance(part := self._sets.get(hand), Drawings):
                    part._closes_by(much)

    @property
    def _ACTS(self) -> dict:
        acts = super()._ACTS
        return {**acts, "within": {**acts.get("within", {}), **dict.fromkeys((ALL, *self._staged), COMES)}} if self._staged else acts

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
        own, got = self._kept_side(end, self._side(end)), self._bends.get(self._elbow(end))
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
        if end not in self._marks and end != self.skeleton.root:
            self.skeleton.solve(reaches=[Reach(end, self.skeleton.rest[end])], m=np)  # which says why it can't

    def _turned(self, name: str, captured: bool) -> tuple:
        c = s = 0.0
        for on, share in self._marks[name].by.items():
            node = self._places[on].node
            turn = node.read("angle", captured=True) if captured else float(now([node.base("angle")], f"how {on!r} is turned")[0])
            c, s = c + share * _cos(turn, X), s + share * _sin(turn, X)
        return c, s


class _Laid(NamedTuple):
    """What lies along a chain or on some marks: the way it bends by, what that was made to take, the paths and the sets of drawings, each with what was drawn; and `st`, the stance in which
    it was, of a drawing that has a way of its own."""

    how: tuple
    takes: "_Takes | None"
    paths: list
    sets: list
    st: Stance | None = None

    @property
    def elsewhere(self) -> Stance | None:
        """The stance, of a drawing that was made for another than the figure's own."""
        return None if self.st is None or self.st.name is None else self.st

    def drawn(self, figure: "Rig") -> list["_Drawn"]:
        return [d for _, d in (figure._still(self) if self.st is None else self.paths)] + [d for _, of in self.sets for d in of]


class _Cloth(NamedTuple):
    """How a drawing hangs: from which place, how far down, where it bends at the knee, the limbs it lies on and how thick they are, the joint at the end of the bone that carries it,
    how much quicker than a coat's it swings, being shorter, and in which stance it is all that, None as the figure was made."""

    how: Hang
    at: tuple[float, float]
    hem: Hem
    knee: float | None
    legs: tuple
    thick: tuple[float, ...]
    bone: str
    quick: float
    st: Stance | None = None

    def falling(self, of: Skeleton, own) -> Falling:
        threads = Threads(self.at, self.hem, self.knee, max(self.thick, default=0.0))
        return Falling(threads, self.how, self.bone, Beneath.under(threads, self.legs, of.rest, self.thick), self.quick, own, Pair)


class _Build(NamedTuple):
    """What follows from all of a figure together: how its drawings hang, by the way they bend, and how far its soles are under its feet, of one on which something hangs."""

    cloths: Mapping[tuple, _Cloth]
    soles: tuple[float, ...]


class _Made(NamedTuple):
    """What a way of bending was made for: how it hangs, whether the body it lies on has a value for its bow, None where it lies on no body, and whether that keeps its volume."""

    cloth: _Cloth | None
    bowed: bool | None
    keeps: bool


class _Hung(NamedTuple):
    """A mark of the figure: where it was drawn, by how much it goes with each joint, and how it comes after that."""

    at: tuple[float, float]
    by: Mapping[str, float]
    loose: Spring | None
    late: tuple = ()


@dataclass(frozen=True)
class _Drawn:
    """An outline as it was drawn, in the figure's coordinates, the map to these from its own, and its stroke's widths; of a picture the edge of what is painted (`parts.edge_of`); how far its
    stroke goes to either side; and whether it is a plain limb."""

    verbs: np.ndarray
    points: np.ndarray
    M: np.ndarray
    t: np.ndarray
    widths: np.ndarray | None
    edge: np.ndarray | None
    stroke: float
    hose: bool

    @functools.cached_property
    def along(self) -> np.ndarray:
        return all_along(self.verbs, self.points)

    @property
    def low(self) -> float:
        there = self.along if self.edge is None else self.edge
        return float(there[:, 1].min(initial=math.inf))


@dataclass(frozen=True)
class _Takes:
    """What lies along a chain takes of the way it bends: how far across it reaches at each joint but the first, drawings and plain limbs each by
    themselves, and how far past the last one, 0 where that is too little to bend."""

    drawn: tuple[float, ...]
    hose: tuple[float, ...]
    past: float
    bends: tuple[bool, ...]  #: which joints are an elbow or a knee
    edges: tuple[tuple[float, float], ...]  #: how far to the left and to the right the drawings themselves go there

    @staticmethod
    def of(plain: Chain, names: Sequence[str], laid: Sequence[_Drawn], limb: bool, foot: bool = False) -> "_Takes":
        """`foot`: past the last joint there is a foot (`Stages._to_foot`), which turns about that however short it is there."""
        bends = tuple(j.split()[-1] in HINGES and plain.asked is None for j in names[1:])
        near = [NEAR * min(plain.lengths[k:k + 2]) if on else h for k, (on, h) in enumerate(zip(bends, [*plain.round, .5 * plain.lengths[-1]]))]
        wide, edges, past = {False: np.zeros(len(near)), True: np.zeros(len(near))}, np.zeros((len(near), 2)), 0.0
        zones = list(enumerate(zip(plain.start[1:], near)))
        if laid:
            s, d = plain.place(np.concatenate([o.along for o in laid]))
            hose, drawn, stroke = (np.repeat(v, [len(o.along) for o in laid]) for v in ([o.hose for o in laid], [o.edge is None for o in laid], [o.stroke for o in laid]))
            past = max(float(s.max(initial=-np.inf) - plain.start[-1]), 0.0)
            for k, (at, h) in zones:
                here = np.abs(s - at) <= h
                for of in wide:
                    wide[of][k] = (np.abs(d) + stroke)[here & (hose == of)].max(initial=0.0)
                for i, side in enumerate((1, -1)):
                    edges[k, i] = (side * d)[here & drawn].max(initial=0.0)
        for painted in (o.edge for o in laid if o.edge is not None):  # its whole edge is known, and its narrowest place: there too the two bones touch
            s, d = plain.place(painted)
            for k, (at, h) in zones:
                here = np.abs(s - at) <= h
                part = ((s[here] - at + h) / (2 * h) * 8).astype(int)
                for i, side in enumerate((1, -1)):
                    far = np.maximum(side * d[here], 0)
                    edges[k, i] = max(edges[k, i], min((far[part == b].max() for b in np.unique(part)), default=0.0))
        return _Takes(tuple(wide[False]), tuple(wide[True]), past if limb and past > (.02 if foot else END) * plain.lengths[-1] else 0.0, bends, tuple(map(tuple, edges.tolist())))

    @property
    def across(self) -> tuple[float, ...]:
        return tuple(map(max, self.drawn, self.hose))

    @property
    def hinges(self) -> tuple[int, ...]:
        """The joints, from 1, that a drawing bends at shortly: where a plain limb is what is widest there, all goes round as that does."""
        return tuple(k + 1 for k, (on, a, b) in enumerate(zip(self.bends, self.drawn, self.hose)) if on and a > 0 and a >= b)

    def does(self, more: "_Takes") -> bool:
        """Whether a way for this does for `more` as well."""
        both = self.and_(more)
        return both.hinges == self.hinges and both.past <= 1.1 * self.past and all(b <= 1.1 * a for a, b in zip(
            (*self.across, *sum(self.edges, ())), (*both.across, *sum(both.edges, ()))))

    def and_(self, more: "_Takes") -> "_Takes":
        return _Takes(tuple(map(max, self.drawn, more.drawn)), tuple(map(max, self.hose, more.hose)), max(self.past, more.past), self.bends,
                      tuple(tuple(map(max, a, b)) for a, b in zip(self.edges, more.edges)))


def _poses(way) -> list[np.ndarray]:
    """Moves to measure by how a drawing bends."""
    if isinstance(way, Added):
        first, second, none = _poses(way.first), way.second.poses(), [np.zeros((len(w), 2)) for w in (way.first, way.second)]
        return [np.concatenate([m, none[1]]) for m in first] + [np.concatenate([none[0], m]) for m in second]
    if isinstance(way, OnJoint):
        return [way.moved((*way.rest_at, a)) for a in (-.8, .8)]
    return way.poses() if isinstance(way, (Chain, Joined, Mixture, Under, Ribbon)) else in_reach(way)


def _name(st: Stance | None):
    return None if st is None else st.name


def _far(x, y, less=0.0):
    """How long (x, y) is; `less`: what the side of it is that lies across, the other then."""
    return X.sqrt(X.maximum(x * x + y * y - less * less, 1e-12))


def _smooth(u):
    u = X.clip(u, 0.0, 1.0)
    return u * u * (3 - 2 * u)


def _both(walks: Reach, own: Reach) -> Reach:
    """A foot that a walk holds on the ground and that somebody has reach for something: the one said last has it by how much it
    reaches."""
    much = 1 - (1 - walks.weight) * (1 - own.weight)
    share = X.where(much > 1e-9, own.weight / X.maximum(much, 1e-9), 1.0)
    side = own.bend if walks.bend is None or callable(own.bend) else walks.bend  # of an arm: the same
    mix = lambda a, b: a + (b - a) * share  # noqa: E731
    return Reach(walks.end, tuple(mix(a, b) for a, b in zip(walks.to, own.to)), weight=much,
                 bend=side if callable(side) or side is None else walks.bend if own.bend is None else mix(walks.bend, own.bend), soft=mix(walks.soft, own.soft),
                 turn=None if walks.turn is None else mix(walks.turn, own.turn) if isinstance(own.turn, X.Expr) or own.turn else walks.turn * (1 - share), cut=walks.cut,
                 eases=None if walks.eases is None else (walks.eases[0], walks.eases[1] * (1 - share)), part=own.part or walks.part, level=own.level or walks.level, bent=own.bent or walks.bent)


__all__ = ["Rig", "Limb", "Joint", "Mark"]
