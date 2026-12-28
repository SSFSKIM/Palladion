"""Rows along unbroken lines. Only choosing the stations is special to a line: after that a station on an edge
is a place on its triangle, and a free line carries a row between two points or by its own parameter."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.flow.start import stands, starts
from palladion.flow.ways import Way, ways
from palladion.mobject.bending import _cross, _dot
from palladion.mobject.collection import Group
from palladion.mobject.handle import Mobject

from . import strewn as S
from . import tubes
from .curve import Curve3D
from .rope import Rope
from .solids import Line3D

_CORNER = math.pi / 6


def _refuse(message, fix):
    S._refuse("ROWS_ON_INVALID", "Rows.along" + message, fix)


def _unit(a):
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-300)


def _faces(q):
    return _unit(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]))


class Edge(NamedTuple):
    """One edge as it stands in the scene at this line. The direction goes round its first face."""
    place: np.ndarray
    direction: np.ndarray
    length: float
    normals: tuple
    angle: float  # zero on a rim


@dataclass
class _Line:
    part: int
    points: np.ndarray  # in the scene; the last is the first again on a closed line
    closed: bool
    triangle: np.ndarray  # of each step, within its part
    ends: np.ndarray  # the two corners of each step, in that order
    normal: np.ndarray  # up for each step, in the scene
    other: np.ndarray | None = None  # second face, on a ridge
    joins: tuple = ()  # which other lines share its ends
    inset: bool = False
    pieces: int = 1  # measured steps per side, on the rim of a formula

    def __post_init__(self):
        self.at = np.r_[0., np.cumsum(np.linalg.norm(np.diff(self.points, axis=0), axis=1))]


def _free(w: Way, k: int, member: int) -> tuple:
    """A line of its own. Each step takes the place of a triangle, with the last corner unused."""
    p, closed, A = w.points, w.closed, w.base
    if w.lost or not np.isfinite(A).all() or not np.linalg.det(A[:, :3]):
        _refuse(f"({w.said}): where it stands at this line is not known or it is pressed flat.", "Make the rows before moving it.")
    if w.formula:
        t = np.linspace(0, 1, max(4096, w.knots) + 1)
        p = S._over(w.formula(X.param(0)), [t])
        if p is None or not np.isfinite(p).all():
            _refuse(f"({w.said}): its points are not known at this line.", "Make the rows before moving it, or give the line as points.")
        closed = closed or np.linalg.norm(p[-1] - p[0]) <= 1e-8 * np.ptp(p, axis=0).max()
    if closed:
        p = p.copy()
        p[-1] = p[0]
    keep = tubes.distinct(p)
    if len(keep) < 2:
        _refuse(f"({w.said}): it has no length here.", "Make the rows where it has some length.")
    p = p[keep]
    world = p @ A[:, :3].T + A[:, 3]
    d = _unit(np.diff(world, axis=0))
    # Carry the initial up along the steps by the shortest turn at each corner. Give back the drift round a loop.
    tangents = np.vstack([d, d[0]]) if closed else d
    z = np.eye(3)[2 if abs(d[0, 2]) < .999999 else 1]
    up = [_unit(z - d[0] * (z @ d[0]))]
    for a, b in zip(tangents[:-1], tangents[1:], strict=True):
        n, h = up[-1], 1 + a @ b
        n = n - (n @ b / h) * (a + b) if h > 1e-10 else n
        up.append(_unit(n - b * (n @ b)))
    up = np.asarray(up)
    at = np.r_[0., np.cumsum(np.linalg.norm(np.diff(world, axis=0), axis=1))]
    if closed:
        drift = math.atan2(np.cross(up[-1], up[0]) @ d[0], up[0] @ up[-1])
        a = (at[:-1] * drift / at[-1])[:, None]
        up = up[:-1] * np.cos(a) + np.cross(d, up[:-1]) * np.sin(a)
    tri = np.arange(len(d))[:, None] + [0, 1, 1]
    # A free line has one colour, and a u along its length.
    node = w.node
    name = next((n for n in ("base_color", "stroke_color", "color") if n in node.property_names()), None)
    color = starts(node.base(name)) if name else None
    color = np.ones(3) if color is None else np.asarray(color[:3])
    part = S._Part(node, np.vstack([A, (0, 0, 0, 1)]), p[tri], np.broadcast_to((up @ A[:, :3])[:, None], (len(d), 3, 3)),
                   np.column_stack([at / at[-1], np.zeros(len(at))])[tri], None, None, np.broadcast_to(color, (len(d), 3, 3)),
                   member, None, False, keeps=True, closes=(closed, False))
    return part, _Line(k, world, closed, np.arange(len(d)), np.tile([0, 1], (len(d), 1)), up), t[keep] if w.formula else None


def _edges(p, k, edges, inset):
    """Join matching sides, even where a mesh has separate vertices for a crease or a picture's seam."""
    A = p.stands[:3, :3]
    q = p.corners @ A.T + p.stands[:3, 3]
    if not np.linalg.det(A):
        _refuse("(thing): a part is pressed flat.", "Make the rows before pressing it flat.")
    n = _faces(q) * np.sign(np.linalg.det(A))
    if p.node.shape is not None:
        c = p.node.shape.constant
        ids = c.vertices[c.indices]  # points that meet for one moment do not become one edge
    else:
        scale = max(np.ptp(p.corners.reshape(-1, 3), axis=0).max(), 1e-300)
        _, ids = np.unique(np.round((p.corners.reshape(-1, 3) - p.corners[0, 0]) / scale, 10), axis=0, return_inverse=True)
        ids = ids.reshape(-1, 3)
    pairs = np.stack([ids, np.roll(ids, -1, 1)], -1).reshape(-1, 2)
    keys = np.sort(pairs, axis=1)
    order = np.lexsort(keys.T)
    start = np.r_[0, 1 + np.flatnonzero((np.diff(keys[order], axis=0) != 0).any(1))]
    number = np.diff(np.r_[start, len(order)])
    if np.any(number > 2):
        _refuse("(thing): more than two faces meet at one edge.", "Split the sheets into separate meshes.")
    first, last = order[start], order[start + number - 1]
    t, j, other = first // 3, first % 3, last // 3
    angle = np.arccos(np.clip((n[t] * n[other]).sum(1), -1, 1))
    rim = number == 1
    if callable(edges):
        def asked(i):
            a, b = q[t[i], j[i]], q[t[i], (j[i] + 1) % 3]
            normals = (n[t[i]],) if rim[i] else (n[t[i]], n[other[i]])
            return edges(Edge((a + b) / 2, _unit(b - a), np.linalg.norm(b - a), normals, angle[i]))
        chosen = np.array([bool(asked(i)) for i in range(len(t))])
    elif edges == "rim":
        chosen = rim
    elif edges is None:
        chosen = rim | (angle > _CORNER)
    elif isinstance(edges, (int, float, np.floating)) and not isinstance(edges, bool) and 0 <= edges <= math.pi:
        chosen = ~rim & (angle > edges)
    else:
        _refuse(f"(edges={edges!r}): which edges to follow.", 'Give "rim", an angle such as 45 * P.DEGREES, or a function of one edge.')
    if inset and np.any(chosen & ~rim):
        _refuse("(inset=...): a ridge has two faces to go in across.", 'Name a rim, edges="rim", or give the intended face as a sheet.')
    at = pairs[first]
    links = {}
    for i in np.flatnonzero(chosen):
        for v in at[i]:
            links.setdefault(v, []).append(i)
    used = set()
    precision = math.ceil(8192 / max(int(chosen.sum()), 1))  # shared among the chains, even where they fork at every corner

    def chain(v, i):
        steps, ends, points, begin = [], [], [], v
        while i not in used:
            used.add(i)
            steps.append(i)
            a, b = j[i], (j[i] + 1) % 3
            if at[i, 0] != v:
                a, b = b, a
            ends.append((a, b))
            points.append(q[t[i], a])
            v = ids[t[i], b]
            if len(links[v]) != 2:
                break
            left, right = links[v]
            i = right if i == left else left
        points = np.vstack([points, q[t[steps[-1]], b]])
        face, second = t[steps], other[steps]
        up = _unit(n[face] + n[second])
        if np.any(np.linalg.norm(up, axis=1) < .5):
            _refuse("(thing): two faces fold back on each other.", "Choose other edges or one sheet at a time.")
        pieces = 1
        if (p.round or p.formula) and not inset:
            pieces = precision
            points = _fine(p, ids, points, face, second, ends, pieces)
        if inset:
            points = _inside(points, q[face].mean(1), v == begin, inset)
        joins = ((k, begin), (k, v)) if len(links[begin]) != 2 else ()
        return _Line(k, points, v == begin, face, np.array(ends), up, second, joins, bool(inset), pieces)

    out = [chain(v, i) for v, meet in links.items() if len(meet) != 2 for i in meet if i not in used]
    return out + [chain(at[i, 0], i) for i in np.flatnonzero(chosen) if i not in used]


