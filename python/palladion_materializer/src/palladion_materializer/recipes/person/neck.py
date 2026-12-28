"""One neck for a head and a body that were made by themselves. Two meshes of one person never have the same neck, and what each wears about it differs by
more: cut along one line, collars tear. So nothing is cut through cloth. What is worn below the head is the body's, whole, up to its own edge; what a head
has, skin, hair, a hat, is the head's; and between them lies one closed skin of ours, from under the jaw to some way under the clothes. It is the head's own
neck where that shows it, goes over to the body's where a garment lies on that, and under a garment it is nowhere further out than that is."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from ..clean import groups
from ..colour import lab, looked_up, rgb, step
from ..rays import Rays, across, unit
from .marks import Marks
from .head import Skin, along
from .plain import OVAL
from .stuffs import CLOTH, HAIR, SKIN, around, told
from .surface import Near, Nothing, Surface, filled, mean_of, met, normals, outside, painted, sliced, smoothed

JAW = [i for i in OVAL if i not in (10, 338, 297, 332, 284, 251, 389, 356, 127, 162, 21, 54, 103, 67, 109)]
AROUND, HIGH = 288, 224
#: Of the face's width: how far the head's skin goes on over ours and how deep ours lies under it there; how far ours goes on under a garment.
OVER, DEEP, UNDER = .10, .016, .24
#: How much of a neck's turning what is worn about it goes along with.
FOLLOWS = .35


@dataclass
class Fan:
    """Places about a neck by the way round it, how high they lie on it and how far out. Over ``at`` one looks out level from its axis, under it from ``at``
    itself further and further down, as shoulders and a chest lie: ``high`` is then an angle, told as a length by ``size``."""

    at: np.ndarray
    axes: np.ndarray  # aside, behind, up
    size: float

    def of(self, x: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        v = (x - self.at) @ self.axes.T
        way, out, up = np.arctan2(v[:, 0], v[:, 1]), np.hypot(v[:, 0], v[:, 1]), v[:, 2]
        return way, np.where(up >= 0, up, self.size * np.arctan2(up, out)), np.where(up >= 0, out, np.hypot(out, up))

    def ray(self, way: np.ndarray, high: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        a = np.minimum(high, 0) / self.size
        d = np.stack([np.sin(way) * np.cos(a), np.cos(way) * np.cos(a), np.sin(a)], -1)
        return self.at + np.maximum(high, 0)[..., None] * self.axes[2], d @ self.axes

    def place(self, way: np.ndarray, high: np.ndarray, far: np.ndarray) -> np.ndarray:
        o, d = self.ray(way, high)
        return o + far[..., None] * d


@dataclass
class Hit:
    """What one meets first of a surface, looking out from within a neck."""

    far: np.ndarray  # nothing there: nan
    what: np.ndarray  # (..., 3), how surely it is clothes, skin, hair
    colour: np.ndarray  # (..., 3), Lab
    folds: np.ndarray  # how much further out the outermost skin lies than the first
    worn: np.ndarray  # and whether clothes lie further out there
    off: np.ndarray  # how much further out the last skin of all lies, as an ear does

    def is_(self, k: int, sure: float = .5) -> np.ndarray:
        return np.isfinite(self.far) & (self.what[..., k] > sure)


def looked(s: Surface, rays: Rays, what: np.ndarray, fan: Fan, way: np.ndarray, high: np.ndarray, most: float) -> Hit:
    """``most``: how far one looks. Of skin in folds it is the outermost one that shows."""
    o, d = fan.ray(way.ravel(), high.ravel())

    def told(hit):
        f = np.maximum(hit.face, 0)
        share = np.stack([1 - hit.second - hit.third, hit.second, hit.third], 1)[..., None]
        return hit.face >= 0, (what[s.faces[f]] * share).sum(1), lab(looked_up(s.pictures["colour"], (s.uv[f] * share).sum(1)) / 255)

    first = rays.cast(o, d, most)
    on, w, c = told(first)
    far, deep = np.where(on, first.far, np.nan), .04 * most
    some = np.flatnonzero(on & (w[:, SKIN] > .6))
    back = rays.cast(o[some] + (far[some] + deep)[:, None] * d[some], -d[some], deep * .98)
    ok, w2, c2 = told(back)
    ok &= w2[:, SKIN] > .6
    folds = np.zeros(len(far))
    folds[some[ok]] = np.maximum(deep - back.far[ok], 0)
    far[some[ok]], w[some[ok]], c[some[ok]] = far[some[ok]] + deep - back.far[ok], w2[ok], c2[ok]
    # A mesh goes on under its own clothes with whatever closes it: that is no neck to go by.
    over = rays.cast(o + most * d, -d, most)
    ok, w2, _ = told(over)
    worn = ok & (w2[:, CLOTH] > .5) & (most - over.far > np.nan_to_num(far, nan=0) + 1e-4 * most)
    off = np.where(ok & on & (w2[:, SKIN] > .6), most - over.far - np.where(on, first.far, 0), 0)
    return Hit(far.reshape(way.shape), w.reshape(*way.shape, 3), c.reshape(*way.shape, 3), folds.reshape(way.shape), worn.reshape(way.shape), off.reshape(way.shape))


def settled(s: Surface, what: np.ndarray, chin: np.ndarray, wide: float) -> np.ndarray:
    """What points are, with cloth only where it hangs together with what is worn below, and hair where it hangs from a head: a bun taken for a coat is hair,
    and a collar's inner side, which no picture shows, no hair."""
    what = what.copy()

    def pieces(k: int, hold: np.ndarray, least: int) -> np.ndarray:
        its = (what.argmax(1) == k) & (what.sum(1) > 0)
        f = s.faces[its[s.faces].all(1)]
        of = groups(len(s.points), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel())
        many, held = np.bincount(of[its], minlength=len(of)), np.bincount(of[its & hold], minlength=len(of))
        return its & ~((held > 0) & (many > least))[of]

    up = s.points[:, 2] - chin[2]
    what[pieces(CLOTH, up < -.35 * wide, 200)] = np.eye(3)[HAIR]
    low = pieces(HAIR, up > .25 * wide, 20)
    what[low] = np.eye(3)[CLOTH]
    return what


def fan_of(marks: Marks, body: Surface, what: np.ndarray, joint: np.ndarray) -> Fan:
    """About the middle of the neck where its clothes begin, up to between the ears."""
    wide, top = marks.wide, marks.at[[234, 454]].mean(0)
    e = np.concatenate([body.faces[:, [i, (i + 1) % 3]] for i in range(3)])
    k = what.argmax(1)
    e = e[(what[e].sum(2) > 0).all(1) & (k[e[:, 0]] == CLOTH) & (k[e[:, 1]] == SKIN)]
    rim = (body.points[e[:, 0]] + body.points[e[:, 1]]) / 2
    rim = rim[np.linalg.norm(rim - marks.at[152], axis=1) < 1.1 * wide]
    at = joint.copy()
    if len(rim) > 60:
        at[2] = np.clip(np.median(rim[:, 2]), joint[2] - .5 * wide, marks.at[152, 2])
    rays = Rays(body.points, body.faces)
    for _ in range(4):  # in the middle of what is about it
        axis = unit(top - at)
        aside = unit(np.array([1.0, 0, 0]) - axis[0] * axis)
        fan = Fan(at, np.stack([aside, np.cross(axis, aside), axis]), .3 * wide)
        way = np.linspace(-np.pi, np.pi, 65)[:-1]
        o, d = fan.ray(way, np.zeros(64))
        far = np.minimum(rays.cast(o, d).far, .8 * wide)
        at = at + .8 * (far[:, None] * d).mean(0) * 2
    return Fan(at, fan.axes, float(np.clip(np.median(far), .16 * wide, .5 * wide)))


