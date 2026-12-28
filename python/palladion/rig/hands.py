"""The hands of a drawn figure: what of one is put on a place, where it points, and how it has a thing that it holds (`holding`).

**A hand is turned as its forearm is**, and by its `turn` against that. One that points somewhere, `{"at": cup, "fingers": "up"}`, does so however the
forearm lies. One that has taken a thing keeps the turn it took it with, so that a full cup stays level on its way to the mouth, and a `turn` tips it from
there: what the forearm was turned by then (`KEEP`) is what the hand's own turn is told against from that moment on.

**While a hand has a thing, `at` says where the thing goes.** The hand is beside it by as much as when it took it. Both are measured in the film, at the
frame in which it takes it, so nothing jumps whatever moved the two of them until then; an act works them out before for the lines of the script.

**A hand closes on what it takes.** Its drawings are named as `grips.HANDS` has them, `{"hold": ..., "fist": ...}`, or its fingers are chains of their
own, "right index" beside the hand "right hand", which curl by those words; one that takes something is held as its size asks unless a pose says how.

**A thing in a hand is painted where that is**, over the palm and under the fingers that close on it (`between`)."""

from __future__ import annotations

import math
import weakref
from typing import Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point
from palladion.timeline.stepped import Stepped

from . import holding
from .grips import CURLS, HANDS
from .grips import GRIPS as PARTS
from .holding import GRIP, KEEP, TOOK, Hands, Steps, moved, turned
from .picture import seen_way
from .places import AT_ONCE, STEP, Follow, is_place
from .pose import Pose, depth
from .reads import Pair, _script, now, write
from .skeleton import SIDES

#: Where what a hand is on is painted, in a pose's `lies`, as a number: in the hand, before all of it, behind all of it (`between`).
LIES = {"in": 0.0, "before": 1.0, "behind": -1.0}
#: How far from the middle of what a hand holds, as the hand has that, is what of it goes to a place.
TIP = "tip x", "tip y"
#: How long a hand that has taken something takes to be turned by that alone, in seconds.
LEVEL = .18
#: How long a hand stays with what another has just taken from it, in seconds.
PARTS_WITH = .08
#: And how long one that has helped to hold something takes to its next place: until then it stays on it.
LEAVES = .6
#: How long one takes to close on a thing, and to open.
CLOSES, TOUCHES = .16, .04  # and it begins to as it touches the thing, so long before the moment
#: How long before it is there one that comes for a limb goes over to it from beside it, and until when it has come to where it does.
COMES, THERE = .3, .12
#: How the hand of each kind of thing is held, the best word first: a stick, something small, a cup.
HOLDS = {"stick": ("fist", "hold"), "small": ("pinch", "hold", "fist"), "thing": ("hold", "fist")}


class Grip(NamedTuple):
    """What a hand of a figure is, for what it takes: where its parts are drawn against the joint, which way it goes on from there, and what of its
    drawings lies over what it holds; which drawing it has things in; and as what its fingers were drawn, and to which side they curl."""

    parts: Mapping[str, tuple] = {}
    way: tuple | None = None
    over: tuple = ()
    holds: str | None = None
    drawn: str = "relaxed"
    curls: int | None = None