def _fine(p, ids, points, face, second, ends, pieces):
    """Where a line goes between the corners of a grid or a mesh that stands for a round thing."""
    A = p.stands[:3, :3]
    if p.round and not p.formula and (face != second).all():
        # Where two round skins meet, their normals give the tangent at both ends. A circular arc's cubic
        # handles there are a third of its chord divided by cos²(a quarter of its turn).
        corners = np.array(ends)
        same = ids[face[:, None], corners]
        opposite = (ids[second, None, :] == same[:, :, None]).argmax(2)
        x = p.normals[face[:, None], corners]
        y = p.normals[second[:, None], opposite]
        tangent = _unit(np.cross(x, y))
        chord = np.diff(points, axis=0)
        tangents = tangent @ A.T
        tangents *= np.sign((tangents * chord[:, None]).sum(2, keepdims=True))
        cosine = np.linalg.norm(tangent[:, 0] + tangent[:, 1], axis=1, keepdims=True) / 2
        size = 2 * np.linalg.norm(np.diff(p.corners[face[:, None], corners], axis=1), axis=2) / (1 + cosine)
        a, b = (np.where(np.linalg.norm(v, axis=1, keepdims=True) > 0, v * size, chord) for v in tangents.transpose(1, 0, 2))
        s = np.arange(pieces)[None, :, None] / pieces
        arc = points[:-1, None] + s * chord[:, None] + s * (1 - s) * ((1 - s) * (a - chord)[:, None] - s * (b - chord)[:, None])
        points = np.vstack([arc.reshape(-1, 3), points[-1]])
    elif p.formula:
        # A surface's drawing grid can be coarse. Measure the actual curve between its parameter pairs.
        uv = p.uvs[face[:, None], np.array(ends)]
        across = np.arange(pieces) / pieces
        along = uv[:, :1] + across[None, :, None] * (uv[:, 1:] - uv[:, :1])
        uv = np.vstack([along.reshape(-1, 2), uv[-1, 1]])
        found = S._over(p.node.components[:3], list(uv.T))
        if found is None or not np.isfinite(found).all():
            _refuse("(thing): the formula's rim has a break here.", "Choose a continuous edge, or give it as a Curve3D.")
        points = found @ A.T + p.stands[:3, 3]
    return points


