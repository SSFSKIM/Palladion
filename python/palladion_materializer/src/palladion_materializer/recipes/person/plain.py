"""The plain person: MakeHuman's face, with the shapes that its artists gave it, teeth, a tongue and two eyes (CC0,
``person.npz``, written by ``scripts/make_person_data.py``). Whatever acts is made right here once, on this one face whose eyes are
true balls, and only then laid on others: ``Face`` is the dense skin of it with its lids posed as an eye asks, ``fit.py`` lays it on."""

from __future__ import annotations

import functools
from pathlib import Path

import numpy as np

from ..clean import groups
from ..colour import step
from ..rays import Rays, dot, unit
from .surface import Near, edges, mean_of, normals

LIDS = {"left": ([263, 466, 388, 387, 386, 385, 384, 398, 362], [263, 249, 390, 373, 374, 380, 381, 382, 362]),
        "right": ([33, 246, 161, 160, 159, 158, 157, 173, 133], [33, 7, 163, 144, 145, 153, 154, 155, 133])}  # upper and lower, from the outer corner
IRIS = {"left": range(473, 478), "right": range(468, 473)}
BROWS = {"left": ([300, 293, 334, 296, 336], [276, 283, 282, 295, 285]), "right": ([70, 63, 105, 66, 107], [46, 53, 52, 65, 55])}  # upper and lower edge, from outside
OVAL = [10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127,
        162, 21, 54, 103, 67, 109]
LIPS_IN = [78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 415, 310, 311, 312, 13, 82, 81, 80, 191]
LIPS_OUT = [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185]
MEET = [(191, 95), (80, 88), (81, 178), (82, 87), (13, 14), (312, 317), (311, 402), (310, 318), (415, 324)]  # upper and lower
SIDES = ("left", "right")


@functools.cache
def data() -> dict[str, np.ndarray]:
    with np.load(Path(__file__).with_name("person.npz"), allow_pickle=False) as z:
        return {k: z[k] for k in z.files}


def moves(name: str, of: str = "") -> np.ndarray:
    """How far each point goes with a shape: of the skin, or of the ``teeth/`` or ``tongue/``."""
    d = data()
    out = np.zeros((len(d[f"{of}points"]), 3))
    out[d[f"{of}{name}.at"]] = d[f"{of}{name}.by"] * 1e-5
    return out


def three(quads: np.ndarray) -> np.ndarray:
    t = np.concatenate([quads[:, :3], quads[:, [0, 2, 3]]])
    return t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])]


def finer(quads: np.ndarray, uv: np.ndarray):
    """Each face in four with the new points on a smooth skin (Catmull and Clark's; its edge stays): the matrix from the old points
    to the new, the faces, and their corners' places in a picture."""
    from scipy.sparse import coo_matrix, diags, identity

    n = int(quads.max()) + 1
    e = np.concatenate([np.stack([quads[:, i], quads[:, (i + 1) % 4]], 1) for i in range(4)])
    u, back, times = np.unique(np.sort(e, 1), axis=0, return_inverse=True, return_counts=True)
    back, mid = back.reshape(4, -1).T + n, n + len(u) + np.arange(len(quads))
    m = n + len(u) + len(quads)
    rows = np.concatenate([np.arange(n), np.repeat(n + np.arange(len(u)), 2), np.repeat(mid, 4)])
    cols, much = np.concatenate([np.arange(n), u.ravel(), quads.ravel()]), np.concatenate([np.ones(n), np.full(2 * len(u), .5), np.full(4 * len(quads), .25)])
    first = coo_matrix((much, (rows, cols)), (m, n)).tocsr()
    new = np.concatenate([np.stack([quads[:, i], back[:, i], mid, back[:, i - 1]], 1) for i in range(4)])
    centre = uv.mean(1)
    where = np.concatenate([np.stack([uv[:, i], (uv[:, i] + uv[:, (i + 1) % 4]) / 2, centre, (uv[:, i] + uv[:, i - 1]) / 2], 1) for i in range(4)])
    k = np.bincount(new.ravel(), minlength=m)
    a = coo_matrix((np.ones(new.size), (new.ravel(), np.repeat(np.arange(len(new)), 4))), (m, len(new))).tocsr()
    a = diags(1 / np.maximum(k, 1)) @ a @ (a.T / 4)
    edge = np.zeros(m, bool)
    rim = np.flatnonzero(times == 1)
    edge[u[rim].ravel()] = edge[n + rim] = True
    w = np.where(edge | (k == 0), 0, 4 / np.maximum(k, 1))
    return ((identity(m) + diags(w) @ (a - identity(m))) @ first).tocsr(), new, where


