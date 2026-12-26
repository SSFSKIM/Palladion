"""Lines on the Earth with the detail that each of their points is worth, and lands made of them: what a map draws, whoever's borders they are
(`atlas.Atlas` has Natural Earth's, `lands.Lands` an author's own)."""

from __future__ import annotations

import functools
from dataclasses import dataclass, field

import numpy as np

UNIT = 1e-4  # degrees: what the file of the world counts in


@dataclass
class Lines:
    """Rings, or lines, one after another: for each point where it is, in radians (`at`: longitude, latitude), how large an
    error leaving it out makes in radii of the Earth (`detail`), and the place on the coarser line that it comes from
    (`whence`); for each line its first point's number (`starts`, one more at the end)."""

    at: np.ndarray
    detail: np.ndarray
    whence: np.ndarray
    starts: np.ndarray
    closed: bool = True
    turns: np.ndarray = field(default=None)  # which rings go round the pole

    def __len__(self) -> int:
        return len(self.starts) - 1

    @property
    def count(self) -> np.ndarray:
        return np.diff(self.starts)

    @functools.cached_property
    def spans(self) -> np.ndarray:
        """For each line its longitudes' middle and half their width."""
        lo, hi = np.minimum.reduceat(self.at[:, 0], self.starts[:-1]), np.maximum.reduceat(self.at[:, 0], self.starts[:-1])
        return np.stack([(lo + hi) / 2, (hi - lo) / 2], axis=1)

    @functools.cached_property
    def caps(self) -> np.ndarray:
        """For each line a cap that holds it: the middle's direction and the angle to the farthest point."""
        n = ball(self.at)
        c = np.add.reduceat(n, self.starts[:-1], axis=0)
        size = np.linalg.norm(c, axis=1, keepdims=True)
        c = np.where(size > 1e-9, c / np.maximum(size, 1e-9), n[self.starts[:-1]])
        near = np.minimum.reduceat((n * np.repeat(c, self.count, axis=0)).sum(1), self.starts[:-1])
        return np.c_[c, np.arccos(np.clip(near, -1, 1)) + 1e-6]

    def finer_than(self, error) -> Lines:
        """What of it is still there where an error of `error` radii, one number or one for each point, can't be seen."""
        keep = self.detail > error
        n = np.add.reduceat(keep, self.starts[:-1])
        whole = np.repeat(n >= (3 if self.closed else 2), self.count)
        keep &= whole
        n = np.add.reduceat(keep, self.starts[:-1])
        turns = None if self.turns is None else self.turns[n > 0]
        return Lines(self.at[keep], self.detail[keep], self.whence[keep], np.r_[0, np.cumsum(n[n > 0])], self.closed, turns)


    def dashed(self, on: float, off: float) -> Lines:
        """Open lines as dashes, `on` radians of the Earth long and `off` apart: cut on the ground, so that they stay where they are while
        the view travels."""
        ats, details, whences, counts = [], [], [], []
        for a, b in zip(self.starts, self.starts[1:]):
            at = self.at[a:b]
            step = np.hypot(np.diff(at[:, 0]) * np.cos((at[1:, 1] + at[:-1, 1]) / 2), np.diff(at[:, 1]))
            along = np.r_[0, np.cumsum(step)]
            n = max(round((along[-1] + off) / (on + off)), 1)  # a dash at both ends
            pitch = (along[-1] + off) / n
            for i in range(n):
                lo, hi = i * pitch, min(i * pitch + pitch - off, along[-1])
                k = np.flatnonzero((along > lo) & (along < hi))
                ends = np.array([[np.interp(t, along, at[:, c]) for c in (0, 1)] for t in (lo, hi)])
                ats.append(np.r_[ends[:1], at[k], ends[1:]])
                whences.append(np.r_[ends[:1], self.whence[a:b][k], ends[1:]])
                details.append(np.r_[np.inf, self.detail[a:b][k], np.inf])
                counts.append(len(k) + 2)
        if not counts:
            return self
        return Lines(np.concatenate(ats), np.concatenate(details), np.concatenate(whences), np.r_[0, np.cumsum(counts)], False)


def ball(at: np.ndarray) -> np.ndarray:
    """The direction of each (longitude, latitude): x towards 0 degrees, y towards 90 degrees east, z north."""
    c = np.cos(at[..., 1])
    return np.stack([c * np.cos(at[..., 0]), c * np.sin(at[..., 0]), np.sin(at[..., 1])], axis=-1)


