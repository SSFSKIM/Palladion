"""How the eyes and a shut mouth stand in a picture of a face: a detector's marks lie a little over the upper lid and miss the iris by some of its
size, and a person whose lids are a millimetre too far open looks frightened. So the iris, the lids over it and the line between the lips are looked
for once more, in the picture itself."""

from __future__ import annotations

from typing import NamedTuple

import numpy as np

from .plain import IRIS, LIDS, LIPS_IN, MEET, OVAL, SIDES
from .surface import lab


class Look(NamedTuple):
    """Of one eye, in radii of its iris, whose middle is at ``at`` and whose radius is ``r`` in the picture: the upper lid over that middle, the lower
    one and the corners under it, and how far the corners are apart."""

    at: np.ndarray
    r: float
    upper: float
    lower: float
    corners: float
    wide: float
    pupil: float  # its radius
    colour: np.ndarray  # of the iris, in Lab
    told: tuple[float, float]  # what the marks say of the lids


def looks(picture: np.ndarray, seen: np.ndarray, side: str) -> Look | None:
    from scipy.ndimage import gaussian_filter, map_coordinates

    marks = seen[:, :2]
    ring = marks[list(IRIS[side])]
    first, r0 = ring[0], float(np.median(np.linalg.norm(ring[1:] - ring[0], axis=1)))
    if r0 < 5:
        return None
    n, k = 320, r0 / 40  # so that the iris is 40 points wide each way
    y, x = np.mgrid[:n, :n] - n / 2
    colour = lab(np.stack([map_coordinates(gaussian_filter(picture[..., i].astype(float), max(.4 * k, .3)), [first[1] + y * k - .5, first[0] + x * k - .5], order=1, mode="nearest") for i in range(3)], -1) / 255)
    colour = np.stack([gaussian_filter(colour[..., i], 2.0) for i in range(3)], -1)
    soft = colour[..., 0]
    at = lambda im, x, y: map_coordinates(im, np.stack(np.broadcast_arrays(np.asarray(y) + n / 2, np.asarray(x) + n / 2)), order=1, mode="nearest")  # noqa: E731
    beside = np.radians(np.r_[np.linspace(-30, 50, 21), np.linspace(130, 210, 21)])
    below = np.radians(np.linspace(55, 125, 15))

    def ringed(cx, cy, r):
        """How much lighter it is outside of a circle than in it, at both sides and somewhat below, where white or a lid lies."""
        by = [np.clip(at(soft, cx + 1.10 * r * np.cos(a), cy + 1.10 * r * np.sin(a)) - at(soft, cx + .90 * r * np.cos(a), cy + .90 * r * np.sin(a)), -10, 42).mean() for a in (beside[:21], beside[21:], below)]
        return by[0] + by[1] + .5 * by[2] - 6 * ((cx / 14) ** 2 + (max(abs(cy) - 6, 0) / 12) ** 2 + (max(abs(r / 40 - 1.15) - .15, 0) / .3) ** 2)

    best = max(((ringed(cx, cy, r), cx, cy, r) for cx in range(-12, 13, 4) for cy in range(-20, 13, 4) for r in range(32, 77, 4)), key=lambda t: t[0])
    for step_ in (2.0, 1.0):
        best = max(((ringed(best[1] + a * step_, best[2] + b * step_, best[3] + c * step_), best[1] + a * step_, best[2] + b * step_, best[3] + c * step_)
                    for a in (-1, 0, 1) for b in (-1, 0, 1) for c in (-1, 0, 1)), key=lambda t: t[0])
    sure, cx, cy, r = best
    if sure < 8:
        return None
    beyond = np.concatenate([np.stack([at(colour[..., i], cx + way * 1.25 * r, cy + np.linspace(-.1, .3, 5) * r) for i in range(3)], -1) for way in (-1, 1)])
    white = np.median(beyond[beyond[:, 0] >= np.median(beyond[:, 0])], 0)
    iris = np.median(np.stack([at(colour[..., i], cx + .78 * r * np.cos(beside), cy + .78 * r * np.sin(beside)) for i in range(3)], -1), 0)
    far, ups, lows = np.linspace(.05, 2.4, 142), [], []
    for a in (-.45, -.3, -.15, 0, .15, .3, .45):
        for way, out in ((-1, ups), (1, lows)):
            line = np.stack([at(colour[..., i], np.full(len(far), cx + a * r), cy + way * far * r) for i in range(3)], -1)
            rises = np.interp(far + .10, far, line[:, 0]) - np.interp(far - .06, far, line[:, 0])  # out of the iris into a lid
            is_white = (np.linalg.norm((line - white) * (.4, 1.6, 1.6), axis=1) < 9) & (line[:, 0] > white[0] - 12)
            rim, i = np.sqrt(1 - a * a), int(np.searchsorted(far, np.sqrt(1 - a * a) + .12))
            if is_white[i:i + 6].all():  # it goes on over the iris, as in a drawn eye
                while i < len(far) and is_white[i:i + 3].any():
                    i += 1
                out.append(far[min(i, len(far) - 1)])
                continue
            other = np.interp(far + .16, far, np.linalg.norm(line - iris, axis=1)) > 12  # the pupil has an edge as well
            top = np.argmax(np.where((far > .15) & (far < rim + .06) & other, rises, -99))
            out.append(far[top] - .08 if rises[top] > 4 else rim)  # lashes, or their shade, begin a little before
    up, low = (float(np.median(v)) for v in (ups, lows))
    told = [way * ((marks[LIDS[side][j][4], 1] - first[1]) / k - cy) / r for j, way in ((0, -1), (1, 1))]
    up, low = up if up > 1.1 or abs(up - told[0] + .2) < .5 else told[0] - .2, low if low > 1.1 or abs(low - told[1]) < .4 else told[1]
    low_half = np.radians(np.linspace(20, 160, 29))  # a light is mirrored in the upper one
    rows = np.arange(.16, .92, .04)
    deep = np.array([np.median(at(soft, cx + q * r * np.cos(low_half), cy + q * r * np.sin(low_half))) for q in rows])
    rises = deep[3:] - deep[:-3]
    hole = float(rows[np.argmax(rises)] + .06) if rises.max() > 7 else .36
    q = np.linspace(min(hole + .14, .75), .84, 6)[:, None]
    side_ = np.radians(np.r_[np.linspace(-15, 60, 16), np.linspace(120, 195, 16)])
    iris = np.median(np.stack([at(colour[..., i], cx + q * r * np.cos(side_), cy + q * r * np.sin(side_)) for i in range(3)], -1).reshape(-1, 3), 0)
    ends = marks[[LIDS[side][0][0], LIDS[side][0][-1]]]
    where = first + np.array([cx, cy]) * k
    return Look(where, r * k, up, low, float((ends[:, 1].mean() - where[1]) / (r * k)), float(np.linalg.norm(ends[0] - ends[1]) / (r * k)),
                float(np.clip(hole, .25, .7)), iris, (told[0] - .2, told[1]))


