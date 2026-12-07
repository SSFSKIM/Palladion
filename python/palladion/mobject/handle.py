"""The handle: a Python object standing for one node of the scene (C3 AD2, contract Z4).

A handle holds its core node as `handle.node`, made when the handle is constructed,
and stands for that node for the whole scene. Manim's names live on the handle and
the core's on the node, so neither shadows the other: `mob.scale(2)` is Manim's
method, `mob.node.scale` the core's property. A handle that owns other nodes (a
container and its items, an in-world plane and its content) exposes the owner as
`.node`, its items' nodes being children of it.

`scene.add`, the timeline and every vocabulary class take handles. `Mobject(node)`
wraps a core node in a handle, for content the vocabulary does not have yet.
"""

from __future__ import annotations

from palladion.core import Node


class Mobject:
    def __init__(self, node: Node):
        if not isinstance(node, Node):
            raise TypeError(f"a handle stands for a core node, not {type(node).__name__}")
        self.node = node

    @property
    def key(self) -> str | None:
        return self.node.key

    def __repr__(self) -> str:
        k = f" key={self.node.key!r}" if self.node.key is not None else ""
        return f"<{type(self).__name__}{k}>"


def node_of(mobject, what: str) -> Node:
    """The node a handle stands for, or a TypeError at the author's line naming `what` takes handles."""
    if isinstance(mobject, Mobject):
        return mobject.node
    if isinstance(mobject, Node):
        raise TypeError(f"{what} takes handles, not core nodes: wrap it as Mobject(node)")
    raise TypeError(f"{what}: {type(mobject).__name__} is not a mobject")


def nodes_of(children, what: str) -> list[Node]:
    return [node_of(c, what) for c in children]
