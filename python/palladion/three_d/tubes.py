"""Round tubes along curves, by numpy alone: rings that do not twist, corners that stay round (C5)."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion.mobject.frame import direction_turn, quaternion_matrix

from . import shapes

_CORNER = math.radians(30)  # points whose line turns by more have a corner there, by less a bend
_STEP = math.radians(15)  # of the rings that go round a corner
_BEND = math.radians(15)  # of a piece that is drawn on
_STRAY = 0.5 / shapes.PIXELS_PER_UNIT  # that such a piece's line may lie beside a straight one, of a curve up to _WIDE wide;
_WIDE = 16  # units, about a frame's width; one larger than that is drawn small, and may stray by as much more
_PIECES = 600  # of one curve at most: of more, each is there for a fraction of a frame, and nobody sees how it bends


def _unit(v: np.ndarray) -> np.ndarray:
    return v / np.linalg.norm(v, axis=-1, keepdims=True).clip(1e-300)


def distinct(points: np.ndarray) -> np.ndarray:
    """Which points stand elsewhere than the one before."""
    size = float(np.ptp(points, 0).max()) if len(points) else 0.0
    keep = np.r_[True, np.linalg.norm(np.diff(points, axis=0), axis=1) > 1e-9 * max(size, 1e-300)]
    return np.nonzero(keep)[0]


def rows(points: np.ndarray, closed: bool) -> tuple[np.ndarray, np.ndarray]:
    """Which point each ring along straight pieces through `points` (none twice in a row) stands at, and its direction: one
    ring where the line bends, across the bend, and several about the point where it has a corner, so that the tube's
    outside is round there. A closed line's last ring is its first, at the point after the last."""
    ends = np.vstack([points, points[:1]]) if closed else points
    way = _unit(np.diff(ends, axis=0))
    if closed:
        round_ = _turns(way[-1], way[0])
        half = len(round_) // 2
        at, directions = [0] * (half + 1), list(round_[half:])
    else:
        at, directions = [0], [way[0]]
    for i in range(1, len(way)):
        turns = _turns(way[i - 1], way[i])
        at += [i] * len(turns)
        directions += list(turns)
    if closed:
        at += [len(way)] * (half + 1)
        directions += list(round_[:half + 1])
    else:
        at.append(len(way))
        directions.append(way[-1])
    return np.array(at), np.array(directions)


def bent(points: np.ndarray, closed: bool, error: float) -> tuple[np.ndarray, np.ndarray]:
    """A line through `points` that runs smoothly where they bend and is straight between corners, as points within `error`
    of it; and where each stands among the ones given, a whole number for those themselves."""
    ends = np.vstack([points, points[:1]]) if closed else points
    step = np.diff(ends, axis=0)
    size = np.linalg.norm(step, axis=1)
    way = step / size[:, None]
    leave, arrive = way.copy(), way.copy()  # the directions a piece starts and ends in
    before = np.roll(way, 1, 0), np.roll(size, 1)
    bends = (before[0] * way).sum(1) >= math.cos(_CORNER)
    if not closed:
        bends[0] = False
    # That of a circle through the point and the two beside it.
    along = _unit(before[0] * size[:, None] + way * before[1][:, None])
    leave[bends] = along[bends]
    arrive[np.roll(bends, -1)] = np.roll(along, -1, 0)[np.roll(bends, -1)]
    turn = np.arccos(np.clip((leave * way).sum(1), -1, 1)) + np.arccos(np.clip((arrive * way).sum(1), -1, 1))
    pieces = np.ceil(np.maximum(turn / 0.1, np.sqrt(size * turn / (8 * error)))).clip(1, 32).astype(int)
    out, at = [], []
    for i, n in enumerate(pieces):
        t = (np.arange(n) / n)[:, None]
        a, b = size[i] * leave[i], size[i] * arrive[i]
        out.append(ends[i] + t * a + t**2 * (3 * step[i] - 2 * a - b) + t**3 * (a + b - 2 * step[i]))
        at.append(i + t[:, 0])
    if not closed:
        out.append(ends[-1:])
        at.append([len(ends) - 1.0])
    return np.concatenate(out), np.concatenate(at)


