"""Light drawn on a part for several places of a lamp, made into numbers that can be mixed for a place between them.

Two drawings of light share no curves, and a cross-fade between them shows both at once. How far each place lies from the
light's border can be mixed: where the mix is below 0 is the light between them, with one border that travels
(`docs/doperpowers/ledgers/2026-12-24-c2-light-between.md`). The paint that shows it takes at every pixel, over the lamp's
places k with their weights w_k,

    d = sum of w_k d_k + offset,   s = sum of |w_k| s_k + softness,   t = d / (s r)

and colours by t: -1/2 where the softness begins on the lit side, 0 on the border, 1/2 where it ends. r is how much of its
parts' slopes the mix keeps, so that a border stays as wide as it was drawn while it travels. `Lights.depth` is that sum in
Python.

A distance alone doesn't do. Its creases halfway between two borders show as corners and hairs in a mix, and a light
narrower than its softness gets a bright ridge. So the numbers here are the light's blur read back as a distance, in a
window that is as wide as the softness near the border and grows with the distance from it. One place alone then shows
exactly the light as drawn, blurred by its softness; a border's distance is right near it, and far off the numbers are smooth."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Mapping, Sequence

import numpy as np

from palladion.ir import schema_fb as fb

_V = fb.PathVerb
#: A border of width 1 is a hard edge blurred by a Gaussian of this deviation, as steep in its middle as a smooth step of
#: width 1. The edge paint has the same.
SPREAD = .27
#: No window is narrower than this many pixels: it takes the stairs out of a border.
LEAST = 4.0
#: The window's growth with the distance, from `REACH` softnesses on: below it a border shows all of its blur.
GROWTH, REACH = 2.0, .8
#: What a pixel that isn't the part's own counts for beside one that is.
OTHERS = 1e-3
#: The least a mix keeps of its parts' slopes for the border's width: an edge that comes to rest between two lights.
KEPT = 1 / 8


def step(t):
    """How much light there is at t: a hard edge blurred by a Gaussian. 97 in 100 at t = -1/2, half at 0, 3 in 100 at 1/2."""
    from scipy.special import ndtr

    return ndtr(-np.asarray(t, float) / SPREAD)


def lit(picture, light, shade, *, loose: float = .15):
    """Of a painting in two tones: how much of each pixel is in the light, and where the painting shows these two tones at
    all (and not a line, or another part). `light` and `shade` are the tones, three numbers 0 to 1; `loose` is how far off
    a pixel may be from the straight way between them, as a share of that way."""
    p = np.asarray(picture)
    p = p[..., :3] / 255 if p.dtype == np.uint8 else p[..., :3].astype(float)
    a, b = np.asarray(shade, float)[:3], np.asarray(light, float)[:3]
    along = float((b - a) @ (b - a))
    if along == 0:
        raise ValueError("lit: the light's tone and the shade's are the same")
    u = (p - a) @ (b - a) / along
    off = np.linalg.norm(p - a - np.clip(u, 0, 1)[..., None] * (b - a), axis=-1)
    return np.clip(u, 0, 1), off <= loose * along ** .5


def covered(outlines: Sequence[tuple], box: Sequence[float], size: tuple[int, int], *, evenodd: bool = False) -> np.ndarray:
    """How much of each pixel the outlines cover, 0 to 1: `size` (rows, columns) of them over `box` (left, bottom, right,
    top), rows from the top. An outline is its (verbs, points), as `bendable` takes it; together they are one fill."""
    (h, w), (x0, y0, x1, y1), rows = size, box, 8
    segments = []
    for verbs, points in outlines:
        p, k, start, at = np.asarray(points, float).reshape(-1, 2), 0, None, None
        for v in verbs:
            n = {_V.MoveTo: 1, _V.LineTo: 1, _V.QuadTo: 2, _V.CubicTo: 3, _V.Close: 0}[v]
            q, k = p[k:k + n], k + n
            if v == _V.MoveTo or v == _V.Close:
                if start is not None and at is not start:
                    segments.append(np.array([at, start]))
                start = at = q[0] if n else start
                continue
            c = np.vstack([at[None], q])
            u = np.linspace(0, 1, 2 if n == 1 else 25)[:, None]
            while len(c) > 1:  # de Casteljau
                c = c[:-1, None] * (1 - u) + c[1:, None] * u if c.ndim == 2 else c[:-1] * (1 - u) + c[1:] * u
            segments.append(c[0])
            at = q[-1]
        if start is not None and at is not start:
            segments.append(np.array([at, start]))
    out = np.zeros((h * rows, w + 2))
    if segments:
        a, b = np.vstack([s[:-1] for s in segments]), np.vstack([s[1:] for s in segments])
        scale = np.array([w / (x1 - x0), -h * rows / (y1 - y0)])
        a, b = (a - (x0, y1)) * scale - (0, .5), (b - (x0, y1)) * scale - (0, .5)
        low, high = np.minimum(a[:, 1], b[:, 1]), np.maximum(a[:, 1], b[:, 1])
        first, last = np.clip(np.ceil(low), 0, h * rows).astype(int), np.clip(np.ceil(high), 0, h * rows).astype(int)
        n = last - first
        i = np.repeat(np.arange(len(a)), n)
        row = np.arange(n.sum()) - np.repeat(np.cumsum(n) - n, n) + np.repeat(first, n)
        x = np.clip(a[i, 0] + (row - a[i, 1]) * (b[i, 0] - a[i, 0]) / (b[i, 1] - a[i, 1]), 0, w)
        turn = np.where(b[i, 1] > a[i, 1], 1, -1)
        o = np.lexsort((x, row))
        row, x, turn = row[o], x[o], np.cumsum(turn[o])
        full = turn % 2 != 0 if evenodd else turn != 0
        for x, sign in ((x[:-1][full[:-1]], 1), (x[1:][full[:-1]], -1)):
            r, c = row[:-1][full[:-1]], np.floor(x).astype(int)
            np.add.at(out, (r, c), sign * (1 - (x - c)))
            np.add.at(out, (r, c + 1), sign * (x - c))
    return np.clip(np.cumsum(out, axis=1)[:, :w].reshape(h, rows, w).mean(1), 0, 1)


def widths(places: Mapping[tuple[float, float], float], box: Sequence[float], size: tuple[int, int]) -> np.ndarray:
    """How soft a border is, pixel by pixel, from its width at a few named places: sharp at the nose, soft on the cheek."""
    (h, w), (x0, y0, x1, y1) = size, box
    if not places or min(places.values()) < 0:
        raise ValueError("widths: give the border's width, 0 or more, at one place at least")
    x, y = x0 + (np.arange(w) + .5) / w * (x1 - x0), y1 - (np.arange(h) + .5) / h * (y1 - y0)
    pixel = (x1 - x0) / w
    near = np.array([1 / ((x[None] - a) ** 2 + (y[:, None] - b) ** 2 + pixel ** 2) for a, b in places])
    logs = np.log(np.maximum(np.array(list(places.values()), float), pixel))
    return np.exp(np.tensordot(logs, near, 1) / near.sum(0))


def _blur(f: np.ndarray, sigma: float) -> np.ndarray:
    from scipy import ndimage

    q = max(1, int(sigma / 5))  # a wide blur is the same on fewer pixels
    if q == 1:
        return ndimage.gaussian_filter(f, sigma, mode="nearest", truncate=4) if sigma else f
    h, w = f.shape
    few = np.pad(f, ((0, -h % q), (0, -w % q)), mode="edge").reshape(-(-h // q), q, -(-w // q), q).mean((1, 3))
    few = ndimage.gaussian_filter(few, (sigma ** 2 / q ** 2 - 1 / 12) ** .5, mode="nearest", truncate=4)
    return ndimage.zoom(few, q, order=3, mode="nearest", grid_mode=True)[:h, :w]


def _by_window(sigma: np.ndarray, seen) -> np.ndarray:
    """At every pixel what `seen` gives for a window of its own deviation: between a few windows, by the deviation's square."""
    low, top = float(sigma.min()), float(sigma.max())
    marks = [low]
    while marks[-1] < top:
        marks.append(min(max(marks[-1] * 1.35, .5), top) if marks[-1] * 1.35 ** 1.5 < top else top)
    out = under = seen(marks[0])
    if len(marks) > 1:
        out = out.copy()
        where = np.clip(np.searchsorted(marks, sigma, side="left") - 1, 0, len(marks) - 2)
        for i, (a, b) in enumerate(zip(marks, marks[1:])):
            over, m = seen(b), where == i
            u = (sigma[m] ** 2 - a * a) / (b * b - a * a)
            out[m] = (1 - u) * under[m] + u * over[m]
            under = over
    return out