def _spread(known: np.ndarray, *, cell: tuple[float, float]) -> np.ndarray:
    """How far each place of the grid, which goes round, is from those that are ``known``."""
    from scipy.ndimage import distance_transform_edt

    if not known.any():
        return np.full(known.shape, 1e3)
    n = len(known)
    return distance_transform_edt(~np.concatenate([known, known, known]), sampling=cell)[n:2 * n]


def _quiet(h: Hit, high: np.ndarray, most: np.ndarray, least: np.ndarray, wide: float, cell: tuple[float, float]) -> np.ndarray:
    """The height all round at which the head's skin ends: no higher than ``most``, no lower than ``least`` where that is lower, and through skin that is flat
    there, for in a fold or under a flap the end would show."""
    far = np.nan_to_num(h.far, nan=0)
    steep = np.abs(np.gradient(far, axis=1)) / cell[1] + .5 * np.abs(np.gradient(far, axis=0)) / cell[0]
    cost = 30 * h.folds / wide + np.minimum(steep, 3) + 4 * (~h.is_(SKIN, .6) | h.worn)
    cost = _blurred(cost, 2.0) + 1.8 * np.abs(high[None] - most[:, None]) / wide
    cost = cost + 50 * (high[None] > most[:, None] + 1e-9) + 50 * (high[None] < np.minimum(least, most - .01 * wide)[:, None])
    n, m = cost.shape
    best, way = np.inf, np.searchsorted(high, most).clip(0, m - 1)
    for start in np.unique(np.argsort(cost[0])[:24:4]):  # the cheapest way round that ends where it began
        total, came = np.full(m, np.inf), np.zeros((n, m), int)
        total[start] = cost[0, start]
        for i in range(1, n + 1):
            tries = np.stack([np.concatenate([np.full(max(k, 0), np.inf), total[max(-k, 0):m - max(k, 0)], np.full(max(-k, 0), np.inf)]) + .5 * abs(k) for k in (-2, -1, 0, 1, 2)])
            k = tries.argmin(0)
            if i < n:
                came[i], total = np.arange(m) - (k - 2), tries[k, np.arange(m)] + cost[i]
            else:
                end, total = np.arange(m) - (k - 2), tries[k, np.arange(m)]
        if total[start] < best:
            best, j, back = total[start], end[start], []
            for i in range(n - 1, -1, -1):
                back.append(j)
                j = came[i, j]
            way = np.array(back[::-1])
    from scipy.ndimage import gaussian_filter1d

    return gaussian_filter1d(high[way], .06 * wide / cell[0], mode="wrap")


@dataclass
class Neck:
    fan: Fan
    way: np.ndarray
    high: np.ndarray
    far: np.ndarray  # (AROUND, HIGH): how far out our skin lies
    keep: np.ndarray  # and where there is any of it
    line: np.ndarray  # (AROUND,): how high the head's own skin ends, under the jaw
    cloth: np.ndarray  # how far out the clothes lie, nan where there are none
    top: np.ndarray  # (AROUND,): how high they come
    into: np.ndarray  # how far under them each place is
    hood: np.ndarray | None = None  # (AROUND,): 1 where what is worn there is over the head, and not about the neck

    def at(self, values: np.ndarray, way: np.ndarray, high: np.ndarray) -> np.ndarray:
        """Values of the grid at places by their way round and height."""
        from scipy.ndimage import map_coordinates

        i = (way + np.pi) / (2 * np.pi) * AROUND
        if values.ndim == 1:
            return map_coordinates(values, [i], order=1, mode="grid-wrap")
        j = (high - self.high[0]) / (self.high[1] - self.high[0])
        v = np.concatenate([values, values[:1]])
        return map_coordinates(v, [i % AROUND, j], order=1, mode="nearest")

    def over(self, x: np.ndarray) -> np.ndarray:
        """How far over the end of the head's own skin places are."""
        way, high, _ = self.fan.of(x)
        return high - self.at(self.line, way, high)


def _under_ears(h: Hit, fan: Fan, marks: Marks, way: np.ndarray, high: np.ndarray, wide: float) -> np.ndarray:
    """How high the neck may reach each way round, for an ear is the head's down to its lobe."""
    out = np.full(len(way), np.inf)
    for a, up, _ in zip(*fan.of(marks.at[[234, 454]])):
        aside = np.abs((way - a + np.pi) % (2 * np.pi) - np.pi)
        its = (h.off > .03 * wide) & (aside < np.radians(45))[:, None] & (high > up - .7 * wide) & (high < up + .1 * wide)
        its &= its.sum(1, keepdims=True) > 4
        steep = np.gradient(np.nan_to_num(h.far, nan=0) + h.off, axis=1) / (high[1] - high[0]) > .7
        for i in np.flatnonzero(its.any(1)):
            # Where it hangs on the head nothing is behind it, and it ends in a step: the first one from there down.
            low = k = int(np.argmax(its[i]))
            while k > 0 and high[k] > high[low] - .35 * wide:
                k -= 1
                if steep[i, k]:
                    while k > 0 and steep[i, k - 1]:
                        k -= 1
                    low = k
                    break
            # And beside it, further up the further from it.
            out = np.minimum(out, high[low] - .04 * wide + wide * np.maximum(np.abs((way - way[i] + np.pi) % (2 * np.pi) - np.pi) - np.radians(6), 0) / np.radians(45))
    return out


def _skull(h: Hit, high: np.ndarray, ears: float, wide: float) -> np.ndarray:
    """How high a neck goes on each way round: where it widens the skull begins, which is the head's, whole, and turns with it. A neck as wide as its head
    ends some way below the ears (``ears``: how high those are)."""
    from scipy.ndimage import gaussian_filter1d, median_filter, minimum_filter1d

    far = np.where(np.isfinite(h.far), h.far, 9 * wide)
    far = median_filter(np.concatenate([far[-9:], far, far[:9]]), (9, 5), mode="nearest")[9:-9]  # it goes round
    least = np.minimum.accumulate(far, 1)
    # Less than .2 is no neck: there its axis runs beside the head's own, and what one measures from it says nothing.
    wider = (far < 9 * wide) & (least > .2 * wide) & (far > np.maximum(1.3 * least, least + .1 * wide)) & (high > ears - wide)
    out = np.minimum(np.where(wider.any(1), high[wider.argmax(1)] - .03 * wide, np.inf), ears - .25 * wide)
    # Though no lower than the head has a skin that the neck can reach up under.
    has = far < 9 * wide
    out = np.maximum(minimum_filter1d(out, 9, mode="wrap"), np.where(has.any(1), high[has.argmax(1)], -np.inf) + .12 * wide)
    return gaussian_filter1d(out, 4, mode="wrap")


def _under_hair(far: np.ndarray, hair: np.ndarray, way: np.ndarray, wide: float, cell: tuple[float, float]) -> np.ndarray:
    """How far out a neck may lie under hair; under a beard, which goes with the head and stands far out, so far in that it turns free of it."""
    from scipy.ndimage import minimum_filter

    free = minimum_filter(np.where(hair, far, 9.0), (2 * round(AROUND * 35 / 360) + 1, 1), mode=("wrap", "nearest"))
    k = step(_spread(~hair, cell=cell) / wide, 0, .12) * step(np.abs(way), np.radians(80), np.radians(110))
    return np.where(hair, far * (1 - k) + free * k - (.006 + .10 * k) * wide, np.inf)


