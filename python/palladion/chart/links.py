"""What ties a graph's links to its vertices once a vertex is edited on its own.

A chart is a collection: `chart.shift(v)` edits each part, and so does an edit of any group
holding it. Each part keeps the edits it received (`Part`), so what every part of a link
received is the whole chart's, and changes nothing here; what a vertex received beside that
moved it apart from its links, which are then drawn again from the route the layout gave
them, in the chart's own coordinates:

- a straight link is aimed again between its two circles;
- a routed link bends: its straight runs into the faces move with their vertices, and the
  course between them takes up the difference smoothly. No new route is searched for.

An edit of a link alone is the author's and stays. What this cannot draw is refused when the
scene is handed over, where the picture is finished (`check_routes`), and so is an animation
that moves one vertex apart from its links (`check_moves`): a link is routed once.
"""

from __future__ import annotations

import itertools
import math

import numpy as np

from palladion.geometry import Circle, Polygon, RoundedRectangle
from palladion.glyphs.parts import Ref
from palladion.mobject import VMobject
from palladion.mobject.handle import settling

TIP = .17
_SAME = 1e-9


class Part:
    """A vertex's body, a link or its tip: a path that keeps the base edits it received."""

    def _join(self, chart, *names) -> None:
        self.node.type_name = next(c.__name__ for c in type(self).__mro__ if c.__module__ != __name__)
        self._diagram, self._links_of, self._received = Ref(chart), names, []
        self._built = np.array(self._points, dtype=float)

    def _in_diagram(self):
        """Its chart; None for a copy taken out of one, or before it joined."""
        ref = self.__dict__.get("_diagram")
        chart = None if ref is None else ref()
        return chart if chart is not None and chart._holds(self) else None

    def _receive(self, op) -> None:
        if "_diagram" in self.__dict__:
            self._received = [*self._received, op]
            if (chart := self._in_diagram()) is not None:
                for edge in self._links_of:
                    _redraw(chart, edge)

    def _shift_own(self, v) -> None:
        super()._shift_own(v)
        self._receive(_op(np.identity(3), v))

    def _affine_own(self, func, L, about) -> None:
        super()._affine_own(func, L, about)
        if L is None:
            return self._receive((("bent", id(func), func), None))
        about = np.asarray(about)
        self._receive(_op(np.asarray(L), about - np.asarray(L) @ about))

    def _hand_over(self) -> None:
        super()._hand_over()
        if (chart := self._in_diagram()) is not None:
            check_routes(chart, self)

    def _check_timeline(self, compiler) -> None:
        if (chart := self._in_diagram()) is not None:
            check_moves(chart, self, compiler)


class Box(Part, RoundedRectangle):
    pass


class Disc(Part, Circle):
    pass


class Link(Part, VMobject):
    pass


class Tip(Part, Polygon):
    pass


def tip_corners(path) -> tuple:
    tangent = path[-1] - path[-2]
    d = tangent / np.linalg.norm(tangent)
    y = .07 * np.array([-d[1], d[0], 0.])
    base = path[-1] - TIP * d
    return path[-1], base + y, base - y


# -- edits ------------------------------------------------------------------------------------
def _op(L, t):
    """An edit as `(key, map)`: the same edit of two parts has one key. The map is
    `(L, t)`, None where it is not one of numbers."""
    L, t = np.asarray(L), np.asarray(t)
    if L.dtype == object or t.dtype == object:
        values = (*L.reshape(-1).tolist(), *t.reshape(-1).tolist())
        if any(not isinstance(v, (int, float)) for v in values):
            return ("live", *(v if isinstance(v, (int, float)) else id(v) for v in values), _Kept(values)), None
        L, t = L.astype(float), t.astype(float)
    return (L.tobytes(), t.tobytes()), (L, t)


class _Kept:
    """Keeps the expressions of a key alive, so an id in it names nothing else; equal to any other."""

    def __init__(self, values):
        self.values = values

    def __eq__(self, other):
        return isinstance(other, _Kept)

    __hash__ = None


def _shared(parts) -> list:
    """The edits every one of `parts` received, in order."""
    first, *rest = (p._received for p in parts)
    at, out = [0] * len(rest), []
    for op in first:
        found = [next((j for j in range(i, len(ops)) if ops[j][0] == op[0]), None) for i, ops in zip(at, rest)]
        if None not in found:
            out.append(op)
            at = [j + 1 for j in found]
    return out


def _map(ops):
    """The composed map of `ops` (those of numbers)."""
    M, t = np.identity(3), np.zeros(3)
    for _, m in ops:
        if m is not None:
            M, t = m[0] @ M, m[0] @ t + m[1]
    return M, t


