"""An arm keeps out of what stands about its figure: a table, a shelf, a wall, a rail.

What a pose says is where a hand is to be. Between two poses, and behind the hand, the arm goes through whatever stands there, and a still of the pose shows nothing of it. So an act is looked at all along before it is
played (`arms`): **a hand** that would go through something passes over its nearest edge, and **an elbow** goes round its shoulder, out or up, as far as the arm needs to be clear. What can't be cleared so, a hand that
is told to be in a wall, a shelf too close over a table, is said (`InTheWayWarning`).

**What stands there** (`about`) is every solid of the scene that is larger than a hand and no more than an arm away, each taken for boxes: one round each of its pieces that hang together, in the solid's own ways, so the
space between a table's legs is free, and several where one would be mostly air, so that one passes under an arch and beside a bent bough (`slices`). The figure itself is in none of them: a room, a hill, a car it sits in are not taken for boxes."""

from __future__ import annotations

import itertools

import numpy

from . import skin
from . import turns as T

#: How many times a second an act is looked at.
RATE = 12
#: How deep in something what is seen of an arm may be, of the length of a hand: what lies on a table is in it by as much.
GIVES = .22
#: How clear of it something goes, of the same.
CLEAR = .35
#: How far an elbow goes round for it at the most, in radians, and how many places it is tried at.
ROUND = 2.2, 45
#: What it costs: a radian squared; an elbow over its shoulder, and one before the chest, each in arms' lengths; and how much more what is left in the way costs, in hands.
COSTS = .12, 1.6, .9, 8.0
#: How many pieces of one solid are taken for boxes; of one with more of them near, the largest.
PIECES = 24
#: In how many slices a piece is cut of which one box would be mostly air, an arch, a bent bough; how much of that box they may be at the most; and how much of the box in the solid's own ways one in a piece's own is.
SLICES, AIR, SLANTS = 4, .8, .6
CORNERS = numpy.array(list(itertools.product((-1, 1), repeat=3)))


class InTheWayWarning(UserWarning):
    """An arm goes through something of the scene as an act has it."""


def pieces(tris) -> list:
    """The triangles of a solid by the pieces that hang together by their corners, the largest first."""
    _, ids = numpy.unique(skin._as_one(numpy.round(tris.reshape(-1, 3) * 1e5).astype(numpy.int64)), return_inverse=True)
    ids = ids.reshape(-1, 3)
    root = numpy.arange(ids.max() + 1)
    while True:  # each corner is called by the least of those it hangs together with
        least = root[ids].min(1)
        new = root.copy()
        numpy.minimum.at(new, ids.ravel(), numpy.repeat(least, 3))
        new = new[new]
        if (new == root).all():
            break
        root = new
    of = root[ids[:, 0]]
    names, count = numpy.unique(of, return_counts=True)
    if len(names) == 1:
        return [tris]
    out = numpy.split(tris[numpy.argsort(of, kind="stable")], numpy.cumsum(count)[:-1])
    return sorted(out, key=lambda t: -float(numpy.prod(numpy.ptp(t.reshape(-1, 3), axis=0) + 1e-3)))


def cut(tris, k: int, at: float) -> tuple:
    """The triangles of either side of a plane across an axis: what is below it and what is above it, those that it goes through cut by it."""
    d = tris[:, :, k] - at
    low, high = (d <= 0).all(1), (d >= 0).all(1)
    over = ~(low | high)
    t, d = tris[over], d[over]
    alone = numpy.where((d > 0).sum(1) == 1, d.argmax(1), d.argmin(1))  # one corner of each is by itself on its side
    rows = numpy.arange(len(t))
    (a, b, c), (da, db, dc) = ([v[rows, (alone + i) % 3] for i in range(3)] for v in (t, d))
    ab, ac = (a + (da / (da - e))[:, None] * (q - a) for q, e in ((b, db), (c, dc)))
    tip, rest = numpy.stack([a, ab, ac], 1), numpy.concatenate([numpy.stack([ab, b, c], 1), numpy.stack([ab, c, ac], 1)])
    up = da > 0
    both = numpy.concatenate([up, up])
    return numpy.concatenate([tris[low], tip[~up], rest[both]]), numpy.concatenate([tris[high & ~low], tip[up], rest[~both]])


def slices(tris, deep: int = 2) -> list:
    """What a piece is of, `[(the least corner, the greatest)]` in the ways it is given in: one box, or, where that is mostly air, those of its slices along the way that leaves the least of it. Twice at the most: the
    skin of something solid, cut along all three, would be hollow."""
    p = tris.reshape(-1, 3)
    low, high = p.min(0), p.max(0)
    least = .02 * float((high - low).max()) + 1e-9  # what is flat has a size too
    holds = lambda t: float(numpy.prod(numpy.ptp(t.reshape(-1, 3), axis=0) + least))  # noqa: E731
    best, whole = None, holds(tris)
    for k in range(3 if deep else 0):
        if high[k] - low[k] < 8 * least:
            continue
        parts, rest = [], tris
        for at in numpy.linspace(low[k], high[k], SLICES + 1)[1:-1]:
            part, rest = cut(rest, k, float(at))
            parts.append(part)
        parts = [part for part in (*parts, rest) if len(part)]
        size = sum(map(holds, parts))
        if size < AIR * whole and (best is None or size < best[0]):
            best = size, parts
    return [(low, high)] if best is None else [box for part in best[1] for box in slices(part, deep - 1)]


