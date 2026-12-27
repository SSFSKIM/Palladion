"""Pictures of a thinned mesh, painted anew from the rich one: where each point of the picture lies on the thin surface, the rich
one beside it is found, and what it wears there is written down, with the way its surface looks."""

from __future__ import annotations

import io
from functools import partial
from threading import Lock
from typing import Callable, NamedTuple

import numpy as np

from .glb import Unread
from .rays import Rays, across, dot, in_parts, unit

PAINT = {"baseColorTexture", "emissiveTexture", "diffuseTexture", "sheenColorTexture", "specularColorTexture", "specularGlossinessTexture"}
NORMAL = {"normalTexture", "clearcoatNormalTexture"}
_LINEAR = np.where(np.arange(256) <= 10, np.arange(256) / 255 / 12.92, ((np.arange(256) / 255 + 0.055) / 1.055) ** 2.4).astype(np.float32)
_PLAIN = (np.arange(256) / 255).astype(np.float32)
MOST_PIXELS = 1 << 28


def meaning(name: str) -> str:
    return "paint" if name in PAINT else "normal" if name in NORMAL else "data"


def opened(data: bytes) -> np.ndarray:
    """A picture's points, (height, width, 3 or 4) of 8 bits: 4 where something shows through it."""
    from PIL import Image

    try:
        with Image.open(io.BytesIO(data), formats=("PNG", "JPEG", "WEBP", "AVIF")) as im:
            if im.width * im.height > MOST_PIXELS:
                raise ValueError(f"{im.width} x {im.height} is too large")
            if im.mode.startswith("I"):  # 16 bits
                im = Image.fromarray((np.asarray(im) >> 8).astype("u1"))
            pixels = np.asarray(im.convert("RGBA" if im.mode in ("RGBA", "LA", "PA") or "transparency" in im.info else "RGB"))
            return pixels[..., :3] if pixels.shape[2] == 4 and pixels[..., 3].min() == 255 else pixels
    except Exception as e:  # noqa: BLE001 - whatever a broken picture raises
        raise Unread(f"has a picture that can't be read: {e}") from None


def written(points: np.ndarray, level: int = 4) -> bytes:
    from PIL import Image

    out = io.BytesIO()
    Image.fromarray(points).save(out, "PNG", compress_level=level)
    return out.getvalue()


def encoded(v: np.ndarray) -> np.ndarray:
    v = np.clip(v, 0, 1)
    return np.where(v <= 0.0031308, 12.92 * v, 1.055 * v ** (1 / 2.4) - 0.055)


def whole(v: np.ndarray) -> np.ndarray:
    return np.rint(np.clip(v, 0, 1) * 255).astype(np.uint8)


class Worn(NamedTuple):
    """A picture and how a material wears it."""

    pixels: np.ndarray
    uv_set: int
    wrap: tuple[int, int]
    means: str
    strength: float = 1.0

    @property
    def channels(self) -> int:
        """4, or 3 for one that lets nothing through."""
        return 4 if self.pixels.shape[2] == 4 and self.means != "normal" else 3

    def at(self, uv: np.ndarray) -> np.ndarray:
        """Its values there, linear, a column a channel, each between the four points about the place."""
        h, w = self.pixels.shape[:2]
        x, y = uv[:, 0] * w - 0.5, uv[:, 1] * h - 0.5
        i, j = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
        fx, fy = (x - i).astype(np.float32)[:, None], (y - j).astype(np.float32)[:, None]
        i0, i1, j0, j1 = _round(i, w, self.wrap[0]), _round(i + 1, w, self.wrap[0]), _round(j, h, self.wrap[1]), _round(j + 1, h, self.wrap[1])
        flat, many = self.pixels.reshape(-1, self.pixels.shape[2]), self.channels
        out = np.zeros((len(uv), many), "f4")
        for a, b, share in ((i0, j0, (1 - fx) * (1 - fy)), (i1, j0, fx * (1 - fy)), (i0, j1, (1 - fx) * fy), (i1, j1, fx * fy)):
            v = flat[b * w + a, :many]
            if self.means == "paint":
                if many == 4:
                    out[:, 3:] += _PLAIN[v[:, 3:]] * share
                out[:, :3] += _LINEAR[v[:, :3]] * share
            else:
                share /= 255
                out += v * share
        return out