def _within(whole, own):
    """`own` in the coordinates of the chart, which `whole` maps to where it stands."""
    inverse = np.linalg.inv(whole[0])
    return inverse @ own[0], inverse @ (own[1] - whole[1])


def _moved(m) -> bool:
    return max(np.abs(m[0] - np.identity(3)).max(), np.abs(m[1]).max()) > _SAME


def _put(m, points):
    return points @ m[0].T + m[1]


def _state(chart, edge):
    """`(whole, ends, drawn)`: the edits the link shares with its vertices as a map, and in
    those coordinates each end's own map and the link's; None for a map that cannot be told
    (an edit the parts do not share is not a linear one of numbers)."""
    ends, drawn = [chart.vertices[k] for k in edge], chart._drawn(edge)
    parts = [*ends, *drawn]
    ops = _shared(parts)
    whole = _map(ops)
    if abs(np.linalg.det(whole[0])) < 1e-12:
        return whole, [None, None], [None] * len(drawn)

    def own(p):
        plain = all(m is not None for _, m in p._received) and all(m is not None for _, m in ops)
        if len(p._received) == len(ops):
            return np.identity(3), np.zeros(3)
        return _within(whole, _map(p._received)) if plain else None

    return whole, [own(p) for p in ends], [own(p) for p in drawn]


# -- drawing a link again -----------------------------------------------------------------------
def _redraw(chart, edge) -> None:
    """Draws a link again when a vertex stands elsewhere in the chart than when it was last
    drawn. Raises nothing: more edits may follow (`check_routes` asks at the end)."""
    whole, ends, drawn = _state(chart, edge)
    if any(m is None or _moved(m) for m in drawn) or any(m is None for m in ends):
        return  # part of the chart's edit is still to come, or the link is the author's own
    link = chart.edges[edge]
    last = link.__dict__.get("_drawn_for", [(np.identity(3), np.zeros(3))] * 2)
    if not any(_moved((a[0] - b[0] + np.identity(3), a[1] - b[1])) for a, b in zip(ends, last)):
        return
    path = chart._route(edge, ends)
    if path is None:
        return
    link._drawn_for = ends
    with settling():  # the vertex's edit, not one of the link
        link._set_points(_put(whole, path))
        if edge in chart.tips:
            tip = Polygon(*tip_corners(path))
            chart.tips[edge]._set_points(_put(whole, np.asarray(tip._points, dtype=float)))


def aimed(chart, edge, ends):
    """A straight link between two circles, clipped to each; None where they leave no room
    or are circles no longer."""
    circles = []
    for k, m in zip(edge, ends):
        centre, radius = chart._circles[k]
        scale = math.sqrt(abs(np.linalg.det(m[0][:2, :2])))
        if np.abs(m[0][:2, :2] @ m[0][:2, :2].T - scale**2 * np.identity(2)).max() > 1e-6:
            return None
        circles.append((_put(m, centre), radius * scale))
    return chord(*circles, chart._lane.get(edge, 0.))


def chord(start, end, lane):
    (u, r), (v, s) = start, end
    length = np.linalg.norm(v - u)
    if length < r + s + TIP or min(r, s) <= abs(lane):
        return None
    d = (v - u) / length
    # Give reciprocal edges distinct lanes, clipping each chord
    # back to the actual circle rather than its bounding square.
    normal = np.array([-d[1], d[0], 0.])
    return np.linspace(u + d * math.sqrt(r**2 - lane**2) + normal * lane,
                       v - d * math.sqrt(s**2 - lane**2) + normal * lane, 4)


def bent(route, ends):
    """`route` with each end carried by its vertex: the four control points at each end move
    as one, and between them a control point takes a share of both moves that eases from one
    end to the other. The share's slope meets at each joint, so the path keeps its tangents."""
    a, b = (_put(m, p) - p for m, p in zip(ends, route[[0, -1]]))
    share = np.zeros(len(route))
    share[-4:] = 1.
    middle = route[4:-4].reshape(-1, 4, 3)
    steps = np.linalg.norm(np.diff(middle, axis=1), axis=2)
    total = steps.sum() or 1.
    s = 0.
    for i, (first, _, last) in enumerate(steps):
        e = s + steps[i].sum()
        u, w = s / total, e / total
        ease, slope = (lambda x: x * x * (3 - 2 * x)), (lambda x: 6 * x * (1 - x) / total)
        share[4 + 4 * i:8 + 4 * i] = ease(u), ease(u) + slope(u) * first, ease(w) - slope(w) * last, ease(w)
        s = e
    return route + np.outer(1 - share, a) + np.outer(share, b)


