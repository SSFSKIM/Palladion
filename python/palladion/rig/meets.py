"""Two views of a head that change places have each place of the one where the other has the same.

**Nobody says which places those are: they are found** (`Met`). Both drawings are turned to where they change places, laid over each other and moved,
in the large first and then finer, until what is alike lies on what is alike: an outline, a nose, an ear, a lock of hair, the shade of a cheek. The hair is
laid on the hair and the head on the head, for the one slides over the other as they turn. Where two drawings have little in common, each keeps its own
shape (`PULLS`).

**From there each place of the one drawing is a place of the other** (`Toward`), and near the change a view goes toward the one beside it: each of its
places to where that has its own, by half of the way when they change. So the two are one shape there, turned, nodded or tilted however they are, and what
hangs as late as it is, and all that is left to do is to go over from the paint of the one to that of the other (`turnaround.Head`)."""

from __future__ import annotations

from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .light import covered
from .parts import all_along
from .reads import now
from .sheet import _picture as picture_of

#: How many squares the two are laid over each other on along the longer side.
SQUARES = 128
#: From the coarsest picture of them to the finest: how many squares are one there, how often the two are moved, over how many of its squares they are looked at
#: together and how far a move is evened out, and how much the places count that are known: they say where to look, and what is painted has the last word.
STEPS = (8, 14, 2.0, 1.6, 1.0), (4, 10, 2.0, 1.4, 1.0), (2, 7, 2.0, 1.2, .5), (1, 4, 2.0, 1.2, .1)
#: By how much of itself a part of a drawing is pulled apart or pressed together at the most, half of the way to the other: where that has nothing like it, and
#: where the two are the same there; and how far apart two colours are that are not alike. A head may stop on the way, so where two drawings have little in
#: common each keeps its own shape.
PULLS, ALIKE = (.25, .6), .15
#: At how many places each way the way back from where a drawing lies is begun.
TRIED = 72
#: How many squares the way from a drawing to the other is told on: it is smooth.
TOLD = 48
#: How far a place that is known in both takes its surroundings along, as a share of the picture's side.
NEAR = .045
#: What counts in a picture: where something is, how light it is, and two differences of its colours.
COUNTS = np.array([1.0, 1.2, .6, 1.2])
#: How much of what lies behind a head may be seen past the other view, and how small it gets at the least so that no more is.
SHOWS, LEAST = .003, .4


class Smooth:
    """Numbers that change smoothly over the plane, told in squares of the side `cell` from `low` on, rows upward: rows x columns x how many."""

    def __init__(self, low: np.ndarray, cell: float, values: np.ndarray):
        from scipy import ndimage

        self.low, self.cell = np.asarray(low, float), float(cell)
        self._by = [ndimage.spline_filter(v, order=3, mode="nearest") for v in np.moveaxis(values, -1, 0)]

    def __call__(self, points) -> np.ndarray:
        from scipy import ndimage

        at = ((np.asarray(points, float).reshape(-1, 2) - self.low) / self.cell - .5).T[::-1]
        return np.stack([ndimage.map_coordinates(v, at, order=3, mode="nearest", prefilter=False) for v in self._by], 1)


class Lies(NamedTuple):
    """A drawing as it lies in the head at the turn where its view changes places with another: `way` bends it by `moved`, and `M`, `t` take it into the head."""

    way: object
    moved: np.ndarray
    M: np.ndarray
    t: np.ndarray

    def there(self, points) -> np.ndarray:
        return (points + self.way.weights(points) @ self.moved) @ self.M.T + self.t

    def back(self, places: np.ndarray, often: int = 7) -> tuple[np.ndarray, np.ndarray]:
        """The places of the drawing that lie there, or as near to there as any does, and how far they are off. A form that turns away presses what is near
        its edge nearly flat, so it is begun at the nearest of many places of the drawing, and no step is taken that leads farther off."""
        from scipy.spatial import cKDTree

        z = (places - self.t) @ np.linalg.inv(self.M).T
        low, high = z.min(0), z.max(0)
        size = float((high - low).max())
        many = np.stack(np.meshgrid(*(np.linspace(a - .2 * size, b + .2 * size, TRIED) for a, b in zip(low, high))), -1).reshape(-1, 2)
        p = many[cKDTree(many + self.way.weights(many) @ self.moved).query(z)[1]]
        off = z - p - self.way.weights(p) @ self.moved
        on, much = np.arange(len(p)), np.ones(len(p))  # what is not there yet, and how much of a step it takes
        for _ in range(often):
            j = np.eye(2) + self.way.slopes(p[on]) @ self.moved  # n x along x and along y x where that goes
            (a, b), (c, d) = (j[:, 0, 0], j[:, 0, 1]), (j[:, 1, 0], j[:, 1, 1])
            xx, xy, yy, (rx, ry) = a * a + b * b + 1e-3, a * c + b * d, c * c + d * d + 1e-3, off[on].T
            x, y = a * rx + b * ry, c * rx + d * ry
            step = np.stack([yy * x - xy * y, xx * y - xy * x], 1) / (xx * yy - xy * xy)[:, None] * much[on, None]
            step *= np.minimum(1, .1 * size / np.maximum(np.hypot(*step.T), 1e-12))[:, None]
            to = p[on] + step
            left = z[on] - to - self.way.weights(to) @ self.moved
            nearer = np.hypot(*left.T) < np.hypot(*off[on].T)
            p[on[nearer]], off[on[nearer]] = to[nearer], left[nearer]
            much[on] = np.where(nearer, 1, much[on] / 3)
            on = on[np.hypot(*off[on].T) > 1e-4 * size]
            if not len(on):
                break
        return p, off


