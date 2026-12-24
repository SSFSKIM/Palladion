"""What a scene's light is where the author leaves it open: the lamps of a scene that states none, so that a 3D scene
written without a thought for light comes out lit; a lamp turned and measured by where it shines; what a fill nobody gave
a colour reads of the scene's surfaces; and the looks by name."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import nodes as N
from palladion.core.tables import NUMBER, ROW, Copies
from palladion.core.timing import FLICKS_PER_SECOND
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

# The looks of a scene: how its light becomes colour (cpp/ir's look.h).
LOOKS = {"film": fb.Look.Film, "vivid": fb.Look.Vivid, "soft": fb.Look.Soft}


def look(name) -> str | None:
    """`name` where it names a look, or None, which leaves the look to the film and then to "film"."""
    if name is not None and name not in LOOKS:
        raise ValueError(f"look={name!r}: a look is one of {', '.join(map(repr, LOOKS))}")
    return name


_FLAT = {fb.NodeKind.Path2D, fb.NodeKind.Text, fb.NodeKind.Equation, fb.NodeKind.Glyph}


def preorder(root: N.Node) -> list[tuple[N.Node, int]]:
    """The nodes under `root` as the wire writes them, each with its parent's place among them."""
    out, stack = [], [(root, -1)]
    while stack:
        n, parent = stack.pop()
        stack.extend((c, len(out)) for c in reversed(n.children))
        out.append((n, parent))
    return out


# Whether a scene that states a lamp, and nothing from all round, gets an automatic fill: with the renderers' first
# drawing of one, since the build refuses what none draws.
DEFAULT_FILL = False
# Whether a sun or a rectangle that says nothing about shadows casts them. It turns on together with DEFAULT_FILL, which
# lights what then lies in shadow; until then a lamp casts where it states `casts_shadows=True`.
DEFAULT_SHADOWS = False


def default_lamps(order: list[tuple[N.Node, int]], fill: float | None = None) -> list[N.Node]:
    """The lamps to write after the nodes of `order` (each with its parent's place in it), under the scene's root:
    none where the scene states a lamp of any kind, shown or not (but an automatic fill: DEFAULT_FILL), or holds
    nothing that light falls on: a surface, or drawing on a card in the world, unless it is display-referred. They
    stand still in the world, placed by the first camera as the scene writes it, at time 0 and before any clip, so that
    a camera that goes round a thing sees its lit and its shaded side."""
    lit, stated, inherited = None, set(), []  # each node's embedding and domain, its own or its ancestors'
    for n, parent in order:
        if isinstance(n, N.Light):
            stated.add(n.light_kind)
        above = inherited[parent] if parent >= 0 else (0, 0)
        embedding, domain = n.embedding or above[0], n.domain or above[1]
        inherited.append((embedding, domain))
        if lit is None and (domain != fb.RadiometricDomain.DisplayReferred if isinstance(n, N.Surface) else
                            domain == fb.RadiometricDomain.SceneReferred and n.KIND in _FLAT
                            and embedding == fb.Embedding.PlanarInWorld):
            lit = n
    if lit is None:
        return []
    if stated:
        if not DEFAULT_FILL or fill == 0 or stated - {fb.LightKind.Directional, fb.LightKind.Rectangle}:
            return []
        automatic = N.Light(kind="fill", key=KEY + "fill")
        automatic.site = lit.site
        return [automatic]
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
        if e.op in (Op.Param, Op.Column) or id(e) in self.unknown:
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


def _facing(z: np.ndarray) -> tuple[float, float, float, float]:
    """The rotation that turns local +Z to the unit vector `z` and keeps local X level; +X where `z` is upright."""
    x = np.array([-z[1], z[0], 0.0])
    x = x / np.sqrt(x @ x) if x @ x > 1e-18 else np.array([1.0, 0.0, 0.0])
    m = np.stack([x, np.cross(z, x), z], axis=1)
    # Shepperd's: from the largest of the four squares, so that no small one is divided by.
    squares = [m[0, 0] - m[1, 1] - m[2, 2], m[1, 1] - m[0, 0] - m[2, 2], m[2, 2] - m[0, 0] - m[1, 1], m[0, 0] + m[1, 1] + m[2, 2]]
    k = int(np.argmax(squares))
    q = np.empty(4)
    q[k] = 1 + squares[k]
    if k == 3:
        q[:3] = m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1]
    else:
        i, j = (k + 1) % 3, (k + 2) % 3
        q[i], q[j], q[3] = m[i, k] + m[k, i], m[j, k] + m[k, j], m[j, i] - m[i, j]
    return tuple(float(v) for v in q / np.sqrt(q @ q))