def both(picture: np.ndarray, seen: np.ndarray) -> list[Look] | None:
    """Of its left eye and its right one. They look alike as far as the picture lets one tell, so what is found on both is the mean; colours may differ."""
    out = [looks(picture, seen, side) for side in SIDES]
    if out == [None, None]:
        return None
    a, b = (x or y for x, y in zip(out, out[::-1]))
    mean = {k: (getattr(a, k) + getattr(b, k)) / 2 for k in ("upper", "lower", "corners", "wide", "pupil")}
    for i, k in enumerate(("upper", "lower")):  # far from alike: one was looked for in vain
        if abs(getattr(a, k) - getattr(b, k)) > .45:
            mean[k] = min((abs(getattr(x, k) - x.told[i]), getattr(x, k)) for x in (a, b))[1]
    return [x._replace(**mean) for x in (a, b)]


def lipped(picture: np.ndarray, seen: np.ndarray) -> np.ndarray:
    """The marks of a face whose lips touch, those of the line between them where it is dark there."""
    from scipy.ndimage import gaussian_filter1d, map_coordinates

    wide, line = float(np.ptp(seen[OVAL, 0])), (seen[LIPS_IN[1:10], :2] + seen[LIPS_IN[:10:-1], :2]) / 2  # the lower ones and the upper ones, from its right to its left
    line = np.concatenate([seen[[LIPS_IN[0]], :2], line, seen[[LIPS_IN[10]], :2]])
    x, off = np.linspace(line[0, 0], line[-1, 0], 121), np.linspace(-.03, .03, 61)
    y = np.interp(x, *line.T)
    at = np.stack([y[:, None] + off * wide, np.broadcast_to(x[:, None], (121, 61))]) - .5
    light = lab(np.stack([map_coordinates(picture[..., i].astype(float), at, order=1, mode="nearest") for i in range(3)], -1) / 255)[..., 0]
    light = gaussian_filter1d(gaussian_filter1d(light, 1.5, 0), 1.5, 1)
    cost = light - gaussian_filter1d(light, 10, 1) + 6 * (off / .03) ** 2
    total, came = cost[0], np.zeros((121, 61), int)
    for i in range(1, 121):  # the darkest way through, no step of it steep
        tries = np.stack([np.pad(total, 2, constant_values=1e9)[2 + k:63 + k] + 1.5 * abs(k) for k in (-2, -1, 0, 1, 2)])
        came[i] = np.arange(61) + tries.argmin(0) - 2
        total = tries.min(0) + cost[i]
    way = [int(total.argmin())]
    for i in range(120, 0, -1):
        way.append(came[i, way[-1]])
    found = y + gaussian_filter1d(off[way[::-1]], 2) * wide
    out = seen.copy()
    for two in (*MEET, (LIPS_IN[0],) * 2, (LIPS_IN[10],) * 2):
        out[list(two), 1] = np.interp(seen[list(two), 0].mean(), x, found)
    return out
