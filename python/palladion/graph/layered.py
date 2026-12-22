"""A layered layout with routed edges (C3 V8): what a flowchart or a dependency graph needs.

`layered_layout(vertices, edges, sizes=...)` places a directed graph in layers and
routes every edge, by the classic four steps (Sugiyama, Tagawa and Toda):

1. **Layers by longest path.** A cycle is broken by reversing the edges that close it
   in a depth-first walk from the vertices in the order given; a vertex's layer is then
   the length of the longest path that reaches it. An edge that spans several layers
   gets a waypoint in each layer between.
2. **Crossings reduced** by sweeping the layers down and up, ordering each by the mean
   position of its neighbours in the layer before, keeping the best order seen, then
   exchanging neighbours while that removes a crossing.
3. **Coordinates** within a layer by Brandes and Köpf's method ("Fast and Simple
   Horizontal Coordinate Assignment", 2001): four aligned layouts, each compacted,
   and their two middle values averaged, which draws long edges straight and keeps
   every pair of neighbouring boxes `node_gap` apart, and a passing edge `edge_gap`
   from the boxes and edges beside it.
4. **Routes.** An edge leaves its source's box at a port (by default the middle) on the side facing the
   next layer, runs straight through each layer it passes (at its waypoint, in the
   space kept for it there) and crosses each gap between layers on one curve that
   stays inside the gap. So a route meets no node's box but its two ends', which it
   touches at their outlines and does not enter. Edges that join the same two
   vertices of neighbouring layers (there and back, or given twice) bow apart, and an
   edge from a vertex to itself is a loop off the side of its box.

The result is the same bytes in any process and on any host: the arithmetic is only
additions, multiplications, divisions and comparisons of doubles, in an order fixed
by the order of `vertices` and `edges`, and nothing is iterated in hash order.
"""

from __future__ import annotations

import math
from collections.abc import Hashable, Mapping, Sequence
from dataclasses import dataclass

import numpy as np

_DIRECTIONS = ("down", "up", "right", "left")
_ROUTES = ("smooth", "polyline")


@dataclass(frozen=True)
class LayeredLayout:
    """`positions`: each vertex's centre, a point of three. `routes`: one array per edge,
    in the order of `edges`, of Manim's cubic control points (four per curve, each curve
    starting where the last ended), running from the edge's first vertex to its second.
    `layers`: the vertices of each layer, in their order along it."""

    positions: dict
    routes: list
    layers: tuple


def _break_cycles(n: int, edges: list) -> list:
    """Per edge, whether it is reversed: the edges that close a cycle in a depth-first
    walk from the vertices in order."""
    out = [[] for _ in range(n)]
    for k, (u, v) in enumerate(edges):
        if u != v:
            out[u].append((v, k))
    state = [0] * n  # 0 not seen, 1 on the walk's path, 2 done
    reverse = [False] * len(edges)
    for start in range(n):
        if state[start]:
            continue
        state[start] = 1
        path = [(start, 0)]
        while path:
            v, i = path[-1]
            if i == len(out[v]):
                state[v] = 2
                path.pop()
                continue
            path[-1] = (v, i + 1)
            w, k = out[v][i]
            if state[w] == 1:
                reverse[k] = True
            elif state[w] == 0:
                state[w] = 1
                path.append((w, 0))
    return reverse


def _longest_path_ranks(n: int, arcs: list) -> list:
    succ = [[] for _ in range(n)]
    waiting = [0] * n
    for a, b in arcs:
        succ[a].append(b)
        waiting[b] += 1
    rank = [0] * n
    ready = [v for v in range(n) if waiting[v] == 0]
    for v in ready:  # grows as it is walked
        for w in succ[v]:
            rank[w] = max(rank[w], rank[v] + 1)
            waiting[w] -= 1
            if waiting[w] == 0:
                ready.append(w)
    return rank


def _inversions(seq: list, size: int) -> int:
    """Pairs i < j with seq[i] > seq[j], the values being positions below `size`."""
    tree = [0] * (size + 1)
    count = 0
    for seen, p in enumerate(seq):
        i, le = p + 1, 0
        while i > 0:
            le += tree[i]
            i -= i & -i
        count += seen - le
        i = p + 1
        while i <= size:
            tree[i] += 1
            i += i & -i
    return count