def _round(i: np.ndarray, n: int, wrap: int) -> np.ndarray:
    if wrap == 33071:
        return np.clip(i, 0, n - 1)
    if wrap == 33648:
        i = np.mod(i, 2 * n)
        return np.where(i < n, i, 2 * n - 1 - i)
    return np.mod(i, n)


class Rich(NamedTuple):
    """What is painted from; all but the triangles' places is by corner, (m, 3, k)."""

    points: np.ndarray  # (m, 3, 3)
    normals: np.ndarray
    tangents: np.ndarray | None
    uvs: dict[int, np.ndarray]
    colours: np.ndarray | None
    patch: np.ndarray  # (m,): whether it closes a hole, and so wears nothing


class Thin(NamedTuple):
    points: np.ndarray
    faces: np.ndarray
    normals: np.ndarray
    tangents: np.ndarray | None
    uv: np.ndarray  # from 0 to 1, v downwards


def covered(uv: np.ndarray, faces: np.ndarray, width: int, height: int, part: int = 1 << 16) -> list[Callable[[], tuple]]:
    """The points of a picture whose middles lie on triangles laid over it (``uv`` in its points), in parts that are worked out when
    called: column, row, which triangle, and the shares of its second and third corner."""
    p = uv[faces].astype(float)
    a, b, c = p[:, 0], p[:, 1], p[:, 2]
    area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    first = np.ceil(p[:, :, 1].min(1) - 0.5).astype(np.int64)
    rows = np.where(area != 0, np.floor(p[:, :, 1].max(1) - 0.5).astype(np.int64) - first + 1, 0)
    f = np.repeat(np.arange(len(faces)), rows)
    y = first[f] + np.arange(len(f)) - np.repeat(np.cumsum(rows) - rows, rows)
    # Along a row, each side says from where, or up to where, one is within it.
    low, high = p[f, :, 0].min(1), p[f, :, 0].max(1)
    for k in range(3):
        s, e = p[f, k], p[f, (k + 1) % 3]
        dy = e[:, 1] - s[:, 1]
        level = dy == 0
        x = s[:, 0] + (y + 0.5 - s[:, 1]) * (e[:, 0] - s[:, 0]) / np.where(level, 1, dy)
        left = ((dy < 0) == (area[f] > 0)) & ~level
        low, high = np.where(left, np.maximum(low, x), low), np.where(left | level, high, np.minimum(high, x))
    first = np.ceil(low - 0.5).astype(np.int64)
    count = np.maximum(np.floor(high - 0.5).astype(np.int64) - first + 1, 0)
    ends = np.cumsum(count)
    cuts = [0, *np.searchsorted(ends, np.arange(part, ends[-1] if len(ends) else 0, part)).tolist(), len(count)]

    def points(i: int, j: int) -> tuple:
        n = count[i:j]
        t, row = np.repeat(f[i:j], n), np.repeat(y[i:j], n)
        x = np.repeat(first[i:j], n) + np.arange(len(t)) - np.repeat(np.cumsum(n) - n, n)
        px, py = x + 0.5 - a[t, 0], row + 0.5 - a[t, 1]
        second = (px * (c[t, 1] - a[t, 1]) - py * (c[t, 0] - a[t, 0])) / area[t]
        third = (py * (b[t, 0] - a[t, 0]) - px * (b[t, 1] - a[t, 1])) / area[t]
        return x, row, t, second, third

    return [partial(points, i, j) for i, j in zip(cuts, cuts[1:]) if count[i:j].any()]