class Toward:
    """The way of bending that takes a drawing to where the view beside it has the same places. `across`: how far each place is from the other's that is the
    same, after `A`, `b`; `other`: how that one bends, whose places `M`, `t` take to this one's; `rest`: what is left between the two where they change. Its
    values are how much of it there is, aside and up, and the other's own so much of them."""

    def __init__(self, across: Smooth, A: np.ndarray, b: np.ndarray, rest: Smooth, other, M: np.ndarray, t: np.ndarray, own: np.ndarray, others: np.ndarray):
        self.across, self.A, self.b, self.rest, self.other, self.M, self.t = across, A, b, rest, other, M, t
        self.off: Smooth | None = None  # how far each place is from any that the other drawing has there
        #: Where the two change places, half of the way: what is left of the drawing's own values, and these.
        self.halfway = own / 2, np.concatenate([np.eye(2) / 2, others @ M.T / 2])

    def __deepcopy__(self, memo) -> "Toward":
        return self  # it never changes

    def __len__(self) -> int:
        return 2 + len(self.other)

    def moves(self, much, values: Sequence[tuple]) -> list[tuple]:
        (a, b), (c, d) = self.M.tolist()
        return [(much, 0.0), (0.0, much), *((much * (a * x + b * y), much * (c * x + d * y)) for x, y in values)]

    def same(self, points) -> np.ndarray:
        """The places of the other drawing."""
        return points @ self.A.T + self.b + self.across(points)

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        q = self.same(p)
        return np.c_[q @ self.M.T + self.t + self.rest(p) - p, self.other.weights(q)]

    def slopes(self, points) -> np.ndarray:
        p, h = np.asarray(points, float).reshape(-1, 2), 1e-3 * self.across.cell
        return np.stack([(self.weights(p + e) - self.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], axis=1)


class Met(NamedTuple):
    """How far from one another two pictures have the same place, half of the way to each: at `v` before a place the one has what the other has at `v` past it.
    `same`: how alike the two are there, 0 to 1, laid on each other so."""

    v: Smooth
    same: Smooth

    def half(self, places: np.ndarray, way: int) -> np.ndarray:
        """The places between those of one picture, the first with `way` 1, and those of the other."""
        q = places
        for _ in range(6):
            q = places + way * self.v(q)
        return q


def met(first: Sequence, second: Sequence, marks: Sequence[tuple] = (), outline: bool = False) -> Met:
    """`first`, `second`: what each view shows, back to front, each a `Lies` and what is `Painted` there; `marks`: places of the one and of the other
    that are known to be the same; `outline`: only where something is counts."""
    from scipy import ndimage

    most = STEPS[0][0]
    low, cell, size = _squares(np.concatenate([lies.there(p.shape.points) for lies, p in (*first, *second)]))
    a, b = (_counts(_picture(them, low, cell, size))[:1 if outline else None] for them in (first, second))
    marks = [((np.add(p, q) / 2 - low) / cell - .5, np.subtract(q, p) / 2 / cell) for p, q in marks]
    v = np.zeros((2, size[1] // most, size[0] // most))
    y, x = np.mgrid[:size[1], :size[0]].astype(float)
    if marks:
        at, to = (np.array(m) for m in zip(*marks))
        about = lambda x, y: np.exp(-((x - at[:, 0]) ** 2 + (y - at[:, 1]) ** 2) / (2 * (SQUARES * NEAR) ** 2))  # noqa: E731
        pull = about(x[..., None], y[..., None])  # what lies near a mark goes with it
        shares = np.linalg.inv(about(at[:, :1], at[:, 1:]) + .03 * np.eye(len(at)))
    smooth = lambda c, s: ndimage.gaussian_filter(c, s, mode="nearest")  # noqa: E731
    for k, often, wide, even, sure in STEPS:
        fa, fb = _fewer(a, k), _fewer(b, k)
        shape = fa.shape[1:]
        if v.shape[1:] != shape:
            v = np.stack([ndimage.zoom(c, 2, order=1, grid_mode=True, mode="nearest") for c in v]) * 2
        g = np.mgrid[:shape[0], :shape[1]].astype(float)
        for _ in range(often):
            one, two = (np.stack([ndimage.map_coordinates(c, g + s * v, order=1, mode="nearest") for c in f]) for f, s in ((fa, -1), (fb, 1)))
            off, gy, gx = two - one, *np.gradient((one + two) / 2, axis=(1, 2))
            yy, xx, xy, ry, rx = (smooth((p * q).sum(0), wide) for p, q in ((gy, gy), (gx, gx), (gx, gy), (gy, off), (gx, off)))
            least = 2e-3 + .02 * (yy + xx)
            det = (yy + least) * (xx + least) - xy * xy
            step = np.stack([(xy * rx - (xx + least) * ry) / det / 2, (xy * ry - (yy + least) * rx) / det / 2])
            v = np.stack([smooth(c, even) for c in v + step * np.minimum(1, 1 / np.maximum(np.hypot(*step), 1e-9))])
            if marks:
                here = np.stack([ndimage.map_coordinates(c, ((at + .5) / k - .5).T[::-1], order=1, mode="nearest") for c in v[::-1]], 1)
                v = v + sure * np.moveaxis(pull[k // 2::k, k // 2::k] @ (shares @ (to / k - here)), -1, 0)[::-1]
    one, two = (np.stack([ndimage.map_coordinates(c, g + s * v, order=1, mode="nearest") for c in f]) for f, s in ((a, -1), (b, 1)))
    same = np.exp(-(ndimage.gaussian_filter(np.linalg.norm(one - two, axis=0), 3) / ALIKE) ** 2)
    v = _eased(v, PULLS[0] + same * (PULLS[1] - PULLS[0]))
    return Met(Smooth(low, cell, np.moveaxis(v[::-1], 0, -1) * cell), Smooth(low, cell, same[..., None]))


def _eased(v: np.ndarray, most: np.ndarray) -> np.ndarray:
    """The way to go with nothing pulled apart or pressed together by more than this `most`."""
    from scipy import ndimage

    for wide in (2, 2, 3, 3, 4, 4, 6, 6, 8, 8, 12, 12):
        (a, b), (c, d) = (np.gradient(u) for u in v)
        half, off = (a * a + b * b + c * c + d * d) / 2, a * d - b * c
        pulls = np.sqrt(half + np.sqrt(np.maximum(half * half - off * off, 0)))  # the most in any direction
        if (pulls < 1.05 * most).all():
            break
        much = ndimage.maximum_filter(np.clip(pulls / most - 1, 0, .5) * 2, 2 * wide + 1)
        much = ndimage.gaussian_filter(much, wide, mode="nearest")
        v = np.stack([u + much * (ndimage.gaussian_filter(u, wide, mode="nearest") - u) for u in v])
    return v


def toward(its: Lies, other: Lies, between: Met, way: int, about: np.ndarray, hides: Callable | None = None, takes: Callable | None = None,
           within: tuple[np.ndarray, float] | None = None) -> Toward:
    """How a drawing goes toward another, `way` 1 from the first of the two that were `met`; `about`: places all of it lies between. `hides`: takes places
    that are out of sight where the two change, an ear on the far side, to the edge they go behind; `takes`: how far besides places go there; `within`: about
    which place it is so much smaller then."""
    low, high = about.min(0), about.max(0)
    cell = max(float((high - low).max()), 1e-6) * 1.1 / TOLD
    size = np.maximum(np.ceil((high - low) * 1.1 / cell).astype(int), 4)
    low = (low + high) / 2 - size * cell / 2
    y, x = np.mgrid[:size[1], :size[0]] + .5
    p = np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2)
    at = its.there(p)
    on = between.half(at if hides is None else its.there(hides(p)), way)
    if takes is not None:
        on = on + takes(p)
    if within is not None:
        on = within[0] + within[1] * (on - within[0])
    to = 2 * on - at
    same, off = other.back(to)
    Mi = np.linalg.inv(its.M)
    M, t = Mi @ other.M, Mi @ (other.t - its.t)
    # Where they change places, the other's place is where that is to be, though the other turns away before it: what is left goes on top.
    on = np.linalg.lstsq(np.c_[p, np.ones(len(p))], same, rcond=None)[0]
    grid = lambda a: a.reshape(size[1], size[0], 2)  # noqa: E731
    from scipy import ndimage

    across = ndimage.gaussian_filter(grid(same - p @ on[:2] - on[2]), (1, 1, 0), mode="nearest")
    out = Toward(Smooth(low, cell, across), on[:2].T, on[2], Smooth(low, cell, grid(np.zeros_like(p))), other.way, M, t, its.moved, other.moved)
    q = out.same(p)
    left = (to - other.there(q)) @ Mi.T
    out.rest = Smooth(low, cell, ndimage.gaussian_filter(grid(left), (.7, .7, 0), mode="nearest"))
    out.off = Smooth(low, cell, np.linalg.norm(off, axis=1).reshape(size[1], size[0], 1))
    return out


def _squares(places: np.ndarray) -> tuple[np.ndarray, float, np.ndarray]:
    """The squares that these places lie on: from where on, how large each is, and how many aside and up."""
    low, high, most = places.min(0), places.max(0), STEPS[0][0]
    cell = max(float((high - low).max()), 1e-6) * 1.12 / SQUARES
    size = np.maximum(np.ceil((high - low) * 1.12 / cell / most).astype(int), 2) * most
    return (low + high) / 2 - size * cell / 2, cell, size


def out_of_sight(it: Sequence, between: Met, others: Sequence[tuple], way: int) -> tuple[np.ndarray, float]:
    """About which place, and how much smaller, what one view shows is all behind what the other shows, where the two change. `others`: drawings of that one that
    lie on this one's together, and how those have `met`."""
    from scipy import ndimage

    low, cell, size = _squares(np.concatenate([lies.there(p.shape.points) for them in (it, *(o for o, _ in others)) for lies, p in them]))
    places = lambda much: low + (np.argwhere(much > .5)[:, ::-1] + .5) * cell  # noqa: E731
    much, *hide = (_picture(them, low, cell, size)[..., 3] for them in (it, *(o for o, _ in others)))
    at, about = between.half(places(much), way), np.concatenate([its.half(places(h), -way) for h, (_, its) in zip(hide, others)]).mean(0)
    for small in np.arange(1, LEAST, -.04):
        to = about + small * (at - about)
        seen = np.ones(len(to), bool)
        for h, (_, its) in zip(hide, others):
            seen &= ndimage.map_coordinates(h, ((to + way * its.v(to) - low) / cell - .5).T[::-1], order=1) < .5
        if seen.mean() < SHOWS:
            break
    return about, float(small)


# -- what a view shows ------------------------------------------------------------------------------


class Painted:
    """A path of a view, a picture or a shape in its colour. `shape`: its outline in the view's own coordinates; `hides`: takes what of it is not to be seen elsewhere."""

    def __init__(self, h, shape):
        self.h, self.shape, self.use, self.hides = h, shape, picture_of(h), None
        self._few: dict = {}  # its pixels, fewer

    def but(self, hides: Callable[[np.ndarray], np.ndarray]) -> "Painted":
        out = object.__new__(Painted)
        out.__dict__.update(self.__dict__, hides=hides)
        return out

    def on(self, lies: Lies, places: Callable[[], tuple], low: np.ndarray, cell: float, size: np.ndarray) -> np.ndarray:
        """Its colour by how much is there, and how much, on `size` squares from `low` on, rows upward, where it `lies`. `places`: where on the drawing these
        squares are, and on which there is one."""
        if self.use is not None:
            (q, on), out = places(), np.zeros((size[0] * size[1], 4))
            a = self._at(q[on], cell / float(np.sqrt(abs(np.linalg.det(lies.M)))))
            if self.hides is not None:
                a *= np.clip(1 - np.linalg.norm(self.hides(q[on]) - q[on], axis=1) / cell, 0, 1)[:, None]
            out[on] = a
            return out.reshape(size[1], size[0], 4)
        points = self.shape.points + self.shape.weights @ lies.moved if self.hides is None else self.hides(self.shape.points)
        points, out = points @ lies.M.T + lies.t if self.hides is None else lies.there(points), np.zeros((size[1], size[0], 4))
        fill, line = _colour(self.h, "fill"), _colour(self.h, "stroke")
        if fill[3] > 0:
            out += covered([(self.shape.verbs, points)], (*low, *(low + size * cell)), (int(size[1]), int(size[0])))[::-1, :, None] * fill[3] * np.array([*fill[:3], 1.0])
        if line[3] > 0:
            much = _stroke(all_along(self.shape.verbs, points), line[4] * float(np.sqrt(abs(np.linalg.det(lies.M)))), low, cell, size)[..., None] * line[3]
            out = out * (1 - much) + much * np.array([*line[:3], 1.0])
        return out

    def row(self, start: np.ndarray, end: float, count: int = 61) -> np.ndarray:
        """How much is there of it as it was drawn, in as many places from one on a level line to the other at `end`."""
        x, wide = np.linspace(start[0], end, count), abs(end - start[0]) / count
        if self.use is not None:
            return self._at(np.c_[x, np.full(count, start[1])], wide)[:, 3]
        left, right = sorted((start[0], end))
        out = covered([(self.shape.verbs, self.shape.points)], (left, start[1] - wide, right, start[1] + wide), (1, count))[0] * (_colour(self.h, "fill")[3] > 0)
        return out if start[0] < end else out[::-1]

    def _at(self, points: np.ndarray, cell: float) -> np.ndarray:
        """A picture's colours at places of the drawing, evened out over squares of this side."""
        place, b, pixels = self.use.place, self.h._bent, self.use.node.pixels
        m, at = np.reshape(place[:4], (2, 2)) @ b.M.T, b.M @ place[4:] + b.t
        wide = cell * pixels.shape[1] / float(np.linalg.norm(m[0]))  # how many pixels a square has
        stride = max(1, int(wide / 3))
        block = max(1, round(wide / stride))
        if (stride, block) not in self._few:
            a = pixels[stride // 2::stride, stride // 2::stride]
            r, c = (-(-n // block) * block for n in a.shape[:2])
            whole = np.zeros((r, c, 4), np.float32)
            whole[:a.shape[0], :a.shape[1]] = a
            whole[..., :3] *= whole[..., 3:] / 255
            self._few[stride, block] = whole.reshape(r // block, block, c // block, block, 4).mean((1, 3)) / 255
        a, side = self._few[stride, block], stride * block
        (h, w), q = a.shape[:2], (points - at) @ np.linalg.inv(m)
        x, y = q[:, 0] * pixels.shape[1] / side - .5, (1 - q[:, 1]) * pixels.shape[0] / side - .5
        i, j = np.floor(y).astype(int), np.floor(x).astype(int)
        u, v, out = (x - j)[:, None], (y - i)[:, None], np.zeros((len(points), 4))
        for k, l, share in ((0, 0, (1 - u) * (1 - v)), (0, 1, u * (1 - v)), (1, 0, (1 - u) * v), (1, 1, u * v)):
            on = (i + k >= 0) & (i + k < h) & (j + l >= 0) & (j + l < w)
            out[on] += share[on] * a[i[on] + k, j[on] + l]
        return out


def _colour(h, part: str) -> tuple:
    """Red, green, blue, how much, and how wide, as it is at this line; what isn't known then is thought a middle grey."""
    from .lining import _colour as mean

    try:
        colour = now(mean(h, lambda n: n.base("fill_color")[:3]) if part == "fill" else h.node.base("stroke_color")[:3], "the colour of a head")
        much, wide = now([h.node.base(f"{part}_opacity"), h.node.base("stroke_width")], "how much of a head is seen")
    except (DiagnosticError, TypeError, ValueError):
        colour, much, wide = (.5, .5, .5), float(part == "fill"), 0.0
    return *colour, float(much) * (part == "fill" or wide > 0), float(wide)


def _stroke(line: np.ndarray, wide: float, low: np.ndarray, cell: float, size) -> np.ndarray:
    """How much of each square a line covers that goes along these places, rows upward."""
    from scipy import ndimage

    out = np.zeros((size[1], size[0]))
    step = np.linalg.norm(np.diff(line, axis=0, append=line[-1:]), axis=1)
    step[step > 20 * np.median(step) + cell] = 0  # from the end of a piece to where the next begins
    n = np.maximum(1, np.ceil(step / (.5 * cell)).astype(int))
    k = np.repeat(np.arange(len(line)), n)
    u = (np.arange(len(k)) - np.repeat(np.cumsum(n) - n, n)) / n[k]
    at = line[k] + u[:, None] * (np.roll(line, -1, axis=0)[k] - line[k]) * (step[k] > 0)[:, None]
    j, i = np.clip(((at - low) / cell).astype(int), 0, np.asarray(size) - 1).T
    np.add.at(out, (i, j), step[k] / n[k] * wide / cell ** 2)
    return np.clip(ndimage.gaussian_filter(out, max(.4, .3 * wide / cell)), 0, 1)


def _picture(them: Sequence, low: np.ndarray, cell: float, size: np.ndarray) -> np.ndarray:
    """A view's picture on squares: how much of red, green and blue, and how much is there, rows upward."""
    out, known = np.zeros((size[1], size[0], 4)), {}
    for lies, p in them:
        def places(lies=lies) -> tuple:
            if id(lies) not in known:
                known[id(lies)] = _places(lies, low, cell, size)
            return known[id(lies)]

        own = p.on(lies, places, low, cell, size)
        out = own + out * (1 - own[..., 3:])
    return out


def _places(lies: Lies, low: np.ndarray, cell: float, size: np.ndarray, few: int = 4) -> tuple[np.ndarray, np.ndarray]:
    """Where on a drawing the squares are, and on which there is a place of it. The way back is smooth, so it is found for one square in `few` each way."""
    from scipy import ndimage

    y, x = np.mgrid[:size[1], :size[0]] + .5
    s = np.ceil(size / few).astype(int) + 2
    v, u = np.mgrid[:s[1], :s[0]] - .5
    coarse = np.stack([low[0] + u * few * cell, low[1] + v * few * cell], -1).reshape(-1, 2)
    back, off = lies.back(coarse)
    told, at = np.c_[back - coarse, off].reshape(s[1], s[0], 4), np.stack([(y / few + .5).ravel(), (x / few + .5).ravel()])
    told = np.stack([ndimage.map_coordinates(c, at, order=1, mode="nearest") for c in np.moveaxis(told, -1, 0)], 1)
    return np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2) + told[:, :2], np.linalg.norm(told[:, 2:] @ lies.M.T, axis=1) < .35 * cell


def _counts(picture: np.ndarray) -> np.ndarray:
    r, g, b, a = np.moveaxis(picture, -1, 0)
    return np.stack([a, .3 * r + .6 * g + .1 * b, r - b, g - b]) * COUNTS[:, None, None]


def rows(verbs, points: np.ndarray, way) -> np.ndarray:
    """The weights of an outline's points by a way of bending: an end's own, a handle's by the slope at the end that it stands on."""
    V = fb.PathVerb
    on, at = np.arange(len(points)), 0
    for v in verbs:
        if v == V.MoveTo:
            at += 1
        elif v == V.CubicTo:
            on[at], on[at + 1] = at - 1, at + 2
            at += 3
    ends, of = np.unique(on, return_inverse=True)
    w, s = way.weights(points[ends]), way.slopes(points[ends])
    return w[of] + np.einsum("nd,ndk->nk", points - points[on], s[of])


def in_order(verbs, points: np.ndarray, others: np.ndarray) -> np.ndarray:
    """Which of the points of an outline with the same curves goes with each of these. In a mirror picture an outline goes round the other way, and begins
    elsewhere on it."""
    V, n = fb.PathVerb, len(points) - 1
    out = [np.arange(n + 1)]
    if [*verbs[:1], *verbs[-1:]] == [V.MoveTo, V.Close] and all(v == V.CubicTo for v in verbs[1:-1]) and np.allclose(points[0], points[-1]):
        out += [(at - np.arange(n + 1)) % n for at in range(0, n, 3)]
    p, q = points - points.mean(0), others - others.mean(0)
    return min(out, key=lambda to: np.linalg.norm(p - q[to]))


def _fewer(a: np.ndarray, k: int) -> np.ndarray:
    n, h, w = a.shape
    return a.reshape(n, h // k, k, w // k, k).mean((2, 4))