class _Layers:
    """The layered graph: real vertices 0..n-1, then a waypoint for every layer an arc
    passes through. `chains[k]` is arc k's nodes, from its upper end to its lower."""

    def __init__(self, n: int, rank: list, arcs: dict):
        self.real = n
        self.rank = list(rank)
        self.up = [[] for _ in range(n)]    # neighbours one layer before
        self.down = [[] for _ in range(n)]  # neighbours one layer after
        self.chains = {}
        for k, (a, b) in arcs.items():
            chain = [a]
            for r in range(rank[a] + 1, rank[b]):
                chain.append(len(self.rank))
                self.rank.append(r)
                self.up.append([])
                self.down.append([])
            chain.append(b)
            self.chains[k] = chain
            for p, q in zip(chain, chain[1:]):
                self.down[p].append(q)
                self.up[q].append(p)
        self.count = len(self.rank)
        self.order = self._first_order()

    def _first_order(self) -> list:
        """Each layer in the order a depth-first walk from the top reaches its nodes."""
        layers = [[] for _ in range(max(self.rank, default=-1) + 1)]
        seen = [False] * self.count
        for start in sorted(range(self.count), key=lambda v: (self.rank[v], v)):
            if seen[start]:
                continue
            seen[start] = True
            layers[self.rank[start]].append(start)
            path = [(start, 0)]
            while path:
                v, i = path[-1]
                if i == len(self.down[v]):
                    path.pop()
                    continue
                path[-1] = (v, i + 1)
                w = self.down[v][i]
                if not seen[w]:
                    seen[w] = True
                    layers[self.rank[w]].append(w)
                    path.append((w, 0))
        return layers

    def crossings(self, order: list) -> int:
        total = 0
        for upper, lower in zip(order, order[1:]):
            at = {v: i for i, v in enumerate(lower)}
            total += _inversions([at[w] for v in upper for w in sorted(self.down[v], key=at.__getitem__)], len(lower))
        return total

    def _sweep(self, order: list, downward: bool) -> None:
        ranks = range(1, len(order)) if downward else range(len(order) - 2, -1, -1)
        near = self.up if downward else self.down
        for r in ranks:
            at = {v: i for i, v in enumerate(order[r - 1 if downward else r + 1])}
            layer = order[r]
            keyed = []
            for i, v in enumerate(layer):
                if near[v]:
                    keyed.append((sum(at[w] for w in near[v]) / len(near[v]), i, v))
            keyed.sort()
            placed = iter(keyed)
            order[r] = [next(placed)[2] if near[v] else v for v in layer]  # one with no neighbour keeps its place

    def _exchange(self, order: list) -> None:
        """Swaps two neighbours in a layer while that removes a crossing."""
        at = {v: i for layer in order for i, v in enumerate(layer)}

        def crossing(u, v) -> int:
            return sum(1 for near in (self.up, self.down) for a in near[u] for b in near[v] if at[a] > at[b])

        improved, rounds = True, 0
        while improved and rounds < 32:
            improved, rounds = False, rounds + 1
            for layer in order:
                for i in range(len(layer) - 1):
                    u, v = layer[i], layer[i + 1]
                    if crossing(v, u) < crossing(u, v):
                        layer[i], layer[i + 1] = v, u
                        at[u], at[v] = i + 1, i
                        improved = True

    def reduce_crossings(self) -> None:
        best = [list(layer) for layer in self.order]
        fewest = self.crossings(best)
        order = [list(layer) for layer in best]
        stale = 0
        for i in range(24):
            if fewest == 0 or stale == 4:
                break
            self._sweep(order, downward=i % 2 == 0)
            c = self.crossings(order)
            if c < fewest:
                best, fewest, stale = [list(layer) for layer in order], c, 0
            else:
                stale += 1
        if fewest:
            self._exchange(best)
        self.order = best


