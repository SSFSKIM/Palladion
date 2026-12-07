"""`InWorld`: 2D content drawn on a plane in the 3D world (C3 AD12).

Its children lie on its plane, placed by its transform (the schema's PlanarInWorld
embedding): it owns them, as a core group node. Any 2D content outside an `InWorld`
is Screen content: drawn in frame units over the scene and display-referred, which
is the core's default.
"""

from __future__ import annotations

from palladion.core import Group

from .handle import Mobject, nodes_of


class InWorld(Mobject):
    def __init__(self, *children: Mobject, key: str | None = None):
        super().__init__(Group(*nodes_of(children, "InWorld"), key=key, type_name="InWorld",
                               embedding="planar_in_world"))
        self.children = children