def boxes(those, turn) -> list:
    """What pieces of a solid are taken for, the larger first: `(the box round all of a piece, those it is of)` each, a box `(the middle, the ways, half the size)`. They lie in the solid's own ways, the columns of `turn`, and
    one that lies slanting in those, a rail of a stair, a bough, in ways of its own. What is within another of them says nothing."""
    out = []
    for piece in those:
        p, area = piece.reshape(-1, 3), .5 * numpy.linalg.norm(numpy.cross(piece[:, 1] - piece[:, 0], piece[:, 2] - piece[:, 0]), axis=1) + 1e-12
        t = piece - area @ piece.mean(1) / area.sum()
        m, q = t.mean(1), t.reshape(-1, 3)
        own = numpy.linalg.eigh(numpy.einsum("n,nij,nik->jk", area, t, t) + 9 * numpy.einsum("n,nj,nk->jk", area, m, m))[1]  # how its skin lies, however finely it is made
        size = lambda ways, q=q: float(numpy.prod((s := numpy.ptp(q @ ways, axis=0)) + .02 * s.max()))  # noqa: E731
        ways = own if size(own) < SLANTS * size(turn) else turn
        as_box = lambda low, high, ways=ways: (ways @ ((low + high) / 2), ways, (high - low) / 2)  # noqa: E731
        q = p @ ways
        whole = as_box(q.min(0), q.max(0))
        corners = whole[0] + (CORNERS * whole[2]) @ ways.T
        if not any(len(of) == 1 and (depth(corners, box)[0] >= -1e-6).all() for box, of in out):
            out.append((whole, [as_box(*b) for b in slices(q.reshape(-1, 3, 3))]))
    return out


def joined(those, near: float) -> list:
    """Boxes that stand, `[(whose, the box)]`, by what hangs together: those of one owner of which a corner or an end's middle of either is in the other or no further off than `near`."""
    ends = lambda box: box[0] + (numpy.concatenate([CORNERS, numpy.eye(3), -numpy.eye(3)]) * box[2]) @ box[1].T  # noqa: E731
    out = []
    for whose, box in those:
        meets = lambda other, box=box: any((depth(ends(a), b, near)[0] > 0).any() for a, b in ((box, other), (other, box)))  # noqa: E731
        with_ = [run for run in out if run[0] == whose and any(map(meets, run[1]))]
        out = [run for run in out if not any(run is w for w in with_)] + [(whose, [*(b for _, run in with_ for b in run), box])]
    return [run for _, run in out]


class Solid:
    """A solid of the scene by its pieces, of which those that are near somewhere are taken for boxes (`boxes`)."""

    def __init__(self, tris, turn):
        self.pieces, self.turn = pieces(numpy.asarray(tris, float)), turn
        self.low, self.high = (numpy.array([f(t.reshape(-1, 3), axis=0) for t in self.pieces]) for f in (numpy.min, numpy.max))
        self._boxes = {}

    def near(self, places, reach: float, least: float) -> list:
        """What its pieces within `reach` of some places are taken for, but for those that are in no way larger than `least`."""
        gap = numpy.maximum(numpy.maximum(self.low[:, None] - places, places - self.high[:, None]), 0.0)
        those = tuple(numpy.flatnonzero(((gap ** 2).sum(-1).min(1) <= reach ** 2) & (numpy.linalg.norm(self.high - self.low, axis=1) > least))[:PIECES])
        if those not in self._boxes:
            self._boxes[those] = boxes([self.pieces[k] for k in those], self.turn)
        return self._boxes[those]


class Moving:
    """A box that goes somewhere, as it is at some seconds: `(the middle, the ways, half the size)`, a row for each."""

    def __init__(self, seconds, rows):
        self.seconds, self.rows = numpy.asarray(seconds, float), rows

    def along(self, seconds) -> tuple:
        """The same at other seconds, for places that are a row for each of these (`depth`)."""
        middle, turn, half = (numpy.stack([numpy.interp(seconds, self.seconds, v) for v in rows.reshape(len(rows), -1).T], 1).reshape(-1, *rows.shape[1:]) for rows in self.rows)
        u, _, v = numpy.linalg.svd(turn)
        return middle, u @ v, half


def some(box, rows) -> tuple:
    """A box at some of the seconds that it is known at; one that stands is the same at all."""
    return tuple(v[rows] for v in box) if box[0].ndim > 1 else box


