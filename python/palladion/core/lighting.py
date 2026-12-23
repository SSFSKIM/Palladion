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
_FLAT = {fb.NodeKind.Path2D, fb.NodeKind.Text, fb.NodeKind.Equation, fb.NodeKind.Glyph}


def preorder(root: N.Node) -> list[tuple[N.Node, int]]:
    """The nodes under `root` as the wire writes them, each with its parent's place among them."""
    out, stack = [], [(root, -1)]
    while stack:
        n, parent = stack.pop()
        stack.extend((c, len(out)) for c in reversed(n.children))
        out.append((n, parent))
    return out


def default_lamps(order: list[tuple[N.Node, int]]) -> list[N.Node]:
    """The lamps to write after the nodes of `order` (each with its parent's place in it), under the scene's root:
    none where the scene states a lamp of any kind, shown or not, or holds nothing that light falls on: a surface, or
    drawing on a card in the world, unless it is display-referred. They stand
    still in the world, placed by the first camera as the scene writes it, at time 0 and before any clip, so that a camera that goes
    round a thing sees its lit and its shaded side."""
    lit, inherited = None, []  # each node's embedding and domain, its own or its ancestors'
    for n, parent in order:
        if isinstance(n, N.Light):
            return []
        above = inherited[parent] if parent >= 0 else (0, 0)
        embedding, domain = n.embedding or above[0], n.domain or above[1]
        inherited.append((embedding, domain))
        if lit is None and (domain != fb.RadiometricDomain.DisplayReferred if isinstance(n, N.Surface) else
                            domain == fb.RadiometricDomain.SceneReferred and n.KIND in _FLAT
                            and embedding == fb.Embedding.PlanarInWorld):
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
    the one above the ground, as its groups turn, stretch and mirror it. A camera that looks straight down, as one with
    no rotation does, stands where the bottom of its picture is; so does, for want of better, one whose rotation the
    authored values do not give (it reads another node's place in the world)."""
    at = next((i for i, (n, _) in enumerate(order) if isinstance(n, N.Camera)), -1)
    start, turn = _Start(), np.eye(3)
    try:
        while at >= 0:
            node, at = order[at]
            turn = start.linear(node) @ turn
        with np.errstate(all="ignore"):
            up, back = (turn[:, k] / np.sqrt(turn[:, k] @ turn[:, k]) for k in (1, 2))  # its +Y and +Z in the world
    except (_Unknown, RecursionError):
        up = back = np.full(3, np.nan)
    if not np.isfinite([up, back]).all():
        up, back = np.eye(3)[1:]
    x, y, z = back
    height = math.atan2(z, math.hypot(x, y))
    if math.hypot(x, y) < 0.2:
        x, y = -up[:2]
    return math.atan2(y, x), height


class _Unknown(Exception):
    """A value that the properties as authored do not give."""


class _Start(_Eval):
    """The value of an expression at time 0, a property that it reads being as it was authored."""

    def __init__(self) -> None:
        super().__init__()
        self.reading: set = set()
        self.unknown: set[int] = set()

    def at_start(self, e: Expr) -> np.float64:
        """`e`, its operands before it, so that a long sum is not a deep recursion."""
        done, stack = set(), [e]
        while stack:
            x = stack[-1]
            left = [a for a in x.args if id(a) not in done]
            if left:
                stack.extend(left)
                continue
            done.add(id(x))
            stack.pop()
            if x.has_loop or id(x) in self.memo or id(x) in self.unknown:
                continue
            try:
                self.value(x, None)
            except _Unknown:  # which an arm not taken may be
                self.unknown.add(id(x))
        return self.value(e, None)

    def value(self, e: Expr, frame) -> np.float64:
        if e.op == Op.Time:
            return np.float64(0.0)
        if e.op == Op.Param or id(e) in self.unknown:
            raise _Unknown
        if e.op != Op.Read:
            return super().value(e, frame)
        r = e.owner
        if r.channel != "property" or r in self.reading:
            raise _Unknown
        self.reading.add(r)
        try:
            return self.component(r.node, r.property, r.component)
        finally:
            self.reading.discard(r)

    def component(self, node: N.Node, prop: int, k: int) -> np.float64:
        values = node._props.get(prop, N.UNSET[prop])
        if not isinstance(values, tuple):
            raise _Unknown
        return self.at_start(values[k]) if isinstance(values[k], Expr) else np.float64(values[k])

    def linear(self, node: N.Node) -> np.ndarray:
        """`node`'s own transform without its translation: its rotation, its angle about Z, its skew and its scale, as
        the evaluator has it (cpp/eval/src/properties.cpp, linear_part)."""
        with np.errstate(all="ignore"):
            q = np.array([self.component(node, N.P.Rotation, k) for k in range(4)])
            a = self.component(node, N.P.Angle, 0)
            xy, xz, yz = (self.component(node, N.P.Skew, k) for k in range(3))
            scale = np.array([self.component(node, N.P.Scale, k) for k in range(3)])
            norm = np.sqrt(q @ q)
            x, y, z, w = q / norm if norm > 0 else (0.0, 0.0, 0.0, 1.0)
            turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                             [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                             [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
            c, s = np.cos(a), np.sin(a)
            turned = turn @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
            if xy or xz or yz:
                turned = turned @ np.array([[1, xy, xz], [0, 1, yz], [0, 0, 1]])
            return turned * scale


def _shining_from(azimuth: float, elevation: float) -> tuple[float, float, float, float]:
    """The rotation that turns local +Z to that direction, whose light then falls along -Z: about Y by what is left
    to the vertical, then about Z."""
    y, z = (math.pi / 2 - elevation) / 2, azimuth / 2
    return (-math.sin(y) * math.sin(z), math.sin(y) * math.cos(z), math.cos(y) * math.sin(z), math.cos(y) * math.cos(z))
