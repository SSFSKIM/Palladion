"""Small labelled graphs with stable placement over changes of topology."""

from __future__ import annotations

import math
from collections.abc import Mapping
from itertools import combinations

import numpy as np

from palladion import expr as X
from palladion.graph import graph_layout, layered_layout
from palladion.glyphs.parts import Ref
from palladion.text import Text

from .links import TIP as _TIP
from .links import Box, Disc, Link, Tip, aimed, bent, chord, tip_corners
from .phase import PhasedChart, track


def _observations(stages, directed):
    if not all(isinstance(s, Mapping) for s in stages):
        raise TypeError("each graph observation is an adjacency mapping")
    names = tuple(dict.fromkeys(k for s in stages for k in s))
    if not names or not all(isinstance(k, str) and k.strip() for k in names):
        raise ValueError("a graph needs nonempty vertex names")
    order = dict(zip(names, range(len(names))))
    changes = []
    for s in stages:
        pairs = {}
        for a, targets in s.items():
            if isinstance(targets, (str, bytes, set, frozenset)):
                raise TypeError("give each vertex an ordered sequence of neighbours")
            for b in targets:
                if b not in s:
                    raise ValueError(f"edge {a!r} → {b!r} names a missing vertex")
                pair = (a, b) if directed or order[a] <= order[b] else (b, a)
                pairs[pair] = None
        changes.append(pairs)
    return names, list(dict.fromkeys(e for s in changes for e in s)), changes


def _layered(labels, edges, direction):
    # Reserve space for distinct arrowheads even for a many-to-one join.
    along = 0 if direction in ("right", "left") else 1
    across = 1 - along
    degree = dict.fromkeys(labels, 0)
    for a, b in edges:
        if a != b:
            degree[a] += 1
            degree[b] += 1
    sizes = {}
    for k, label in labels.items():
        size = [max(1.1, label.width + .52), max(.68, label.height + .32)]
        size[across] = max(size[across], .26 * degree[k] + .16)
        sizes[k] = size
    # Reserve straight terminal runs on both faces. A tight S-curve
    # continuing under a tip could otherwise poke out through its side.
    # Take that room out of the inter-layer gap, not the diagram's scale.
    reserved = {k: size.copy() for k, size in sizes.items()}
    for box in reserved.values():
        box[along] += 2 * _TIP
    plan = layered_layout(list(labels), edges, sizes=reserved, direction=direction, layer_gap=1 - 2 * _TIP,
                          node_gap=.7, edge_gap=.38, port_spacing=.38)
    routes = []
    for (a, b), path in zip(edges, plan.routes, strict=True):
        if a != b:  # self-loops attach to a side, not to a reserved face
            offset = np.zeros(3)
            offset[along] = _TIP * np.sign(path[-1, along] - path[0, along])
            path = np.vstack((np.linspace(path[0] - offset, path[0], 4), path,
                              np.linspace(path[-1], path[-1] + offset, 4)))
        routes.append(path)
    shapes = {k: Box(width=w, height=h, corner_radius=.09, **_style())
              for k, (w, h) in sizes.items()}
    return plan.positions, shapes, routes, {}, {}


def _style():
    return dict(color="#338ced", stroke_width=2.5, fill_color="#15273c", fill_opacity=1.)


def _round(labels, edges, layout, scale, config, directed):
    radii = {k: max(.36, .5 * math.hypot(label.width, label.height) + .14) for k, label in labels.items()}
    positions = graph_layout(list(labels), edges, layout, layout_scale=scale, layout_config=config, directed=directed)
    for p in positions.values():
        if p.shape != (3,) or p[2] or not np.isfinite(p).all():
            raise ValueError("a vertex position is a finite (x, y, 0)")
    for a, b in combinations(labels, 2):
        if np.linalg.norm(positions[b] - positions[a]) < radii[a] + radii[b] + .3:
            raise ValueError(f"vertices {a!r} and {b!r} overlap or leave too little room; increase layout_scale")
    links = set(edges)
    routes, lanes = [], {}
    for a, b in edges:
        if a == b:
            raise ValueError("use layout='layered' to route a self-loop")
        u, v = positions[a], positions[b]
        d = (v - u) / np.linalg.norm(v - u)
        lanes[a, b] = .12 if directed and (b, a) in links else 0.
        route = chord((u, radii[a]), (v, radii[b]), lanes[a, b])
        start, end = route[[0, -1]]
        for k, center in positions.items():
            if k in (a, b):
                continue
            closest = start + np.clip((center - start) @ d, 0., (end - start) @ d) * d
            if np.linalg.norm(center - closest) < radii[k] + .09:
                raise ValueError(f"edge {(a, b)} meets {k!r}; try layout='layered' for routed edges")
        routes.append(route)
    shapes = {k: Disc(radius=radii[k], **_style()) for k in labels}
    return positions, shapes, routes, {k: (positions[k], radii[k]) for k in labels}, lanes