def _turns(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """The directions of the rings where a line that comes along `a` leaves along `b`: an odd number."""
    angle = math.atan2(float(np.linalg.norm(np.cross(a, b))), float(a @ b))
    if angle <= _CORNER:
        return _unit(a + b)[None]
    if math.pi - angle < 1e-6:  # straight back: over any side
        side = _unit(np.cross(a, np.eye(3)[np.argmin(np.abs(a))]))
    else:
        side = _unit(b - (a @ b) * a)
    k = 2 * math.ceil(angle / _STEP / 2)
    t = np.linspace(0, angle, k + 1)[:, None]
    return np.cos(t) * a + np.sin(t) * side


def frames(middles: np.ndarray, directions: np.ndarray) -> np.ndarray:
    """A direction across each ring, carried from ring to ring without turning about the line (double reflection, Wang and
    others 2008)."""
    d = directions
    out = np.empty_like(middles)
    out[0] = _unit(np.cross(d[0], np.eye(3)[np.argmin(np.abs(d[0]))]))
    for i in range(1, len(middles)):
        v = middles[i] - middles[i - 1]
        c = float(v @ v)
        r, t = out[i - 1], d[i - 1]
        if c > 1e-24:
            r, t = r - (2 / c) * (v @ r) * v, t - (2 / c) * (v @ t) * v
            w = d[i] - t
            e = float(w @ w)
            r = r - (2 / e) * (w @ r) * w if e > 1e-24 else r
        else:  # about a corner: the turn that takes one direction to the next
            axis, k = np.cross(t, d[i]), 1 + float(t @ d[i])
            r = r + np.cross(axis, r) + np.cross(axis, np.cross(axis, r)) / k
        out[i] = _unit(r - (r @ d[i]) * d[i])
    return out


def _rings(points: np.ndarray, sides: int, closed: bool) -> tuple:
    """Each ring: which point it stands at, its middle, its direction, and the ways out from its middle to its points; and by how
    many sides a closed line's last ring has turned against its first."""
    at, directions = rows(points, closed)
    middles = points[at % len(points)]
    across = frames(middles, directions)
    side = 2 * math.pi / sides
    if closed:  # what the ring has turned by on its way round, up to a whole number of sides, given back along it
        turned = math.atan2(float(np.cross(across[-1], across[0]) @ directions[0]), float(across[0] @ across[-1]))
        turned -= round(turned / side) * side
        length = np.r_[0, np.cumsum(np.linalg.norm(np.diff(middles, axis=0), axis=1))]
        by = (turned * length / length[-1])[:, None]
        across = np.cos(by) * across + np.sin(by) * np.cross(directions, across)
    up = np.cross(directions, across)
    cos, sin = shapes._ring(sides)
    out = across[:, None] * cos[:, None] + up[:, None] * sin[:, None]
    shift = 0
    if closed:
        shift = round(math.atan2(float(np.cross(across[0], across[-1]) @ directions[0]), float(across[0] @ across[-1])) / side)
        out[-1] = out[0][(np.arange(sides + 1) + shift) % sides]
    return at, middles, directions, out, shift


def _lid(out: np.ndarray, direction: np.ndarray, sign: float) -> np.ndarray:
    """The ways out of the rings that close an end with half a ball, from its rim to its tip."""
    steps = max(2, (len(out) - 1) // 8)
    a = np.arange(1, steps + 1) * math.pi / 2 / steps
    c = np.cos(a)
    c[-1] = 0.0
    return c[:, None, None] * out + sign * np.sin(a)[:, None, None] * direction


def _about(points: np.ndarray, at: np.ndarray, directions: np.ndarray, out: np.ndarray, radius: float,
           closed: bool) -> np.ndarray:
    """Where the points of each ring stand from its middle. On the inside of a corner the tube before it and the one after
    end where they meet, so that neither is seen within the other through a tube that lets light through."""
    found = radius * out
    n = len(points)
    for i in np.unique(at % n):
        rings = np.nonzero(at % n == i)[0]
        share = np.linspace(0, 1, len(rings))
        if closed and i == 0:  # half a corner at the end and half at the start, the ring between them in both
            half = len(rings) // 2
            rings, share = np.r_[rings[half:], rings[:half]], np.r_[np.linspace(0, .5, half), np.linspace(.5, 1, half)]
        if len(rings) < 3:
            continue
        d, share = directions[rings], share[:, None, None]
        middle = d[len(d) // 2]
        turned = np.cross(d[0], middle)
        axis, half = _unit(turned), math.atan2(float(np.linalg.norm(turned)), float(d[0] @ middle))
        room = 0.5 * min(np.linalg.norm(points[i] - points[i - 1]), np.linalg.norm(points[(i + 1) % n] - points[i]))
        inwards = radius * (out[rings] * np.cross(axis, d)[:, None]).sum(-1, keepdims=True)  # rings x sides x 1
        along = radius * (out[rings] @ axis)[..., None] * axis
        back = np.minimum(inwards * math.tan(half), room)
        comes, leaves = (inwards * np.cross(axis, way) + sign * back * way for way, sign in ((d[0], -1), (d[-1], 1)))
        found[rings] = np.where(inwards > 1e-12 * radius, along + (1 - share) * comes + share * leaves, found[rings])
    return found


def _skin(middles: np.ndarray, out: np.ndarray, radius: float, about: np.ndarray | None = None) -> tuple:
    points = (middles[:, None] + (radius * out if about is None else about)).reshape(-1, 3)
    return points, shapes._solid_triangles(points, shapes.lattice(*out.shape[:2])), out.reshape(-1, 3)


def _along(middles: np.ndarray, radius: float, closed: bool) -> tuple:
    """How far along the whole tube each ring's middle lies, from 0 to 1 by length with its round ends, and what a length of 1 is."""
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(middles, axis=0), axis=1))]
    if closed:
        return far / far[-1], 1 / far[-1]
    whole = far[-1] + 2 * radius
    return (radius + far) / whole, 1 / whole


