"""A mesh whose points are data over time (package.fbs SampledMesh): the order its points and triangles are kept in, and each
moment as a block that the card reads as it lies (cpp/ir/include/palladion/ir/shape_block.h), written into the blob store as
it comes. Where each moment has triangles of its own, those are a file beside it (resources.fbs ShapeMesh)."""

from __future__ import annotations

import os
from collections import deque
from dataclasses import dataclass, field

import numpy as np

from palladion.expr import call_site
from palladion.ir import schema_fb as fb
from palladion.ir.builder import builder

from . import meshes, stored

GROUP = 64
MOST_VALUES = 4
HEAD = np.dtype([("magic", "S24"), ("points", "<u4"), ("values", "<u4"), ("places", "<u4"), ("speeds", "<u4"), ("normals", "<u4"),
                 ("value_form", "<u4"), ("low", "<f4", 3), ("high", "<f4", 3), ("value_low", "<f4", 4), ("value_high", "<f4", 4),
                 ("groups_at", "<u8"), ("places_at", "<u8"), ("speeds_at", "<u8"), ("normals_at", "<u8"), ("values_at", "<u8"),
                 ("bytes", "<u8"), ("none", "<u4", 26)])
GROUPS = np.dtype([("low", "<f4", 3), ("step", "<f4"), ("middle", "<f4", 3), ("speed_step", "<f4")])
assert HEAD.itemsize == 256 and GROUPS.itemsize == 32


def refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("SURFACE_MESH_INVALID", message, *call_site())


# ---- the order