def made(lines: list[np.ndarray], details: list[np.ndarray], closed: bool, turns=None, unit: float = UNIT) -> Lines:
    """`lines` in units of `unit` degrees, each brought to where its middle lies between -180 and 180 degrees, and each point's `whence`:
    on the straight way between the nearest points on both sides that matter more."""
    count = np.array([len(p) for p in lines], np.int64)
    starts = np.r_[0, np.cumsum(count)]
    if not lines:
        return Lines(np.zeros((0, 2)), np.zeros(0), np.zeros((0, 2)), starts, closed, np.zeros(0, bool))
    at, d = np.concatenate(lines).astype(np.float64), np.concatenate(details)
    first, last = starts[:-1], starts[1:] - 1
    turn, r = round(360 / unit), np.radians(unit)
    lo, hi = np.minimum.reduceat(at, first, axis=0), np.maximum.reduceat(at, first, axis=0)
    mid = (lo + hi) / 2
    at[:, 0] -= np.repeat(np.floor(mid[:, 0] / turn + .5) * turn, count)
    mid[:, 0] -= np.floor(mid[:, 0] / turn + .5) * turn
    # A line is worth no more than its size: a small island goes, and comes from its middle.
    wide = np.stack([(hi - lo)[:, 0] * np.cos(np.radians(mid[:, 1] * unit)), (hi - lo)[:, 1]], axis=1)
    size = np.repeat(np.hypot(*wide.T) / 2 * r, count)
    if turns is not None:
        size[np.repeat(turns, count)] = np.inf
    top = d >= size
    d = np.minimum(d, size)
    n = len(d)
    where = np.arange(n)
    at_first, at_last = np.zeros(n, bool), np.zeros(n, bool)
    at_first[first], at_last[last] = True, True
    big = np.where(top | at_first | at_last, np.inf, d)
    before, after = np.maximum(where - 1, 0), np.minimum(where + 1, n - 1)
    before[at_first], after[at_last] = where[at_first], where[at_last]
    for to in (before, after):
        while True:
            low = big[to] <= big
            low &= np.isfinite(big)
            if not low.any():
                break
            to[low] = to[to[low]]
    a, b = at[before], at[after]
    s = r * np.stack([np.cos(np.radians(at[:, 1] * unit)), np.ones(n)], axis=1)
    way, off = (b - a) * s, (at - a) * s
    long = (way * way).sum(1)
    share = np.clip(np.divide((way * off).sum(1), long, out=np.zeros(n), where=long > 0), 0, 1)
    whence = a + (b - a) * share[:, None]
    whence[top] = np.repeat(mid, count, axis=0)[top]
    if turns is not None:
        still = np.repeat(turns, count) & top
        whence[still] = at[still]
    ends = (at_first | at_last) & ~top  # of an open line, or where a ring was begun
    whence[ends] = at[ends]
    return Lines(at * r, d, whence * r, starts, closed, np.zeros(len(count), bool) if turns is None else turns)


@dataclass(frozen=True)
class Border:
    """A line between lands: whose are on its left, and on its right; none on a side that is no land, more than one where lands overlap."""

    line: int
    left: tuple[str, ...]
    right: tuple[str, ...]
    disputed: bool = False


