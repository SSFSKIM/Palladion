"""A head set on its body: laid over the one the body came with, and the two cut along one line round the neck where they differ least."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from ..rays import Rays, unit
from .fit import similar
from .marks import Marks
from .plain import OVAL
from .paint import led_into
from .surface import Near, Surface, View, finer, lab, looked_up, sliced, step

JAW = [i for i in OVAL if i not in (10, 338, 297, 332, 284, 251, 389, 356, 127, 162, 21, 54, 103, 67, 109)]
AROUND, HIGH = 240, 150


def laid_over(h: Surface, marks: Marks, body: Surface, its: Marks, log=lambda *_: None):
    """The size, turn and shift that lay a head that was made by itself over the one that a body has."""
    use = np.r_[OVAL, 168, 6, 197, 195, 5, 4, 1, 2, 98, 327, 50, 280, 151, 9, 107, 336]
    k, r, t = first = similar(marks.at[use], its.at[use], marks.sure[use] * its.sure[use] + 1e-3)
    low = marks.at[152, 2] - .15 * marks.wide
    some = np.flatnonzero((h.points[:, 2] > low) & (np.linalg.norm(h.points - marks.at[1], axis=1) < 1.5 * marks.wide))
    p = h.points[np.random.default_rng(0).choice(some, min(7000, len(some)), replace=False)]
    around = np.linalg.norm(body.points - its.at[1], axis=1) < 1.8 * its.wide
    near = Near(body.points, body.faces[around[body.faces].all(1)])
    far = np.zeros(1)
    for _ in range(18):
        q = k * p @ r.T + t
        at = near.at(body.points, near(q, among=6))
        far = np.linalg.norm(at - q, axis=1)
        w = 1 / (1 + (far / (.03 * its.wide)) ** 2)
        k, r, t = similar(np.r_[p, marks.at[use]], np.r_[at, its.at[use]], np.r_[w, np.full(len(use), .12 * w.sum() / len(use))])
    if abs(np.log(k / first[0])) > .15:  # the two heads aren't one: the marks alone say it
        k, r, t = first
    log(f"the head lies over the body's own within {np.median(far) / its.wide * 160:.1f} mm (on a face 16 cm wide)")
    return k, r, t


@dataclass
class Cut:
    """A line all round the neck: for each way from a place in it, how high the line lies and how far out it is."""

    middle: np.ndarray
    axes: np.ndarray  # aside, behind, up
    high: np.ndarray  # (AROUND,), an angle
    far: np.ndarray  # (AROUND,)

    def of(self, x: np.ndarray):
        v = (x - self.middle) @ self.axes.T
        far = np.maximum(np.linalg.norm(v, axis=1), 1e-9)
        way, high = np.arctan2(v[:, 0], v[:, 1]), np.arcsin(np.clip(v[:, 2] / far, -1, 1))
        round_ = lambda row: np.interp(way, np.linspace(-np.pi, np.pi, AROUND + 1), np.append(row, row[0]))  # noqa: E731
        return far, high, round_

    def over(self, x: np.ndarray) -> np.ndarray:
        """How far over the line places are, along the skin."""
        far, high, round_ = self.of(x)
        return (high - round_(self.high)) * far


def neck(head: Surface, body: Surface, marks: Marks, at: np.ndarray, up: np.ndarray, skin, log=lambda *_: None) -> tuple[Cut, np.ndarray, np.ndarray]:
    """Where the two are cut, and how far out each of them is there. ``at``: the joint of the neck; ``up``: that of the head; ``skin``: how much each colour is skin."""
    wide = marks.wide
    axis = unit(up - at)
    aside = unit(np.array([1.0, 0, 0]) - axis[0] * axis)
    axes = np.stack([aside, np.cross(axis, aside), axis])
    way = np.linspace(-np.pi, np.pi, AROUND + 1)[:-1]
    high = np.linspace(np.radians(-22), np.radians(62), HIGH)
    w, h = np.meshgrid(way, high, indexing="ij")
    d = (np.stack([np.sin(w) * np.cos(h), np.cos(w) * np.cos(h), np.sin(h)], -1).reshape(-1, 3)) @ axes
    out = []
    for s in (head, body):
        close = np.linalg.norm(s.points - at, axis=1) < 2.4 * wide
        faces = np.flatnonzero(close[s.faces].all(1))
        hit = Rays(s.points, s.faces[faces]).cast(at + 2.2 * wide * d, -d)
        far = np.where(hit.face >= 0, 2.2 * wide - hit.far, np.nan)
        f, share = faces[np.maximum(hit.face, 0)], np.stack([1 - hit.second - hit.third, hit.second, hit.third], 1)
        c = lab(looked_up(s.pictures["colour"], (s.uv[f] * share[..., None]).sum(1)) / 255)
        out.append((far.reshape(w.shape), np.where(np.isfinite(far)[:, None], c, 50).reshape(*w.shape, 3)))
    (a, ca), (b, cb) = out
    with np.errstate(invalid="ignore"):
        off = np.abs(a - b) / wide
    cost = np.where(np.isfinite(off), 14 * np.minimum(off, .3) + np.minimum(np.linalg.norm((ca - cb) * (.6, 1, 1), axis=2), 60) / 40, 8)
    for far, c in out:  # a border of cloth and skin, a fold: beside it, not along it
        cost += np.minimum(np.linalg.norm(np.gradient(c, axis=1), axis=2), 20) / 30 + np.nan_to_num(np.minimum(np.abs(np.gradient(far, axis=1)) / wide * 12, 1.5), nan=1.5)
    cost += 2.2 * (1 - np.minimum(skin(ca), skin(cb)))  # a neck is alike in both, a collar never
    # Under the jaw, with some room; behind its corners as high as the ears.
    v = (marks.at[JAW] - at) @ axes.T
    jaw_way, jaw = np.arctan2(v[:, 0], v[:, 1]), np.arcsin(v[:, 2] / np.linalg.norm(v, axis=1))
    o = np.argsort(np.abs(np.abs(jaw_way) - np.pi))
    apart = lambda x: np.pi - np.abs(x)  # noqa: E731 - from straight ahead
    ahead, jaw = apart(jaw_way)[o], np.sort(jaw)
    top = np.interp(apart(way), ahead, jaw) - np.radians(9) + np.radians(34) * step(apart(way) - ahead.max(), 0, np.radians(45))
    cost += 6 * step((h - top[:, None]) / np.radians(6), 0, 1) + 1.2 * step((high[0] + np.radians(12) - h) / np.radians(12), 0, 1)
    line = high[_round(cost)]
    for _ in range(4):
        line = .25 * np.roll(line, 1) + .5 * line + .25 * np.roll(line, -1)
    j = np.clip(np.searchsorted(high, line), 0, HIGH - 1)
    rows = np.arange(AROUND)
    fa, fb = (_whole(x[rows, j]) for x in (a, b))
    log(f"cut round the neck, where the two differ by {np.median(np.abs(fa - fb)) / wide * 160:.1f} mm in the middle and {np.abs(fa - fb).max() / wide * 160:.1f} at most (on a face 16 cm wide)")
    return Cut(at, axes, line, (fa + fb) / 2), fa, fb


def _whole(row: np.ndarray) -> np.ndarray:
    """A row all round without its gaps, and without what sticks out of it."""
    from scipy.ndimage import median_filter

    ok = np.isfinite(row)
    i = np.arange(len(row))
    row = np.interp(i, i[ok], row[ok], period=len(row)) if ok.any() else np.full(len(row), .1)
    row = median_filter(row, 9, mode="wrap")
    for _ in range(3):
        row = .25 * np.roll(row, 1) + .5 * row + .25 * np.roll(row, -1)
    return row


def _round(cost: np.ndarray, steep: float = .35) -> np.ndarray:
    """The cheapest way through a table from its first row to its last that ends where it began, a step or two aside each time."""
    n, m = cost.shape
    best, way = np.inf, None
    for start in np.unique(np.argsort(cost[0])[:40:4]):
        total = np.full(m, np.inf)
        total[start] = cost[0, start]
        came = np.zeros((n, m), int)
        for i in range(1, n):
            tries = np.full((5, m), np.inf)
            for k, by in enumerate((-2, -1, 0, 1, 2)):
                a, b = max(0, by), min(m, m + by)
                tries[k, a:b] = total[a - by:b - by] + steep * abs(by)
            k = tries.argmin(0)
            came[i], total = np.arange(m) - (k - 2), tries[k, np.arange(m)] + cost[i]
        for end in range(max(0, start - 2), min(m, start + 3)):
            if total[end] < best:
                best, j, back = total[end], end, [end]
                for i in range(n - 1, 0, -1):
                    j = came[i, j]
                    back.append(j)
                way = np.array(back[::-1])
    return way


def joined(parts: list[Surface], body: Surface, marks: Marks, cut: Cut, far: np.ndarray, far_body: np.ndarray, head_bone: int, log=lambda *_: None):
    """The parts of a head over the cut and the body under it, brought together there in form and colour, the head on the body's bones. The first part is the face."""
    wide = marks.wide
    band, over = .20 * wide, .02 * wide

    def met(s: Surface, own: np.ndarray, under: float) -> tuple[Surface, np.ndarray]:
        d, _, round_ = cut.of(s.points)
        up = cut.over(s.points)
        by = 1 + (np.clip(round_(cut.far) / round_(own), .75, 1.33) - 1) * (1 - step(np.abs(up) / band)) * (d < 2.4 * wide)
        by = by - under * step(-up / over, 0, 1) * (up > -2 * over)
        return replace(s, points=cut.middle + (s.points - cut.middle) * by[:, None]), up

    whole = Near(body.points, body.faces)
    face, *others = parts
    out = []
    held = lambda s, up: {n: d * step(up / wide, 0, .13)[:, None] for n, d in s.shapes.items()}  # noqa: E731 - nothing moves where the body begins
    face, up = met(face, far, 0)
    k = step(up / wide, 0, .13)[:, None]
    face = replace(face, shapes=held(face, up), bones=whole.at(body.bones, whole(face.points, among=6)) * (1 - k))
    face.bones[:, head_bone] += k[:, 0]
    beside = Near(face.points, face.faces)
    for s in others:
        # Its bones are the body's there, and beside the face the head's alone.
        some = whole.at(body.bones, whole(s.points, among=6))
        x = np.linalg.norm(beside.at(face.points, beside(s.points)) - s.points, axis=1) / wide
        k = 1 - step(x, .02, .34)
        k = np.maximum(k, step((s.points[:, 2] - marks.at[152, 2]) / wide, .15, .6)) * step(cut.over(s.points) / wide, 0, .13)
        s = replace(s, bones=some * (1 - k)[:, None])
        s.bones[:, head_bone] += k
        up = cut.over(s.points)
        s, _ = finer(s, np.abs(up) < .06 * wide, .025 * wide)
        s, up = met(s, far, .003)
        s = replace(s, shapes=held(s, up))
        out.append(s)
    b, _ = finer(body, (np.abs(cut.over(body.points)) < .06 * wide) & (np.linalg.norm(body.points - cut.middle, axis=1) < 2.4 * wide), .025 * wide)
    b, up_b = met(b, far_body, 0)
    # Each into the other's colours, half of the way where they meet.
    ends = Near(b.points, b.faces[(np.abs(up_b) < 2 * band)[b.faces].any(1)])
    rest, starts = out[0], Near(out[0].points, out[0].faces)
    led = lambda up: .5 * (1 - step(np.abs(up) / band))  # noqa: E731
    face, *out = [led_into(s, led(cut.over(s.points)), ends, replace(b, faces=ends.faces, uv=b.uv[(np.abs(up_b) < 2 * band)[b.faces].any(1)])) for s in (face, *out)]
    b = led_into(b, led(up_b) * (np.linalg.norm(b.points - cut.middle, axis=1) < 2.4 * wide), starts, rest)
    kept = []
    for s in out:
        s, level = sliced(s, cut.over(s.points) + over)[:2]
        kept.append(s.only(level[s.faces].max(1) > 1e-12))
    level = np.where(np.linalg.norm(b.points - cut.middle, axis=1) < 2.4 * wide, -cut.over(b.points), np.where(b.points[:, 2] > marks.at[152, 2], -1.0, 1.0))
    b, level = sliced(b, level)[:2]
    return [face, *kept], b.only(level[b.faces].max(1) > 1e-12)


__all__ = ["Cut", "View", "joined", "laid_over", "neck"]