class Lids:
    """One eye of the plain face: its ball, and the skin round it by where it is about the line from corner to corner: how far along that line, how
    high (an angle about it) and how far from it. A lid turns about that line and lies on the ball where it covers it."""

    def __init__(self, face: "Face", k: int):
        d = data()
        self.c, self.r = d["balls"][k, :3].astype(float), float(d["balls"][k, 3])
        near = Near(face.points, face.three)
        up, low = (near.at(face.points, near((d["points"][d["rims"][2 * k + i]] * d["rims_share"][2 * k + i][..., None]).sum(1))) for i in (0, 1))
        self.a = unit((up[-1] + low[-1] - up[0] - low[0]) / 2)
        f = np.array([0, -1.0, 0])
        self.f = unit(f - self.a * (self.a @ f))
        u = np.array([0, 0, 1.0])
        self.u = unit(u - self.a * (self.a @ u) - self.f * (self.f @ u))
        self.ends = 0.0, 1.0
        a, b = (np.mean([self.polar(x[[i]])[0][0] for x in (up, low)]) for i in (0, -1))
        self.ends = a, b - a
        self.t = np.linspace(-.4, 1.4, 91)
        self.high, self.low = (self.rim(x) for x in (up, low))
        marks = np.concatenate([face.marks_of(BROWS[SIDES[k]][1])])
        t, h, _ = self.polar(marks)
        o = np.argsort(t)
        self.brow = np.maximum(np.interp(self.t, t[o], h[o]), self.high + .35)  # nothing of the skin over it moves with the lid

    def polar(self, x):
        v = x - self.c
        y, z = v @ self.f, v @ self.u
        return (v @ self.a - self.ends[0]) / self.ends[1], np.arctan2(z, y), np.hypot(y, z)

    def seen(self, v):
        """Places (from the ball's middle) as one sees them from in front, taken to lie on the lids: along, and as an angle."""
        x, z = v @ self.a, v @ self.u
        deep = np.sqrt(np.maximum((1.03 * self.r) ** 2 - x * x, (.35 * self.r) ** 2))
        t, h = (x - self.ends[0]) / self.ends[1], np.arcsin(np.clip(z / deep, -.94, .94))
        o = np.argsort(t)
        return t[o], h[o]

    def back(self, t, h, rho):
        s = self.ends[0] + t * self.ends[1]
        return self.c + s[:, None] * self.a + (rho * np.cos(h))[:, None] * self.f + (rho * np.sin(h))[:, None] * self.u

    def rim(self, line):
        """A lid's edge as an angle at each of ``self.t``."""
        t, h, _ = self.polar(line)
        o = np.argsort(t)
        return np.interp(self.t, t[o], h[o])

    def lip(self, face: "Face", at: np.ndarray, upper: bool) -> tuple[np.ndarray, np.ndarray]:
        """The outer lip of a lid's edge, where lashes stand, at places along the eye: between which two points of the skin, and how much of each."""
        x, e, sign = face.points, edges(face.three), 1 if upper else -1
        t, h, rho = self.polar(x)
        e = e[((rho < 1.7 * self.r) & ((x - self.c) @ self.f > 0))[e].all(1)]
        own, mid, out, share = np.interp(at, self.t, self.high if upper else self.low), np.interp(at, self.t, (self.high + self.low) / 2), [], []
        ahead = sign * ((x - self.c) @ self.u) - .7 * ((x - self.c) @ self.f)
        for s, high, middle in zip(at, own, mid):
            i, j = e[(t[e[:, 0]] - s) * (t[e[:, 1]] - s) < 0].T
            k = (s - t[i]) / (t[j] - t[i])
            mix = lambda v: v[i] * (1 - k) + v[j] * k  # noqa: B023, E731
            best = np.argmin(np.where((np.abs(mix(h) - high) < .3) & (sign * (mix(h) - middle) > 0), mix(ahead), np.inf))
            out.append((i[best], j[best])), share.append((1 - k[best], k[best]))
        return np.array(out), np.array(share)

    def made(self, face: "Face", name: str) -> None:
        """Takes up the skin that goes with its lids, at rest and shut."""
        x, shut = face.points, face.points + face.shape(f"eyeBlink{name}")
        self.on = np.flatnonzero((np.linalg.norm(x - self.c, axis=1) < 3.4 * self.r) & ((x - self.c) @ self.f > -.6 * self.r))
        on = self.on
        self.x, self.soft = x[on], step(3.4 - np.linalg.norm(x[on] - self.c, axis=1) / self.r, 0, .8)
        self.t0, self.h0, self.rho0 = self.polar(self.x)
        at = lambda v: np.interp(self.t0, self.t, v)  # noqa: E731
        self.under = self.h0 < (at(self.high) + at(self.low)) / 2
        lining = face.lining[on] > .5
        self.goes = step(face.lining[on], .1, .6)  # what lies behind a lid goes with its edge
        size = np.linalg.norm(self.x - self.c, axis=1) / self.r
        self.least = np.where(lining, 0, np.clip(size, 1.012, 1.045))
        self.sinks = step(face.lining[on], .3, .8)
        self.polar1 = self.polar(self.outside(shut[on], np.where(lining, 1.004, 1.045)))
        self._closed(face)
        k = np.flatnonzero(np.abs(self.h0 - at(self.high)) < .06)  # the edge of the upper lid, shut
        k = k[~self.under[k]]
        self.meets = np.minimum(self._line(self.polar1[0][k], self.polar1[1][k]), self.high)

    def _closed(self, face: "Face") -> None:
        """The shut upper lid ends where the lower one begins, lip on lip: the shape as it was made goes on over it."""
        t, number = np.linspace(.05, .93, 45), np.full(len(face.points), -1)
        number[self.on] = np.arange(len(self.on))
        lips = []
        for upper in (True, False):
            two, much = self.lip(face, t, upper)
            lips.append([(v[number[two]] * much).sum(1) for v in self.polar1[1:]])
        by = [np.interp(self.t0, np.r_[0, t, 1], np.r_[0, low - up, 0]) for up, low in zip(*lips)]
        at = lambda v: np.interp(self.t0, self.t, v)  # noqa: E731
        much = np.where(self.under, 0, 1 - step((self.h0 - at(self.high)) / np.maximum(at(self.brow - self.high), .1), 0, .8) * (1 - self.goes))
        a, h, rho = self.polar1
        self.polar1 = a, h + by[0] * much, rho + (by[1] + .004 * self.r) * much

    def _line(self, t, h):
        """The mean of angles along the lid."""
        w = np.exp(-((self.t[:, None] - t) / .03) ** 2) + 1e-9
        return (w * h).sum(1) / w.sum(1)

    def posed(self, high, low, shut: float = 0.0) -> np.ndarray:
        """The skin round the eye with the upper lid's edge at the angles ``high`` and the lower one's at ``low`` (over ``self.t``), and from there ``shut``."""
        at = lambda v: np.interp(self.t0, self.t, v)  # noqa: E731
        closes = np.clip((self.high - high) / np.maximum(self.high - self.meets, .05), 0, .8)
        a = at(closes + shut * (1 - closes))
        wider, lower = np.maximum(high - self.high, 0), low - self.low  # an eye as wide as a drawn one moves more of the skin about it, or that would fold
        most = 1.7 * np.maximum(wider, np.abs(lower))
        above = (self.h0 - at(self.high)) / at(np.maximum(np.maximum(self.brow - self.high, most), .1))
        goes, even = wider * (1 - shut) + lower * shut, np.exp(-.5 * ((self.t[:, None] - self.t) / .22) ** 2)
        broad = step(above, 0, .5) * (1 - self.goes)  # further up all of a brow goes along, or it would tear over the corner of the eye
        up = (at(goes) * (1 - broad) + at(even @ goes / even.sum(1)) * broad) * (1 - step(above) * (1 - self.goes))
        down = at(lower) * (1 - step((at(self.low) - self.h0) / at(np.maximum(.8, most))) * (1 - self.goes))  # the lower lid stays, and the upper one comes down to it
        t1, h1, rho1 = self.polar1
        t, h, rho = (p + a * (q - p) for p, q in zip((self.t0, self.h0, self.rho0), (t1, h1, rho1)))
        h = h + np.where(self.under, down, up) * self.soft
        x = self.back(t, h, rho)
        x = self.outside(x, self.least + (1.045 - self.least) * np.clip(a, 0, 1) * (self.least > 0))
        v = x - self.c  # what is behind a lid's edge goes into the ball: nothing is seen between them, and nothing of it through the lid
        return x + v * (self.sinks * (.965 * self.r / np.maximum(np.linalg.norm(v, axis=1), 1e-9) - 1))[:, None]

    def outside(self, x, least):
        """Points kept out of the ball, ``least`` of its size from its middle."""
        v = x - self.c
        d = np.sqrt(dot(v, v))
        least = least * self.r * step((v @ self.f) / self.r, -.9, -.2)  # less and less behind it, or the skin beside an eye folds
        return self.c + v * np.maximum(least / np.maximum(d, 1e-9), 1)[:, None]