def painted(share: np.ndarray, own: np.ndarray, across: float = 24.0) -> np.ndarray:
    """How wide a painting's own borders are, in pixels: near each place the mean over the borders there."""
    from scipy import ndimage

    soft = ndimage.gaussian_filter(share, .5)
    gy, gx = np.gradient(soft)
    inner = ndimage.binary_erosion(own, iterations=2)
    over, along = np.where(inner, soft * (1 - soft), 0), np.where(inner, np.hypot(gx, gy), 0)
    wide = [ndimage.gaussian_filter(v, across, mode="constant") for v in (over, along)]
    least = 1e-3 * float(wide[1].max())
    # Across a border blurred by a Gaussian of deviation g, v (1 - v) adds up to g / sqrt(pi), and its slope to 1.
    return np.maximum((wide[0] + least * .2) / (wide[1] + least) * np.pi ** .5 / SPREAD, 1.0)


def distances(share: np.ndarray, own: np.ndarray | None = None, softness=1.0, blurred_by=1.0) -> np.ndarray:
    """In pixels: how far from the light's border each pixel lies, below 0 in the light. `share` is how much of a pixel is
    lit, `own` where that is known, `softness` how wide the border is to be and `blurred_by` how wide it already is."""
    from scipy import ndimage
    from scipy.special import ndtri

    c = np.asarray(share, float)
    own = np.ones(c.shape, bool) if own is None else np.asarray(own, bool)
    if not own.any():
        raise ValueError("a light's own pixels: there is none")
    if not own.all():  # under a line and past the part's edge the light goes on as at the nearest pixel that shows it
        c = c[tuple(ndimage.distance_transform_edt(~own, return_distances=False, return_indices=True))]
    s, drawn = (np.broadcast_to(np.asarray(v, float), c.shape) for v in (softness, blurred_by))
    s = np.maximum(s, np.maximum(LEAST, drawn))
    inside = c > .5
    far = np.hypot(*c.shape)
    if inside.all() or not inside.any():
        return np.full(c.shape, -far if inside.all() else far)
    d = np.where(inside, ndimage.distance_transform_edt(inside), ndimage.distance_transform_edt(~inside)) - .5
    for _ in range(2):
        d = _by_window(np.maximum(d, 3) / 3, lambda g, d=d: _blur(d, g))
    window, already = SPREAD * (s + GROWTH * np.maximum(d - REACH * s, 0)), SPREAD * drawn
    w = np.where(own, 1.0, OTHERS)

    def seen(g):
        """How far a straight border would lie from each pixel for as much light as a window of this deviation shows."""
        light = _blur(c * w, g) / _blur(w, g) if not own.all() else _blur(c, g)
        return -np.hypot(g, already) * ndtri(np.clip(light, 1e-6, 1 - 1e-6))

    return _by_window(np.sqrt(np.maximum(window ** 2 - already ** 2, 0)), seen)


