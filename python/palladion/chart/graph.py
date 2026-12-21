"""Small labelled graphs with stable placement over changes of topology."""

from __future__ import annotations

import math
from collections.abc import Mapping
from itertools import combinations

import numpy as np

from palladion import expr as X
from palladion.geometry import Circle, Polygon, RoundedRectangle
from palladion.graph import graph_layout, layered_layout
from palladion.mobject import VMobject
from palladion.text import Text

from . import links
from .phase import PhasedChart, track


_TIP = .17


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
    shapes = {k: RoundedRectangle(width=w, height=h, corner_radius=.09, **_style())
              for k, (w, h) in sizes.items()}
    return plan.positions, shapes, routes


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
    pairs = set(edges)
    routes = []
    for a, b in edges:
        if a == b:
            raise ValueError("use layout='layered' to route a self-loop")
        u, v = positions[a], positions[b]
        d = (v - u) / np.linalg.norm(v - u)
        # Give reciprocal edges distinct lanes, clipping each chord
        # back to the actual circle rather than its bounding square.
        shift = links.LANE if directed and (b, a) in pairs else 0.
        normal = np.array([-d[1], d[0], 0.])
        start = u + d * math.sqrt(radii[a]**2 - shift**2) + normal * shift
        end = v - d * math.sqrt(radii[b]**2 - shift**2) + normal * shift
        for k, center in positions.items():
            if k in (a, b):
                continue
            closest = start + np.clip((center - start) @ d, 0., (end - start) @ d) * d
            if np.linalg.norm(center - closest) < radii[k] + .09:
                raise ValueError(f"edge {(a, b)} meets {k!r}; try layout='layered' for routed edges")
        routes.append(np.linspace(start, end, 4))
    shapes = {k: Circle(radius=radii[k], **_style()) for k in labels}
    return positions, shapes, routes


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
            positions, shapes, routes = _layered(self.labels, pairs, direction)
        else:
            positions, shapes, routes = _round(self.labels, pairs, layout, layout_scale, layout_config, self.directed)

        def show(k, observations, *marks):
            if not all(k in state for state in observations):
                alpha = track([float(k in state) for state in observations], self.phase.value)
                for mark in marks:
                    mark.node.opacity = alpha
                    mark.node.visible = X.where(alpha > 0., 1., 0.)
            self.add(*marks)

        self.edges, self.tips = {}, {}
        for edge, path in zip(pairs, routes, strict=True):
            a, b = edge
            # Length-prefix the first key: punctuation is legal in a vertex name.
            name = f"{len(a)}:{a}{b}"
            color = "#bdbdbd"
            link = self.edges[edge] = VMobject(color=color, stroke_width=3, key=self.child_key(f"link.{name}"))
            link.add_cubic_bezier_curves(path)
            if self.directed:
                tangent = path[-1] - path[-2]
                d = tangent / np.linalg.norm(tangent)
                y = .07 * np.array([-d[1], d[0], 0.])
                base = path[-1] - _TIP * d
                tip = self.tips[edge] = Polygon(path[-1], base + y, base - y, stroke_width=0,
                                                color=color, fill_opacity=1., key=self.child_key(f"tip.{name}"))
                show(edge, changes, link, tip)
            else:
                show(edge, changes, link)
        self.vertices = shapes
        for k in names:
            shapes[k].node.key = self.child_key(f"body.{k}")
            show(k, stages, shapes[k].move_to(positions[k]), self.labels[k].move_to(positions[k]))
        links.remember(self, positions, layout == "layered")

    def _settle_form(self, compiler):
        links.settle(self, compiler)


class DiGraph(Graph):
    """Directed Graph. Edge and tip handles are keyed by (source, destination)."""

    directed = True


class Flowchart(DiGraph):
    """Layered, directed boxes. The layout routes links around all measured nodes."""

    def __init__(self, first, *revisions, labels=None, direction="down", key=None):
        super().__init__(first, *revisions, labels=labels, layout="layered", direction=direction, key=key)
