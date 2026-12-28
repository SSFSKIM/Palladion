"""The form a flat drawing lies on, and drawings of one thing that share their curves.

**A head that turns.** `Form` lays a drawing on a rounded form: each of its points gets a depth, and turned with the head it goes
along an arc and is foreshortened, as what is painted on a ball does. Turning a point is a matrix times its three coordinates,
so the bend is three columns whose values are the matrix's, exact for any turn. What stands out of the form, a nose, is raised
from it. It holds for some 25 degrees either way from the view it was drawn in; past that the head has another drawing (`turnaround`).

**The edge of what is drawn is where the form turns away from us**, whatever shape it is drawn in: a cheek, a jaw. What is beyond it comes round as
the head turns, and the edge stays about where it was. So what lies there has no depth, and only what is well within it has all the form's
(`Form.edged`). But where a head drawn turned comes back round to us, its far edge is no longer one: it is the cheekbone and the jaw, and comes in with
the rest of the face, or that would get the wider the more we see of it.

**What lies on it is told as it is seen from the front**, by which a mouth is as wide on every face. Seen from the side the middle of the
face is an edge and has no place from there: what lies on a form with `side` is told as it is drawn.

**`Alike`** is one outline drawn in several ways with the same curves, a mouth at rest, smiling and wide open: between any of
them, and of any mixture, it is a true in-between, and never two drawings that change places (that is `drawings.DrawnKeys`,
for drawings that share no curves). Laid on a form, both go on at once."""

from __future__ import annotations

from typing import Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import LinearPath


class Turn(NamedTuple):
    """How a head stands against how it was drawn, in radians and the drawing's units: further round to positive x, further up,
    tilted counterclockwise, and moved."""

    yaw: object = 0.0
    pitch: object = 0.0
    roll: object = 0.0
    x: object = 0.0
    y: object = 0.0


def rotation(yaw, pitch, m=np) -> list[list]:
    """The two rows of the matrix that takes a point of the head (x, y, and z towards the viewer) to where it is seen. A head nods about its
    own ears, whichever way it is turned: seen from the side it rolls back as it looks up."""
    cy, sy, cp, sp = m.cos(yaw), m.sin(yaw), m.cos(pitch), m.sin(pitch)
    return [[cy, -sy * sp, sy * cp], [0.0, cp, sp]]


def leaning(yaw, pitch, roll, m=X):
    """How far a head's upright line is tilted in the picture, counterclockwise: by its tilt, and by its nod as far as it is seen from the side."""
    return roll if _none(pitch) else roll + m.sin(yaw) * pitch