still = some  # at one of them


def nearest(points, box, thick=0.0) -> bool:
    """Whether any of some places is ever in a box that is larger by `thick` all round."""
    return any(bool((depth(points, tuple(v[k] for v in box.rows), thick)[0] > 0).any()) for k in range(len(box.seconds))) if isinstance(box, Moving) else bool((depth(points, box, thick)[0] > 0).any())


def depth(points, box, thick=0.0):
    """How deep points are in a box that is larger by `thick` all round, less than 0 outside, and by which of its faces each is out soonest: `(depth, the axis, the sign)`. Of a box that is known at some seconds the points are
    a row for each."""
    middle, turn, half = box
    if middle.ndim > 1:
        between = (slice(None), *[None] * (points.ndim - 2))
        q, half = numpy.einsum("n...i,nij->n...j", points - middle[between], turn), half[between]
    else:
        q = (points - middle) @ turn
    room = half + thick - numpy.abs(q)
    k = room.argmin(-1)
    return numpy.take_along_axis(room, k[..., None], -1)[..., 0], k, numpy.where(numpy.take_along_axis(q, k[..., None], -1)[..., 0] < 0, -1.0, 1.0)


def along(a, b, shares) -> numpy.ndarray:
    """Points between two, for each row of them: `(rows, shares, 3)`."""
    s = numpy.asarray(shares, float)[None, :, None]
    return a[:, None] * (1 - s) + b[:, None] * s


#: Where on an upper and a lower arm it is looked: not at the shoulder, which is the body's, nor where the hand begins, which has its own way.
UPPER, LOWER = (.5, .7, .85, 1.0), (.1, .25, .4, .55, .7, .85)


def arm_in(shoulder, elbow, wrist, those, thick) -> numpy.ndarray:
    """How deep an arm is in boxes, row by row, 0 where it is in none."""
    p = numpy.concatenate([along(shoulder, elbow, UPPER), along(elbow, wrist, LOWER)], 1)
    return numpy.max([depth(p, box, thick)[0].max(1) for box in those] + [numpy.zeros(len(p))], 0)


def goes_round(shoulder, elbow, wrist, those, thick: float, hand: float, up, inward) -> tuple[float, numpy.ndarray, float]:
    """How far an elbow goes round from where it is so that its arm is in none of the boxes, or in as little of them as can be: `(radians, where it then is, how deep the arm still is)`. `up`, `inward`: ways of the scene
    in which it goes less readily."""
    d = T.unit((wrist - shoulder)[None])[0]
    foot = shoulder + (elbow - shoulder) @ d * d
    out = elbow - foot
    long = float(numpy.linalg.norm(elbow - shoulder))
    if numpy.linalg.norm(out) < .02 * long:  # a straight arm has no elbow to turn
        return 0.0, elbow, float(arm_in(shoulder[None], elbow[None], wrist[None], those, thick)[0])
    side, by = numpy.cross(d, out), numpy.linspace(-ROUND[0], ROUND[0], ROUND[1])
    at = foot + numpy.cos(by)[:, None] * out + numpy.sin(by)[:, None] * side
    left = arm_in(numpy.tile(shoulder, (len(by), 1)), at, numpy.tile(wrist, (len(by), 1)), those, thick)
    goes, over, before, stays = COSTS
    cost = goes * by * by + over * numpy.maximum((at - shoulder) @ up, 0.0) / long + before * numpy.maximum((at - shoulder) @ inward, 0.0) / long + stays * left / hand
    k = int(cost.argmin())
    return float(by[k]), at[k], float(left[k])


def stretches(where) -> list:
    """The runs of rows at which something holds: `[(the first, the last)]`."""
    at = numpy.flatnonzero(where)
    return [] if not len(at) else [(int(g[0]), int(g[-1])) for g in numpy.split(at, numpy.flatnonzero(numpy.diff(at) > 1) + 1)]


def way_out(points, box, clear: float, beside):
    """How far all of a way that goes through a box is moved to be `clear` of it by a face that both ends of it, `beside`, are beyond: that by which its deepest place has least to go. None where there is no such face:
    it goes from one of them to another, round an edge (`figure.round_box`)."""
    middle, turn, half = box
    by_face = lambda p: numpy.concatenate([half - (q := (p - middle) @ turn), half + q], -1)  # noqa: E731  how far in from each of the six faces
    most = numpy.where((by_face(beside) < 0).all(0), by_face(points).max(0) + clear, numpy.inf)
    k = int(most.argmin())
    return None if most[k] == numpy.inf else turn[:, k % 3] * (most[k] if k < 3 else -most[k])


__all__ = ["CLEAR", "GIVES", "InTheWayWarning", "RATE", "Moving", "Solid", "arm_in", "boxes", "depth", "goes_round", "joined", "nearest", "slices", "some", "still", "stretches", "way_out"]