def _inside(points, centres, closed, inset):
    """Parallel to each side; at a corner go to the intersection, not twice to two different places."""
    d = _unit(np.diff(points, axis=0))
    across = centres - points[:-1]
    n = _unit(across - d * (d * across).sum(1, keepdims=True))
    a, b = np.vstack([n[-1] if closed else n[0], n]), np.vstack([n, n[0] if closed else n[-1]])
    inside = points + inset * (a + b) / np.maximum(1 + (a * b).sum(1, keepdims=True), 1e-10)
    if np.any((np.diff(inside, axis=0) * d).sum(1) <= 0):
        _refuse("(inset=...): that far in, a side disappears.", "Use a smaller inset=.")
    return inside


def _lines(thing, edges, inset):
    parts, lines, live = [], [], {}

    def collect(h, member):
        if isinstance(h, Rope):
            own = [Way(h.rods.node, h._knots, False, "rope", of=h, base=stands(h.rods.node))]
        elif isinstance(h, Group):
            for j, m in enumerate(h.submobjects):
                collect(m, j if h is thing else member)
            return
        elif isinstance(h, Line3D):
            own = [Way(h.node, np.array([[0., 0., 0.], [0., 0., 1.]]), False, "line", base=stands(h.node))]
        elif isinstance(h, Curve3D) or getattr(h, "_VECTOR", False):
            from palladion.mobject.spin import lie_flat

            if getattr(h, "_VECTOR", False):
                lie_flat(h)  # any tilt already in a drawing's points belongs on its frame before we keep those points
            own = ways(h)
        else:
            for p in S.parts_of(h, "Rows.along"):
                if getattr(p.node, "cloth", None) is not None:
                    _refuse("(thing): this cloth gets its shape after the script has run.", "Give its moments by Mesh.from_samples instead.")
                if getattr(p.node, "bent", None) is not None:
                    _refuse("(thing): its skin follows a rig.", "Give the line itself as a Curve3D.")
                lines.extend(_edges(p, len(parts), edges, inset))
                parts.append(p if h is thing else p._replace(member=member))
            return
        if inset or edges is not None:
            _refuse("(thing): a line of its own has no face beside it.", "Leave out edges= and inset=; offset= goes along the normal.")
        for w in own:
            k = len(parts)
            p, line, t = _free(w, k, member)
            parts.append(p)
            lines.append(line)
            if w.formula or isinstance(h, Rope):
                live[k] = w, t

    collect(thing, 0)
    if not lines:
        _refuse("(thing): it has no such edges.", 'Choose another angle or a sheet with an open rim, edges="rim".')
    if len(parts) > S._MOST_PARTS:
        _refuse(f"(thing): it has more than {S._MOST_PARTS} parts.", "Make rows on each part by itself.")
    return parts, lines, live