def on_the_axis(width: float, height: float, distance: float) -> float:
    """The lux that a panel of luminance 1 gives a surface which faces it, `distance` in front of its middle."""
    a, b = width / 2 / distance, height / 2 / distance
    p, q = math.hypot(1, a), math.hypot(1, b)
    return 2 * (a / p * math.atan(b / p) + b / q * math.atan(a / q))


class AimedPower(tuple):
    """The power that `aim` found, stored where any is, so that the next write replaces it: for groups that do not
    stretch the lamp. `power_under` has it for those that hold the lamp when the wire is written."""


def power_under(lamp: N.Light, power: AimedPower) -> tuple:
    """`power` where the groups over `lamp` stretch it and its distance alike by s: the lux at the point is that of a
    panel s times as large, s times as far, which takes s * s times the lumens."""
    from palladion.ir.diagnostics import DiagnosticError

    def refuse(what: str):
        raise DiagnosticError("LIGHT_INVALID", f"Light.aim(illuminance=...): a group that holds the lamp {what}, so no "
                              "one power gives the lux asked for. Set the lamp's power, or scale what is in the group "
                              "and not the group", *lamp.site)

    size, start, n = 1.0, _Start(), lamp.parent
    while n is not None:
        if any(c.prop is N.Node.scale for c in n._clips) or any(isinstance(v, Expr) and v.has_time for v in n.base("scale")):
            refuse("changes its scale")
        try:
            x, y, z = (abs(float(start.component(n, N.P.Scale, k))) for k in range(3))
        except _Unknown:
            refuse("has a scale that other values decide")
        if not (x == y == z and 0 < x < math.inf):
            refuse(f"has the scale {(x, y, z)}, which is not the same along every axis")
        size, n = size * x, n.parent
    return tuple(v * size * size for v in power)


def aim(lamp: N.Light, point, illuminance: float | None) -> None:
    """`Light.aim`."""
    if lamp.light_kind not in (fb.LightKind.Directional, fb.LightKind.Rectangle):
        raise TypeError("aim: a rectangle or a directional light shines somewhere; this kind comes from all round")

    def fixed(value, count, what):
        value = N.coerce(value, count, f"Light.aim: {what}")
        if not all(isinstance(v, float) for v in value):
            raise TypeError(f"Light.aim: {what} follows a value, and aim turns a lamp once, for where things stand now. "
                            "Give the numbers it has at one time; to keep a lamp on a thing that moves, add the lamp to "
                            "that thing's own node, and aim it there")
        if not all(math.isfinite(v) for v in value):
            raise ValueError(f"Light.aim: {what} is {value}, and a place is three finite numbers")
        return np.array(value)

    strength = N.Light.illuminance if lamp.light_kind == fb.LightKind.Directional else N.Light.power
    writes = (N.Node.rotation, N.Node.angle) + ((strength,) if illuminance is not None else ())
    for prop in (N.Node.translation, N.Node.scale, *writes):
        if any(c.prop is prop for c in lamp._clips):
            raise TypeError(f"Light.aim: the lamp's {prop.name} is animated already, and aim sets it once" if prop in writes
                            else f"Light.aim: the lamp's {prop.name} is animated; aim it before, or turn it by its rotation")
    away = fixed(tuple(lamp.translation), 3, "the lamp's translation") - fixed(point, 3, "the point")
    scale = fixed(tuple(lamp.scale), 3, "the lamp's scale")
    if not scale.all():
        raise ValueError(f"Light.aim: the lamp's scale is {tuple(scale)}, and one pressed flat has no side to shine from")
    distance = math.hypot(*away)
    if not math.isfinite(distance):
        raise ValueError("Light.aim: the point is further from the lamp than numbers reach")
    if not distance > 0:
        raise ValueError("Light.aim: the lamp stands at the point it is to shine at; place it first")
    if illuminance is not None and not (math.isfinite(illuminance) and illuminance >= 0):
        raise ValueError(f"Light.aim(illuminance={illuminance!r}): a finite number of lux, from 0")
    lamp.rotation = _facing(away / distance * math.copysign(1.0, scale[2]))  # a mirrored lamp shines the other way
    lamp.angle = 0.0
    if illuminance is None:
        return
    if lamp.light_kind == fb.LightKind.Directional:
        lamp.illuminance = float(illuminance)
        return
    width, height = lamp.size[0] * abs(scale[0]), lamp.size[1] * abs(scale[1])
    luminance = illuminance / on_the_axis(width, height, distance)
    lamp._props[strength.pid] = AimedPower((float(luminance * math.pi * width * height * (2 if lamp.two_sided else 1)),))


