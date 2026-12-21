"""Settle links in the shaft's own coordinates, once the timeline has placed the bodies."""

import numpy as np

from palladion import expr as X


def _perp(v):
    return np.array([-v[1], v[0]])


def _length(v):
    return np.asarray(np.sqrt(v @ v)).item()


def _unit(v):
    n = _length(v)
    if isinstance(n, X.Expr):
        return np.array([X.where(n > 1e-10, x / X.maximum(n, 1e-10), y) for x, y in zip(v, (1., 0.))])
    return v / n if n > 1e-10 else np.array([1., 0.])


def _basis(x):
    return np.column_stack((x, _perp(x)))


_PLACEMENT = "translation", "rotation", "angle", "scale"


def _shared(body, shaft):
    """Drop a common placement only when the actual programs coincide.
    Expression nodes are interned; lagged members have different programs."""
    for prop in _PLACEMENT:
        if body.stored(prop) is not shaft.stored(prop):
            return False
        x, y = body.clips(prop), shaft.clips(prop)
        if len(x) != len(y):
            return False
        for u, v in zip(x, y):
            if not (u.kind == v.kind == "progress" and u.interval is v.interval
                    and u.release == v.release and u.additive == v.additive
                    and all(a is b for a, b in zip(u.expr, v.expr, strict=True))):
                return False
    return True


def _placed(node):
    return any(node.clips(p) or node.stored(p) is not None for p in _PLACEMENT)


def _world(node):
    if not _placed(node):
        return np.eye(2), np.zeros(2)
    rows = np.array([[node.read_world(i + 4*j, frame=node.parent) for j in (0, 1, 3)] for i in (0, 1)])
    return rows[:, :2], rows[:, 2]


def _body(shape, reference, shaft):
    # The body's first anchor and centre give a local frame even after a
    # group edit has folded the placement into the points themselves.
    p = np.asarray(shape._pts[:, :2])
    center = (p.min(0) + p.max(0)) / 2
    axes = _basis(p[0] - center) @ reference
    if _shared(shape.node, shaft):
        return center, axes
    # A group animation writes a transform on every member. Undo the
    # shaft's here; the renderer applies it again when drawing the link.
    matrix, offset = _world(shaft)
    inverse = matrix.T / np.maximum(matrix[:, 0] @ matrix[:, 0], 1e-20)
    linear, t = _world(shape.node)
    return inverse @ (linear @ center + t - offset), inverse @ linear @ axes


def _chord(left, right, lane):
    (a, A), (b, B) = left, right
    d = _unit(b - a)
    u, v = _length(A[:, 0]), _length(B[:, 0])
    lane = np.minimum(lane, np.minimum(u, v))
    off = lane * _perp(d)
    start = a + d * np.sqrt(np.maximum(0., u*u - lane*lane)) + off
    end = b - d * np.sqrt(np.maximum(0., v*v - lane*lane)) + off
    return np.array([start, (2*start + end)/3, (start + 2*end)/3, end])


def _settle(mark, points):
    if points.dtype == object:
        mark.node.points = tuple(X.lift(x) for x in points.flat)
    elif not np.allclose(points.ravel(), mark.node.points, rtol=0, atol=1e-10):
        mark.node.points = points.ravel()


def remember(graph, positions, layered):
    graph._positions = positions
    graph._anchors = {k: shape._pts[::4].copy() for k, shape in graph.vertices.items()}
    graph._routes = {e: link.node.points.reshape(-1, 2).copy() for e, link in graph.edges.items()}
    graph._basis = {k: np.linalg.inv(_basis(shape._pts[0, :2] - positions[k][:2]))
                    if layered else np.eye(2) for k, shape in graph.vertices.items()}
    graph._layered = layered


def settle(graph, compiler):
    moved = {k for k, body in graph.vertices.items()
             if _placed(body.node) or not np.array_equal(body._pts[::4], graph._anchors[k])}
    for (a, b), link in graph.edges.items():
        if a not in moved and b not in moved:
            continue
        route = graph._routes[a, b]
        path = link.node.points.reshape(-1, 2)
        if len(path) != len(route):
            continue  # the author drew another path
        left, right = (_body(graph.vertices[k], graph._basis[k], link.node) for k in (a, b))
        if graph._layered:
            # Carry each straight run and the adjoining handle with its
            # box. Leave the interior of a long route in the old corridor.
            new = path.astype(object if left[0].dtype == object or right[0].dtype == object else float)
            for k, (center, axes), run in ((a, left, slice(5)), (b, right, slice(-5, None))):
                new[run] = center + (route[run] - graph._positions[k][:2]) @ axes.T
        else:
            scale = _length(path[-1] - path[0]) / _length(route[-1] - route[0])
            lane = .12 * scale if graph.directed and (b, a) in graph.edges else 0.
            new = _chord(left, right, lane)
        _settle(link, new)
        if graph.directed:
            tip = graph.tips[a, b]
            head = tip.node.points.reshape(-1, 2)
            turn = _basis(_unit(new[-1] - new[-2])) @ _basis(_unit(path[-1] - path[-2])).T
            _settle(tip, new[-1] + (head - head[0]) @ turn.T)