def made(fan: Fan, marks: Marks, head: Surface, of_head: np.ndarray, body: Surface, of_body: np.ndarray, edge: np.ndarray | None, log=lambda *_: None):
    """The neck, and what one sees of head and body from within it. ``edge``: places on the lower edge of the face that acts, over which the head's own
    skin goes on."""
    wide = marks.wide
    way_ = np.linspace(-np.pi, np.pi, AROUND + 1)[:-1]
    a, b, _ = fan.of(marks.at[JAW])
    if edge is not None and len(edge):
        a2, b2, _ = fan.of(edge)
        a, b = np.r_[a, a2], np.r_[b, b2]
    ahead = np.pi - np.abs(a)  # 0 straight before it
    o = np.argsort(ahead)
    low = np.minimum.accumulate(b[o][::-1])[::-1]  # nowhere over what lies further to the ear
    face = np.interp(np.pi - np.abs(way_), ahead[o], low)
    high_ = np.linspace(-fan.size * np.radians(76), max(face.max(), 0) + .40 * wide, HIGH)
    way, high = np.meshgrid(way_, high_, indexing="ij")
    cell = 2 * np.pi * fan.size / AROUND, high_[1] - high_[0]
    seen = [looked(s, Rays(s.points, s.faces), w, fan, way, high, 2.2 * wide) for s, w in ((head, of_head), (body, of_body))]
    h, b = seen
    inward = lambda ok, by: ok & (_spread(~ok, cell=cell) > by * wide)  # noqa: E731
    top = np.where(b.is_(CLOTH), high, -np.inf).max(1)
    # What is worn as high as this is over the head, not about its neck, and one sees into it. From within one meets the body's own head before it.
    hood = np.where(b.is_(CLOTH) | b.worn, high, -np.inf).max(1) > face + .35 * wide
    shows = h.is_(SKIN, .6) & ~(h.worn & ~hood[:, None])
    skin_h, skin_b, cloth = inward(shows, .02), inward(b.is_(SKIN, .6), .012), b.is_(CLOTH)
    within = step(_spread(~shows, cell=cell) / wide, .03, .14)  # beside its own clothes the head's neck counts less and less
    # Where the head's own skin ends: under the jaw, and over all that is worn, or it would come through that.
    worn = np.where(hood, -np.inf, top)
    straight = 1 - step(np.pi - np.abs(way_), ahead.max(), ahead.max() + np.radians(25))
    ends = np.maximum(face - .05 * wide, np.minimum(worn + .05 * wide, face - .015 * wide + (1 - straight) * wide))
    ends = np.minimum(ends, np.maximum(_under_ears(h, fan, marks, way_, high_, wide), worn + .05 * wide))
    ends = np.minimum(ends, np.maximum(_skull(h, high_, np.median(fan.of(marks.at[[234, 454]])[1]), wide) + straight * 9 * wide, worn + .05 * wide))
    line = _quiet(h, high_, np.minimum(ends, high_[-1] - .16 * wide), np.minimum(np.maximum(worn + .05 * wide, ends - .30 * wide), ends), wide, cell)
    own = inward(shows, .004) & (high > line[:, None])  # there the head's own skin stays
    deep = _spread(~own, cell=cell) / wide
    dip = DEEP * wide * step(deep, .004, OVER)
    into = _spread(~cloth, cell=cell) / wide  # how far under a garment
    # -- what it is to be like
    n, number = way.size, np.arange(way.size).reshape(way.shape)
    aim, sure = np.zeros(way.shape), np.zeros(way.shape)
    put = lambda ok, to, much: (np.copyto(aim, to, where=ok & (much > sure)), np.maximum(sure, np.where(ok, much, 0), out=sure))  # noqa: E731
    put(own, h.far - dip, 30.0 * np.ones_like(aim))
    beside = _spread(cloth, cell=cell) / wide
    put(skin_b & ~own, b.far, 6 * (1 - step(beside, .05, .16)) * step(line[:, None] - high, .06 * wide, .30 * wide))
    bottom = (b.is_(SKIN, .6)) & (high < high_[0] + .04 * wide)
    put(bottom, b.far, 30.0 * np.ones_like(aim))
    # Under what is worn it is as smooth as skin, however that is folded.
    from scipy.ndimage import gaussian_filter1d, minimum_filter

    worn = np.where(cloth, b.far, 9.0)
    worn = _blurred(minimum_filter(worn, (2 * int(.03 * wide / cell[0]) + 1, 2 * int(.03 * wide / cell[1]) + 1), mode=("wrap", "nearest")).clip(0, 2.5 * wide), .02 * wide / cell[0])
    k = step(into, .0, .06)
    most = np.where(cloth, b.far * (1 - k) + np.minimum(worn, b.far) * k - .035 * wide * step(into, 0, .14), np.inf)
    # And as round as a neck that turns in it has to be.
    free = np.where(cloth, b.far, 9.0)
    free = minimum_filter(free, (2 * round(AROUND * 35 / 360) + 1, 1), mode=("wrap", "nearest")) - .02 * wide
    k = step(into, .02, .12) * step(high - line[:, None], -.45 * wide, -.25 * wide)
    most = np.where(cloth, most * (1 - k) + np.minimum(most, free) * k, most)
    hair = h.is_(HAIR) & ~h.worn & (high < line[:, None] + .1 * wide)
    most = np.where(hair, np.minimum(most, _under_hair(h.far, hair, way, wide, cell)), most)
    put(cloth & (into > .05), np.where(np.isfinite(most), most, 0), .03 * np.ones_like(aim))
    rows, cols, vals, right, count = [], [], [], [], 0

    def rather(i, j, by, much):
        nonlocal count
        k = np.arange(count, count + len(i))
        rows.extend([k, k]), cols.extend([i, j]), vals.extend([-much, much]), right.append(by * much)
        count += len(i)

    for axis, much in ((0, cell[1] / cell[0]), (1, cell[0] / cell[1])):
        i, j = (number, np.roll(number, -1, 0)) if axis == 0 else (number[:, :-1], number[:, 1:])
        i, j = i.ravel(), j.ravel()
        by, w = np.zeros(len(i)), np.full(len(i), .02)
        for ok, far, k in ((cloth, b.far, .15), (skin_b, b.far, 1.0), (skin_h, h.far, 1.0)):
            both = ok.ravel()[i] & ok.ravel()[j]
            d = far.ravel()[j] - far.ravel()[i]
            both &= np.abs(np.nan_to_num(d, nan=9)) < 2.5 * cell[axis]  # no step from one fold onto another
            share = within.ravel()[i] if ok is skin_h else 1.0
            share = np.where(w > .5, share, np.maximum(share, .2))
            by, w = np.where(both, by + (d - by) * share, by), np.where(both, np.maximum(k * share, w), w)
        rather(i, j, by, np.sqrt(w * much))
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.linalg import splu

    m = coo_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), (count, n)).tocsr()
    q, t = (m.T @ m).tocsc(), m.T @ np.concatenate(right)
    w, to = sure.ravel().copy(), aim.ravel().copy()
    for _ in range(8):
        far = splu((q + diags(w + 1e-7)).tocsc()).solve(t + w * to)
        bad = far > most.ravel() + 1e-5
        if not bad.any():
            break
        w, to = np.where(bad, 30.0, w), np.where(bad, most.ravel(), to)
    far = np.maximum(np.minimum(far, most.ravel()), .05 * wide).reshape(way.shape)
    beside = step(np.minimum(beside, into), .0, .06)  # along the edge of a garment it would show the grid's steps
    far = far * beside + _blurred(far, .02 * wide / cell[0]) * (1 - beside)
    # All round it goes on under what is worn, some way below what shows, and up under the head's own skin.
    bare = ~cloth & (deep < .03) & (high < line[:, None] + .13 * wide)
    lowest = np.where(bare, high, np.inf).min(1)
    lowest = np.where(np.isfinite(lowest), lowest, line)
    lowest = np.min([np.roll(lowest, k) + .5 * abs(k) * cell[0] for k in range(-60, 61)], 0) - UNDER * wide
    keep = (high > lowest[:, None]) & (deep < OVER) & (high < line[:, None] + .14 * wide)
    log(f"a neck of ours from the jaw to {-high_[0] / fan.size * 57.3:.0f} degrees under the collar: {skin_h[bare].mean():.0%} of what shows is as the head has it, {(skin_b & ~skin_h)[bare].mean():.0%} as the body")
    has = np.isfinite(top) & ~(b.is_(HAIR) & (high < np.where(np.isfinite(top), top, 9)[:, None] + .25 * wide) & (high > np.where(np.isfinite(top), top, 9)[:, None])).any(1)
    has = has if has.sum() > 8 else np.isfinite(top)
    rim = np.interp(way_, way_[has], top[has], period=2 * np.pi) if has.any() else np.zeros(AROUND)
    return Neck(fan, way_, high_, far, keep, line, np.where(cloth, b.far, np.nan), gaussian_filter1d(rim, 6, mode="wrap"), into * wide, gaussian_filter1d(hood * 1.0, 4, mode="wrap")), h, b


