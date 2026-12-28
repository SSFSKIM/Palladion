"""Joints that carry one another, and hands and feet that reach.

**A joint turns all that hangs from it.** What a pose holds of a joint is four things: `turn`, what hangs from the joint
against how it hung at rest; `swing`, the bone that leads to the joint, by itself, so that a back can lean and leave the legs
that hang from the same hips; `stretch`, how long that bone is against its rest; and `shift`, how far the joint has moved out
of its place on what carries it, a shoulder that shrugs or a pupil that looks. The body itself turns about its back besides,
`twist`, said of the joint that carries the shoulders or the hips: its left one comes forward by a positive number. A number is the same gesture on both sides: a left
arm raised by 90 degrees and a right one raised by 90 degrees mirror each other, and a shift to positive x is outwards on both.

**A reach** puts the end of two bones on a point: a hand on a handle, a foot on the ground. It is blended with what the
pose says, in the angles, so a hand goes over to the handle on an arc and its bones keep their lengths all the way.

`Skeleton.solve` works in numbers (`m=numpy`) and in expressions alike, and there is no memory in it: a frame's joints
are a function of that frame's values."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Callable, Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

SIDES = ("left", "right")
#: How far from the back's line a shoulder and a hip lie before and behind the picture, for a figure seen from the side; in legs.
SHOULDERS, HIPS = .19, .16
#: By how much two bones may turn from one to the other that are drawn as one straight limb, 3 degrees of two as long as each other.
IN_LINE = .026
#: What a quarter turn takes of the square of how far apart two shoulders are that are seen from the front.
NEARER = .6


class Placed(NamedTuple):
    """A joint in a pose: where it is, and how far what hangs from it has turned from its rest, counterclockwise."""

    x: object
    y: object
    turn: object


class Carries(NamedTuple):
    """The two limbs of a kind that hang from one joint of the body by first joints of their own, a shoulder or a hip each."""

    on: str  #: that joint
    tops: tuple[str, str]  #: their first joints, left and right
    wide: float  #: how far each is from the back's line
    side: int  #: of a figure that faces us, the sign of x where the left one is; it is below 0 for one seen from behind


@dataclass(frozen=True)
class Reach:
    """The joint `end` goes to `to`, a point; `weight` 0 leaves the pose as it is and 1 is there. `bend` is the side the
    middle joint goes to, 1 left of the way from the first joint to the end and -1 right, or between them for a limb seen
    turned about that way, its bones foreshortened, so that the side can change without a jump; a function `(x, y, m)` of that
    way's direction, as `hanging` is; left out, the side it has at rest, and for a limb drawn straight outwards and down. Within the share `soft` of its length before straight the limb falls behind the point, so that the middle joint
    never snaps; of what it then misses, `stretch` is made up by longer bones (1: the end always arrives). `turn`: how far
    what hangs from the end is turned from its rest, whatever the limb does: a foot flat on the ground.

    `cut` is the one direction the limb never passes through, since it goes round to it from both sides: a limb that went on
    past it would have to turn about by a whole circle at once. It is an angle of the figure's from where the limb lay at rest,
    and turns with what carries the limb; for an arm, unless given, behind the back and up.

    `eases`, (a length, a width): a limb that is nearly straight at that length bends evenly as the way gets shorter than it, where one of
    bones that keep their length would have its middle joint shoot out; its bones are up to a third of the width shorter meanwhile.

    `part`: what of the end goes to `to`, as it was drawn against the joint, a palm. `level`, (an angle, an amount): what the end's own turn is told
    against, by so much this angle and else its bone. `bent`, (an angle, an angle, a length, an amount): by so much its two bones are turned so far from their rest, wherever `to` is,
    and the second is so long, of what it is."""

    end: str
    to: Sequence
    weight: object = 1.0
    bend: object = None
    soft: object = .06
    stretch: float = 0.0
    turn: object = None
    cut: float = -.75 * math.pi
    eases: tuple | None = None
    part: tuple | None = None
    level: tuple | None = None
    bent: tuple | None = None


def hanging(out: float) -> Callable:
    """Where the elbow of somebody who faces us goes, for `Reach.bend`: outwards while the arm hangs, and down once it reaches
    to the side or up. `out`: the sign of x that is outwards. In between the elbow comes towards us."""
    def side(x, y, m):
        # What lies left of the way (-y, x) against outwards and down, over some 30 degrees from the one side to the other.
        v = 4.0 * (-y * (.5 * out) - .87 * x)
        return v / m.sqrt(1 + v * v)

    return side


@dataclass(frozen=True)
class Moves:
    """All that `Skeleton.solve` is told of a pose. Two of them add up, a walk and a wave."""

    turn: Mapping[str, object] = field(default_factory=dict)
    swing: Mapping[str, object] = field(default_factory=dict)
    stretch: Mapping[str, object] = field(default_factory=dict)
    shift: Mapping[str, tuple] = field(default_factory=dict)
    reaches: tuple[Reach, ...] = ()
    at: tuple = (0.0, 0.0)
    twist: Mapping[str, object] = field(default_factory=dict)

    @staticmethod
    def said(controls: Mapping[tuple, object]) -> "Moves":
        """The joints' part of what a pose says, `{(joint, "turn" | "swing" | "stretch" | "twist" | "x" | "y"): value}`."""
        out = {"turn": {}, "swing": {}, "stretch": {}, "twist": {}}
        shift: dict = {}
        for (joint, what), v in controls.items():
            if what in out:
                out[what][joint] = v
            elif what in ("x", "y"):
                shift.setdefault(joint, [0.0, 0.0])["xy".index(what)] = v
        return Moves(**out, shift={j: tuple(v) for j, v in shift.items()})

    def __add__(self, other: "Moves") -> "Moves":
        def both(a, b, how):
            return {**a, **{j: how(a[j], v) if j in a else v for j, v in b.items()}}

        plus = lambda a, b: a + b  # noqa: E731
        return Moves(both(self.turn, other.turn, plus), both(self.swing, other.swing, plus), both(self.stretch, other.stretch, lambda a, b: a * b),
                     both(self.shift, other.shift, lambda a, b: (a[0] + b[0], a[1] + b[1])), self.reaches + other.reaches,
                     (self.at[0] + other.at[0], self.at[1] + other.at[1]), both(self.twist, other.twist, plus))


