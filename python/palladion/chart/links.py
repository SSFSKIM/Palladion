"""Settle links in each mark's own coordinates, once the timeline has placed the bodies."""

import numpy as np

from palladion import expr as X
from palladion.core import Flex, Grid
from palladion.mobject.frame import linear_of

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


def _placement(node, live):
    if not live or not _placed(node):
        return linear_of(node)[:2, :2], np.array(node.base("translation")[:2])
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
    if len(p) != len(body._outline) or body.node.clips("geometry"):
        return None
    fit = body._fit @ p
    if not np.allclose(body._outline @ fit, p, atol=1e-10, rtol=0):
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


def _draw(mark, bodies, live):
    path = mark._pts[:, :2]
    if len(path) != len(mark._original) or not np.array_equal(mark.node.verbs, mark._verbs):
        return None
    if all(not _placed(h.node) and np.array_equal(h._pts, h._original) for h in bodies):
        return None  # explicit edits of the link alone
    shared = all(_shared(h.node, mark.node) for h in bodies)
    if not shared and _layout(mark.node):
        # A layout group measures exactly the nodes it draws, and needs PathData.
        return None
    ends = []
    for h in bodies:
        fit = _outline(h)
        if fit is None:
            return None
        center, axes = fit
        if not shared:
            M, t = _placement(h.node, live)
            center, axes = M @ center + t, M @ axes
        ends.append((center, axes))

    (a, A), (b, B) = ends
    if shared and all(np.allclose(path, c + (mark._original - h._origin) @ L.T, rtol=0, atol=1e-10)
                      for (c, L), h in zip(ends, bodies)):
        return None
    if not shared:
        M, t = _placement(mark.node, live)
        inv = _inverse(M)
    if mark._layered:
        new = path.astype(object if live and not shared else float)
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
        h._original = h._pts.copy()
        h._origin = positions[k][:2]
        h._outline = np.column_stack((h._pts[:, :2] - h._origin, np.ones(len(h._pts))))
        h._fit = np.linalg.pinv(h._outline)
        h._radius = _length(h._outline[0, :2])
    for edge, shaft in graph.edges.items():
        for mark in (shaft, graph.tips.get(edge)):
            if mark is None:
                continue
            mark._derived_path = Attachment
            mark._ends = tuple(graph.vertices[k] for k in edge)
            mark._route = shaft._pts[:, :2].copy()
            mark._original = mark._pts[:, :2].copy()
            mark._verbs = mark.node.verbs.copy()
            mark._lane = LANE if graph.directed and edge[::-1] in graph.edges else 0.
            mark._head = mark is not shaft
            mark._layered = layered


def _morphs(items):
    from palladion.morph import FadeTransform
    from palladion.timeline import replacements

    return {id(h) for item in items if isinstance(item, FadeTransform) or replacements.judge(item)[0] == "morph"
            for group in (item.mobject, item.target_mobject) for h in group.get_family()}


def _feedback(mark, links):
    """Does this route drive its own placement? A downstream vertex can
    follow it freely. Trace through other followers, including other routes."""
    from palladion.timeline.presence import _reads_in_scene, _subtree

    stack = [h.node for h in (*mark._ends, mark) if _placed(h.node)]
    seen = set()
    while stack:
        n = stack.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        for read in _reads_in_scene(n, ()):
            if read.captured:
                continue
            stack.append(read.node)
            if read.channel in ("anchor_box", "points_box"):
                for x in _subtree(read.node):
                    if (other := links.get(id(x))) is not None:
                        if other._ends == mark._ends:
                            return True
                        stack.extend(body.node for body in other._ends)
    return False


class Attachment:
    @staticmethod
    def answer(mark, pose, name, state, inside):
        # Derive from the very poses the script reads now. Don't replay the
        # timeline or change a cached shadow (or the authored path).
        bodies = mark._ends
        if state is not None and (scene := state._scene()) is not None:
            morphed = _morphs(scene._timeline_items())
            if any(id(h) in morphed for h in bodies):
                return pose
            held = [state.answer(h, name, inside_edit=inside) for h in bodies]
            bodies = [h if x is None else x for h, x in zip(bodies, held)]
        here = mark if pose is None else pose
        new = _draw(here, bodies, False)
        if new is None:
            return pose
        view = object.__new__(type(here))
        vars(view).update(vars(here))
        del view._derived_path
        view._pts = np.column_stack((new, here._pts[:, 2]))
        return view

    @staticmethod
    def settle(compiler, marks, reached):
        morphed = _morphs(compiler.items)
        reached -= morphed
        eligible = [m for m in marks if all(id(h) in reached for h in m._ends)]
        links = {id(m.node): m for m in eligible}
        fixed = {m._ends for m in eligible if _feedback(m, links)}
        for mark in eligible:
            if mark._ends not in fixed:
                settle(compiler, mark)


def settle(compiler, mark):
    new = _draw(mark, mark._ends, True)
    if new is None:
        return
    # VMobject repeats the shared anchor of consecutive cubics. PathData doesn't.
    points = np.vstack((new[:1], new.reshape(-1, 4, 2)[:, 1:].reshape(-1, 2))).ravel()
    compiler.core.enroll(mark.node)
    mark.node._authored_points = mark.node.points
    mark.node.points = tuple(X.lift(x) for x in points) if points.dtype == object else points
