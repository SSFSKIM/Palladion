"""The lamps of a scene that states none: a 3D scene written without a thought for light comes out lit."""

from __future__ import annotations

import math

from palladion.core import nodes as N
from palladion.expr import Expr
from palladion.ir import schema_fb as fb

# Each lamp by where it stands as the camera first sees the scene: degrees round the vertical from the camera (to its
# right), degrees above the ground; its colour, in linear light, and its illuminance in lux.
LAMPS = (("key", 215.0, 58.0, (1.0, 0.94, 0.86), 4.4),
         ("rim", 106.0, 24.0, (0.50, 0.70, 1.0), 1.5),
         ("fill", -26.0, 38.0, (0.70, 0.78, 1.0), 1.2))
AMBIENT = (0.55, 0.68, 1.0), 0.16
KEY = "palladion.default_light."


def default_lamps(order: list[tuple[N.Node, int]]) -> list[N.Node]:
    """The lamps to write after the nodes of `order` (each with its parent's place in it), under the scene's root:
    none where the scene states a lamp of any kind, shown or not, or holds no surface that light falls on. They stand
    still in the world, placed by the first camera as it stands before anything moves, so that a camera that goes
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
    turn = _camera_azimuth(next((n for n, _ in order if isinstance(n, N.Camera)), None))
    out = []
    for name, azimuth, elevation, color, lux in LAMPS:
        lamp = N.Light(kind="directional", key=KEY + name)
        lamp.rotation = _shining_from(math.radians(azimuth) + turn, math.radians(elevation))
        lamp.color, lamp.illuminance = color, lux
        out.append(lamp)
    sky = N.Light(kind="environment", key=KEY + "sky")
    sky.color, sky.illuminance = AMBIENT
    out.append(sky)
    for lamp in out:
        lamp.site = lit.site  # a report on one names the surface it is there for
    return out


def _camera_azimuth(camera) -> float:
    """Where the camera stands round the vertical, from +X towards +Y. A camera that looks straight down, as one with
    no rotation does, stands where the bottom of its picture is."""
    q = camera._props.get(N.P.Rotation) if camera is not None else None
    if not isinstance(q, tuple) or any(isinstance(c, Expr) for c in q):
        return -math.pi / 2
    x, y, z, w = q
    norm = x * x + y * y + z * z + w * w
    if not norm > 0:
        return -math.pi / 2
    back = 2 * (x * z + w * y) / norm, 2 * (y * z - w * x) / norm  # the turned +Z, on the ground
    if math.hypot(*back) < 0.2:
        back = -2 * (x * y - w * z) / norm, -(w * w - x * x + y * y - z * z) / norm  # the turned -Y
    return math.atan2(back[1], back[0])


def _shining_from(azimuth: float, elevation: float) -> tuple[float, float, float, float]:
    """The rotation that turns local +Z to that direction, whose light then falls along -Z: about Y by what is left
    to the vertical, then about Z."""
    y, z = (math.pi / 2 - elevation) / 2, azimuth / 2
    return (-math.sin(y) * math.sin(z), math.sin(y) * math.cos(z), math.cos(y) * math.sin(z), math.cos(y) * math.cos(z))