class Graph(PhasedChart):
    """One adjacency mapping per observation, including sinks with no neighbours.

    Graph({"a": ["b"], "b": []}, {"a": [], "b": []}) loses an edge
    during advance(). An undirected edge is keyed in first-seen vertex
    order, regardless of which end listed it. Revisions share the layout
    of their union, so the unaffected vertices and links never jump.
    Use labels={name: text} to keep names independent of the visible text.
    Named layouts take layout_config (e.g. {"root_vertex": "a"} for a
    tree). These and explicit layouts use circles with straight links; select
    'layered' for routed links and measured boxes, including self-loops.

    A link ends on its two vertices. Move or scale a vertex before the timeline
    (with its label: VGroup(g.vertices["a"], g.labels["a"]).shift(...)) and its
    links are drawn to it again; one that would then cross a vertex is refused.
    An animation moves the whole chart, or morphs it into a copy whose vertices
    stand elsewhere (ReplacementTransform(g, moved_copy); a cross-fade, where
    parts come and go with the stages). One that moves a single vertex away
    from its links is refused.
    """

    directed = False
    ONE_OBJECT = True

    def __init__(self, first, *revisions, labels=None, layout="circular", layout_scale=2.,
                 layout_config=None, direction="down", key=None):
        super().__init__(key=key)
        stages = (first, *revisions)
        names, pairs, changes = _observations(stages, self.directed)
        labels = {} if labels is None else labels
        if set(labels).difference(names):
            raise ValueError("display labels must name graph vertices")
        self.labels = {k: Text(labels.get(k, k), font_size=28, color="#efefef",
                               key=self.child_key(f"label.{k}")) for k in names}
        if layout == "layered":
            if layout_config:
                raise ValueError("use direction= for layered charts; spacing follows the labels")
            positions, shapes, routes, self._circles, self._lane = _layered(self.labels, pairs, direction)
        else:
            positions, shapes, routes, self._circles, self._lane = _round(
                self.labels, pairs, layout, layout_scale, layout_config, self.directed)

        def show(k, observations, *marks):
            if not all(k in state for state in observations):
                alpha = track([float(k in state) for state in observations], self.phase.value)
                for mark in marks:
                    mark.node.opacity = alpha
                    mark.node.visible = X.where(alpha > 0., 1., 0.)
            self.add(*marks)

        self._layered, self._routes = layout == "layered", dict(zip(pairs, routes, strict=True))
        self.edges, self.tips = {}, {}
        for edge, path in zip(pairs, routes, strict=True):
            a, b = edge
            # Length-prefix the first key: punctuation is legal in a vertex name.
            name = f"{len(a)}:{a}{b}"
            color = "#bdbdbd"
            link = self.edges[edge] = Link(color=color, stroke_width=3, key=self.child_key(f"link.{name}"))
            link.add_cubic_bezier_curves(path)
            if self.directed:
                tip = self.tips[edge] = Tip(*tip_corners(path), stroke_width=0, color=color, fill_opacity=1.,
                                            key=self.child_key(f"tip.{name}"))
                show(edge, changes, link, tip)
            else:
                show(edge, changes, link)
        self.vertices = shapes
        for k in names:
            shapes[k].node.key = self.child_key(f"body.{k}")
            show(k, stages, shapes[k].move_to(positions[k]), self.labels[k].move_to(positions[k]))
        for edge in pairs:
            for part in self._drawn(edge):
                part._join(self, edge)
        for k, shape in shapes.items():
            shape._join(self, *(e for e in pairs if k in e))

    def _drawn(self, edge) -> list:
        return [self.edges[edge], *([self.tips[edge]] if edge in self.tips else ())]

    def _holds(self, part) -> bool:
        return any(part is p for p in self._parts())

    def _parts(self) -> list:
        return [*self.vertices.values(), *self.edges.values(), *self.tips.values()]

    def _route(self, edge, ends):
        return bent(self._routes[edge], ends) if self._layered else aimed(self, edge, ends)

    def _copied(self) -> None:
        super()._copied()
        for part in self._parts():
            part._diagram = Ref(self)


class DiGraph(Graph):
    """Directed Graph. Edge and tip handles are keyed by (source, destination)."""

    directed = True


class Flowchart(DiGraph):
    """Layered, directed boxes. The layout routes links around all measured nodes."""

    def __init__(self, first, *revisions, labels=None, direction="down", key=None):
        super().__init__(first, *revisions, labels=labels, layout="layered", direction=direction, key=key)