class Face:
    """The plain face as a dense skin, and all that its lids do."""

    def __init__(self, levels: int = 2):
        from scipy.spatial import cKDTree

        d = data()
        self.coarse = d["points"].astype(float)
        on = d["part"] == 1
        quads, uv = d["faces"][on].astype(np.int64), d["uv"][d["uv_of"][on]].astype(float)
        self.used, quads = np.unique(quads, return_inverse=True)
        quads, m = quads.reshape(-1, 4), None
        for _ in range(levels):
            s, quads, uv = finer(quads, uv)
            m = s if m is None else s @ m
        self.matrix, self.quads, self.uv = m, quads, uv
        self.points = m @ self.coarse[self.used]
        self.three = three(quads)
        soft = lambda name: np.asarray(m @ d[name][self.used].astype(float))  # noqa: E731
        self.inner, self.lining = soft("inner") > .5, soft("lining")
        self.mean = mean_of(quads, len(self.points))
        self.edge = self._edge()
        # The bag of the mouth goes whole with the teeth from some way behind the lips on.
        lips = self.points[:, 2] < d["balls"][0, 2] - 1.6 * d["balls"][0, 3]
        self.within = self._behind(self.inner & lips)  # how far in it lies, along the skin
        self.deep = step(self.within, .008, .028)
        self.marks = d["marks"], d["marks_share"].astype(float)
        self.lips = self._lips()
        self.nostrils = self._nostrils()  # what lies in the nose is skin as that is outside of it
        self.inner &= ~self.nostrils
        # What of the mouth lies behind its lips and cheeks, seen from in front.
        about = np.linalg.norm(self.points - self.marks_of([13, 14]).mean(0), axis=1) < .045
        nose = cKDTree(self.points[self.nostrils]).query(self.points)[0] < .008  # the inner side of a wing is no lip's
        self.behind = about & (self.inner | ~nose) & ~self.nostrils & (Rays(self.points, self.three).cast(self.points - (0, 2e-4, 0), np.broadcast_to((0.0, -1.0, 0.0), self.points.shape)).face >= 0)
        self.eyes = [Lids(self, k) for k in (0, 1)]
        for e, name in zip(self.eyes, ("Left", "Right")):
            e.made(self, name)

    def _behind(self, which: np.ndarray) -> np.ndarray:
        """How far each of these points lies behind the others, along the skin."""
        return np.where(which, self._beside(np.flatnonzero(~which)), 0)

    def _edge(self) -> np.ndarray:
        """How far each point is from the edge about the whole face: the longest of those that it has, for a mouth and eyes have theirs."""
        from scipy.spatial import cKDTree

        two, times = np.unique(np.sort(np.concatenate([self.three[:, [i, (i + 1) % 3]] for i in range(3)]), 1), axis=0, return_counts=True)
        a, b = two[times == 1].T
        of = groups(len(self.points), a, b)[a]
        its = of == max(np.unique(of), key=lambda i: np.ptp(self.points[a[of == i], 2]))
        t = np.linspace(0, 1, 9)[:-1, None, None]
        line = self.points[a[its]] * (1 - t) + self.points[b[its]] * t
        return np.where(self.inner, .1, cKDTree(line.reshape(-1, 3)).query(self.points)[0])

    def _beside(self, some: np.ndarray, limit: float = .1) -> np.ndarray:
        """How far each point is from ``some``, along the skin."""
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import dijkstra

        e = edges(self.three)
        far, n = np.linalg.norm(self.points[e[:, 0]] - self.points[e[:, 1]], axis=1), len(self.points)
        g = coo_matrix((np.r_[far, far], (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (n, n)).tocsr()
        return np.minimum(dijkstra(g, indices=some, min_only=True, limit=limit), limit)

    def _nostrils(self) -> np.ndarray:
        """The skin inside the nose."""
        its = self.inner & (self.lining == 0)
        on = self.three[its[self.three].all(1)]
        of, out = groups(len(self.points), on[:, [0, 1]].ravel(), on[:, [1, 2]].ravel()), np.zeros(len(self.points), bool)
        for i in np.unique(of[its]):
            piece = its & (of == i)
            out |= piece & (self.deep[piece].max() == 0) & (self.points[piece, 2].mean() > self.marks_of([0])[0, 2])
        return out

    def _lips(self) -> list[np.ndarray]:
        """Points of the upper lip where it looks down on the lower one, and of that where it looks up."""
        from scipy.spatial import cKDTree

        x, n, line = self.points, normals(self.points, self.three)[:, 2], self.marks_of(LIPS_IN)
        near = (cKDTree(line).query(x)[0] < .007) & (np.abs(x[:, 0]) < np.abs(line[:, 0]).max())
        o = np.argsort(line[:, 0])
        over = x[:, 2] - np.interp(x[:, 0], line[o, 0], line[o, 2])
        return [np.flatnonzero(near & (n * way > .25) & (over * way < .002)) for way in (-1, 1)]

    def marks_of(self, which=slice(None), points=None) -> np.ndarray:
        """Where the detector's marks lie on it."""
        corner, share = self.marks
        return ((self.coarse if points is None else points)[corner[which]] * share[which][..., None]).sum(1)

    def shape(self, name: str) -> np.ndarray:
        return self.matrix @ moves(name)[self.used]
