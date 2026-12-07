"""`InWorld`: 2D content drawn on a plane in the 3D world (C3 AD12).

Its children lie on its plane, placed by its transform (the schema's PlanarInWorld
embedding): it owns them, as a core group node, and is a rigid owner, so its base
edits place the plane. Any 2D content outside an `InWorld` is Screen content: drawn
in frame units over the scene and display-referred, which is the core's default.
"""

from __future__ import annotations

from palladion.core import Group

from .handle import Mobject, scene_nodes
from .owner import Owner


class InWorld(Owner):
    def __init__(self, *children: Mobject, key: str | None = None):
        super().__init__(Group(*scene_nodes(children, "InWorld"), key=key, type_name="InWorld",
                               embedding="planar_in_world"), *children)