def surface(neck: Neck, wide: float) -> Surface:
    """Our skin as a mesh, laid out as its grid."""
    n, m = neck.far.shape
    way, high = np.meshgrid(neck.way, neck.high, indexing="ij")
    x = neck.fan.place(way, high, neck.far).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(n), np.arange(m - 1), indexing="ij")
    i, j = i.ravel(), j.ravel()
    k = (i + 1) % n
    a, b, c, d = i * m + j, k * m + j, k * m + j + 1, i * m + j + 1
    u = lambda i, j: np.stack([(i + .5) / (n + 1), 1 - (j + .5) / m], -1)  # noqa: E731
    f = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])
    uv = np.concatenate([np.stack([u(i, j), u(i + 1, j), u(i + 1, j + 1)], 1), np.stack([u(i, j), u(i + 1, j + 1), u(i, j + 1)], 1)])
    p = x[f]
    if ((np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]) * (p.mean(1) - neck.fan.at)).sum(1) > 0).mean() < .5:
        f, uv = f[:, ::-1], uv[:, ::-1]
    s = Surface(x, f, uv)
    return s.only(neck.keep.reshape(-1)[f].all(1))


def _blurred(v: np.ndarray, far: float) -> np.ndarray:
    """A picture that goes round from its last row to its first, softened by so many points; the wider, the coarser it is looked at."""
    from scipy.ndimage import gaussian_filter, map_coordinates

    v = v.astype("f4")
    k = min(max(int(far / 4), 1), min(v.shape[:2]) // 8)
    if k > 1:
        n, m = v.shape[0] // k * k, v.shape[1] // k * k
        small = v[:n, :m].reshape(n // k, k, m // k, k, *v.shape[2:]).mean((1, 3))
    else:
        small = v
    soft = lambda a: gaussian_filter(a, far / k, mode=("wrap", "nearest"))  # noqa: E731
    small = soft(small) if small.ndim == 2 else np.stack([soft(small[..., i]) for i in range(small.shape[2])], -1)
    if k == 1:
        return small
    i, j = ((np.arange(s) + .5) / k - .5 for s in v.shape[:2])
    small = np.concatenate([small[-1:], small, small[:1]])
    at = np.meshgrid(i + 1, j, indexing="ij")
    up = lambda a: map_coordinates(a, at, order=1, mode="nearest")  # noqa: E731
    return up(small) if small.ndim == 2 else np.stack([up(small[..., i]) for i in range(small.shape[2])], -1)


def _pushed(c: np.ndarray, ok: np.ndarray) -> np.ndarray:
    """Colours, of a picture that goes round, where they are known; elsewhere those of what is near."""
    out, w = np.where(ok[..., None], c, 0), ok * 1.0
    got, have = out.copy(), w.copy()
    for s in (1.5, 3, 6, 12, 25, 50, 110, 240):
        k, v = _blurred(w, s), _blurred(out, s)
        new = (have < .5) & (k > 2e-3)
        got[new], have[new] = v[new] / k[new][:, None], 1
        if (have > .5).all():
            break
    if (have < .5).any():
        got[have < .5] = np.median(c[ok], 0) if ok.any() else (65, 12, 14)  # of skin
    return got


def colour(neck: Neck, head: Surface, of_head: np.ndarray, body: Surface, of_body: np.ndarray, wide: float, tone, size: int = 2048) -> np.ndarray:
    """The picture of our skin: the head's where that shows it, and further down the body's led to it. ``tone``: how much a colour is one of its skin's."""
    from scipy.ndimage import map_coordinates

    n, m = neck.far.shape
    tall = int(np.clip(size * (neck.high[-1] - neck.high[0]) / (2 * np.pi * neck.fan.size), 256, 4096))
    way = -np.pi + (np.arange(size) + .5) / size * 2 * np.pi
    high = neck.high[-1] + (neck.high[0] - neck.high[-1]) * (np.arange(tall) + .5) / tall
    way, high = np.meshgrid(way, high, indexing="ij")
    cell = 2 * np.pi * neck.fan.size / size, abs(high[0, 1] - high[0, 0])
    h, b = (looked(s, Rays(s.points, s.faces), w, neck.fan, way, high, 2.2 * wide) for s, w in ((head, of_head), (body, of_body)))
    inward = lambda ok: _spread(~ok, cell=cell) / wide  # noqa: E731
    oks = []
    for x in (h, b):  # skin, and as skin is about it: near a border a mesh wears some of what is on the other side
        ok = x.is_(SKIN, .6) & ~x.worn & (tone(x.colour) > .3)
        s = .05 * wide / cell[0]
        sure = (ok & (inward(ok) > .03))[..., None] * 1.0
        k = _blurred(sure, s)
        mean = _blurred(sure * x.colour, s) / np.maximum(k, 1e-6)
        ok &= (np.linalg.norm((x.colour - mean) * (.6, 1, 1), axis=-1) < 11) | (k[..., 0] < 1e-3)
        oks.append(ok & (inward(ok) > .006))
    ok_h, ok_b = oks
    both, s = (ok_h & ok_b)[..., None] * 1.0, .12 * wide / cell[0]
    off = np.zeros_like(h.colour)
    if ok_h.any() and ok_b.any():
        low = ok_h & (high < neck.at(neck.line, way.ravel(), high.ravel()).reshape(way.shape) + .1 * wide)
        rough = np.median(h.colour[low if low.sum() > 500 else ok_h], 0) - np.median(b.colour[ok_b], 0)
        k = _blurred(both, s)
        off = (_blurred(both * (h.colour - b.colour), s) + .02 * rough) / (k + .02)
    a = step(inward(ok_h), .0, .05)[..., None]
    c = np.where(ok_h[..., None], h.colour, 0) * a + np.where(ok_b[..., None], b.colour + off, np.where(ok_h[..., None], h.colour, 0)) * (1 - a)
    c = _pushed(c, ok_h | ok_b)
    im = (np.clip(rgb(c.reshape(-1, 3)).reshape(c.shape), 0, 1) * 255).astype("f4").transpose(1, 0, 2)
    # As the grid is laid out: its first column comes again at the end.
    im = np.concatenate([im[:, -2:], im, im[:, :2]], 1)
    aside = (((np.arange(size) + .5) / size * (n + 1) - .5) % n) / n * size + 1.5
    down = (neck.high[-1] - neck.high[0] - (neck.high[1] - neck.high[0]) * ((1 - (np.arange(tall) + .5) / tall) * m - .5)) / (neck.high[-1] - neck.high[0]) * tall - .5
    y, x = np.meshgrid(down, aside, indexing="ij")
    return np.stack([map_coordinates(im[..., k], [y, x], order=1, mode="nearest") for k in range(3)], -1).round().clip(0, 255).astype("u1")


def of_head(rest: Surface, what: np.ndarray, neck: Neck, seen: Hit, wide: float) -> tuple[Surface, np.ndarray]:
    """What stays of the generated head: no clothes, and of its skin what lies over the neck's line or, as the lobe of an ear, stands off the neck.
    ``seen``: the head from within the neck. Also how much each point is hair."""
    way, high, far = neck.fan.of(rest.points)
    mean = mean_of(rest.faces, len(rest.points))
    over = high - neck.at(neck.line, way, high)
    cloth = np.minimum(what[:, CLOTH] - .4, 1.5 * (what[:, CLOTH] - what[:, HAIR]))
    # Over the neck's end nothing lies under what is cut away: a bald skull that is half taken for a cap stays, and in a hood goes what may be of that.
    bare = (over > 0) & ((neck.at(neck.hood, way, high) < .5) if neck.hood is not None else True)
    cloth = smoothed(np.where(bare, np.minimum(cloth, 1.5 * (what[:, CLOTH] - what[:, SKIN])), cloth), mean, 2)
    even = (cloth > 0) * 1.0
    for _ in range(2):
        even = smoothed((even > .5) * 1.0, mean, 30)
    # In a hood, over the neck's end, skin has an even edge, and not the lip that a mesh has between the two. At a collar the neck waits for all of it.
    k = (1 - step(smoothed(what[:, HAIR], mean, 4), .1, .3)) * step(over / wide, -.02, .06)
    k = k * (step(neck.at(neck.hood, way, high), .3, .7) if neck.hood is not None else 0)
    cloth = cloth * (1 - k) + (even - .12) * k
    skin = np.where(what[:, SKIN] > what[:, HAIR], np.minimum(-over / (.04 * wide), 1 - (far - neck.at(np.nan_to_num(seen.far, nan=9.0), way, high)) / (.03 * wide)), -1.0)
    level = np.maximum(4 * cloth, np.clip(skin, -1, 1))
    over = np.where(what[:, HAIR] <= what[:, SKIN], over, wide)
    hair = smoothed(np.clip(what[:, HAIR] / np.maximum(what[:, HAIR] + what[:, SKIN], 1e-9), 0, 1), mean, 6)
    s, level, over, hair = sliced(rest, level, over, hair)
    s, over, hair = s.only(level[s.faces].min(1) < -1e-12, over, hair)
    if len(s.faces):
        of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())
        many, up = np.bincount(of[s.faces[:, 0]], minlength=of.max() + 1), np.bincount(of, over > .03 * wide)
        s, hair = s.only((many[of[s.faces[:, 0]]] > 150) & (up[of[s.faces[:, 0]]] > 20), hair)
    if not len(s.faces):
        raise Nothing("of the head that was made from near nothing but clothes is left beside its face")
    return s, hair


def unstained(s: Surface, what: np.ndarray, marks: Marks, wide: float) -> Surface:
    """Skin without what a garment beside it has left on it: in the crease where the two meet a mesh wears the colours of both."""
    from scipy.spatial import cKDTree

    cloth = np.flatnonzero(what[:, CLOTH] > .8)
    if len(cloth) < 100:
        return s
    c, tree = lab(s.colours), cKDTree(s.points[cloth])
    beside = (what[:, SKIN] > .5) & (tree.query(s.points, distance_upper_bound=.25 * wide)[0] < np.inf)
    bare = (what[:, SKIN] > .8) & ~beside & (np.linalg.norm(s.points - marks.at[152], axis=1) < .8 * wide)
    if not beside.any() or bare.sum() < 100:
        return s
    tone = np.median(c[bare], 0)
    its = np.median(c[cloth[tree.query(s.points[beside], 1)[1]]], 0)
    way = (its - tone) * (0, 1, 1)
    if np.linalg.norm(way) < 20:  # what is worn is of the skin's own colour
        return s
    k = ((c - tone) * (0, 1, 1)) @ way / (way @ way)  # how far a colour goes from the skin's to the garment's
    mean = mean_of(s.faces, len(s.points))
    odd = beside & (smoothed((k > .22) * 1.0, mean, 3) > .2)
    if not odd.any():
        return s
    among = mean_of(s.faces[(what[:, SKIN] > .5)[s.faces].all(1)], len(s.points))  # as the skin beside it, not as the cloth
    got = filled(np.c_[c, np.ones(len(c))], odd, among)  # a piece that hangs together with no clean skin gets the face's tone
    got = np.where(got[:, 3:] > .5, got[:, :3] / np.maximum(got[:, 3:], .5), tone)
    return painted(s, odd[s.faces].any(1), np.clip(rgb(np.where(odd[:, None], got, c)), 0, 1))


def everywhere(body: Surface, shows: Surface, what: np.ndarray) -> np.ndarray:
    """What the points of ``body`` are where that is known of those that are seen: in a crease, where a garment touches the neck, as beside it."""
    from scipy.spatial import cKDTree

    far, i = cKDTree(shows.points).query(body.points, distance_upper_bound=1e-7)
    known = np.isfinite(far)
    out = np.zeros((len(body.points), 3))
    out[known] = what[i[known]]
    known &= out.sum(1) > 0
    return filled(out, ~known, mean_of(body.faces, len(body.points)))


def flat(body: Surface, what: np.ndarray, neck: Neck, head: Surface, of_head: np.ndarray, wide: float, near: np.ndarray, log=lambda *_: None) -> tuple[Surface, np.ndarray, np.ndarray]:
    """The body with the hair that lies on what it wears drawn flat, for the head brings its own and what is under it isn't known: a film from cloth to
    cloth, and of the cloth's colours. So also with what a body has at the back that its head hasn't, a pigtail that its generator made up where no picture
    showed it. Only where the head's own hair hangs on over the end of its mesh, the body's goes on under it. Also what the points are then, and which lie
    on the film's open edge."""
    from scipy.spatial import cKDTree

    way, high, far = neck.fan.of(body.points)
    ends, colours, mean = head.points[:, 2].min(), body.colours, mean_of(body.faces, len(body.points))
    behind = near & (np.abs(way) < np.radians(110)) & (far < 2.2 * wide)
    hair, front = near & (what.argmax(1) == HAIR), near & (np.abs(way) > np.radians(130)) & (what[:, SKIN] > .8)
    k = np.flatnonzero(behind & (what[:, CLOTH] < .5) & (body.points[:, 2] > ends + .1 * wide))
    f = head.faces[(of_head[:, CLOTH] < .5)[head.faces].all(1)]
    if len(k) and len(f):
        own, tone = Near(head.points, f), np.median(lab(colours)[front], 0) if front.sum() > 50 else np.zeros(3)
        off = np.linalg.norm(own.at(head.points, own(body.points[k], among=6)) - body.points[k], axis=1) / wide
        other = np.linalg.norm((lab(colours)[k] - tone) * (.5, 1, 1), axis=1) > 9
        up = np.zeros(len(body.points))
        up[k] = (off > .18) | (off > .08) & other
        made = behind & (smoothed(up, mean, 20) > .4) & (what[:, CLOTH] < .6)
        f = body.faces[(near & (what[:, CLOTH] < .5))[body.faces].all(1)]
        of = groups(len(body.points), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel())
        over = high > neck.at(neck.top, way, high)  # a piece of which most is made up is so to its end
        many = np.bincount(of[made & ~over], minlength=len(of)) / np.maximum(np.bincount(of[near & ~over], minlength=len(of)), 1)
        hair |= made | near & ~over & (many[of] > .5) & (np.bincount(of, minlength=len(of))[of] > 30)
    low = hair & (high < neck.at(neck.top, way, high))
    f = body.faces[hair[body.faces].all(1)]
    of = groups(len(body.points), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel())
    tail, stays = hair & (body.points[:, 2] < ends + .3 * wide), np.zeros(len(body.points), bool)
    its = head.points[(of_head.argmax(1) == HAIR) & (head.points[:, 2] < ends + .4 * wide)]
    if tail.any() and len(its):
        tail[tail] = cKDTree(its).query(body.points[tail])[0] < .3 * wide
        stays = hair & np.isin(of, np.flatnonzero(np.bincount(of[tail], minlength=len(of)) > 60)) & (body.points[:, 2] < ends + .35 * wide)
    what = what.copy()
    what[stays] = np.eye(3)[CLOTH]
    low &= ~stays
    none = np.zeros(len(body.points), bool)
    if low.sum() < 30:
        return body, what, none
    # With its border, which is half of the one and half of the other.
    low |= behind & (what[:, CLOTH] < .5) & ~stays & (high < neck.at(neck.top, way, high)) & (cKDTree(body.points[low]).query(body.points, distance_upper_bound=.07 * wide)[0] < .07 * wide)
    log(f"{low.sum()} points of the body's own hair, which lies on its clothes, are drawn flat, {stays.sum()} go on under the head's")
    gone = near & ~low & ~stays & (what[:, CLOTH] < .5)
    keep = ~(gone[body.faces].any(1) & low[body.faces].any(1))
    among = mean_of(body.faces[~gone[body.faces].any(1)], len(body.points))
    stained = low | (near & ~gone & ~stays & (cKDTree(body.points[low]).query(body.points, distance_upper_bound=.06 * wide)[0] < .05 * wide))
    s = painted(body, stained[body.faces].any(1), np.clip(filled(colours, stained, among), 0, 1))
    if "relief" in body.pictures:
        s = painted(s, low[body.faces].any(1), np.tile((.5, .5, 1), (len(low), 1)), "relief")
    what[low], what[gone] = np.eye(3)[CLOTH], what[gone] * (0, 1, 1)
    edge = none.copy()
    edge[body.faces[~keep]] = True
    return replace(s, points=filled(body.points, low, among)).only(keep, what, edge & low)


def laying(whole: Surface, what: np.ndarray, body: Surface, of_body: np.ndarray, chin: np.ndarray, wide: float, log=lambda *_: None):
    """What moves a head's hair so that it lies on the body as it lies on the clothes that its own mesh, ``whole``, wears: it takes a surface and how much
    each of its points is hair."""
    from scipy.spatial import cKDTree

    rng = np.random.default_rng(0)
    close = lambda s: np.linalg.norm(s.points - chin, axis=1) < 2 * wide  # noqa: E731
    f = body.faces[(close(body) & (of_body[:, CLOTH] > .5))[body.faces].all(1)]
    i = np.flatnonzero(close(whole) & (what[:, CLOTH] > .6))
    i = i[rng.permutation(len(i))[:6000]]
    if len(f) < 200:
        return lambda s, hangs: s
    n_body = normals(body.points, body.faces)
    near = Near(body.points, f, n_body[f].mean(1))
    x, n = whole.points[i], normals(whole.points, whole.faces)[i]
    by = near.at(body.points, near(x, among=8, facing=n)) - x
    ok = np.linalg.norm(by, axis=1) < .45 * wide
    x, by = x[ok], by[ok]
    if len(x) > 300:  # the clothes of the two alike in a wide way; not those of a small figure under a large head
        far, k = cKDTree(x).query(x, 200)
        w = np.exp(-(far / (.15 * wide)) ** 2)
        even = (by[k] * w[..., None]).sum(1) / w.sum(1)[:, None]
        odd = float(np.median(np.linalg.norm(by - even, axis=1))) / wide
        log(f"its clothes and the body's differ by {np.median(np.linalg.norm(by, axis=1)) / wide:.2f} of a face's width, unevenly by {odd:.3f}")
        tree = cKDTree(x) if odd < .05 else None
    else:
        tree = None

    def move(s: Surface, hangs: np.ndarray) -> Surface:
        q = np.flatnonzero((hangs > 0) & (s.points[:, 2] < chin[2] + .3 * wide))
        if not len(q):
            return s
        p, mean = s.points, mean_of(s.faces, len(s.points))
        if tree is not None:
            far, k = tree.query(p[q], 40)
            w = np.exp(-(far / (.15 * wide)) ** 2) + 1e-9
            go = np.zeros_like(p)
            go[q] = (even[k] * w[..., None]).sum(1) / w.sum(1)[:, None] * ((1 - step(far[:, 0] / wide, .08, .45)) * (1 - step((p[q, 2] - chin[2]) / wide, -.25, .25)) * hangs[q])[:, None]
            p = p + smoothed(go, mean, 20)
        # And none of it is in the cloth.
        at = near(p[q], among=8)
        n = unit(near.at(n_body, at))
        off = p[q] - near.at(body.points, at)
        out = (off * n).sum(1)
        out = np.where((out < .012 * wide) & (np.linalg.norm(off, axis=1) < .35 * wide), .012 * wide - out, 0) * hangs[q]
        go = np.zeros_like(p)
        go[q] = out[:, None] * n
        soft = smoothed(go, mean, 25)
        size = lambda v: np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9)  # noqa: E731
        return replace(s, points=p + soft * np.maximum(1, size(go) / size(soft)) * (size(soft) > 1e-3 * wide))

    return move


