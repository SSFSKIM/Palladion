"""The hands of a drawn figure: what of one is put on a place, where it points, and how it has a thing that it holds (`holding`).

**A hand is turned as its forearm is**, and by its `turn` against that. One that points somewhere, `{"at": cup, "fingers": "up"}`, does so however the
forearm lies. One that has taken a thing keeps the turn it took it with, so that a full cup stays level on its way to the mouth, and a `turn` tips it from
there: what the forearm was turned by then (`KEEP`) is what the hand's own turn is told against from that moment on.

**While a hand has a thing, `at` says where the thing goes.** The hand is beside it by as much as when it took it. Both are measured in the film, at the
frame in which it takes it, so nothing jumps whatever moved the two of them until then; an act works them out before for the lines of the script.

**A thing in a hand is painted where that is**, over the palm and under the fingers that close on it (`between`)."""

from __future__ import annotations

import math
from typing import Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point

from . import holding
from .holding import GRIP, KEEP, Hands, Steps, moved, turned
from .places import AT_ONCE, Follow, is_place
from .pose import Pose, depth
from .reads import Pair, now, write

#: What of a hand is put on a place, in a pose's `with`.
PARTS = ("palm", "fingers", "pinch", "wrist")
#: Where what a hand is on is painted, in a pose's `lies`, as a number: in the hand, before all of it, behind all of it (`between`).
LIES = {"in": 0.0, "before": 1.0, "behind": -1.0}
#: How long a hand that has taken something takes to be turned by that alone, in seconds.
LEVEL = .18
#: How long a hand stays with what another has just taken from it, in seconds.
PARTS_WITH = .08


class Grip(NamedTuple):
    """What a hand of a figure is, for what it takes: where its parts are drawn against the joint, which way it goes on from there, and what of its
    drawings lies over what it holds."""

    parts: Mapping[str, tuple] = {}
    way: tuple | None = None
    over: tuple = ()