def _lid_along(rings: int, radius: float) -> np.ndarray:
    """How far past the rim each ring of `_lid` lies."""
    return radius * np.sin(np.arange(1, rings + 1) * math.pi / 2 / rings)


def _uvs(along: np.ndarray, sides: int, shift: int = 0) -> np.ndarray:
    """u and v of rings of `sides`: u along the tube, v once round it, so that an image is seen from outside as it is. `shift`: of
    `_rings`, made good along the way, so that v comes round to where it began."""
    return np.stack([np.repeat(along[:, None], sides + 1, 1), 1 - (np.arange(sides + 1) + shift * along[:, None]) / sides], -1)


def tube(points: np.ndarray, radius: float, sides: int, closed: bool = False) -> shapes.Shape:
    """A tube of `radius` along straight pieces through `points`, round at its corners and its two ends."""
    at, middles, directions, out, shift = _rings(points, sides, closed)
    about = _about(points, at, directions, out, radius, closed)
    along, one = _along(middles, radius, closed)
    if not closed:
        first, last = _lid(out[0], directions[0], -1.0)[::-1], _lid(out[-1], directions[-1], 1.0)
        past = one * _lid_along(len(first), radius)
        along = np.concatenate([along[0] - past[::-1], along, along[-1] + past])
        middles = np.concatenate([np.repeat(middles[:1], len(first), 0), middles, np.repeat(middles[-1:], len(last), 0)])
        out, about = np.concatenate([first, out, last]), np.concatenate([radius * first, about, radius * last])
    return shapes.Shape(*_skin(middles, out, radius, about), _uvs(along, sides, shift), (closed, True))


class Stretch(NamedTuple):
    """A piece of a tube, nearly straight, that starts at the origin and runs along its own z: drawn on by its size in z. How
    far its line lies beside that axis stays the same however short it is, so a piece that is no straight line would stand off
    the curve in a hook while it is drawn, and sweep a flap over the picture under a shutter."""

    first: float  # which point it starts at, and which it ends at
    last: float
    place: np.ndarray
    turn: np.ndarray  # its axes, as columns
    shape: shapes.Shape


