"""The drawing of a body that carries limbs goes with them.

A body turned about its back takes its shoulders and its hips round: seen from the side the near shoulder goes forward and the far one
back, and of the chest between them the near side is what one sees. So where a joint that carries a limb goes out of its place on the
body, by such a turn, a shrug or an arm raised high, **the body's own drawing goes there with it**: an armhole stays round its arm, and a hip
in its skirt. `Trunk` is that as a way of bending (`bend.Marks`, `chain.Chain`), added to the one the drawing has: its values are how far
those joints are out of their places, and its weights how much of that each point of the drawing takes.

**Across the body** it is the most at the joint. Seen from the side, that is the middle of a round thing, and it falls to nothing by the
edges, where the round goes out of sight; one side of the joint comes to be narrower and the other wider, as foreshortening has it, and never
so narrow that it folds. A body turned so is a little wider than from the side: some of its front shows. Of a body that faces us the
joints are at its edges, and each has its own half; its middle goes round to the side that comes to be behind.

**Along it** the waist takes up what is between the chest's turn and the hips'. Above the shoulders the collar goes less far, being narrower,
and what hangs below the hips goes with them."""

from __future__ import annotations

from typing import Mapping, Sequence

import numpy as np

from palladion import expr as X

from .bend import cubics
from .skeleton import SIDES, Skeleton, _cos, _sin

#: How much wider from the side a body is that is turned by a quarter, as a share of its width.
FRONT = .25
#: How deep a body that faces us is, against how wide.
DEEP = .5
#: How far to an edge a joint's share goes at least, in half widths of the body: less, and a quarter turn would fold the drawing.
ROOM = 1.5
#: The share of the way to an edge in which it begins to fall, and that in which it comes to rest at nothing.
TOP, FOOT = .34, .26
#: How much of the shoulders' way the collar goes; and how far past its joints a body that lies takes some, in its lengths.
COLLAR, PAST = .45, .35


def _smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def _falls(u: np.ndarray) -> np.ndarray:
    """From 1 at 0 to 0 at 1 as evenly as a smooth way can."""
    u = np.clip(np.abs(u), 0, 1)
    steep = 1 / (1 - (TOP + FOOT) / 2)
    begins = np.minimum(u, TOP) ** 2 / (2 * TOP) + np.maximum(u - TOP, 0)
    return 1 - steep * (begins - np.maximum(u - 1 + FOOT, 0) ** 2 / (2 * FOOT))