def _align(order: list, near: list, conflicts: set):
    """Brandes and Köpf's vertical alignment: each node joins the block of its median
    neighbour in the layer before, unless that would cross a block already made or a
    marked segment."""
    root = {v: v for layer in order for v in layer}
    align = dict(root)
    at = {v: i for layer in order for i, v in enumerate(layer)}
    for layer in order:
        last = -1
        for v in layer:
            ws = sorted(near[v], key=at.__getitem__)
            if not ws:
                continue
            for i in sorted({(len(ws) - 1) // 2, len(ws) // 2}):
                w = ws[i]
                if align[v] == v and last < at[w] and (min(v, w), max(v, w)) not in conflicts:
                    align[w] = v
                    align[v] = root[v] = root[w]
                    last = at[w]
    return root, align


def _compact(order: list, root: dict, sep, box) -> dict:
    """Places the blocks: each as far left as its left neighbours allow, then as far
    right as its right neighbours allow without moving them. A node keeps `sep` from
    the node before it in its layer, and a box (`box(v)`) also from the last box
    before it, whatever edges pass between the two."""
    blocks: dict = {}   # block -> {block to its right: least distance}
    before: dict = {}
    for layer in order:
        last_box = None
        for i, v in enumerate(layer):
            b = root[v]
            blocks.setdefault(b, {})
            before.setdefault(b, {})
            for u in {layer[i - 1] if i else None, last_box if box(v) else None} - {None}:
                a = root[u]
                d = max(sep(u, v), blocks[a].get(b, 0.0))
                blocks[a][b] = d
                before[b][a] = d
            if box(v):
                last_box = v
    waiting = {b: len(before[b]) for b in blocks}
    ready = [b for b in blocks if waiting[b] == 0]
    for b in ready:  # grows as it is walked: every block after the blocks to its left
        for c in blocks[b]:
            waiting[c] -= 1
            if waiting[c] == 0:
                ready.append(c)
    x = {}
    for b in ready:
        x[b] = max((x[a] + d for a, d in before[b].items()), default=0.0)
    for b in reversed(ready):
        if blocks[b]:
            x[b] = max(x[b], min(x[c] - d for c, d in blocks[b].items()))
    return {v: x[root[v]] for layer in order for v in layer}


def _coordinates(g: _Layers, breadth: list, node_gap: float, edge_gap: float) -> list:
    """Brandes and Köpf: the coordinate of every node along its layer."""
    order = g.order
    waypoint = [v >= g.real for v in range(g.count)]
    # A segment between two real nodes, or a real node and a waypoint, that crosses a
    # segment between two waypoints (a long edge's straight part) gives way to it.
    conflicts = set()
    for upper, layer in zip(order, order[1:]):
        at = {v: i for i, v in enumerate(upper)}
        k0, scan = 0, 0
        for i, v in enumerate(layer):
            inner = next((w for w in g.up[v] if waypoint[w]), None) if waypoint[v] else None
            if inner is None and i != len(layer) - 1:
                continue
            k1 = at[inner] if inner is not None else len(upper)
            for s in layer[scan:i + 1]:
                for u in g.up[s]:
                    if (at[u] < k0 or k1 < at[u]) and not (waypoint[u] and waypoint[s]):
                        conflicts.add((min(u, s), max(u, s)))
            scan, k0 = i + 1, k1

    def sep(left, right):
        gap = edge_gap if waypoint[left] or waypoint[right] else node_gap
        return (breadth[left] + breadth[right]) / 2 + gap

    layouts = []
    for upward in (True, False):
        for leftward in (True, False):
            layers = order if upward else order[::-1]
            if not leftward:
                layers = [layer[::-1] for layer in layers]
            root, _ = _align(layers, g.up if upward else g.down, conflicts)
            x = _compact(layers, root, sep, lambda v: not waypoint[v])
            layouts.append((leftward, x if leftward else {v: -c for v, c in x.items()}))
    if not layouts[0][1]:
        return []

    def extent(x):
        return max(x[v] + breadth[v] / 2 for v in x), min(x[v] - breadth[v] / 2 for v in x)

    narrowest = min(layouts, key=lambda l: extent(l[1])[0] - extent(l[1])[1])[1]
    lo, hi = min(narrowest.values()), max(narrowest.values())
    shifted = []
    for leftward, x in layouts:
        delta = lo - min(x.values()) if leftward else hi - max(x.values())
        shifted.append({v: c + delta for v, c in x.items()})
    out = [0.0] * g.count
    for v in range(g.count):
        four = sorted(x[v] for x in shifted)
        out[v] = (four[1] + four[2]) / 2
    return out


def _line(p, q) -> list:
    """A straight segment as a cubic, its handles at the thirds, as Manim writes one."""
    return [p, (p[0] + (q[0] - p[0]) / 3, p[1] + (q[1] - p[1]) / 3),
            (p[0] + (q[0] - p[0]) * 2 / 3, p[1] + (q[1] - p[1]) * 2 / 3), q]


def _sizes(sizes, vertices: list) -> list:
    if sizes is None:
        return [(0.0, 0.0)] * len(vertices)

    def box(size, of) -> tuple:
        w, h = float(size[0]), float(size[1])
        if not (0 <= w < math.inf and 0 <= h < math.inf):
            raise ValueError(f"the size of {of} is a finite width and height, zero or more, not {size!r}")
        return w, h

    if isinstance(sizes, Mapping):
        return [box(sizes[v], repr(v)) if v in sizes else (0.0, 0.0) for v in vertices]
    return [box(sizes, "every vertex")] * len(vertices)


def layered_layout(vertices: Sequence[Hashable], edges: Sequence[tuple[Hashable, Hashable]], *, sizes=None,
                   direction: str = "down", layer_gap: float = 1.0, node_gap: float = 0.5,
                   edge_gap: float | None = None, route: str = "smooth", port_spacing: float = 0.) -> LayeredLayout:
    """Lays a directed graph out in layers and routes its edges (the module's docstring
    says how).

    `edges` are `(from, to)` pairs; a second edge between the same two vertices is
    routed beside the first. `sizes` is each vertex's box, `{vertex: (width, height)}`, or one
    `(width, height)` for all; a vertex with none is a point. `direction` is where the
    layers lead: "down" (the first layer at the top), "up", "right" or "left".
    `layer_gap` is the space between the boxes of one layer and the next, `node_gap`
    the space between neighbouring boxes of a layer, and `edge_gap` (half of `node_gap`
    unless given) the space kept around an edge passing through a layer. `route` is
    "smooth" (one S-curve across each gap) or "polyline" (a straight segment there).
    `port_spacing` spreads the ends on each facing side in the order
    of their adjacent waypoints, capped so each stays within the box.
    The layout is centred on the origin, in the units of `sizes` and the gaps.
    """
    if direction not in _DIRECTIONS:
        raise ValueError(f"direction is one of {', '.join(_DIRECTIONS)}, not {direction!r}")
    if route not in _ROUTES:
        raise ValueError(f"route is one of {', '.join(_ROUTES)}, not {route!r}")
    if not 0 <= port_spacing < math.inf:
        raise ValueError("port_spacing is a finite length, zero or more")
    for name, gap in (("layer_gap", layer_gap), ("node_gap", node_gap), ("edge_gap", edge_gap)):
        if gap is not None and not 0 <= gap < math.inf:
            raise ValueError(f"{name} is a finite length, zero or more, not {gap!r}")
    vertices = list(vertices)
    number = {v: i for i, v in enumerate(vertices)}
    if len(number) != len(vertices):
        raise ValueError("a vertex is listed twice")
    n = len(vertices)
    try:
        pairs = [(number[e[0]], number[e[1]]) for e in edges]
    except KeyError as e:
        raise ValueError(f"an edge names {e.args[0]!r}, which is not a vertex") from None
    edge_gap = node_gap / 2 if edge_gap is None else edge_gap
    sideways = direction in ("right", "left")
    boxes = _sizes(sizes, vertices)
    breadth = [b[1] if sideways else b[0] for b in boxes]  # along the layer
    depth = [b[0] if sideways else b[1] for b in boxes]    # across it

    # 1. Layers.
    reverse = _break_cycles(n, pairs)
    arcs = {k: ((v, u) if reverse[k] else (u, v)) for k, (u, v) in enumerate(pairs) if u != v}
    rank = _longest_path_ranks(n, list(arcs.values()))
    g = _Layers(n, rank, arcs)

    # 2. Order within the layers.
    g.reduce_crossings()

    # 3. Coordinates: s along a layer, r across the layers.
    breadth += [0.0] * (g.count - n)
    s = _coordinates(g, breadth, node_gap, edge_gap)
    band = []  # per layer, where its boxes begin and end across the layers
    r0 = 0.0
    for layer in g.order:
        d = max((depth[v] for v in layer if v < n), default=0.0)
        band.append((r0, r0 + d))
        r0 += d + layer_gap
    r = [(band[g.rank[v]][0] + band[g.rank[v]][1]) / 2 for v in range(g.count)]
    if n:
        s_mid = (min(s[v] - breadth[v] / 2 for v in range(n)) + max(s[v] + breadth[v] / 2 for v in range(n))) / 2
        r_mid = (min(r[v] - depth[v] / 2 for v in range(n)) + max(r[v] + depth[v] / 2 for v in range(n))) / 2
        s = [c - s_mid for c in s]
        r = [c - r_mid for c in r]
        band = [(a - r_mid, b - r_mid) for a, b in band]

    # 4. Routes, in (s, r).
    # Assign ports after cycle breaking: a return edge and a forward
    # edge can share a side. Keep the straight segment inside each
    # layer at the port's own coordinate, even for unequal box depths.
    ports = {}
    if port_spacing:
        sides = {}
        for k, chain in g.chains.items():
            for end, adjacent in ((0, 1), (-1, -2)):
                sides.setdefault((chain[end], end), []).append((s[chain[adjacent]], k))
        for (v, end), neighbours in sides.items():
            n_ports = len(neighbours)
            step = min(port_spacing, breadth[v] / n_ports)
            for j, (_, k) in enumerate(sorted(neighbours)):
                ports[k, end] = s[v] + step * (j - (n_ports - 1) / 2)

    def path_of(k: int) -> list:
        chain = g.chains[k]
        a, b = chain[0], chain[-1]
        start, finish = ports.get((k, 0), s[a]), ports.get((k, -1), s[b])
        pts = [(start, r[a] + depth[a] / 2), (start, band[g.rank[a]][1])]
        for w in chain[1:-1]:
            pts += [(s[w], band[g.rank[w]][0]), (s[w], band[g.rank[w]][1])]
        pts += [(finish, band[g.rank[b]][0]), (finish, r[b] - depth[b] / 2)]
        return pts

    def curves_of(pts: list, bow: float) -> list:
        """Straight where the path runs through a layer; across a gap, one curve that
        leaves and arrives along the layers' direction, so it stays inside the gap.
        `bow` moves the middle of a one-gap route sideways (edges that share both ends)."""
        out = []
        for i, (p, q) in enumerate(zip(pts, pts[1:])):
            if p == q:
                continue
            mid = (p[1] + q[1]) / 2
            if i % 2 == 0:  # even steps run through a layer's band
                out += _line(p, q)
            elif route == "smooth":
                out += [p, (p[0] + bow * 4 / 3, mid), (q[0] + bow * 4 / 3, mid), q]
            elif bow:
                via = ((p[0] + q[0]) / 2 + bow, mid)
                out += _line(p, via) + _line(via, q)
            else:
                out += _line(p, q)
        return out or _line(pts[0], pts[-1])

    # Edges that join the same two vertices of neighbouring layers (a pair there and back,
    # or an edge given twice) would lie on one curve: they bow apart, `edge_gap` between them.
    shared: dict = {}
    for k, chain in g.chains.items():
        if len(chain) == 2:
            shared.setdefault((chain[0], chain[1]), []).append(k)
    bow = {k: (j - (len(ks) - 1) / 2) * edge_gap for ks in shared.values() for j, k in enumerate(ks)}

    def loop_room(v: int, side: int) -> float:
        """How far a loop may reach off `v`'s side (+1 after it in its layer, -1 before):
        short of the next box or passing edge there, and, since a loop is three quarters
        as tall as it is long, of the layers before and after where there are any."""
        layer = g.order[g.rank[v]]
        i = layer.index(v) + side
        if 0 <= i < len(layer):
            w = layer[i]
            beside = side * (s[w] - s[v]) - (breadth[w] + breadth[v]) / 2
        else:
            beside = max(node_gap, breadth[v] / 2, depth[v] / 2) or 1.0
        across = math.inf
        if len(g.order) > 1:
            across = ((band[g.rank[v]][1] - band[g.rank[v]][0]) / 2 + layer_gap) / 0.75
        return 0.8 * min(beside, across)

    loops: dict = {}  # per vertex, its loops: each inside the one before
    for k, (u, v) in enumerate(pairs):
        if u == v:
            loops.setdefault(u, []).append(k)

    routes_sr = []
    for k, (u, v) in enumerate(pairs):
        if u == v:  # a loop off a side of the box that has room, inside the space beside it
            side = 1 if loop_room(u, 1) >= loop_room(u, -1) else -1
            size = loop_room(u, side) * (len(loops[u]) - loops[u].index(k)) / len(loops[u])
            p = (s[u] + side * breadth[u] / 2, r[u])
            reach = p[0] + side * size * 4 / 3
            routes_sr.append([p, (reach, p[1] - size), (reach, p[1] + size), p])
            continue
        curves = curves_of(path_of(k), bow.get(k, 0.0))
        routes_sr.append(curves[::-1] if reverse[k] else curves)

    def point(c, d) -> list:
        if direction == "down":
            return [c, -d, 0.0]
        if direction == "up":
            return [c, d, 0.0]
        if direction == "right":
            return [d, -c, 0.0]
        return [-d, -c, 0.0]

    positions = {v: np.array(point(s[i], r[i])) for i, v in enumerate(vertices)}
    routes = [np.array([point(c, d) for c, d in pts]) for pts in routes_sr]
    layers = tuple(tuple(vertices[v] for v in layer if v < n) for layer in g.order)
    return LayeredLayout(positions, routes, layers)


__all__ = ["LayeredLayout", "layered_layout"]