def _rim(uv: np.ndarray, faces: np.ndarray, free: np.ndarray) -> tuple:
    """The points of a picture that a place on the triangles still takes in, though none lies over their middles (``free``), each
    with the nearest place on the edge of its own piece of the layout: what ``covered`` gives. A piece that is narrower than a
    point has only these."""
    height, width = free.shape
    ends = np.sort(np.stack([faces, np.roll(faces, -1, 1)], 2).reshape(-1, 2), 1)
    _, first, many = np.unique(ends[:, 0] * len(uv) + ends[:, 1], return_index=True, return_counts=True)
    t, k = np.divmod(first[many == 1], 3)
    a, b = uv[faces[t, k]], uv[faces[t, (k + 1) % 3]]
    steps = np.ceil(np.abs(b - a).max(1) * 4).astype(np.int64) + 1
    of = np.repeat(np.arange(len(t)), steps + 1)
    along = (np.arange(len(of)) - np.repeat(np.cumsum(steps + 1) - steps - 1, steps + 1)) / steps[of]
    q = a[of] * (1 - along[:, None]) + b[of] * along[:, None]
    x, y = (np.floor(q[:, i, None] - 0.5).astype(np.int64) + np.array(d) for i, d in ((0, (0, 1, 0, 1)), (1, (0, 0, 1, 1))))
    of, far = np.repeat(np.arange(len(q)), 4), ((x + 0.5 - q[:, :1]) ** 2 + (y + 0.5 - q[:, 1:]) ** 2).ravel()
    x, y = x.ravel(), y.ravel()
    keep = np.flatnonzero((x >= 0) & (y >= 0) & (x < width) & (y < height))
    keep = keep[free[y[keep], x[keep]]]
    keep = keep[np.argsort(far[keep], kind="stable")]
    keep = keep[np.unique(y[keep] * width + x[keep], return_index=True)[1]]
    edge, along = np.repeat(np.arange(len(t)), steps + 1)[of[keep]], along[of[keep]]
    share = np.zeros((len(keep), 3))
    share[np.arange(len(keep)), k[edge]], share[np.arange(len(keep)), (k[edge] + 1) % 3] = 1 - along, along
    return x[keep], y[keep], t[edge], share[:, 1], share[:, 2]


def _mixed(corners: np.ndarray, second: np.ndarray, third: np.ndarray) -> np.ndarray:
    s, t = second[:, None].astype(corners.dtype), third[:, None].astype(corners.dtype)
    return corners[:, 0] * (1 - s - t) + corners[:, 1] * s + corners[:, 2] * t


