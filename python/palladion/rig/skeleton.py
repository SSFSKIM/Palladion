"""Joints that carry one another, and hands and feet that reach.

**A joint turns all that hangs from it.** What a pose holds of a joint is four things: `turn`, what hangs from the joint
against how it hung at rest; `swing`, the bone that leads to the joint, by itself, so that a back can lean and leave the legs
that hang from the same hips; `stretch`, how long that bone is against its rest; and `shift`, how far the joint has moved out
of its place on what carries it, a shoulder that shrugs or a pupil that looks. A number is the same gesture on both sides: a left
arm raised by 90 degrees and a right one raised by 90 degrees mirror each other, and a shift to positive x is outwards on both.

**A reach** puts the end of two bones on a point: a hand on a handle, a foot on the ground. It is blended with what the
pose says, in the angles, so a hand goes over to the handle on an arc and its bones keep their lengths all the way.

`Skeleton.solve` works in numbers (`m=numpy`) and in expressions alike, and there is no memory in it: a frame's joints
are a function of that frame's values."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Callable, Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

SIDES = ("left", "right")


class Placed(NamedTuple):
    """A joint in a pose: where it is, and how far what hangs from it has turned from its rest, counterclockwise."""

    x: object
    y: object
    turn: object


@dataclass(frozen=True)
class Reach:
    """The joint `end` goes to `to`, a point; `weight` 0 leaves the pose as it is and 1 is there. `bend` is the side the
    middle joint goes to, 1 left of the way from the first joint to the end and -1 right, or between them for a limb seen
    turned about that way, its bones foreshortened, so that the side can change without a jump; left out, the side it has at
    rest. Within the share `soft` of its length before straight the limb falls behind the point, so that the middle joint
    never snaps; of what it then misses, `stretch` is made up by longer bones (1: the end always arrives). `turn`: how far
    what hangs from the end is turned from its rest, whatever the limb does: a foot flat on the ground."""

    end: str
    to: Sequence
    weight: object = 1.0
    bend: object = None
    soft: float = .06
    stretch: float = 0.0
    turn: object = None


class Skeleton:
    """`joints`: a place for each name. `chains`: each a name and the joints along it, `"hips chest neck head"` or a list, every
    joint hanging from the one before it. `sides`: the chains there are two of. The figure faces us, so a joint typed on the
    side of positive x from the root is its left one; the other side is its mirror picture, and the names are "left arm" and
    "right arm", "left hand" and "right hand" from then on. A chain's first joint is what it hangs from and stays one.

    `profile=True` is a figure seen from the side: its left and right joints lie one behind the other, and an angle turns both
    the same way. In any view a joint of a side may be typed by its own name, "right hand" beside "hand", where the two sides are
    not one picture."""

    def __init__(self, joints: Mapping[str, Sequence[float]], chains: Mapping[str, str | Sequence[str]] | None = None,
                 sides: Iterable[str] = (), *, profile: bool = False):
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
        #: The joints a chain moves: those no chain before it has.
        self.own: dict[str, tuple[str, ...]] = {}
        taken: set[str] = set()
        for c, js in self.chains.items():
            self.own[c] = tuple(j for j in js if j not in taken)
            taken |= set(js)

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

    def _down(self, joint: str):
        yield joint
        for n, p in self.parent.items():
            if p == joint:
                yield from self._down(n)

    def bone(self, joint: str) -> tuple[float, float]:
        """The way at rest from what a joint hangs from to the joint."""
        (x, y), (a, b) = self.rest[joint], self.rest[self.parent[joint]]
        return x - a, y - b

    def find(self, name: str) -> tuple[str, ...]:
        """The joints a name stands for: a joint, or those a chain moves."""
        if name in self.rest:
            return (name,)
        if name in self.own:
            return self.own[name]
        import difflib

        near = difflib.get_close_matches(name, [*self.rest, *self.chains], 3) or [n for n in (*self.rest, *self.chains) if n.endswith(name)]
        raise KeyError(f"no joint or chain {name!r}: " + (f"did you mean {_list(near)}?" if near else f"there are {_list((*self.rest, *self.chains))}"))

    # -- a pose ----------------------------------------------------------------------------
    def solve(self, turn: Mapping[str, object] | None = None, *, swing: Mapping[str, object] | None = None,
              stretch: Mapping[str, object] | None = None, shift: Mapping[str, Sequence] | None = None,
              reaches: Sequence[Reach] = (), at: Sequence = (0.0, 0.0), m=X,
              keep: Callable[[str, str, tuple], tuple] = lambda kind, joint, v: v) -> dict[str, Placed]:
        """Where every joint is. The angles are the figure's (a right arm's mirrored), `at` how far the root stands from its
        rest. Later reaches may stand on earlier ones' limbs. `keep(kind, joint, values)` is handed each "turn" and "place"
        once it is made and gives back what to go on with: a tracker's reads, so that nothing is worked out twice."""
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

        def over(free, to, weight):
            return free + weight * _wrap(to - free, m)  # by the shorter way

        for j in self.order:
            p = self.parent[j]
            if p is None:
                place, base = (self.rest[j][0] + at[0], self.rest[j][1] + at[1]), 0.0
            else:
                up, (bx, by) = out[p], self.bone(j)
                base = aimed.get(j, up.turn + angle(j, swing))
                long, c, s = length.get(j, stretch.get(j, 1.0)), _cos(base, m), _sin(base, m)
                place = up.x + long * (c * bx - s * by), up.y + long * (s * bx + c * by)
                if j in shift:
                    (dx, dy), c, s = shift[j], _cos(up.turn, m), _sin(up.turn, m)
                    dx = dx if self.side[j] > 0 else -dx
                    place = place[0] + c * dx - s * dy, place[1] + s * dx + c * dy
            place = keep("place", j, place)
            total = base + angle(j, turn)
            if (aim := turned.get(j)) is not None:
                total = over(total, *aim)
            for e in first.get(j, ()):
                r, q = by_end[e], self.parent[e]
                (to_q, k_q), (to_e, k_e) = self._two(r, place, stretch, m)
                if kids[j] == [q]:  # the limb is all that hangs from it, and turns with it
                    total = over(total, to_q - angle(q, swing), r.weight)
                else:
                    aimed[q] = over(total + angle(q, swing), to_q, r.weight)
                turned[q] = to_e - angle(e, swing), r.weight
                for n, k in ((q, k_q), (e, k_e)):
                    was = stretch.get(n, 1.0)
                    length[n] = was + r.weight * (k - was)
            if (r := by_end.get(j)) and r.turn is not None:
                total = over(total, r.turn * self.side[j], r.weight)
            (total,) = keep("turn", j, (total,))
            out[j] = Placed(*place, total)
        return out

    def _two(self, r: Reach, at, stretch, m) -> tuple[tuple, tuple]:
        """The two bones that lead from `at` to the point: for each, how far it is turned from its rest and how long it is
        against it."""
        q = self.parent[r.end]
        (ax, ay), (bx, by) = self.bone(q), self.bone(r.end)
        l1, l2 = math.hypot(ax, ay) * stretch.get(q, 1.0), math.hypot(bx, by) * stretch.get(r.end, 1.0)
        full = l1 + l2
        vx, vy = r.to[0] - at[0], r.to[1] - at[1]
        d = m.sqrt(vx * vx + vy * vy + 1e-18)
        soft = max(r.soft, 1e-6) * full
        near = m.where(d <= full - soft, d, full - soft * m.exp((full - soft - m.maximum(d, full - soft)) / soft))
        near = m.maximum(near, abs(l1 - l2) + 1e-6 * full)
        if r.stretch:
            k = 1 + r.stretch * (m.maximum(d / near, 1.0) - 1)
            l1, l2, near = l1 * k, l2 * k, near * k
        along = (l1 * l1 - l2 * l2 + near * near) / (2 * near)
        bend = r.bend
        if bend is None:
            bend = 1.0 if (ax + bx) * ay - (ay + by) * ax >= 0 else -1.0
        across = bend * m.sqrt(m.maximum(l1 * l1 - along * along, 0.0))
        way, rest = m.arctan2(vy, vx), near - along
        return ((way + m.arctan2(across, along) - math.atan2(ay, ax), m.sqrt(along * along + across * across) / math.hypot(ax, ay)),
                (way - m.arctan2(across, rest) - math.atan2(by, bx), m.sqrt(rest * rest + across * across) / math.hypot(bx, by)))


def _list(names) -> str:
    return ", ".join(map(repr, names))


def _plain(v) -> bool:
    return isinstance(v, (int, float, np.floating))


def _cos(v, m):
    return math.cos(v) if _plain(v) else m.cos(v)


def _sin(v, m):
    return math.sin(v) if _plain(v) else m.sin(v)


def _wrap(a, m):
    """An angle by the shorter way round."""
    return m.arctan2(_sin(a, m), _cos(a, m))