class DrawnHands(Hands):
    """The part of `Rig` that its hands are."""

    # -- what a script says of them ------------------------------------------------------
    def hand(self, name: str, *, palm=None, fingers=None, pinch=None, over=(), holds: str | None = None, drawn: str = "relaxed", curls: int | None = None) -> "DrawnHands":
        """Says what a hand is that takes things: `girl.hand("right hand", palm=(.1, 1.6), over=thumb)`. `palm`, `fingers`, `pinch`: where in the
        picture what it holds lies in it, what it touches with its fingers' tips, and what it holds between two of them, on the figure as it was drawn;
        `{"at": cup}` puts its palm on the cup then. It points from its joint to its palm, or to its fingers where the palm is said to be the wrist itself. `over`: the parts of its drawings that lie over what it holds, a thumb, the fingers that close on it;
        for several drawings each its own. `girl["right palm"]` is from then on where its palm is: a rope drawn to that goes where the hand has it. `holds`: which of its drawings it has things in, unless a pose says one; else "hold", "fist" or "pinch", by the thing.
        Fingers that are chains of the figure curl by the same words: `drawn` is as which of them they were drawn, and `curls` 1 where they
        curl to the left of the way they point, -1 to the right; to where the palm is unless it is given."""
        it = self._itself
        if name not in it.skeleton.rest or name not in it.skeleton.ends:
            raise ValueError(f"hand: {name!r} is no hand of the figure; one of {', '.join(map(repr, it.skeleton.ends))}")
        x, y = it.skeleton.rest[name]
        parts = {k: (float(p[0]) - x, float(p[1]) - y) for k, v in (("palm", palm), ("fingers", fingers), ("pinch", pinch)) if v is not None for p in [as_point(v.get_center() if isinstance(v, Mobject) else v, k)]}
        if parts and "palm" not in parts:
            parts = {"palm": next(iter(parts.values()))} | parts
        if holds is not None and holds not in it._controls.drawings.get(name, ()):
            raise ValueError(f"hand: {name!r} has no drawing {holds!r}")
        if drawn not in HANDS or curls not in (None, 1, -1):
            raise ValueError(f"hand: drawn= is one of {', '.join(map(repr, HANDS))}, and curls= 1 or -1, not {drawn!r} and {curls!r}")
        over = tuple(over.values()) if isinstance(over, Mapping) else (over,) if isinstance(over, Mobject) else tuple(over)
        if odd := next((h for h in over if not isinstance(h, Mobject)), None):
            raise TypeError(f"hand: over= names the parts of its drawings that lie over what it holds, not {odd!r}")
        way = next((p for p in (parts.get(k) for k in PARTS) if p is not None and math.hypot(*p) > 1e-6), None)  # a palm on the joint itself has none
        it._grips[name] = Grip(parts, way, over, holds, drawn, curls)
        it._controls.parts_of[name] = tuple(parts)
        it._unsettled = True
        its = name.removesuffix("hand") + "palm" if name.endswith("hand") else f"{name} palm"
        if "palm" in parts and its not in it._places and its not in it.skeleton.chains and its not in it._drawn:
            it.mark({its: (x + parts["palm"][0], y + parts["palm"][1])}, on=name)
        return self

    def _way_drawn(self, name: str) -> float:
        """The angle at which a hand goes on from its joint, as it was drawn."""
        s, grip = self.skeleton, self._grips.get(name)
        on = next((s.bone(n) for n, p in s.parent.items() if p == name and s.bone(n) != (0, 0)), None)
        x, y = on or (grip.way if grip is not None and grip.way else s.bone(name))
        return math.atan2(y, x)

    def _owns_none(self) -> None:
        """A copy has nothing in its hands, for what the original holds is one thing, and stands as that does all the same: what the thing told each of the
        hands about how it is there and turned is in numbers from here on."""
        of, self._copied_from = self._copied_from(), weakref.ref(self)
        self._said = {c: v for c, v in self._said.items() if c[0] != "holds"}
        self._on_held, self._aims = {}, {}
        holding._FIGURES.add(self)
        for hand in dict.fromkeys(c[0] for c in self._said if c[1] == "reach"):
            if of is None or not (says := of._stays_so(hand)):
                continue
            self._kept_as = {**self._kept_as, hand: says.pop("turned")}
            for c in [c for c in self._said if c[0] == hand and c[1][0] == "on"]:
                says[c[1]] = 0.0
            for what, v in says.items():
                self._value((hand, what)).node.value = (float(v), 0.0)
            self._unsettled = True

    def _stays_so(self, hand: str) -> dict | None:
        """What a hand would be told, and what it is `turned` against, to be where it is at this line of the script with nothing in it; None where nothing
        that it has or had tells it."""
        if not self._has_of(hand) or not np.any(now([self._says(hand, k) for k in ("has", "level")], "how a hand has a thing")):
            return None
        joint, part = self._places[hand].node, self._part_of(hand) or (0.0, 0.0)
        a, b, m, n, x, y = (self.node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
        *of, turn, own, reach = now([a, b, m, n, x, y, joint.read("translation", 0), joint.read("translation", 1), *part, joint.read("angle"), self._own_turn(hand),
                                     self._says(hand, "reach")], "where a hand is").tolist()
        a, b, m, n, x, y, px, py, u, v = of
        px, py = px + math.cos(turn) * u - math.sin(turn) * v, py + math.sin(turn) * u + math.cos(turn) * v
        there = {"at x": a * px + m * py + x, "at y": b * px + n * py + y} if reach else {}
        return {"turned": turn - own, **there, "reach": float(reach > 0), "level": 1.0, "has": 0.0, "points": 0.0, **dict.fromkeys(TIP, 0.0)}

    def _fingers(self, hand: str) -> dict[str, tuple]:
        """The fingers of a hand that are chains, each with the joints that curl."""
        s, side, out = self.skeleton, next((w + " " for w in SIDES if hand.startswith(w + " ")), ""), {}
        for f in CURLS[:-1]:
            if (js := s.own.get(side + f)) and hand in _above(s, js[0]) and len(js) > 1:
                out[f] = tuple(j for j in js if j != hand)[:-1]
        return {f: js for f, js in out.items() if js}

    def _finds_fingers(self) -> None:
        """Has poses speak of how the fingers of its hands are held."""
        c = self._controls
        for hand in self.skeleton.ends:
            if hand not in c.drawings and (mine := self._fingers(hand)):
                c.drawings[hand] = ("relaxed", *(h for h in HANDS if h != "relaxed"))
                c.curls[hand] = (*mine, *(["spread"] if len(mine) > 2 else []))

    def _curled(self, turn: dict) -> dict:
        """The turns of the joints with those by which its fingers are held, over what they were drawn as."""
        for hand, among in self._controls.curls.items():
            shapes = {n: self._says(hand, "drawing", n) for n in HANDS if (hand, ("drawing", n)) in self._said and n != "relaxed"}
            alone = {f: self._says(hand, "curl", f) for f in among if (hand, ("curl", f)) in self._said}
            if not shapes and not alone:
                continue
            drawn, order = HANDS[self._grips.get(hand, Grip()).drawn], [f for f in among if f not in ("thumb", "spread")]
            rest = 1.0 - sum(shapes.values())
            held = lambda f, i: rest * _of(HANDS["relaxed"], f, i) + sum(w * _of(HANDS[n], f, i) for n, w in shapes.items()) - _of(drawn, f, i)  # noqa: B023, E731
            for f, js in self._fingers(hand).items():
                way = self._curls_to(hand, js) * self.skeleton.side[js[0]]
                for i, j in enumerate(js):
                    share = range(i, 3) if i == len(js) - 1 else (i,)  # one with fewer joints bends as much in all
                    by = sum(held(f, k) + (alone[f] * _of(HANDS["fist"], f, k) if f in alone else 0.0) for k in share)
                    turn[j] = turn.get(j, 0.0) + way * by
                if f in order and len(order) > 1:
                    apart = sum(w * (HANDS[n]["spread"] - drawn["spread"]) for n, w in (*shapes.items(), ("relaxed", rest))) + .16 * alone.get("spread", 0.0)
                    turn[js[0]] = turn[js[0]] + way * apart * (.5 * (len(order) - 1) - order.index(f))  # the forefinger to the thumb's side
        return turn

    def _curls_to(self, hand: str, js: Sequence[str]) -> int:
        """The side of the way it points to which a finger curls, 1 left: where the palm is, or where the others are of a hand of which nobody said."""
        s, grip = self.skeleton, self._grips.get(hand, Grip())
        if grip.curls is not None:
            return grip.curls if js != self._fingers(hand).get("thumb") else -grip.curls
        (x, y), on = s.rest[js[0]], next(n for n, p in s.parent.items() if p == js[-1])
        dx, dy = s.rest[on][0] - x, s.rest[on][1] - y
        if grip.parts:
            px, py = (a + b for a, b in zip(s.rest[hand], grip.parts["palm"]))
        else:
            others = [s.rest[k[-1]] for f, k in self._fingers(hand).items() if k != js] or [s.rest[hand]]
            px, py = np.mean(others, axis=0)
        return 1 if dx * (py - y) - dy * (px - x) >= 0 else -1

    # -- in expressions --------------------------------------------------------------------
    def _has_of(self, name: str) -> list:
        """The things that a hand has at some time, each with its number among those that have it."""
        if not holding._ANY[0]:
            return []
        it = self._itself
        return [(of, n) for of in holding.all_held() for n, (f, h) in enumerate(of.hands, 1) if h == name and f() is it]

    def _since_taken(self, name: str) -> tuple | None:
        """What a hand's turn is told against since it last took something, and how far the middle of that is from its joint, as the hand is turned."""
        out, last = ((self._kept_as[name], 0.0, 0.0), 0.0) if name in self._kept_as else (None, None)
        for of, n in self._has_of(name):
            x, y, turn, number = (of.kept[KEEP, n, i].node.read("value", 0) for i in range(4))
            new = turn, x, y
            if out is None:
                out, last = tuple(new), number
            else:
                out, last = tuple(X.where(number > last, a, b) for a, b in zip(new, out)), X.maximum(number, last)
        return out

    def _as_taken(self, name: str, i: int, comes):
        """What a control of a hand that has something comes to: in the frame in which it takes that, as it was then, for what it is told against from there
        on is known a frame later (`Held._kept`). `i`: which of the numbers `GRIP` that is."""
        for of, n in self._has_of(name):
            taken = of.values[n, TOOK, 0].node.read("value", 0) > of.kept[KEEP, n, 3].node.read("value", 0) + 5e-4
            comes = X.where(taken, X.minimum(comes, of.values[n, GRIP, i].node.read("value", 0)), comes)
        return comes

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

    def _level_of(self, name: str, seen=False) -> tuple | None:
        """What a hand's own turn is told against, an angle of the figure's and by how much; None where that is its forearm alone. `seen`: as it is seen, of a figure that is
        posed in another plane than that."""
        held, points = self._says(name, "level"), self._says(name, "points")
        kept = self._since_taken(name) if (name, "level") in self._said else None
        held = held if kept is None else self._as_taken(name, 3, held)
        drawn = self._way_drawn(name)
        if seen:
            k = self._shown(name)
            drawn, kept = seen_way(drawn, k), None if kept is None else (k * kept[0], *kept[1:])
        if kept is None:
            return None if (name, "points") not in self._said else (self._way_said(name, seen) - drawn, points)
        if (name, "points") not in self._said:
            return kept[0], held
        much = 1.0 - (1.0 - held) * (1.0 - points)
        share, to = X.where(much > 1e-6, points / X.maximum(much, 1e-6), 0.0), self._way_said(name, seen) - drawn
        return kept[0] + share * _wrapped(to - kept[0]), much

    def _way_said(self, name: str, seen=False):
        """Which way a hand points that is told so, with what that goes on turning with: a wrist that it has hold of. A word is told of the figure, `"forward"`, and (x, y) of the picture,
        so of one that has turned the one is `seen` otherwise and the other lies otherwise in the plane in which it is posed."""
        way = self._says(name, "way")
        for on in (c[1][1] for c in self._said if c[0] == name and c[1][0] == "turns"):
            way = way + self._says(name, "turns", on) * on.since(self)
        if self._views is None:
            return way
        other, of_picture = seen_way(way, self._aspect(name)), self._says(name, "seen")
        return other + of_picture * _wrapped(way - other) if seen else way + of_picture * _wrapped(other - way)

    def _own_turn(self, name: str):
        return self.skeleton.side[name] * self._turns.get(name, 0.0)

    def _placed_at(self, name: str, on, by: tuple, read) -> tuple:
        there = self._at_what_goes(name, on, by) if isinstance(on, Follow) else super()._placed_at(name, on, by, read)
        if name not in self.skeleton.rest:
            return there
        part, level = self._part_of(name), self._level_of(name)
        if level is None:  # its forearm goes on to the part (`_reaching`)
            return there
        (angle, much), has = level, read("has") if on is None else read("has", on)
        has = has if isinstance(has, float) else self._as_taken(name, 4, has)
        t = angle + self._own_turn(name)
        c, s = X.cos(t), X.sin(t)
        out, seen, looks = there, None, 1.0
        if len(there) > 2:  # it is turned as it is seen, and the palm is seen there
            looks = self._shown(name)
            t = self._level_of(name, seen=True)[0] + looks * self._own_turn(name)
            seen = X.cos(t), X.sin(t)
        if part is not None:
            k = much * (1.0 - has)
            out = self._less(out, k * (c * part[0] - s * part[1]), k * (s * part[0] + c * part[1]),
                             None if seen is None else (k * (seen[0] * looks * part[0] - seen[1] * part[1]), k * (seen[1] * looks * part[0] + seen[0] * part[1])))
        if not (isinstance(has, float) and has == 0) and (kept := self._since_taken(name)) is not None:
            tip = [self._says(name, k) for k in TIP]  # a place on what it holds goes there, and not the middle of that
            dx, dy = self._from_scene(*self._aside(*(seen or (c, s)), *(k if isinstance(d, float) else k + d for k, d in zip(kept[1:], tip))))
            out = self._less(out, has * dx, has * dy) if seen is None else self._less(out, has * looks * dx, has * dy, (has * dx, has * dy))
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

    def _at_what_goes(self, name: str, on: Follow, by: tuple) -> tuple:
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
        if any(it in holding.figures_by(o) for o in holding.rides_on(of)) or any(c.part() is not None and c.part()[0] is it for c in of.carriers):
            # It lies on what this figure has, and would lead the hand by the hand itself: that is where it was in the frame before (`Held._kept`).
            if _script() is None:  # as the film begins
                got.node.value = it._beside_now(of, name, on, of.aside_now(it, name), {})
            got.node._stepped = Stepped(lambda dt, n=got.node, p=(p[0], p[1]): [(n, lambda s: p)], hold=True)
        else:
            write(got.node, "value", (p[0], p[1]))
        got.node._says_now = lambda: it._beside_now(of, name, on, of.aside_now(it, name), {})
        return self._told(name, self._inwards((got.node.read("value", 0), got.node.read("value", 1)), captured=False, live=True))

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
                free = (1.0 - level[1]) * (1.0 - (has if isinstance(has, float) else self._as_taken(name, 4, has)))
            out["part"] = free * part[0], free * part[1]
        if (name, "bent") in self._said:
            out["bent"] = tuple(self._says(name, k) for k in ("bent up", "bent on", "bent long", "bent"))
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
        bare = [Pose({c: v for c, v in p.items() if not _takes(c) and c[1] != LETS}, p.of, p.figure) for p in poses]
        start = super()._starts(bare)
        # What the hands are round and how they are held that let go of something: from that they open.
        lets = {c[0] for p in poses for c in p if _takes(c) or c[1][0] == "round"}
        lets |= {c[0] for c in self._all_said() if c[1] == "stays" and any((c[0], "reach") in p for p in poses)}
        hands += [c for c in self._all_said() if c[0] in lets and (c[1] == "stays" or isinstance(c[1], tuple) and c[1][0] in ("drawing", "along", "round"))]
        if not hands:
            return start
        more = self._pose_of(dict.fromkeys(hands))
        start._says.update(more._says)
        return start

    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, when=None, overlap=.06, begins=None, **how) -> dict:
        base, of, figure = super()._ways_through, start.of, start.figure
        plain, takes = self._takes_apart(keys)
        has = self._in_hands(start, when)
        takes = self._uses(plain, takes, start, has)
        fresh = self._says_all(plain, start, takes, has)
        begins = dict(begins or {})
        rounds = self._rounds(plain, start, takes, begins)
        closes = self._closes(plain, takes, [], start, has, begins, rounds) if rounds and not takes and not has else {}
        begins, fresh = begins | closes, fresh or bool(rounds)
        if not takes and not has:
            self._all_used()
            return base({t: Pose(says, of, figure) for t, says in plain.items()} if fresh else keys, start, overlap=overlap, begins=begins, stops={*closes}, **how)
        given = self._given_away(takes, has, when)
        begins = self._stays_until(plain, given, begins)
        closes = self._closes(plain, takes, given, start, has, begins, rounds)
        begins |= closes
        stops = {(t, hand) for t, hand, _ in takes} | {*closes}
        through = lambda plain: base({t: Pose(says, of, figure) for t, says in plain.items()}, start, overlap=overlap, begins=begins, stops=stops, **how)  # noqa: E731
        steps = self._through_hands(plain, takes, start, through, self._lateness(plain, start, overlap), when)
        self._all_used()
        return through(plain) | steps

    def _uses(self, plain: dict, takes: list, start: Mapping, has: Mapping) -> list:
        """Takes out of poses what of a thing in a hand goes to their places and which way that then looks, `_tips`, `{(hand, seconds): (the place on it or
        None, an angle or None)}`. And has one hand hold what several do in one pose, the one that had it or the first: the others are on it and go with it,
        until they let go. The takings that are left."""
        self._tips, self._lets = {}, {(hand, t) for t, hand, what in takes if what is None}
        for t, says in plain.items():
            for hand in dict.fromkeys(c[0] for c in says if c[1] == "aims" or c[1][0] == "tip"):
                on = next((c[1][1] for c in list(says) if c[0] == hand and c[1][0] == "tip" and says.pop(c) > .5), None)
                self._tips[hand, t] = on, says.pop((hand, "aims"), None)
                if self._tips[hand, t][1] is not None:
                    says.setdefault((hand, "turn"), 0.0)
        if not takes:
            return takes
        out, mine, on = [], dict(has), {}  # who holds what, and how the others were last on it
        rows = lambda says, hand, of: {c: v for c, v in says.items() if c[0] == hand and c[1][0] in ("on", "by x", "by y") and c[1][1] in self._on_it(says, hand, of)}  # noqa: E731
        for t in sorted(plain):
            says = plain[t]
            told = {hand: None if what is None else holding.holding(what.of) for u, hand, what in takes if u == t}
            for of in dict.fromkeys([*mine.values(), *(o for o in told.values() if o is not None)]):
                holder = next((h for h, o in mine.items() if o is of), None)
                holder = holder if told.get(holder, of) is of else None
                has_ = [h for h, o in told.items() if o is of]
                holder = holder if holder in has_ or not has_ else has_[0]
                for hand in self.skeleton.ends:
                    if hand == holder or mine.get(hand) is of:
                        continue
                    if t == min(plain) and (was := rows(start, hand, of)) and start.get((hand, "reach")):
                        on.setdefault((hand, of), was)
                    if hand in has_:
                        told.pop(hand)
                    if says.get((hand, "reach")):
                        if its := rows(says, hand, of):
                            on[hand, of] = its
                        elif (hand in has_ or (hand, t) in self._lets) and (hand, of) in on:  # both say where the thing goes
                            plain[t] = says = {c: v for c, v in says.items() if not (c[0] == hand and c[1] in ("at x", "at y"))} | on[hand, of]
                        else:
                            on.pop((hand, of), None)
            out += [(u, hand, what) for u, hand, what in takes if u == t and hand in told]
            for hand, of in told.items():
                mine = {h: o for h, o in mine.items() if h != hand and o is not of} | ({} if of is None else {hand: of})
        return out

    def _all_used(self) -> None:
        for (hand, t), _ in self._tips.items():
            raise ValueError(f"{hand!r}: `with` a place on a thing, and `aims`, are said of what the hand holds, and at {t:g} s it holds nothing yet: say them in a pose after "
                             "the one that takes it")

    def _rounds(self, plain: dict, start: Mapping, takes: list, begins: dict) -> list:
        """Has a hand that a pose puts round something be round it until a pose says another thing or None, or it takes something, and says when that begins
        and ends. `[(hand, the thing, when it is there, when it leaves it)]`, before the act's first second for what it was round already."""
        out = []
        for hand in dict.fromkeys(c[0] for says in (start, *plain.values()) for c in says if c[1][0] == "round"):
            it = next((c[1][1] for c, v in start.items() if c[0] == hand and c[1][0] == "round" and v > .5), None)
            since, last, stays = -1.0, 0.0, start.get((hand, "stays"), 0.0) > .5
            for t in sorted(plain):
                said = [c for c in plain[t] if c[0] == hand and c[1][0] == "round"]
                to = next((c[1][1] for c in said if plain[t][c] > .5), None) if said else it
                if leaves := stays and not said and (hand, "reach") in plain[t]:
                    to = None  # it had hold of that for as long as it was there
                if stays and (said or leaves):
                    plain[t].setdefault((hand, "stays"), 0.0)
                stays = plain[t].get((hand, "stays"), float(stays)) > .5
                for c in said:
                    del plain[t][c]
                if not said and any(u == t and h == hand and what is not None for u, h, what in takes):
                    to = None
                if to != it:
                    if it is not None:
                        lets = begins.get((t, hand), begins.get(t, max(last, t - LEAVES))) if leaves else t if to is None else max(last, t - LEAVES)
                        out.append((hand, it, since, lets))
                        if to is not None or leaves and lets > last:
                            begins.setdefault((t, hand), lets)
                    it, since = to, t
                last = t if (hand, "reach") in plain[t] else last
            if it is not None and (since >= 0 or out):
                out.append((hand, it, since, math.inf))
        for hand, what, t, lets in out:
            c = hand, ("round", what)
            if t >= 0:
                plain[t][c], begins[t, c] = 1.0, max(t - CLOSES, 0.0)
                self._comes_across(plain, start, hand, what, t)
            if lets < math.inf:
                plain.setdefault(lets + CLOSES, {})[c], begins[lets + CLOSES, c] = 0.0, lets
        return out

    def _comes_across(self, plain: dict, start: Mapping, hand: str, what, t: float) -> None:
        """Has a hand that comes for a limb come to it from beside it (`clasp.beside`)."""
        from .clasp import Clasp, beside, limb_round

        on = next((c[1][1] for c, v in plain[t].items() if c[0] == hand and c[1][0] == "on" and v > .5), None)
        if on is None or isinstance(what, Clasp) or limb_round(what.of) is None:
            return
        self._itself._on_limbs[hand, what] = {*self._itself._on_limbs.get((hand, what), ()), on}
        if start.get((hand, ("on", on))) or max((u for u in plain if u < t and (hand, "reach") in plain[u]), default=0.0) > t - 2 * COMES:
            return
        plain.setdefault(t - THERE, {}).update({c: v for c, v in plain[t].items() if c[0] == hand and (c[1] == "reach" or c[1][0] == "on")})
        for k, v in zip(("by x", "by y"), beside(self._itself, hand, what.of)):
            to = plain[t].get((hand, (k, on)), 0.0)
            plain.setdefault(t - COMES, {})[hand, (k, on)], plain[t - THERE][hand, (k, on)] = to + v, to + .5 * v

    def _closes(self, plain: dict, takes: list, given: list, start: Mapping, has: Mapping, begins: dict, rounds: list = ()) -> dict:
        """Has a hand whose drawings or fingers can close on what it takes or comes to be `round`, or helps another hold, as it is there, and open as
        it lets go, unless a pose of the act says how it is held then. When these begin and end."""
        out, them = {}, [(hand, of, t, lets, False) for hand, of, t, lets in self._on_things(plain, takes, given, has, begins)]
        for hand, of, t, lets, along in sorted([*them, *((hand, what, t, lets, True) for hand, what, t, lets in rounds)], key=lambda e: e[2]):
            if hand not in self._controls.drawings or (how := self._grip_for(hand, of, along)) is None:
                continue
            if t < 0:  # it has been closed since before the act
                if lets < math.inf and all(abs(start.get(c, self._at_rest(c)) - v) < 1e-9 for c, v in how.items()) and not any(
                        c in says for u, says in plain.items() if u <= lets + CLOSES for c in how):
                    plain.setdefault(lets + CLOSES, {}).update({c: self._at_rest(c) for c in how})
                    out |= {(lets + CLOSES, c): (lets, lets + CLOSES) for c in how}
                continue
            said = sorted(u for u, says in plain.items() if any(c[0] == hand and isinstance(c[1], tuple) and c[1][0] in ("drawing", "along") for c in says))
            before = max((u for u in said if u <= t), default=None)
            if before is not None and before > max((u for u, h, _ in takes if h == hand and u < t), default=-1.0):
                if before == t and plain[t].get((hand, "stays")):  # `hold` says both that it is and that it closes
                    out |= {(t, c): (t - TOUCHES, min(t - TOUCHES + CLOSES, max(lets, t + STEP))) for c in how if c in plain[t]}
                continue  # it comes as a pose has it held
            was = {c: plain[before][c] if before is not None else start.get(c, self._at_rest(c)) for c in how}
            plain.setdefault(t, {}).update(how)
            out |= {(t, c): (t - TOUCHES, min(t - TOUCHES + CLOSES, max(lets, t + STEP))) for c in how}
            if lets < math.inf and not any(t < u <= lets + CLOSES for u in said):
                plain.setdefault(lets + CLOSES, {}).update(was)
                out |= {(lets + CLOSES, c): (lets, lets + CLOSES) for c in how}
        return out

    def _on_things(self, plain: Mapping, takes: list, given: list, has: Mapping, begins: dict) -> list:
        """What each hand has or helps another to hold: `[(hand, the thing, when it is there, when it leaves it)]`. `begins` comes to have when."""
        out = []
        for t, hand, what in takes:
            if what is not None:
                ends = [u for u, h, _ in takes if h == hand and u > t] + [u for h, u in given if h == hand and u > t]
                out.append((hand, holding.held(what.of), t, min(ends, default=math.inf)))
        for hand, of in has.items():
            if ends := [u for u, h, _ in takes if h == hand] + [u for h, u in given if h == hand]:
                out.append((hand, of, -1.0, min(ends)))
        for hand in dict.fromkeys(c[0] for says in plain.values() for c in says if c[1] == "reach"):
            helps, last = None, 0.0
            for t in sorted(u for u, says in plain.items() if (hand, "reach") in says):
                says = plain[t]
                on = dict.fromkeys(holding.of_point(c[1][1].point) for c in says if says[hand, "reach"] and c[0] == hand and c[1][0] == "on" and isinstance(c[1][1], Follow) and says[c])
                of = next((o for o in on if o is not None and (o.hands or any(what is not None and holding.held(what.of) is o for *_, what in takes))), None)
                if of is not None and (has.get(hand) is of or any(h == hand and what is not None and holding.held(what.of) is of for _, h, what in takes)):
                    of = None  # it has it itself
                if helps is not None and of is not helps[0]:
                    leaves = begins.get((t, hand), begins.get(t, max(last, t - LEAVES)))
                    out.append((hand, *helps, leaves))
                    if leaves > last:  # and does not drift off it all the while
                        begins.setdefault((t, hand), leaves)
                    helps = None
                if of is not None and helps is None:
                    helps = of, t
                last = t
            if helps is not None:
                out.append((hand, *helps, math.inf))
        return out

    def _grip_for(self, hand: str, of, along=False) -> dict | None:
        """How a hand is held that has a thing, as controls, by how large that is beside the hand. `along`: that it is `round`, which may be long whatever its
        size says, a wheel by its rim."""
        names, grip = self._controls.drawings[hand], self._grips.get(hand, Grip())
        name, much = grip.holds, 1.0
        if hand in self._controls.rows and name is None:
            return None
        if name is None:
            long = self._hand_long(hand) * self._size()
            thin, wide = (min(of.box), max(of.box)) if of.box else (.5 * long, .5 * long)
            if along and wide > 2.0 * long:
                thin = 0.0
            kind = "small" if wide < .4 * long else "stick" if thin < .3 * long and wide > 3 * thin else "thing"
            name = next((n for n in HOLDS[kind] if n in names), None)
            if name is None:
                return None
            if hand in self._controls.curls and name == "hold":  # fingers go as far as it is thick
                much = min(max(1.25 - .8 * thin / long, .3), 1.3)
        return self._controls._drawing(hand, {name: much} if much != 1.0 else name, lambda _, v: v)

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
            # In the order in which the poses say it: the package has what follows from it so.
            said = dict.fromkeys(c[1] for says in (start, *plain.values()) for c in says if c[0] == hand and (c[1] in ("points", "seen", "lies") or isinstance(c[1], tuple) and c[1][0] in ("with", "turns")))
            said |= dict.fromkeys("points" for (h, _), (_, way) in self._tips.items() if h == hand and way is not None)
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
                    plain.setdefault(0.0, {})[hand, "way"] = v
                elif last is None and at is not None:
                    plain.setdefault(at + 2 * AT_ONCE, {})[hand, "way"] = v
                last = v

    def _on_it(self, says: Mapping, hand: str, of) -> set:
        return {c[1][1] for c in says if c[0] == hand and c[1][0] == "on" and isinstance(c[1][1], Follow) and holding.of_point(c[1][1].point) is of}

    def _foresees(self, plain: Mapping, start: Mapping, through) -> "_Ahead":
        return _Ahead(self._itself, plain, start, through)

    def _gripped(self, stands: "_Stands", hand: str, what, of, hand_at: tuple, there: tuple) -> list:
        off = moved(holding.back(hand_at), moved(there, of.middle()))
        has = [self._says(*c) for c in dict.fromkeys(((hand, "has"), *((hand, "has", c[1][1]) for c in self._said if c[0] == hand and c[1][0] == "has")))]
        aims, level, *has = now([self._keeps(hand), self._says(hand, "level"), *has], "how a hand is turned", instead=stands.instead)
        grip = [float(off[0]), float(off[1]), float(aims), float(level), float(max(has))]
        stands.ahead.grips[of, hand] = (*grip[:3], 1e12 + len(stands.ahead.grips))
        return grip + [0.0] * (len(holding.REST[GRIP]) - len(grip))

    def _brings(self, plain: dict, hand: str, of, grip: list, start: Mapping, after: float, until: float, lies=None, use=None, stands=None, slid=None) -> None:
        for t, says in plain.items():
            if after < t <= until and says.get((hand, "reach")):
                says |= {(hand, "has"): 1.0, (hand, "level"): 1.0} | {(hand, ("has", c[1][1])): 1.0 for c in says if c[0] == hand and c[1][0] == "on"}
        if after >= 0:
            then = min((t for t in plain if t > after and (hand, "reach") in plain[t]), default=math.inf)
            plain.setdefault(after + min(LEVEL, .5 * (then - after)) if after else 0.0, {})[hand, "level"] = 1.0
        self._tipped(plain, hand, of, start, after, until, holding.pose(lies))

    def _tipped(self, plain: dict, hand: str, of, start: Mapping, after: float, until: float, lies: tuple) -> None:
        """Has them say what of the thing is put at their places, a place on it for as long as no pose names a part of the hand or lets go, and how the hand is
        turned where that is to look some way. The hand goes by where the thing's middle was as it took it (`_middle`), and the thing may since have been moved in it."""
        tips = {t: self._tips.pop((hand, t)) for h, t in list(self._tips) if h == hand and after < t <= until}
        tip = looks = [start.get((hand, k), 0.0) if after < 0 else 0.0 for k in TIP]
        points = {k: start.get((hand, k), 0.0) if after < 0 else 0.0 for k in ("points", "way")}  # which it goes on doing until a pose says otherwise
        if not tips and not any(tip):
            return
        for t in sorted(t for t in plain if after < t <= until):
            says, (on, way) = plain[t], tips.get(t, (None, None))
            ends = on is None and ((hand, t) in self._lets or (hand, ("with", "wrist")) in says)
            if on is not None:
                its = [np.array(holding.moved(lies, tuple(p))) for p in (on.on(of), self._middle, of.middle())]
                tip, looks = (its[0] - its[1])[:2].tolist(), (its[0] - its[2])[:2].tolist()
            elif ends:
                tip = looks = [0.0, 0.0]
            if way is not None and math.hypot(*looks) < 1e-9:
                raise ValueError(f"{hand!r}: `aims` is the way from the middle of what it holds to a place on that, so say which: `\"with\"` a point of the scene on it as it is now, "
                                 "or a part of it")
            if (hand, "reach") in says or on is not None or ends:
                says |= dict(zip(((hand, k) for k in TIP), tip))
                if after >= 0:
                    plain[after].setdefault((hand, TIP[0]), tip[0]), plain[after].setdefault((hand, TIP[1]), tip[1])  # it takes it by the middle all the same
            if way is not None:
                points = {"points": 1.0, "way": way - math.atan2(looks[1], looks[0]) + self._way_drawn(hand)}
                says |= {(hand, k): v for k, v in points.items()}
            elif (hand, "points") in says:
                points = {k: says.get((hand, k), v) for k, v in points.items()}
            elif points["points"] and (ends or on is not None):
                says[hand, "points"] = points["points"] = 0.0
            elif points["points"] and (hand, "reach") in says:
                says |= {(hand, k): v for k, v in points.items()}
        self._turns_shortly(plain, start, hand)

    def _value_of(self, way, t):
        return way.at(t) if isinstance(way, Steps) else super()._value_of(way, t)

    def _placed_whole(self, pose: Pose) -> Mapping:
        plain, takes = self._takes_apart({0.0: pose})
        if takes and is_view(self):
            raise NotImplementedError(f"{self._itself!r}: in an `.animate` a hand takes nothing and lets nothing go: say `holds` in an act, `P.Act(figure, {{.8: {{{takes[0][1]!r}: ...}}}})`")
        has = self._in_hands(self._all_said())
        takes = self._uses(plain, takes, self._starts([pose]) if takes else {}, has)
        start = self._starts([pose]) if takes or has or any(c[1] in ("points", "lies", "level", "has") or c[1][0] in ("with", "round", "turns") for c in (*pose, *self._all_said()) if c[0] != "holds") else None
        if start is None:
            self._all_used()
            return super()._placed_whole(pose)
        self._says_all(plain, start, takes, has)
        self._closes(plain, takes, [], start, has, {}, self._rounds(plain, start, takes, {}))
        plain = {0.0: {c: v for t in sorted(plain) for c, v in plain[t].items()}}
        steps = self._through_hands(plain, takes, start, lambda plain: self._at_once_through(plain, start), lambda hand, t: 0.0) if takes or has else {}
        self._all_used()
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

    def soon(self, seconds, lies: Mapping | None = None) -> None:
        """These seconds will be asked for: a drawn figure is read quickly enough one by one."""

    def then(self, s: float, lies: Mapping | None = None) -> _Stands:
        it, lies = self.figure, lies or {}
        ways = self.through(self.plain)
        for c in ways:
            it._value(c)
        it._settle()
        read = lambda t, i=0: t.node.read("value", i).owner  # noqa: E731
        instead = {read(it._value(c)): float(w(np.array([s]))[0]) for c, w in ways.items() if it._has(c)} | self.beside(s)
        for (of, hand), grip in self.grips.items():
            n = of.number(it, hand)
            instead |= {read(of.kept[KEEP, n, i]): float(v(np.array([s]))[0]) if callable(v) else v for i, v in enumerate(grip)}
        for (hand, on), pair in it._on_held.items():
            if (of := holding.of_point(on.point)) is None:
                continue
            how = lies.get((of, hand)) or (lies.get(of) if any(f() is it and h == hand for f, h in of.hands) else None) or of.aside_now(it, hand)
            instead |= dict(zip((read(pair, 0), read(pair, 1)), it._beside_now(of, hand, on, how, instead)))
        return _Stands(self, instead)

    @classmethod
    def of(cls, act, without=()) -> "_Ahead":
        """The same of an act that has been worked out. `without`: controls that are left as they are at this line."""
        ways = {c: w for c, w in {**act._stay, **act._ways}.items() if c[1] not in without}
        it = cls(act._rig._itself, None, act._start, lambda plain: ways)
        it.when, it.ways, it.beside = act._how.get("when"), ways, act._beside
        for c, w in ways.items():
            if c[0] == "holds" and c[1][2] == holding.GRIP and c[1][3] < 3:
                of, n, _, i = c[1]
                if of.hands[n - 1][0]() is it.figure:
                    it.grips.setdefault((of, of.hands[n - 1][1]), [0.0, 0.0, 0.0, 1e12 + n])[i] = w
        return it

    when = None

    @staticmethod
    def beside(s: float) -> dict:
        """What else of its play has made of the values by then."""
        return {}

    def lies(self, s: float) -> dict:
        """Where the things are at a second that its figure's hands are ever on, for each of these, by all that is known of the hands that have them in this play."""
        out, when, it = {}, self.when, self.figure
        for hand, of in {(hand, of) for hand, on in it._on_held if (of := holding.of_point(on.point)) is not None} if when is not None and when.play is not None else ():
            plans = [(when.own(w.seconds(t)), w, n, where) for w, rows in of.plans.items() if w is when or when.beside(w) for n, t, where in rows]
            for t, w, n, where in sorted(plans, key=lambda e: -e[0]):
                f, its = of.hands[n - 1]
                if t > s + 1e-6:
                    continue
                if w is when and f() is it and its == hand:  # that has it from where it was
                    got = holding.pose([float(self.ways[c](np.array([s]))[0]) if (c := ("holds", (of, n, holding.AT, i))) in self.ways else r for i, r in enumerate(holding.REST[holding.AT])])
                else:
                    got = where(s if w is when else w.own(when.seconds(s)))
                if got is not None:
                    out[of, hand] = got
                    break
        return out

    def now(self, values, what: str, s: float) -> np.ndarray:
        """What values are at a second of the act."""
        return now(values, what, instead=self.then(s, self.lies(s)).instead)

    def at(self, hand: str, stands: _Stands) -> tuple:
        """Where a hand then is in the scene, and how it is turned."""
        p, q = self.figure._limb_at(hand)
        got = now([*p, *q], "where a hand is", instead=stands.instead).tolist()
        return tuple(got[:3]), tuple(got[3:])


def _above(skeleton, joint: str) -> list[str]:
    out = []
    while (joint := skeleton.parent[joint]) is not None:
        out.append(joint)
    return out


def _of(shape: Mapping, finger: str, i: int) -> float:
    return shape[finger][i]


#: What a pose says that has a hand let go of what it is round.
LETS = "round", None


def _takes(c) -> bool:
    return isinstance(c[1], tuple) and c[1][0] == "holds"


def _wrapped(a):
    return X.arctan2(X.sin(a), X.cos(a))


__all__ = ["DrawnHands", "Grip", "LIES", "PARTS"]