def of_body(body: Surface, what: np.ndarray, neck: Neck, wide: float, near: np.ndarray, edge: np.ndarray) -> tuple[Surface, np.ndarray]:
    """What stays of the body: what it wears, up to a clean edge, and its skin beyond ours; and which of its points lie on that edge. ``edge``: those that
    do already. Of what the cut left hanging the small pieces go, and those alone: a button or a buckle is as small, and nothing cut it off."""
    way, high, _ = neck.fan.of(body.points)
    mean = mean_of(body.faces, len(body.points))
    cloth = what[:, CLOTH]
    for rounds in (60, 60, 40):  # its edge as an even line
        cloth = smoothed((cloth > .5) * 1.0, mean, rounds)
    cloth = cloth - .5
    beyond = (neck.high[0] + .03 * wide - high) / (.03 * wide)
    level = np.where(near, np.maximum(4 * cloth, np.clip(beyond, -1, 1)), 1.0)
    s, level, edge = sliced(body, level, edge)
    s, level, edge = s.only(level[s.faces].max(1) > 1e-12, level, edge)
    if not len(s.faces):
        raise Nothing("of the body nothing is left beside its neck")
    of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())
    size = np.bincount(of[s.faces[:, 0]], weights=np.linalg.norm(across(s.points, s.faces), axis=1) / 2, minlength=of.max() + 1)
    whole = np.ones(len(size), bool)
    whole[of[(np.abs(level) < 1e-12) | edge]] = False
    s, level, edge = s.only((whole | (size > .1 * wide**2))[of[s.faces[:, 0]]], level, edge)
    if not len(s.faces):
        raise Nothing("of the body only crumbs are left beside its neck")
    way, high, far = neck.fan.of(s.points)
    ends = np.zeros(len(s.points), bool)
    ends[_open(s)] = True  # where the mesh itself was open
    return s, (np.abs(level) < 1e-12) | edge | ends & (np.abs(high - neck.at(neck.top, way, high)) < .15 * wide) & (far < 1.2 * wide)