def _nine(n: int, x: np.ndarray):
    """The three cells of n around each place x (in cells, 0 to n), what each counts for, and how that changes along x; past
    an end the last cell goes on."""
    x = np.clip(x, 0, n)
    i = np.minimum(np.floor(x), n - 1)
    u = x - i
    cells = np.clip(i[:, None].astype(int) + (-1, 0, 1), 0, n - 1)
    return cells, np.stack([(1 - u) ** 2 / 2, .75 - (u - .5) ** 2, u * u / 2], 1), np.stack([u - 1, 1 - 2 * u, u], 1)


def _fit(n: int, cells: int) -> np.ndarray:
    """What takes n pixels' values to the coefficients of the quadratic B-spline nearest them, one a cell."""
    at, share, _ = _nine(cells, (np.arange(n) + .5) * cells / n)
    b = np.zeros((n, cells))
    np.add.at(b, (np.arange(n)[:, None], at), share)
    return np.linalg.pinv(b)


@dataclass(frozen=True)
class Lights:
    """The light on one part for every place of the lamp. `distance` and `softness` are (places, rows, columns), rows from
    the top, over `box` (left, bottom, right, top); both in the drawing's lengths. They are coefficients: a value between
    is read by the quadratic B-spline over the 3 x 3 cells around it."""

    box: tuple[float, float, float, float]
    distance: np.ndarray
    softness: np.ndarray

    def numbers(self) -> tuple[np.ndarray, tuple[float, float], float]:
        """For the package: (places, rows, columns, 2) whole numbers of 16 bits, distance and softness; the distances that 0
        and 65535 stand for; and the softness that 65535 stands for."""
        low, high = float(self.distance.min()), float(self.distance.max())
        most = float(self.softness.max())
        d = (self.distance - low) / ((high - low) or 1)
        return np.rint(np.stack([d, self.softness / (most or 1)], -1) * 65535).astype(np.uint16), (low, high), most

    def read(self, x, y):
        """At the points (x, y), for each place of the lamp: distance, its slope along x and along y, and softness."""
        (x0, y0, x1, y1), (_, h, w) = self.box, self.distance.shape
        c, r = (np.asarray(x, float) - x0) / (x1 - x0) * w, (y1 - np.asarray(y, float)) / (y1 - y0) * h
        i, a, da = _nine(h, r)
        j, b, db = _nine(w, c)
        near, soft = (v[:, i[:, :, None], j[:, None, :]] for v in (self.distance, self.softness))
        f = lambda v, p, q: np.einsum("kprc,pr,pc->kp", v, p, q, optimize=True)  # noqa: E731
        return f(near, a, b), f(near, a, db) * w / (x1 - x0), -f(near, da, b) * h / (y1 - y0), f(soft, a, b)

    def depth(self, x, y, weights, *, offset: float = 0.0, softness: float = 0.0) -> np.ndarray:
        """How deep in the border each point (x, y) lies, with the lamp's places so mixed: the paint's t."""
        w = np.asarray(weights, float)
        d, gx, gy, s = self.read(x, y)
        whole, parts = np.hypot(w @ gx, w @ gy), np.abs(w) @ np.hypot(gx, gy)
        kept = np.maximum(np.divide(whole, parts, out=np.ones_like(parts), where=parts > 0), KEPT)
        return (w @ d + offset) / np.maximum((np.abs(w) @ s + softness) * kept, 1e-12)