class Skeleton:
    """`joints`: a place for each name. `chains`: each a name and the joints along it, `"hips chest neck head"` or a list, every
    joint hanging from the one before it. `sides`: the chains there are two of. The figure faces us, so a joint typed on the
    side of positive x from the root is its left one; the other side is its mirror picture, and the names are "left arm" and
    "right arm", "left hand" and "right hand" from then on. A chain's first joint is what it hangs from and stays one.

    `profile="right"` or `"left"` is a figure seen from the side, looking that way: its left and right joints lie one behind the
    other, and an angle turns both the same way. In any view a joint of a side may be typed by its own name, "right hand" beside "hand", where the two sides are
    not one picture."""

    def __init__(self, joints: Mapping[str, Sequence[float]], chains: Mapping[str, str | Sequence[str]] | None = None,
                 sides: Iterable[str] = (), *, profile: str | None = None):
        if profile not in (None, *SIDES):
            raise ValueError(f'profile: a figure seen from the side looks to the "left" or to the "right", not {profile!r}')
        self.profile = {None: 0, "right": 1, "left": -1}[profile]  # the sign of x where it looks
        rest = {n: (float(p[0]), float(p[1])) for n, p in joints.items()}
        along = {c: tuple(js.split() if isinstance(js, str) else js) for c, js in (chains or {}).items()}
        sides = (sides,) if isinstance(sides, str) else tuple(sides)
        own = {n: rest.pop(n) for n in [*rest] if n.startswith(tuple(s + " " for s in SIDES))}  # typed for one side
        for n, p in own.items():
            rest.setdefault(n.split(" ", 1)[1], p)
        for c, js in along.items():
            for j in js:
                if j not in rest:
                    raise ValueError(f"the chain {c!r} names a joint {j!r}, which has no place; there are {_list(rest)}")
            if len(js) < 2:
                raise ValueError(f"the chain {c!r} has {len(js)} joint: a chain leads from one joint to others")
        for c in sides:
            if c not in along:
                raise ValueError(f"sides: there is no chain {c!r}; there are {_list(along)}")
        if both := set(rest) & set(along):
            raise ValueError(f"{sorted(both)[0]!r} is a joint and a chain: a pose would not say which it means")
        root = self._parents(rest, along)[1]
        two = dict.fromkeys(j for c in sides for j in along[c][1:])
        for n in own:
            if n.split(" ", 1)[1] not in two:
                raise ValueError(f"the joint {n!r}: no chain in `sides` holds {n.split(' ', 1)[1]!r}, so there is one of it")
        axis = rest[root][0]
        self.rest: dict[str, tuple[float, float]] = {}
        self.side: dict[str, int] = {}  # 1 for a joint whose angles are counterclockwise, -1 for a right one
        for n, (x, y) in rest.items():
            if n not in two:
                self.rest[n], self.side[n] = (x, y), 1
                continue
            for s, name in zip((1, -1), SIDES):
                self.rest[f"{name} {n}"] = own.get(f"{name} {n}") or ((x, y) if profile else (axis + s * abs(x - axis), y))
                self.side[f"{name} {n}"] = 1 if profile else s
        self.chains: dict[str, tuple[str, ...]] = {}
        for c, js in along.items():
            if c in sides:
                for name in SIDES:
                    self.chains[f"{name} {c}"] = tuple(f"{name} {j}" if j in two else j for j in js)
            elif odd := [j for j in js if j in two]:
                raise ValueError(f"the chain {c!r} holds {odd[0]!r}, which there are two of: name {c!r} in `sides` too")
            else:
                self.chains[c] = js
        self.parent, self.root = self._parents(self.rest, self.chains)
        #: Every joint after the one it hangs from.
        self.order = tuple(self._down(self.root))
        if lost := [n for n in self.rest if n not in self.order]:
            raise ValueError(f"the chains go round in a circle: {_list(lost)} hang from one another and not from {self.root!r}")
        stretch = {c for k, (c, js) in enumerate(self.chains.items())
                   if any(_within(js, other) and (len(js) < len(other) or n < k) for n, other in enumerate(self.chains.values()) if n != k)}
        #: The chain that is its back, whichever was named first; None where all its chains come in pairs.
        self.back = self._back([c for c in self.chains if c not in stretch])
        #: The joints a chain moves: those no chain before it has, and the one that carries the figure is the back's. What a chain hangs from is another's. One
        #: that is a stretch of a longer one, a forearm beside its arm, moves none by itself: it is a name for joints of that (`find`).
        self.own: dict[str, tuple[str, ...]] = {}
        taken = {self.root} if self.back else set()
        for c, js in self.chains.items():
            self.own[c] = () if c in stretch else tuple(j for i, j in enumerate(js) if j not in taken and (i or self.parent[j] is None) or j == self.root and c == self.back)
            taken |= set(self.own[c])
        #: The pairs of limbs that the body carries by shoulders or hips of their own, each under its left first joint; and the joints they hang from.
        self.carries: dict[str, Carries] = self._carrying()
        self.carriers = tuple(j for j in self.order if any(c.on == j for c in self.carries.values()))

    def _back(self, among: Sequence[str]) -> str | None:
        """Of the chains from the root that there is one of, a back, a tail, the one that most limbs hang from farther on; else the one that leads highest."""
        firsts = [set(_up_from(self, js[0])) for c, js in self.chains.items() if c.startswith(SIDES)]
        return max((c for c in among if self.chains[c][0] == self.root and not c.startswith(SIDES)), default=None,
                   key=lambda c: (sum(self.chains[c][1] in up for up in firsts), self.rest[self.chains[c][-1]][1]))

    def _carrying(self) -> dict[str, Carries]:
        pairs = []
        for c in self.chains:
            name, other = c.removeprefix("left "), "right " + c.removeprefix("left ")
            if c == name or other not in self.chains:
                continue
            try:
                two = self.limb(c), self.limb(other)
            except ValueError:  # an ear, or an arm that is cut off at the elbow
                continue
            long = min(sum(math.hypot(*self.bone(j)) for j in limb[1:]) for limb in two)
            pairs.append((c, tuple(limb[0] for limb in two), long, self.rest[two[0][2]][1], two[0][1].split()[-1] == "knee"))
        if not pairs:
            return {}
        legs, _, leg, *_ = min(pairs, key=lambda p: p[3])  # what stands lowest, with hips of its own or not
        out = {}
        for c, (top, across), _, _, knee in pairs:
            on = self.parent[top]
            if top not in self.own[c] or on is None or on != self.parent[across] or top == across:
                continue
            wide, off = (HIPS if c == legs and (len(pairs) > 1 or knee) else SHOULDERS) * leg, self.rest[top][0] - self.rest[on][0]
            if self.profile:
                out[top] = Carries(on, (top, across), wide, 1)
            elif abs(off) > .35 * wide:  # drawn from the front; with both in one place, it is seen from the side and nobody has said so
                out[top] = Carries(on, (top, across), abs(off), 1 if off > 0 else -1)
        return out

    def limbs(self) -> set[str]:
        """The joints of all that there is one of on each side, from its own first one on."""
        firsts = [next((j for j in self.own[c] if self.parent[j] is not None), None) for c in self.chains if c.startswith(SIDES)]
        return {j for top in firsts if top is not None for j in self._down(top)}

    @staticmethod
    def _parents(rest, chains) -> tuple[dict[str, str | None], str]:
        parent: dict[str, str | None] = {}
        for c, js in chains.items():
            for a, b in zip(js, js[1:]):
                if parent.setdefault(b, a) != a:
                    raise ValueError(f"the joint {b!r} hangs from {parent[b]!r} and, in the chain {c!r}, from {a!r}")
        loose = [n for n in rest if n not in parent]
        if len(loose) != 1:
            alone = [n for n in loose if not any(n in js for js in chains.values())]
            if alone and len(rest) > 1:
                raise ValueError(f"the joint {alone[0]!r} is in no chain: name what it hangs from")
            raise ValueError("the chains go round in a circle" if not loose else
                             f"one joint carries all the others, and here {_list(loose)} hang from nothing")
        return {n: parent.get(n) for n in rest}, loose[0]

    @property
    def ends(self) -> tuple[str, ...]:
        """The joints with two bones above them, which can be put at a place."""
        return tuple(n for n, p in self.parent.items() if p and self.parent[p])

    def _down(self, joint: str):
        yield joint
        for n, p in self.parent.items():
            if p == joint:
                yield from self._down(n)

    def bone(self, joint: str) -> tuple[float, float]:
        """The way at rest from what a joint hangs from to the joint."""
        (x, y), (a, b) = self.rest[joint], self.rest[self.parent[joint]]
        return x - a, y - b

    def limb(self, chain: str) -> tuple[str, str, str]:
        """The three joints by which a chain bends: hip, knee and foot, or shoulder, elbow and hand. They are the first three
        of its own, the last of what carries it where it has two; or those about the joint called knee or elbow. What comes
        after them, toes or fingers, hangs from the third."""
        js, own = self.chains[chain], [j for j in self.own[chain] if self.parent[j]]
        middle = next((j for j in own if j.split()[-1] in ("knee", "elbow")), own[-2 if len(own) == 2 else 1] if len(own) > 1 else None)
        k = js.index(middle) if middle else 0
        if not 0 < k < len(js) - 1:
            raise ValueError(f"the chain {chain!r} is no limb: it takes two bones to bend, and its own joints are {_list(own)}")
        return js[k - 1], middle, js[k + 1]

    def drawn_turn(self, end: str) -> float:
        """How far the bone to `end` is turned from the one before it at rest."""
        (ax, ay), (bx, by) = self.bone(self.parent[end]), self.bone(end)
        return math.atan2(ax * by - ay * bx, ax * bx + ay * by)

    def bends(self, end: str) -> int:
        """The side the joint before `end` lies on at rest, 1 left of the way to `end`; 0 where the two bones are in a line."""
        turned = self._turned(end)
        return (turned > 0) - (turned < 0) if abs(turned) > 1e-6 else 0

    def _turned(self, end: str) -> float:
        """How far the bone to `end` turns to the left from the one before it, against how long both are."""
        (ax, ay), (bx, by) = self.bone(self.parent[end]), self.bone(end)
        return (bx * ay - by * ax) / (ax * ax + ay * ay + bx * bx + by * by or 1.0)

    def drawn_side(self, end: str) -> float:
        """The side the joint before `end` goes to when nobody says one: where it was drawn, and of a limb that is as straight as a hand draws one outwards; seen from the side a
        knee goes forwards and an elbow back."""
        (ax, ay), (bx, by), elbow = self.bone(self.parent[end]), self.bone(end), self.parent[end].split()[-1] == "elbow"
        whole, out = math.atan2(ay + by, ax + bx), (-self.profile if elbow else self.profile) or self.side[end]
        return float((abs(self._turned(end)) > IN_LINE and self.bends(end)) or (1 if -out * math.sin(whole) - 1.3 * math.cos(whole) >= 0 else -1))

    def find(self, name: str) -> tuple[str, ...]:
        """The joints a name stands for: a joint, or those a chain moves; a stretch of another chain, those it leads to."""
        if name in self.rest:
            return (name,)
        if name in self.own:
            return self.own[name] or self.chains[name][1:]
        raise KeyError(f"no joint or chain {name!r}: " + _near(name, (*self.rest, *self.chains)))

    def along(self, chain: str) -> tuple[str, ...]:
        """The joints that a drawing on a chain bends about: its own, and what they hang from where that makes one bone; all of a stretch of
        another chain."""
        own = self.own[chain] or self.chains[chain]
        return own if len(own) > 1 else (self.parent[own[0]], *own)

    # -- a pose ----------------------------------------------------------------------------
    def solve(self, turn: Mapping[str, object] | None = None, *, swing: Mapping[str, object] | None = None,
              stretch: Mapping[str, object] | None = None, shift: Mapping[str, Sequence] | None = None,
              reaches: Sequence[Reach] = (), at: Sequence = (0.0, 0.0), m=X,
              keep: Callable[[str, str, tuple], tuple] = lambda kind, joint, v: v,
              loose: Mapping[str, Callable] | None = None) -> dict[str, Placed]:
        """Where every joint is. The angles are the figure's (a right arm's mirrored), `at` how far the root stands from its
        rest. Later reaches may stand on earlier ones' limbs. `keep(kind, joint, values)` is handed each "turn" and "place", and how
        far a joint is "moved" out of its place, and what a hand's bone "aims" at, once it is made and gives back what to go on with: a tracker's reads, so that nothing is worked out twice. `loose`: for a
        joint whose bone hangs loose, its turn from where the bone is held, what carries it, and how the pose has it lie on that."""
        turn, swing, stretch, shift = turn or {}, swing or {}, stretch or {}, shift or {}
        for given in (turn, swing, stretch, shift):
            if odd := [j for j in given if j not in self.rest]:
                self.find(odd[0])
                raise ValueError(f"{odd[0]!r} is a chain: a pose says it joint by joint")
        by_end = {}
        for r in reaches:
            if r.end not in self.rest or self.parent[r.end] is None or self.parent[self.parent[r.end]] is None:
                self.find(r.end)
                raise ValueError(f"{r.end!r} can't reach: it takes two bones to bend, and it has fewer above it")
            if r.end in by_end:
                raise ValueError(f"{r.end!r} reaches for two points at once")
            for n in (self.parent[r.end], r.end):
                if self.bone(n) == (0, 0):
                    raise ValueError(f"{r.end!r} can't reach: {n!r} and {self.parent[n]!r} stand on one place, with no bone between them")
            by_end[r.end] = r
        first: dict[str, list[str]] = {}
        for e in by_end:
            first.setdefault(self.parent[self.parent[e]], []).append(e)
        kids = {j: [n for n, p in self.parent.items() if p == j] for j in self.order}
        out: dict[str, Placed] = {}
        turned: dict[str, object] = {}  # what a reach makes of a joint's whole turn, of a bone's, and of its length
        aimed: dict[str, object] = {}
        length: dict[str, object] = {}

        def angle(j, given):
            v = given.get(j, 0.0)
            return v if self.side[j] > 0 else -v

        def over(free, to, weight):  # both are told from the same rest, so there is one way from the one to the other
            return to if _plain(weight) and weight == 1 else free + weight * (to - free)

        for j in self.order:
            p = self.parent[j]
            if p is None:
                dx, dy = shift.get(j, (0.0, 0.0))
                place, base = (self.rest[j][0] + at[0] + dx, self.rest[j][1] + at[1] + dy), 0.0
            else:
                up, (bx, by) = out[p], self.bone(j)
                base = aimed.get(j, up.turn + angle(j, swing)) if not loose or j not in loose else loose[j](up, angle(j, swing))
                long, c, s = length.get(j, stretch.get(j, 1.0)), _cos(base, m), _sin(base, m)
                place = up.x + long * (c * bx - s * by), up.y + long * (s * bx + c * by)
                if j in shift:
                    (dx, dy), c, s = shift[j], _cos(up.turn, m), _sin(up.turn, m)
                    dx = dx if self.side[j] > 0 else -dx
                    off = keep("moved", j, (c * dx - s * dy, s * dx + c * dy))
                    place = place[0] + off[0], place[1] + off[1]
            place = keep("place", j, place)
            total = base + angle(j, turn)
            if (aim := turned.get(j)) is not None:
                total = over(total, *aim)
            for e in first.get(j, ()):
                r, q = by_end[e], self.parent[e]
                (to_q, k_q), (to_e, k_e) = self._two(r, place, base, stretch, m, angle(e, turn))
                if r.bent is not None:
                    up, on, long, much = r.bent
                    to_q, to_e = to_q + much * _wrap(up - to_q, m), to_e + much * _wrap(on - to_e, m)
                    k_q, k_e = k_q + much * (stretch.get(q, 1.0) - k_q), k_e + much * (long * stretch.get(e, 1.0) - k_e)
                if kids[j] == [q]:  # the limb is all that hangs from it, and turns with it
                    total = over(total, to_q - angle(q, swing), r.weight)
                else:
                    aimed[q] = over(total + angle(q, swing), to_q, r.weight)
                turned[q] = to_e - angle(e, swing), r.weight
                for n, k in ((q, k_q), (e, k_e)):
                    length[n] = over(stretch.get(n, 1.0), k, r.weight)
            if (r := by_end.get(j)) and r.level is not None:
                (base,), (to, much) = keep("aims", j, (base,)), r.level
                total = total + much * r.weight * _wrap(to - base, m)
            if (r := by_end.get(j)) and r.turn is not None:
                total = total + r.weight * _wrap(r.turn * self.side[j] - total, m)  # no ankle turns by half a circle
            (total,) = keep("turn", j, (total,))
            out[j] = Placed(*place, total)
        return out

    def placed(self, moves: Moves, m=X, **keep) -> dict[str, Placed]:
        """Where every joint is, all that makes the pose in one value."""
        return self.solve(moves.turn, swing=moves.swing, stretch=moves.stretch, shift=self.shifts(moves, m), reaches=moves.reaches, at=moves.at, m=m, **keep)

    def twisted(self, moves: Moves, pair: str):
        """How far the body is turned about its back where it carries a pair of limbs, the left one forward: what is said of the joint they hang
        from holds for all that hang there, and a walk says it of the shoulders and of the hips."""
        said = [v for j in (self.carries[pair].on, pair) if (v := moves.twist.get(j)) is not None]
        return sum(said[1:], said[0]) if said else 0.0

    def shifts(self, moves: Moves, m=X) -> dict[str, tuple]:
        """How far each joint is out of its place on what carries it, with what the body's turns about its back do: from the side one shoulder
        goes forward and the other back, and from the front both come nearer to the middle."""
        out = dict(moves.shift)
        for j in moves.twist:
            if j not in self.carriers and j not in self.carries:
                self.find(j)
                raise ValueError(f"{j!r} carries no two limbs, so it has nothing to turn about the back" + (f"; {_list(self.carriers)} do" if self.carriers else ""))
        for pair, c in self.carries.items():
            twist = self.twisted(moves, pair)
            if _plain(twist) and twist == 0:
                continue
            sine = _sin(twist, m)
            far = self.profile * c.wide * sine if self.profile else c.side * c.wide * ((math.sqrt if _plain(twist) else m.sqrt)(1 - NEARER * sine * sine) - 1)
            for top, by in zip(c.tops, (far, -far if self.profile else far)):
                x, y = out.get(top, (0.0, 0.0))
                out[top] = x + by, y
        return out

    def _two(self, r: Reach, at, base, stretch, m, turn=0.0) -> tuple[tuple, tuple]:
        """The two bones that lead from `at` to the point: for each, how far it is turned from its rest and how long it is
        against it. `base`: how far what carries them has turned; `turn`: how far the end is against its bone."""
        q = self.parent[r.end]
        (ax, ay), (bx, by) = self.bone(q), self.bone(r.end)
        l1, l2 = math.hypot(ax, ay) * stretch.get(q, 1.0), math.hypot(bx, by) * stretch.get(r.end, 1.0)
        aims, drawn = None, math.hypot(bx, by)
        if r.part is not None:  # the bone goes on to there, as the end is turned against it
            (px, py), k, c, s = r.part, stretch.get(r.end, 1.0), _cos(turn, m), _sin(turn, m)
            ex, ey = bx * k + c * px - s * py, by * k + s * px + c * py
            aims, long = m.arctan2(ey, ex), m.sqrt(ex * ex + ey * ey)
            l2, drawn = long, long / k
        full = l1 + l2
        vx, vy = r.to[0] - at[0], r.to[1] - at[1]
        d = m.sqrt(vx * vx + vy * vy + 1e-18)
        soft = (max(r.soft, 1e-6) if _plain(r.soft) else m.maximum(r.soft, 1e-6)) * full
        near = m.where(d <= full - soft, d, full - soft * m.exp((full - soft - m.maximum(d, full - soft)) / soft))
        near = m.maximum(near, abs(l1 - l2) + 1e-6 * full)
        if r.stretch:
            k = 1 + r.stretch * (m.maximum(d / near, 1.0) - 1)
            l1, l2, near = l1 * k, l2 * k, near * k
        if r.eases is not None:
            less = m.maximum(r.eases[0] - near, 0.0)
            k = near / (near + less * m.exp(-less / m.maximum(r.eases[1], 1e-9)))
            l1, l2 = l1 * k, l2 * k
        along = (l1 * l1 - l2 * l2 + near * near) / (2 * near)
        first, second, whole = math.atan2(ay, ax), math.atan2(by, bx), math.atan2(ay + by, ax + bx)
        out = self.profile or self.side[r.end]
        bend = r.bend
        if bend is None:
            bend = self.drawn_side(r.end)
        elif callable(bend):
            bend = bend(vx / d, vy / d, m)
        across = bend * m.sqrt(m.maximum(l1 * l1 - along * along, 0.0))
        rest = near - along
        # The direction, counted from across from the cut: the limb's turn then goes on evenly wherever the point goes.
        middle = first + math.remainder(whole - first, 2 * math.pi) + base + out * (r.cut + math.pi)
        c, s = _cos(middle, m), _sin(middle, m)
        way = middle + m.arctan2(c * vy - s * vx, c * vx + s * vy)
        a, b = m.arctan2(across, along), m.arctan2(across, rest)
        turned = way + a - first
        less = math.remainder(second - first, 2 * math.pi) if aims is None else _wrap(aims - first, m)
        return ((turned, m.sqrt(along * along + across * across) / math.hypot(ax, ay)),
                (turned - a - b - less, m.sqrt(rest * rest + across * across) / drawn))