class DrawnHands(Hands):
    """The part of `Rig` that its hands are."""

    # -- what a script says of them ------------------------------------------------------
    def hand(self, name: str, *, palm=None, fingers=None, pinch=None, over=()) -> "DrawnHands":
        """Says what a hand is that takes things: `girl.hand("right hand", palm=(.1, 1.6), over=thumb)`. `palm`, `fingers`, `pinch`: where in the
        picture what it holds lies in it, what it touches with its fingers' tips, and what it holds between two of them, on the figure as it was drawn;
        `{"at": cup}` puts its palm on the cup then. `over`: the parts of its drawings that lie over what it holds, a thumb, the fingers that close on it;
        for several drawings each its own."""
        it = self._itself
        if name not in it.skeleton.rest or name not in it.skeleton.ends:
            raise ValueError(f"hand: {name!r} is no hand of the figure; one of {', '.join(map(repr, it.skeleton.ends))}")
        x, y = it.skeleton.rest[name]
        parts = {k: (float(p[0]) - x, float(p[1]) - y) for k, v in (("palm", palm), ("fingers", fingers), ("pinch", pinch)) if v is not None for p in [as_point(v, k)]}
        if parts and "palm" not in parts:
            parts = {"palm": next(iter(parts.values()))} | parts
        over = tuple(over.values()) if isinstance(over, Mapping) else (over,) if isinstance(over, Mobject) else tuple(over)
        if odd := next((h for h in over if not isinstance(h, Mobject)), None):
            raise TypeError(f"hand: over= names the parts of its drawings that lie over what it holds, not {odd!r}")
        it._grips[name] = Grip(parts, parts.get("palm"), over)
        it._controls.parts_of[name] = tuple(parts)
        it._unsettled = True
        return self

    def _way_drawn(self, name: str) -> float:
        """The angle at which a hand goes on from its joint, as it was drawn."""
        s, grip = self.skeleton, self._grips.get(name)
        on = next((s.bone(n) for n, p in s.parent.items() if p == name and s.bone(n) != (0, 0)), None)
        x, y = on or (grip.way if grip is not None and grip.way else s.bone(name))
        return math.atan2(y, x)

    def _owns_none(self) -> None:
        """A copy has nothing in its hands: what the original holds is one thing."""
        self._said = {c: v for c, v in self._said.items() if c[0] != "holds"}
        self._on_held, self._aims = {}, {}
        holding._FIGURES.add(self)

    # -- in expressions --------------------------------------------------------------------
    def _has_of(self, name: str) -> list:
        """The things that a hand has at some time, each with its number among those that have it."""
        if not holding._ANY[0]:
            return []
        it = self._itself
        return [(of, n) for of in sorted(holding._HELD, key=lambda h: h.nth) for n, (f, h) in enumerate(of.hands, 1) if h == name and f() is it]

    def _since_taken(self, name: str) -> tuple | None:
        """What a hand's turn is told against since it last took something, and how far the middle of that is from its joint, as the hand is turned."""
        out, last = None, None
        for of, n in self._has_of(name):
            x, y, turn, number = (of.kept[KEEP, n, i].node.read("value", 0) for i in range(4))
            new = turn, x, y
            if out is None:
                out, last = tuple(new), number
            else:
                out, last = tuple(X.where(number > last, a, b) for a, b in zip(new, out)), X.maximum(number, last)
        return out

    def _says(self, name: str, *what):
        """What a control of a hand is, 0 while nothing is said of it."""
        c = name, what if len(what) > 1 else what[0]
        return self._said[c].node.read("value", 0) if c in self._said else 0.0

    def _part_of(self, name: str) -> tuple | None:
        """What of a hand is put on places, from its joint, as it was drawn."""
        grip = self._grips.get(name)
        if grip is None or not grip.parts:
            return None
        x, y = grip.parts["palm"]
        for k in PARTS[1:]:
            if (name, ("with", k)) in self._said:
                (a, b), much = (0.0, 0.0) if k == "wrist" else grip.parts.get(k, grip.parts["palm"]), self._says(name, "with", k)
                x, y = x + much * (a - grip.parts["palm"][0]), y + much * (b - grip.parts["palm"][1])
        return x, y

    def _level_of(self, name: str) -> tuple | None:
        """What a hand's own turn is told against, an angle of the figure's and by how much; None where that is its forearm alone."""
        held, points = self._says(name, "level"), self._says(name, "points")
        kept = self._since_taken(name) if (name, "level") in self._said else None
        if kept is None:
            return None if (name, "points") not in self._said else (self._says(name, "way") - self._way_drawn(name), points)
        if (name, "points") not in self._said:
            return kept[0], held
        much = 1.0 - (1.0 - held) * (1.0 - points)
        share, to = X.where(much > 1e-6, points / X.maximum(much, 1e-6), 0.0), self._says(name, "way") - self._way_drawn(name)
        return kept[0] + share * _wrapped(to - kept[0]), much

    def _own_turn(self, name: str):
        return self.skeleton.side[name] * self._turns.get(name, 0.0)

    def _placed_at(self, name: str, on, by: tuple, read) -> tuple:
        there = self._put_beside(name, on, by) if isinstance(on, Follow) else super()._placed_at(name, on, by, read)
        if name not in self.skeleton.rest:
            return there
        part, level = self._part_of(name), self._level_of(name)
        if level is None:  # its forearm goes on to the part (`_reaching`)
            return there
        (angle, much), has = level, read("has") if on is None else read("has", on)
        t = angle + self._own_turn(name)
        c, s = X.cos(t), X.sin(t)
        out = there
        if part is not None:
            k = much * (1.0 - has)
            out = out[0] - k * (c * part[0] - s * part[1]), out[1] - k * (s * part[0] + c * part[1])
        if not (isinstance(has, float) and has == 0) and (kept := self._since_taken(name)) is not None:
            dx, dy = self._from_scene(*self._aside(c, s, kept[1], kept[2]))
            out = out[0] - has * dx, out[1] - has * dy
        return out

    def _aside(self, c, s, x, y) -> tuple:
        """So far from a hand's joint, as the hand is turned: in the scene, where what it holds keeps its size."""
        a, b, m, n = (self.node.read_world(i) for i in (0, 1, 4, 5))
        ux, uy = a * c + m * s, b * c + n * s
        size = X.sqrt(ux * ux + uy * uy + 1e-24)
        ux, uy, hand = ux / size, uy / size, X.where(a * n - b * m < 0, -1.0, 1.0)
        return ux * x - hand * uy * y, uy * x + hand * ux * y

    def _from_scene(self, x, y) -> tuple:
        """A way of the scene in the figure's coordinates."""
        a, b, m, n = (self.node.read_world(i) for i in (0, 1, 4, 5))
        det = a * n - b * m
        return (n * x - m * y) / det, (a * y - b * x) / det

    def _put_beside(self, name: str, on: Follow, by: tuple) -> tuple:
        """A place on what moves. A thing that a hand holds is, for one that is put on it, where it lies but for what that hand does with it; and
        `by` goes round with it."""
        of = holding.of_point(on.point)
        if of is None or not of.hands:
            return super()._placed_at(name, on, by, None)
        it = self._itself
        if (got := it._on_held.get((name, on))) is None:
            got = it._on_held[name, on] = it._own(Pair())
        how = of.aside(it, name)
        p = [a + b for a, b in zip(of.seen(how, on.point), turned(how[1], (*by, 0.0)))]
        write(got.node, "value", (p[0], p[1]))
        got.node._says_now = lambda: it._beside_now(of, name, on, of.aside_now(it, name), {})
        return self._inwards((got.node.read("value", 0), got.node.read("value", 1)), captured=False, live=True)

    def _beside_now(self, of, name: str, on: Follow, how: tuple, instead: Mapping) -> tuple:
        """The same in numbers, the thing being moved so."""
        by = now([self._says(name, k, on) for k in ("by x", "by y")], "how far beside it a hand is", instead=instead)
        return tuple((np.array(moved(how, of.own(on.point))) + turned(how[1], (*map(float, by), 0.0)))[:2].tolist())

    def _reaching(self, name: str) -> dict:
        """What a hand adds to its reach."""
        part, level, out = self._part_of(name), self._level_of(name), {}
        if level is not None:
            out["level"] = level
        if part is not None:
            free = 1.0
            if level is not None:
                has = self._says(name, "has")
                for on in (c[1][1] for c in self._said if c[0] == name and c[1][0] == "on"):
                    has = has + self._says(name, "on", on) * (self._says(name, "has", on) - self._says(name, "has"))
                free = (1.0 - level[1]) * (1.0 - has)
            out["part"] = free * part[0], free * part[1]
        return out

    def _limb_at(self, hand: str, still=False) -> tuple:
        """Where a hand is in the scene and how it is turned, at every moment (`holding.Held`): of a figure that is mirrored the hand's other side is
        towards us, which half a turn about an axis of the picture is."""
        it = self._itself
        node = it._places[hand].node
        a, b, m, n, x, y, z = (it.node.read_world(i) for i in (0, 1, 4, 5, 12, 13, 14))
        px, py, t = node.read("translation", 0), node.read("translation", 1), node.read("angle")
        c, s = X.cos(t), X.sin(t)
        half = .5 * X.arctan2(b * c + n * s, a * c + m * s)
        c, s, over = X.cos(half), X.sin(half), a * n - b * m < 0
        return (a * px + m * py + x, b * px + n * py + y, z), (X.where(over, 0.0, c), X.where(over, c, 0.0), X.where(over, s, 0.0), X.where(over, 0.0, s))

    def _at_hand(self, hand: str) -> None:
        it = self._itself
        if hand not in it._aims:
            it._aims[hand] = it._own(ValueTracker(0.0))
            it._unsettled = True

    def _keeps(self, hand: str):
        """What a hand's own turn is told against, which is kept as it takes something."""
        return self._itself._aims[hand].node.read("value", 0)

    # -- in an act -------------------------------------------------------------------------
    def _starts(self, poses: Sequence[Pose]) -> Pose:
        hands = [("holds", c[1]) for c in self._all_said() if c[0] == "holds"] + self._of_hands(poses)
        bare = [Pose({c: v for c, v in p.items() if not _takes(c)}, p.of, p.figure) for p in poses]
        start = super()._starts(bare)
        if not hands:
            return start
        more = self._pose_of(dict.fromkeys(hands))
        start._says.update(more._says)
        return start

    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, when=None, overlap=.06, begins=None, **how) -> dict:
        base, of, figure = super()._ways_through, start.of, start.figure
        plain, takes = self._takes_apart(keys)
        has = self._in_hands(start, when)
        fresh = self._says_all(plain, start, takes, has)
        if not takes and not has:
            return base({t: Pose(says, of, figure) for t, says in plain.items()} if fresh else keys, start, overlap=overlap, begins=begins, **how)
        begins = self._stays_until(plain, self._given_away(takes, has, when), begins or {})
        stops = {(t, hand) for t, hand, _ in takes}
        through = lambda plain: base({t: Pose(says, of, figure) for t, says in plain.items()}, start, overlap=overlap, begins=begins, stops=stops, **how)  # noqa: E731
        steps = self._through_hands(plain, takes, start, through, self._lateness(plain, start, overlap), when)
        return through(plain) | steps

    @staticmethod
    def _stays_until(plain: Mapping, given: list, begins: Mapping) -> dict:
        """When the ways to an act's poses begin, with those of the hands that give something away: such a hand holds it out until another has it."""
        out = dict(begins)
        for hand, t in given:
            then = min((u for u, says in plain.items() if u > t and (hand, "reach") in says), default=None)
            if then is not None and then - t > 2 * PARTS_WITH and (then, hand) not in begins and then not in begins:
                out[then, hand] = t + PARTS_WITH
        return out

    def _lateness(self, plain: Mapping, start: Mapping, overlap):
        """`late(hand, t)` for `_through_hands`: a hand at a place is there on the moment, and one that the arm's joints take somewhere comes as late as
        they do."""
        far = depth(self.skeleton)

        def late(hand: str, t: float) -> float:
            placed = max((u for u in (*plain, -1.0) if u <= t and (u < 0 or (hand, "reach") in plain[u])), default=-1.0)
            reaches = start.get((hand, "reach"), 0.0) if placed < 0 else plain[placed][hand, "reach"]
            if not t or reaches:
                return t
            chain, k = far.get(hand, ("", 0))
            return t + k * (overlap.get(chain, 0.0) if isinstance(overlap, Mapping) else overlap)

        return late

    def _says_all(self, plain: dict, start: Mapping, takes: list, has: Mapping) -> bool:
        """Has every pose that puts a hand somewhere say all of how it is held there: what it leaves out of `fingers` and `with` is as if nobody had
        ever said it, unless it holds something, and by an act's own account that is not yet said. Whether that is more than the poses said."""
        fresh, mine = False, {c[0]: None for says in (start, *plain.values()) for c in says if c[1] == "reach"}
        holds = {hand: [(-1.0, True)] if hand in has else [] for hand in mine}
        for t, hand, what in takes:
            holds.setdefault(hand, []).append((t, what is not None))
        for hand in mine:
            said = {c[1] for says in (start, *plain.values()) for c in says if c[0] == hand and (c[1] in ("points", "lies") or isinstance(c[1], tuple) and c[1][0] == "with")}
            has_ = holds.get(hand) or start.get((hand, "level")) or start.get((hand, "has"))
            if not said and not has_:
                continue
            fresh, turn = True, start.get((hand, "turn"), 0.0)
            tips = any((hand, "turn") in says for says in plain.values())
            for t in sorted(plain):
                says = plain[t]
                if (hand, "reach") not in says:
                    continue
                carries, takes_ = next((on for u, on in reversed(holds.get(hand, ())) if u < t), False), any(u == t and on for u, on in holds.get(hand, ()))
                if tips and (carries or takes_):  # it goes on being tipped as it was, until a pose says another turn
                    says.setdefault((hand, "turn"), turn)
                turn = says.get((hand, "turn"), turn)
                if says[hand, "reach"]:
                    if not carries:
                        for w in said:
                            says.setdefault((hand, w), 0.0)
                    if has_:
                        says.setdefault((hand, "has"), 0.0)
                        says.setdefault((hand, "level"), 0.0)
                        for on in [c[1][1] for c in says if c[0] == hand and c[1][0] == "on"]:
                            says.setdefault((hand, ("has", on)), 0.0)
            if "points" in said:
                self._turns_shortly(plain, start, hand)
        return fresh

    @staticmethod
    def _turns_shortly(plain: dict, start, hand: str) -> None:
        """A hand that points one way and then another turns by the shorter way, and one that pointed nowhere comes from no way."""
        last, at = (start.get((hand, "way"), 0.0) if start.get((hand, "points")) else None), None
        for t in sorted(plain):
            says = plain[t]
            if (hand, "points") not in says:
                continue
            if not says[hand, "points"]:
                last, at = None, t
            elif (hand, "way") in says:
                v = says[hand, "way"]
                v = says[hand, "way"] = v if last is None else last + math.remainder(v - last, 2 * math.pi)
                if last is None and at is None and t > 0:
                    start._says[hand, "way"] = v
                elif last is None and at is not None:
                    plain.setdefault(at + 2 * AT_ONCE, {})[hand, "way"] = v
                last = v

    def _on_it(self, says: Mapping, hand: str, of) -> set:
        return {c[1][1] for c in says if c[0] == hand and c[1][0] == "on" and isinstance(c[1][1], Follow) and holding.of_point(c[1][1].point) is of}

    def _foresees(self, plain: Mapping, start: Mapping, through) -> "_Ahead":
        return _Ahead(self._itself, plain, start, through)

    def _gripped(self, stands: "_Stands", hand: str, what, of, hand_at: tuple, there: tuple) -> list:
        off = moved(holding.back(hand_at), moved(there, of.middle()))
        aims, = now([self._keeps(hand)], "how a hand is turned", instead=stands.instead)
        grip = [float(off[0]), float(off[1]), float(aims)]
        stands.ahead.grips[of, hand] = (*grip[:3], 1e12 + len(stands.ahead.grips))
        return grip + [0.0] * (len(holding.REST[GRIP]) - len(grip))

    def _brings(self, plain: dict, hand: str, of, grip: list, start: Mapping, after: float, until: float) -> None:
        for t, says in plain.items():
            if after < t <= until and says.get((hand, "reach")):
                says |= {(hand, "has"): 1.0, (hand, "level"): 1.0} | {(hand, ("has", c[1][1])): 1.0 for c in says if c[0] == hand and c[1][0] == "on"}
        if after >= 0:
            then = min((t for t in plain if t > after and (hand, "reach") in plain[t]), default=math.inf)
            plain.setdefault(after + min(LEVEL, .5 * (then - after)) if after else 0.0, {})[hand, "level"] = 1.0

    def _value_of(self, way, t):
        return way.at(t) if isinstance(way, Steps) else super()._value_of(way, t)

    def _placed_whole(self, pose: Pose) -> Mapping:
        plain, takes = self._takes_apart({0.0: pose})
        if takes and is_view(self):
            raise NotImplementedError(f"{self._itself!r}: in an `.animate` a hand takes nothing and lets nothing go: say `holds` in an act, `P.Act(figure, {{.8: {{{takes[0][1]!r}: ...}}}})`")
        has = self._in_hands(self._all_said())
        start = self._starts([pose]) if takes or has or any(c[1] in ("points", "lies", "level", "has") or c[1][0] == "with" for c in (*pose, *self._all_said()) if c[0] != "holds") else None
        if start is None:
            return super()._placed_whole(pose)
        self._says_all(plain, start, takes, has)
        steps = self._through_hands(plain, takes, start, lambda plain: self._at_once_through(plain, start), lambda hand, t: 0.0) if takes or has else {}
        return {**super()._placed_whole(Pose(plain[0.0], pose.of, pose.figure)), **{c: float(w.values[-1]) for c, w in steps.items()}}

    def _at_once_through(self, plain: Mapping, start: Pose) -> dict:
        from .pose import act

        return act({t: Pose(says, start.of, start.figure) for t, says in plain.items()}, start)

    # -- where what they hold is painted (`between`) -------------------------------------------
    def _hand_long(self, hand: str) -> float:
        """About how far a hand goes on from its joint, on the figure as it was drawn."""
        s, grip = self.skeleton, self._grips.get(hand, Grip())
        return max([.45 * math.hypot(*s.bone(hand)), *(1.4 * math.hypot(*p) for p in grip.parts.values()), *(math.hypot(*s.bone(n)) for n, p in s.parent.items() if p == hand)])

    def _drawn_hand(self, hand: str):
        """The node of what the figure's hand is drawn with: what lies on its joint, or else on the shortest chain that ends there."""
        on = [h for h in self._submobjects if getattr(h, "_joint", None) is self._places[hand]] or \
             [h for h in self.get_family() if getattr(h, "_joint", None) is self._places[hand]]
        if on:
            return on[-1].node
        chains = sorted((c for c in self._along_chain if hand in self.skeleton.chains[c]), key=lambda c: len(self.skeleton.chains[c]))
        for c in chains:
            for h in reversed(self._along_chain[c]):
                if (n := h.node) is not None and n.parent is not None:
                    return n
        return self.node


