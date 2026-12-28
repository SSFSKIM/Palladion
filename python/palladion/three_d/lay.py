"""Laying a copy along its surface, in the copy's own space. A row supplies a chart in metres;
a point goes through it, then back by the inverse of the row's turn and size."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import meshes, shapes
from palladion.mobject.bending import _cross, _dot, _matrix
from palladion.mobject.values import point
from palladion.rows import Row

from . import strewn as S


def _axes(turn):
    length = X.sqrt(X.maximum(sum(q*q for q in turn), 1e-30))
    return tuple(zip(*_matrix(tuple(q / length for q in turn)), strict=True))


def _chart(n, axes):
    """Lay x into the tangent plane. Where it stands straight up, keep y instead."""
    y = S._unit(_cross(n, axes[0]), axes[1], 1e-6)
    return _cross(y, n), y


def _inverse(a, b, x, y):
    """The steps in a and b for a metre in x and in y. All four directions are tangent."""
    ax, ay, bx, by = _dot(a, x), _dot(a, y), _dot(b, x), _dot(b, y)
    det = ax*by - ay*bx
    over = X.where(abs(det) > 1e-30, 1 / det, 0.)
    return by*over, -bx*over, -ay*over, ax*over


def _column(rows, name, values):
    """A calculation once per row, not once per point."""
    if not any(c.name == name for c in rows.table.columns):
        rows.table.formula(name, values)
    return rows._read(name)


def _check_chart(rows, k, p, du, dv):
    """A pole of a chart is no place for two independent steps, even if a row can stand there."""
    mine = np.flatnonzero(rows._on_part == k)
    if not len(mine):
        return
    uv = next(c.values for c in rows.table.columns if c.name == "its u and v")[mine]
    a, b = (S._over(s, list(uv.T)) for s in (du, dv))
    if a is None or b is None:
        return
    a *= np.ptp(p.node.u_range)
    b *= np.ptp(p.node.v_range)
    area = np.linalg.norm(np.cross(a, b), axis=1)
    bad = np.flatnonzero(~(area > 1e-14 * ((a*a).sum(1) + (b*b).sum(1))))
    if len(bad):
        S._refuse("ROWS_ON_INVALID", f"r.on of Rows.on: at row {mine[bad[0]]} the surface's u and v give no two independent directions.",
                  "Move the row away from the pole, or give the surface another formula there.")


def _formula(rows, k, p, axes, normal, x, y, height, offset):
    A, (u, v) = S._world(p.node), rows._read("its u and v")
    du, dv = S._slopes(p.node.components)
    if not any(c.name == f"_lay steps {k}" for c in rows.table.columns):
        _check_chart(rows, k, p, du, dv)
    tangents = [S._linear(A, X.substitute(c, {0: u, 1: v})) for c in (du, dv)]
    a, b, c, d = _column(rows, f"_lay steps {k}", _inverse(*tangents, *_chart(normal, axes)))
    at = {0: u + a*x + b*y, 1: v + c*x + d*y}
    place = p.node.components[:3]
    before = X.substitute(place, {0: u, 1: v})
    after = X.substitute(place, at)
    move = S._linear(A, tuple(q - r for q, r in zip(after, before, strict=True)))
    # The side is that at the root, even when the normal has turned more than a right angle.
    side = X.where(_dot(_cross(*tangents), normal) < 0, -1., 1.)
    there = _cross(*(S._linear(A, X.substitute(g, at)) for g in (du, dv)))
    n = S._unit(there, normal)
    return tuple(m + side*height*t - offset*s for m, t, s in zip(move, n, normal, strict=True))


def _unit(a):
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-30)


def _smooth(q, normals):
    """A flat-shaded export needs normals for measuring, not for lighting. Join across seams but not ridges."""
    if np.any(normals[:, 1:] != normals[:, :1]):
        return normals
    points = q.reshape(-1, 3)
    faces = np.arange(len(points)).reshape(-1, 3)
    _, tri, n, source = meshes.smoothed(points, faces, meshes.SMOOTH)
    smooth = np.array(normals, float, copy=True)
    smooth[source[tri[:, 0]] // 3] = n[tri]
    return smooth


def _differences(q, normals, t, shares, way):
    """The two edges and the changes of normal over them, in the part's own tangent plane."""
    normals = _unit(_smooth(q, normals)[t].astype(float))
    n = _unit(np.einsum("ni,nij->nj", shares, normals))
    y = _unit(np.cross(n, way))
    x = np.cross(y, n)
    project = lambda v: np.stack([(v * axis[:, None]).sum(2) for axis in (x, y)], 2)  # noqa: E731
    edges = project(q[t, 1:] - q[t, :1])
    dn = project(normals[:, 1:] - normals[:, :1])
    return edges.reshape(-1, 4), dn.reshape(-1, 4), n


