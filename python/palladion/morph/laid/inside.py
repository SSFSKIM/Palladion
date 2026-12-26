"""What is painted inside two drawings laid on each other: where it is alike, how far it is off there and how sure that is."""

from __future__ import annotations

import numpy as np

#: How many squares are one, how many of those away the same is looked for, and over how many of them two places are looked at together.
LEVELS = (16, 5, 2.0), (8, 6, 2.2), (4, 4, 2.5)
#: What is as good as this against the best of what has nothing to do with each other isn't sure at all, and what is so much better is.
BETTER = .35
#: By how much one place must be better than another to be the one, and how much looking farther costs.
APART, FARTHER = .12, .08


def _structure(rgba: np.ndarray, k: int) -> tuple[np.ndarray, np.ndarray]:
    """The edges in a painting by their directions, not by which side of them is lighter, for light in a mirrored picture comes from the other side; how strong
    they are against what is usual there; and where all of it is in the drawing."""
    from scipy import ndimage

    n = rgba.shape[0] // k
    p = rgba.reshape(n, k, n, k, 4).mean((1, 3))
    solid = ndimage.minimum_filter(p[..., 3], 3) > .9
    p = ndimage.gaussian_filter(p, (.8, .8, 0))
    c = p[..., :3] / np.maximum(p[..., 3:], 1e-3)  # so the end of the drawing isn't an edge in it
    out = np.zeros((3, n, n))
    for x in (c @ [.3, .6, .1], (c[..., 0] - c[..., 2]) * .7, (c[..., 1] - c[..., 2]) * .7):
        gy, gx = np.gradient(x)
        out += np.stack([gx * gx - gy * gy, 2 * gx * gy, gx * gx + gy * gy])
    out *= solid
    there = solid.astype(float)
    around = ndimage.gaussian_filter(out[2], 96 / k) / np.maximum(ndimage.gaussian_filter(there, 96 / k), .1)
    usual = np.sqrt((around + out[2].sum() / max(there.sum(), 1)) / 2) + .003
    return ndimage.gaussian_filter(out / ((np.sqrt(out[2]) + 1e-9) * usual), (0, .8, .8)), solid


def _unlike(one: tuple, two: tuple, moves: list, wide: float) -> np.ndarray:
    """How unlike the surroundings of each place are with the two moved apart by each of these, half of it each: 0 the same, 1 nothing in common."""
    from scipy import ndimage

    (a, on), (b, there), out = one, two, []
    smooth = lambda x: ndimage.gaussian_filter(x, wide, truncate=2.5, mode="constant")  # noqa: E731
    for x, y in moves:
        u, v = x // 2, y // 2
        p, q = np.roll(a, (v, u), (1, 2)), np.roll(b, (v - y, u - x), (1, 2))
        m = (np.roll(on, (v, u), (0, 1)) & np.roll(there, (v - y, u - x), (0, 1))).astype(float)
        much = smooth(m)
        off, all_ = smooth(((p - q) ** 2).sum(0) * m), smooth(((p * p).sum(0) + (q * q).sum(0)) * m)
        out.append(np.where(much > .35, (off + .15 * much) / np.maximum(all_ + .15 * much, 1e-9), 1.0))
    return np.stack(out)


def found(one: np.ndarray, two: np.ndarray, level: tuple) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Where two paintings halfway are alike: places between the two in squares, how far the second's is from the first's there, and how much that counts each
    way, 2 x 2: an edge says nothing of the way along it."""
    k, far, wide = level
    a, b = _structure(one, k), _structure(two, k)
    moves = [(x, y) for x in range(-far, far + 1) for y in range(-far, far + 1) if x * x + y * y <= far * far]
    off = _unlike(a, b, moves, wide)
    chance = _unlike(a, (b[0][:, ::-1, ::-1], b[1][::-1, ::-1]), moves, wide).min(0)
    chance = float(np.quantile(chance[chance < 1], .05)) if (chance < 1).any() else .5
    s = np.array(moves, float)
    p = off + FARTHER * (s ** 2).sum(1)[:, None, None] / far ** 2
    best = np.take_along_axis(off, p.argmin(0)[None], 0)[0]
    p = np.exp((p.min(0) - p) / (APART * chance))
    p /= p.sum(0)
    way = np.tensordot(p, s, (0, 0))
    of = s[:, None, None] - way
    spread = np.einsum("nyx,nyxi,nyxj->yxij", p, of, of) + .25 * np.eye(2)
    count = np.linalg.inv(spread) / 4 * np.clip((chance - best) / (BETTER * chance), 0, 1)[..., None, None]
    on = np.linalg.eigvalsh(count)[..., 1] > .05
    y, x = np.nonzero(on)
    return (np.stack([x, y], 1) + .5) * k - .5, way[on] * k, count[on] * k * k


def alike(one: np.ndarray, two: np.ndarray, k: int = 4, wide: float = 2.5) -> np.ndarray:
    """How alike two paintings are at each place where they lie now, 0 to 1, on squares of k x k."""
    from scipy import ndimage

    a, b = _structure(one, k), _structure(two, k)
    off = _unlike(a, b, [(0, 0)], wide)[0]
    chance = _unlike(a, (b[0][:, ::-1, ::-1], b[1][::-1, ::-1]), [(0, 0)], wide)[0]
    chance = float(np.median(chance[chance < 1])) if (chance < 1).any() else 1.0
    n = one.shape[0] // k
    c, d = (x.reshape(n, k, n, k, 4).mean((1, 3)) for x in (one, two))
    both = (c[..., 3] > .5) & (d[..., 3] > .5)
    if not both.any():
        return np.zeros((n, n))
    far = (c[..., :3] / np.maximum(c[..., 3:], .05) - d[..., :3] / np.maximum(d[..., 3:], .05)) * both[..., None]
    far = np.linalg.norm(ndimage.gaussian_filter(far - far[both].mean(0) * both[..., None], (wide, wide, 0)), axis=2)
    quiet = ndimage.gaussian_filter((a[0] ** 2).sum(0) + (b[0] ** 2).sum(0), wide) < .15  # nothing is painted there but one colour
    return np.where(quiet, 1, np.clip(2 * (1 - off / chance), 0, 1)) * np.exp(-(far / .2) ** 2) * both
