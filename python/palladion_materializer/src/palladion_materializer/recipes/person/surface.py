"""Meshes as numbers, in the engine's axes (x to its left, y behind it, z up, metres), and what is asked of them all over this
recipe: the nearest place on one, its colours, how it looks from a side, values spread over it, a cut along a smooth line."""

from __future__ import annotations

from dataclasses import dataclass, field, replace
from pathlib import Path

import numpy as np

from ..bake import _nearest_on, covered, opened
from ..clean import cleaned, groups, places
from ..glb import Glb, shown, textures
from ..rays import Rays, across, dot, in_parts, unit

OURS = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])  # glTF's axes to the engine's


@dataclass
class Surface:
    points: np.ndarray  # (n, 3)
    faces: np.ndarray  # (m, 3)
    uv: np.ndarray  # (m, 3, 2) by corner, v downwards
    pictures: dict[str, np.ndarray] = field(default_factory=dict)  # "colour" (h, w, 3), "rough" (h, w), "relief" (h, w, 3), normals about the skin's own: 8 bits
    bones: np.ndarray | None = None  # (n, bones)
    shapes: dict[str, np.ndarray] = field(default_factory=dict)  # (n, 3) each

    def by_point(self, value: np.ndarray) -> np.ndarray:
        """Values of corners as the mean at each point."""
        n, f = len(self.points), self.faces.ravel()
        v = value.reshape(len(f), -1)
        out = np.stack([np.bincount(f, v[:, k], n) for k in range(v.shape[1])], 1) / np.maximum(np.bincount(f, minlength=n), 1)[:, None]
        return out if value.ndim > 2 else out[:, 0]

    @property
    def colours(self) -> np.ndarray:
        """The colour at each point, sRGB from 0 to 1."""
        return self.by_point(looked_up(self.pictures["colour"], self.uv)) / 255

    def only(self, keep: np.ndarray, *values: np.ndarray):
        """Some of its triangles, with the points that they need; and values of its points for those."""
        used, faces = np.unique(self.faces[keep], return_inverse=True)
        out = replace(self, points=self.points[used], faces=faces.reshape(-1, 3), uv=self.uv[keep], bones=None if self.bones is None else self.bones[used],
                      shapes={k: v[used] for k, v in self.shapes.items()})
        return (out, *(v[used] for v in values)) if values else out


def read(path: Path) -> Surface:
    """A mesh as a model made it: one skin, its points one where its texture coordinates part, without what is there twice or hangs loose."""
    g = Glb.read(path)
    points, faces, uv, pieces, shift = [], [], [], [], 0
    worn = None
    for d in g.drawn():
        if not len(d.faces):
            continue
        a = d.primitive["attributes"]
        points.append(d.points), faces.append((d.faces[:, ::-1] if d.mirrored else d.faces) + shift)
        t = g.table(a["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in a else np.zeros((len(d.points), 2))
        uv.append((t[d.faces[:, ::-1]] if d.mirrored else t[d.faces]))
        pieces.append(np.full(len(d.faces), len(pieces)))
        shift += len(d.points)
        worn = worn if worn is not None else d.primitive.get("material")
    points, faces, uv, piece = np.concatenate(points), np.concatenate(faces), np.concatenate(uv), np.concatenate(pieces)
    m, _ = cleaned(points, faces, piece, piece * 0, clear=np.zeros(piece.max() + 1, bool), acts=True, faces_too=True, holes=0.0, shells=False, specks=0.03)
    uv = np.where(m.turned[:, None, None], uv[m.source][:, ::-1], uv[m.source])
    one = places(m.points)
    _, first = np.unique(one, return_index=True)
    out = Surface(m.points[first] @ OURS.T, one[m.faces], uv)
    out.pictures = pictures(g, worn)
    return out.only(np.arange(len(out.faces)))


def pictures(g: Glb, material: int | None) -> dict[str, np.ndarray]:
    """What a material wears, as a ``Surface`` has it."""
    means = {"baseColorTexture": ("colour", slice(3)), "metallicRoughnessTexture": ("rough", 1), "normalTexture": ("relief", slice(3))}
    out = {"colour": np.full((4, 4, 3), 160, "u1")}
    for name, use in textures(g.doc["materials"][material]) if material is not None else ():
        if name in means and (source := shown(g.doc["textures"][use["index"]])) is not None:
            out[means[name][0]] = opened(g.picture(source))[..., means[name][1]]
    return out


# -- colours ------------------------------------------------------------------------------------------------------------------
def looked_up(picture: np.ndarray, uv: np.ndarray) -> np.ndarray:
    """A picture's values, 0 to 255, between the four points about each place."""
    h, w = picture.shape[:2]
    x, y = np.clip(uv[..., 0], 0, 1) * w - .5, np.clip(uv[..., 1], 0, 1) * h - .5
    i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    a, b = (x - i)[..., None], (y - j)[..., None]
    p = picture if picture.ndim == 3 else picture[..., None]
    at = lambda j, i: p[np.clip(j, 0, h - 1), np.clip(i, 0, w - 1)].astype(float)  # noqa: E731
    return (at(j, i) * (1 - a) + at(j, i + 1) * a) * (1 - b) + (at(j + 1, i) * (1 - a) + at(j + 1, i + 1) * a) * b


_XYZ = np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]]).T / (.9505, 1, 1.089)