def _curvature(edges, change):
    """Fit change of normal per metre from the two edges. Keep the symmetric part (xx, xy, yy).
    With samples do the division live: a cylinder grows in radius, not reciprocal radius."""
    a, b, c, d = edges
    p, q, r, s = change
    det = a*d - b*c
    good = abs(det) > 1e-10 * (a*a + b*b + c*c + d*d)
    over = X.where(good, 1 / det, 0.) if isinstance(det, X.Expr) else np.divide(1., det, out=np.zeros_like(det), where=good)
    return (d*p-b*r)*over, .5*(d*q-b*s+a*r-c*p)*over, (a*s-c*q)*over


def _measured(rows, order):
    table = rows.table
    if any(c.name in ("_lay curvature", "_lay edges") for c in table.columns):
        return
    first = np.cumsum([0] + [len(p.corners) for p in rows._parts])
    columns = {c.name: c.values for c in table.columns}
    count = 1
    if table.samples:
        block, = table.samples
        count = block.count
        columns.update(block.values)
    ways, normals = (columns[n].reshape(count, len(rows), 3) for n in ("its way", "its normal"))
    names = ("_lay edges", "_lay change") if table.samples else ("_lay curvature",)
    more = {name: np.zeros((count, len(rows), 4 if table.samples else 3), np.float32) for name in names}
    smooth = normals.copy()
    for k in order:
        part = rows._parts[k]
        mine = np.flatnonzero(rows._on_part == k)
        if not len(mine):
            continue
        t, shares = rows._triangle[mine] - first[k], rows._shares[mine]
        shape = part.node.shape
        for i, sample in enumerate(shape.samples if shape else (None,)):
            if sample is None:
                q, n, at = part.corners, part.normals, slice(None)
            else:
                c, m = shape.constant, shapes.moment(sample)
                q, n, at = m["place"].astype(float)[c.vertices[c.indices]], S._corner_normals(c, m), i
            edges, change, smooth[at, mine] = _differences(q, n, t, shares, ways[i, mine])
            if table.samples:
                more["_lay edges"][at, mine], more["_lay change"][at, mine] = edges, change
            else:
                more["_lay curvature"][0, mine] = np.stack(_curvature(edges.T, change.T), 1)
    if not np.allclose(smooth, _unit(normals), atol=1e-6):
        more["_lay smooth"] = smooth
    if table.samples:
        table.samples = ()
        for name, values in more.items():
            table.sampled(name, values.shape[2])
        table.sample({**block.values, **more}, count=count)
    else:
        for name, values in more.items():
            table.constant(name, values[0])


def _shape(rows, order, axes, normal):
    """The same form in the scene's metres. A sends a tangent forward; a normal height scales by n' dot A n."""
    _measured(rows, order)
    of = rows.table.cell("its part") if len(rows._parts) > 1 else None
    worlds = [S._world(rows._parts[k].node) for k in order]
    A = tuple(tuple(S._by_part(of, order, [w[i][j] for w in worlds]) for j in range(3)) for i in range(3))
    smooth = any(c.name == "_lay smooth" for c in rows.table.columns)
    local = S._unit(rows._read("_lay smooth" if smooth else "its normal"), (0., 0., 1.))
    if smooth:
        n = S._unit(S._with_normals(A, local), normal)
        side = X.where(_dot(n, normal) < 0, -1., 1.)
        normal = _column(rows, "_lay normal", tuple(side * v for v in n))
    across = S._unit(_cross(local, rows._read("its way")), (0., 1., 0.))
    aligned = not smooth and rows._up is None and "turn" not in rows._stated
    basis = axes[:2] if aligned else _chart(normal, axes)
    a, b, c, d = _inverse(S._linear(A, _cross(across, local)), S._linear(A, across), *basis)
    xx, xy, yy = _curvature(rows._read("_lay edges"), rows._read("_lay change")) if rows.table.samples else rows._read("_lay curvature")
    h = _dot(normal, S._linear(A, local))

    def form(i, j, k, l):
        return h * (i*k*xx + (i*l + j*k)*xy + j*l*yy)

    return _column(rows, "_lay bend", (form(a, c, a, c), form(a, c, b, d), form(b, d, b, d))), None if aligned else (*basis, normal)


def _arc(shape, x, y, height, offset):
    """Carry a tangent along itself with constant normal curvature and twist. The normal rotates
    towards K.step; integrate that rotation on the step. Exact on balls and cylinders, including
    diagonal walks. The short polynomials at zero keep the value and the bend's derivatives smooth."""
    a, b, c = shape
    u, v = a*x + b*y, b*x + c*y
    t = u*u + v*v
    safe = X.maximum(t, .01)
    angle = X.sqrt(safe)
    sinc = X.where(t < .01, 1 - t*(1/6 - t*(1/120 - t/5040)), X.sin(angle)/angle)
    cosc = X.where(t < .01, .5 - t*(1/24 - t*(1/720 - t/40320)), (1 - X.cos(angle))/safe)
    slow = X.where(t < .01, 1/6 - t*(1/120 - t/5040), (1 - sinc)/safe)
    drop = x*u + y*v
    along = height*sinc - drop*slow
    return x + u*along, y + v*along, height - offset - cosc*(drop + height*t)


