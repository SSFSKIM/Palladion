"""What lies on a joint, and what lies between two things that bend: a foot that goes over into its shin, a shoulder into its
sleeve.

`OnJoint` is one joint's own frame: a point keeps its place on it, turned and carried along. `Between` goes from one way of
bending to another across a stretch of the drawing, so that one drawing of a whole leg may bend at the knee along its chain and
turn at the ankle with the foot. `Pull` moves the drawing about one place, `Jaw` opens a face seen from the side, `Added` is two ways at
once, and `Later` one of which a part comes after. All have the `weights` and `slopes` of `bend.Marks` and `chain.Chain`, so
`bend.bendable` takes any of them, and a `Between` or an `Added` holds others of them."""

from __future__ import annotations

import math
from typing import NamedTuple, Sequence

import numpy as np

from palladion import expr as X

from .bend import Marks


class OnJoint:
    """The frame of a joint that stands at `rest`. Its pose is a `skeleton.Placed`: a place and a turn."""

    def __init__(self, rest: Sequence[float]):
        self.rest_at = np.array(tuple(rest)[:2], dtype=float)

    def __len__(self) -> int:
        return 3

    def moves(self, placed, m=X) -> list[tuple]:
        """The values less those at rest."""
        x, y, turn = placed
        c, s = m.cos(X.lift(turn) if m is X else turn), m.sin(X.lift(turn) if m is X else turn)
        return [(x - float(self.rest_at[0]), y - float(self.rest_at[1])), (c - 1.0, s), (-s, c - 1.0)]

    def moved(self, placed) -> np.ndarray:
        return np.array(self.moves(tuple(map(float, placed)), np), dtype=float)

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, dtype=float).reshape(-1, 2) - self.rest_at
        return np.c_[np.ones(len(p)), p]

    def slopes(self, points) -> np.ndarray:
        n = len(np.asarray(points, dtype=float).reshape(-1, 2))
        return np.broadcast_to(np.array([[0.0, 1, 0], [0, 0, 1]]), (n, 2, 3))


class Between:
    """`first` up to the place `a`, `second` from the place `b` on, and smoothly from one to the other on the way."""

    def __init__(self, first, second, a: Sequence[float], b: Sequence[float]):
        self.first, self.second = first, second
        self.a = np.array(tuple(a)[:2], dtype=float)
        d = np.array(tuple(b)[:2], dtype=float) - self.a
        if not d @ d > 0:
            raise ValueError("between two ways of bending there is a stretch: `a` and `b` are one place")
        self.way = d / (d @ d)

    def __len__(self) -> int:
        return len(self.first) + len(self.second)

    def moves(self, first, second, m=X) -> list[tuple]:
        """The two poses, each as its own way of bending takes it."""
        return [*_moves(self.first, first, m), *_moves(self.second, second, m)]

    def moved(self, first, second) -> np.ndarray:
        return np.concatenate([_moved(self.first, first), _moved(self.second, second)])

    def _share(self, points) -> tuple[np.ndarray, np.ndarray]:
        u = np.clip((np.asarray(points, dtype=float).reshape(-1, 2) - self.a) @ self.way, 0, 1)
        return u * u * (3 - 2 * u), (6 * u * (1 - u))[:, None] * self.way

    def over(self, points) -> np.ndarray:
        """How far up places lie where the two come to lie over one another: what goes by the first over the second, a head over its neck."""
        return 1 - self._share(points)[0]

    def weights(self, points) -> np.ndarray:
        w, _ = self._share(points)
        return np.c_[(1 - w)[:, None] * self.first.weights(points), w[:, None] * self.second.weights(points)]

    def slopes(self, points) -> np.ndarray:
        w, d = self._share(points)
        a, b = self.first.weights(points), self.second.weights(points)
        return np.concatenate([(1 - w)[:, None, None] * self.first.slopes(points) - d[:, :, None] * a[:, None],
                               w[:, None, None] * self.second.slopes(points) + d[:, :, None] * b[:, None]], axis=2)