def _keep_outlines(rows):
    """Keep moves on the node and remember which edition of each drawing the rows follow, even in a copy."""
    from palladion.core import ExprPath, Path

    outlines = []
    for k, node in enumerate(rows.lies_on):
        if isinstance(node, (Path, ExprPath)) and (rows._on_part == k).any():
            edition, _ = vars(node).setdefault("row_outline", (0, None))
            outlines.append((k, edition))
    if outlines:
        rows.table.row_outlines = tuple(outlines)


def check_outlines(compiler, copies, outlines):
    """A new outline has no correspondence with the old stations. As for Flow, only plays that reach the copies count."""
    from palladion.core.reach import interval_frames
    from palladion.flow.settle import _bends, _shown

    shown = None
    for k, edition in outlines:
        node = copies.lies_on[k]
        name = node.type_name + (f" {node.key!r}" if node.key else "")
        fix = "Make the rows after setting the points. For a line that bends, use a P.Curve3D whose points follow a value."
        if node.row_outline[0] != edition:
            _refuse(f"({name}): {node.row_outline[1]} replaced the outline the rows were made on.", fix)
        writers = [(w, True) for w in compiler.writers(node, "geometry")]
        writers.extend((it, getattr(it, "_stays", False)) for it in compiler.items
                       if getattr(it, "_changes_shape", False) and any(h.node is node for h in _bends(it)))
        for w, stays in writers:
            if (iv := compiler.intervals.get(id(w))) is not None:
                if shown is None:
                    frames, end = interval_frames(compiler.core, compiler.table_frames, compiler.known_frames)
                    shown = _shown(copies, frames)
                    if compiler.only is not None:
                        at = max(0, min(int(compiler.only.at * compiler.core.frame_rate), end - 1))
                        shown = [(at, at + 1)] if any(a <= at < b for a, b in shown) else []
                start, stop = frames[id(iv)]
                if not any(b > start and (stays or a < stop) for a, b in shown):
                    continue
            _refuse(f"({name}): {type(w).__name__} changes its shape while the copies are on it.", fix)


def _breaks(line, corners):
    """Distances that must have a row. The last is the first again on a circuit."""
    if not corners:
        return line.at[[0, -1]]
    d = _unit(np.diff(line.points, axis=0))
    at = (d * np.roll(d, 1, 0)).sum(1) <= math.cos(_CORNER) + 1e-10
    if line.closed and not line.joins and at.any():
        a = line.at[:-1][at]
        return np.r_[a, line.at[-1] + a[0]]
    return np.r_[0., line.at[1:-1][at[1:]], line.at[-1]]