class CoarseBendWarning(UserWarning):
    """Even after cutting, a copy's edges cross a sizeable arc."""


def check_edges(leaf, table, site):
    """Probe a longest edge after subdivision, on a few rows at the start. An error of 5% of the
    chord is that of an edge about .4 times the radius. This works for a formula and a bent host too."""
    from palladion.core.lighting import _OfRow, _OfRows, _Unknown
    from palladion.ir.diagnostics import warn_at

    c = leaf.shape.constant
    p = shapes.moment(leaf.shape.samples[0])["place"][c.vertices[c.indices]]
    if not len(p):
        return False
    lengths = np.linalg.norm(p - np.roll(p, 1, axis=1), axis=2)
    i, j = np.unravel_index(lengths.argmax(), lengths.shape)
    a, b = p[i, j], p[i, j-1]
    now = _OfRows([_OfRow(table, int(k)) for k in np.linspace(0, table.rows-1, min(table.rows, 32))])
    expressions = [X.substitute(leaf.bend, dict(enumerate(q))) for q in (a, b, (a+b)*.5)]
    try:
        x, y, mid = (np.stack(np.broadcast_arrays(*(now.at_start(e) for e in es)), -1) for es in expressions)
    except (_Unknown, NotImplementedError, RecursionError):
        return False
    error = np.linalg.norm(mid - (x+y)*.5, axis=-1)
    if not np.any(error > .05 * np.maximum(np.linalg.norm(y-x, axis=-1), 1e-6 * lengths[i, j])):
        return False
    warn_at(CoarseBendWarning("r.on: even after subdivision, a straight edge of the copy cuts across the surface. "
                              "Give its mesh more points or lay it in shorter pieces."), *site[:2])
    return True


def laid(row, x, y, z):
    rows = row._rows
    who = getattr(rows, "_who", "Rows")
    if who != "Rows.on":
        S._refuse("ROWS_ON_INVALID", f"r.on(x, y, z) of {who}: these rows have no surface to lay a copy along.",
                  "Use P.Rows.on(surface, ...), or give the copy a bend of its own.")
    if "place" in rows._stated:
        S._refuse("ROWS_ON_INVALID", "r.on of Rows.on(place=...): changing the row's place leaves its surface chart behind.",
                  "Give the places on the surface by uv= or at=, or lift them along its normals with offset=.")
    r = Row(rows)
    axes, normal = _axes(r.turn), rows._read("normal on it")
    size = rows._read("size")
    if len(size) == 1:
        size *= 3
    else:
        from palladion.flow.start import starts

        given = starts(size, (np.arange(len(rows)),))
        if given is not None:
            zero = np.stack(np.broadcast_arrays(*given), axis=-1) == 0
            if (zero.any(-1) & ~zero.all(-1)).any():
                S._refuse("ROWS_ON_INVALID", "r.on of Rows.on: a copy with zero size along one axis cannot bend out of that plane.",
                          "Give size= a nonzero length on each axis; for a thin sheet use a flat mesh.")
    x, y, z = (X.lift(v)*s for v, s in zip((x, y, z), size, strict=True))
    offset = 0.
    if callable(rows._offset) or isinstance(rows._offset, X.Expr) or rows._offset != 0:
        off = tuple(a - b for a, b in zip(rows._read("place on it"), rows._own()[0], strict=True))
        offset, = _column(rows, "_lay offset", (_dot(off, normal),))
    order = [k for k, p in enumerate(rows._parts) if not p.formula]

    def back(delta):
        return tuple(_dot(axis, delta) for axis in axes)

    if order:
        shape, basis = _shape(rows, order, axes, normal)
        step = _arc(shape, x, y, z + offset, offset)
        # Ordinarily the arc already lies in the copy's axes: no need to rotate it out and back per point.
        mesh = step if basis is None else back(tuple(_dot(c, step) for c in zip(*basis, strict=True)))
    options = [back(_formula(rows, k, p, axes, normal, x, y, z + offset, offset)) if p.formula else mesh for k, p in enumerate(rows._parts)]
    of = rows.table.cell("its part") if len(options) > 1 else None
    move = tuple(S._chosen(of, list(c)) for c in zip(*options, strict=True))
    out = tuple(v / X.where(abs(s) > 0, s, 1.) for v, s in zip(move, size, strict=True))
    if row._at is not None:
        def read(e):
            if e.op == X.Op.Column and not e.args and e.owner.table is rows.table:
                return row._read(rows.table.columns[e.owner.column].name, e.owner.component)
            return None

        out = X.replace_leaves(out, read)
    return point(out)
