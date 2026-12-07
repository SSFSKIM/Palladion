"""`InWorld`: 2D content drawn on a plane in the 3D world (C3 AD12).

Its children lie on its plane, placed by its transform (the schema's PlanarInWorld
embedding). Any 2D node outside an `InWorld` is Screen content: drawn in frame units
over the scene and display-referred, which is the core's default.
"""

from __future__ import annotations

from palladion.core import Group


class InWorld(Group):
    def __init__(self, *children, key: str | None = None):
        super().__init__(*children, key=key, embedding="planar_in_world")