def _steps(lengths, total, gap):
    """Apportion a total by length, with at least one interval each and an upper bound from the gap."""
    # A curve measured in short chords falls just shy of an exact number of steps.
    cap = np.floor(lengths / gap * (1 + 5e-6)).astype(int) if gap else np.full(len(lengths), total)
    if np.any(cap < 1) or total is not None and (total < len(lengths) or total > sum(cap)):
        _refuse("(thing): that many rows do not meet all the ends and corners at that spacing.",
                "Ask for more rows, a smaller gap=, or leave out corners=True.")
    if total is None:
        return cap
    ideal = lengths * (total / lengths.sum())
    result = np.clip(np.floor(ideal).astype(int), 1, cap)
    while (need := total - result.sum()):
        sign = 1 if need > 0 else -1
        order = np.argsort(sign * (result - ideal), kind="stable")
        can = result < cap if need > 0 else result > 1
        result[order[can[order]][:abs(need)]] += sign
    return result


def _stations(lines, count, gap, corners):
    """Endpoints belong only to the first chain to reach them. A closed line gets no extra end."""
    runs, seen, extra, spans = [], set(), 0, []
    for line in lines:
        cuts = _breaks(line, corners)
        length = line.at[-1]
        if len(cuts) == 2 and (count == 1 and len(lines) == 1 or count is None and length < gap * (1 - 1e-9)):
            runs.append(None)
            extra += 1
            continue
        left, right = False, line.closed
        if line.joins:
            left, right = line.joins[0] in seen, line.closed or line.joins[1] in seen
            seen.update(line.joins)
        extra += 1 - left - right
        runs.append((cuts, left, right))
        spans.extend(np.diff(cuts))
    steps = iter(_steps(np.asarray(spans), None if count is None else count - extra, gap)) if spans else iter(())
    for line, run in zip(lines, runs, strict=True):
        length = line.at[-1]
        if run is None:
            yield np.array([0. if line.closed else length / 2])
            continue
        cuts, left, right = run
        pieces = [np.linspace(a, b, next(steps), endpoint=False) for a, b in zip(cuts[:-1], cuts[1:], strict=True)]
        at = np.concatenate(pieces)[int(left):]
        yield np.sort(at % length) if line.closed else at if right else np.r_[at, length]


