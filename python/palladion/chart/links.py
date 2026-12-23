"""Settle links in each mark's own coordinates, once the timeline has placed the bodies."""

from weakref import WeakKeyDictionary

import numpy as np

from palladion import expr as X
from palladion.core import Flex, Grid
from palladion.core.nodes import outline_exprs, redrawn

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


def _shared(body, shaft, clips):
    """Drop a common placement only when the actual programs coincide.
    Expression nodes are interned; lagged members have different programs."""
    for prop in _PLACEMENT:
        if body.stored(prop) is not shaft.stored(prop):
            return False
        if not clips:
            continue
        x, y = body.clips(prop), shaft.clips(prop)
        if len(x) != len(y):
            return False
        for u, v in zip(x, y):
            if not (u.kind == v.kind == "progress" and u.interval is v.interval
                    and u.release == v.release and u.additive == v.additive
                    and all(a is b for a, b in zip(u.expr, v.expr, strict=True))):
                return False
    return True


def _placed(node, clips=True):
    return any(node.stored(p) is not None or (clips and node.clips(p)) for p in _PLACEMENT)


def _placement(node):
    if not _placed(node):
        return np.eye(2), np.zeros(2)
    rows = np.array([[node.read_world(i + 4*j, frame=node.parent) for j in (0, 1, 3)] for i in (0, 1)])
    return rows[:, :2], rows[:, 2]


def _sign(x):
    return X.where(x < 0, -1., 1.) if isinstance(x, X.Expr) else np.sign(x)


def _det(A):
    return A[0, 0]*A[1, 1] - A[0, 1]*A[1, 0]


def _inverse(A):
    # Preserve the sign for reflections. A collapsed frame has no inverse.
    d = _det(A)
    return np.stack((-_perp(A[:, 1]), _perp(A[:, 0]))) * (d / np.maximum(d*d, 1e-24))


def _outline(body):
    """Fit the entire original outline, including handles. A change that
    isn't affine (even with the same point count) is a new shape."""
    p = body._pts[:, :2]
    if len(p) != len(body._affine_rows) or body.node.clips("geometry") or redrawn(body.node):
        return None
    fit = body._fit @ p
    if not np.allclose(body._affine_rows @ fit, p, atol=1e-10, rtol=0):
        return None
    return fit[2], fit[:2].T


def _chord(a, A, b, B, lane):
    # Pull the line's normal back through each ellipse to its unit
    # circle. There the signed offset fixes one coordinate of the hit.
    normal = _perp(_unit(b - a))
    u, v = A.T @ normal, B.T @ normal
    # A common reflection reverses the handedness of both lanes.
    lane *= _sign(np.maximum(_det(A), _det(B)))

    def hit(center, axes, n, side):
        z = lane / np.maximum(_length(n), 1e-12)
        r = _unit(n)
        along = np.sqrt(np.maximum(0., 1 - z*z))
        sign = _sign(_det(axes))
        return center + axes @ (r*z - _perp(r)*(side*sign*along))

    start, end = hit(a, A, u, 1), hit(b, B, v, -1)
    return np.array([start, (2*start + end)/3, (start + 2*end)/3, end])


def _layout(n):
    while n is not None:
        if isinstance(n, (Flex, Grid)):
            return True
        n = n.parent
    return False


def _attachment(mark, bodies, *, clips=True):
    """Which vertex requires us to replace this mark's authored geometry?"""
    path = mark._pts[:, :2]
    if len(path) != len(mark._original) or not np.array_equal(mark.node.verbs, mark._verbs):
        return None
    moved = next((h for h in bodies if _placed(h.node, clips) or not np.array_equal(h._pts, h._original)), None)
    if moved is None:
        return None  # explicit edits of the link alone
    shared = all(_shared(h.node, mark.node, clips) for h in bodies)
    if not shared and _layout(mark.node):
        return None  # layout measures the very paths it draws and needs PathData
    ends = [_outline(h) for h in bodies]
    if any(e is None for e in ends):
        return None
    if shared and all(np.allclose(path, c + (mark._original - h._origin) @ L.T, rtol=0, atol=1e-10)
                      for (c, L), h in zip(ends, bodies)):
        return None
    return moved, shared, ends


def _draw(mark, shared, ends):
    path, bodies = mark._pts[:, :2], mark._ends
    if not shared:
        for i, (h, (center, axes)) in enumerate(zip(bodies, ends)):
            M, t = _placement(h.node)
            ends[i] = M @ center + t, M @ axes
        M, t = _placement(mark.node)
        inv = _inverse(M)
    (a, A), (b, B) = ends
    if mark._layered:
        new = path.astype(float if shared else object)
        for (c, L), h, run in zip(ends, bodies, (slice(6), slice(-6, None))):
            placed = c + (mark._route[run] - h._origin) @ L.T
            if not shared:
                placed = (placed - t) @ inv.T
            if mark._head:
                new = placed
            else:
                new[run] = placed
    else:
        lane = mark._lane
        if lane:
            normal = _perp(_unit(b - a))
            lane *= np.minimum(_length(A.T @ normal), _length(B.T @ normal))
        new = _chord(a, A*bodies[0]._radius, b, B*bodies[1]._radius, lane)
        if not shared:
            new = (new - t) @ inv.T
    if mark._head:
        axis = path[0] - (path[4] + path[8])/2
        turn = _basis(_unit(new[-1] - new[-2])) @ _basis(_unit(axis)).T
        new = new[-1] + (path - path[0]) @ turn.T
    return new