class Pull:
    """One place `at` taken hold of and moved: what lies within about `wide` of it goes along, less the farther it is; aside and up and down where that says
    two. Its pose is the way it goes, (x, y): a chin that drops, a cheek that is blown up."""

    def __init__(self, at: Sequence[float], wide: float | tuple[float, float]):
        self.at, self.wide = np.array(tuple(at)[:2], dtype=float), float(wide) if np.ndim(wide) == 0 else np.asarray(wide, dtype=float)
        if not np.all(self.wide > 0):
            raise ValueError(f"wide: a pull reaches some way, not {wide!r}")

    def __len__(self) -> int:
        return 1

    def moves(self, way, m=X) -> list[tuple]:
        return [tuple(way)[:2]]

    def moved(self, way) -> np.ndarray:
        return np.array([tuple(way)[:2]], dtype=float)

    def weights(self, points) -> np.ndarray:
        d = np.asarray(points, dtype=float).reshape(-1, 2) - self.at
        return np.exp(-(d * d).sum(1) / (self.wide * self.wide) if isinstance(self.wide, float) else -(d * d / self.wide ** 2).sum(1))[:, None]

    def slopes(self, points) -> np.ndarray:
        d = np.asarray(points, dtype=float).reshape(-1, 2) - self.at
        return (-2 * d / (self.wide * self.wide) * self.weights(points))[:, :, None]


class Swung(NamedTuple):
    """Where a jaw is that opens: how far the chin goes, x and y, and the front of the lower and of the upper lip."""

    x: object
    y: object
    low: tuple = (0.0, 0.0)
    up: tuple = (0.0, 0.0)


