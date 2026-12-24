"""What light on a drawing is worked out from when an author says no more than where the lamp is (C2,
docs/doperpowers/specs/2026-12-24-c2-light-authoring.md): the form an outline is swelled to, brush marks that run round that
form, and the colours a lamp makes of a colour. Arrays have their first row at the top."""

from __future__ import annotations

import math
from typing import Sequence

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.ir.schema_fb import PathVerb

#: A form is this deep where its outline's swell is 1.
DEPTH = .8
#: Outside of its outline a form goes on falling by this for every unit.
FALL = 2.2
#: How much a part's own swell adds to the whole's: for one at least .3 as high, none under .06.
OWN, FULL, NONE = .45, .30, .06


# -- outlines ----------------------------------------------------------------------------------------------------------
def flattened(verbs, points) -> list[np.ndarray]:
    """The closed lines of a path, its curves in short straight pieces."""
    p, out, line, k = np.asarray(points, float).reshape(-1, 2), [], [], 0
    for v in verbs:
        n = {PathVerb.QuadTo: 2, PathVerb.CubicTo: 3, PathVerb.Close: 0}.get(int(v), 1)
        q, k = p[k:k + n], k + n
        if v == PathVerb.MoveTo:
            if len(line) > 1:
                out.append(np.vstack(line))
            line = [q]
        elif n == 1:
            line.append(q)
        elif n:
            t = np.linspace(0, 1, 13)[1:, None]
            c = np.vstack([line[-1][-1:], q])
            if n == 2:
                line.append((1 - t) ** 2 * c[0] + 2 * t * (1 - t) * c[1] + t * t * c[2])
            else:
                line.append((1 - t) ** 3 * c[0] + 3 * t * (1 - t) ** 2 * c[1] + 3 * t * t * (1 - t) * c[2] + t ** 3 * c[3])
    return [*out, np.vstack(line)] if len(line) > 1 else out


def corners(verbs, points: np.ndarray) -> np.ndarray:
    """Where the pieces of a path meet, a line's end on its own start left out: the same however its curves are said."""
    out, line, k = [], [], 0
    for v in [*map(int, verbs), PathVerb.MoveTo]:
        if v == PathVerb.MoveTo:
            while len(line) > 1 and np.allclose(line[0], line[-1], atol=1e-9):
                line.pop()
            out, line = out + line, []
        n = {PathVerb.QuadTo: 2, PathVerb.CubicTo: 3, PathVerb.Close: 0}.get(v, 1)
        k += n
        if n and k <= len(points) and not (line and np.allclose(line[-1], points[k - 1], atol=1e-9)):
            line.append(points[k - 1])
    return np.reshape(out, (-1, 2))


