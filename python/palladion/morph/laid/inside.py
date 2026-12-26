"""What is painted inside two drawings laid on each other: where it is alike, how far it is off there and how sure that is."""

from __future__ import annotations

import numpy as np

#: How many squares are one, how many of those away the same is looked for, and over how many of them two places are looked at together.
LEVELS = (16, 5, 2.0), (8, 6, 2.2), (4, 4, 2.5)
#: What is as good as this against the best of what has nothing to do with each other isn't sure at all, and what is so much better is.
BETTER = .35
#: By how much one place must be better than another to be the one, and how much looking farther costs.
APART, FARTHER = .12, .08


def _structure(p: np.ndarray, k: int) -> tuple[np.ndarray, np.ndarray]:
    """The edges in a painting by their directions, not by which side of them is lighter, for light in a mirrored picture comes from the other side; how strong
    they are against what is usual there; and where all of it is in the drawing. `k`: of how many squares each of the painting's is the mean."""
    from scipy import ndimage

    n = p.shape[0]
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
    n, far = one[1].shape[0], max(max(map(abs, move)) for move in moves) + 1
    round_ = []
    for a, on in (one, two):  # going round at the ends, so that a move is only another place to begin
        x = np.concatenate([a, (a * a).sum(0)[None], on[None]]).astype(np.float32)
        round_.append(np.pad(x, ((0, 0), (far, far), (far, far)), mode="wrap"))
    much, both, all_ = (np.empty((len(moves), n, n), np.float32) for _ in range(3))
    for i, (x, y) in enumerate(moves):
        u, v = x // 2, y // 2
        p, q = (r[:, far - d:far - d + n, far - c:far - c + n] for r, c, d in ((round_[0], u, v), (round_[1], u - x, v - y)))
        much[i] = m = p[4] * q[4]
        both[i] = (p[0] * q[0] + p[1] * q[1] + p[2] * q[2]) * m
        all_[i] = (p[3] + q[3]) * m
    d = np.arange(-int(2.5 * wide + .5), int(2.5 * wide + .5) + 1)
    bell = np.exp(-.5 * (d / wide) ** 2)
    smooth = sum(np.diag(np.full(n - abs(i), w), i) for i, w in zip(d, bell / bell.sum())).astype(np.float32)
    much, both, all_ = (smooth @ x @ smooth for x in (much, both, all_))
    return np.where(much > .35, (np.maximum(all_ - 2 * both, 0) + .15 * much) / np.maximum(all_ + .15 * much, 1e-9), 1.0)


def found(one: np.ndarray, two: np.ndarray, level: tuple) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Where two paintings halfway are alike, each told by its means over the level's squares: places between the two in squares, how far the second's is from the
    first's there, and how much that counts each way, 2 x 2: an edge says nothing of the way along it."""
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
    spread = np.tensordot(p, s[:, :, None] * s[:, None], (0, 0)) - way[..., None] * way[..., None, :] + .25 * np.eye(2)
    count = np.linalg.inv(spread) / 4 * np.clip((chance - best) / (BETTER * chance), 0, 1)[..., None, None]
    on = np.linalg.eigvalsh(count)[..., 1] > .05
    y, x = np.nonzero(on)
    return (np.stack([x, y], 1) + .5) * k - .5, way[on] * k, count[on] * k * k


def alike(c: np.ndarray, d: np.ndarray, k: int = 4, wide: float = 2.5) -> np.ndarray:
    """How alike two paintings, told by their means over squares of k x k, are at each place where they lie now, 0 to 1."""
    from scipy import ndimage

    a, b = _structure(c, k), _structure(d, k)
    off = _unlike(a, b, [(0, 0)], wide)[0]
    chance = _unlike(a, (b[0][:, ::-1, ::-1], b[1][::-1, ::-1]), [(0, 0)], wide)[0]
    chance = float(np.median(chance[chance < 1])) if (chance < 1).any() else 1.0
    both = (c[..., 3] > .5) & (d[..., 3] > .5)
    if not both.any():
        return np.zeros(both.shape)
    far = (c[..., :3] / np.maximum(c[..., 3:], .05) - d[..., :3] / np.maximum(d[..., 3:], .05)) * both[..., None]
    far = np.linalg.norm(ndimage.gaussian_filter(far - far[both].mean(0) * both[..., None], (wide, wide, 0)), axis=2)
    quiet = ndimage.gaussian_filter((a[0] ** 2).sum(0) + (b[0] ** 2).sum(0), wide) < .15  # nothing is painted there but one colour
    return np.where(quiet, 1, np.clip(2 * (1 - off / chance), 0, 1)) * np.exp(-(far / .2) ** 2) * both
