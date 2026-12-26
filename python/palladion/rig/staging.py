"""What a figure does with the stances it was drawn in (`stances`): which of its parts have a drawing for which, how these are bent, and how they go over into one another."""

from __future__ import annotations

import math
from typing import Mapping, NamedTuple, Sequence

import numpy as np

from palladion.mobject.handle import Mobject

from .chain import Chain
from .drawn import Drawings
from .parts import dots
from .places import GROUND
from .passing import Joined, Side, going_over
from .posed import Posed
from .reads import Pair
from .skeleton import Reach
from .skin import Added, OnJoint
from .stances import Chooser, Stance, _round, halfway, of_stance, own_stance, pose_of, stance
from .trunk import Trunk

#: What a figure's poses call the drawings of all its parts at once.
ALL = "drawing"
#: How long before its moment a drawing that a pose names begins to come, in seconds.
COMES = .2


class Staged(NamedTuple):
    """A part of a figure that has a drawing for each of several stances: `names`, as it calls them, and of which stance each is, None for the figure's own."""

    part: Drawings
    names: tuple
    stances: tuple


class Stages:
    """A figure's stances and what of it is drawn in them; a part of `figure.Rig`."""

    def _begin_stances(self) -> None:
        self._stances: dict[str, Stance] = {}
        self._staged: dict[str, Staged] = {}
        self._choosers: dict[str, Chooser] = {}
        self._stands: Chooser | None = None  # how near the figure is to each of them, by which its marks go
        self._moved_by: dict[tuple, tuple] = {}  # of a way of bending in a stance: the joints it goes by, and how far past the last of them
        self._lines: dict[str, tuple] = {}  # a way through joints and marks of any chains, by how it is said

    # -- what is said ----------------------------------------------------------------------
    def drawn(self, name: str, places: Mapping[str, Sequence[float]] | Mobject, *, by: str | Sequence[str] | None = None, good: float | None = None):
        """Says how the figure stands in the drawings called `name`: `hedda.drawn("sit", {"hips": (-.4, .45), "right knee": (.6, .5), ...})`, a place for each joint and
        mark that they show, in the figure's own coordinates and in one size with what it was made of, `"knee"` for both; or a layer of dots. A part then has a drawing for it,
        `hedda.add(P.Drawings({"stand": coat, "sit": seated}), on="body")`, which is bent from there; those that are called otherwise are bent from how the figure itself was drawn.

        Which is seen follows from how near the figure stands to each; a pose may say it, `{"coat": "sit"}` of a part, `{"drawing": "sit"}` of all, and
        `{"coat": None}` leaves it to the figure again. `by`: the joints that count for that, else all that stand otherwise here. `good`: up to which share of
        the way to the next stance its drawings are good, less than half for one that lies pressed on something. `hedda.pose("sit")` is the pose they were drawn in."""
        if not isinstance(name, str) or not name:
            raise TypeError(f"drawn: the stance is called by a name, not {name!r}")
        if name in self._stances:
            raise ValueError(f"drawn: the figure has a stance {name!r} already")
        if name in self._controls.names():
            raise ValueError(f"drawn: {name!r} is something of the figure already: a pose would not say which it means")
        if isinstance(places, Mobject):
            places = dots(places, None)
        there = {**self.skeleton.rest, **self._marks}
        places = {a: p for n, p in places.items() for a in ([n] if n in there or f"left {n}" not in there else [f"left {n}", f"right {n}"])}
        try:
            flat = {leg[-1] for leg in self.limbs.legs}
        except ValueError:
            flat = set()
        self._stances[name] = stance(name, self.skeleton, places, self._marks_on(), by, good, flat)
        self._stands = None
        self._controls.stances = {n: self._pose_in(n) for n in self._stances}
        return self

    def _marks_on(self) -> dict:
        return {n: (m.at, m.by) for n, m in self._marks.items()}

    def _stance(self, name) -> Stance:
        got = self._stances.get(name)
        return own_stance(self.skeleton, self._marks_on()) if got is None else got

    def _pose_in(self, name: str) -> dict:
        """The controls that have the figure stand as in a stance. Its legs stand by themselves: a foot that is elsewhere there
        is put there, on the ground that the figure stands on, or, in the air, where it is from the hips."""
        s, st = self.skeleton, self._stances[name]
        says = pose_of(s, st)
        try:
            legs = self.limbs.legs
        except ValueError:
            return says
        size, ground = float(np.ptp(list(s.rest.values()), axis=0).max()), min(s.rest[j][1] for leg in legs for j in s._down(leg[-1]))
        for leg in legs:
            foot = leg[-1]
            if not any(j in st.told for j in leg if j != s.root) or foot not in st.told:
                continue
            for j in leg:
                if j != s.root:
                    for what in ("turn", "x", "y") if j == leg[-3] else ("swing", "turn") + ("x", "y") * (j != foot):
                        says.pop((j, what), None)
            if abs(st.turn[foot]) > 1e-6:
                says[foot, "turn"] = s.side[foot] * _round(st.turn[foot])
            x, y = st.rest[foot]
            if math.dist((x, y), s.rest[foot]) <= .02 * size:
                continue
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
        return says

    # -- a part with a drawing for each ------------------------------------------------------
    def _by_stance(self, part) -> bool:
        return isinstance(part, Drawings) and any(n in self._stances for n in part.names)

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

    def _of_way(self, chain: str) -> set:
        """The joints of the figure that move it."""
        if chain in self._lines:
            return {n for n in self._lines[chain] if n in self.skeleton.rest}
        return {*(self.skeleton.own[chain] or self.skeleton.chains[chain])}

    def _trunk_in(self, st: Stance | None) -> Trunk | None:
        """How the figure's body goes with its limbs in the drawings of a stance."""
        if self._trunk is None or st is None or st.name is None:
            return self._trunk
        out = Trunk(of_stance(self.skeleton, st))
        return out if out.names == self._trunk.names else None

    def _add_staged(self, part: Drawings, on, name: str, round) -> None:
        """Puts a part on the figure that has a drawing for each of several stances, each bent from its own."""
        if name in self._staged or name in self._sets:
            raise ValueError(f"{name!r} has drawings already: give these a name of their own, `add(..., name=...)`")
        own = [n for n in part.names if n not in self._stances]
        if len(own) > 1:
            raise ValueError(f"{part!r}: of the drawings {own[0]!r} and {own[1]!r} neither is called as a stance, so both would be of the figure as it was made; "
                             f"say `drawn({own[1]!r}, ...)`, how it stands there")
        if part._row is not None or part._keys is not None:
            raise ValueError(f"{part!r}: drawings of stances are bent by the figure's joints and marks; give them without along= and marks=")
        it = Staged(part, part.names, tuple(n if n in self._stances else None for n in part.names))
        part._each_by_itself()
        Posed.add(self, part)
        self._staged[name] = it
        laid = {}
        for n, st in zip(it.names, it.stances):
            laid[st] = self._bends_in([part._ones[n]], on, round, self._stance(st), it)
        chooser = self._choosers[name] = Chooser(self, it.stances)
        for n, st in zip(it.names, it.stances):
            one = part._ones[n]
            one.visible, one.node.layer_opacity = chooser.there(chooser.names.index(st))
        for i, k in chooser.pairs:
            a, b = chooser.names[i], chooser.names[k]
            laid[a][2][b], laid[b][2][a] = self._over(laid[a], laid[b], a, b)
        for (st, (how, paths, towards)) in laid.items():
            if towards:
                self._goes_toward(how, paths, [(chooser.names.index(o), way, laid[o][0], halves) for o, (way, halves) in towards.items()], chooser, chooser.names.index(st))
        c = self._controls
        c.drawings[name], c.left = it.names, (*c.left, name)
        every = dict.fromkeys(n for s in self._staged.values() for n in s.names)
        c.drawings[ALL], c.left = tuple(every), tuple(dict.fromkeys((*c.left, ALL)))
        self._drawn[name] = part
        self._unsettled = True

    def _over(self, a: tuple, b: tuple, of_a, of_b) -> tuple:
        """How the drawings of two stances go toward each other, each with how both are bent where they are halfway."""
        at, turn = halfway(self.skeleton, self._stance(of_a), self._stance(of_b), self._marks_on())
        sides, moved = [], []
        for how, paths, _ in (a, b):
            moved.append(self._moved_to(how, at, turn))
            sides.append(Side(self._columns[how][0], moved[-1], [(h, shape) for h, _, shape in paths]))
        one, other = going_over(*sides)
        return (one, (moved[0], moved[1])), (other, (moved[1], moved[0]))

    def _moved_to(self, how, at: Mapping, turn: Mapping) -> np.ndarray:
        """The values of a way of bending where the joints and marks are at these places."""
        names, tip, turned = self._moved_by[how]
        way = self._columns[how][0]
        own = way.first if isinstance(way, Added) else way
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
        return np.concatenate([moved, np.zeros((len(way) - len(own), 2))])

    def _goes_toward(self, how, paths: Sequence[tuple], towards: Sequence[tuple], chooser: Chooser, i: int) -> None:
        """Has the drawings of a stance go toward those of others: `towards`, of each its number, the way there, how that one is bent, and how both are halfway."""
        way, values = self._columns[how]
        read = lambda v: tuple(v.node.read("value", c) for c in (0, 1))  # noqa: E731
        much = [chooser.much(i, k) for k, *_ in towards]
        left = 1.0 - sum(much, 0.0)
        out = [self._own(Pair(*(left * v for v in read(p)))) for p in values]
        for share, (_, to, others, _) in zip(much, towards):
            out += [self._own(Pair(*v)) for v in to.moves(share, [read(p) for p in self._columns[others][1]])]
        new = how[0], sum(h[0] == how[0] for h in self._columns)
        from .figure import _poses

        self._columns[new] = Joined(way, [to for _, to, *_ in towards], _poses(way), [halves for *_, halves in towards]), out
        self._bend([(h, d) for h, d, _ in paths], new)

    def _off_there(self, mark: str) -> tuple:
        """How far a mark is out of its place as the drawings of the stances have it, by how near the figure is to each."""
        x = y = 0.0
        if not any(mark in st.off for st in self._stances.values()):
            return x, y
        if self._stands is None:
            self._stands = Chooser(self, (None, *self._stances))
        for i, n in enumerate(self._stands.names):
            if (off := self._stance(n).off.get(mark)) is not None:
                share = self._stands.share_of(i)
                x, y = x + share * off[0], y + share * off[1]
        return x, y

    def _write_stances(self) -> None:
        """Which drawings are seen follows from how the figure stands and from what its poses say of them."""
        if not self._staged:
            return
        if self._stands is not None:
            self._stands.write(self, {})
        read = lambda t: t.node.read("value", 0)  # noqa: E731
        for name, it in self._staged.items():
            said: dict = {}
            for part in (ALL, name):
                for n in self._controls.drawings[part]:
                    st = n if n in self._stances else None
                    if (t := self._said.get((part, ("drawing", n)))) is not None and st in it.stances:
                        said[st] = said.get(st, 0.0) + read(t)
            self._choosers[name].write(self, said)


__all__ = ["ALL", "COMES", "Staged", "Stages"]
