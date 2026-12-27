"""A head set on its body: laid over the one the body came with, and the two cut along one line round the neck where they differ least."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from ..clean import groups
from ..colour import lab, looked_up, step
from ..rays import Rays, unit
from .fit import similar
from .marks import Marks
from .plain import OVAL
from .paint import led_into
from .surface import Near, Surface, View, filled, finer, mean_of, painted, sliced

JAW = [i for i in OVAL if i not in (10, 338, 297, 332, 284, 251, 389, 356, 127, 162, 21, 54, 103, 67, 109)]
AROUND, FINE = 240, .56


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

    def beside(self, x: np.ndarray, over: float) -> np.ndarray:
        """Places on the line, seen the same way as ``x``, or by so much over it."""
        _, _, round_ = self.of(x)
        v = (x - self.middle) @ self.axes.T
        far, way = round_(self.far), np.arctan2(v[:, 0], v[:, 1])
        high = round_(self.high) + over / far
        return self.middle + far[:, None] * np.stack([np.sin(way) * np.cos(high), np.cos(way) * np.cos(high), np.sin(high)], 1) @ self.axes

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
    v = (marks.at[JAW] - at) @ axes.T
    jaw_way, jaw = np.arctan2(v[:, 0], v[:, 1]), np.arcsin(v[:, 2] / np.linalg.norm(v, axis=1))
    way = np.linspace(-np.pi, np.pi, AROUND + 1)[:-1]
    high = np.arange(np.degrees(min(jaw.min(), 0)) - 26, 62, FINE) * np.pi / 180  # a head that hangs has its chin far down
    w, h = np.meshgrid(way, high, indexing="ij")
    d = (np.stack([np.sin(w) * np.cos(h), np.cos(w) * np.cos(h), np.sin(h)], -1).reshape(-1, 3)) @ axes
    out = []
    for s in (head, body):
        close = np.linalg.norm(s.points - at, axis=1) < 2.4 * wide
        faces = np.flatnonzero(close[s.faces].all(1))
        hit = Rays(s.points, s.faces[faces]).cast(at + 2.2 * wide * d, -d, 2.2 * wide)  # and no further: beyond it is the other side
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
    o = np.argsort(np.abs(np.abs(jaw_way) - np.pi))
    apart = lambda x: np.pi - np.abs(x)  # noqa: E731 - from straight ahead
    ahead, jaw = apart(jaw_way)[o], np.sort(jaw)
    top = np.interp(apart(way), ahead, jaw) - np.radians(9) + np.radians(34) * step(apart(way) - ahead.max(), 0, np.radians(45))
    cost += 25 * step((h - top[:, None]) / np.radians(6), 0, 1) + 1.2 * step((high[0] + np.radians(12) - h) / np.radians(12), 0, 1)
    cost += 3 * np.maximum(np.degrees(top[:, None] - h) / 20 - .6, 0) ** 2 * step(apart(way), np.radians(90), np.radians(55))[:, None]  # shoulders and what they wear are the body's
    x = at + np.nan_to_num(a, nan=9.0)[..., None] * d.reshape(*w.shape, 3)
    for ear in marks.at[[234, 454]]:
        cost += 6 * ((np.abs(x - ear) < (.4 * wide, .5 * wide, .3 * wide)).all(2) & (x[..., 1] > ear[1]))
    line = high[_round(cost)]
    for _ in range(4):
        line = .25 * np.roll(line, 1) + .5 * line + .25 * np.roll(line, -1)
    j = np.clip(np.searchsorted(high, line), 0, len(high) - 1)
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


def bared(body: Surface, head: Surface, marks: Marks, cut: Cut, skin, log=lambda *_: None) -> Surface:
    """The body without what its generator made up behind its head, where no picture showed it, as a pigtail that the head hasn't: it stands off a
    bare nape, in another colour than what is around it. What is under it is not known, so it is drawn flat. ``skin``: how much a colour is skin."""
    from scipy.sparse import diags
    from scipy.spatial import cKDTree

    p, wide, c = body.points, marks.wide, lab(body.colours)
    about = np.flatnonzero(np.linalg.norm(p - cut.middle, axis=1) < 4 * wide)
    about = about[(p[about] - cut.middle) @ cut.axes[1] > 0]
    near, rays, up = Near(head.points, head.faces), Rays(head.points, head.faces), cut.over(p) / wide

    def nape(x: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The head's own skin, seen the same way from the neck's middle: where it is, its colour, and whether there is any."""
        way = unit(x - cut.middle)
        hit = rays.cast(cut.middle + 3 * wide * way, -way, 3 * wide)
        found = np.maximum(hit.face, 0), np.stack([1 - hit.second - hit.third, hit.second, hit.third], 1)
        return near.at(head.points, found), near.at(head.colours, found), hit.face >= 0

    far = np.zeros(len(p))
    far[about] = np.linalg.norm(near.at(head.points, near(p[about], among=6)) - p[about], axis=1) / wide
    first = np.flatnonzero((up > .02) & (far > .10))
    if len(first) < 40:
        return body
    tone, like = np.median(c[first], 0), np.zeros(len(p), bool)
    like[about] = (np.linalg.norm((c[about] - tone) * (.5, 1, 1), axis=1) < 18) & (far[about] > .035)
    f = body.faces[like[body.faces].all(1)]
    of = groups(len(p), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel())
    hangs = lambda i: set(np.flatnonzero(np.bincount(of[i], minlength=len(p)) > 20))  # noqa: E731
    gone = like & np.isin(of, [*hangs(first[like[first]]) & hangs(like & (up < -.05))])  # from over the cut to under it
    there = p[gone & (np.abs(up) < .12) & (far > .10)]
    if not len(there) or gone.mean() > .2:
        return body
    above, below = (lab(c[ok]) for _, c, ok in (nape(cut.beside(there, by * wide)) for by in (.15, -.15)))
    if not len(above) or not len(below):
        return body
    above, below = np.median(above, 0), np.median(below, 0)
    alike = lambda a, b: np.linalg.norm((a - b) * (.5, 1, 1)) < 14  # noqa: E731
    if alike(below, tone) or alike(below, above) and skin(below) < .5:  # long hair, or cloth, that the head has as well
        return body
    mean = mean_of(body.faces, len(p))
    for _ in range(3):
        gone = mean @ gone.astype(float) > 0
    rest = ~gone & (up < .02)  # what hangs on it alone, under the cut, goes with it
    f = body.faces[rest[body.faces].all(1)]
    of = groups(len(p), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel())
    gone |= rest & (far > 0) & (np.bincount(of, minlength=len(p))[of] < 600) & np.isin(of, of[rest & (mean @ gone.astype(float) > 0)])
    piece = groups(len(p), body.faces[:, [0, 1]].ravel(), body.faces[:, [1, 2]].ravel())
    loose = np.isin(piece, np.setdiff1d(piece[gone], piece[~gone]))
    over, under = np.flatnonzero(gone & (up > -.02)), gone & (up <= -.02) & ~loose
    rim = ((mean @ under.astype(float)) > 0) & ~gone & (up < 0)
    if rim.sum() < 8 or np.median(np.linalg.norm((c[rim] - tone) * (.6, 1, 1), axis=1)) < 16:  # cloth that runs on, a hood
        return body
    log(f"{gone.sum()} points of the body, made up behind its head, are drawn flat")
    # Over the cut the nape is there; from it down to the back a film.
    at, its, ok = nape(p[over])
    p, colours, keep = p.copy(), body.colours, ~loose[body.faces].all(1)
    p[over[ok]], colours[over[ok]], under[over[~ok]] = at[ok], its[ok], ~loose[over[~ok]]
    # Its shade lies on the cloth beside it as well, and would run through the whole film.
    of = cKDTree(p[under]).query(p, distance_upper_bound=.5 * wide)[0] / wide
    round_it = (of > .25) & (of < .5) & (up < -.1) & (skin(c) < .5)
    cloth = np.median(c[round_it], 0) if round_it.any() else tone
    shaded = (of < .25) & (up <= -.02) & ~loose & ((c - cloth) @ (tone - cloth) > .12 * ((tone - cloth) ** 2).sum())
    stained = under | shaded
    alone = mean @ diags((up <= -.02).astype(float))
    alone = diags(1 / np.maximum(np.asarray(alone.sum(1)).ravel(), 1e-12)) @ alone
    beside = filled(np.c_[colours, np.ones(len(p))], stained, alone)
    k = (step(-up, .02, .14) * stained * (beside[:, 3] > .5))[:, None]
    flat = np.clip(filled(colours, stained, mean) * (1 - k) + beside[:, :3] * k, 0, 1)
    flat = painted(body, (gone | stained)[body.faces].all(1), flat)
    if "relief" in body.pictures:  # that of what is gone
        flat = painted(flat, (gone | stained)[body.faces].all(1), np.tile((.5, .5, 1), (len(p), 1)), "relief")
    return replace(flat, points=filled(p, under, mean)).only(keep)