def lights(shares: Sequence[np.ndarray], box: Sequence[float], *, own: np.ndarray | None = None, softness=None, cell: float = 6) -> Lights:
    """The light on one part, drawn once for each place of the lamp.

    `shares` holds a picture a place: how much of each pixel is lit, from `lit` for a painting or `covered` for shapes, all
    of one size over `box` (left, bottom, right, top). `own` is where they show the part; elsewhere, as under a line or an
    arm in front, the light goes on by itself, so the part can move out from under it. `softness` is the border's width in
    the drawing's lengths: a number, or one a pixel (`widths`), or None for as soft as it is painted; one for all places of
    the lamp or a sequence with one for each. `cell` is how many pixels one kept number stands for: 6 keeps a nose's sharp
    shadow, 8 rounds its tips."""
    shares = [np.asarray(s, float) for s in shares]
    if not shares or any(s.ndim != 2 or s.shape != shares[0].shape for s in shares):
        raise ValueError("lights: give one picture or more, all of the same rows and columns")
    h, w = shares[0].shape
    x0, y0, x1, y1 = (float(v) for v in box)
    pixel = (x1 - x0) / w
    if not (pixel > 0 and abs((y1 - y0) / h / pixel - 1) < .02):
        raise ValueError("lights: a pixel of the pictures must be a square of the box (left, bottom, right, top)")
    own = np.ones((h, w), bool) if own is None else np.asarray(own, bool)
    each = softness if isinstance(softness, (list, tuple)) else [softness] * len(shares)
    if len(each) != len(shares):
        raise ValueError(f"lights: {len(each)} softnesses for {len(shares)} places of the lamp")
    ys, xs = np.flatnonzero(own.any(1)), np.flatnonzero(own.any(0))
    if not len(ys):
        raise ValueError("lights: `own` is empty, so no picture shows the part")
    edge = int(np.ceil(2 * cell))
    a, b, c, d = ys[0] - edge, ys[-1] + 1 + edge, xs[0] - edge, xs[-1] + 1 + edge  # a margin past the part, past the picture too
    rows, columns = b - a, d - c
    cut = np.ix_(np.clip(np.arange(a, b), 0, h - 1), np.clip(np.arange(c, d), 0, w - 1))
    down, across = max(3, int(np.ceil(rows / cell))), max(3, int(np.ceil(columns / cell)))
    fit = _fit(rows, down), _fit(columns, across).T
    mine, far, near = own[cut], [], []
    mine[:edge] = mine[-edge:] = mine[:, :edge] = mine[:, -edge:] = False
    for share, soft in zip(shares, each):
        share = share[cut]
        if soft is None:
            drawn = painted(share, mine)
            wide = drawn
        else:
            wide, drawn = np.broadcast_to(np.asarray(soft, float), (h, w))[cut] / pixel, 1.0
        f = distances(share, mine, wide, drawn)
        far.append(fit[0] @ f @ fit[1] * pixel)
        near.append(np.maximum(fit[0] @ wide @ fit[1], 0) * pixel)
    return Lights((x0 + c * pixel, y1 - b * pixel, x0 + d * pixel, y1 - a * pixel), np.array(far), np.array(near))