def remember(graph, positions, layered):
    for k, h in graph.vertices.items():
        h._vertex_name = k
        h._original = h._pts.copy()
        h._origin = positions[k][:2]
        h._affine_rows = np.column_stack((h._pts[:, :2] - h._origin, np.ones(len(h._pts))))
        h._fit = np.linalg.pinv(h._affine_rows)
        h._radius = _length(h._affine_rows[0, :2])
    for edge, shaft in graph.edges.items():
        for mark in (shaft, graph.tips.get(edge)):
            if mark is None:
                continue
            mark._guard_plain_read = _guard
            mark._settle_form = _settle_paths
            mark._ends = tuple(graph.vertices[k] for k in edge)
            mark._route = shaft._pts[:, :2].copy()
            mark._original = mark._pts[:, :2].copy()
            mark._verbs = mark.node.verbs.copy()
            mark._lane = LANE if graph.directed and edge[::-1] in graph.edges else 0.
            mark._head = mark is not shaft
            mark._layered = layered


def _morphs(items):
    from palladion.morph import FadeTransform, TransformMatchingShapes
    from palladion.morph.morphing import Morphing

    return {id(h) for item in items if isinstance(item, (Morphing, FadeTransform, TransformMatchingShapes))
            for group in (item.mobject, item.target_mobject) for h in group.get_family()}


def _feedback(mark, links):
    """Does this route drive its own placement? A downstream vertex can
    follow it freely. Trace through other followers, including other routes."""
    from palladion.expr.containers import expressions
    from palladion.timeline.presence import _read_targets, _subtree

    # A world read waits on placement, not paint. A box also waits
    # on geometry. Captures look backwards and cannot form a cycle.
    geometry = _PLACEMENT + ("geometry", "trim_start", "trim_end", "dash_offset")
    stack = [(h.node, _PLACEMENT) for h in (*mark._ends, mark) if _placed(h.node)]
    seen = set()
    while stack:
        node, fields = stack.pop()
        key = id(node), fields
        if key in seen:
            continue
        seen.add(key)
        roots = [v for p, v in node.stated_properties().items() if p in fields]
        roots.extend((c.expr, c.start, c.end, c.rate) for c in node.clips() if c.prop.name in fields)
        if "geometry" in fields:
            roots.append(outline_exprs(node))
        for r in _read_targets(expressions(roots, [])):
            if r.captured:
                continue
            n = r.node
            if r.channel == "property":
                stack.append((n, (n.property_names()[r.property],)))
                continue
            while n is not None and n is not r.frame:
                stack.append((n, _PLACEMENT))
                n = n.parent
            if r.channel in ("anchor_box", "points_box"):
                for x in _subtree(r.node):
                    stack.append((x, geometry))
                    if (other := links.get(id(x))) is not None:
                        if other._ends == mark._ends:
                            return True
                        stack.extend((body.node, _PLACEMENT) for body in other._ends)
    return False


# A read made before a *base* edit can become stale even at frame zero.
# It is the original handle's read, never inherited by a copy.
_READS = WeakKeyDictionary()


def _refuse(name, body):
    raise NotImplementedError(
        f"{name} reads a chart link that follows vertex {body._vertex_name!r}. "
        "Read the vertex itself, or use edge.live.get_center() or label.always.next_to(edge).")


def _guard(mark, name, state, inside):
    from palladion.timeline.script_state import _category

    # The SDK reads boxes for the author (e.g. next_to), but also asks
    # about point counts internally while constructing live views.
    kind = _category(name)
    if kind == "paint" or (inside and kind != "box"):
        return
    bodies, here = mark._ends, mark
    taken = [vars(h).get("_taken_by") for h in bodies]
    earlier = {id(it) for it in taken}
    if state is not None and (scene := state._scene()) is not None:
        items = scene._timeline_items()
        if _morphs(items).intersection(map(id, bodies)):
            return
        earlier.update(map(id, items))
        here, bodies = state.state(mark), [state.state(h) for h in bodies]
    if (plan := _attachment(here, bodies)) is not None:
        _refuse(name, plan[0])
    # An explicit timeline takes its whole tree at once; the handle
    # remembers only its first item, which might just paint it.
    fixed = any(it is not None and "_play_site" not in vars(it) for it in taken)
    _READS[mark] = name, None if fixed else earlier


def _settle_paths(compiler):
    # Each reached mark registers this same compile hook. Index once, even
    # when the chart has been unpacked or a mark has been detached.
    if vars(compiler).get("_chart_links_settled"):
        return
    compiler._chart_links_settled = True
    handles = compiler._declaring_handles()
    reached = {id(h) for h in handles} - _morphs(compiler.items)
    marks = [m for m in handles if vars(m).get("_settle_form") is _settle_paths
             and all(id(h) in reached for h in m._ends)]
    links = {id(m.node): m for m in marks}
    fixed = {m._ends for m in marks if _feedback(m, links)}
    for mark in marks:
        if mark._ends not in fixed:
            settle(compiler, mark)


def settle(compiler, mark):
    plan = _attachment(mark, mark._ends)
    if plan is None:
        return
    if mark in _READS:
        name, earlier = _READS[mark]
        if (base := _attachment(mark, mark._ends, clips=False)) is not None:
            _refuse(name, base[0])
        for body in mark._ends:
            if any(earlier is None or id(w) in earlier for p in _PLACEMENT for w in compiler.writers(body.node, p)):
                _refuse(name, body)
    _, shared, ends = plan
    new = _draw(mark, shared, ends)
    # VMobject repeats the shared anchor of consecutive cubics. PathData doesn't.
    points = np.vstack((new[:1], new.reshape(-1, 4, 2)[:, 1:].reshape(-1, 2))).ravel()
    compiler.core.enroll(mark.node)
    mark.node.points = tuple(X.lift(x) for x in points) if points.dtype == object else points