class _OfRow(_Start):
    """`_Start` for one row of a table: what a copied thing has by the row, and in a formula of the table's what it reads."""

    def __init__(self, table, row: int) -> None:
        super().__init__()
        self.table, self.row = table, row

    def value(self, e: Expr, frame) -> np.float64:
        if e.op == Op.Param and id(e) not in self.unknown:
            return np.float64(self.row if e.index == 0 else self.number())
        if e.op != Op.Column:
            return super().value(e, frame)
        if e.args:
            at = super().value(e.args[0], frame)
            return _OfRow(e.owner.table, int(np.clip(np.floor(at + 0.5), 0, e.owner.table.rows - 1))).read(e.owner.column, e.owner.component)
        return (self if e.owner.table is self.table else _OfRow(e.owner.table, self.row)).read(e.owner.column, e.owner.component)

    def number(self) -> int:
        return self.row if self.table.numbers is None else int(self.table.numbers[self.row])

    def read(self, column: int, component: int) -> np.float64:
        if component in (ROW, NUMBER):
            return np.float64(self.row if component == ROW else self.number())
        c = self.table.columns[column]
        if c.values is not None:
            return np.float64(c.values[self.row, component])
        if c.formula is not None:
            return _OfRow(self.table, self.row).at_start(c.formula[component])
        return np.float64(self.sampled(c)[component])

    def there(self) -> bool:
        return not self.table.samples or self.sample()[2] is not None

    def sample(self):
        """The samples that show the start, which of theirs, and the row's place among those that are there, or None."""
        along = 0.0 if self.table.along is None else float(_Start().at_start(self.table.along))
        at = max(math.floor(along * FLICKS_PER_SECOND / self.table.step), 0) if self.table.step > 0 and math.isfinite(along) else 0
        for s in self.table.samples:
            if at < s.count or s is self.table.samples[-1]:
                break
            at -= s.count
        if s.rows is None:
            return s, min(at, s.count - 1), self.row
        k = int(np.searchsorted(s.rows, self.row))
        return s, min(at, s.count - 1), k if k < len(s.rows) and s.rows[k] == self.row else None

    def sampled(self, c) -> np.ndarray:
        s, at, k = self.sample()
        if k is None:
            raise _Unknown
        there = self.table.rows if s.rows is None else len(s.rows)
        return s.values[c.name][at * there + k]


class _Rows:
    """The rows that a child of a Copies is drawn for as the scene starts, some of many: of each its values, and how much larger
    a surface is there."""

    MOST = 256

    def __init__(self, copies, child: int) -> None:
        table, by, names = copies.table, copies.by, [c.name for c in copies.table.columns]
        some = np.unique(np.linspace(0, table.rows - 1, min(table.rows, self.MOST)).astype(int)) if table.rows else []
        self.rows: list[tuple[_OfRow, float]] = []
        for r in some:
            of = _OfRow(table, int(r))

            def value(word: str, otherwise: tuple) -> list[float]:
                if by[word] is None:
                    return list(otherwise)
                at = names.index(by[word])
                return [float(of.read(at, k)) for k in range(table.columns[at].width)]

            try:
                if not of.there() or value("shown", (1.0,))[0] < 0.5 or math.floor(value("which", (0.0,))[0] + 0.5) != child:
                    continue
                size = value("size", (1.0,))
            except (_Unknown, RecursionError):
                continue
            x, y, z = np.abs(size if len(size) == 3 else size * 3)
            self.rows.append((of, (x * y + y * z + z * x) / 3 * table.rows / len(some)))


