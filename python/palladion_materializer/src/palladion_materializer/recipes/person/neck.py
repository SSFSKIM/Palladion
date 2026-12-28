"""One neck for a head and a body that were made by themselves. Two meshes of one person never have the same neck, and what each wears about it differs by
more: cut along one line, collars tear. So nothing is cut through cloth. What is worn below the head is the body's, whole, up to its own edge; what a head
has, skin, hair, a hat, is the head's; and between them lies one closed skin of ours, from under the jaw to some way under the clothes. It is the head's own
neck where that shows it, goes over to the body's where a garment lies on that, and under a garment it is nowhere further out than that is."""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from ..clean import groups
from ..colour import lab, looked_up, rgb, step
from ..rays import Rays, unit
from .marks import Marks
from .plain import OVAL
from .stuffs import CLOTH, HAIR, SKIN
from .surface import Near, Surface, filled, mean_of, painted, sliced, smoothed

JAW = [i for i in OVAL if i not in (10, 338, 297, 332, 284, 251, 389, 356, 127, 162, 21, 54, 103, 67, 109)]
AROUND, HIGH = 288, 224
#: Of the face's width: how far the head's skin goes on over ours and how deep ours lies under it there; how far ours goes on under a garment.
OVER, DEEP, UNDER = .10, .016, .24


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
    return Hit(far.reshape(way.shape), w.reshape(*way.shape, 3), c.reshape(*way.shape, 3), folds.reshape(way.shape))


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
    cost = 30 * h.folds / wide + np.minimum(steep, 3) + 4 * ~h.is_(SKIN, .6)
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
    line = high[way]
    for _ in range(6):
        line = .25 * np.roll(line, 1) + .5 * line + .25 * np.roll(line, -1)
    return line


@dataclass
class Neck:
    fan: Fan
    way: np.ndarray
    high: np.ndarray
    far: np.ndarray  # (AROUND, HIGH): how far out our skin lies
    keep: np.ndarray  # and where there is any of it
    line: np.ndarray  # (AROUND,): how high the head's own skin ends, under the jaw
    cloth: np.ndarray  # how far out the clothes lie, nan where there are none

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
    skin_h, skin_b, cloth = inward(h.is_(SKIN, .6), .02), inward(b.is_(SKIN, .6), .012), b.is_(CLOTH)
    within = step(_spread(~h.is_(SKIN, .6), cell=cell) / wide, .03, .14)  # beside its own clothes the head's neck counts less and less
    # Where the head's own skin ends: under the jaw, and over all that is worn, or it would come through that.
    top = np.where(cloth, high, -np.inf).max(1)
    straight = 1 - step(np.pi - np.abs(way_), ahead.max(), ahead.max() + np.radians(25))
    ends = np.maximum(face - .05 * wide, np.minimum(top + .05 * wide, face - .015 * wide + (1 - straight) * wide))
    line = _quiet(h, high_, np.minimum(ends, high_[-1] - .16 * wide), np.maximum(top + .05 * wide, ends - .30 * wide), wide, cell)
    own = inward(h.is_(SKIN, .6), .004) & (high > line[:, None])  # there the head's own skin stays
    deep = _spread(~own, cell=cell) / wide
    dip = DEEP * wide * step(deep, .004, OVER)
    into = _spread(~cloth, cell=cell) / wide  # how far under a garment
    # -- what it is to be like
    n, number = way.size, np.arange(way.size).reshape(way.shape)
    aim, sure = np.zeros(way.shape), np.zeros(way.shape)
    put = lambda ok, to, much: (np.copyto(aim, to, where=ok & (much > sure)), np.maximum(sure, np.where(ok, much, 0), out=sure))  # noqa: E731
    put(own, h.far - dip, 30.0 * np.ones_like(aim))
    beside = _spread(cloth, cell=cell) / wide
    put(skin_b & ~own, b.far, 6 * (1 - step(beside, .05, .16)))
    bottom = (b.is_(SKIN, .6)) & (high < high_[0] + .04 * wide)
    put(bottom, b.far, 30.0 * np.ones_like(aim))
    # Under what is worn it is as smooth as skin, however that is folded.
    from scipy.ndimage import minimum_filter

    worn = np.where(cloth, b.far, 9.0)
    worn = _blurred(minimum_filter(worn, (2 * int(.03 * wide / cell[0]) + 1, 2 * int(.03 * wide / cell[1]) + 1), mode=("wrap", "nearest")).clip(0, 2.5 * wide), .02 * wide / cell[0])
    k = step(into, .0, .06)
    most = np.where(cloth, b.far * (1 - k) + np.minimum(worn, b.far) * k - .035 * wide * step(into, 0, .14), np.inf)
    hair = h.is_(HAIR) & (high < line[:, None] + .1 * wide)
    most = np.where(hair, np.minimum(most, h.far - .006 * wide), most)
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
    # All round it goes on under what is worn, some way below what shows, and up under the head's own skin.
    bare = ~cloth & (deep < .03) & (high < line[:, None] + .13 * wide)
    lowest = np.where(bare, high, np.inf).min(1)
    lowest = np.where(np.isfinite(lowest), lowest, line)
    lowest = np.min([np.roll(lowest, k) + .5 * abs(k) * cell[0] for k in range(-60, 61)], 0) - UNDER * wide
    keep = (high > lowest[:, None]) & (deep < OVER) & (high < line[:, None] + .14 * wide)
    log(f"a neck of ours from the jaw to {-high_[0] / fan.size * 57.3:.0f} degrees under the collar: {skin_h[bare].mean():.0%} of what shows is as the head has it, {(skin_b & ~skin_h)[bare].mean():.0%} as the body")
    return Neck(fan, way_, high_, far, keep, line, np.where(cloth, b.far, np.nan)), h, b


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
        got[have < .5] = np.median(c[ok], 0) if ok.any() else (65, 12, 14)
    return got


