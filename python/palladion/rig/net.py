"""The net under a drawing that bends: triangles whose corners go where the drawing goes, so that a paint can lie on the
drawing as it was at rest and bend with it (the engine's `RestMesh`; a light, a picture, the grain of a paper).

The net never shows. The outline alone is the drawing's edge, so the triangles needn't follow it: they are the squares of a
grid that the drawing touches, smaller where it bends more. A square whose neighbour is smaller has the neighbour's corners
on its sides too, so no side has a gap, whatever the pose. Where a limb bends as short as an elbow its squares would have to be very small, for a
light turns with each triangle: at a hinge strips across the chain lie over them, fine along it and wide across."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Callable, Sequence

import numpy as np

from palladion.rig.bend import TOLERANCE
from palladion.rig.light import covered

#: How far off its place a paint may lie: a pixel of a 4K frame. An arm of two bones then takes some 570 triangles; half of it
#: would take twice as many.
SLACK = 10 * TOLERANCE
#: What is painted less than this shows what lies behind it, and ends a net that folds onto itself.
FULL = .9
#: And less than this is empty; between the two is a painting's soft edge.
EMPTY = .04
#: How far a drawing with light on it is to turn from one triangle to the next, in radians, in the farthest pose the net is made for.
TURN = .13
#: But at most so many strips along a hinge, and rows to one side of it. An elbow at a right angle is then lit as it bends within 5 degrees but
#: for a hundredth of it, deep in its crease, and no seam shows; twice the rows would take twice the triangles for 3 degrees.
ALONG, ACROSS = 40, 4


@dataclass(frozen=True)
class Net:
    """`places` the corners at rest (n x 2), `triangles` three corners each, a later one lying over an earlier, and each
    corner's `weights`, a row a corner, by the way of bending that the drawing has too."""

    places: np.ndarray
    triangles: np.ndarray
    weights: np.ndarray

    def bent(self, moves) -> np.ndarray:
        """The corners in a pose, in numbers."""
        return self.places + self.weights @ np.asarray(moves, dtype=np.float64)

    def at_rest(self, points, moves) -> np.ndarray:
        """Where points of the bent drawing lay at rest: by the last triangle that holds each, and NaN outside of all."""
        now, p = self.bent(moves), np.asarray(points, dtype=np.float64).reshape(-1, 2)
        a, b, c = (now[self.triangles[:, i]] for i in range(3))
        out = np.full(p.shape, np.nan)
        twice = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        good = np.flatnonzero(twice != 0)
        for i, q in enumerate(p):
            u = ((q[0] - a[good, 0]) * (c[good, 1] - a[good, 1]) - (q[1] - a[good, 1]) * (c[good, 0] - a[good, 0])) / twice[good]
            v = ((b[good, 0] - a[good, 0]) * (q[1] - a[good, 1]) - (b[good, 1] - a[good, 1]) * (q[0] - a[good, 0])) / twice[good]
            held = np.flatnonzero((u >= -1e-9) & (v >= -1e-9) & (u + v <= 1 + 1e-9))
            if len(held):
                k = held[-1]
                out[i] = np.array([1 - u[k] - v[k], u[k], v[k]]) @ self.places[self.triangles[good[k]]]
        return out


