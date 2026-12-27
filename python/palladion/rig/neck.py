"""What a head stands on: a neck that keeps its length, and a body that goes along with a large turn a little.

**The head is carried round the foot of the neck.** A nod or a tilt is in the neck for a share (`Stand.bends`), which leans about its foot
as a post does, and the head stands on the post's end: it goes along an arc and is never lifted off. What is drawn of the neck is bent
from there to its foot (`way`), so it is as long and as thick as it was drawn.

**The shoulders follow a large turn** by a share (`Stand.follows`), a small one hardly: what is on the chest goes to the side the head looks
to, and the shoulders come nearer one another (`Shoulders`). They come after it, a little late."""

from __future__ import annotations

import math
from typing import Sequence

import numpy as np

from palladion import expr as X

from .form import leaning
from .skeleton import Placed
from .skin import Added, Between, OnJoint
from .spring import Spring

#: How much of a quarter turn of the head the body goes along; how much of a nod and a tilt is in the neck; how the body comes after.
ALONG, BENDS, LATE = .3, .5, Spring(1.7, .8)
#: How far before the line it turns about a chest lies, in halves of its width; how far the foot of the neck does, as a share of that; how much
#: farther than the neck leans its upper end is turned.
DEEP, FOOT, ON = .22, .35, 1.4
#: How far behind that line what is seen of it from behind lies, as a share of how far before it the chest does: a neck is near its back.
BEHIND = .3
#: A neck's thickness on each side and how far it is from the chin's place to its foot, in halves of the head's width, unless they are told.
THICK, LONG = .32, .34
#: How far on toward its foot a neck begins at most, below a chin that hangs lower than the place where the head turns.
BELOW = .7


class Shoulders:
    """What is below a neck, as something that is round about the upright line through `at`, `wide` to each side and `deep` before it. Its pose is how
    far it is turned, to positive x, from how it was drawn: `drawn` so far round, so that turned back it is wider."""

    def __init__(self, at: Sequence[float], wide: float, deep: float, drawn: float = 0.0):
        self.at, self.wide, self.deep, self.back = np.array(tuple(at)[:2], float), float(wide), float(deep), math.tan(drawn)

    def __len__(self) -> int:
        return 2

    def moves(self, turn, m=X) -> list[tuple]:
        c, s = (m.cos(X.lift(turn)), m.sin(X.lift(turn))) if m is X else (m.cos(turn), m.sin(turn))
        return [(c - 1.0, 0.0), (s, 0.0)]

    def moved(self, turn) -> np.ndarray:
        return np.array(self.moves(float(turn), np), float)

    def weights(self, points) -> np.ndarray:
        x = np.asarray(points, float).reshape(-1, 2)[:, 0] - self.at[0]
        return np.stack([x, self.deep * np.maximum(1 - (x / self.wide) ** 4, 0) - self.back * x], 1)

    def slopes(self, points) -> np.ndarray:
        x = np.asarray(points, float).reshape(-1, 2)[:, 0] - self.at[0]
        out = np.zeros((len(x), 2, 2))
        out[:, 0, 0], out[:, 0, 1] = 1.0, np.where(np.abs(x) < self.wide, -4 * self.deep * x ** 3 / self.wide ** 4, 0) - self.back
        return out


class UnderJaw(Between):
    """`first` for a head and `second` for the neck and all below it, drawn in one with it: past the place `a`, where it turns, on the way to the
    neck's foot `b`, and beside the neck, where a chin may hang lower than that, only from the shoulders on. `thick`: half the neck's width; `chin`: the
    lowest place of the head, which goes with that whole, so the neck begins under it."""

    def __init__(self, first, second, a, b, thick: float, chin: Sequence[float]):
        super().__init__(first, second, a, b)
        self.aside, self.thick = np.array([-self.way[1], self.way[0]]) / np.linalg.norm(self.way), thick
        self.begins = float(np.clip((np.array(tuple(chin)[:2], float) - self.a) @ self.way, 0, BELOW))

    def _share(self, points) -> tuple[np.ndarray, np.ndarray]:
        p = np.asarray(points, float).reshape(-1, 2) - self.a
        down, across = p @ self.way, p @ self.aside
        long = 1 - self.begins
        n, dn = _step((down - self.begins) / long, self.way / long)
        f, df = _step(2 - np.abs(across) / self.thick, -np.sign(across)[:, None] * self.aside / self.thick)
        on = max(.4, self.begins)
        w, dw = _step((down - on) / (1 - on), self.way / (1 - on))
        neck, dneck = n * f, dn * f[:, None] + df * n[:, None]
        return neck + w - neck * w, dneck * (1 - w)[:, None] + dw * (1 - neck)[:, None]