class Jaw:
    """The face from the side round a mouth that opens. What is under the line of the lips turns about the jaw's `joint` so that the lower lip is where that
    goes, what is over it goes with the upper lip, and that line itself parts: so the drawing's own edge opens there, lips and chin as they are drawn.
    `line`: the mouth's places from its corner to the front, where the edge is; `high`: as much as lips are. Its pose is a `Swung`."""

    #: How much less the chin goes than the lip above it; how far up the upper lip takes along what is over it, in `high`; how far to each side of the
    #: line the face parts, and how much wider that gets behind the corner, where the cheek stretches; and from where on it is the
    #: jaw that goes, and from where on wholly, 0 at its joint and 1 at the lips.
    CHIN, OVER, PARTS, STRETCHES, ENDS = .15, 1.0, .02, .7, (-.5, .9)

    def __init__(self, line: np.ndarray, joint: Sequence[float], high: float):
        self.line, self.joint, self.high = np.asarray(line, float), np.asarray(joint, float), float(high)
        self.way = math.copysign(1, self.line[-1, 0] - self.line[0, 0])
        self._lip = complex(*(self.line[-1] - self.joint))

    def __len__(self) -> int:
        return 3

    def moves(self, swung, m=X) -> list[tuple]:
        x, y = swung.low if isinstance(swung, Swung) else (0.0, 0.0)
        return [(x, y), (-y, x) if m is np else (-1.0 * X.lift(y), x), tuple(swung.up) if isinstance(swung, Swung) else (0.0, 0.0)]

    def moved(self, swung) -> np.ndarray:
        return np.array(self.moves(swung, np), dtype=float)

    def _over(self, p: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """How high places lie over the line, in halves of how wide it is there that the face parts; and how far ahead of the corner they are."""
        x0, y0 = self.line[0]
        ahead, behind = self.way * (p[:, 0] - x0), np.maximum(self.way * (x0 - p[:, 0]), 0)
        there = np.interp(ahead, self.way * (self.line - self.line[0])[:, 0], self.line[:, 1])
        back = max(self.way * (x0 - self.joint[0]), 1e-9)  # behind the corner it goes to the joint
        there = np.where(behind > 0, y0 + (self.joint[1] - y0) * np.minimum(behind / back, 1), there)
        return (p[:, 1] - there) / (self.PARTS * self.high + self.STRETCHES * behind), ahead

    def crossing(self, curves: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Where cubics go over from the one lip to the other, before the mouth: which of them, and how far along each."""
        t = np.linspace(0, 1, 65)[:, None]
        a, b, c, d = (curves[:, k, None] for k in range(4))
        p = (1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * c + t ** 3 * d
        over, ahead = (v.reshape(p.shape[:2]) for v in self._over(p.reshape(-1, 2)))
        of, at = [], []
        for edge in (-1.0, 1.0):
            u = over - edge
            i, k = np.nonzero((u[:, 1:] * u[:, :-1] < 0) & (ahead[:, 1:] > 0))
            of.append(i), at.append(t[k, 0] + u[i, k] / (u[i, k] - u[i, k + 1]) / 64)
        of, at = np.concatenate(of), np.concatenate(at)
        inner = (at > 1e-3) & (at < 1 - 1e-3)
        return of[inner], at[inner]

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, dtype=float).reshape(-1, 2)
        over, ahead = self._over(p)
        wide = np.maximum(self.way * (self.line[-1, 0] - self.line[0, 0]), 1e-9)
        half = self.PARTS * self.high + self.STRETCHES * np.maximum(-ahead, 0)
        under, high = _step(.5 - over / 2), over * half
        # The jaw ends at its joint, and the nape behind that stays: from the one to the other the skin stretches.
        begins, whole = self.ENDS
        jaw = _step((self.way * (p[:, 0] - self.joint[0]) / abs(self._lip.real) - begins) / (whole - begins))
        turned = ((p - self.joint) @ (1, 1j)) / self._lip * under * jaw * (1 - self.CHIN * _step(-high / (2 * self.high) - .25))
        up = (1 - under) * (1 - _step(high / (self.OVER * self.high))) * _step(ahead / wide + .3)
        return np.stack([turned.real, turned.imag, up], 1)

    def slopes(self, points) -> np.ndarray:
        p, h = np.asarray(points, dtype=float).reshape(-1, 2), 1e-3 * self.high
        return np.stack([(self.weights(p + e) - self.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], axis=1)


def _step(u: np.ndarray) -> np.ndarray:
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


class Added:
    """Two ways of bending at once, how far each takes a point added up: a head that turns, and its jaw. Its pose is the two."""

    def __init__(self, first, second):
        self.first, self.second = first, second

    def __len__(self) -> int:
        return len(self.first) + len(self.second)

    def moves(self, first, second, m=X) -> list[tuple]:
        return [*_moves(self.first, first, m), *_moves(self.second, second, m)]

    def moved(self, first, second) -> np.ndarray:
        return np.concatenate([_moved(self.first, first), _moved(self.second, second)])

    @property
    def crossing(self):
        """As a chain has it (`chain.Chain.crossing`), None where neither of them has any."""
        them = [c for way in (self.first, self.second) if (c := getattr(way, "crossing", None)) is not None]
        return None if not them else them[0] if len(them) == 1 else lambda curves: tuple(map(np.concatenate, zip(*(c(curves) for c in them))))

    def weights(self, points) -> np.ndarray:
        return np.c_[self.first.weights(points), self.second.weights(points)]

    def slopes(self, points) -> np.ndarray:
        return np.concatenate([self.first.slopes(points), self.second.slopes(points)], axis=2)


class Later:
    """A way of bending of which some of the drawing comes after the rest: hair on a head, its roots with it and its tips late.
    `late`: how much of it does so by place, 0 to 1. Its pose is two of the way's: as it is, and as one on a spring has it."""

    def __init__(self, way, late: Sequence[tuple]):
        self.way, self.share = way, Marks({str(i): p for i, (p, _) in enumerate(late)})
        self._late = np.array([s for _, s in late], dtype=float)

    def __len__(self) -> int:
        return 2 * len(self.way)

    def moves(self, now, late, m=X) -> list[tuple]:
        a, b = _moves(self.way, now, m), _moves(self.way, late, m)
        return [*a, *((x - u, y - v) for (u, v), (x, y) in zip(a, b))]

    def moved(self, now, late) -> np.ndarray:
        a, b = _moved(self.way, now), _moved(self.way, late)
        return np.concatenate([a, b - a])

    def _shares(self, points) -> tuple[np.ndarray, np.ndarray]:
        s, d = self.share.weights(points) @ self._late, self.share.slopes(points) @ self._late
        return np.clip(s, 0, 1), d * ((s > 0) & (s < 1))[:, None]

    def weights(self, points) -> np.ndarray:
        w = self.way.weights(points)
        return np.c_[w, w * self._shares(points)[0][:, None]]

    def slopes(self, points) -> np.ndarray:
        (s, d), w, k = self._shares(points), self.way.weights(points), self.way.slopes(points)
        return np.concatenate([k, k * s[:, None, None] + d[:, :, None] * w[:, None]], axis=2)


class Together:
    """Several ways of bending at once as one, by all of their values."""

    def __init__(self, ways: Sequence):
        self.ways = tuple(ways)

    def __len__(self) -> int:
        return sum(map(len, self.ways))

    def weights(self, points) -> np.ndarray:
        return np.concatenate([w.weights(points) for w in self.ways], axis=1)

    def slopes(self, points) -> np.ndarray:
        return np.concatenate([w.slopes(points) for w in self.ways], axis=2)


def _moves(way, pose, m):
    if isinstance(way, Marks):  # their pose is how far each has moved
        return list(pose)
    return way.moves(*pose, m=m) if isinstance(way, (Between, Added, Later)) else way.moves(pose, m=m)


def _moved(way, pose):
    if isinstance(way, Marks):
        return np.asarray(pose, dtype=float)
    return way.moved(*pose) if isinstance(way, (Between, Added, Later)) else way.moved(pose)
