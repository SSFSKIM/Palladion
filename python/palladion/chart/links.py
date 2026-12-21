"""Settle links in the shaft's own coordinates, once the timeline has placed the bodies."""

import numpy as np

from palladion import expr as X

LANE = .12
_PLACEMENT = "translation", "rotation", "angle", "scale"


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


def _placement(node):
    if not any(node.clips(p) or node.stored(p) is not None for p in _PLACEMENT[1:]):
        t = [node.read("translation", i) for i in (0, 1)] if _placed(node) else (0., 0.)
        return np.eye(2), np.array(t)
    rows = np.array([[node.read_world(i + 4*j, frame=node.parent) for j in (0, 1, 3)] for i in (0, 1)])
    return rows[:, :2], rows[:, 2]


def _local(shape, reference):
    # The body's first anchor and centre give a local frame even after a
    # group edit has folded the placement into the points themselves.
    p = np.asarray(shape._pts[:, :2])
    center = (p.min(0) + p.max(0)) / 2
    axes = _basis(p[0] - center) @ reference
    return center, axes


def _body(shape, reference, shaft, handoffs):
    center, basis = _local(shape, reference)
    if shape not in handoffs and _shared(shape.node, shaft):
        return center, basis
    if handoffs.get(shape, ()) is None:
        # Only a persistent Transform changes what the live role addresses.
        center = np.asarray(shape.live.get_center()[:2])
        axes = basis * (shape.live.width / np.ptp(shape._pts[::4, 0]))
    else:
        linear, t = _placement(shape.node)
        center, axes = linear @ center + t, linear @ basis
        for node in handoffs.get(shape, ()):
            # A replacement draws a temporary morph and then the target.
            # A fade moves the original until the target takes over.
            x, y, r, top = (node.read_box("anchor", i) for i in (0, 1, 3, 4))
            on = node.read("visible") > .5
            center = np.array([X.where(on, c, prior) for c, prior in zip(((x+r)/2, (y+top)/2), center)])
            size = (r-x) / np.ptp(shape._pts[::4, 0])
            axes = np.array([X.where(on, q*size, prior) for q, prior in zip(basis.flat, axes.flat)]).reshape(2, 2)
    # A group animation writes a transform on every member. Undo the
    # shaft's here; the renderer applies it again when drawing the link.
    matrix, offset = _placement(shaft)
    inverse = matrix.T / np.maximum(matrix[:, 0] @ matrix[:, 0], 1e-20)
    return inverse @ (center - offset), inverse @ axes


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


def _lane(graph, edge):
    if not graph.directed or edge[::-1] not in graph.edges:
        return 0.
    path, route = graph.edges[edge]._pts[:, :2], graph._routes[edge]
    return LANE * _length(path[-1] - path[0]) / _length(route[-1] - route[0])


def _correct_chords(source, target, pairs):
    """Morphing a clipped chord interpolates its ports *inside* the
    circles as the heading changes. Place that transient drawing by
    the similarity from the interpolated ports to the re-clipped ones."""
    if source._layered or getattr(target, "_layered", True):
        return
    drawn = {p.source.handle: p.node for p in pairs}
    for edge, link in source.edges.items():
        if (edge not in target.edges or link not in drawn
                or drawn[link].target is not target.edges[edge].node):
            continue
        node = drawn[link]
        t = node.read("morph_progress")

        def mix(x, y):
            return x + (y - x) * t

        def geometry(g):
            return (*(_local(g.vertices[k], g._basis[k]) for k in edge), _lane(g, edge))

        a, b, r = geometry(source)
        c, d, s = geometry(target)
        start, finish = _chord(a, b, r), _chord(c, d, s)
        if np.allclose(start, finish):
            continue
        old = mix(start, finish)
        new = _chord((mix(a[0], c[0]), mix(a[1], c[1])),
                     (mix(b[0], d[0]), mix(b[1], d[1])), mix(r, s))

        def place(result, u, v):
            m = _basis(v) @ _basis(u).T / X.maximum(u @ u, 1e-20)
            result.angle = X.arctan2(m[1, 0], m[0, 0])
            k = _length(m[:, 0])
            result.scale = (k, k, 1.)
            result.translation = (*(new[-1] - m @ old[-1]), 0.)

        direction = new[-1] - new[0]
        place(node, old[-1] - old[0], direction)
        if source.tips.get(edge) in drawn:
            # The tip's length does not grow with the chord's length.
            u = mix(_unit(start[-1] - start[0]), _unit(finish[-1] - finish[0]))
            place(drawn[source.tips[edge]], u, _unit(direction))


def _handoffs(graph, compiler):
    from palladion.morph import FadeTransform, ReplacementTransform, Transform

    bodies = {graph.vertices[k]: k for edge in graph.edges for k in edge}

    def require_outline(body, drawing):
        k = bodies[body]
        if not isinstance(drawing, type(body)) or len(drawing._pts) != 4 * len(graph._anchors[k]):
            raise NotImplementedError(
                f"Links at vertex {k!r} follow its original outline, not a different shape. "
                "Move a copy of the body with shift or move_to, or draw the new links yourself.")

    for body in bodies:
        require_outline(body, body)
    moves = {}
    for item in compiler.items:
        if isinstance(item, FadeTransform) and item.mobject is not graph:
            # A common way of moving a labelled vertex is to fade the
            # body and label together onto a translated copy of the pair.
            before = item.mobject.family_members_with_points()
            after = item.target_mobject.family_members_with_points()
            for old, new in zip(before, after):
                if old in bodies:
                    require_outline(old, new)
                    moves[old] = (new.node,)
        if isinstance(item, (ReplacementTransform, Transform)):
            if item.mobject is graph:
                _correct_chords(graph, item.target_mobject, item._ready())
                continue
            for pair in item._ready():
                if pair.source.handle in bodies:
                    require_outline(pair.source.handle, pair.target.handle)
                    moves[pair.source.handle] = None if isinstance(item, Transform) else (pair.node, pair.target_node)
    return moves


def settle(graph, compiler):
    handoffs = _handoffs(graph, compiler)
    moved = {k for k, body in graph.vertices.items()
             if body in handoffs or _placed(body.node) or not np.array_equal(body._pts[::4], graph._anchors[k])}
    for (a, b), link in graph.edges.items():
        if a not in moved and b not in moved:
            continue
        route = graph._routes[a, b]
        path = link.node.points.reshape(-1, 2)
        if len(path) != len(route):
            continue  # the author drew another path
        left, right = (_body(graph.vertices[k], graph._basis[k], link.node, handoffs) for k in (a, b))
        if graph._layered:
            # Carry each straight run and the adjoining handle with its
            # box. Leave the interior of a long route in the old corridor.
            new = path.astype(object if left[0].dtype == object or right[0].dtype == object else float)
            for k, (center, axes), run in ((a, left, slice(5)), (b, right, slice(-5, None))):
                new[run] = center + (route[run] - graph._positions[k][:2]) @ axes.T
        else:
            new = _chord(left, right, _lane(graph, (a, b)))
        _settle(link, new)
        if graph.directed:
            tip = graph.tips[a, b]
            head = tip.node.points.reshape(-1, 2)
            turn = _basis(_unit(new[-1] - new[-2])) @ _basis(_unit(path[-1] - path[-2])).T
            _settle(tip, new[-1] + (head - head[0]) @ turn.T)
