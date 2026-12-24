"""What a frame shows of an object, whichever nodes draw it: its own, and what a change of shape draws beside them."""

from __future__ import annotations

import numpy as np

from palladion.core import Node
from palladion.core import scene as core

from .golden import drawn_apart, paint_key

SEEN = 1e-9  # an opacity below this shows nothing


def _roots(ev, of) -> list:
    """The indices in the package of the nodes `of` names: a key, a core node, or a handle with its family."""
    if isinstance(of, str):
        return [next(i for i, n in enumerate(ev.nodes) if str(n["id"]) == ev.ids[of])]
    nodes = [of] if isinstance(of, Node) else [m.node for m in of.get_family() if m.node is not None]
    return [ev.index[id(n)] for n in nodes if id(n) in ev.index]


def outlines(ev, frame: int, *of) -> list:
    """`(node, points, style)` of each outline `of` draws at `frame`, seen or not, from the back to the front (none
    given: the whole scene's), as `golden.Evaluated` gives points and styles; `node` is its place in `ev.nodes`."""
    at, kids, out = ev.frames[frame], {}, []
    for i, n in enumerate(ev.nodes):
        kids.setdefault(n["parent"], []).append(i)
    wanted = {i for x in of for i in _roots(ev, x)}

    def walk(i: int, inside: bool) -> None:
        n = at.get(str(ev.nodes[i]["id"]))
        if n is None or not n["visible"]:
            return
        inside = inside or i in wanted
        if inside and n.get("geometry", {}).get("kind") in ("Path", "PathResource") and len(points := ev.points_of(n)):
            out.append((i, points, ev.style_of(n)))
        for k in sorted(kids.get(i, ()), key=lambda k: paint_key(at[str(ev.nodes[k]["id"])])):
            walk(k, inside)

    for i in kids.get(-1) or kids[min(kids)]:
        walk(i, not of)
    return out


def ink(ev, frame: int, *of) -> list:
    """Those of `outlines` that are seen."""
    return [(i, p, look) for i, p, look in outlines(ev, frame, *of) if look[3] > SEEN or look[7] > SEEN and look[8] > SEEN]


def corners(points) -> np.ndarray:
    """The lowest and the highest of the ends of the curves of `points` (as Manim holds them), as Manim's box has them."""
    ends = np.asarray(points).reshape(-1, 4, 3)[:, [0, 3]].reshape(-1, 3)
    return np.array([ends.min(0), ends.max(0)])


def middle(ev, frame: int, *of) -> np.ndarray:
    """The middle of the box of what `of` draws at `frame`, seen or not, as Manim's `get_center`."""
    return corners(np.concatenate([p for _, p, _ in outlines(ev, frame, *of)])).mean(0)


def run(scene, tmp_path, pld_ir: str, **kw):
    """`test_transform_owned_build._run`, with the place in the package of each core node of the scene (`index`)."""
    from .test_transform_owned_build import _run

    index: dict = {}

    def keep(_, wire, node_index) -> None:
        index.update(node_index)

    core.WRITTEN_CHECKS.append(keep)
    try:
        ev = _run(scene, tmp_path, pld_ir, **kw)
    finally:
        core.WRITTEN_CHECKS.remove(keep)
    ev.index = index
    return ev


def apart(ev, frame: int, of, *shapes) -> float:
    """How far what is seen of `of` at `frame` lies from the outlines of the handles `shapes`, as two drawings: a curve
    cut in pieces is the same drawing."""
    got = [p for _, p, _ in ink(ev, frame, of)]
    want = [np.asarray(m.points, float) for h in shapes for m in h.family_members_with_points()]
    return drawn_apart(*(np.concatenate(x).reshape(-1, 4, 3) if x else np.zeros((0, 4, 3)) for x in (got, want)), 1e-6)
