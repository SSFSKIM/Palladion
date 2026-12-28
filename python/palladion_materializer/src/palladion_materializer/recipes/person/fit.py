"""The plain face laid on another: a warp of the room that takes each of its marks to that of the other face, true to form about the eyes and in
the mouth, and then its skin onto the other's skin. The warp carries what each shape does along, so what shuts on the plain face shuts here."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from ..colour import step
from ..rays import unit
from . import plain
from .marks import Marks
from .plain import IRIS, LIDS, MEET, OVAL, SIDES


#: Marks of the skin under the lower lip, and those of the line of the lips over each.
UNDER = {43: [78, 61, 62, 76, 77], 146: [95, 191], 91: [88, 80], 181: [178, 81], 84: [87, 82], 17: [14, 13], 314: [317, 312], 405: [402, 311], 321: [318, 310], 375: [324, 415],
         273: [308, 291, 292, 306, 307]}


def similar(a: np.ndarray, b: np.ndarray, w: np.ndarray):
    """The size, turn and shift that take points nearest to others."""
    w = w / w.sum()
    ma, mb = w @ a, w @ b
    u, d, v = np.linalg.svd(((b - mb) * w[:, None]).T @ (a - ma))
    s = np.array([1, 1, np.sign(np.linalg.det(u @ v))])
    r = (u * s) @ v
    k = float((d * s).sum() / (w @ ((a - ma) ** 2).sum(1)))
    return k, r, mb - k * r @ ma


@dataclass
class Eye:
    """One of its eyes in the plain face's room: the plain eye so many times as large, turned and moved, its lids as far open as it has them."""

    size: float
    turn: np.ndarray
    middle: np.ndarray
    iris: float  # how wide the iris is, as an angle from the ball's middle
    pupil: float  # as a share of that
    high: np.ndarray  # the lids' edges as angles, over ``Lids.t``
    low: np.ndarray

    @property
    def near(self) -> float:
        """How far what lies about the ball goes whole with it, 1 for a real person's eye: about one much larger there is no more skin than about that."""
        return 1 / max(self.size, 1.0) ** 2


