"""The lamps of a scene that states none: a 3D scene written without a thought for light comes out lit."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import nodes as N
from palladion.expr import Expr, Op, _Eval
from palladion.ir import schema_fb as fb

# Each lamp by where it stands as the camera first sees the scene: degrees round the vertical from the camera (to its
# right), degrees above the ground, or above the camera for the fill; its colour, in linear light, and its illuminance in
# lux. The fill shines from beside the camera, so it reaches every side the camera sees and none shows where a lamp's
# light ends over the dark; the rim, from behind, takes the edge alone.
LAMPS = (("key", -80.0, 42.0, (1.0, 0.94, 0.86), 3.5),
         ("rim", 160.0, 14.0, (0.50, 0.70, 1.0), 1.9),
         ("fill", 0.0, 12.0, (0.70, 0.78, 1.0), 0.9))
AMBIENT = (0.55, 0.68, 1.0), 0.10
KEY = "palladion.default_light."


def default_lamps(order: list[tuple[N.Node, int]]) -> list[N.Node]:
    """The lamps to write after the nodes of `order` (each with its parent's place in it), under the scene's root:
    none where the scene states a lamp of any kind, shown or not, or holds no surface that light falls on. They stand
    still in the world, placed by the first camera as the scene writes it, at time 0 and before any clip, so that a camera that goes
    round a thing sees its lit and its shaded side."""
    lit, domains = None, []
    for n, parent in order:
        if isinstance(n, N.Light):
            return []
        domain = n.domain or (domains[parent] if parent >= 0 else 0)
        domains.append(domain)
        if lit is None and isinstance(n, N.Surface) and domain != fb.RadiometricDomain.DisplayReferred:
            lit = n
    if lit is None:
        return []
    turn, height = _camera_stands(order)
    out = []
    for name, azimuth, elevation, color, lux in LAMPS:
        lamp = N.Light(kind="directional", key=KEY + name)
        above = math.radians(elevation) + (height if name == "fill" else 0.0)
        lamp.rotation = _shining_from(math.radians(azimuth) + turn, min(above, math.pi / 2))
        lamp.color, lamp.illuminance = color, lux
        out.append(lamp)
    sky = N.Light(kind="environment", key=KEY + "sky")
    sky.color, sky.illuminance = AMBIENT
    out.append(sky)
    for lamp in out:
        lamp.site = lit.site  # a report on one names the surface it is there for
    return out


def _camera_stands(order: list[tuple[N.Node, int]]) -> tuple[float, float]:
    """Where the first camera stands, seen from what it looks at: the angle round the vertical, from +X towards +Y, and
    the one above the ground, its groups' turns included. A camera that
    looks straight down, as one with no rotation does, stands where the bottom of its picture is; so does, for want of
    better, one whose rotation the authored values do not give (it reads another node's place in the world)."""
    at = next((i for i, (n, _) in enumerate(order) if isinstance(n, N.Camera)), -1)
    start, turn = _Start(), np.eye(3)
    try:
        while at >= 0:
            node, at = order[at]
            turn = start.turn(node) @ turn
    except _Unknown:
        turn = np.eye(3)
    x, y, z = turn[:, 2]  # the turned +Z
    height = math.atan2(z, math.hypot(x, y))
    if math.hypot(x, y) < 0.2:
        x, y = -turn[:2, 1]
    return math.atan2(y, x), height


class _Unknown(Exception):
    """A value that the properties as authored do not give."""


class _Start(_Eval):
    """The value of an expression at time 0, a property that it reads being as it was authored."""

    def __init__(self) -> None:
        super().__init__()
        self.reading: set = set()

    def value(self, e: Expr, frame) -> np.float64:
        if e.op == Op.Time:
            return np.float64(0.0)
        if e.op == Op.Param:
            raise _Unknown
        if e.op != Op.Read:
            return super().value(e, frame)
        r = e.owner
        if r.channel != "property" or r in self.reading:
            raise _Unknown
        self.reading.add(r)
        try:
            return self.component(r.node._props.get(r.property, N.UNSET[r.property]), r.component)
        finally:
            self.reading.discard(r)

    def component(self, values, k: int) -> np.float64:
        if not isinstance(values, tuple):
            raise _Unknown
        return self.value(values[k], None) if isinstance(values[k], Expr) else np.float64(values[k])

    def turn(self, node: N.Node) -> np.ndarray:
        """The rotation of `node` within its parent, as a matrix."""
        q = node._props.get(N.P.Rotation, N.UNSET[N.P.Rotation])
        with np.errstate(all="ignore"):
            q = np.array([self.component(q, k) for k in range(4)])
            norm = np.sqrt(q @ q)
        if not (norm > 0 and np.isfinite(norm)):
            return np.eye(3)
        x, y, z, w = q / norm
        return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _shining_from(azimuth: float, elevation: float) -> tuple[float, float, float, float]:
    """The rotation that turns local +Z to that direction, whose light then falls along -Z: about Y by what is left
    to the vertical, then about Z."""
    y, z = (math.pi / 2 - elevation) / 2, azimuth / 2
    return (-math.sin(y) * math.sin(z), math.sin(y) * math.cos(z), math.cos(y) * math.sin(z), math.cos(y) * math.cos(z))