def _open(s: Surface) -> np.ndarray:
    """The points of its open edges."""
    two, times = np.unique(np.sort(np.concatenate([s.faces[:, [i, (i + 1) % 3]] for i in range(3)]), 1), axis=0, return_counts=True)
    return np.unique(two[times == 1])


def _along(s: Surface, rim: np.ndarray):
    """The open edges of a mesh between points of its ``rim``: which triangles' sides they are, the points in them, and the mean of each with its neighbours
    along the edge."""
    from scipy.sparse import coo_matrix, diags

    e = np.concatenate([s.faces[:, [i, (i + 1) % 3]] for i in range(3)])
    key = np.minimum(*e.T) * len(s.points) + np.maximum(*e.T)
    _, back, times = np.unique(key, return_inverse=True, return_counts=True)
    on = np.flatnonzero((times[back] == 1) & rim[e].all(1))
    ids, k = np.unique(e[on], return_inverse=True)
    k = k.reshape(-1, 2)
    m = coo_matrix((np.ones(2 * len(k)), (np.r_[k[:, 0], k[:, 1]], np.r_[k[:, 1], k[:, 0]])), (len(ids), len(ids))).tocsr()
    return on, ids, k, .5 * diags(1 / np.maximum(np.asarray(m.sum(1)).ravel(), 1)) @ m + .5 * diags(np.ones(len(ids)))


