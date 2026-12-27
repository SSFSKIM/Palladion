"""Live affine coordinates of a posed part or a moving object."""
from __future__ import annotations

from dataclasses import dataclass

from palladion.mobject.handle import Mobject
from palladion.mobject.values import as_point


@dataclass(frozen=True, eq=False)
class LiveFrame:
    """The local origin and basis in the scene. The axes include scale and shear; they need not be unit vectors."""

    origin: tuple
    x: tuple
    y: tuple
    z: tuple

    def vector(self, xyz) -> tuple:
        """A local displacement in scene coordinates, without translation."""
        a, b, c = as_point(xyz)
        return tuple(a * u + b * v + c * w for u, v, w in zip(self.x, self.y, self.z))

    def point(self, xyz) -> tuple:
        """A local position in scene coordinates."""
        return tuple(a + b for a, b in zip(self.origin, self.vector(xyz)))


def frame_of(thing: Mobject) -> LiveFrame:
    """The axes and origin of a thing at every moment, as expressions for a drawing or a shader.

    `head = P.frame_of(actor["head"])`, `head.point((0, -.1, .02))`. This reads the solved
    part, including motion of its parents. Add the figure to the scene, even when hidden.
    The axes don't follow individual vertices as they deform. The origin is the object's
    local zero, not the centre of its visible shape.
    """
    if not isinstance(thing, Mobject):
        raise TypeError("frame_of takes an object of the scene, for example actor['head']")
    if thing.node is None:
        raise TypeError("a selection has no frame of its own: pass a member or its owner to frame_of")

    def column(j):
        return tuple(thing.node.read_world(4 * j + i) for i in range(3))

    return LiveFrame(column(3), column(0), column(1), column(2))