# -- what is refused ---------------------------------------------------------------------------
def _sampled(points, n=24):
    t = np.linspace(0, 1, n + 1)
    u = 1 - t
    weights = np.stack([u**3, 3 * t * u * u, 3 * t * t * u, t**3], axis=1)
    return (weights @ np.asarray(points, dtype=float).reshape(-1, 4, 3)).reshape(-1, 3)


def _named(chart, edge) -> str:
    key = "" if chart.key is None else f" {chart.key!r}"
    return f"{type(chart).__name__}{key}: the link {edge!r}"


def check_routes(chart, vertex) -> None:
    """Refuses, for a vertex that was edited on its own, a link that could not be drawn to it
    or that now runs through a vertex."""
    if isinstance(vertex, (Link, Tip)):
        return
    name = next(k for k, v in chart.vertices.items() if v is vertex)
    edges = vertex._links_of
    remedy = (f"; give the chart other positions instead ({'direction' if chart._layered else 'layout'}=), or draw "
              "that link yourself")
    for edge in edges:
        whole, ends, drawn = _state(chart, edge)
        own = ends[edge.index(name)]
        if own is None:
            raise NotImplementedError(
                f"{_named(chart, edge)} does not follow vertex {name!r}, which was placed on its own by an expression "
                "or a map that is not linear: place the whole chart so, or the vertex by numbers before the timeline")
        now, built = np.asarray(vertex._points), _put(_map(vertex._received), vertex._built)
        if now.dtype != object and all(m is not None for _, m in vertex._received) and (
                not len(now) or max(np.abs(now.min(0) - built.min(0)).max(),
                                    np.abs(now.max(0) - built.max(0)).max()) > 1e-3):
            raise NotImplementedError(
                f"{_named(chart, edge)} ends on the outline vertex {name!r} was made with, and that outline was "
                "replaced by another of a different extent: move, scale or paint the vertex, or give its label "
                "through labels=")
        if not _moved(own):
            continue
        if any(m is None or _moved(m) for m in drawn):
            raise NotImplementedError(
                f"{_named(chart, edge)} was moved on its own and so was vertex {name!r}, so where it should end is "
                "not known: move the vertex alone, and its links follow, or draw that link yourself")
        if any(m is None for m in ends):
            continue  # the other vertex's own refusal
        if chart._route(edge, ends) is None:
            raise NotImplementedError(f"{_named(chart, edge)} has no room or no circle to end on once vertex {name!r} "
                                      f"is moved, stretched or scaled so{remedy}")
        _clear(chart, edge, chart.vertices, name, remedy)
    if not edges or any(_moved(m) for e in edges[:1] for m in [_state(chart, e)[1][e.index(name)]] if m is not None):
        for edge in chart.edges:
            if name not in edge and _apart(chart, vertex, edge):
                _clear(chart, edge, (name,), name, remedy)


def _apart(chart, vertex, edge) -> bool:
    """Whether a vertex was edited apart from a link it is no end of."""
    parts = [vertex, chart.edges[edge]]
    ops = _shared(parts)
    return any(len(p._received) != len(ops) for p in parts)


def _clear(chart, edge, names, moved, remedy) -> None:
    path = _sampled(chart.edges[edge]._points)
    for k in names:
        body = chart.vertices[k]
        if any(m is None for _, m in body._received):
            continue
        m = _map(body._received)
        if abs(np.linalg.det(m[0])) < 1e-12:
            continue
        inside = _put(_within(m, (np.identity(3), np.zeros(3))), path)
        deep = 1e-3 if k in edge else 0.
        lo, hi = body._built.min(0)[:2], body._built.max(0)[:2]
        if isinstance(body, Disc):
            centre = (lo + hi) / 2
            hit = np.linalg.norm(inside[:, :2] - centre, axis=1) < (hi - lo)[0] / 2 - deep
        else:
            hit = np.all((inside[:, :2] > lo + deep) & (inside[:, :2] < hi - deep), axis=1)
        if hit.any():
            raise NotImplementedError(f"{_named(chart, edge)} runs through vertex {k!r} once vertex {moved!r} is "
                                      f"moved{remedy}")


# -- on the timeline -----------------------------------------------------------------------------
_PLACING = ("translation", "rotation", "angle", "scale", "geometry")


def _returns(compiler, node, prop, leaf, end) -> bool:
    """Whether a clip whose end reads the scene (an accent scales about a centre read as it
    starts) ends on the value it began with whatever it reads: asked with two sets of numbers
    in place of the reads."""
    from palladion import expr as X

    start = compiler.held(node, prop, at=leaf)
    if start is None or end is None:
        return False
    try:
        roots = [X.lift(v) for v in end(start)]
        for salt in (.7310, -1.3757):
            given = itertools.count(1)
            values = [float(v) for v in X.replace_leaves(roots, lambda e: None if e.op == X.Op.Const else salt * next(given))]
            if max(abs(v - s) for v, s in zip(values, start, strict=True)) > 1e-9:
                return False
    except (TypeError, ValueError, AttributeError, ArithmeticError, NotImplementedError):
        return False
    return True