def _places(parts, lines, live, count, gap, corners, seed):
    """Each place owns a triangle and shares. On a free line the shares also tell its parameter."""
    first = np.cumsum([0] + [len(p.corners) for p in parts])
    group = []
    for number, (line, at) in enumerate(zip(lines, _stations(lines, count, gap, corners), strict=True)):
        if not len(at):
            continue
        k, p = line.part, parts[line.part]
        step = np.clip(np.searchsorted(line.at, at, "right") - 1, 0, len(line.points) - 2)
        s = (at - line.at[step]) / np.diff(line.at)[step]
        delta = np.diff(line.points, axis=0)[step]
        way = _unit(delta)
        points = line.points[step] + s[:, None] * delta
        if line.pieces > 1:
            step, within = divmod(step, line.pieces)
            s = (within + s) / line.pieces
        t = line.triangle[step]
        shares = np.zeros((len(at), 3))
        shares[np.arange(len(at))[:, None], line.ends[step]] = np.stack([1 - s, s], 1)
        n = line.normal[step]
        other = t if line.other is None else line.other[step]
        if line.inset:
            q = p.corners @ p.stands[:3, :3].T + p.stands[:3, 3]
            t, shares, far = S.nearest(points, q)
            other = t
            if far.max() > 1e-4 * line.at[-1]:
                _refuse("(inset=...): that takes a row off the sheet.", "Use a smaller inset= or give the inset line as a Curve3D.")
        param = at / line.at[-1]
        if k in live and (ts := live[k][1]) is not None:
            param = ts[step] + s * np.diff(ts)[step]
        elif k in live:  # rope: the rods may no longer all be equally long
            param = (step + s) / len(line.triangle)
        group.append((np.full(len(at), k), t + first[k], shares, points, way, n, other, param,
                      at / line.at[-1], np.full(len(at), line.at[-1]), np.full(len(at), number)))
    part, t, shares, points, way, n, other, param, along, length, number = (np.concatenate(c) for c in zip(*group, strict=True))
    chance = np.random.Generator(np.random.PCG64(seed)).random((len(t), 2))
    d = S._Dealt(part, t, shares, points, n, chance)
    extra = {"along": along[:, None], "length": length[:, None], "line": number[:, None]}
    if any(p.formula or p.round for p in parts):
        own = extra["own"] = np.zeros_like(points)
        for k, p in enumerate(parts):
            mine = d.part == k
            own[mine] = (points[mine] - p.stands[:3, 3]) @ np.linalg.inv(p.stands[:3, :3]).T
            if p.formula and mine.any():
                uv = np.einsum("ni,nij->nj", shares[mine], p.uvs[t[mine] - first[k]])
                own[mine] = S._over(p.node.components[:3], list(uv.T))
                d.place[mine] = own[mine] @ p.stands[:3, :3].T + p.stands[:3, 3]
                du, dv = (S._over(v, list(uv.T)) for v in S._slopes(p.node.components))
                d.normal[mine] = _unit(np.cross(du, dv) @ S._cofactors(p.stands[:3, :3]))
    for k, p in enumerate(parts):
        if p.keeps or p.formula or p.node.shape is not None:
            continue
        mine = d.part == k
        tri, opposite = t[mine] - first[k], other[mine]
        if not np.any(tri != opposite):
            continue
        # Keep the two normals separate: stretching a ridge takes them through different angles. At a round lip,
        # both skins give their own normals at the shared endpoints, even when their vertices were split.
        if p.round:
            diff = p.corners[tri, :, None] - p.corners[opposite, None, :]
            match = ((diff * diff).sum(3)).argmin(2)
            a, b = (np.einsum("ni,nij->nj", shares[mine], normals) for normals in
                    (p.normals[tri], p.normals[opposite[:, None], match]))
            M = S._cofactors(p.stands[:3, :3])
            d.normal[mine] = _unit(_unit(a @ M) + _unit(b @ M))
        else:
            a, b = _faces(p.corners[tri]), _faces(p.corners[opposite])
        extra.setdefault("first face", np.zeros_like(way))[mine] = a
        extra.setdefault("second face", np.zeros_like(way))[mine] = b
    if live:
        extra["its parameter"] = param[:, None]
    return d, way, other, extra