def joined(parts: list[Surface], body: Surface, marks: Marks, cut: Cut, far: np.ndarray, far_body: np.ndarray, head_bone: int, carried, log=lambda *_: None):
    """The parts of a head over the cut and the body under it, brought together there in form and colour, the head on the body's bones. The first part is
    the face. ``carried``: what shapes do to places by the plain head's skin; at the cut both sides do that, and the body less and less below it."""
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

    def held(s: Surface, up: np.ndarray) -> dict[str, np.ndarray]:
        near, k = np.flatnonzero(up < .13 * wide), step(up / wide, 0, .13)[:, None]
        theirs, made = carried(s.points[near], list(s.shapes)), {}
        for n, d in s.shapes.items():
            made[n] = d * k
            if n in theirs:
                made[n][near] += theirs[n] * (1 - k[near])
        return made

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
    near = np.flatnonzero((up_b > -.6 * wide) & (up_b < .1 * wide) & (np.linalg.norm(b.points - cut.middle, axis=1) < 1.6 * wide))
    for n, d in carried(b.points[near], list(face.shapes)).items():
        d = d * step(up_b[near] / wide, -.6, -.02)[:, None]
        if np.abs(d).max() > .006 * wide:
            b.shapes[n] = np.zeros_like(b.points)
            b.shapes[n][near] = d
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