def _leaves(node, prop, written, clips, compiler) -> list:
    """The animations whose clips on `node.prop` leave it elsewhere than they found it. A
    released clip hands it back; so does one that ends on the value it started from."""
    from palladion.animation.homotopies import ApplyWave
    from palladion.mobject.plain_reads import _moves
    from palladion.timeline.animation import manim_flags

    if len(written) != len(clips):  # a step or a clip the author wrote on the node itself
        return [None]
    out = []
    for (leaf, authors, end, _), clip in zip(written, clips, strict=True):
        by = authors or (leaf,)
        if clip.release or isinstance(leaf, ApplyWave) or all(manim_flags(a)[1] for a in by):
            continue  # taken off the screen by it, or back where it was
        if _moves(compiler, node, prop, leaf, end) and not _returns(compiler, node, prop, leaf, end):
            out.extend(by)
    return out


def _box(handle):
    p = np.asarray(handle._points)
    return None if p.dtype == object or not len(p) else np.concatenate([p.min(0), p.max(0)])


def _morphed(compiler, movers: dict) -> None:
    """Adds, to the movers of each part a morph draws in its place, the morph, where it ends
    on another extent."""
    from palladion.morph.kin import TransformFromCopy
    from palladion.morph.morphing import Morphing

    for item in compiler.items:
        if not isinstance(item, Morphing) or isinstance(item, TransformFromCopy):
            continue
        parts = {id(p): p for p in item.mobject.get_family() if id(p) in movers}
        if not parts:
            continue
        for source, target in item._families():
            part = parts.get(id(source.handle))
            if part is None:
                continue
            a, b = _box(part), _box(target.handle) if isinstance(target.handle, VMobject) else None
            movers[id(part)][id(item)] = (item, a is None or b is None or np.abs(a - b).max() > 1e-6)


def check_moves(chart, vertex, compiler) -> None:
    """Refuses an animation that moves a vertex, or one end of a link, apart from the link's
    other parts. One that moves them all together (the whole chart, or a morph of it, whose
    links run from route to route as its vertices do), one that only accents a vertex, and a
    link the author drives by an animation of its own are not refused."""
    seen = compiler.__dict__.setdefault("_charts_checked", {})
    movers = seen.get(id(chart))
    if movers is None:
        parts = chart._parts()
        movers = seen[id(chart)] = {id(p): {} for p in parts}
        for p in parts:
            for prop in _PLACING:
                clips = p.node.clips(prop)
                if clips:
                    for a in _leaves(p.node, prop, compiler.written.get((id(p.node), prop), ()), clips, compiler):
                        movers[id(p)][id(a)] = (a, True)
        _morphed(compiler, movers)
    if isinstance(vertex, (Link, Tip)):
        return
    name = next(k for k, v in chart.vertices.items() if v is vertex)
    for edge in vertex._links_of:
        ends = [movers[id(chart.vertices[k])] for k in edge]
        drawn = [movers[id(p)] for p in chart._drawn(edge)]
        sets = [*ends, *drawn]
        if any(a not in ends[0] and a not in ends[1] for d in drawn for a in d):
            continue  # an animation of the link's own
        for key, (item, _) in {k: v for m in sets for k, v in m.items()}.items():
            if not any(m[key][1] for m in sets if key in m) or all(key in m for m in sets):
                continue
            who = "an updater or a clip on its node" if item is None else \
                f"{type(item).__name__} at {item.site[0]}:{item.site[1]}"
            moved = next((k for k, m in zip(edge, ends) if key in m), name)
            staged = any(not isinstance(p.node.base("opacity"), float) for p in chart._parts())
            swap = ("this chart's parts come and go with its stages, which a morph cannot carry: fade between them, "
                    "`Parallel(FadeOut(chart), FadeIn(new))`") if staged else (
                    "the morph carries every link: `ReplacementTransform(chart, new)`")
            raise NotImplementedError(
                f"{who} moves vertex {moved!r} alone, and {_named(chart, edge)} would be left behind: a link is routed once, "
                "before the timeline, and follows no animation of one vertex. Move the vertex before the timeline (its "
                "links are drawn to it), animate the whole chart, or go to a copy with the vertex moved, `new = "
                "chart.copy(); VGroup(new.vertices[...], new.labels[...]).shift(...)`; " + swap)
