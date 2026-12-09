"""Manim's graph layouts by name (C3 V8): vertex positions as `Graph` and `DiGraph` place them.

`graph_layout(vertices, edges, layout, ...)` takes what Manim's `Graph` constructor
takes for its layout and returns a point per vertex. A named layout is computed as
Manim computes it: networkx's layout function called with Manim's arguments, and
Manim's own code where it has some (`tree`, `partite`, `random`). networkx, and scipy
behind `kamada_kawai`, are loaded at the first call that needs them, at build only:
positions are baked numbers, and nothing of either library reaches a package.

Differences from Manim, all because a layout here is baked into the package:
- With no `seed` in `layout_config`, `spring` and `random` use seed 0, where Manim
  draws a new layout on every run. A seed given is passed on and gives Manim's
  positions for it. The two other places networkx draws from the process's random
  generator are fixed likewise: `kamada_kawai` in three dimensions starts from the
  random positions of seed 0, and `spectral` from 500 vertices starts its iterative
  eigensolver from the generator of seed 0. A seed is a whole number: networkx also
  takes a generator, which a baked layout cannot.
- Vertices whose hash differs between processes (strings, above all) are laid out by
  their place in `vertices`: the graph networkx sees has them numbered in that order.
  networkx iterates sets of vertices in `planar` and `partite`, so in Manim such a
  graph is laid out differently from run to run; here it gets the layout Manim gives
  the same graph on numbered vertices. Vertices that are numbers, or tuples of
  numbers, go to networkx as they are and get Manim's positions. A set of vertices
  given as an argument (a part of `partitions` or of `nlist`, say) is taken in the
  order of `vertices`, for the same reason.
- `spectral` lays a graph out by eigenvectors, whose sign is whatever the host's linear
  algebra returns: the same library versions drew the same ladder as mirror images on
  two processors (OpenBLAS picks its kernels by processor), as they would in Manim. Each
  axis has a sign fixed by a rule on the positions: the first vertex, in the order of
  `vertices`, whose coordinate on that axis is clear of the layout's centre (by more
  than 1e-6 of the axis's largest distance from it) lies on the positive side. A layout
  here is therefore Manim's on some host up to a mirror on each axis, and does not
  change with the sign a host gives an eigenvector. It fixes that sign and nothing
  else: a repeated eigenvalue stays the difference below, and a graph whose first
  vertices sit within rounding of that 1e-6 can still be mirrored between hosts.
- `kamada_kawai`, `spectral` on a graph with a repeated eigenvalue, and `spring` run
  long are numerical solutions whose digits depend on the host's linear algebra, in
  Manim as here (the same library versions on two hosts differed by up to 7.8e-4 on
  a 3x3 grid's `kamada_kawai`). A package built on two hosts may therefore differ in
  those positions. Where the same positions are needed everywhere, pass them:
  `layout=` takes a dictionary of points.

Ported from `manim/mobject/graph.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file): `_determine_graph_layout`, `_partite_layout`,
`_random_layout`, the arguments `change_layout` passes on, and the scaling that ends
`_tree_layout`. The tree's placement itself is written here from its rule (below),
not copied: Manim's is taken from SageMath, which is GPL-licensed. Checked against
`tests/parity/goldens/graph_layouts.json`.
"""

from __future__ import annotations

import numbers
from collections.abc import Callable, Hashable, Mapping, Sequence

import numpy as np

_NETWORKX = {  # Manim's name -> networkx's function in `networkx.drawing.layout`
    "circular": "circular_layout",
    "kamada_kawai": "kamada_kawai_layout",
    "planar": "planar_layout",
    "shell": "shell_layout",
    "spectral": "spectral_layout",
    "spiral": "spiral_layout",
    "spring": "spring_layout",
}
_SEEDED = ("spring", "random")

#: Every layout name `graph_layout` takes: Manim's ten, and `layered` (`layered.py`).
LAYOUTS = ("circular", "kamada_kawai", "layered", "partite", "planar", "random", "shell", "spectral", "spiral",
           "spring", "tree")


def _networkx():
    try:
        import networkx
    except ImportError as e:  # the builder's environment is the dependency lock's venv
        raise ImportError("a named graph layout is computed by networkx, as in Manim, and it is not installed: "
                          "it is in the builder's environment (deps.lock, the venv's packages)") from e
    return networkx


def _graph(vertices, edges, directed: bool):
    nx = _networkx()
    g = nx.DiGraph() if directed else nx.Graph()
    g.add_nodes_from(vertices)
    g.add_edges_from(edges)
    return g