class Beside:
    """Finds the rich surface beside a place of the thin one: straight out or in, whichever is nearer and looks the same way;
    else the nearest there is."""

    def __init__(self, rich: Rich, reach: float):
        self.points, self.reach, self.tree = rich.points, reach, None
        flat = rich.points.reshape(-1, 3)
        faces = np.arange(len(flat)).reshape(-1, 3)
        self.normal, self.rays, self.lock = unit(across(flat, faces)), Rays(flat, faces), Lock()

    def __call__(self, p: np.ndarray, n: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        face, far = np.full(len(p), -1), np.full(len(p), np.inf)
        second, third = np.zeros(len(p)), np.zeros(len(p))
        lift = self.reach * 1e-3
        for sign in (1, -1):
            hit = self.rays.cast(p - sign * lift * n, sign * n, self.reach + lift)
            good = (hit.face >= 0) & (np.abs(hit.far - lift) < far)
            good[good] = dot(self.normal[hit.face[good]], n[good]) > 0.2
            face[good], far[good], second[good], third[good] = hit.face[good], np.abs(hit.far[good] - lift), hit.second[good], hit.third[good]
        lost = np.flatnonzero(face < 0)
        if len(lost):
            face[lost], second[lost], third[lost] = self._nearest(p[lost], n[lost])
        return face, second, third

    def _nearest(self, p: np.ndarray, n: np.ndarray, among: int = 12):
        from scipy.spatial import cKDTree

        with self.lock:
            self.tree = self.tree or cKDTree(self.points.mean(1))
        among = min(among, len(self.points))
        _, near = self.tree.query(p, k=among)
        near = near.reshape(-1)
        q = np.repeat(p, among, 0)
        s, t, far = _nearest_on(self.points[near], q)
        far = far + np.where(dot(self.normal[near], np.repeat(n, among, 0)) > 0, 0, 4 * self.reach)
        best = far.reshape(-1, among).argmin(1) + np.arange(len(p)) * among
        return near[best], s[best], t[best]


def _nearest_on(tri: np.ndarray, p: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The place on a triangle that is nearest to a point, by the shares of its second and third corner, and how far."""
    a, u, v = tri[:, 0], tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]
    w = p - a
    uu, uv, vv, wu, wv = dot(u, u), dot(u, v), dot(v, v), dot(w, u), dot(w, v)
    det = uu * vv - uv * uv
    det = np.where(det > 0, det, 1)
    s, t = (vv * wu - uv * wv) / det, (uu * wv - uv * wu) / det
    inside = (s >= 0) & (t >= 0) & (s + t <= 1)
    best = np.where(inside, dot(w - s[:, None] * u - t[:, None] * v, w - s[:, None] * u - t[:, None] * v), np.inf)
    s, t = np.where(inside, s, 0), np.where(inside, t, 0)
    for e0, e, make in ((np.zeros_like(w), u, lambda k: (k, 0 * k)), (np.zeros_like(w), v, lambda k: (0 * k, k)), (u, v - u, lambda k: (1 - k, k))):
        d = w - e0
        size = dot(e, e)
        k = np.clip(dot(d, e) / np.where(size > 0, size, 1), 0, 1)
        off = d - k[:, None] * e
        far = dot(off, off)
        nearer = far < best
        s1, t1 = make(k)
        s, t, best = np.where(nearer, s1, s), np.where(nearer, t1, t), np.where(nearer, far, best)
    return s, t, np.sqrt(best)


def looks(rich: Rich, bumps: Worn | None, f: np.ndarray, second: np.ndarray, third: np.ndarray) -> np.ndarray:
    """Which way the rich surface looks there, its own normal map counted."""
    n = unit(_mixed(rich.normals[f], second, third))
    if bumps is None or rich.tangents is None:
        return n
    m = bumps.at(_mixed(rich.uvs[bumps.uv_set][f], second, third))[:, :3] * 2 - 1
    tangent = rich.tangents[f]
    t = unit(_mixed(tangent[:, :, :3], second, third))
    b = np.cross(n, t) * tangent[:, :1, 3]
    k = np.where(rich.patch[f], 0, bumps.strength)[:, None]
    return unit(k * (t * m[:, :1] + b * m[:, 1:2]) + n * np.where(k > 0, m[:, 2:3], 1))


def painted(pairs: list[tuple[Rich, Thin, float]], worn: list[Worn], bumps: Worn | None, width: int, height: int, *, relief: bool, colours: bool,
            times: int) -> tuple[list[np.ndarray], np.ndarray | None]:
    """Each picture of ``worn`` over the thin meshes' layout, and the normal map if ``relief``, which takes in
    ``bumps``, the one there was; ``times`` places a side of each point of the picture are looked at. ``colours``: the points' own go
    into the first picture (a white one where the material has none). ``pairs`` say how far apart the two surfaces may be."""
    count = width * height
    sums = [np.zeros((4 if colours and i == 0 else w.channels, count), "f4") for i, w in enumerate(worn)]
    paint, normal, lay = np.zeros(count, "f4"), np.zeros((3, count), "f4"), np.zeros(count, "f4")
    lock = Lock()
    for rich, thin, reach in pairs:
        beside = Beside(rich, reach)
        thin = thin._replace(faces=thin.faces[np.argsort(thin.uv[thin.faces, 1].min(1), kind="stable")])  # so a part is a band of the picture

        def some(part: Callable[[], tuple]) -> None:
            x, y, t, second, third = part = part()
            good = (x >= 0) & (y >= 0) & (x < width * times) & (y < height * times)
            x, y, t, second, third = (v[good] for v in part)
            if not len(x):
                return
            c = thin.faces[t]
            second, third = (v * 0.998 + 0.002 / 3 for v in (second, third))  # a ray from the very edge may go by it
            p, n = _mixed(thin.points[c], second, third), unit(_mixed(thin.normals[c], second, third))
            f, s, r = beside(p, n)
            texel = y // times * width + x // times
            low = int(texel.min())
            texel = texel - low
            span = int(texel.max()) + 1
            told = []
            wears = np.where(rich.patch[f], np.float32(0), np.float32(1))
            for i, w in enumerate(worn):
                v = w.at(_mixed(rich.uvs[w.uv_set][f], s, r)) if w.uv_set in rich.uvs else np.ones((len(f), w.channels), "f4")
                if colours and i == 0:
                    v = np.concatenate([v, np.ones((len(v), 4 - v.shape[1]), "f4")], 1)
                    v = v if rich.colours is None else v * _mixed(rich.colours[f], s, r)
                told.append((sums[i], v * wears[:, None]))
            if relief:
                at = looks(rich, bumps, f, s, r)
                tangent = unit(_mixed(thin.tangents[c][:, :, :3], second, third))
                b = np.cross(n, tangent) * thin.tangents[c][:, 0, 3:]
                lean, up, along = dot(tangent, n), dot(at, n), dot(at, tangent)
                whole_ = np.maximum(1 - lean * lean, 1e-6)
                v = np.stack([(along - lean * up) / whole_, dot(at, b) / np.maximum(dot(b, b), 1e-6), np.maximum((up - lean * along) / whole_, 0.02)], 1)
                told.append((normal, unit(v)))
            told = [(to, [np.bincount(texel, v[:, k], span) for k in range(v.shape[1])]) for to, v in told]
            a, b_ = np.bincount(texel, wears, span), np.bincount(texel, minlength=span)
            with lock:
                for to, v in told:
                    for k, its in enumerate(v):
                        to[k, low:low + span] += its
                paint[low:low + span] += a
                lay[low:low + span] += b_

        parts = covered(thin.uv * (width * times, height * times), thin.faces, width * times, height * times)
        in_parts(lambda s: [some(p) for p in parts[s]], len(parts), 1)
        x, y, *rest = _rim(thin.uv * (width, height), thin.faces, lay.reshape(height, width) == 0)
        some(lambda: (x * times, y * times, *rest))
    fill, everywhere = _spread(paint.reshape(height, width) > 0), _spread(lay.reshape(height, width) > 0)
    out = []
    for w, s in zip(worn, sums):
        v = fill(s.T / np.maximum(paint, 1)[:, None])
        if w.means == "paint":
            v[..., :3] = encoded(v[..., :3])
        out.append(whole(v))
    if not relief:
        return out, None
    v = everywhere(unit(normal.T))
    v[~v.any(2)] = (0, 0, 1)
    return out, whole(unit(v) * 0.5 + 0.5)


def _spread(there: np.ndarray, reach: int = 16):
    """Carries what is there over the gaps beside it, so that nothing foreign shows at an edge or from afar; the rest is its mean."""
    from scipy.ndimage import distance_transform_edt

    if there.any():
        far, at = distance_transform_edt(~there, return_indices=True)
        near = far <= reach
        source = (at[0] * there.shape[1] + at[1])[near]

    def fill(flat: np.ndarray) -> np.ndarray:
        out = np.zeros((*there.shape, flat.shape[1]), "f4")
        if there.any():
            out[:] = flat[there.ravel()].mean(0)
            out[near] = flat[source]
        return out

    return fill


def smaller(pixels: np.ndarray, means: str, most: int, uses: list[tuple[np.ndarray, np.ndarray]]) -> np.ndarray:
    """A picture brought within ``most`` a side: each point is the mean of those under it that a triangle wears (``uses``: coordinates
    in the picture, v downwards, and faces), so that nothing of the ground between comes in."""
    h, w = pixels.shape[:2]
    scale = min(1, most / max(h, w))
    height, width = max(1, round(h * scale)), max(1, round(w * scale))
    there = np.zeros((h, w), bool)
    for uv, faces in uses:
        for part in covered(uv * (w, h), faces, w, h):
            x, y, *_ = part()
            there[y % h, x % w] = True
    if not there.any():
        there[:] = True
    many = pixels.shape[2]
    v = (_LINEAR if means == "paint" else _PLAIN)[pixels]
    v[..., 3:] = _PLAIN[pixels[..., 3:]]
    if means == "normal":
        v[..., :3] = v[..., :3] * 2 - 1
    down, along = _shares(h, height), _shares(w, width)
    share = (down @ there.astype(np.float32)) @ along.T
    v = np.stack([(down @ (v[..., k] * there)) @ along.T for k in range(many)], 2) / np.maximum(share, 1e-6)[..., None]
    v = _spread(share > 1e-3)(v.reshape(-1, many))
    if means == "normal":
        v[..., :3] = unit(v[..., :3]) * 0.5 + 0.5
    elif means == "paint":
        v[..., :3] = encoded(v[..., :3])
    return whole(v)


def _shares(old: int, new: int):
    """How much each of the old points has in each of the new, as a sparse table."""
    from scipy.sparse import csr_matrix

    step = old / new
    first = np.floor(np.arange(new) * step).astype(np.int64)
    many = int(np.ceil(step)) + 1
    i = np.repeat(np.arange(new), many)
    j = (first[:, None] + np.arange(many)).ravel()
    share = np.minimum(j + 1, (i + 1) * step) - np.maximum(j, i * step)
    good = (share > 1e-9) & (j < old)
    return csr_matrix((share[good].astype(np.float32), (i[good], j[good])), (new, old))