def evened(s: Surface, rim: np.ndarray, wide: float, rounds: int = 40) -> Surface:
    """A garment whose edge runs evenly, with the cloth beside it led along."""
    from scipy.spatial import cKDTree

    _, ids, _, along = _along(s, rim)
    if len(ids) < 8:
        return s
    x = s.points[ids]
    for _ in range(rounds):  # back by a little more than forth: what is ragged goes, a notch stays
        x = along @ x
        x = x - 1.06 * (along @ x - x)
    by = np.zeros_like(s.points)
    by[ids] = x - s.points[ids]
    far = cKDTree(s.points[ids]).query(s.points, distance_upper_bound=.09 * wide)[0]
    loose = np.isfinite(far)
    loose[ids] = False
    return replace(s, points=s.points + filled(by, loose, mean_of(s.faces, len(s.points))))


def off_skin(s: Surface, which: np.ndarray, neck: Neck, wide: float, gap: float = .010) -> Surface:
    """What is worn, a little off the skin that it lies on, so that neither comes through the other. ``which``: the points of cloth."""
    way, high, far = neck.fan.of(s.points)
    on = which & (high > neck.high[0]) & (high < neck.high[-1]) & (far < 2.2 * wide)
    skin = neck.at(neck.far, way, high)
    by = np.where(on & (np.abs(far - skin) < .05 * wide), np.clip(skin + gap * wide - far, 0, .04 * wide), 0)
    mean = mean_of(s.faces, len(s.points))
    for _ in range(6):
        by = np.maximum(by, .8 * (mean @ by) * which)
    for _ in range(3):
        by = .5 * by + .5 * (mean @ by) * which
    out = unit(s.points - neck.fan.ray(way, high)[0])
    return replace(s, points=s.points + by[:, None] * out)


def hemmed(s: Surface, rim: np.ndarray, neck: Neck, wide: float) -> Surface:
    """A garment whose edge about the neck goes on inwards, down between it and the skin: cloth has a thickness, and one sees no hole where it stands off."""
    on, ids, k, along = _along(s, rim)
    if not len(ids):
        return s
    uv = np.concatenate([s.uv[:, [i, (i + 1) % 3]] for i in range(3)])[on]

    def even(v, times):
        for _ in range(times):
            v = along @ v
        return v

    way, high, far = neck.fan.of(s.points[ids])
    level = even(high, 30)
    known = np.isfinite(neck.cloth)
    cloth = _pushed(neck.cloth[..., None], known)[..., 0] if known.any() else neck.far + .06 * wide
    rows, last = [s.points[ids]], far
    for down, thick in ((.008, .010), (.03, .022), (.08, .030), (.15, .034), (.24, .04)):
        v = high - down * wide + (level - high) * min(down / .05, 1)
        skin, out = neck.at(neck.far, way, v), neck.at(cloth, way, v)
        r = np.maximum(np.minimum(out - thick * wide, last - .002 * wide), skin - .012 * wide)
        if down > .02:
            r = np.minimum(even(r, int(200 * min(down / .05, 1))), out - .6 * thick * wide)
        last = np.minimum(r, last - .001 * wide)  # never out again, or one would see its back
        rows.append(neck.fan.place(way, v, last))
    n, faces, uvs = len(s.points), [], []
    number = lambda r, i: ids[i] if r == 0 else n + (r - 1) * len(ids) + i  # noqa: E731
    for r in range(len(rows) - 1):
        a, b, c, d = number(r, k[:, 0]), number(r, k[:, 1]), number(r + 1, k[:, 1]), number(r + 1, k[:, 0])
        faces += [np.stack([b, a, d], 1), np.stack([b, d, c], 1)]
        uvs += [np.stack([uv[:, 1], uv[:, 0], uv[:, 0]], 1), np.stack([uv[:, 1], uv[:, 0], uv[:, 1]], 1)]
    more = lambda v: np.concatenate([v, *[v[ids]] * (len(rows) - 1)])  # noqa: E731
    return replace(s, points=np.concatenate([s.points, *rows[1:]]), faces=np.concatenate([s.faces, *faces]), uv=np.concatenate([s.uv, *uvs]),
                   bones=None if s.bones is None else more(s.bones), shapes={q: more(v) for q, v in s.shapes.items()})


def clean_edge(s: Surface, rim: np.ndarray, wide: float) -> Surface:
    """The cloth beside its edge in its own colours: a mesh wears a little of the skin beside it there."""
    from scipy.spatial import cKDTree

    if not rim.any():
        return s
    far = cKDTree(s.points[rim]).query(s.points, distance_upper_bound=.08 * wide)[0] / wide
    c, mean = lab(s.colours), mean_of(s.faces, len(s.points))
    inner = filled(c, far < .035, mean)
    odd = (far < .035) & (np.linalg.norm((c - inner) * (.6, 1, 1), axis=1) > 6)
    odd = smoothed(odd * 1.0, mean, 2) * (far < .05) > .15
    if not odd.any():
        return s
    new = np.clip(rgb(np.where(odd[:, None], filled(c, odd, mean), c)), 0, 1)
    return painted(s, odd[s.faces].all(1), new)