def _within(js: Sequence[str], other: Sequence[str]) -> bool:
    """Whether a chain's joints follow one another so in another."""
    return any(tuple(other[k:k + len(js)]) == tuple(js) for k in range(len(other) - len(js) + 1))


def _up_from(s: Skeleton, joint: str) -> list[str]:
    """A joint, and all it hangs from up to the root."""
    out = [joint]
    while s.parent[out[-1]] is not None:
        out.append(s.parent[out[-1]])
    return out


def _list(names) -> str:
    return ", ".join(map(repr, names))


def _near(name, there, besides=()) -> str:
    """For a message: the names most like one that isn't there, those `besides` among them, or all there are."""
    import difflib

    there = [str(n) for n in there]
    near = difflib.get_close_matches(str(name), [*there, *besides], 3, .5) or [n for n in there if n.endswith(f" {name}")]
    return f"did you mean {_list(near)}?" if near else f"there are {_list(there)}"


def _plain(v) -> bool:
    return isinstance(v, (int, float, np.floating))


def _cos(v, m):
    return math.cos(v) if _plain(v) else m.cos(v)


def _sin(v, m):
    return math.sin(v) if _plain(v) else m.sin(v)


def _wrap(a, m):
    """An angle by the shorter way round."""
    return m.arctan2(_sin(a, m), _cos(a, m))