class Form:
    """A rounded form about `centre`, `radii` wide, high and, unless as deep as wide, deep, in a drawing that shows it from `view`.
    `upright`: 2 is an egg; 4, as a head is, falls away little until near its top and its foot, so that a chin stands under a
    brow. `raised`: what stands out of it there, each a place in the drawing, how far it stands out and how wide it is.
    `neck`: the place it turns about, its centre unless given. `side`: places on it are told as in the drawing, counted from its centre, and
    not as from the front.

    It is a way of bending like `bend.Marks`, and its pose is a `Turn`."""

    def __init__(self, centre: Sequence[float], radii: Sequence[float], *, view: Sequence[float] = (0.0, 0.0), upright: float = 4.0, raised: Sequence[tuple] = (),
                 neck: Sequence[float] | None = None, side: bool = False):
        self.centre, self.view = np.array(tuple(centre)[:2], float), tuple(map(float, view))
        r = tuple(map(float, radii))
        if len(r) not in (2, 3) or min(r) <= 0:
            raise ValueError(f"radii: a form is some width, height and perhaps depth, all above 0, not {tuple(radii)}")
        self.radii, self.raised = np.array([*r, r[0]][:3]), tuple((np.array(tuple(p)[:2], float) - self.centre, float(h), float(w)) for p, h, w in raised)
        self.upright, self.soft, self.side, self.edge, self.flat = float(upright), False, side, None, None
        self._rest = np.array(rotation(*self.view))
        self._back = np.linalg.inv(np.vstack([self._rest, np.cross(*self._rest)]))
        self.neck = self.centre if neck is None else np.array(tuple(neck)[:2], float)
        self._about = self._back @ np.r_[self.neck - self.centre, 0.0]

    def __len__(self) -> int:
        return 4 if self.edge is None else 5

    @property
    def straight(self) -> bool:
        """Whether it is drawn from before or from behind."""
        return abs(float(np.sin(self.view[0]))) < .02

    def larger(self, by: float, far: float = 1.0) -> "Form":
        """The form of what lies over it, hair or a hat. What stands out past its rim, as hair does, bends on without a kink. `far`: how deep it is
        beside that, below 0 on the far side of the head, which goes the other way."""
        out = object.__new__(Form)
        out.__dict__.update(self.__dict__, radii=self.radii * by, raised=(), soft=True, far=far, edge=None)
        return out

    def stiff(self, at) -> "Form":
        """The form of what lies on it at a place and doesn't bend, glasses or a badge: flat, as deep and as aslant as this is there."""
        p = np.asarray(at, float).reshape(1, 2) - self.centre
        z, slope = self._depth(p, self.raised)
        out = object.__new__(Form)
        out.__dict__.update(self.__dict__, raised=(), edge=None, flat=(p[0], z[0], slope[0]))
        return out

    def edged(self, deep) -> "Form":
        """The form of a drawing whose edge is where it turns away. `deep(points)`: how much of its depth places have, 0 at that edge, and how much more
        while it comes round to us from the side it was drawn turned to; and from the fourth on, how much deeper than that they are in either, under hair (`edge.Edge`)."""
        out = object.__new__(Form)
        out.__dict__.update(self.__dict__, edge=deep)
        return out

    def frame(self, turn: Sequence = Turn(), m=np) -> tuple[list, list]:
        """The matrix from the head's space to the drawing, two rows, and where the form's centre is."""
        yaw, pitch, roll, *at = (*turn, 0.0, 0.0, 0.0, 0.0, 0.0)[:5]
        r = rotation(self.view[0] + yaw, self.view[1] + pitch, m)
        if not (isinstance(roll, (int, float)) and roll == 0):
            c, s = m.cos(roll), m.sin(roll)
            r = [[c * a - s * b for a, b in zip(*r)], [s * a + c * b for a, b in zip(*r)]]
        return r, [float(self.neck[i]) + at[i] - sum((r[i][k] * float(self._about[k]) for k in (1, 2)), r[i][0] * float(self._about[0])) for i in (0, 1)]

    def lower(self, point) -> np.ndarray:
        """How much less deep what is drawn at a place lies than the whole form does there, for its edge is near: a way in the head's own space, of which
        nothing is seen in the view it was drawn in, and how much of that it has again as the head comes round to us (`at`)."""
        p = np.asarray(point, float).reshape(1, 2) - self.centre
        whole = object.__new__(Form)
        whole.__dict__.update(self.__dict__, edge=None)
        return np.r_[float(self._depth(p)[0][0] - whole._depth(p)[0][0]) * np.cross(*self._rest), self._depth(p, which=1)[0]]

    def _depth(self, p: np.ndarray, raised=(), which: int = 0) -> tuple[np.ndarray, np.ndarray]:
        """How far towards the viewer the form is at places counted from its centre, and how that changes along x and y. It is
        an ellipsoid's front, but for its rim, where an ellipsoid falls away without end and this meets 0 at a slope. `which`: 1 for how much more it
        is where it comes round to us."""
        if self.flat is not None:
            at, z, slope = self.flat
            return z + (p - at) @ slope, np.broadcast_to(slope, (len(p), 2))
        (a, b, c), k = self.radii, self.upright
        x, y = p[:, 0] / a, np.abs(p[:, 1] / b)
        up = y ** (k - 1)
        s = x * x + up * y
        if self.soft:
            z = self.far * c * np.exp(-.5 * s - .9 * s * s)
            d = z * (-.5 - 1.8 * s)
        else:
            inside, two = s < 1, s * s
            z = np.where(inside, c * (1 - .5 * s - .125 * two - .375 * two * two), 0.0)
            d = np.where(inside, c * (-.5 - .25 * s - 1.5 * two * s), 0.0)
        d = d[:, None] * np.stack([2 * x / a, k * up * np.sign(p[:, 1]) / b], 1)
        if self.edge is not None:
            at, h = p + self.centre, 1e-3 * a
            def share(q) -> np.ndarray:
                """How much of it, and what it is besides."""
                told = self.edge(q)
                return np.stack([np.clip(told[:, which], -which, 1), told[:, 3 + which] if told.shape[1] > 3 else np.zeros(len(q))], 1)

            s, more = share(at), np.stack([(share(at + e) - share(at - e)) / (2 * h) for e in ((h, 0.0), (0.0, h))], 1)
            z, d = z * s[:, 0] + s[:, 1], d * s[:, :1] + z[:, None] * more[:, :, 0] + more[:, :, 1]
        for at, high, wide in raised:
            g = high * np.exp(-((p - at) ** 2).sum(1) / (2 * wide * wide))
            z, d = z + g, d - g[:, None] * (p - at) / (wide * wide)
        return z, d

    # -- a drawing on it -------------------------------------------------------------------
    def weights(self, points) -> np.ndarray:
        """The points in the head's own space: x, y and z, for a head that looks straight at us; and 1, for where it is; and at an edge, how much
        deeper they are where the head comes round to us."""
        p = np.asarray(points, float).reshape(-1, 2) - self.centre
        out = np.ones((len(p), len(self)))
        out[:, :3] = np.column_stack([p, self._depth(p, self.raised)[0]]) @ self._back.T
        if self.edge is not None:
            out[:, 4] = self._depth(p, which=1)[0]
        return out

    def slopes(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2) - self.centre
        d = self._depth(p, self.raised)[1]
        out = np.zeros((len(p), 2, 3))
        out[:, 0, 0] = out[:, 1, 1] = 1
        out[:, :, 2] = d
        more = [] if self.edge is None else [self._depth(p, which=1)[1][:, :, None]]
        return np.concatenate([out @ self._back.T, np.zeros((len(p), 2, 1)), *more], axis=2)

    def slope(self, points) -> np.ndarray:
        """How the form comes towards the viewer along x and along y at places of the drawing, points x 2: what light on it
        goes by (`light.relief`)."""
        return self._depth(np.asarray(points, float).reshape(-1, 2) - self.centre, self.raised)[1]

    def light(self, way: Sequence, turn: Sequence = Turn(), m=X) -> tuple:
        """A direction of light (x, y, and towards the viewer), as the head has it at rest that is in this `turn` now."""
        r = self.frame(turn, m)[0]
        third = [r[0][1] * r[1][2] - r[0][2] * r[1][1], r[0][2] * r[1][0] - r[0][0] * r[1][2], r[0][0] * r[1][1] - r[0][1] * r[1][0]]
        own = [way[0] * a + way[1] * b + way[2] * c for a, b, c in zip(*r, third)]
        rest = np.vstack([self._rest, np.cross(*self._rest)])
        return tuple(sum((float(k) * v for k, v in zip(row, own)), 0.0) for row in rest)

    def moves(self, turn: Sequence, m=X) -> list[tuple]:
        """The values, less those of the view it was drawn in."""
        r, at = self.frame(turn, m)
        out = [*((r[0][k] - float(self._rest[0, k]), r[1][k] - float(self._rest[1, k])) for k in range(3)),
               (at[0] - float(self.centre[0]), at[1] - float(self.centre[1]))]
        return out if self.edge is None else [*out, self.round_(turn, m)]

    def round_(self, turn: Sequence, m=X) -> tuple:
        """How far what is as deep as 1 goes aside as the head comes round to us, and nowhere as it turns away. One that is drawn straight does neither, and it is how
        far it turns either way: added to half of it, that is all of it as the head turns the one way and nothing as it turns the other."""
        yaw, _, roll, *_ = turn
        aside = m.sin(yaw)
        aside = abs(aside) if self.straight else m.minimum(aside, 0.0) if self.view[0] > 0 else m.maximum(aside, 0.0)
        return aside * m.cos(roll), aside * m.sin(roll)

    def moved(self, turn: Sequence) -> np.ndarray:
        return np.array(self.moves(turn, np), float)

    # -- from the front, or as it is drawn from the side -------------------------------------
    def lifted(self, front, line: np.ndarray | None = None) -> np.ndarray:
        """Places on the face as seen straight from the front, counted from the centre, in the head's space. `line`: that of a mouth there, along x. What a jaw takes
        down from it goes straight down, and not in round the form as the chin does under it: it is as deep as the form is on that line."""
        f = np.asarray(front, float).reshape(-1, 2)
        on = f if line is None else np.c_[f[:, 0], np.interp(f[:, 0], *line.T)]
        out = self.weights(on + self.centre)[:, :3] if self.side else np.c_[on, self._depth(on)[0]]
        out[:, 1] += f[:, 1] - on[:, 1]
        return out

    def across(self, front) -> np.ndarray:
        """The way along x and the way along y at such a place, in the head's space: 2 x 3."""
        f = np.asarray(front, float).reshape(1, 2)
        if self.side:
            return self.slopes(f + self.centre)[0, :, :3]
        d = self._depth(f)[1][0]
        return np.array([[1, 0, d[0]], [0, 1, d[1]]])

    def at(self, places, turn: Sequence = Turn(), m=np) -> list[tuple]:
        """Where places of the head's space are seen. A fourth number is how much deeper one lies as the head comes round to us (`edged`)."""
        r, at = self.frame(turn, m)
        places = np.asarray(places, float)
        out = [tuple(sum((r[i][k] * p[k] for k in (1, 2)), r[i][0] * p[0]) + at[i] for i in (0, 1)) for p in places[:, :3].tolist()]
        if places.shape[1] == 4 and places[:, 3].any():
            by = self.round_(turn, m)
            out = [tuple(x + d * k for x, k in zip(p, by)) for p, d in zip(out, places[:, 3].tolist())]
        return out

    def seen(self, front, turn: Sequence = Turn()) -> np.ndarray:
        """Where such places are in the drawing."""
        r, at = self.frame(turn)
        return self.lifted(front) @ np.array(r, float).T + np.array(at, float)

    def front(self, points) -> np.ndarray:
        """The places on the face, from the front, that are at these points of the drawing."""
        p = np.asarray(points, float).reshape(-1, 2)
        if self.side:
            return p - self.centre
        f = self.weights(p)[:, :2]
        for _ in range(30):
            off = p - self.seen(f)
            if np.abs(off).max() < 1e-12 * self.radii[0]:
                break
            d = self._depth(f)[1]
            a = self._rest[:, :2][None] + self._rest[:, 2][None, :, None] * d[:, None, :]
            det = a[:, 0, 0] * a[:, 1, 1] - a[:, 0, 1] * a[:, 1, 0]
            if np.abs(det).min() < .05:
                self._refuse(p[np.abs(det).argmin()])
            f = f + np.stack([a[:, 1, 1] * off[:, 0] - a[:, 0, 1] * off[:, 1], a[:, 0, 0] * off[:, 1] - a[:, 1, 0] * off[:, 0]], 1) / det[:, None]
        if (s := (f[:, 0] / self.radii[0]) ** 2 + np.abs(f[:, 1] / self.radii[1]) ** self.upright).max() > .97:
            self._refuse(p[s.argmax()])
        return f

    @staticmethod
    def _refuse(place):
        raise ValueError(f"the place ({place[0]:g}, {place[1]:g}) is past the rim of the form as it is seen: is `view` or `centre` right?")