class Room:
    """What takes the places of the plain face's room to those of the other's."""

    def __init__(self, face: plain.Face, marks: Marks, log=lambda *_: None, looks=None):
        """``looks``: how its two eyes stand in a picture of it (``gaze.both``)."""
        self.plain, self.marks, self.log, self.looks = face, marks, log, looks
        here, to = face.marks_of(), marks.at[:468].copy()
        w = marks.sure[:468].copy()
        w[OVAL] *= .3
        self.size, self.turn, self.shift = similar(here, to, w)
        self.eyes = [self._eye(k) for k in (0, 1)]
        for a, b in MEET:  # a mouth that is shut there: both lips about one line, as far apart as the plain ones, or what lies between them folds
            if marks.shut or marks.shut is None and np.linalg.norm(to[a] - to[b]) < .04 * marks.wide:
                by = self.size * self.turn @ (here[a] - here[b]) / 2
                to[a], to[b] = (to[a] + to[b]) / 2 + by, (to[a] + to[b]) / 2 - by
        to = self.back(to)
        for under, line in UNDER.items():  # a moustache hangs before a mouth: the lip lies where the skin under it says
            by = to[under, 1] - (here[under, 1] - np.mean(here[line, 1])) - .0025 - np.mean(to[line, 1])
            to[line, 1] += max(by, 0)
        corners = [78, 308]
        line = [13, 14, *corners]
        self.mouth_size = float(np.clip(np.linalg.norm(np.subtract(*to[corners])) / np.linalg.norm(np.subtract(*here[corners])), .7, 1.5))
        self.mouth = here[line].mean(0), to[line].mean(0)
        self._warp(here, to, w)

    def back(self, x: np.ndarray) -> np.ndarray:
        return (x - self.shift) @ self.turn / self.size

    def there(self, x: np.ndarray) -> np.ndarray:
        return self.size * x @ self.turn.T + self.shift

    def _eye(self, k: int) -> Eye:
        e, side = self.plain.eyes[k], SIDES[k]
        lines, mine = [self.back(self.marks.at[i]) for i in LIDS[side]], [self.plain.marks_of(i) for i in LIDS[side]]
        a, b = mine[0][-1] - mine[0][0], lines[0][-1] - lines[0][0]
        size = float(np.hypot(b[0], b[2]) / np.hypot(a[0], a[2]))
        roll = float(np.arctan2(b[2], b[0]) - np.arctan2(a[2], a[0]))
        roll = (roll + np.pi) % (2 * np.pi) - np.pi
        c, s = np.cos(roll), np.sin(roll)
        r = np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])
        # The ball looks straight ahead, and the lids about it stand so much lower that the iris lies between them as it does in the picture.
        corner, look = float(np.interp(0, e.t, e.low)), self.looks and self.looks[k]
        big = float(np.hypot(a[0], a[2])) / look.wide / e.r if look else None  # the iris, of the ball
        at = lambda x: float(np.arcsin(np.clip(x * big / 1.03, -.9, .9)))  # noqa: E731
        ahead = -self.turn[1]  # which way that is in this room
        level = float(np.arctan2(ahead @ e.u, ahead @ e.f))
        down = level + (float(np.clip(at(-look.corners) - corner, -.35, .15)) if look else -.10)
        c, s = np.cos(down), np.sin(down)
        r = r @ np.stack([e.a, e.f, e.u], 1) @ np.array([[1, 0, 0], [0, c, -s], [0, s, c]]) @ np.stack([e.a, e.f, e.u])
        middle = (lines[0][0] + lines[0][-1]) / 2 - size * r @ ((mine[0][0] + mine[0][-1]) / 2 - e.c)
        # As deep as the rim lies there.
        middle[1] += np.median((np.concatenate(lines) - (size * (np.concatenate(mine) - e.c) @ r.T + middle))[:, 1])
        its = Eye(size, r, middle, 0.0, look.pupil if look else .36, e.high, e.low)
        soft = step(.5 - np.abs(e.t - .5), -.06, .20)  # both lids end in one corner, and skin that turns by unlike angles beside it folds
        even = np.exp(-.5 * ((e.t[:, None] - e.t) / .05) ** 2)
        for name, line, was, own in zip(("high", "low"), lines, (e.high, e.low), mine):
            # What the detector says of the plain face's own lids is left out of what it says of these.
            t, h = e.seen((line - middle) @ r / size)
            t0, h0 = e.seen(own - e.c)
            by = np.interp(e.t, t, h) - np.interp(e.t, t0, h0)
            setattr(its, name, was + (even @ by / even.sum(1)) * soft)
        if look:
            for name, to in (("high", at(look.upper) + level - down), ("low", at(-look.lower) + level - down)):
                was = getattr(its, name)
                so = float(np.interp(.5, e.t, was)) - corner
                setattr(its, name, corner + (was - corner) * float(np.clip((to - corner) / so if abs(so) > .02 else 1, .5, 4.0)))
        its.high = its.low + np.maximum(its.high - its.low, .0)
        iris = self.back(self.marks.at[list(IRIS[side])])
        big = big or np.clip(np.median(np.linalg.norm((iris[1:] - iris[0])[:, [0, 2]], axis=1)) / (size * e.r), .35, .75)
        its.iris = float(np.arcsin(np.clip(big, .3, .87)))
        mid = lambda v: np.degrees(np.interp(.5, e.t, v))  # noqa: E731
        self.log(f"the {side} eye is {size * self.size:.2f} times as large as the plain one, open from {mid(its.low):.0f} to {mid(its.high):.0f} degrees "
                 f"(the plain one {mid(e.low):.0f} to {mid(e.high):.0f}), its iris {np.degrees(its.iris):.0f} wide, {np.degrees(level - down):.0f} above its corners' middle")
        return its

    def _warp(self, here, to, w) -> None:
        """How far the room goes at each place: what bends least between the marks, which it follows as far as they are sure."""
        keep = np.ones(len(here), bool)
        for e, its in zip(self.plain.eyes, self.eyes):  # the lids go with their eye, whole
            keep &= np.linalg.norm(here - e.c, axis=1) > (1 + .5 * its.near) * e.r
        a, by, soft = [here[keep]], [(to - here)[keep]], [.002 / np.maximum(w[keep], .03)]
        ways = unit(np.random.default_rng(0).normal(size=(60, 3)))
        for e, its in zip(self.plain.eyes, self.eyes):
            q = np.concatenate([e.c + e.r * ways, e.c + (1 + .35 * its.near) * e.r * ways[(ways @ e.f) > .2]])
            a.append(q), by.append(its.size * (q - e.c) @ its.turn.T + its.middle - q), soft.append(np.full(len(q), .002))
        far = np.array([(0, .06, .73), (0, .05, .82), (.075, 0, .74), (-.075, 0, .74), (0, -.03, .60), (.05, -.02, .60), (-.05, -.02, .60)])
        a.append(far), by.append(far * 0), soft.append(np.full(len(far), .05))  # far from the face the room stays as it is
        self.at, by, soft = np.concatenate(a), np.concatenate(by), np.concatenate(soft)
        n = len(self.at)
        m = np.zeros((n + 4, n + 4))
        m[:n, :n] = np.diag(soft) - np.linalg.norm(self.at[:, None] - self.at, axis=2)
        m[:n, n], m[:n, n + 1:] = 1, self.at
        m[n:, :n] = m[:n, n:].T
        self.much = np.linalg.solve(m, np.concatenate([by, np.zeros((4, 3))]))

    def _bent(self, x: np.ndarray) -> np.ndarray:
        out = [x[:0]]
        for i in range(0, len(x), 1 << 14):
            p = x[i:i + (1 << 14)]
            d = np.sqrt(np.maximum((p * p).sum(1)[:, None] - 2 * p @ self.at.T + (self.at ** 2).sum(1), 0))
            out.append(p - d @ self.much[:-4] + self.much[-4] + p @ self.much[-3:])
        return np.concatenate(out)

    def eyed(self, x: np.ndarray) -> list[np.ndarray]:
        """How much each place goes with either eye."""
        return [1 - step(np.linalg.norm(x - e.c, axis=1) / e.r, 1 + .3 * its.near, 1 + 1.8 * its.near) for e, its in zip(self.plain.eyes, self.eyes)]

    def __call__(self, x: np.ndarray, rest: np.ndarray | None = None, deep: np.ndarray | float = 0.0) -> np.ndarray:
        """Places of the plain face's room, here. ``rest``: where what moved was at rest, which says what it goes with; ``deep``: how much of the
        mouth's inside each is, which stays true to form."""
        rest, y = x if rest is None else rest, self._bent(x)
        a, b = self.mouth
        y = y + (self.mouth_size * (x - a) + b - y) * np.broadcast_to(deep, len(x))[:, None]
        for w, e, its in zip(self.eyed(rest), self.plain.eyes, self.eyes):
            y = y + (its.size * (x - e.c) @ its.turn.T + its.middle - y) * w[:, None]
        return self.there(y)