class Trunk:
    """What a body's drawing has of the limbs it carries. `outlines`: the (verbs, points) of the first drawing on it, whose edges are the
    body's. Its values, two numbers each, by their names (`names`): `(joint, "left")` and `(joint, "right")`, how far the first joints of
    the limbs that `joint` carries are out of their places on it, `(joint, "wider")` how much wider the body is there, as a vector along
    its width, and `(joint, "middle")` how far the middle of one that faces us goes."""

    def __init__(self, of: Skeleton, outlines: Sequence[tuple] = ()):
        s, carries = of, [j for j in of.order if j in of.carries]
        self.near = {1: 1, -1: 0, 0: None}[s.profile]  # a figure that looks to the right shows us its right side
        self.tops = {j: s.carries[j] for j in carries}
        places = np.array([s.rest[c.tops[self.near or 0]] if s.profile else np.mean([s.rest[t] for t in c.tops], axis=0) for c in self.tops.values()], float)
        first, last = places[0], places[-1]
        up = last - first if len(places) > 1 else np.zeros(2)
        size = float(np.linalg.norm(up)) or max(c.wide for c in self.tops.values())
        self.up = up / size if np.any(up) else np.array([0.0, 1.0])
        self.lies = abs(self.up[0]) > .7  # a body on four legs
        self.across = np.array([self.up[1], -self.up[0]])
        self._first, self._high, self._at = first, (places - first) @ self.up, (places - first) @ self.across
        self._wide = np.array([c.wide for c in self.tops.values()])
        self._past = PAST * size
        neck = next((n for n in s.order if s.parent[n] == carries[-1] and all(n not in c.tops for c in self.tops.values()) and
                     (np.array(s.rest[n]) - last) @ self.up > .05 * size), None)
        self._collar = None if self.lies or neck is None else float((np.array(s.rest[neck]) - first) @ self.up)
        self.names = tuple((j, k) for j in carries for k in ((("left", "right")[self.near], *(["wider"] if j != carries[0] and not self.lies else []))
                                                              if s.profile else ("left", "right", "middle")))
        self._edges = None if not s.profile else self._seen(outlines)
        limbs = {j for c in self.tops.values() for top in c.tops for j in s._down(top)}
        back = {j for n in (*carries, neck) if n is not None for j in _up_from(s, n)}
        riders = [] if self.near is None or self.lies else [n for n in s.order if s.parent[n] in self.tops and n not in limbs and n not in back]
        rides = [i for i, (_, what) in enumerate(self.names) if what in SIDES]
        self._riders = {n: self.weights([s.rest[n]])[0, rides].tolist() for n in riders}

    def _seen(self, outlines) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """How far the drawing goes to either side of the joints' line at heights along it."""
        points = []
        for verbs, p in outlines:
            for c, _ in cubics(verbs, p):
                t = np.linspace(0, 1, 9)[:, None, None]
                points.append(((1 - t) ** 3 * c[None, :, 0] + 3 * t * (1 - t) ** 2 * c[None, :, 1] + 3 * t * t * (1 - t) * c[None, :, 2] +
                               t ** 3 * c[None, :, 3]).reshape(-1, 2))
        wide = ROOM * self._wide.max()
        if not points:
            return np.array([0.0]), np.array([wide]), np.array([wide])
        h, x = self._told(np.concatenate(points))
        x = x - self._line(h)
        rows = np.linspace(h.min(), h.max(), 41)
        half = .75 * (rows[1] - rows[0]) + 1e-12
        out = [np.array([side(x[on]) if (on := np.abs(h - r) <= half).any() else np.nan for r in rows]) for side in (np.min, np.max)]
        for i, v in enumerate(out):
            known = np.isfinite(v)
            v = np.interp(rows, rows[known], v[known])
            for _ in range(4):
                v = np.convolve(np.r_[v[0], v, v[-1]], [.25, .5, .25], "valid")
            out[i] = np.maximum(-v if i == 0 else v, wide)
        return rows, out[0], out[1]

    def _told(self, points) -> tuple[np.ndarray, np.ndarray]:
        p = np.asarray(points, float).reshape(-1, 2) - self._first
        return p @ self.up, p @ self.across

    def _line(self, h: np.ndarray) -> np.ndarray:
        """Where across the body its limbs' joints are, at heights along it."""
        return np.interp(h, self._high, self._at)

    def __len__(self) -> int:
        return len(self.names)

    def _along(self, h: np.ndarray) -> np.ndarray:
        """Each carrying joint's share at heights along the body, a column each."""
        high, n = self._high, len(self._high)
        out = np.zeros((len(h), n))
        for k in range(n):
            v = np.ones(len(h))
            if k:
                v = v * _smooth((h - high[k - 1]) / (high[k] - high[k - 1]))
            if k + 1 < n:
                v = v * (1 - _smooth((h - high[k]) / (high[k + 1] - high[k])))
            elif self.lies:
                v = v * (1 - _smooth((h - high[k]) / self._past))
            elif self._collar is not None:
                v = v * (1 - (1 - COLLAR) * _smooth((h - high[k]) / (self._collar - high[k])))
            if not k and self.lies:
                v = v * (1 - _smooth((high[0] - h) / self._past))
            out[:, k] = v
        return out

    def weights(self, points) -> np.ndarray:
        """One row a point of the resting drawing, one column a value."""
        h, x = self._told(points)
        x, high, columns = x - self._line(h), self._along(h), []
        for k, (j, c) in enumerate(self.tops.items()):
            if self._edges is not None:
                rows, before, behind = self._edges
                columns.append(high[:, k] * _falls(x / np.where(x < 0, np.interp(h, rows, before), np.interp(h, rows, behind))))
                if (j, "wider") in self.names:
                    columns.append(high[:, k] * x)
                continue
            left, right = (_smooth(np.sign(side) * x / c.wide) for side in (c.side, -c.side))
            columns += [high[:, k] * left, high[:, k] * right, high[:, k] * (1 - left - right)]
        return np.stack(columns, axis=1)

    def slopes(self, points) -> np.ndarray:
        p, e = np.asarray(points, float).reshape(-1, 2), 1e-6 * max(self._past, 1e-9)
        return np.stack([(self.weights(p + d) - self.weights(p - d)) / (2 * e) for d in (np.array([e, 0.0]), np.array([0.0, e]))], axis=1)

    def taken(self, moves, out_by: Mapping[str, tuple], placed: Mapping, m=X) -> list[tuple]:
        """Its values in a pose, in the order of `names`: `out_by` how far each joint is out of its place."""
        out = []
        for j, what in self.names:
            c, twist = self.tops[j], moves.twist.get(j, 0.0)
            turned = placed[j].turn
            if what in SIDES:
                out.append(out_by.get(c.tops[SIDES.index(what)], (0.0, 0.0)))
                continue
            sine = _sin(twist, m)
            far = FRONT * sine * sine if what == "wider" else -DEEP * c.wide * c.side * sine
            x, y = (float(v) for v in self.across)
            cos, sin = _cos(turned, m), _sin(turned, m)
            out.append((far * (cos * x - sin * y), far * (sin * x + cos * y)))
        return out

    def riding(self, shifts: Mapping[str, tuple]) -> dict[str, tuple]:
        """How far what else hangs from the body, a knot or a tail, goes with its drawing, of a body seen from the side; by how far the joints of its
        limbs are shifted."""
        near = {j: shifts[t] for j, c in self.tops.items() if (t := c.tops[self.near or 0]) in shifts}
        if self.near is None or not near:
            return {}
        out = {}
        for n, share in self._riders.items():
            of = [(w, near[j]) for w, j in zip(share, self.tops) if w and j in near]
            if of:
                out[n] = tuple(sum(w * v[i] for w, v in of) for i in (0, 1))
        return out

    def poses(self) -> list[np.ndarray]:
        """Moves to measure a drawing's bend by: the body turned far either way, and a shoulder drawn up."""
        out = []
        for k, (j, c) in enumerate(self.tops.items()):
            for way in ((.8, 0.0), (-.8, 0.0), (0.0, .5)):
                m = np.zeros((len(self), 2))
                for i, (of, what) in enumerate(self.names):
                    if of == j:
                        m[i] = np.array(way) * c.wide if what in ("left", "right") else (FRONT * .6, 0.0) if what == "wider" else (DEEP * way[0] * c.wide, 0.0)
                out.append(m)
        return out


def _up_from(s: Skeleton, joint: str) -> list[str]:
    out = [joint]
    while s.parent[out[-1]] is not None:
        out.append(s.parent[out[-1]])
    return out


__all__ = ["Trunk"]