def net(outlines: Sequence[tuple], way, *, moves: Sequence[np.ndarray], margin: float = 0.0, tolerance: float = SLACK,
        over: Callable[[np.ndarray], np.ndarray] | None = None, seen: Callable[[np.ndarray], np.ndarray] | None = None,
        rim: bool = False, lit: bool = False) -> Net:
    """The net under a part: `outlines` its (verbs, points) at rest, `way` what bends them, `moves` the poses it will take, as
    `bendable` has them. Between its corners a triangle is off the true bend by `tolerance` at most.

    `margin` is how far beyond the outlines something of the part can be drawn: half the width of its widest stroke.
    `over` says for places at rest which lie over which where the part folds onto itself, the greater over the smaller: for
    an arm `lambda p: chain.place(p)[0]`, the forearm over the upper arm.
    `seen` says how much is painted at places at rest, 0 to 1, for what is empty to lie under all that is painted where the part folds
    onto itself. `rim`: less is painted than the outlines hold, a picture, whose outline goes a little away from the painting: there its
    triangles end at the painting's own edge, or the empty rim of a forearm would lie over the upper arm.
    `lit`: light lies on it, which turns with each triangle, so that none turns much farther than the next (TURN)."""
    points = np.concatenate([np.asarray(p, float).reshape(-1, 2) for _, p in outlines])
    low, high = points.min(0), points.max(0)
    size = float((high - low).max())
    if not size > 0:
        raise ValueError("net: the outlines enclose nothing")
    fine = 64  # the smallest square there can be, as a share of the part
    unit = size / fine
    pad = int(np.ceil(margin / unit)) + 1
    count = np.ceil((high - low) / unit).astype(int) + 2 * pad
    top = 16
    count = (np.ceil(count / top) * top).astype(int)
    corner = (low + high) / 2 - count * unit / 2
    touched = covered(outlines, (*corner, *(corner + count * unit)), (int(count[1]) * 4, int(count[0]) * 4))[::-1] > 0  # rows from below
    from scipy import ndimage

    near = ndimage.distance_transform_edt(~touched) * unit / 4 <= margin + unit / 2
    near = near.reshape(count[1], 4, count[0], 4).any((1, 3))
    poses = [np.asarray(m, dtype=np.float64) for m in moves]

    def off(x, y, w):
        """For squares: how far their two triangles miss the bend, at the worst of the middles of sides and square."""
        at = np.array([(0, 0), (1, 0), (1, 1), (0, 1), (.5, 0), (1, .5), (.5, 1), (0, .5), (.5, .5)])
        p = corner + (np.stack([x, y], 1)[:, None] + at * w) * unit
        weights = way.weights(p.reshape(-1, 2)).reshape(len(x), 9, -1)
        ends = weights[:, :4]
        middles = np.stack([ends[:, 0] + ends[:, 1], ends[:, 1] + ends[:, 2], ends[:, 2] + ends[:, 3], ends[:, 3] + ends[:, 0], ends[:, 0] + ends[:, 2]], 1) / 2
        miss = weights[:, 4:] - middles
        return np.max([np.linalg.norm(miss @ m, axis=-1).max(1) for m in poses], axis=0) if poses else np.zeros(len(x))

    strips = _strips(way, corner + np.argwhere(near)[:, ::-1] * unit, unit, poses, tolerance) if lit else None
    edge = np.zeros_like(near)
    if seen is not None and over is not None and poses and (rim or strips is not None):
        edge = _folded(corner, unit, near, way, poses, over, seen)
        if not rim:  # of a drawing only the wide strips need it
            at = np.argwhere(edge)
            edge[tuple(at[~strips.holds(corner + (at[:, None, ::-1] + .5) * unit)].T)] = False

    def turns(x, y, w):
        """For squares: how much farther one of their corners turns than another, at the worst."""
        p = corner + (np.stack([x, y], 1)[:, None] + np.array([(0, 0), (1, 0), (0, 1), (1, 1)]) * w) * unit
        lean = _lean(way.slopes(p.reshape(-1, 2)), poses).reshape(len(poses), len(x), 4)
        return np.abs(_wrapped(lean - lean[..., :1])).max((0, 2))

    squares, w = [], top
    y, x = (v.ravel() * top for v in np.mgrid[:count[1] // top, :count[0] // top])
    while len(x):
        has = np.array([near[b:b + w, a:a + w].any() for a, b in zip(x, y)])
        x, y = x[has], y[has]
        if strips is not None and len(x):  # what the strips cover whole needs none
            bare = ~strips.holds(corner + (np.stack([x, y], 1)[:, None] + np.array([(0, 0), (1, 0), (0, 1), (1, 1), (.5, .5)]) * w) * unit)
            x, y = x[bare], y[bare]
        split = off(x, y, w) > tolerance if w > 1 and len(x) else np.zeros(len(x), bool)
        if w > 2 and len(x):
            split |= np.array([edge[b:b + w, a:a + w].any() for a, b in zip(x, y)])
        if lit and w > 1 and len(x) and poses:
            turning = turns(x, y, w) > 3 * TURN
            if strips is not None:  # but under the strips' edge
                turning &= ~strips.holds(corner + (np.stack([x, y], 1)[:, None] + .5 * w) * unit)
            split |= turning
        squares += [(a, b, w) for a, b in zip(x[~split], y[~split])]
        x, y, w = x[split], y[split], w // 2
        x, y = np.concatenate([x, x + w, x, x + w]), np.concatenate([y, y, y + w, y + w])
    index: dict = {}
    for a, b, w in squares:
        for q in ((a, b), (a + w, b), (a + w, b + w), (a, b + w)):
            index.setdefault((2 * q[0], 2 * q[1]), len(index))
    triangles = []
    for a, b, w in squares:
        ring = []
        for (p, q), (dx, dy) in zip(((a, b), (a + w, b), (a + w, b + w), (a, b + w)), ((1, 0), (0, 1), (-1, 0), (0, -1))):
            ring += [k for i in range(w) if (k := index.get((2 * (p + i * dx), 2 * (q + i * dy)))) is not None]
        if len(ring) == 4:  # the diagonal goes to and fro, so that no pose leans one way
            i, j, k, l = ring if (a // w + b // w) % 2 else ring[1:] + ring[:1]
            triangles += [(i, j, k), (i, k, l)]
        else:
            middle = index.setdefault((2 * a + w, 2 * b + w), len(index))
            triangles += [(middle, ring[i], ring[(i + 1) % len(ring)]) for i in range(len(ring))]
    places = corner + np.array(list(index), dtype=np.float64) / 2 * unit
    triangles = np.array(triangles, dtype=np.uint32).reshape(-1, 3)
    if strips is not None:
        triangles = np.concatenate([triangles, strips.triangles.astype(np.uint32) + len(places)])
        places = np.concatenate([places, strips.places])
    if edge.any():
        places, triangles = _cut(places, triangles, seen, edge, corner, unit, FULL)
        if rim:  # the painting's soft edge over what is empty, too
            places, triangles = _cut(places, triangles, seen, edge, corner, unit, EMPTY)
    if over is not None:
        middle = places[triangles].mean(1)
        cell = np.clip(((middle - corner) / unit * 4).astype(int), 0, np.array(touched.shape)[::-1] - 1)
        inside = touched[cell[:, 1], cell[:, 0]]  # what lies past the outline is over what is behind, and under its own part
        step = np.asarray(over(middle), dtype=float)
        step = np.floor((step - step.min()) / (np.ptp(step) or 1) * 12)
        if seen is None:
            triangles = triangles[np.lexsort((inside, step))]
        else:  # what is empty under all that is painted, a soft edge between them
            shows = seen(middle)
            triangles = triangles[np.lexsort((step, np.where(shows >= FULL, 2, shows >= EMPTY)))]
    return Net(places, triangles, way.weights(places))


def _wrapped(a):
    return (a + np.pi) % (2 * np.pi) - np.pi


def _lean(slopes: np.ndarray, poses, across: np.ndarray | None = None) -> np.ndarray:
    """In each pose, how far the drawing is turned at places with these `slopes`: a line through each, along `across` at rest or upright."""
    d = np.array([[0.0, 1.0]]) if across is None else across
    on = np.einsum("nd,ndk->nk", np.broadcast_to(d, (len(slopes), 2)), slopes)
    out = []
    for m in poses:
        q = d + on @ m
        out.append(np.arctan2(q[:, 1] * d[:, 0] - q[:, 0] * d[:, 1], (q * d).sum(1)))
    return np.array(out)


@dataclass(frozen=True)
class _Strips:
    """The net at a chain's hinges: `spans`, each a stretch along it and how far it goes to either side."""

    chain: object
    spans: list
    places: np.ndarray
    triangles: np.ndarray

    def holds(self, points: np.ndarray) -> np.ndarray:
        """Which sets of places (n x k x 2) one of the spans has whole."""
        s, d = (v.reshape(points.shape[:2]) for v in self.chain.place(points.reshape(-1, 2)))
        out = np.zeros(len(points), bool)
        for a, b, right, left in self.spans:
            out |= ((s >= a) & (s <= b) & (d >= -right) & (d <= left)).all(1)
        return out


def _strips(way, cells: np.ndarray, unit: float, poses, tolerance: float) -> _Strips | None:
    """Strips across a chain where it has a hinge, `cells` the lower corners of the squares that its drawing touches."""
    from palladion.rig.chain import Chain

    chain = next((w for w in (way, getattr(way, "first", None)) if isinstance(w, Chain)), None)
    if chain is None or not chain.hinges or not poses:
        return None
    s, d = chain.place(cells + unit / 2)
    spans, places, triangles, count = [], [], [], 0
    for a, b in ((chain.start[j] - chain.bends[j - 1], chain.start[j] + chain.bends[j - 1]) for j in chain.hinges):
        on = (s > a - unit) & (s < b + unit)
        if not on.any():
            continue
        left, right = max(float(d[on].max()) + unit, unit), max(float(-d[on].min()) + unit, unit)
        along = np.linspace(a, b, 257)
        _, _, _, bend = chain.middle(along)
        if (bend * left).max() > .7 or (-bend * right).max() > .7:  # it was drawn bent, and its strips would cross
            continue

        def at(s, d):
            p, on, _, _ = chain.middle(s)
            return p + d[:, None] * np.c_[-on[:, 1], on[:, 0]]

        def lean(s, d):
            return _lean(way.slopes(at(s, d)), poses, chain.middle(s)[1])

        rows = np.concatenate([np.linspace(-right, 0, 5), np.linspace(0, left, 5)[1:]])
        turned = np.array([lean(along, np.full(len(along), v)) for v in rows])  # rows x poses x places
        grows = np.abs(_wrapped(np.diff(turned, axis=2))).max((0, 1))
        sides = np.abs(_wrapped(turned - turned[4])).max(1)
        n, up = max(int(np.ceil(grows.sum() / TURN)), 6), [max(int(np.ceil(sides[k].max() / TURN)), 1) for k in (slice(0, 5), slice(4, 9))]
        n, up = min(n, ALONG), [min(k, ACROSS) for k in up]
        for _ in range(4):
            far = np.r_[0, np.cumsum(grows + grows.sum() / 512 + 1e-9)]
            u = np.interp(np.linspace(0, far[-1], n + 1), far, along)
            v = np.concatenate([np.linspace(-right, 0, up[0] + 1), np.linspace(0, left, up[1] + 1)[1:]])
            U, V = np.meshgrid(u, v, indexing="ij")
            grid = at(U.ravel(), V.ravel())
            w = way.weights(grid).reshape(len(u), len(v), -1)
            grid = grid.reshape(len(u), len(v), 2)

            def miss(p, q, middle):
                own = way.weights(((p + q) / 2).reshape(-1, 2)).reshape(middle.shape)
                return max(float(np.linalg.norm((own - middle) @ m, axis=-1).max()) for m in poses)

            one, other = miss(grid[1:], grid[:-1], (w[1:] + w[:-1]) / 2), miss(grid[:, 1:], grid[:, :-1], (w[:, 1:] + w[:, :-1]) / 2)
            if one <= tolerance and other <= tolerance:
                break
            n = min(n if one <= tolerance else int(np.ceil(n * min((one / tolerance) ** .5 * 1.05, 3))), 4 * ALONG)
            up = up if other <= tolerance else [int(np.ceil(k * min((other / tolerance) ** .5 * 1.05, 3))) for k in up]
        i, j = (k.ravel() for k in np.meshgrid(np.arange(n), np.arange(len(v) - 1), indexing="ij"))
        p, q, r, t = (count + (i + x) * len(v) + j + y for x, y in ((0, 0), (1, 0), (1, 1), (0, 1)))
        odd = (i + j) % 2 == 0
        triangles += [np.where(odd[:, None], np.c_[p, q, r], np.c_[q, r, t]), np.where(odd[:, None], np.c_[p, r, t], np.c_[q, t, p])]
        places.append(grid.reshape(-1, 2))
        spans.append((a, b, right, left))
        count += len(places[-1])
    return _Strips(chain, spans, np.concatenate(places), np.concatenate(triangles)) if spans else None


def _folded(corner, unit, near, way, poses, over, seen) -> np.ndarray:
    """Which squares have the painting's edge in them and come to lie over another part of it, in some pose."""
    from scipy.spatial import cKDTree

    at = np.argwhere(near)[:, ::-1]
    p = corner + (at[:, None] + np.array([(.5, .5), (0, 0), (1, 0), (0, 1), (1, 1)])) * unit
    painted = seen(p.reshape(-1, 2)).reshape(-1, 5) >= FULL
    rim, full = painted.any(1) & ~painted.all(1), painted.all(1)
    p, out = p[:, 0], np.zeros_like(near)
    if rim.any() and full.any():
        weights, step = way.weights(p), np.asarray(over(p), dtype=float)
        hit = np.zeros(int(rim.sum()), bool)
        for m in poses:
            now = p + weights @ m
            _, k = cKDTree(now[full]).query(now[rim], k=16)
            k = np.minimum(k, int(full.sum()) - 1)
            far = np.linalg.norm(p[full][k] - p[rim][:, None], axis=2) > 2.5 * unit
            on = np.linalg.norm(now[full][k] - now[rim][:, None], axis=2) < 3 * unit
            hit |= (far & on & (step[full][k] < step[rim][:, None])).any(1)
        out[tuple(at[rim][hit].T[::-1])] = True
        from scipy import ndimage

        out = ndimage.binary_dilation(out, np.ones((3, 3), bool))
    return out


def _cut(places, triangles, seen, edge, corner, unit, level: float) -> tuple[np.ndarray, np.ndarray]:
    """The triangles with those in the squares `edge` cut in two along the painting's edge, where it shows by `level`: each side of one
    that the edge crosses has a corner there, for both triangles beside it."""
    painted = seen(places) >= level
    sides = np.unique(np.sort(triangles[:, [0, 1, 1, 2, 2, 0]].reshape(-1, 2).astype(int), axis=1), axis=0)
    sides = sides[painted[sides[:, 0]] != painted[sides[:, 1]]]
    inner = np.where(painted[sides[:, 0]], sides[:, 0], sides[:, 1])
    a, b = places[inner], places[sides.sum(1) - inner]
    for _ in range(10):
        m = (a + b) / 2
        on = (seen(m) >= level)[:, None]
        a, b = np.where(on, m, a), np.where(on, b, m)
    cell = np.clip(((a - corner) / unit).astype(int), 0, np.array(edge.shape)[::-1] - 1)
    here = edge[cell[:, 1], cell[:, 0]]
    sides, a = sides[here], a[here]
    new = {tuple(s): len(places) + i for i, s in enumerate(sides.tolist())}
    out = []
    for t in triangles.tolist():
        at = [new.get((min(p, q), max(p, q))) for p, q in zip(t, t[1:] + t[:1])]
        crossed = [i for i in range(3) if at[i] is not None]
        if len(crossed) == 2:  # the corner between the two, and the other two corners
            i = next(i for i in range(3) if at[i] is not None and at[i - 1] is not None)
            p, q, r = t[i], t[(i + 1) % 3], t[(i + 2) % 3]
            out += [(p, at[i], at[i - 1]), (at[i], q, r), (at[i], r, at[i - 1])]
        elif crossed:
            i, = crossed
            p, q, r = t[i], t[(i + 1) % 3], t[(i + 2) % 3]
            out += [(p, at[i], r), (at[i], q, r)]
        else:
            out.append(tuple(t))
    return np.concatenate([places, a]), np.array(out, dtype=np.uint32)