class _Stands(NamedTuple):
    ahead: "_Ahead"
    instead: Mapping


class _Ahead:
    """How a drawn figure stands at the seconds of an act (`Hands._foresees`): what its joints follow, with the act's values in place of those that are
    at this line of the script."""

    def __init__(self, figure: DrawnHands, plain, start, through):
        self.figure, self.plain, self.start, self.through = figure, plain, start, through
        self.grips: dict = {}  # by what a hand has the things that it takes in this act

    def then(self, s: float, lies: Mapping | None = None) -> _Stands:
        it, lies = self.figure, lies or {}
        ways = self.through(self.plain)
        for c in ways:
            it._value(c)
        it._settle()
        read = lambda t, i=0: t.node.read("value", i).owner  # noqa: E731
        instead = {read(it._value(c)): float(w(np.array([s]))[0]) for c, w in ways.items() if it._has(c)}
        for (of, hand), grip in self.grips.items():
            n = of.number(it, hand)
            instead |= {read(of.kept[KEEP, n, i]): v for i, v in enumerate(grip)}
        for (hand, on), pair in it._on_held.items():
            if (of := holding.of_point(on.point)) is None:
                continue
            how = lies.get((of, hand)) or (lies.get(of) if any(f() is it and h == hand for f, h in of.hands) else None) or of.aside_now(it, hand)
            instead |= dict(zip((read(pair, 0), read(pair, 1)), it._beside_now(of, hand, on, how, instead)))
        return _Stands(self, instead)

    def at(self, hand: str, stands: _Stands) -> tuple:
        """Where a hand then is in the scene, and how it is turned."""
        p, q = self.figure._limb_at(hand)
        got = now([*p, *q], "where a hand is", instead=stands.instead).tolist()
        return tuple(got[:3]), tuple(got[3:])


def _takes(c) -> bool:
    return isinstance(c[1], tuple) and c[1][0] == "holds"


def _wrapped(a):
    return X.arctan2(X.sin(a), X.cos(a))


__all__ = ["DrawnHands", "Grip", "LIES", "PARTS"]