def near_order(at: np.ndarray, each: int) -> np.ndarray:
    """An order of the places in which every `each` that follow one another are a small box of them: all are halved across their
    longest side, and each half again, down to 8, so that triangles in the order of their points lie together in small runs too.
    A curve through space would leave a surface and come back to it elsewhere."""
    order = np.arange(len(at))
    low = at.min(0)
    cell = ((at - low) * (4294967295.0 / (float((at.max(0) - low).max()) or 1.0))).astype(np.uint64)
    starts, groups = np.zeros(1, np.int64), np.array([-(-len(at) // each)])  # of each part, and the groups it has
    while each > 8 or (groups > 1).any():
        if (groups <= 1).all():  # within each of them
            groups, each = -(-np.diff(np.r_[starts, len(at)]) // 8), 8
            continue
        own = cell[order]
        wide = np.maximum.reduceat(own, starts) - np.minimum.reduceat(own, starts)
        part = np.repeat(np.arange(len(starts)), np.diff(np.r_[starts, len(at)]))
        along = own[np.arange(len(at)), wide.argmax(1)[part]]
        order = order[np.argsort(part.astype(np.uint64) << np.uint64(32) | along, kind="stable")]
        left = (groups + 1) // 2
        starts = np.stack([starts, starts + left * each], 1).reshape(-1)
        groups = np.stack([left, groups - left], 1).reshape(-1)
        there = groups > 0
        starts, groups = starts[there], groups[there]
    return order


def _joined(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """One number for each pair of two whole numbers below 2^32, the same where both are."""
    return a.astype(np.uint64) << np.uint64(32) | b.astype(np.uint64)


def _alike(rows: np.ndarray) -> np.ndarray:
    """Of rows of numbers, for each a number that it has with those equal to it alone."""
    out = np.zeros(len(rows), np.int64)
    for k in range(rows.shape[1]):
        out = np.unique(_joined(out, np.unique(rows[:, k], return_inverse=True)[1].reshape(-1)), return_inverse=True)[1].reshape(-1)
    return out


@dataclass
class Constant:
    """What holds at every moment (resources.fbs ShapeMesh)."""

    numbers: np.ndarray  # per point the author's
    indices: np.ndarray  # n x 3, vertices
    vertices: np.ndarray  # per vertex its point
    shares: np.ndarray | None
    uvs: np.ndarray | None
    colors: np.ndarray | None
    spacing: np.ndarray = field(default=None, repr=False)  # of each group at the first moment
    uv_area: float = 0.0  # how much of u and v a square unit of it has then
    triangles: np.ndarray = field(default=None, repr=False)  # per triangle the author's number of it
    corners: np.ndarray = field(default=None, repr=False)  # per vertex a corner of the author's triangles where it is

    def source(self, values: np.ndarray) -> np.ndarray:
        """Per vertex what `values` say, a row for each of the author's points, or for each corner of the triangles."""
        return values.reshape(-1, values.shape[-1])[self.corners] if values.ndim == 3 else values[self.numbers][self.vertices]


def constant(points: np.ndarray, faces: np.ndarray, *, normals: str, crease: float | None, uvs, colors) -> Constant:
    """`points` at the first moment, in the author's order; `uvs` for each point, or for each corner of the triangles."""
    count, given = len(points), None
    tri = faces.astype(np.int64)
    if uvs is not None:
        given = np.asarray(uvs, np.float32)
        if given.ndim == 3 and given.shape == (*faces.shape, 2):
            given = given.reshape(-1, 2)
        elif given.shape != (count, 2):
            refuse(f"Mesh.from_samples(uvs=...) has the shape {given.shape}: give u, v for each of the {count} points, or for each corner, {len(faces)} x 3 x 2")
        if not np.isfinite(given).all():
            refuse("Mesh.from_samples(uvs=...) holds a value that is not finite")
    corner, share = tri.reshape(-1), None
    apart = given[:, :2] if given is not None and len(given) == len(corner) and np.ndim(uvs) == 3 else None
    if normals == "flat":
        source, name = corner, np.arange(len(corner))
        uv = apart if apart is not None else None if given is None else given[source]
    else:
        group = np.zeros(len(corner), np.int64)  # of a corner, which of its point's normals it has
        if crease is not None:
            _, t, n, source = meshes.smoothed(points, tri.astype(np.uint32), crease)
            if len(t) != len(tri):
                refuse("Mesh.from_samples(crease=...): a triangle has two corners in one place at the first moment, so it has no edge to measure. Leave crease= out")
            group = t.reshape(-1).astype(np.int64)
        if crease is None and apart is None:  # a vertex a point
            seen, name, source = None, corner, np.arange(count)
        else:
            key = _joined(corner, group)
            if apart is not None:
                key = _joined(np.unique(key, return_inverse=True)[1].reshape(-1), _alike(apart + 0.0))
            _, seen, name = np.unique(key, return_index=True, return_inverse=True)
            name, source = name.reshape(-1), corner[seen]
        uv = apart[seen] if apart is not None else None if given is None else given[source]
        # Whose normals are one: those of a point and a side of its creases, and of points that lie in one place, as where a
        # seam of the coordinates gives them twice.
        if apart is not None or uv is not None or crease is not None:
            side = np.zeros(len(source), np.int64) if crease is None else _alike(np.float32(n[group[seen]]))
            _, one, share = np.unique(_joined(_alike(points[source]), side), return_index=True, return_inverse=True)
            if np.bincount(share.reshape(-1)).max() > GROUP:  # a thing that begins as one place
                _, one, share = np.unique(_joined(source, side), return_index=True, return_inverse=True)
            share = share.reshape(-1)
            share = None if len(one) == len(source) else one[share]
    numbers = near_order(points, GROUP)
    at = np.empty(count, np.int64)
    at[numbers] = np.arange(count)
    # Vertices in the order of their points, and triangles in that of their first vertices.
    order = np.argsort(at[source], kind="stable")
    place = np.empty(len(source), np.int64)
    place[order] = np.arange(len(source))
    vertices, indices = at[source][order], place[name].reshape(-1, 3)
    drawn = np.argsort(indices.min(1), kind="stable")
    indices = indices[drawn]
    uv = None if uv is None else uv[order]
    share = None if share is None else place[share[order]]
    c = None
    if colors is not None:
        c = np.asarray(colors, np.float32)
        if len(c) != count:
            refuse(f"Mesh.from_samples(vertex_colors=...) has {len(c)} colours for {count} points")
        c = c[numbers][vertices]
    out = Constant(numbers, indices, vertices, share, uv, c)
    out.triangles, out.corners = drawn, np.empty(len(vertices), np.int64)
    out.corners[indices.reshape(-1)] = (3 * drawn[:, None] + np.arange(3)).reshape(-1)
    p = points[numbers][vertices[indices]]
    side = np.sqrt(((p - np.roll(p, 1, 1)) ** 2).sum(2)).max(1)
    groups = -(-count // GROUP)
    least = np.full(groups, np.inf)
    np.minimum.at(least, vertices[indices[:, 0]] // GROUP, side)
    out.spacing = least
    if uv is not None:
        sides, laid = np.diff(p, axis=1), np.diff(uv[indices].astype(np.float64), axis=1)
        area = float(np.sqrt((np.cross(sides[:, 0], sides[:, 1]) ** 2).sum(1)).sum())
        laid = float(np.abs(laid[:, 0, 0] * laid[:, 1, 1] - laid[:, 0, 1] * laid[:, 1, 0]).sum())
        out.uv_area = laid / area if area > 0 else 0.0
    return out


def mesh_bytes(emitter, c: Constant) -> bytes:
    plain = len(c.vertices) == len(c.numbers) and bool((c.vertices == np.arange(len(c.vertices))).all())
    fields = [(fb.ShapeMeshAddIndices, c.indices.reshape(-1).astype(np.uint32))]
    if not plain:
        fields.append((fb.ShapeMeshAddVertices, c.vertices.astype(np.uint32)))
    if c.shares is not None:
        fields.append((fb.ShapeMeshAddShares, c.shares.astype(np.uint32)))
    if not (c.numbers == np.arange(len(c.numbers))).all():
        fields.append((fb.ShapeMeshAddNumbers, c.numbers.astype(np.uint32)))
    for add, a in ((fb.ShapeMeshAddUvs, c.uvs), (fb.ShapeMeshAddColors, c.colors)):
        if a is not None:
            fields.append((add, a.reshape(-1).astype(np.float32)))

    def start(b):
        fb.ShapeMeshStart(b)
        fb.ShapeMeshAddPoints(b, len(c.numbers))

    return emitter._flat_resource(start, fields, fb.ShapeMeshEnd)


# ---- a moment


def _grouped(a: np.ndarray) -> np.ndarray:
    """n x 3 as groups x 64 x 3, the last filled with its last."""
    short = -len(a) % GROUP
    return (np.concatenate([a, np.repeat(a[-1:], short, 0)]) if short else a).reshape(-1, GROUP, a.shape[1])


def _padded(parts: list[bytes]) -> tuple[list[bytes], list[int], int]:
    out, at, where = [], HEAD.itemsize, []
    for p in parts:
        fill = -at % 256
        out.append(bytes(fill))
        where.append(at + fill)
        out.append(p)
        at += fill + len(p)
    end = -at % 4
    out.append(bytes(end))
    return out, where, at + end


@dataclass(frozen=True)
class Written:
    digest: str
    size: int
    low: tuple[float, float, float]
    high: tuple[float, float, float]
    error: float  # metres
    values: tuple[tuple[float, float], ...]  # the least and the greatest of each
    fastest: tuple[float, float, float]  # along each axis, a second
    faces: tuple[str, int, int, int] | None = None  # of a moment with triangles of its own: their digest and size, how many points and how many of them
    nothing: bool = False  # a moment at which there is nothing: its one triangle has no size, and its numbers say nothing


def block(c: Constant, place: np.ndarray, speed: np.ndarray | None, normal: np.ndarray | None, values: list[np.ndarray], *,
          exact: bool = False) -> tuple[bytes, np.ndarray, np.ndarray, float, tuple]:
    """A block's bytes, its box, the most that a place is off by, and its values' ranges. All in the author's order."""
    p = place[c.numbers].astype(np.float32)
    head = np.zeros((), HEAD)
    head["magic"], head["points"] = b"palladion.shape/1", len(p)
    streams: dict[str, bytes] = {}
    whole = _grouped(p)
    groups = np.zeros(len(whole), GROUPS)
    low = groups["low"] = whole.min(1)
    step = np.nextafter(((whole.astype(np.float64) - low[:, None]).max((1, 2)) / 65535).astype(np.float32), np.float32(np.inf))
    step[step < 1e-37] = 0
    groups["step"] = step
    floats = exact or bool((step > 1e-3 * c.spacing).mean() > 1e-3)
    if floats:
        head["places"], streams["places_at"], stored = 2, p.tobytes(), p
    else:
        with np.errstate(divide="ignore", invalid="ignore"):
            n = np.where(step[:, None, None] > 0, np.rint((whole.astype(np.float64) - low[:, None]) / step[:, None, None].astype(np.float64)), 0)
        n = np.minimum(n, 65535).astype("<u2")
        stored = (low[:, None] + n.astype(np.float32) * step[:, None, None]).reshape(-1, 3)[: len(p)]
        head["places"], streams["places_at"] = 1, n.reshape(-1, 3)[: len(p)].tobytes()
    error = float(np.sqrt(((stored.astype(np.float64) - place[c.numbers]) ** 2).sum(1)).max())
    if speed is not None:
        v = speed[c.numbers].astype(np.float32)
        if exact:
            head["speeds"], streams["speeds_at"] = 2, v.tobytes()
        else:
            g = _grouped(v)
            middle = groups["middle"] = (g.min(1) + g.max(1)) / 2
            away = g.astype(np.float64) - middle[:, None]
            s = np.nextafter((np.abs(away).max((1, 2)) / 1022).astype(np.float32), np.float32(np.inf))
            s[s < 1e-37] = 0
            groups["speed_step"] = s
            with np.errstate(divide="ignore", invalid="ignore"):
                n = np.where(s[:, None, None] > 0, away / s[:, None, None], 0)
            x, y, z = (np.rint(n[..., 0]) + 1024).astype(np.uint32), (np.rint(n[..., 1]) + 1024).astype(np.uint32), (np.rint(n[..., 2] / 2) + 512).astype(np.uint32)
            head["speeds"], streams["speeds_at"] = 1, (x | y << np.uint32(11) | z << np.uint32(22)).reshape(-1)[: len(p)].astype("<u4").tobytes()
    if head["places"] == 1 or head["speeds"] == 1:
        streams = {"groups_at": groups.tobytes(), **streams}
    if normal is not None:
        n = normal[c.numbers]
        n = n / np.maximum(np.abs(n).sum(1, keepdims=True), 1e-300)
        folded = (1 - np.abs(n[:, 1::-1])) * np.where(n[:, :2] >= 0, 1.0, -1.0)
        xy = np.rint(np.where(n[:, 2:] < 0, folded, n[:, :2]) * 32767).astype("<i2")
        head["normals"], streams["normals_at"] = 1, xy.tobytes()
    ranges = ()
    if values:
        bytes_ = all(v.dtype in (np.uint8, np.bool_) for v in values)
        most, kept = 255 if bytes_ else 65535, []
        ranges = tuple((float(v.min()), float(v.max())) for v in values)
        for k, v in enumerate(values):
            least, top = (0.0, 255.0) if bytes_ else ranges[k]
            head["value_low"][k], head["value_high"][k] = least, top
            of = v[c.numbers]
            kept.append(of.astype(np.uint8) if bytes_ else np.rint((of.astype(np.float64) - least) * (most / (top - least) if top > least else 0)).astype("<u2"))
        head["values"], head["value_form"], streams["values_at"] = len(values), 1 if bytes_ else 2, np.stack(kept, 1).tobytes()
    box = stored.min(0), stored.max(0)
    head["low"], head["high"] = box
    parts, where, size = _padded(list(streams.values()))
    for name, at in zip(streams, where, strict=True):
        head[name] = at
    head["bytes"] = size
    return head.tobytes() + b"".join(parts), *box, error, ranges


def moment(sample: Written) -> dict[str, np.ndarray]:
    """What `block` wrote, in the order it keeps the points: `place`, and `speed`, `normal` and `values`, n by how many, where it
    has them."""
    path = stored.kept.get(sample.digest)
    data = np.fromfile(path if path is not None else stored.store().get("sha256:" + sample.digest), np.uint8)
    head = data[: HEAD.itemsize].view(HEAD)[0]
    n = int(head["points"])
    part = lambda name, kind, width=1: data[int(head[name]): int(head[name]) + n * width * np.dtype(kind).itemsize].view(kind).reshape(n, -1)  # noqa: E731
    groups = np.repeat(data[int(head["groups_at"]):][: GROUPS.itemsize * -(-n // GROUP)].view(GROUPS), GROUP)[:n] if head["groups_at"] else None
    if head["places"] == 2:
        out = {"place": part("places_at", "<f4", 3)}
    else:
        out = {"place": groups["low"] + part("places_at", "<u2", 3).astype(np.float32) * groups["step"][:, None]}
    if head["speeds"] == 2:
        out["speed"] = part("speeds_at", "<f4", 3)
    elif head["speeds"]:
        w = part("speeds_at", "<u4")[:, 0]
        n3 = np.stack([(w & 2047).astype(np.float32) - 1024, (w >> 11 & 2047).astype(np.float32) - 1024, ((w >> 22).astype(np.float32) - 512) * 2], 1)
        out["speed"] = groups["middle"] + n3 * groups["speed_step"][:, None]
    if head["normals"]:
        xy = part("normals_at", "<i2", 2) / np.float32(32767)
        z = 1 - np.abs(xy).sum(1)
        flat = np.where((z < 0)[:, None], (1 - np.abs(xy[:, ::-1])) * np.where(xy >= 0, 1, -1), xy)
        m = np.column_stack([flat, z])
        out["normal"] = m / np.linalg.norm(m, axis=1, keepdims=True)
    if count := int(head["values"]):
        top = 255 if head["value_form"] == 1 else 65535
        low, high = head["value_low"][:count], head["value_high"][:count]
        out["values"] = low + part("values_at", "u1" if top == 255 else "<u2", count).astype(np.float32) * ((high - low) / top)
    return out


@dataclass
class Shape:
    """The record of a surface whose points are data over time: `core.Surface.shape`."""

    constant: Constant | None  # None: each moment has triangles of its own
    samples: list[Written]
    step: int  # flicks
    carried: bool
    names: tuple[str, ...]  # of its values

    @property
    def error(self) -> float:
        return max(s.error for s in self.samples)

    def value_range(self, name: str) -> tuple[float, float]:
        k = self.names.index(name)
        return min(s.values[k][0] for s in self.there), max(s.values[k][1] for s in self.there)

    @property
    def there(self) -> list[Written]:
        """The moments at which there is something of it, or all where there never is."""
        return [s for s in self.samples if not s.nothing] or self.samples


def _in_turn(work, moments) -> list:
    """What `work` makes of each, in their order, by some threads, few of them ahead."""
    from concurrent.futures import ThreadPoolExecutor  # which brings `queue`: not before a script asks for this (test_preview.py)

    workers, out = max(1, min(6, (os.cpu_count() or 2) // 2)), []
    with ThreadPoolExecutor(workers) as pool:
        running: deque = deque()
        for m in moments:
            running.append(pool.submit(work, m))
            while len(running) >= workers + 1:
                out.append(running.popleft().result())
        out.extend(r.result() for r in running)
    return out


def write_blocks(moments, c: Constant, seconds: float, *, exact: bool, sliding: bool = False) -> list[Written]:
    """`moments` gives a dict for each: place, and velocity, normal and values where there are some. Each is a file of the store
    before many more are asked for. Where there are no velocities they are made from the moments beside it, but of a grid that
    the thing slides through, whose points' ways are not its own."""
    where = stored.store()

    def one(of) -> Written:
        m, before, after = of
        speed = m.get("velocity")
        if speed is None and not sliding and (before is not None or after is not None):
            a, b = before if before is not None else m["place"], after if after is not None else m["place"]
            speed = (b - a) / (seconds * ((before is not None) + (after is not None)))
        return _written(where, c, m, speed, exact)

    def beside():
        last, now, rest = None, None, iter(moments)
        now = next(rest)
        while now is not None:
            after = next(rest, None)
            yield now, None if last is None else last["place"], None if after is None else after["place"]
            last, now = now, after

    return _in_turn(one, beside())


def _put(where, data: bytes) -> str:
    """The digest of a file, which is then in the store."""
    import hashlib

    digest = hashlib.sha256(data).hexdigest()
    stored.put(where, digest, data)
    return digest


def _written(where, c: Constant, m: dict, speed, exact: bool, faces: tuple | None = None) -> Written:
    data, low, high, error, ranges = block(c, m["place"], speed, m.get("normal"), m["values"], exact=exact)
    fastest = np.zeros(3) if speed is None else np.abs(speed).max(0) * 1.002  # as it is kept
    return Written(_put(where, data), len(data), tuple(map(float, low)), tuple(map(float, high)), error, ranges, tuple(map(float, fastest)), faces, m.get("nothing", False))


def write_own(moments, *, normals: str, crease: float | None, exact: bool) -> list[Written]:
    """The same of moments that each have triangles of their own, `faces`, n x 3. Every point brings its normal."""
    where = stored.store()

    def one(m: dict) -> Written:
        place, tri, normal = m["place"], m["faces"].astype(np.int64), m.get("normal")
        if normal is None:
            m = dict(m)
            if normals == "flat":
                source, normal = tri.reshape(-1), np.repeat(_across(place, tri), 3, 0)
                tri = np.arange(len(source)).reshape(-1, 3)
            elif crease is not None:
                _, t, normal, source = meshes.smoothed(place, tri.astype(np.uint32), crease)
                tri = t.astype(np.int64)
            else:
                source, normal = None, _round(place, tri)
            if source is not None:
                m["values"] = [v[source] for v in m["values"]]
                place = m["place"] = place[source]
                if m.get("velocity") is not None:
                    m["velocity"] = m["velocity"][source]
            m["normal"] = normal
        numbers = near_order(place, GROUP)
        at = np.empty(len(place), np.int64)
        at[numbers] = np.arange(len(place))
        tri = at[tri]
        tri = tri[np.argsort(tri.min(1), kind="stable")]
        c = Constant(numbers, tri, np.arange(len(place)), None, None, None)
        side = np.sqrt(((place[numbers][tri] - place[numbers][np.roll(tri, 1, 1)]) ** 2).sum(2)).max(1)
        c.spacing = np.full(-(-len(place) // GROUP), np.inf)
        np.minimum.at(c.spacing, tri[:, 0] // GROUP, side)
        data = _own_faces(len(place), tri)
        return _written(where, c, m, m.get("velocity"), exact, (_put(where, data), len(data), len(place), len(tri)))

    return _in_turn(one, moments)


def _across(place: np.ndarray, tri: np.ndarray, unit: bool = True) -> np.ndarray:
    """What stands on each triangle: a unit, or as long as twice its area."""
    a, b, c = (place[tri[:, k]] for k in range(3))
    n = np.cross(b - a, c - a)
    return n / np.maximum(np.sqrt((n * n).sum(1, keepdims=True)), 1e-300) if unit else n


def _round(place: np.ndarray, tri: np.ndarray) -> np.ndarray:
    """At each point the mean of its triangles' normals, by their areas; upward where there is none."""
    n, each = _across(place, tri, False), np.zeros_like(place)
    for k in range(3):
        for a in range(3):
            each[:, a] += np.bincount(tri[:, k], n[:, a], len(place))
    long = np.sqrt((each * each).sum(1, keepdims=True))
    return np.where(long > 0, each / np.maximum(long, 1e-300), (0., 0., 1.))


def _own_faces(points: int, tri: np.ndarray) -> bytes:
    b = builder(1024 + 4 * tri.size)
    b.ForceDefaults(True)
    indices = b.CreateNumpyVector(tri.reshape(-1).astype(np.uint32))
    fb.ShapeMeshStart(b)
    fb.ShapeMeshAddPoints(b, points)
    fb.ShapeMeshAddIndices(b, indices)
    fb.ShapeMeshAddBare(b, True)
    b.Finish(fb.ShapeMeshEnd(b))
    return bytes(b.Output())


NOTHING = dict(place=np.zeros((3, 3)), normal=np.tile((0., 0., 1.), (3, 1)), faces=np.arange(3).reshape(1, 3), values=[])  # one triangle without a size


def write(emitter, n) -> tuple[int, int]:
    """A Surface's source."""
    b, shape = emitter.b, n.shape
    key = "shape", id(shape.constant)
    r = emitter._mesh_index.get(key)
    if r is None and shape.constant is not None:
        r = emitter._mesh_index[key] = emitter.resource(mesh_bytes(emitter, shape.constant))
    names = [emitter.string(v) for v in shape.names]
    samples = []
    for s in shape.samples:
        fb.ShapeSampleStart(b)
        fb.ShapeSampleAddPoints(b, emitter.blob_of(s.digest))
        fb.ShapeSampleAddLow(b, fb.CreateVec3(b, *s.low))
        fb.ShapeSampleAddHigh(b, fb.CreateVec3(b, *s.high))
        if shape.carried or s.faces is not None:
            fb.ShapeSampleAddFastest(b, fb.CreateVec3(b, *s.fastest))
        if s.faces is not None:
            fb.ShapeSampleAddMesh(b, emitter.blob_of(s.faces[0]))
            fb.ShapeSampleAddCount(b, s.faces[2])
            fb.ShapeSampleAddTriangles(b, s.faces[3])
        samples.append(fb.ShapeSampleEnd(b))
    samples = emitter.vector(fb.SampledMeshStartSamplesVector, samples)
    names = emitter.vector(fb.SampledMeshStartValuesVector, names) if names else None
    fb.SampledMeshStart(b)
    if r is not None:
        fb.SampledMeshAddMesh(b, fb.CreateResourceRef(b, r))
    fb.SampledMeshAddSamples(b, samples)
    fb.SampledMeshAddSampleStep(b, shape.step)
    fb.SampledMeshAddBetween(b, fb.ShapeBetween.Carried if shape.carried else fb.ShapeBetween.Mixed)
    if names is not None:
        fb.SampledMeshAddValues(b, names)
    if shape.constant is not None:
        fb.SampledMeshAddUvArea(b, min(shape.constant.uv_area, 1e30))
    return fb.SurfaceSource.SampledMesh, fb.SampledMeshEnd(b)