def _step(u: np.ndarray, d: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """A smooth step by u, and how that changes along x and y where u does by `d`."""
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u), (6 * u * (1 - u))[:, None] * d


class Stand:
    """How a head stands on a body. `neck`: where it turns; `collar`: the neck's foot, which stays; `yaw`, `pitch`: how the head was drawn."""

    def __init__(self, neck, collar, *, half: float, view: Sequence[float] = (0.0, 0.0), follows: float = ALONG, bends: float = BENDS):
        for name, v in (("follows", follows), ("bends", bends)):
            if not isinstance(v, (int, float)) or not 0 <= v <= 1:
                raise ValueError(f"{name}: a share, 0 to 1, not {v!r}")
        self.neck, self.half, self.view, self.follows, self.bends = np.array(tuple(neck)[:2], float), float(half), tuple(map(float, view)), float(follows), float(bends)
        self.collar = self.neck - (0, LONG * half) if collar is None else np.array(tuple(collar)[:2], float)
        if not np.linalg.norm(self.neck - self.collar) > 0:
            raise ValueError("collar: the neck's foot, below the place where the head turns (`neck`), and not that place itself")
        self.wide = 0.0  # how far the body goes to each side; there is none to turn at 0

    def on(self, points: np.ndarray) -> bool:
        """The body goes as far to the sides as what is drawn below the neck's foot. Whether that makes it wider."""
        low, was = points[points[:, 1] < self.collar[1]], self.wide
        far = float(np.abs(low[:, 0] - self.collar[0]).max()) if len(low) else 0.0
        self.wide = max(self.wide, far if far > .75 * self.half else 0.0)  # and not the end of a bare neck
        return self.wide > was

    def shoulders(self) -> Shoulders:
        return Shoulders(self.collar, self.wide or 2 * self.half, DEEP * self.wide, self.drawn if self.wide else 0.0)

    def body(self, behind: bool = False):
        """How a body bends that is drawn by itself, with its neck going on up behind the jaw; `behind`: one that is drawn from there."""
        on = Shoulders(self.collar, self.wide or 2 * self.half, BEHIND * DEEP * self.wide) if behind else self.shoulders()
        return Between(OnJoint(self.neck), on, self.neck, self.collar)

    def below(self):
        """How a neck and shoulders bend that lie on the head's drawing, as a body by itself does, but for its foot, which may be on a figure's joint."""
        return Between(OnJoint(self.neck), Added(OnJoint(self.collar), self.shoulders()), self.neck, self.collar)

    def under(self, head, chin: Sequence[float]):
        """How a drawing bends that has the head on it as well, which goes by `head`."""
        return UnderJaw(head, self.below(), self.neck, self.collar, THICK * self.half, chin)

    # -- in a pose ----------------------------------------------------------------------------
    def turned(self, yaw, m=X):
        """How far the body is turned under a head that is turned so far from straight before us."""
        s = m.sin(yaw)
        return self.follows * math.pi / 2 * s * abs(s)

    @property
    def drawn(self) -> float:
        """How far it is so in the drawing itself, whose shoulders are as they are drawn when the head is."""
        return self.turned(self.view[0], math)

    def carried(self, yaw, pitch, roll, turned, foot=None, m=X) -> tuple:
        """How far the head goes in the picture, x and y, and how far the neck's upper end is turned. `turned`: how far the body is; `foot`: where a
        figure has the neck's foot, by the head."""
        lean = self.bends * (leaning(yaw, pitch, roll, m) - leaning(*self.view, 0.0, math))
        x, y = (self.neck - self.collar).tolist() if foot is None else (float(self.neck[0]) - foot[0], float(self.neck[1]) - foot[1])
        c, s = m.cos(lean), m.sin(lean)
        return c * x - s * y - x + FOOT * DEEP * self.wide * m.sin(turned), s * x + c * y - y, ON * lean

    def poses(self, yaw: float, pitch: float, roll: float) -> tuple[tuple, Placed, float]:
        """In numbers, for a head turned so far from how it was drawn: how far it goes, the neck's upper end, and how far the body is turned."""
        turned = self.turned(self.view[0] + 3 * yaw, np) - self.drawn if self.wide else 0.0
        x, y, a = self.carried(self.view[0] + yaw, self.view[1] + pitch, roll, turned, m=np)
        return (x, y), Placed(*(self.neck + (x, y)), a), turned


__all__ = ["ALONG", "BENDS", "LATE", "Shoulders", "Stand", "UnderJaw"]