def resized(old: list, new: list) -> tuple | None:
    """How the lines `old` were moved and scaled to be `new`, as a paint's place has it, whatever points either has; None if they
    weren't."""
    p, q = np.vstack(old), np.vstack(new)
    low, to, size, wide = p.min(0), q.min(0), np.ptp(p, 0), np.ptp(q, 0)
    k = wide / size
    a, b = ((v - low) * k + to for v in (p, np.vstack([np.roll(line, -1, 0) for line in old])))
    way = b - a
    for one in np.array_split(q, len(q) // 512 + 1):
        t = np.clip(((one[:, None] - a) * way).sum(-1) / np.maximum((way ** 2).sum(-1), 1e-300), 0, 1)
        if np.linalg.norm(one[:, None] - a - t[..., None] * way, axis=-1).min(1).max() > 5e-3 * wide.max():
            return None
    return (float(k[0]), 0.0, 0.0, float(k[1]), *map(float, to - low * k))


class Grid:
    """Square cells over a box, `cells` along its longer side and `margin` more all round."""

    def __init__(self, box: Sequence[float], cells: int, margin: int):
        x0, y0, x1, y1 = box
        self.cell = max(x1 - x0, y1 - y0) / cells
        self.cols, self.rows = (max(int(math.ceil((b - a) / self.cell)), 1) + 2 * margin for a, b in ((x0, x1), (y0, y1)))
        self.x0, self.y0 = (x0 + x1 - self.cols * self.cell) / 2, (y0 + y1 - self.rows * self.cell) / 2
        self.size = self.cols * self.cell, self.rows * self.cell

    def middles(self) -> tuple[np.ndarray, np.ndarray]:
        return self.x0 + (np.arange(self.cols) + .5) * self.cell, self.y0 + self.size[1] - (np.arange(self.rows) + .5) * self.cell

    def inside(self, lines: list, evenodd: bool) -> np.ndarray:
        """Which cells' middles the lines hold."""
        x, y = self.middles()
        turns = np.zeros((self.rows, self.cols + 1), int)
        for line in lines:
            a, b = line, np.roll(line, -1, 0)
            row, i = np.nonzero((y[:, None] >= np.minimum(a[:, 1], b[:, 1])) & (y[:, None] < np.maximum(a[:, 1], b[:, 1])))
            at = a[i, 0] + (y[row] - a[i, 1]) * (b[i, 0] - a[i, 0]) / (b[i, 1] - a[i, 1])
            np.add.at(turns, (row, np.searchsorted(x, at)), np.where(b[i, 1] > a[i, 1], 1, -1))
        turns = np.cumsum(turns, 1)[:, :-1]
        return turns % 2 != 0 if evenodd else turns != 0

    def seen(self, f: np.ndarray, x: np.ndarray, y: np.ndarray) -> np.ndarray:
        """What numbers in these cells are at other places, straight between the cells' middles."""
        u = np.clip((x - self.x0) / self.cell - .5, 0, self.cols - 1)
        v = np.clip((self.y0 + self.size[1] - y) / self.cell - .5, 0, self.rows - 1)
        i, j = np.minimum(u.astype(int), self.cols - 2), np.minimum(v.astype(int), self.rows - 2)
        u, v = u - i, v - j
        return (f[j, i] * (1 - u) + f[j, i + 1] * u) * (1 - v) + (f[j + 1, i] * (1 - u) + f[j + 1, i + 1] * u) * v


def swelled(grid: Grid, inside: np.ndarray) -> np.ndarray:
    """The height of each cell: the root of the solution of `lap u = -4` with 0 on the outline, a ball for a disc; outside it
    falls with the distance."""
    from scipy import ndimage, sparse
    from scipy.sparse.linalg import spsolve

    row, col = np.nonzero(inside)
    if not len(row):
        return -FALL * grid.cell * np.ones(inside.shape)
    of = np.full(np.add(inside.shape, 2), -1)
    of[row + 1, col + 1] = np.arange(len(row))
    i, j = [], []
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        by = of[row + 1 + dy, col + 1 + dx]
        i.append(np.nonzero(by >= 0)[0])
        j.append(by[by >= 0])
    i, j = np.concatenate(i), np.concatenate(j)
    lap = sparse.coo_matrix((np.full(len(i), -1.0), (i, j)), (len(row),) * 2).tocsc() + 4 * sparse.eye(len(row), format="csc")
    out = -FALL * grid.cell * ndimage.distance_transform_edt(~inside)
    out[row, col] = np.sqrt(np.maximum(spsolve(lap, np.full(len(row), 4 * grid.cell ** 2)), 0))
    return ndimage.gaussian_filter(out, .8, mode="nearest")


def share(own: float, whole: float) -> float:
    """How much of its own swell a part adds to the whole's, from how high the two are."""
    t = min(max((own / whole - NONE) / (FULL - NONE), 0), 1) if whole > 0 else 1.0
    return OWN * t * t * (3 - 2 * t)


# -- brush marks --------------------------------------------------------------------------------------------------------
#: How long and how wide the marks of a brush are, from the first laid to the last, of the size it was chosen for, and how often
#: they cover the drawing: large ones, and smaller ones here and there over them.
MARKS = (.085, .026, 2.2), (.060, .018, 1.3), (.039, .013, .6)
#: Where nothing drawn says how marks run, a hand draws them so.
HAND = math.radians(62)


def way(grid: Grid, outlines: Sequence[list]) -> tuple[np.ndarray, np.ndarray]:
    """Which way brush marks run in each cell: along the outlines near by, and where these say little, as most of them do."""
    from scipy import ndimage

    sums = np.zeros((3, grid.rows, grid.cols))
    for lines in outlines:
        for line in lines:
            step = np.roll(line, -1, 0) - line
            long = np.hypot(*step.T)
            n = np.maximum(np.ceil(long / grid.cell), 1).astype(int)  # in pieces no longer than a cell
            k = np.repeat(np.arange(len(line)), n)
            at = line[k] + step[k] * ((np.arange(n.sum()) - np.repeat(np.cumsum(n) - n, n) + .5) / n[k])[:, None]
            i = np.clip(((at[:, 0] - grid.x0) / grid.cell).astype(int), 0, grid.cols - 1)
            j = np.clip(((grid.y0 + grid.size[1] - at[:, 1]) / grid.cell).astype(int), 0, grid.rows - 1)
            u, v = step[k].T
            for one, q in zip(sums, (u * u, v * v, u * v)):
                np.add.at(one, (j, i), q / np.maximum(long[k] * n[k], 1e-300))
    whole = sums.sum((1, 2)) / sums[0].size
    far = max(grid.rows, grid.cols)
    a, b, c = (sum(w * ndimage.gaussian_filter(q, s * far, mode="constant") for w, s in ((1, .018), (.25, .072), (.1, .2)))
               + .25 * (m + .3 * (whole[0] + whole[1]) * h)
               for q, m, h in zip(sums, whole, (math.cos(HAND) ** 2, math.sin(HAND) ** 2, math.cos(HAND) * math.sin(HAND))))
    turn = .5 * np.arctan2(2 * c, a - b)
    return np.cos(turn), np.sin(turn)


def _hairs(cx: np.ndarray, cy: np.ndarray, rng, fine: float, doublings: int) -> np.ndarray:
    """Noise drawn out along the way (cx, cy): each step takes the mean of two places twice as far apart."""
    from scipy import ndimage

    h, w = cx.shape
    f = ndimage.gaussian_filter(rng.standard_normal((h, w)), fine)
    y, x = np.mgrid[0:h, 0:w]
    ends = []
    for sign in (1, -1):  # how far a walk of one, two, four ... places leads
        ends.append((sign * cx, sign * cy))
    look = lambda a, dx, dy: a[np.clip(np.rint(y + dy).astype(int), 0, h - 1), np.clip(np.rint(x + dx).astype(int), 0, w - 1)]  # noqa: E731
    for k in range(doublings):
        f = (f + .5 * (look(f, *ends[0]) + look(f, *ends[1]))) / 2
        step = []
        for dx, dy in ends:
            ex, ey = look(dx, dx, dy), look(dy, dx, dy)
            sign = np.where(ex * dx + ey * dy < 0, -1, 1)  # a way has no front: it goes on, and doesn't turn back
            step.append((dx + sign * ex, dy + sign * ey))
        ends = step
    return np.clip(f / max(f.std(), 1e-9) / 2.2, -1, 1)


def _bristles(rng, h: int = 64, w: int = 256) -> np.ndarray:
    """What the hairs of a brush leave: noise from -1 to 1 drawn out along rows, there again past its edges."""
    from scipy import ndimage

    f = ndimage.gaussian_filter(rng.standard_normal((h, w)), (.7, 14), mode="wrap")
    return np.clip(f / f.std() / 2, -1, 1).astype(np.float32)


def strokes(grid: Grid, outlines: Sequence[list], inside: np.ndarray, brush: float, pixels: float, *, hairs: bool = False, seed: int = 1) -> tuple[np.ndarray, float]:
    """An image of brush marks (package.fbs FormPaint.strokes) over all of `grid`, and how far its numbers lead: red and green are
    the way from a place to the middle of its mark, blue is what a mark's border is broken up by. The marks run along the
    `outlines`, and lie where cells are `inside`; `brush` is what they are sized by (`MARKS`), of which `pixels` pixels of the image
    are as long. Each mark is of one blue, but for a little that its bristles leave; or the blue is `hairs`, fine ones, as a fur
    has."""
    from scipy import ndimage

    h, w = (max(round(n * grid.cell / brush * pixels), 2) for n in (grid.rows, grid.cols))
    fine = Grid.__new__(Grid)
    fine.cell, fine.cols, fine.rows, fine.x0, fine.y0, fine.size = grid.size[0] / w, w, h, grid.x0, grid.y0, grid.size
    x, y = fine.middles()[0], grid.y0 + grid.size[1] - (np.arange(h) + .5) * grid.size[1] / h
    cx, cy = (grid.seen(q, x[None, :], y[:, None]) for q in _doubled(way(grid, outlines)))
    turn = .5 * np.arctan2(cy, cx)
    rng = np.random.default_rng(seed)
    dx, dy, blue = np.zeros((h, w), np.float32), np.zeros((h, w), np.float32), np.full((h, w), .5, np.float32)
    fur = None
    if hairs:
        c, s = np.cos(turn), np.sin(turn)
        blue = .5 + .5 * (.6 * _hairs(c, -s, rng, 1.3, 5) + .4 * _hairs(c, -s, rng, .8, 4))
        fur = blue - .5
    tuft = _bristles(rng)
    out = ndimage.distance_transform_edt(~inside) * grid.cell / fine.cell  # how far from it each cell lies, in pixels
    of = (np.minimum(np.arange(n) * m // n, m - 1) for n, m in ((h, grid.rows), (w, grid.cols)))
    out = out[np.ix_(*of)]
    for long, wide, often in MARKS:
        long, wide = long * pixels, wide * pixels
        n = int(often * h * w / (long * wide))
        px, py = rng.random(n) * w, rng.random(n) * h
        i, j = px.astype(int), py.astype(int)
        on = out[j, i] < long
        px, py, i, j, n = px[on], py[on], i[on], j[on], int(on.sum())
        lean = turn[j, i] + rng.normal(size=n) * .13
        halves = long / 2 * (.7 + .6 * rng.random(n)), wide / 2 * (.7 + .6 * rng.random(n))
        tone, off = np.clip(rng.normal(size=n) / 2.2, -1, 1), rng.integers(0, 1 << 16, (2, n))
        for q in range(n):
            c, s, a, b = math.cos(lean[q]), math.sin(lean[q]), halves[0][q], halves[1][q]
            rx, ry = abs(c) * a + abs(s) * b, abs(s) * a + abs(c) * b
            x0, x1, y0, y1 = max(int(px[q] - rx), 0), min(int(px[q] + rx) + 2, w), max(int(py[q] - ry), 0), min(int(py[q] + ry) + 2, h)
            u, v = np.arange(x0, x1, dtype=np.float32)[None, :] - px[q], np.arange(y0, y1, dtype=np.float32)[:, None] - py[q]
            # The picture's y runs down: along the mark is (c, -s) there.
            along, over = (c * u - s * v) / a, (s * u + c * v) / b
            g = tuft[(over * 5 + off[0][q]).astype(int) % tuft.shape[0], (along * 12 + off[1][q]).astype(int) % tuft.shape[1]] if fur is None \
                else fur[y0:y1, x0:x1]
            on = (np.abs(over) + (.16 if fur is None else .7) * g < .92) & (np.abs(along) + (.10 if fur is None else 1.3) * g < .95)
            np.copyto(dx[y0:y1, x0:x1], -u, where=on)
            np.copyto(dy[y0:y1, x0:x1], v, where=on)  # upwards
            if fur is None:
                np.copyto(blue[y0:y1, x0:x1], .5 + .3 * tone[q] + .12 * g, where=on)
    reach = float(max(np.abs(dx).max(), np.abs(dy).max(), 1))
    number = lambda a: np.clip(np.rint(128 + 127 * a / reach), 0, 255).astype(np.uint8)  # noqa: E731
    out = np.dstack([number(dx), number(dy), np.clip(np.rint(255 * blue), 0, 255).astype(np.uint8), np.full((h, w), 255, np.uint8)])
    out.setflags(write=False)  # shared by what is painted with it
    return out, reach * fine.cell


def _doubled(way: tuple) -> tuple:
    """A way at twice its angle, as which one and its opposite are the same, and which can be mixed."""
    c, s = way
    return c * c - s * s, 2 * c * s


# -- colours -----------------------------------------------------------------------------------------------------------
#: What a lamp's colour and the colour of the shade are unless said. The painter's own palettes give this shade, and a lamp a
#: little redder, "#ffcebe".
LAMP, SHADE = "#ffd0a0", "#463e73"


def _linear(c):
    if isinstance(c, Expr):
        return X.where(c <= .04045, c / 12.92, ((X.maximum(c, 0.0) + .055) / 1.055) ** 2.4)
    return c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4


def _encoded(v):
    if isinstance(v, Expr):
        v = X.minimum(X.maximum(v, 0.0), 1.0)
        return X.where(v <= .0031308, 12.92 * v, 1.055 * X.maximum(v, 1e-9) ** (1 / 2.4) - .055)
    v = min(max(v, 0.0), 1.0)
    return 12.92 * v if v <= .0031308 else 1.055 * v ** (1 / 2.4) - .055


def colours(base, lamp, shade) -> dict:
    """What a lamp makes of a colour: its shade, the seam where light turns, light, hot light, and the light of a second lamp of
    that colour. All are encoded sRGB, numbers or expressions."""
    b, e, a = ([_linear(c) for c in tuple(v)[:3]] for v in (base, lamp, shade))
    # A lamp on a colour with a little sheen, of which what is nearly black has none: an eye stays the darkest thing there is.
    s = X.minimum((.2126 * b[0] + .7152 * b[1] + .0722 * b[2]) / .05, 1.0) if any(isinstance(v, Expr) for v in b) else \
        min((.2126 * b[0] + .7152 * b[1] + .0722 * b[2]) / .05, 1.0)
    s = s ** 1.8
    out = {"shade": [q * (c + .16 * s) for q, c in zip(a, b)],
           "seam": [.42 * q ** 2.06 * (c + .08 * s) for q, c in zip(e, b)],
           "light": [.9 * q * (c + .08 * s) for q, c in zip(e, b)],
           "hot": [2.4 * q ** 1.7 * (.88 * c + .12 * s) for q, c in zip(e, b)],
           "other": [.7 * q * (c + .5 * s) for q, c in zip(e, b)]}
    return {k: tuple(map(_encoded, v)) for k, v in out.items()}