def linear(c):
    c = np.asarray(c, float)
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def lab(c: np.ndarray) -> np.ndarray:
    """sRGB from 0 to 1 as CIE Lab, black to white 100."""
    x = linear(c) @ _XYZ
    f = np.where(x > .008856, np.cbrt(np.maximum(x, 0)), 7.787 * x + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def rgb(v: np.ndarray) -> np.ndarray:
    y = (v[..., 0] + 16) / 116
    f = np.stack([y + v[..., 1] / 500, y, y - v[..., 2] / 200], -1)
    x = np.where(f > 6 / 29, np.maximum(f, 0) ** 3, (f - 4 / 29) * 3 * (6 / 29) ** 2)
    out = np.clip(x @ np.linalg.inv(_XYZ), 0, 1)
    return np.where(out <= .0031308, 12.92 * out, 1.055 * out ** (1 / 2.4) - .055)


# -- over a surface ---------------------------------------------------------------------------------------------------------------
def step(x, low=0.0, high=1.0):
    t = np.clip((np.asarray(x, float) - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def normals(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    n, c, f = len(points), np.repeat(across(points, faces), 3, 0), faces.ravel()
    return unit(np.stack([np.bincount(f, c[:, k], n) for k in range(3)], 1))


def edges(faces: np.ndarray) -> np.ndarray:
    k = faces.shape[1]
    e = np.sort(np.concatenate([faces[:, [i, (i + 1) % k]] for i in range(k)]), 1)
    return np.unique(e[e[:, 0] != e[:, 1]], axis=0)


def mean_of(faces: np.ndarray, n: int, long: np.ndarray | None = None):
    """The matrix that gives each point the mean of its neighbours; ``long``: the points, whose near neighbours count more."""
    from scipy.sparse import coo_matrix, diags

    e = edges(faces)
    w = np.ones(len(e)) if long is None else 1 / np.maximum(np.linalg.norm(long[e[:, 0]] - long[e[:, 1]], axis=1), 1e-6)
    a = coo_matrix((np.r_[w, w], (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (n, n)).tocsr()
    return diags(1 / np.maximum(np.asarray(a.sum(1)).ravel(), 1e-12)) @ a


def smoothed(values: np.ndarray, mean, rounds: int) -> np.ndarray:
    for _ in range(rounds):
        values = .5 * values + .5 * (mean @ values)
    return values


def filled(values: np.ndarray, unknown: np.ndarray, mean) -> np.ndarray:
    """Values where they are ``unknown``, as a skin of soap hangs between those around."""
    from scipy.sparse import identity
    from scipy.sparse.linalg import splu

    q, out = np.flatnonzero(unknown), values.astype(float).copy()
    if len(q):
        g = (identity(len(out)) * (1 + 1e-8) - mean).tocsr()[q]
        out[q] = 0
        out[q] = splu(g[:, q].tocsc()).solve(-np.asarray(g @ out))
    return out


def laid(aim: np.ndarray, sure: np.ndarray, still: np.ndarray, mean, stiff: float, far: float) -> np.ndarray:
    """Values near what they aim at, as far as each is ``sure``, that bend little from one place to the next: 0 where they are ``still``. What aims
    further than ``far`` from what those around it do counts for little."""
    from scipy.sparse import diags, identity
    from scipy.sparse.linalg import splu

    q = np.flatnonzero(~still)
    bend = (identity(len(aim)) - mean).tocsr()[:, q]
    bend, out, w = (stiff * bend.T @ bend).tocsc(), np.zeros(len(aim)), sure.astype(float)
    for _ in range(3):
        out[q] = splu((diags(w[q] + 1e-6) + bend).tocsc()).solve(w[q] * aim[q])
        w = sure / (1 + ((aim - out) / far) ** 2) ** 2
    return out


class Near:
    """The nearest place on a surface to a point: which triangle, and the shares of its three corners."""

    def __init__(self, points: np.ndarray, faces: np.ndarray, normal: np.ndarray | None = None):
        from scipy.spatial import cKDTree

        self.points, self.faces, self.normal = points, faces, normal
        self.tree = cKDTree(points[faces].mean(1))

    def __call__(self, q: np.ndarray, among: int = 10, facing: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray]:
        """``facing``: which way the skin at ``q`` looks; what looks the other way is another skin."""
        among = min(among, len(self.faces))

        def some(s: slice):
            p = q[s]
            _, near = self.tree.query(p, k=among)
            near = near.reshape(-1)
            a, b, far = _nearest_on(self.points[self.faces[near]], np.repeat(p, among, 0))
            if facing is not None:
                far = far + 10 * (dot(self.normal[near], np.repeat(facing[s], among, 0)) < .1)
            best = far.reshape(-1, among).argmin(1) + np.arange(len(p)) * among
            return near[best], a[best], b[best]

        parts = in_parts(some, len(q), 1 << 15)
        if not parts:
            return np.zeros(0, np.int64), np.zeros((0, 3))
        f, a, b = (np.concatenate(c) for c in zip(*parts))
        return f, np.stack([1 - a - b, a, b], 1)

    def at(self, values: np.ndarray, found: tuple[np.ndarray, np.ndarray]) -> np.ndarray:
        """Values of the surface's points at places that were found."""
        f, share = found
        v = values[self.faces[f]]
        return (v * (share if v.ndim == 2 else share[..., None])).sum(1)


class View:
    """What is seen of surfaces from in front, straight, or ``turn`` degrees round to its left: ``wide`` metres about ``middle``."""

    def __init__(self, surfaces: list[Surface], middle, wide: float, size: int = 1024, turn: float = 0.0, *, back: bool = False, rays: Rays | None = None, tilt: float = 0.0):
        a, t = np.radians(turn), np.radians(tilt)
        across_, ahead = np.array([np.cos(a), np.sin(a), 0]), np.array([-np.sin(a), np.cos(a), 0])
        up = np.array([0, 0, 1.0])
        ahead, up = np.cos(t) * ahead + -np.sin(t) * up, np.cos(t) * up + np.sin(t) * ahead
        if back:
            across_, ahead = -across_, -ahead
        self.axes, self.middle, self.k, self.size, self.turn = np.stack([across_, ahead, up]), np.asarray(middle, float), size / wide, size, turn
        self.surfaces, shift = surfaces, np.cumsum([0, *(len(s.points) for s in surfaces)])
        self.points = np.concatenate([s.points for s in surfaces])
        self.faces = np.concatenate([s.faces + k for s, k in zip(surfaces, shift)])
        self.of = np.repeat(np.arange(len(surfaces)), [len(s.faces) for s in surfaces])
        self.rays = rays or Rays(self.points, self.faces)
        far = 4 * float(np.linalg.norm(np.ptp(self.points, axis=0)))
        y, x = np.mgrid[:size, :size]
        start = self.middle + ((x.ravel() + .5 - size / 2) / self.k)[:, None] * across_ - ((y.ravel() + .5 - size / 2) / self.k)[:, None] * up - far * ahead
        hit = self.rays.cast(start, np.broadcast_to(ahead, start.shape))
        self.face, self.share, self.far = hit.face, np.stack([1 - hit.second - hit.third, hit.second, hit.third], 1), hit.far - far

    def pixels(self, points: np.ndarray) -> np.ndarray:
        q = (points - self.middle) @ self.axes.T
        return np.stack([self.size / 2 + q[..., 0] * self.k, self.size / 2 - q[..., 2] * self.k, q[..., 1]], -1)

    def picture(self, light: float = .45, ground: int = 150) -> np.ndarray:
        on = np.flatnonzero(self.face >= 0)
        f, s = self.face[on], self.share[on]
        c, first = np.zeros((len(on), 3)), 0
        for i, surface in enumerate(self.surfaces):
            k = self.of[f] == i
            c[k] = looked_up(surface.pictures["colour"], (surface.uv[f[k] - first] * s[k][..., None]).sum(1))
            first += len(surface.faces)
        n = unit((normals(self.points, self.faces)[self.faces[f]] * s[..., None]).sum(1))
        lamp = unit(np.array([-.4, -.8, .45]) @ self.axes)
        shade = 1 - light + light * 1.35 * np.clip(np.abs(n @ self.axes[1]) * .35 + .65 * np.clip(n @ lamp, 0, 1), 0, 1)
        out = np.full((self.size ** 2, 3), float(ground))
        out[on] = c * shade[:, None]
        return np.clip(out, 0, 255).astype(np.uint8).reshape(self.size, self.size, 3)

    def lift(self, pixels: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The places that pixels show, which triangle each is on, and how many pixels off the nearest one shown lay."""
        from scipy.ndimage import distance_transform_edt

        d, (j, i) = distance_transform_edt((self.face < 0).reshape(self.size, self.size), return_indices=True)
        x, y = (np.clip(np.round(pixels[:, k] - .5).astype(int), 0, self.size - 1) for k in (0, 1))
        at = j[y, x] * self.size + i[y, x]
        return (self.points[self.faces[self.face[at]]] * self.share[at][..., None]).sum(1), self.face[at], d[y, x]


def seen(points: np.ndarray, faces: np.ndarray, rays: Rays | None = None, ways: int = 40, off: float = 1e-4) -> np.ndarray:
    """The share of the sky over each point that can be seen from it: 0 inside a mouth, a sleeve, a skull."""
    n, rays = normals(points, faces), rays or Rays(points, faces)
    rng = np.random.default_rng(0)
    out = np.zeros(len(points))
    for w in unit(rng.normal(size=(ways, 3))):
        d = unit(n * 1.02 + w)
        out += rays.free(points + n * off, d)
    return out / ways


def trued(relief: np.ndarray) -> np.ndarray:
    """A generator's relief, flat where its bake met another skin than its own, as in the fold of a collar: there it leans as no pore and no weave does."""
    from scipy.ndimage import gaussian_filter, maximum_filter

    v, wide = relief / np.float32(127.5) - 1, len(relief) / 512
    k = gaussian_filter(maximum_filter((np.hypot(v[..., 0], v[..., 1]) > .45).astype("f4"), 2 * round(1.5 * wide) + 1), wide / 2)[..., None]
    v = v * (1 - k) + np.array((0, 0, 1), "f4") * k
    return np.round(unit(v) * 127.5 + 127.5).astype("u1")


def outside(s: Surface, *others: Surface, ways: int = 72) -> Surface:
    """A surface without its inner walls: what a generator makes is often a shell of two, and the inner one comes through the outer as
    both are thinned. What is seen from somewhere stays, with what lies next to it."""
    points = np.concatenate([o.points for o in (s, *others)])
    shift = np.cumsum([0, *(len(o.points) for o in (s, *others))])
    rays = Rays(points, np.concatenate([o.faces + k for o, k in zip((s, *others), shift)]))
    n, at = unit(across(s.points, s.faces)), s.points[s.faces].mean(1)
    size, some = 1e-4 * float(np.ptp(s.points, axis=0).max()), np.zeros(len(s.faces), int)
    for w in unit(np.random.default_rng(0).normal(size=(ways, 3))):
        some += rays.free(at + n * size, unit(n * 1.02 + w))
    point = np.zeros(len(s.points), bool)
    point[s.faces[some > .03 * ways]] = True
    for _ in range(3):
        point[s.faces[point[s.faces].any(1)]] = True
    return s.only(point[s.faces].any(1))


def tubes(s: Surface, wide: float, may: np.ndarray, thick: float, round_: bool = True) -> tuple[np.ndarray, np.ndarray]:
    """The triangles of what is thinner than ``thick`` of a face's width, and which of these hang together, as a number for each point. ``may``: the
    points that are asked about; ``round_``: only what is thin whichever way but one, as a hair is, and a brim or an ear isn't."""
    n, at, rays = unit(across(s.points, s.faces)), s.points[s.faces].mean(1), Rays(s.points, s.faces)
    deep = rays.cast(at - n * 1e-4 * wide, -n).far
    thin = (deep < thick * wide) & may[s.faces].all(1)
    some = np.flatnonzero(thin) if round_ else np.zeros(0, int)
    middle, a = at[some] - n[some] * deep[some, None] / 2, unit(np.cross(n[some], np.where(np.abs(n[some, 2:]) < .8, (0, 0, 1.0), (1.0, 0, 0))))
    b, narrow = np.cross(n[some], a), np.full(len(some), np.inf)
    for t in np.arange(8) * np.pi / 8:
        way = np.cos(t) * a + np.sin(t) * b
        narrow = np.minimum(narrow, rays.cast(middle, way).far + rays.cast(middle, -way).far)
    thin[some] = narrow < 1.5 * thick * wide
    a, b = np.repeat(np.arange(len(s.faces)), 3), s.faces.ravel()
    count = np.maximum(np.bincount(b, minlength=len(s.points)), 1)
    for _ in range(3):  # a hair where it ends, and no single face of what isn't one
        around = np.bincount(b, thin[a], len(s.points)) / count
        thin = (around[s.faces].mean(1) > .5) & may[s.faces].all(1)
    f = s.faces[thin]
    return thin, groups(len(s.points), f[:, [0, 1]].ravel(), f[:, [1, 2]].ravel())


def combed(s: Surface, wide: float, may: np.ndarray | None = None, thick: float = .03) -> Surface:
    """A head without its single hairs, which are tubes in a mesh and would be flakes in a thinned one. ``may``: the points that may be hair; an ear has
    ridges as thin."""
    s = without(s, *tubes(s, wide, np.ones(len(s.points), bool) if may is None else may, thick), wide)
    of = groups(len(s.points), s.faces[:, [0, 1]].ravel(), s.faces[:, [1, 2]].ravel())  # and nothing is left in the air
    many = np.bincount(of, minlength=of.max() + 1)
    return s.only(many[of[s.faces[:, 0]]] > .01 * len(s.points))


def calmed(s: Surface, much: np.ndarray, rounds: int = 14) -> Surface:
    """The surface without its scales and splinters, by as ``much`` at each point as is asked: it keeps its size, and its edges stay."""
    side = np.sort(np.concatenate([s.faces[:, [i, (i + 1) % 3]] for i in range(3)]), 1)
    pair, times = np.unique(side, axis=0, return_counts=True)
    ends = np.zeros(len(s.points))
    ends[pair[times == 1]] = 1
    mean = mean_of(s.faces, len(s.points))
    much = (much * (1 - np.minimum(1, 4 * smoothed(ends, mean, 5))))[:, None]
    p = s.points
    for _ in range(rounds):
        p = p + .55 * much * (mean @ p - p)
        p = p - .58 * much * (mean @ p - p)
    return replace(s, points=p)


def edged(im: np.ndarray, uv: np.ndarray, which: np.ndarray, wide: int = 4) -> np.ndarray:
    """A picture whose triangles ``which`` were painted anew, with their colours carried a little way over the ground about them, though not onto
    other triangles: a picture is looked up between its points, and what lay there would come in along every cut of the layout."""
    from scipy.ndimage import distance_transform_edt

    h, w = im.shape[:2]

    def under(uv: np.ndarray) -> np.ndarray:
        out = np.zeros((h, w), bool)
        for part in covered((uv * (w, h)).reshape(-1, 2), np.arange(3 * len(uv)).reshape(-1, 3), w, h):
            x, y, *_ = part()
            ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
            out[y[ok], x[ok]] = True
        return out

    its = under(uv[which])
    if not its.any():
        return im
    far, (j, i) = distance_transform_edt(~its, return_indices=True)
    beside = (far > 0) & (far < wide) & ~under(uv[~which])
    out = im.copy()
    out[beside] = im[j[beside], i[beside]]
    return out


def painted(s: Surface, which: np.ndarray, colours: np.ndarray, of: str = "colour") -> Surface:
    """Some of its triangles in the colours, 0 to 1, that its points are told; ``of``: which of its pictures."""
    im, on = s.pictures[of].copy(), np.flatnonzero(which)
    h, w = im.shape[:2]
    for part in covered((s.uv[on] * (w, h)).reshape(-1, 2), np.arange(3 * len(on)).reshape(-1, 3), w, h):
        x, y, t, b, c = part()
        ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
        share = np.stack([1 - b[ok] - c[ok], b[ok], c[ok]], 1)[..., None]
        im[y[ok], x[ok]] = np.clip((colours[s.faces[on[t[ok]]]] * share).sum(1) * 255 + .5, 0, 255).astype(np.uint8)
    return replace(s, pictures={**s.pictures, of: edged(im, s.uv, which)})


def without(s: Surface, gone: np.ndarray, of: np.ndarray, wide: float) -> Surface:
    """A surface without some triangles that stand out of it, each piece (``of``) drawn back into where it leaves the rest, so that no hole is there."""
    from scipy.spatial import cKDTree

    stays, out = np.zeros(len(s.points), bool), np.zeros(len(s.points), bool)
    stays[s.faces[~gone]] = True
    out[s.faces[gone]] = True
    root = out & stays
    ends = np.unique(of[root])
    points, k = s.points.copy(), np.flatnonzero(out & ~stays & np.isin(of, ends))
    if len(k):  # what is at one piece's root alone counts for it: 10 is further than any head is wide
        r = np.flatnonzero(root)
        far = 10 * wide * np.searchsorted(ends, of)
        points[k] = s.points[r[cKDTree(np.c_[s.points[r], far[r]]).query(np.c_[s.points[k], far[k]])[1]]]
    keep = ~gone | np.isin(of[s.faces[:, 0]], ends)
    keep &= np.linalg.norm(across(points, s.faces), axis=1) > 1e-7 * wide ** 2
    return replace(s, points=points).only(keep)


def finer(s: Surface, where: np.ndarray, long: float, rounds: int = 6) -> tuple[Surface, np.ndarray]:
    """Every side longer than ``long`` that ends in a point of ``where`` halved, again and again: a line across large triangles needs points of its own.
    New points come after the old ones; also ``where`` for them."""
    for _ in range(rounds):
        f, n = s.faces, len(s.points)
        a, b = f, np.roll(f, -1, 1)  # side i goes from corner i to the next
        key = np.minimum(a, b) * n + np.maximum(a, b)
        many = (where[a] | where[b]) & (np.linalg.norm(s.points[a] - s.points[b], axis=2) > long)
        new = np.unique(key[many])
        if not len(new):
            break
        at = np.searchsorted(new, key)
        cut = new[np.minimum(at, len(new) - 1)] == key
        x, y = new // n, new % n
        mid, umid = at + n, (s.uv + np.roll(s.uv, -1, 1)) / 2
        out, uv, count = [f[~cut.any(1)]], [s.uv[~cut.any(1)]], cut.sum(1)
        for times, first, tris in ((1, lambda c: c.argmax(1), ((0, 3, 2), (3, 1, 2))), (2, lambda c: (c.argmin(1) + 1) % 3, ((3, 1, 4), (0, 3, 4), (0, 4, 2))),
                                   (3, lambda c: c.argmax(1) * 0, ((0, 3, 5), (3, 1, 4), (5, 4, 2), (3, 4, 5)))):
            k = np.flatnonzero(count == times)
            if len(k):
                r = (np.arange(3)[None] + first(cut[k])[:, None]) % 3
                p = np.concatenate([np.take_along_axis(f[k], r, 1), np.take_along_axis(mid[k], r, 1)], 1)
                u = np.concatenate([np.take_along_axis(s.uv[k], r[..., None], 1), np.take_along_axis(umid[k], r[..., None], 1)], 1)
                for t in tris:
                    out.append(p[:, t]), uv.append(u[:, t])
        more = lambda v: np.concatenate([v, (v[x] + v[y]) / 2])  # noqa: B023, E731
        s = replace(s, points=more(s.points), faces=np.concatenate(out), uv=np.concatenate(uv), bones=None if s.bones is None else more(s.bones),
                    shapes={k: more(v) for k, v in s.shapes.items()})
        where = np.concatenate([where, where[x] | where[y]])
    return s, where


def sliced(s: Surface, level: np.ndarray, *values: np.ndarray):
    """A surface cut along the line where ``level``, a number for each point, is 0, so that the line is smooth and not one of its old edges.
    New points come after the old ones. Also ``level`` and other values of its points, as far as the new ones have them."""
    g, f, uv = level.astype(float).copy(), s.faces, s.uv
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    for a, b in (e.T, e[:, ::-1].T):  # a line that passes beside a point goes through it
        k = (g[a] * g[b] < 0) & (np.abs(g[a]) < .15 * np.abs(g[a] - g[b]))
        g[a[k]] = 0
    sign = np.sign(g)[f]
    lone, half = np.full(len(f), -1), np.full(len(f), -1)
    for i in range(3):
        a, b, c = sign[:, i], sign[:, (i + 1) % 3], sign[:, (i + 2) % 3]
        lone[(a * b < 0) & (a * c < 0)] = i
        half[(a == 0) & (b * c < 0)] = i
    n, keys = len(s.points), []

    def turned(i, k):
        r = (np.arange(3)[None] + i[k][:, None]) % 3
        return np.take_along_axis(f[k], r, 1).T, np.take_along_axis(uv[k], r[..., None], 1).transpose(1, 0, 2)

    def between(a, ua, b, ub):
        key = np.minimum(a, b) * n + np.maximum(a, b)
        keys.append(key)
        w = (g[a] / (g[a] - g[b]))[:, None]
        return -1 - key, ua * (1 - w) + ub * w

    stay = (lone < 0) & (half < 0)
    out, places_ = [f[stay]], [uv[stay]]
    k = np.flatnonzero(lone >= 0)
    (a, b, c), (ua, ub, uc) = turned(lone, k)
    (p, up), (q, uq) = between(a, ua, b, ub), between(a, ua, c, uc)
    for t, u in (((a, p, q), (ua, up, uq)), ((p, b, c), (up, ub, uc)), ((p, c, q), (up, uc, uq))):
        out.append(np.stack(t, 1)), places_.append(np.stack(u, 1))
    k = np.flatnonzero(half >= 0)
    (a, b, c), (ua, ub, uc) = turned(half, k)
    p, up = between(b, ub, c, uc)
    for t, u in (((a, b, p), (ua, ub, up)), ((a, p, c), (ua, up, uc))):
        out.append(np.stack(t, 1)), places_.append(np.stack(u, 1))
    f, uv = np.concatenate(out), np.concatenate(places_)
    keys = np.unique(np.concatenate(keys))
    x, y = keys // n, keys % n
    w = g[x] / np.where(g[x] == g[y], 1, g[x] - g[y])
    f = np.where(f < 0, n + np.searchsorted(keys, -1 - f), f)

    def more(v):
        t = w.reshape(-1, *[1] * (v.ndim - 1))
        return np.concatenate([v, v[x] & v[y] if v.dtype == bool else v[x] * (1 - t) + v[y] * t])

    new = replace(s, points=more(s.points), faces=f, uv=uv, bones=None if s.bones is None else more(s.bones), shapes={k: more(v) for k, v in s.shapes.items()})
    return new, np.concatenate([g, np.zeros(len(keys))]), *(more(v) for v in values)