class Areas:
    """Lands with the lines between them, each line once, so that neighbours can't part however coarse they are drawn. `codes`: a word for each that
    has a name; `ways`: the lines that go round each, by number, and whether backwards. Outer rings go clockwise."""

    codes: list[str]

    def __init__(self, points: np.ndarray, starts: np.ndarray, detail: np.ndarray, borders: list[Border], unit: float = UNIT):
        self._lines, self.borders, self._unit, self._turn = (points, starts, detail), borders, unit, round(360 / unit)
        self.ways: dict[str, list[tuple[int, bool]]] = {}
        for b in borders:
            if b.left != b.right:
                for side, back in ((b.left, False), (b.right, True)):
                    for code in side:
                        self.ways.setdefault(code, []).append((b.line, back))

    # -- what each land says of itself
    def find(self, name: str) -> str | None:
        """The code of a land by any of its names."""
        raise NotImplementedError

    def group(self, name: str) -> tuple[str, ...] | None:
        """The codes of several lands that have a name together."""
        return None

    def near(self, name: str) -> list[str]:
        """Names like one that is unknown."""
        raise NotImplementedError

    def name(self, code: str) -> str:
        raise NotImplementedError

    def called(self, code: str, language: str) -> str:
        return self.name(code)

    def label(self, code: str) -> tuple[float, float]:
        """Where its name stands: longitude and latitude, in degrees."""
        raise NotImplementedError

    def about(self, code: str) -> dict:
        """All that is known of it."""
        raise NotImplementedError

    # -- their outlines
    @functools.cache
    def reach(self, code: str) -> float:
        """How far a country's largest piece of land reaches about its middle, in radians: the radius of a disc as large."""
        r = self.rings(code)
        if len(r.turns) and r.turns.any():
            return .6  # Antarctica
        x, y = r.at.T
        after = np.arange(1, len(x) + 1)
        after[r.starts[1:] - 1] = r.starts[:-1]
        size = np.abs(np.add.reduceat((x[after] - x) * (np.sin(y) + np.sin(y[after])) / 2, r.starts[:-1]))
        return float(np.sqrt(size.max() / np.pi))

    @functools.cache
    def rings(self, code: str) -> Lines:
        """A country's outline."""
        points, starts, detail = self._lines
        out, worth, turns, turn = [], [], [], self._turn
        open_, begins = [], {}
        for k, back in self.ways[code]:
            p, d = points[starts[k]:starts[k + 1]], detail[starts[k]:starts[k + 1]]
            if back:
                p, d = p[::-1], d[::-1]
            if p[0, 1] == p[-1, 1] and p[0, 0] == p[-1, 0]:
                out.append(p[:-1]), worth.append(np.r_[d[1:-1].max(initial=0), d[1:-1]]), turns.append(False)
                continue
            begins.setdefault((int(p[0, 0]) % turn, int(p[0, 1])), []).append(len(open_))
            open_.append((p, d))
        used = [False] * len(open_)
        for s in range(len(open_)):
            if used[s]:
                continue
            parts, vals, at, k = [], [], None, s
            while k is not None:
                used[k] = True
                p, d = open_[k]
                if at is not None:
                    p = p + [round((at[0] - p[0, 0]) / turn) * turn, 0]
                at = p[-1]
                parts.append(p[:-1]), vals.append(d[:-1])
                k = next((j for j in begins.get((int(at[0]) % turn, int(at[1])), ()) if not used[j]), None)
            p, d = np.concatenate(parts), np.concatenate(vals)
            round_ = round((at[0] - p[0, 0]) / turn)
            if round_:  # round the pole: twice, so that wherever a map is cut one whole turn lies in it
                p = np.concatenate([p, p + [round_ * turn, 0], [[p[0, 0] + 2 * round_ * turn, p[0, 1]]]])
                d = np.r_[d, d, np.inf]
                pole = -round_ * turn / 4  # which lies on its right
                p = np.concatenate([p, [[p[-1, 0], pole], [p[0, 0], pole]]])
                d = np.r_[d, np.inf, np.inf]
            out.append(p), worth.append(d), turns.append(bool(round_))
        return made(out, worth, True, np.array(turns, bool), self._unit)

    @functools.cache
    def lines(self, which: str, region: frozenset | None = None) -> Lines:
        """"coast", "borders" or "disputed": each line once; of a region those that lie in it."""
        points, starts, detail = self._lines
        want = {"coast": lambda b: not b.right or not b.left, "borders": lambda b: b.left and b.right and not b.disputed,
                "disputed": lambda b: b.left and b.right and b.disputed}[which]
        k = [b.line for b in self.borders if want(b) and (region is None or {*b.left, *b.right} <= region)]
        return made([points[starts[i]:starts[i + 1]] for i in k], [detail[starts[i]:starts[i + 1]] for i in k], False, unit=self._unit)


def area(ring: np.ndarray) -> float:
    """Of an open ring, above 0 where it goes anticlockwise."""
    x, y = (ring - ring[0]).T
    return float(np.dot(x, np.roll(y, -1)) - np.dot(y, np.roll(x, -1))) / 2


def inside(points: np.ndarray, lands: list[Lines]) -> np.ndarray:
    """Which points, in degrees, lie in one of the lands: a way north from it crosses the outline an odd number of times."""
    x, y = np.radians(np.asarray(points, float)).T
    odd = np.zeros(len(x), bool)
    for land in lands:
        a = land.at
        b = np.roll(a, -1, axis=0)
        b[land.starts[1:] - 1] = a[land.starts[:-1]]
        for turn in (-1, 0, 1):
            u = x + turn * 2 * np.pi
            for i in range(len(x)):
                k = (a[:, 0] > u[i]) != (b[:, 0] > u[i])
                p, q = a[k], b[k]
                odd[i] ^= bool(np.count_nonzero(p[:, 1] + (u[i] - p[:, 0]) / (q[:, 0] - p[:, 0]) * (q[:, 1] - p[:, 1]) > y[i]) % 2)
    return odd


@functools.cache
def net(step: int = 15) -> Lines:
    """Meridians and parallels every `step` degrees, the meridians to 5 degrees from the poles. A point's detail is that of a parallel's
    chord: finer ones halve it."""
    at, detail, starts = [], [], [0]
    for lines, ends in (([(np.full(171, x), np.arange(-85, 86)) for x in range(-180, 180, step)], 85),
                        ([(np.arange(-180, 181), np.full(361, y)) for y in range(-90 + step, 90, step)], 180)):
        for x, y in lines:
            k = np.arange(-ends, ends + 1)
            fine = np.where(k % 8 == 0, np.inf, np.where(k % 4 == 0, 8.0, np.where(k % 2 == 0, 4.0, 2.0)))
            d = np.radians(fine) ** 2 / 8
            d[[0, -1]] = np.inf
            at.append(np.stack([x, y], axis=1)), detail.append(d), starts.append(starts[-1] + len(k))
    at = np.radians(np.concatenate(at).astype(float))
    return Lines(at, np.concatenate(detail), at, np.array(starts), False, np.zeros(len(starts) - 1, bool))


