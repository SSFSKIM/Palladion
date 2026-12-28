"""An arm keeps out of what stands about its figure: a table, a shelf, a wall, a rail.

What a pose says is where a hand is to be. Between two poses, and behind the hand, the arm goes through whatever stands there, and a still of the pose shows nothing of it. So an act is looked at all along before it is
played (`arms`): **a hand** that would go through something passes over its nearest edge, and **an elbow** goes round its shoulder, out or up, as far as the arm needs to be clear. What can't be cleared so, a hand that
is told to be in a wall, a shelf too close over a table, is said (`InTheWayWarning`).

**What stands there** (`about`) is every solid of the scene that is larger than a hand and no more than an arm away, each taken for boxes: one round each of its pieces that hang together, in the solid's own ways, so the
space between a table's legs is free. The figure itself is in none of them: a room, a hill, a car it sits in are not taken for boxes."""

from __future__ import annotations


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
#: How many pieces of one solid are taken for a box each; of one in more, the largest.
PIECES = 24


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
    out = [tris[of == n] for n in names[numpy.argsort(-count)][:4 * PIECES]]
    return sorted(out, key=lambda t: -float(numpy.prod(numpy.ptp(t.reshape(-1, 3), axis=0) + 1e-3)))[:PIECES]


def boxes(tris, turn) -> list:
    """The boxes round the pieces of a solid, in its own ways, the columns of `turn`: `(the middle, the ways, half the size)` each. What is within another of them says nothing."""
    out = []
    for piece in pieces(numpy.asarray(tris, float)):
        p = piece.reshape(-1, 3) @ turn
        low, high = p.min(0), p.max(0)
        if not any((low >= a - 1e-6).all() and (high <= b + 1e-6).all() for a, b in out):
            out.append((low, high))
    return [(turn @ ((a + b) / 2), turn, (b - a) / 2) for a, b in out]


def depth(points, box, thick=0.0):
    """How deep points are in a box that is larger by `thick` all round, less than 0 outside, and by which of its faces each is out soonest: `(depth, the axis, the sign)`."""
    middle, turn, half = box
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


__all__ = ["CLEAR", "GIVES", "InTheWayWarning", "RATE", "arm_in", "boxes", "depth", "goes_round", "stretches", "way_out"]