def _partite(g, scale=2, partitions=None, **kwargs):
    if partitions is None or len(partitions) == 0:
        raise ValueError("The partite layout requires partitions parameter to contain the partition of the vertices")
    for i, part in enumerate(partitions):
        for v in part:
            g.nodes[v]["subset"] = i
    for v in g.nodes:  # a vertex in no part goes to a side of its own
        if "subset" not in g.nodes[v]:
            g.nodes[v]["subset"] = len(partitions)
    return _networkx().multipartite_layout(g, scale=scale, **kwargs)


def _random(g, scale=2, **kwargs):
    # networkx places coordinates in [0, 1); Manim rescales them itself.
    pos = _networkx().random_layout(g, **kwargs)
    return {k: np.append(2 * scale * (v - np.array([0.5, 0.5])), [0]) for k, v in pos.items()}


def _tree_grid(g, root, down: bool) -> dict:
    """Each vertex's column and level, before scaling. The rule Manim's tree follows:
    a vertex's level is its depth (downward levels count negative); on every level a
    vertex takes the first free column, a free column being one past the last vertex
    placed there; subtrees are placed last child first, and a parent sits at the mean
    of its children's columns, or, if that column is taken on its own level, at the
    first free one, its whole subtree moving right with it."""
    children = {root: list(g.neighbors(root))}
    level = {root: 0}
    step = -1 if down else 1
    free: dict[int, float] = {}  # per level, the first free column
    column: dict = {}
    stack = [(root, False)]
    while stack:
        v, below_placed = stack.pop()
        if not below_placed:
            stack.append((v, True))
            for c in children[v]:  # pushed in order, so popped last child first
                children[c] = [u for u in g.neighbors(c) if u != v]
                level[c] = level[v] + step
                stack.append((c, False))
            continue
        at = free.get(level[v], 0.0)
        kids = children[v]
        x = sum(column[c] for c in kids) / float(len(kids)) if kids else at
        column[v] = x
        if x < at:
            shift = at - x
            subtree = [v]
            for u in subtree:  # grows as it is walked: the subtree, level by level
                column[u] = column[u] + shift
                free[level[u]] = max(column[u] + 1, free.get(level[u], 0.0))
                subtree.extend(children[u])
            x = at
        free[level[v]] = x + 1
    return {v: (column[v], level[v]) for v in column}


def _tree(g, root_vertex=None, scale=2, vertex_spacing=None, orientation="down"):
    nx = _networkx()
    if root_vertex is None:
        raise ValueError("The tree layout requires the root_vertex parameter")
    if not nx.is_tree(g):
        raise ValueError("The tree layout must be used with trees")
    pos = _tree_grid(g, root_vertex, orientation == "down")
    if len(pos) != len(g):
        missing = next(v for v in g.nodes if v not in pos)
        raise ValueError(f"The tree layout follows a directed graph's edges from the root: vertex {missing!r} is "
                         f"not reached from root_vertex {root_vertex!r}; direct the edges away from the root")
    xs = [x for x, _ in pos.values()]
    ys = [y for _, y in pos.values()]
    center = np.array([min(xs) + max(xs), min(ys) + max(ys), 0]) / 2
    width, height = max(xs) - min(xs), max(ys) - min(ys)
    if vertex_spacing is None:
        if isinstance(scale, (float, int)) and (width > 0 or height > 0):
            sf = 2 * scale / max(width, height)
        elif isinstance(scale, tuple):
            sw = 2 * scale[0] / width if scale[0] is not None and width > 0 else 1
            sh = 2 * scale[1] / height if scale[1] is not None and height > 0 else 1
            sf = np.array([sw, sh, 0])
        else:
            sf = 1
    else:
        sx, sy = vertex_spacing
        sf = np.array([sx, sy, 0])
    return {v: (np.array([x, y, 0]) - center) * sf for v, (x, y) in pos.items()}


_OWN = {"partite": _partite, "random": _random, "tree": _tree}


def _hash_stable(v) -> bool:
    """Whether `hash(v)` is the same in every process: a number, or a tuple of such.
    Not a NaN, which Python hashes by where the object lies in memory."""
    if isinstance(v, tuple):
        return all(_hash_stable(x) for x in v)
    return v is None or (isinstance(v, numbers.Number) and v == v)