def joined(h, body: Surface, tree, shots: tuple, log=lambda *_: None) -> tuple[Surface, Surface, Surface, Surface, Neck]:
    """A head (``head.Head``) set on its body, whose bones ``tree`` names: the face, what else of the head stays, the neck between, and what stays of the
    body. ``shots``: the pictures that the two meshes were made from, as far as there are any (``stuffs.Shot``)."""
    marks, wide, at = h.marks, h.marks.wide, dict(zip(tree.names, tree.places))
    chin = marks.at[152]
    close = lambda s: (np.linalg.norm(s.points - chin, axis=1) < 1.95 * wide) | (np.linalg.norm(s.points[:, :2] - chin[:2], axis=1) < 2.5 * wide) & (s.points[:, 2] > chin[2])  # noqa: E731
    # What each of the two wears, as far as it is seen from anywhere.
    whole, shows = outside(h.whole), outside(body)
    tell = lambda s, some, x, **k: settled(s, told(s, some, marks.at[:468], [*([x] if x else []), *around(s, marks.at[:468], wide)], wide, log, **k), chin, wide)  # noqa: E731
    what_h = tell(whole, np.linalg.norm(whole.points - chin, axis=1) < 9 * wide, shots[0])
    # Whether there is a beard says the head, which was made from near.
    front = np.linalg.norm(whole.points - (marks.at[152] + marks.at[17]) / 2, axis=1) < .12 * wide
    what_b = tell(shows, close(shows), shots[1], beard=bool(front.any() and np.median(what_h[front, HAIR]) > .5))
    fan = fan_of(marks, shows, what_b, at.get("neck", at["head"] - (0, 0, .5 * wide)))
    edge = h.face.points[_open(h.face)]
    edge = edge[edge[:, 2] < marks.at[1, 2]]
    first = made(fan, marks, whole, what_h, shows, what_b, edge)[0]
    bare, bare_is, _ = flat(shows, what_b, first, whole, what_h, wide, close(shows), log)
    lay = laying(whole, what_h, bare, bare_is, chin, wide, log)
    hung = lay(whole, what_h[:, HAIR])
    neck, seen, _ = made(fan, marks, hung, what_h, bare, bare_is, edge, log)
    ours = surface(neck, wide)
    ours.pictures["colour"] = colour(neck, hung, what_h, shows, what_b, wide, Skin(whole, marks).of)
    body = replace(body, bones=_loosely(body, tree, neck, chin, wide))
    # What stays of the head.
    near = Near(whole.points, whole.faces)
    what = near.at(what_h, near(h.rest.points, among=6))
    rest, hangs = of_head(lay(unstained(h.rest, what, marks, wide), what[:, HAIR]), what, neck, seen, wide)
    # And of the body.
    all_is = everywhere(body, shows, what_b)
    b, all_is, edge = flat(body, all_is, first, whole, what_h, wide, close(body))
    b, rim = of_body(b, all_is, neck, wide, close(b), edge)
    b = evened(clean_edge(b, rim, wide), rim, wide)
    b = hemmed(off_skin(b, close(b), neck, wide), rim, neck, wide)
    # On the body's bones: over the neck's line the head's alone, some way under a garment as the body is there. Hair goes over from the one to the other as
    # it hangs down.
    top, throat = tree.names.index("head"), tree.names.index("neck" if "neck" in tree.names else "head")
    beside, soft = Near(h.face.points, h.face.faces), _under(neck, body, wide)

    def held(s: Surface, hangs: np.ndarray | float = 0.0, under: np.ndarray | float = 0.0) -> Surface:
        far = np.linalg.norm(beside.at(h.face.points, beside(s.points)) - s.points, axis=1) / wide
        over, low = neck.over(s.points) / wide, (s.points[:, 2] - chin[2]) / wide
        out = soft(s.points)
        for bone, skin, hair in ((throat, step(over, -.36, -.10), step(low, -.6, -.1)), (top, step(over, -.16, .14), step(low, -.4, .2))):  # half of a turn is the neck's
            k = np.maximum(skin * (1 - under), 1 - step(far, 0, .05)) * (1 - hangs) + np.maximum(hair, 1 - step(far, .05, .3)) * hangs
            out = out * (1 - k)[:, None]
            out[:, bone] += k
        return replace(s, bones=out)

    face = replace(h.face, bones=np.eye(body.bones.shape[1])[np.full(len(h.face.points), top)])
    rest = held(rest, hangs)
    # Our skin moves with the face as the head's own does at the line, and under it less and less.
    fade = step(neck.over(ours.points) / wide, -.34, -.02)[:, None]
    way, high, _ = neck.fan.of(ours.points)
    ours = held(replace(ours, shapes={n: d * fade for n, d in along(h.room, h.face, ours, marks).items()}), under=step(neck.at(neck.into, way, high) / wide, .0, .14))
    rim = np.zeros(len(rest.points), bool)
    rim[_open(rest)] = True
    over = neck.over(rest.points) / wide
    return face, met(rest, rim & (hangs < .5) & (np.abs(over) < .02), ours, wide, .03), ours, b, neck


def _loosely(body: Surface, tree, neck: Neck, chin: np.ndarray, wide: float) -> np.ndarray:
    """The bones that a body goes with, where what it wears follows its neck only a little, and its head not at all: a collar stays when a head turns in it.
    What is worn over the head, as a hood is, goes with that."""
    top, throat = tree.names.index("head"), tree.names.index("neck") if "neck" in tree.names else None
    below = tree.parents[top if throat is None else throat]
    far, mean = np.linalg.norm(body.points - chin, axis=1) / wide, mean_of(body.faces, len(body.points))
    k = (1 - step(far, 2.0, 3.0))[:, None]
    out = body.bones * (1 - k) + smoothed(body.bones, mean, 20) * k
    much = out[:, top] + (out[:, throat] if throat is not None else 0)
    over = step(neck.over(body.points) / wide, -.05, .30) * (far < 2.5)
    out[:, top] = much * over
    if throat is not None:
        out[:, throat] = FOLLOWS * much * (1 - over)
    out[:, below] += much * (1 - over) * (1 - (FOLLOWS if throat is not None else 0))
    return out / np.maximum(out.sum(1, keepdims=True), 1e-9)


def _under(neck: Neck, body: Surface, wide: float):
    """The bones that the body goes with about the neck, evenly: a rigger's borders are as sharp as they come."""
    way, high = np.meshgrid(neck.way, neck.high, indexing="ij")
    near, cell = Near(body.points, body.faces), 2 * np.pi * neck.fan.size / AROUND
    w = near.at(body.bones, near(neck.fan.place(way, high, neck.far).reshape(-1, 3), among=6)).reshape(*way.shape, -1)
    some = np.flatnonzero(w.reshape(-1, w.shape[2]).max(0) > 1e-3)
    w = {k: _blurred(w[..., k], .04 * wide / cell) for k in some}

    def of(x: np.ndarray) -> np.ndarray:
        way, high, _ = neck.fan.of(x)
        out = np.zeros((len(x), body.bones.shape[1]))
        for k, v in w.items():
            out[:, k] = neck.at(v, way, high)
        return out / np.maximum(out.sum(1, keepdims=True), 1e-9)

    return of


__all__ = ["Neck", "joined"]
