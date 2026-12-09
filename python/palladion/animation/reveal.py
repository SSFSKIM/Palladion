"""How a drawn member is revealed (C3 V5; AD8): the question a reveal asks its subject.

`Create` and its kin show, of each drawn member, the part between two proportions of it
that are functions of progress. A handle answers `_reveal(start, end)` with the changes
that show that part; the default answer, here, is the trim range of its path node
(Manim's proportion of curves, `VMobject.pointwise_become_partial`). A plot answers with
its parameter range and no trim (V7).
"""

from __future__ import annotations

from palladion.timeline.animation import Change


def reveal(member, start, end) -> list[Change]:
    """The changes that show the part `[start(p), end(p)]` of `member`, each a
    proportion in [0, 1] as a function of the animation's linear progress `p`, or None
    where that end stays where it is (0 and 1)."""
    answer = getattr(member, "_reveal", None)
    if answer is not None:
        return answer(start, end)
    node = member.node
    if node is None or not hasattr(type(node), "trim_end"):
        kind = "a collection" if node is None else f"a {node.type_name} node"
        raise NotImplementedError(f"{member!r} cannot be revealed by proportion: it is {kind}, and a visible range "
                                  "(the engine's trim, AD8) is a path's; reveal its paths, or fade it in")
    out = []
    if start is not None:
        out.append(Change(node, "trim_start", lambda p, cur: (start(p),)))
    if end is not None:
        out.append(Change(node, "trim_end", lambda p, cur: (end(p),)))
    return out


__all__ = ["reveal"]