def _in_vertex_order(config: dict, place: dict) -> dict:
    """`config` with every set of vertices it holds (a part of `partitions`, `nlist` or
    `subset_key`, or `fixed`) made a list in the order of `vertices`. networkx walks such a
    set in its hash table's order, which for names changes with the process and for
    numbers with the order they were put in."""

    def ordered(vs):
        return sorted(vs, key=lambda v: place.get(v, len(place))) if isinstance(vs, (set, frozenset)) else vs

    out = dict(config)
    for key in ("partitions", "nlist"):
        if out.get(key) is not None:
            out[key] = [ordered(vs) for vs in out[key]]
    if out.get("fixed") is not None:
        out["fixed"] = ordered(out["fixed"])
    if isinstance(out.get("subset_key"), Mapping):
        out["subset_key"] = {layer: ordered(vs) for layer, vs in out["subset_key"].items()}
    return out


def _numbered(config: dict, index: dict) -> dict:
    """`config` with the vertices it names replaced by their numbers: Manim's
    `partitions` and `root_vertex`, and networkx's `nlist`, `fixed`, `pos`, `dist` and a
    `subset_key` given as a dictionary of layers. A `pos`, `dist` or `fixed` may name
    what the graph lacks, as networkx allows: such a key gets a number past the
    vertices, since `spring` reads the range of every position it is given."""
    index = dict(index)

    def number(v):
        return index.setdefault(v, len(index))

    out = dict(config)
    for key in ("partitions", "nlist"):
        if out.get(key) is not None:
            out[key] = [[index[v] for v in vs] for vs in out[key]]
    if out.get("root_vertex") is not None:
        out["root_vertex"] = index[out["root_vertex"]]
    if isinstance(out.get("pos"), Mapping):
        out["pos"] = {number(v): p for v, p in out["pos"].items()}
    if isinstance(out.get("dist"), Mapping):
        out["dist"] = {number(u): {number(v): d for v, d in row.items()} for u, row in out["dist"].items()}
    if out.get("fixed") is not None:
        out["fixed"] = [number(v) for v in out["fixed"]]
    if isinstance(out.get("subset_key"), Mapping):
        out["subset_key"] = {layer: [index[v] for v in vs] for layer, vs in out["subset_key"].items()}
    return out


def _kamada_kawai(g, scale=2, **kwargs):
    # In three dimensions or more networkx starts the solver from random positions drawn
    # from the process's generator; a layout here starts from those of seed 0.
    nx = _networkx()
    if kwargs.get("pos") is None and kwargs.get("dim", 2) >= 3:
        kwargs["pos"] = nx.random_layout(g, dim=kwargs["dim"], seed=0)
    return nx.kamada_kawai_layout(g, scale=scale, **kwargs)


def _spectral(g, scale=2, center=None, dim=2, weight="weight", store_pos_as=None):
    # networkx's `spectral_layout`, with two changes. From 500 vertices networkx turns to
    # scipy's iterative eigensolver, which starts from a random vector, so the same graph
    # gives another layout on every call: here the same solve starts from the generator of
    # seed 0. And each eigenvector's sign, the host's, is replaced by the convention's.
    nx = _networkx()
    layout = nx.drawing.layout
    g, center = layout._process_params(g, center, dim)
    if len(g) <= 2:  # placed without an eigensolve
        return layout.spectral_layout(g, scale=scale, center=center, dim=dim, weight=weight)
    if len(g) < 500:
        a = nx.to_numpy_array(g, weight=weight)
        if g.is_directed():
            a += a.T
        pos = layout._spectral(a, dim)
    else:
        import scipy as sp

        a = nx.to_scipy_sparse_array(g, weight=weight, dtype="d")
        if g.is_directed():
            a = a + a.T
        n = a.shape[0]
        laplacian = sp.sparse.dia_array((a.sum(axis=1), 0), shape=(n, n)).tocsr() - a
        k = dim + 1
        values, vectors = sp.sparse.linalg.eigsh(laplacian, k, which="SM", ncv=max(2 * k + 1, int(np.sqrt(n))),
                                                 rng=np.random.default_rng(0))
        pos = np.real(vectors[:, np.argsort(values)[1:k]])  # the first is the zero eigenvalue's
    if pos.shape[1] < dim:
        pos = np.pad(pos, ((0, 0), (0, dim - pos.shape[1])), constant_values=0)
    # The rule is on the positions, which the rescaling can turn over (a negative scale; networkx
    # broadcasts one per axis or per vertex too): decided there, applied to whole eigenvectors.
    pos = _first_clear_coordinate_positive(pos, layout.rescale_layout(pos.copy(), scale=scale))
    return dict(zip(g, layout.rescale_layout(pos, scale=scale) + center))