def _cuts(at: np.ndarray, middles: np.ndarray, directions: np.ndarray, loose: float) -> list:
    """The rings that `stretches`' pieces end at, the first ring before them: each piece as long as it may be. `loose`: how
    many times as much as they ought to they may turn and stray; past 1 they go round corners too."""
    last, size = len(at) - 1, float(np.ptp(middles, 0).max())
    stray, bend = loose * _STRAY * max(1.0, size / _WIDE), math.cos(min(loose * _BEND, math.pi))
    points = np.nonzero(np.diff(at))[0] + 1  # the first ring at each point but the first
    corners = np.nonzero(np.diff(at) == 0)[0] if loose == 1 else np.zeros(0, int)  # and those with another at their point

    def fits(a, b, way):
        on, chord = middles[a:b + 1] - middles[a], middles[b] - middles[a]
        long = float(np.linalg.norm(chord))
        if long <= 1e-9 * size:
            return False
        chord = chord / long
        return bool((directions[way:b + 1] @ directions[way] >= bend).all()
                    and np.linalg.norm(on - (on @ chord)[:, None] * chord, axis=1).max() <= stray)

    cuts = [0]
    while at[cuts[-1]] < at[-1]:
        a = cuts[-1]
        first = int(np.searchsorted(points, a, "right"))
        end = corners[np.searchsorted(corners, points[first])] if len(corners) and corners[-1] >= points[first] else last
        most = int(np.searchsorted(points, end, "right")) - 1
        good, step = first, 1  # by leaps, then by halves
        while good + step <= most and fits(a, points[good + step], points[first]):
            good, step = good + step, 2 * step
        while step := step // 2:
            if good + step <= most and fits(a, points[good + step], points[first]):
                good += step
        cuts.append(int(points[good]))
    return cuts


def stretches(points: np.ndarray, radius: float, sides: int, closed: bool = False) -> tuple:
    """`tube` in pieces that turn by at most `_BEND` each and stray at most `_STRAY` from a straight line, every one with a
    round end, or in `_PIECES` coarser ones; the round start before them; and the rest of the tube after that start, as one."""
    at, middles, directions, out, shift = _rings(points, sides, closed)
    along, one = _along(middles, radius, closed)
    lid = _lid(out[0], directions[0], -1.0)[::-1]
    past = one * _lid_along(len(lid), radius)
    start = shapes.Shape(*_skin(np.repeat(middles[:1], len(lid) + 1, 0), np.concatenate([lid, out[:1]]), radius),
                         _uvs(np.append(along[0] - past[::-1], along[0]), sides, shift))
    lid = _lid(out[-1], directions[-1], 1.0)
    about = np.concatenate([_about(points, at, directions, out, radius, closed), radius * lid])
    rest = shapes.Shape(*_skin(np.concatenate([middles, np.repeat(middles[-1:], len(lid), 0)]), np.concatenate([out, lid]), radius, about),
                        _uvs(np.append(along, along[-1] + past), sides, shift))
    loose = 1.0
    while len(cuts := _cuts(at, middles, directions, loose)) > _PIECES + 1:
        loose *= 1.5
    found = []
    for a, b in zip(cuts, cuts[1:]):
        chord = middles[b] - middles[a]
        q = quaternion_matrix(direction_turn(chord, float(np.linalg.norm(chord))))
        lid = _lid(out[b], directions[b], 1.0)
        p, t, n = _skin(np.concatenate([middles[a:b + 1], np.repeat(middles[b:b + 1], len(lid), 0)]) - middles[a],
                        np.concatenate([out[a:b + 1], lid]), radius)
        found.append(Stretch(float(at[a]), float(at[b]), middles[a], q, shapes.Shape(p @ q, t, n @ q, _uvs(np.append(along[a:b + 1], along[b] + past), sides, shift))))
    return start, rest, found