def surfaces(order: list[tuple[N.Node, int]]) -> tuple[tuple[float, float, float], float]:
    """What an automatic fill reads of the surfaces of `order`, as the scene starts and whether they show then or not:
    the mean of their colours by area, in linear light, and their area in square metres. One whose size or colour the
    authored values do not give is left out."""
    start, turns, domains, copied, pictures = _Start(), [], [], [], {}
    total, light = 0.0, np.zeros(3)
    for n, parent in order:
        domain = n.domain or (domains[parent] if parent >= 0 else 0)
        domains.append(domain)
        try:
            turn = start.linear(n) if parent < 0 else turns[parent] @ start.linear(n)
        except (_Unknown, RecursionError, TypeError):
            turn = None
        turns.append(turn)
        rows = copied[parent] if parent >= 0 else None
        if parent >= 0 and isinstance(over := order[parent][0], Copies):
            rows = _Rows(over, next(k for k, c in enumerate(over.children) if c is n))
        copied.append(rows)
        if turn is None or not isinstance(n, N.Surface) or domain == fb.RadiometricDomain.DisplayReferred:
            continue
        try:
            try:
                color, times = _mean_color(start, n, pictures), 1.0 if rows is None else sum(w for _, w in rows.rows)
            except _Unknown:
                if rows is None or not rows.rows:
                    raise
                times = sum(w for _, w in rows.rows)
                color = sum(_mean_color(of, n, pictures) * w for of, w in rows.rows) / times if times > 0 else np.zeros(3)
            points, corners = (n.mesh[0].reshape(-1, 3), n.mesh[1].reshape(-1, 3)) if n.mesh is not None else _grid(n)
        except (_Unknown, RecursionError):
            continue
        with np.errstate(all="ignore"):
            a, b, c = (points[corners[:, k]] @ turn.T for k in range(3))
            cross = np.cross(b - a, c - a)
            each = np.sqrt((cross * cross).sum(axis=1)) / 2
        area = float(each[np.isfinite(each)].sum()) * times
        if math.isfinite(area) and np.isfinite(color).all():
            total += area
            light += area * color
    mean = light / total if total > 0 else np.zeros(3)
    return tuple(float(v) for v in np.maximum(mean, 0.0)), total


def mean_light(pixels: np.ndarray, alpha: bool, cut: float = 0.0) -> np.ndarray:
    """The mean colour of an image in linear light, each pixel by its alpha where that counts; none where a `cut` has a hole."""
    codes = np.arange(256) / 255
    light = np.where(codes <= 0.04045, codes / 12.92, ((codes + 0.055) / 1.055) ** 2.4)
    weight = pixels[..., 3].astype(np.uint32)
    if cut:
        weight = np.where(weight >= cut * 255 - 1e-4, 255, 0)
    if alpha or cut:
        bins = [np.bincount(pixels[..., k].reshape(-1), weight.reshape(-1), 256) for k in range(3)]
        return np.array([(light * b).sum() for b in bins]) / (255 * weight.size)
    return np.array([(light * np.bincount(pixels[..., k].reshape(-1), minlength=256)).sum() for k in range(3)]) / weight.size


def _mean_color(start: _Start, n: N.Surface, pictures: dict) -> np.ndarray:
    share = 0.0 if n.color_by is None else min(max(float(start.component(n, N.P.ColorByShare, 0)), 0.0), 1.0)
    mean = np.zeros(3)
    if share < 1:
        mean = mean + (1 - share) * np.array([float(start.component(n, N.P.BaseColor, k)) for k in range(3)])
        for m in n.maps:
            if m.kind == "color":
                key = id(m.paint.node.pixels), m.alpha, n.cut
                if key not in pictures:
                    pictures[key] = mean_light(m.paint.node.pixels, m.alpha, n.cut)
                mean = mean * pictures[key]
    if share > 0:
        stops = np.array([c for c, _ in n.color_by.stops])
        mean = mean + share * np.where(stops <= 0.04045, stops / 12.92, ((stops + 0.055) / 1.055) ** 2.4).mean(axis=0)
    return mean


class _AtPoint(_Start):
    """`_Start` at a point (u, v) of a surface's domain."""

    def __init__(self, u: float, v: float) -> None:
        super().__init__()
        self.point = np.float64(u), np.float64(v)

    def value(self, e: Expr, frame) -> np.float64:
        return self.point[e.index] if e.op == Op.Param else super().value(e, frame)


def _grid(n: N.Surface, cells: int = 8) -> tuple[np.ndarray, np.ndarray]:
    """A function's surface as triangles between a few of its points, enough for its size."""
    points = []
    with np.errstate(all="ignore"):
        for v in np.linspace(*n.v_range, cells + 1):
            for u in np.linspace(*n.u_range, cells + 1):
                here = _AtPoint(u, v)
                points.append([float(here.at_start(c)) for c in n.components])
    at = np.arange((cells + 1) ** 2).reshape(cells + 1, -1)
    a, b, c, d = (at[i:i - 1 or None, j:j - 1 or None].ravel() for i, j in ((0, 0), (0, 1), (1, 0), (1, 1)))
    return np.array(points), np.concatenate([np.stack([a, b, d], axis=1), np.stack([a, d, c], axis=1)])