class _AlongRows(S.OnRows):
    _line_columns = ("length", "line", "along")
    _rates = {**S.OnRows._rates, **{name + " speed": name for name in ("its way", "side a", "side b", "side c", "side d")}}

    def __init__(self, thing, count, *, gap, edges, corners, inset, where, up, along, offset, seed, source, unit, columns):
        self._thing, self._seed, self._who = repr(thing), seed, "Rows.along"
        self._up, self._along, self._offset, self._side, self._stated = up, along, offset, None, set(columns)
        parts, lines, self._live = _lines(thing, edges, inset)
        self._parts = parts
        d, way, other, extra = _places(parts, lines, self._live, count, gap, corners, seed)
        if where is not None:
            keep = S._wanted(thing, parts, d, where, extra=extra)
            if not keep.any():
                _refuse("(where=...): no row is left.", "Change where= or leave it out.")
            d, way, other = S._kept(d, keep), way[keep], other[keep]
            extra = {name: a[keep] for name, a in extra.items()}
        self._other = {id(p): other[d.part == k] for k, p in enumerate(parts)}
        self._ridge = "first face" in extra
        for k in self._live:
            mine = d.part == k
            extra.setdefault("first tangent", np.zeros_like(way))[mine] = _unit(way[mine] @ np.linalg.inv(parts[k].stands[:3, :3]).T)
        self._attach(thing, parts, d, columns, source, unit, direction=way, extra=extra)
        _keep_outlines(self)

    def _grown(self, r):
        size = super()._grown(r)
        factors = [1.] * len(self._parts)
        for k, (w, _) in self._live.items():
            if isinstance(w.of, Rope):
                factors[k] = w.of._rod_table().cell("step", row=0) / w.of._c
        return size * S._chosen(self.table.cell("its part") if len(factors) > 1 else None, factors)

    def _sample_places(self, p, triangle, shares, way):
        """A rim stands by its one face, a ridge between both, even on a mesh shaded smooth."""
        return S._by_samples(p, triangle, shares, way, self._other[id(p)])

    def _normal(self, r):
        n = super()._normal(r)
        names = {c.name for c in self.table.columns}
        if not self._ridge and "side a" not in names:
            return n
        part = self.table.cell("its part") if len(self._parts) > 1 else None
        worlds = [S._world(p.node) for p in self._parts]
        A = tuple(tuple(S._chosen(part, [w[i][j] for w in worlds]) for j in range(3)) for i in range(3))

        def axis(v, fallback):
            return S._unit(S._with_normals(A, v), fallback)

        a = b = n
        if self._ridge:
            a, b = (axis(self._read(name), n) for name in ("first face", "second face"))
        if "side a" in names:
            def face(pair):
                return _cross(*(self._vector("side " + c, part, range(len(worlds))) for c in pair))

            first = face("ab")
            a, b = axis(first, a), axis(first, b)
            if "side c" in names:
                b = axis(face("cd"), b)
        return S._unit(tuple(x + y for x, y in zip(a, b, strict=True)), n)

    def _local(self, part, order, place, normal, way):
        if not self._live:
            return place, normal, way
        t, = self._read("its parameter")
        initial = self._read("first tangent")
        made = {}
        for k, (w, _) in self._live.items():
            if isinstance(w.of, Rope):
                at, tangent = _on_rope(w.of, t)
            else:
                at = w.formula(t)
                a, b = w.formula(X.maximum(0., t - 1e-5)), w.formula(X.minimum(1., t + 1e-5))
                tangent = S._unit(tuple(y - x for x, y in zip(a, b, strict=True)), initial)
            made[k] = at, _carried(normal, initial, tangent), _carried(way, initial, tangent)
        return tuple(tuple(S._by_part(part, order, [made.get(k, (place, normal, way))[j][i] for k in order]) for i in range(3)) for j in range(3))


def _carried(n, a, b):
    """The up of a line as its direction goes from a to b by the shorter turn."""
    # Reflect across the plane normal to a, then across that normal to a+b.
    along = _dot(n, a)
    side = (_dot(n, b) - along * _dot(a, b)) / X.maximum(1e-10, 1 + _dot(a, b))
    return tuple(z + along * (y - x) - side * (x + y) for z, x, y in zip(n, a, b, strict=True))


def _on_rope(rope, t):
    from palladion.mobject.frame import matrix

    table, m = rope._rod_table(), len(rope.rods)
    rod = X.minimum(X.floor(t * m), m - 1)
    place, turn = ([table.cell(name, j, row=rod) for j in range(width)] for name, width in (("place", 3), ("turn", 4)))
    axis = tuple(matrix(turn)[:, 2])
    z = (t * m - rod - .5) * table.cell("step", row=rod)
    return tuple(x + z * a for x, a in zip(place, axis, strict=True)), axis


def along(thing, count, **kw):
    if not isinstance(thing, Mobject):
        _refuse("(thing): give a line, a drawing or a thing with edges.", "A list of points makes a line by Curve3D(points).")
    if not isinstance(kw["corners"], bool) or not isinstance(kw["inset"], (int, float, np.floating)) or not 0 <= kw["inset"] < math.inf:
        _refuse("(thing): corners= takes True or False; inset= a distance of zero or more.", "Try corners=True, inset=.02.")
    if count is None and kw["gap"] is None:
        _refuse("(thing): say how many rows or how near two may come.", "Use Rows.along(thing, 10) or Rows.along(thing, gap=.1).")
    count, kw["gap"] = S._asked("along", thing, count, kw["gap"], kw["where"], None)
    return _AlongRows(thing, count, **kw)
