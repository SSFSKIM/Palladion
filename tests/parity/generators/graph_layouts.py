"""Golden: the vertex positions Manim CE 0.20.1 gives its named graph layouts (C3 V8).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/graph_layouts.py

Each case is one `Graph` or `DiGraph` of Manim: `vertices`, `edges`, `directed`, the
constructor's layout arguments (`layout`, `layout_scale`, `layout_config`, `root_vertex`,
`partitions`; a key is absent where the argument is not given), and `positions`, the
layout's point per vertex in the order of `vertices`. A tuple argument (`layout_scale`
of a tree, `vertex_spacing`) is written as `{"tuple": [...]}`.

What is registered, and why not more. Manim calls networkx for most layouts, under
this venv networkx 3.7 on scipy 1.18.1 and numpy 2.5.5, and the goldens show that
`palladion.graph` calls it as Manim does and reproduces Manim's own arithmetic around
the call. Three layouts run numerical code whose result differs between hosts with the
same three versions (measured between this Mac and the Linux reference machine):
`kamada_kawai` (an L-BFGS-B minimisation: up to 7.8e-4 on a 3x3 grid), `spectral`
(eigenvectors: any basis of a repeated eigenvalue's space) and `spring` beyond its
default 50 iterations (2.3e-3 at 200). So `kamada_kawai` is registered only on graphs
where the two hosts agreed to 1e-12, `spectral` only where the second and third
Laplacian eigenvalues are simple, and `spring` at its default iterations with a seed.
And `planar` and `partite` are registered only on integer vertices (see `PLANAR`).
`shell` is computed by networkx in single precision, where numpy's cosine and sine
differ by a unit in the last place between hosts (1.19e-7 on one coordinate), so its
cases are compared to 1e-6; every other case to 1e-9.
Two runs of this script write the same bytes; a difference means a case depends on
the process and does not belong here.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402
from manim import DiGraph, Graph  # noqa: E402

from _golden import f64, write  # noqa: E402


def _graphs() -> dict:
    g = {}
    g["path6"] = (list(range(6)), [(i, i + 1) for i in range(5)])
    g["cycle7"] = (list(range(7)), [(i, (i + 1) % 7) for i in range(7)])
    g["k4"] = (list(range(4)), [(i, j) for i in range(4) for j in range(i + 1, 4)])
    g["grid3"] = (list(range(9)), [(r * 3 + c, r * 3 + c + 1) for r in range(3) for c in range(2)]
                  + [(r * 3 + c, r * 3 + c + 3) for r in range(2) for c in range(3)])
    g["tree10"] = (list(range(10)), [(0, 1), (0, 2), (1, 3), (1, 4), (2, 5), (2, 6), (3, 7), (5, 8), (5, 9)])
    g["wheel8"] = (list(range(8)), [(0, i) for i in range(1, 8)] + [(i, i % 7 + 1) for i in range(1, 8)])
    g["two_comp"] = (list(range(7)), [(0, 1), (1, 2), (2, 0), (3, 4), (4, 5), (5, 6)])
    g["petersen"] = (list(range(10)), [(i, (i + 1) % 5) for i in range(5)] + [(i, i + 5) for i in range(5)]
                     + [(5 + i, 5 + (i + 2) % 5) for i in range(5)])
    g["ladder24"] = (list(range(24)), [(i, i + 1) for i in range(11)] + [(12 + i, 13 + i) for i in range(11)]
                     + [(i, i + 12) for i in range(12)])
    # Vertices that are strings, given in an order that is not sorted, with a lone vertex.
    g["named"] = (["root", "b", "a", "leaf", "c", "alone"], [("root", "b"), ("root", "a"), ("a", "leaf"), ("b", "c")])
    g["named_tree"] = (["root", "b", "a", "leaf", "c", "d"],
                       [("root", "b"), ("root", "a"), ("a", "leaf"), ("b", "c"), ("b", "d")])
    g["one"] = ([0], [])
    g["pair"] = (["u", "v"], [("u", "v")])
    return g


ALL = ["path6", "cycle7", "k4", "grid3", "tree10", "wheel8", "two_comp", "petersen", "ladder24", "named", "one", "pair"]
# `planar` and `partite` iterate sets of vertices inside networkx, so with vertices that
# are strings Manim's own result changes with the process's hash seed: no golden.
PLANAR = [n for n in ALL if n not in ("petersen", "named", "pair")]
TREES = ["path6", "tree10", "named_tree", "one", "pair"]
ROOT = {"path6": 2, "tree10": 0, "named_tree": "root", "one": 0, "pair": "u"}


def _cases() -> list:
    out = []

    def add(graph, layout, directed=False, **kw):
        out.append({"graph": graph, "layout": layout, "directed": directed, **kw})

    for n in ALL:
        for directed in (False, True):
            add(n, "circular", directed)
            add(n, "shell", directed)
            add(n, "spiral", directed)
            add(n, "random", directed, layout_config={"seed": 11})
            add(n, "spring", directed, layout_config={"seed": 7})
        add(n, "spring", layout_config={"seed": 0})
        add(n, "random", layout_config={"seed": 0})
    for n in PLANAR:
        for directed in (False, True):
            add(n, "planar", directed)
    # Parameters: the scale, and each layout's own keywords through layout_config.
    add("cycle7", "circular", layout_scale=3.5)
    add("cycle7", "circular", layout_config={"center": [1.0, -0.5]})
    add("cycle7", "circular", layout_config={"dim": 3})
    add("wheel8", "shell", layout_config={"nlist": [[0], [1, 2, 3, 4, 5, 6, 7]]})
    add("wheel8", "shell", layout_scale=1.25, layout_config={"nlist": [[0], [1, 2, 3], [4, 5, 6, 7]], "rotate": 0.3})
    add("ladder24", "spiral", layout_config={"resolution": 0.6, "equidistant": True})
    add("grid3", "planar", layout_scale=0.75)
    add("grid3", "random", layout_scale=3.0, layout_config={"seed": 5})
    add("grid3", "spring", layout_scale=1.5, layout_config={"seed": 3, "k": 0.4})
    add("tree10", "spring", layout_config={"seed": 12, "center": [0.5, 0.25]})
    # Trees: the root, both orientations, a float scale, a per-axis scale, a spacing.
    for n in TREES:
        add(n, "tree", root_vertex=ROOT[n])
        if n != "path6":  # directed, its edges do not all lead away from vertex 2
            add(n, "tree", True, root_vertex=ROOT[n])
        add(n, "tree", layout_config={"root_vertex": ROOT[n], "orientation": "up"})
    add("tree10", "tree", root_vertex=5)
    add("tree10", "tree", root_vertex=0, layout_scale=3.0)
    add("tree10", "tree", root_vertex=0, layout_scale={"tuple": [3.0, 1.5]})
    add("tree10", "tree", root_vertex=0, layout_scale={"tuple": [None, 1.5]})
    add("tree10", "tree", root_vertex=0, layout_config={"vertex_spacing": {"tuple": [0.75, 1.25]}})
    add("named_tree", "tree", root_vertex="a", layout_config={"vertex_spacing": {"tuple": [1.0, 0.5]}, "orientation": "up"})
    # Partite: two and three parts, a vertex left out of every part, a given alignment.
    add("grid3", "partite", partitions=[[0, 2, 4, 6, 8], [1, 3, 5, 7]])
    add("grid3", "partite", True, partitions=[[0, 1, 2], [3, 4, 5], [6, 7, 8]])
    add("grid3", "partite", partitions=[[0, 1, 2], [3, 4, 5]], layout_scale=3.0)
    add("tree10", "partite", partitions=[[0], [1, 2]], layout_config={"align": "horizontal"})
    add("k4", "partite", layout_config={"partitions": [[0, 3], [1, 2]]})
    # The solver layouts, on the graphs registered for them (the module's docstring).
    for n in ("path6", "tree10", "ladder24"):  # connected: a second component repeats the eigenvalue 0
        for directed in (False, True):
            add(n, "spectral", directed)
    add("ladder24", "spectral", layout_scale=3.0)
    for n, directed in (("cycle7", False), ("cycle7", True), ("k4", False), ("k4", True), ("tree10", False),
                        ("wheel8", False), ("wheel8", True), ("two_comp", True), ("petersen", True)):
        add(n, "kamada_kawai", directed)
    add("wheel8", "kamada_kawai", layout_scale=3.0)
    return out


def _arg(v):
    """A golden's argument as Manim takes it: `{"tuple": [...]}` is a tuple."""
    if isinstance(v, dict) and set(v) == {"tuple"}:
        return tuple(v["tuple"])
    if isinstance(v, dict):
        return {k: _arg(x) for k, x in v.items()}
    return v


def main() -> None:
    graphs = _graphs()
    cases = []
    for c in _cases():
        vertices, edges = graphs[c["graph"]]
        kwargs = {k: _arg(c[k]) for k in ("layout_scale", "layout_config", "root_vertex", "partitions") if k in c}
        cls = DiGraph if c["directed"] else Graph
        g = cls(list(vertices), [tuple(e) for e in edges], layout=c["layout"], **kwargs)
        positions = np.array([np.asarray(g._layout[v], dtype=float) for v in vertices])
        case = {k: v for k, v in c.items() if k != "graph"}
        cases.append({"name": c["graph"], "vertices": list(vertices), "edges": [list(e) for e in edges], **case,
                      "positions": f64(positions)})
    print(write("graph_layouts", cases, __file__), len(cases))


if __name__ == "__main__":
    main()
