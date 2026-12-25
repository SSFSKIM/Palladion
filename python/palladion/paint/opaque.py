"""The outline round what is painted of a picture: what a picture bends by, for of a picture that is bent whole its empty
corners would come to lie over the painting."""

from __future__ import annotations

import numpy as np

SEEN = 2  # of 255: what is less is empty
MOST = 160  # squares along the picture's longer side, by which the outline goes


def trimmed(alpha: np.ndarray, rim: int = 64) -> tuple[int, int, int, int] | None:
    """The part of a picture that is not empty, its left, top, width and height, with `rim` pixels and more about it, by which it stays empty at
    its edges in every size that is shown of it, and in steps of as many, so that its smaller sizes are the same pixels. None where that
    is most of the picture."""
    h, w = alpha.shape
    y, x = np.flatnonzero(alpha.any(1)), np.flatnonzero(alpha.any(0))
    if not len(y):
        return None
    left, top = (max(int(v[0]) // rim - 1, 0) * rim for v in (x, y))
    right, bottom = (min((int(v[-1]) // rim + 2) * rim, end) for v, end in ((x, w), (y, h)))
    return (left, top, right - left, bottom - top) if (right - left) * (bottom - top) < .9 * w * h else None


def outline(alpha: np.ndarray) -> list[np.ndarray] | None:
    """Closed ways round all that shows, `alpha` rows from the top: each the corners of a polygon in shares of the picture, x to
    the right and y up. They keep a little away from the painting, and go along the picture's frame where it comes up to that, so
    nothing of it is cut. None for a picture that fills its frame, or shows nothing."""
    from scipy import ndimage

    h, w = alpha.shape
    size = -(-max(h, w) // MOST)
    rows, columns = -(-h // size), -(-w // size)
    full = np.zeros((rows * size, columns * size), bool)
    full[:h, :w] = alpha > SEEN
    seen = full.reshape(rows, size, columns, size).any((1, 3))
    if not seen.any():
        return None
    y, x = np.mgrid[-2:3, -2:3]
    beyond = 3  # squares about the picture, in which the way round goes on where the painting goes to the frame
    grown = ndimage.binary_dilation(np.pad(seen, beyond), x * x + y * y < 8)
    holes, n = ndimage.label(~np.pad(grown, 1))
    if n > 1:  # a gap between two strokes is no hole worth its corners
        count = np.bincount(holes.ravel())
        grown |= (count[holes] < 16)[1:-1, 1:-1] & ~grown
    if grown[beyond:-beyond, beyond:-beyond].all():
        return None
    out = []
    for ring in _rings(grown):
        ring = _framed((_fewer(ring, 1.4) - beyond) * size / (w, h))
        if len(ring) > 2:
            out.append(ring * (1, -1) + (0, 1))
    return out


def _framed(ring: np.ndarray) -> np.ndarray:
    """What of a closed way lies between 0 and 1 both ways; where it goes out it goes along that side."""
    for axis, side in ((0, 0), (0, 1), (1, 0), (1, 1)):
        within, out = (1 - 2 * side) * (ring[:, axis] - side), []
        for p, q, a, b in zip(np.roll(ring, 1, 0), ring, np.roll(within, 1), within):
            if (a < 0) != (b < 0):
                out.append(p + (q - p) * a / (a - b))
                out[-1][axis] = side
            if b >= 0:
                out.append(q)
        ring = np.array(out).reshape(-1, 2)
    return ring[np.any(ring != np.roll(ring, 1, 0), axis=1)]


def _rings(on: np.ndarray) -> list[np.ndarray]:
    """The borders of the squares that are on, corner by corner, the squares to one side of them all along."""
    p = np.pad(on, 1)
    inner = p[1:-1, 1:-1]
    ways = []
    for beside, a, b in ((p[:-2, 1:-1], (0, 0), (1, 0)), (p[1:-1, 2:], (1, 0), (1, 1)), (p[2:, 1:-1], (1, 1), (0, 1)), (p[1:-1, :-2], (0, 1), (0, 0))):
        y, x = np.nonzero(inner & ~beside)
        ways.append(np.stack([x + a[0], y + a[1], x + b[0], y + b[1]], 1))
    after: dict = {}
    for x0, y0, x1, y1 in np.concatenate(ways).tolist():
        after.setdefault((x0, y0), []).append((x1, y1))
    out = []
    while after:
        first = at = next(iter(after))
        ring, was = [], None
        while True:
            nexts = after[at]
            k = 0
            if len(nexts) > 1 and was is not None:  # two squares that touch at a corner stay two
                dx, dy = at[0] - was[0], at[1] - was[1]
                k = next((i for i, (x, y) in enumerate(nexts) if (x - at[0], y - at[1]) == (-dy, dx)), 0)
            to = nexts.pop(k)
            if not nexts:
                del after[at]
            ring.append(at)
            was, at = at, to
            if at == first:
                break
        out.append(np.array(ring, float))
    return out


def _fewer(ring: np.ndarray, off: float) -> np.ndarray:
    """Fewer corners, none of the others farther than `off` from the way between those that stay."""
    far = int(np.argmax(np.linalg.norm(ring - ring[0], axis=1)))
    closed, keep, todo = np.vstack([ring, ring[:1]]), {0, far}, [(0, far), (far, len(ring))]
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        p, d = closed[a + 1:b] - closed[a], closed[b] - closed[a]
        long = np.hypot(*d)
        away = np.abs(p[:, 0] * d[1] - p[:, 1] * d[0]) / long if long else np.hypot(*p.T)
        k = int(np.argmax(away))
        if away[k] > off:
            k += a + 1
            keep.add(k)
            todo += [(a, k), (k, b)]
    return ring[sorted(keep)]