class Alike:
    """One outline drawn in several ways, `{name: points}`, all by the same `verbs`; the first is how it is at rest. On a `form`
    the points are places on the face as seen from the front, and what opens from a `line` there goes as a jaw does (`Form.lifted`)."""

    def __init__(self, verbs, ways: Mapping[str, np.ndarray], form: Form | None = None, line: np.ndarray | None = None):
        self.verbs, self.names, self.form = verbs, tuple(ways), form
        points = [np.asarray(p, float).reshape(-1, 2) for p in ways.values()]
        for n, p in zip(self.names, points):
            if p.shape != points[0].shape:
                raise ValueError(f"the way {n!r} has {len(p)} points and {self.names[0]!r} has {len(points[0])}: drawings that are alike have the same curves")
        whole = points if form is None else np.split(form.lifted(np.concatenate(points), line), len(points))
        #: One matrix a way, the points at rest and how far each other way is from them.
        self.columns = [whole[0], *(w - whole[0] for w in whole[1:])]

    def values(self, weights: Mapping[str, object], frame=None, tall: float = 1.0) -> list[tuple]:
        """What its columns are multiplied by, the same for all outlines of one feature: `weights`, how much there is of each way but
        the first; `frame`, the form's in a turn (`Form.frame`); `tall`, how much farther up and down than drawn a way goes. The last is where all
        of it is."""
        r, at = frame or ([[1.0, 0.0], [0.0, 1.0]], (0.0, 0.0))
        axes = [(r[0][k], r[1][k]) for k in range(len(r[0]))]
        ways = axes if _one(tall) else [(tall * a, tall * b) if k == 1 else (a, b) for k, (a, b) in enumerate(axes)]
        return axes + [(0.0, 0.0) if _none(weights[n]) else (weights[n] * a, weights[n] * b) for n in self.names[1:] for a, b in ways] + [tuple(at)]

    def points(self, values) -> np.ndarray:
        """Its points in numbers."""
        return np.c_[np.concatenate(self.columns, axis=1), np.ones(len(self.columns[0]))] @ np.array(values, float)

    def path(self, values, **kw) -> LinearPath:
        """The core's node; `values` as `values` gives them, or a tracker's reads of them."""
        terms, live = [], []
        for c, column in enumerate(np.concatenate(self.columns, axis=1).T):
            if np.any(column) and not (_none(values[c][0]) and _none(values[c][1])):
                terms.append(column), live.append(values[c])
        out = [(np.stack(terms, axis=1).astype(np.float32), live)]
        if self.form is not None:
            out.append((np.ones((len(self.columns[0]), 1)), [values[-1]]))
        return LinearPath(self.verbs, out, **kw)


def _one(v) -> bool:
    return isinstance(v, (int, float)) and v == 1


def _none(v) -> bool:
    """A plain 0: a way that is never taken costs nothing."""
    return isinstance(v, (int, float)) and v == 0