def _first_clear_coordinate_positive(vectors: np.ndarray, positions: np.ndarray) -> np.ndarray:
    """`vectors`, a column per axis and a row per vertex in the graph's order (that of
    `vertices`: `graph_layout` adds them in it), with each column negated where the first
    coordinate of that axis in `positions` (the layout about its centre) that is clear of
    the centre is negative. Clear means farther from it than 1e-6 of the axis's largest
    distance, so a vertex at a structural zero (rounding's sign) is passed over; and the
    first, not the largest, which a symmetric graph has at two vertices of opposite sign (a
    ladder's ends) between which rounding picks. A column is negated whole and before the
    rescaling, so the layout is the one the solver gives when it returns that vector
    negated, to the bit."""
    out = np.array(vectors, dtype=float)
    for a in range(out.shape[1]):
        d = np.abs(positions[:, a])
        big = d.max()
        if big > 0 and positions[int(np.argmax(d > 1e-6 * big)), a] < 0:
            out[:, a] = -out[:, a]
    return out


_SOLVERS = {"kamada_kawai": _kamada_kawai, "spectral": _spectral}


def graph_layout(vertices: Sequence[Hashable], edges: Sequence[tuple[Hashable, Hashable]],
                 layout: str | Mapping | Callable = "spring", *, layout_scale=2, layout_config: dict | None = None,
                 root_vertex: Hashable | None = None, partitions: Sequence[Sequence[Hashable]] | None = None,
                 directed: bool = False) -> dict:
    """The point of each vertex, in the order of `vertices`, as a `numpy` array of three.

    `layout`, `layout_scale`, `layout_config`, `root_vertex` and `partitions` are those
    of Manim's `Graph`: a layout's name (`LAYOUTS`), a dictionary of points, which is
    returned as given, or a function `(graph, scale=..., **layout_config)` of a
    networkx graph. `directed` chooses the graph `DiGraph` builds. `layout="layered"`
    is Palladion's own and gives the positions of `layered_layout`, which also routes
    the edges: `layout_config` holds its keywords (`sizes`, `direction`, the gaps), and
    `layout_scale` does not apply, its positions being in the units of the sizes.
    """
    vertices = list(vertices)
    if isinstance(layout, Mapping):
        return {v: np.array(layout[v], dtype=float) for v in vertices}
    if not vertices:
        return {}
    config = dict(layout_config or {})
    if layout == "layered":
        from .layered import layered_layout

        return dict(layered_layout(vertices, edges, **config).positions)
    if partitions is not None and "partitions" not in config:
        config["partitions"] = partitions
    if root_vertex is not None and "root_vertex" not in config:
        config["root_vertex"] = root_vertex
    if isinstance(layout, str) and layout in _OWN | _NETWORKX:
        if layout in _SEEDED:
            seed = config.get("seed")
            if seed is not None and (isinstance(seed, bool) or not isinstance(seed, numbers.Integral)):
                raise TypeError(f"layout_config's seed is a whole number, not {type(seed).__name__}: a layout is "
                                "baked into the package, so it cannot draw from a generator that the process holds")
            config["seed"] = 0 if seed is None else int(seed)
        place = {v: i for i, v in enumerate(vertices)}
        config = _in_vertex_order(config, place)
        name = {v: v for v in vertices}
        if not all(_hash_stable(v) for v in vertices):
            name = place
            config = _numbered(config, name)
            edges = [(name[e[0]], name[e[1]], *e[2:]) for e in edges]
        g = _graph(name.values(), edges, directed)
        fn = _SOLVERS.get(layout) or _OWN.get(layout) or getattr(_networkx().drawing.layout, _NETWORKX[layout])
        pos = fn(g, scale=layout_scale, **config)
        pos = {v: pos[name[v]] for v in vertices}
    else:
        try:
            pos = layout(_graph(vertices, edges, directed), scale=layout_scale, **config)
        except TypeError as e:
            raise ValueError(f"The layout '{layout}' is neither a recognized layout, a layout function, "
                             "nor a vertex placement dictionary.") from e
    out = {}
    for v in vertices:
        p = np.asarray(pos[v], dtype=float)
        out[v] = p if p.shape[0] == 3 else np.append(p, [0.0])
    return out


__all__ = ["LAYOUTS", "graph_layout"]