def colour(neck: Neck, head: Surface, of_head: np.ndarray, body: Surface, of_body: np.ndarray, wide: float, skin, size: int = 2048) -> np.ndarray:
    """The picture of our skin: the head's where that shows it, and further down the body's led to it."""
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
        ok = x.is_(SKIN, .6)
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
        rough = np.median(h.colour[ok_h & (high < neck.at(neck.line, way.ravel(), high.ravel()).reshape(way.shape) + .1 * wide)] if ok_h.sum() > 500 else h.colour[ok_h], 0) - np.median(b.colour[ok_b], 0)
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


def of_head(rest: Surface, what: np.ndarray, neck: Neck, seen: Hit, wide: float, near: np.ndarray) -> Surface:
    """What stays of the generated head: no clothes, and of its skin what lies over the neck's line or, as the lobe of an ear, stands off the neck.
    ``seen``: the head from within the neck."""
    way, high, far = neck.fan.of(rest.points)
    mean = mean_of(rest.faces, len(rest.points))
    cloth = smoothed(what[:, CLOTH], mean, 2) - .4
    skin = np.where(what[:, SKIN] > what[:, HAIR], np.minimum((neck.at(neck.line, way, high) - high) / (.04 * wide), 1 - (far - neck.at(np.nan_to_num(seen.far, nan=9.0), way, high)) / (.03 * wide)), -1.0)
    level = np.where(near, np.maximum(4 * cloth, np.clip(skin, -1, 1)), -1.0)
    over = np.where(near & (what[:, HAIR] < .5), high - neck.at(neck.line, way, high), wide)
    s, level, over = sliced(rest, level, over)
    s, over = s.only(level[s.faces].min(1) < -1e-12, over)
    of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())
    many, up = np.bincount(of[s.faces[:, 0]], minlength=of.max() + 1), np.bincount(of, over > .03 * wide)
    return s.only((many[of[s.faces[:, 0]]] > 150) & (up[of[s.faces[:, 0]]] > 20))


def of_body(body: Surface, what: np.ndarray, neck: Neck, wide: float, near: np.ndarray) -> tuple[Surface, np.ndarray]:
    """What stays of the body: what it wears, up to a clean edge, and its skin beyond ours; and which of its points lie on that edge."""
    way, high, _ = neck.fan.of(body.points)
    mean = mean_of(body.faces, len(body.points))
    cloth = smoothed(what[:, CLOTH], mean, 6) - .5
    beyond = (neck.high[0] + .03 * wide - high) / (.03 * wide)
    level = np.where(near, np.maximum(4 * cloth, np.clip(beyond, -1, 1)), 1.0)
    s, level = sliced(body, level)[:2]
    keep = level[s.faces].max(1) > 1e-12
    s, level = s.only(keep, level)
    of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())
    many = np.bincount(of[s.faces[:, 0]], minlength=of.max() + 1)
    s, level = s.only(many[of[s.faces[:, 0]]] > .02 * len(s.faces), level)
    return s, np.abs(level) < 1e-12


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
    e = np.concatenate([s.faces[:, [i, (i + 1) % 3]] for i in range(3)])
    uv = np.concatenate([s.uv[:, [i, (i + 1) % 3]] for i in range(3)])
    key = np.minimum(*e.T) * len(s.points) + np.maximum(*e.T)
    _, back, times = np.unique(key, return_inverse=True, return_counts=True)
    on = (times[back] == 1) & rim[e].all(1)
    e, uv = e[on], uv[on]
    ids, k = np.unique(e, return_inverse=True)
    k = k.reshape(-1, 2)
    if not len(ids):
        return s
    way, high, far = neck.fan.of(s.points[ids])
    rows = [s.points[ids]]
    for down, much in ((.012, .7), (.05, .45), (.10, .35)):
        v = high - down * wide
        skin = neck.at(neck.far, way, v)
        out = neck.at(np.where(np.isfinite(neck.cloth), neck.cloth, neck.far), way, v)
        rows.append(neck.fan.place(way, v, np.minimum(skin + much * np.clip(out - skin, 0, .05 * wide), far)))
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


__all__ = ["Fan", "Neck", "clean_edge", "colour", "fan_of", "hemmed", "made", "of_body", "of_head", "surface"]
