"""The colours of generated meshes: brought back to those of the picture that a mesh was made from, since a generator shifts them, a
head and its body each their own way; and led into one another where two meshes meet."""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from ..bake import covered
from .surface import Surface, View, lab, looked_up, rgb, step

ON = [i for i in range(468) if i % 3 == 0]


def between(marks_here: np.ndarray, marks_there: np.ndarray) -> np.ndarray:
    """What takes pixels of one picture to those of another, (3, 2), by marks of the same face in both."""
    a, w = np.c_[marks_here[:468, :2], np.ones(468)], np.ones(468)
    for _ in range(8):
        to = np.linalg.lstsq(a * w[:, None], marks_there[:468, :2] * w[:, None], rcond=None)[0]
        w = 1 / np.maximum(np.linalg.norm(a @ to - marks_there[:468, :2], axis=1), 2.0) ** .5
    return to


def _both(v: View, picture: np.ndarray, to: np.ndarray, some: np.ndarray, flat: np.ndarray):
    px = np.c_[some % v.size + .5, some // v.size + .5, np.ones(len(some))] @ to
    inside = (px > 1).all(1) & (px[:, 0] < picture.shape[1] - 2) & (px[:, 1] < picture.shape[0] - 2)
    return lab(flat[some[inside]] / 255), lab(picture[px[inside, 1].astype(int), px[inside, 0].astype(int)] / 255), inside


def nearer(v: View, picture: np.ndarray, to: np.ndarray) -> np.ndarray:
    """The same laid better over a whole figure, whose face alone says too little of how large the rest is: until the colours agree most."""
    from scipy.optimize import minimize

    on = np.flatnonzero(v.face >= 0)
    some = on[np.random.default_rng(0).choice(len(on), min(9000, len(on)), replace=False)]
    flat, middle = v.picture(0).reshape(-1, 3), np.array([some % v.size, some // v.size]).mean(1)
    there, size = np.append(middle, 1) @ to, np.sqrt(abs(np.linalg.det(to[:2])))

    def laid(x):
        k = to[:2] * np.exp(x[:2])[None]
        return np.vstack([k, there + x[2:] * 100 * size - middle @ k])

    def off(x):
        a, b, inside = _both(v, picture, laid(x), some, flat)
        return float(np.minimum(np.linalg.norm(a - b, axis=1), 45).sum() + 45 * (~inside).sum()) / len(some)

    best = min(((off(x), tuple(x)) for x in ([s, s, dx, dy] for s in (-.08, -.04, 0, .04, .08) for dx in (-.1, 0, .1) for dy in (-.3, -.15, 0, .15, .3))), key=lambda t: t[0])
    got = minimize(off, best[1], method="Nelder-Mead", options={"maxiter": 160, "initial_simplex": np.array(best[1]) + np.vstack([np.zeros(4), np.diag([.03, .03, .08, .08])])})
    return laid(got.x)


def as_in_picture(s: Surface, v: View, picture: np.ndarray, to: np.ndarray, log=lambda *_: None) -> Surface:
    """The mesh with the colours of the picture, which ``v`` shows as it does. They are moved, not painted over, so what the picture doesn't show goes along."""
    from scipy.cluster.vq import kmeans2
    from scipy.ndimage import map_coordinates
    from scipy.spatial import cKDTree

    mine, theirs, _ = _both(v, picture, to, np.flatnonzero(v.face >= 0), v.picture(0).reshape(-1, 3))
    ok = np.linalg.norm((mine - theirs) * (.7, 1, 1), axis=1) < 45
    if ok.sum() < 2000:
        log("its colours stay: the picture doesn't lie over it")
        return s
    mine, theirs = mine[ok], theirs[ok]
    pick = np.random.default_rng(0).choice(len(mine), min(30000, len(mine)), replace=False)
    middle, _ = kmeans2(mine[pick], 24, minit="++", seed=1)
    of = cKDTree(middle).query(mine)[1]
    n = np.bincount(of, minlength=len(middle))
    keep = np.flatnonzero(n > .002 * len(mine))
    by = np.array([np.median(theirs[of == i] - mine[of == i], 0) for i in keep]) * (.7, 1, 1)  # a picture has light and shade in it
    middle, n = middle[keep], n[keep]
    grid = np.stack(np.meshgrid(*[np.linspace(0, 1, 33)] * 3, indexing="ij"), -1).reshape(-1, 3)
    c = lab(grid)
    q = np.exp(-((c[:, None] - middle) ** 2).sum(2) / (2 * 11.0 ** 2)) * np.sqrt(n / n.max())
    table = rgb(c + (q[..., None] * by).sum(1) / (q.sum(1, keepdims=True) + 1e-4)).reshape(33, 33, 33, 3)
    was = s.pictures["colour"]
    flat, out = was.reshape(-1, 3), np.empty((was.shape[0] * was.shape[1], 3), np.uint8)
    for i in range(0, len(flat), 1 << 21):
        at = flat[i:i + (1 << 21)].T * (32 / 255)
        for k in range(3):
            out[i:i + (1 << 21), k] = np.clip(map_coordinates(table[..., k], at, order=1) * 255 + .5, 0, 255)
    log(f"its colours were {np.average(np.linalg.norm(by, axis=1), weights=n):.0f} away from the picture's in the mean, {np.linalg.norm(by, axis=1).max():.0f} at most (black to white is 100)")
    return replace(s, pictures={**s.pictures, "colour": out.reshape(was.shape)})


class Shown:
    """A picture of a face laid over the mesh that was made from it, by the marks that a detector finds on both: it knows the skin, the brows
    and the lips better than the mesh's own colours do. Told of places, it says what they wear there and how much that holds."""

    def __init__(self, marks, picture: np.ndarray, seen: np.ndarray):
        from scipy.interpolate import RBFInterpolator

        self.marks, self.picture, self.v = marks, picture, marks.view
        n, size = 129, self.v.size
        a, first = marks.pixels[:468], between(marks.pixels, seen)
        off = seen[:468, :2] - np.c_[a, np.ones(468)] @ first
        g = np.linspace(0, size, n)
        grid = np.stack(np.meshgrid(g, g), -1).reshape(-1, 2)
        far = np.linalg.norm(grid[:, None] - a[None, ::4], axis=2).min(1) / size
        bent = RBFInterpolator(a / size, off, kernel="thin_plate_spline", smoothing=1e-4, neighbors=80)(grid / size)
        self.grid = (np.c_[grid, np.ones(len(grid))] @ first + bent * (1 - step(far, .04, .15))[:, None]).reshape(n, n, 2)

    def __call__(self, x: np.ndarray, normal: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        x = self.marks.back(x)
        px, size = self.v.pixels(x), self.v.size
        uv = px[:, :2] / size
        at = looked_up(self.grid, (uv * (self.grid.shape[0] - 1) + .5) / self.grid.shape[0])
        h, w = self.picture.shape[:2]
        colour = looked_up(self.picture, at / (w, h)) / 255
        i, j = (np.clip(px[:, k].astype(int), 0, size - 1) for k in (0, 1))
        behind = px[:, 2] - self.v.far[j * size + i]
        holds = step(-(normal @ self.v.axes[1]), .30, .65) * (1 - step(np.nan_to_num(np.abs(behind), posinf=1, nan=1) / (self.v.size / self.v.k), .008, .02))
        return colour, holds * ((uv > 0) & (uv < 1)).all(1)


def led_into(s: Surface, share: np.ndarray, near, other: Surface) -> Surface:
    """The surface's picture turned into another's colours, by so much at each of its points. ``near``: the ``Near`` of the other."""
    from scipy.ndimage import distance_transform_edt

    on = np.flatnonzero(share[s.faces].max(1) > .01)
    if not len(on):
        return s
    im = s.pictures["colour"].copy()
    h, w = im.shape[:2]
    done = np.zeros((h, w), bool)
    for part in covered((s.uv[on] * (w, h)).reshape(-1, 2), np.arange(3 * len(on)).reshape(-1, 3), w, h):
        x, y, t, b, c = part()
        ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
        x, y, t = x[ok], y[ok], on[t[ok]]
        corner = np.stack([1 - b[ok] - c[ok], b[ok], c[ok]], 1)
        p, k = (s.points[s.faces[t]] * corner[..., None]).sum(1), (share[s.faces[t]] * corner).sum(1)[:, None]
        f, its = near(p, among=6)
        theirs = looked_up(other.pictures["colour"], (other.uv[f] * its[..., None]).sum(1))
        im[y, x] = np.clip(im[y, x] * (1 - k) + theirs * k + .5, 0, 255).astype(np.uint8)
        done[y, x] = True
    far, (j, i) = distance_transform_edt(~done, return_indices=True)
    taken = np.zeros((h, w), bool)
    rest = np.setdiff1d(np.arange(len(s.faces)), on)
    for part in covered((s.uv[rest] * (w, h)).reshape(-1, 2), np.arange(3 * len(rest)).reshape(-1, 3), w, h):
        x, y, *_ = part()
        ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
        taken[y[ok], x[ok]] = True
    pad = (far > 0) & (far < 4) & ~taken  # a picture is looked up between its points
    im[pad] = im[j[pad], i[pad]]
    return replace(s, pictures={**s.pictures, "colour": im})


__all__ = ["Shown", "as_in_picture", "between", "led_into", "nearer", "step"]
