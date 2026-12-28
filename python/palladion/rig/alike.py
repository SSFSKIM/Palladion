"""How a mirror picture stays alike: of a part that a figure of several sides has from one side only, the other half is that drawing turned over, a copy that its
author never sees (`drawn.Drawings._across`). What they do to their own drawing afterwards, a colour, a fade, that it is hidden, is done to both. It is found as the
package is written, when it is known what the plays do to which."""

from __future__ import annotations

import weakref

from palladion.core import Node
from palladion.mobject.values import is_expr

#: How a thing looks that is drawn once and seen from both sides.
LOOKS = "visible", "opacity", "layer_opacity", "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"
#: By the node of what is turned over: the one it is a picture of, and how it looked as it was made.
_OF: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def looks(node: Node) -> dict:
    return {p: node.base(p) for p in LOOKS if hasattr(type(node), p)}


def looks_as(copy: Node, of: Node, first: dict) -> None:
    """Has `copy`, whose `looks` were `first` as it was made, look as `of` does."""
    _OF[copy] = weakref.ref(of), first


def settle(core) -> None:
    """Writes that for the scene that is being written."""
    if not _OF:
        return
    stack = [core.root]
    while stack:
        node = stack.pop()
        stack.extend(node.children)
        if (got := _OF.get(node)) is None or (of := got[0]()) is None:
            continue
        for p, first in got[1].items():
            own, its = node.clips(p), of.clips(p)
            if len(own) > len(its) or not (_same(node.base(p), first) or _same(node.base(p), of.base(p))):  # its author has painted it by itself
                continue
            now = of.base(p)
            if its or any(map(is_expr, now if isinstance(now, tuple) else (now,))):
                now = tuple(of.read(p, i) for i in range(len(now))) if isinstance(now, tuple) else of.read(p)
            for clip in own:  # done to all of the figure at once
                node.drop_clip(clip)
            setattr(node, p, now)


def _same(a, b) -> bool:
    a, b = (v if isinstance(v, tuple) else (v,) for v in (a, b))
    return len(a) == len(b) and all(x is y or not is_expr(x) and not is_expr(y) and x == y for x, y in zip(a, b))
