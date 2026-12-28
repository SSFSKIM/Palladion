"""What a scene's light is where the author leaves it open: the lamps of a scene that states none, so that a 3D scene
written without a thought for light comes out lit; a lamp turned and measured by where it shines; what a fill nobody gave
a colour reads of the scene's surfaces; and the looks by name."""

from __future__ import annotations

import contextlib
import functools
import math
import warnings
from collections.abc import Callable
from contextvars import ContextVar

import numpy as np

from palladion.core import nodes as N
from palladion.core.tables import NUMBER, ROW, Copies, Lines
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import _EVAL, MOMENTS, STOPS, Expr, Op, _Eval
from palladion.ir import schema_fb as fb

KEY = "palladion.default_light."

# The looks of a scene: how its light becomes colour (cpp/ir's look.h).
LOOKS = {"film": fb.Look.Film, "vivid": fb.Look.Vivid, "soft": fb.Look.Soft}


def light(name) -> str | None:
    """`name` where it names a scene's light, or None."""
    from palladion.core.default_light import SAID

    if name is not None and name not in SAID:
        raise ValueError(f"light={name!r}: a scene's light is one of " + "; ".join(f"{k!r}, {v}" for k, v in SAID.items())
                         + "; or None, for none but the lamps you add")
    return name


def look(name) -> str | None:
    """`name` where it names a look, or None, which leaves the look to the film and then to "film"."""
    if name is not None and name not in LOOKS:
        raise ValueError(f"look={name!r}: a look is one of {', '.join(map(repr, LOOKS))}")
    return name


_FLAT = {fb.NodeKind.Path2D, fb.NodeKind.Text, fb.NodeKind.Equation, fb.NodeKind.Glyph}


def _drawing_in_light(n: N.Node, embedding: int, domain: int) -> bool:
    """Whether `n` draws on a card in the world on which light falls."""
    return (domain == fb.RadiometricDomain.SceneReferred and n.KIND in _FLAT and embedding == fb.Embedding.PlanarInWorld)


def _cloud(n: N.Node) -> bool:
    return isinstance(n, N.Density) and n.density_kind == fb.DensityKind.Cloud


def preorder(root: N.Node) -> list[tuple[N.Node, int]]:
    """The nodes under `root` as the wire writes them, each with its parent's place among them."""
    out, stack = [], [(root, -1)]
    while stack:
        n, parent = stack.pop()
        stack.extend((c, len(out)) for c in reversed(n.children))
        out.append((n, parent))
    return out


def rooms(order: list[tuple[N.Node, int]]) -> list[tuple[N.Node | None, list[tuple[N.Node, int]]]]:
    """`order` by the place that each stands in: the scene itself, which is None, and then each Space, of which nothing else
    says. With each its nodes, that of a Space's camera last."""
    if not any(isinstance(n, N.Group) and n.space is not None for n, _ in order):
        return [(None, order)]
    of: list[int] = []  # by node, the place of its Space in `order`, or -1
    out, at = {-1: (None, [])}, []
    for i, (n, parent) in enumerate(order):
        room = of[parent] if parent >= 0 else -1
        if room < 0 and isinstance(n, N.Group) and n.space is not None:
            room, out[i] = i, (n, [])
        of.append(room)
        nodes = out[room][1]
        at.append(len(nodes))
        nodes.append((n, at[parent] if parent >= 0 and of[parent] == room else -1))
    for n, nodes in out.values():
        if n is not None and n.space.camera is not None and not any(x is n.space.camera for x, _ in nodes):
            nodes.append((n.space.camera, -1))
    return list(out.values())


def room_of(n: N.Node) -> N.Node | None:
    """The Space that `n` stands in, or None for the scene itself."""
    while n is not None and not (isinstance(n, N.Group) and n.space is not None):
        n = n.parent
    return n


# Whether surfaces send light on in a scene that states lights of its own and says nothing about it: an automatic fill of 1 is
# written, but where the author states a fill, which says what comes from all round, where the scene is mathematics on a bare page,
# or where a surface gives back more than it gets (`_brighter_than_white`).
DEFAULT_FILL = True
# Whether a sun or a rectangle that says nothing about shadows casts them; until then it casts where it states `casts_shadows=True`.
DEFAULT_SHADOWS = False
# And whether a sky or an environment that says nothing about shadows does.
DEFAULT_SKY_SHADOWS = True


def first_lit(order: list[tuple[N.Node, int]]) -> N.Node | None:
    """The first of `order` (each with its parent's place in it) that light falls on: a surface, a cloud, or drawing on a card
    in the world, unless it is display-referred."""
    inherited = []  # each node's embedding and domain, its own or its ancestors'
    for n, parent in order:
        above = inherited[parent] if parent >= 0 else (0, 0)
        embedding, domain = n.embedding or above[0], n.domain or above[1]
        inherited.append((embedding, domain))
        if domain != fb.RadiometricDomain.DisplayReferred if isinstance(n, N.Surface) or _cloud(n) else _drawing_in_light(n, embedding, domain):
            return n
    return None


LAMPS = frozenset((fb.LightKind.Directional, fb.LightKind.Rectangle, fb.LightKind.Ball))  # what light comes from, and not from all round


def default_lamps(order: list[tuple[N.Node, int]], fill: float | None = None, frames=None, named: str | None = None,
                  film: str | None = None, clean: bool = False, reflections=True, background=(0.0, 0.0, 0.0),
                  any_lamps: bool = True) -> list[N.Node]:
    """The lamps to write after the nodes of `order` (each with its parent's place in it), under the scene's root; none where
    it holds nothing that light falls on. Those of the set `named` (`default_light.SETS`), whatever lamps are stated beside
    them, but nothing from all round where that is stated. With none named, and no lamp of any kind stated, shown or not, those
    of `film`, else `default_light.DEFAULT`'s, or where the scene is `clean`, the "clean" ones, and with a figure in it
    `default_light.WITH_A_FIGURE`'s. `fill`, or None where the scene doesn't say it, multiplies what surfaces send on and what comes
    from all round with a set: the automatic fill that is written holds the number, 0 as well, whatever is stated beside it. With no
    word there is one of 1 beside a set's lamps, of 0 beside those of a set that sends nothing on, and beside the author's own lights as
    DEFAULT_FILL says; beside a stated fill none, which says nothing about it.
    `reflections`: what polished things mirror where nothing stands (`reflections.SAID`, or a light of its own), True for what the
    scene has by itself, before its `background`; with `any_lamps` False these alone. `frames()`: where the intervals of the
    timeline lie and how long it is, in seconds."""
    from palladion.core import default_light

    def mirrored(what=None) -> list[N.Node]:
        said = reflections
        if isinstance(said, N.Light):
            return [said] if first_lit(order) is not None else []
        if said is None or said is True and (what is None or stated or not what.room):
            return []
        return default_light.mirrored(order, what or default_light.SETS[default_light.DEFAULT], None if said is True else said, frames, background)

    stated = {n.light_kind for n, _ in order if isinstance(n, N.Light)}
    if not any_lamps:
        return mirrored()
    lit = first_lit(order)
    said = any(n.automatic for n, _ in order if isinstance(n, N.Light))  # by an automatic fill of the scene's own

    def sent(what=None) -> list[N.Node]:
        if said or lit is None or (much := _sent(order, what, fill, clean)) is None:
            return []
        if what is None and fill is None and much == 0 and not clean and (bright := _brighter_than_white(order)) is not None:
            _tell_of(bright)
        automatic = N.Light(kind="fill", key=KEY + "sent")
        automatic.illuminance, automatic.site = much, lit.site
        return [automatic]

    if named is None and stated:
        return [*sent(), *mirrored()]
    what = _set_of(order, named, film, clean)
    out = default_light.lamps(order, what, frames, around=not stated - LAMPS and fill != 0)
    for n in out:
        if fill is not None and n.light_kind in (fb.LightKind.Fill, fb.LightKind.Sky):  # a set's own sky is light from all round as well
            n.illuminance = n.illuminance * fill
    return [*out, *sent(what), *mirrored(what)]


def _sent(order: list[tuple[N.Node, int]], what, fill: float | None, clean: bool) -> float | None:
    """How many times as much as it is counts what surfaces send on, by the lamps of the set `what` or, with None, by stated ones
    alone; or None where nothing is said about it."""
    if fill is not None:
        return fill
    lights = [n for n, _ in order if isinstance(n, N.Light)]
    if what is not None and not what.sent:
        return 0.0
    if any(n.light_kind == fb.LightKind.Fill for n in lights):
        return None
    if what is not None or all(n.filled for n in lights):  # each a `P.Lamp`
        return 1.0
    if not DEFAULT_FILL:
        return None
    return 0.0 if clean or _brighter_than_white(order) is not None else 1.0  # 0 also has what glows light nothing where no light casts


def _brighter_than_white(order: list[tuple[N.Node, int]]) -> N.Surface | None:
    """The first surface in light that states a colour which gives back more than all it gets: a way to draw light that the author has
    worked out by himself, which would grow with every surface that it goes on to. One whose colours all move isn't seen here."""
    return next((n for n, _ in order if isinstance(n, N.Surface) and n.domain != fb.RadiometricDomain.DisplayReferred
                 and any(isinstance(v, (int, float)) and v > 1.01 for v in n.base("base_color"))), None)


class BrightColorWarning(UserWarning):
    """A colour above white, for which the surfaces of its scene send no light on."""


_TOLD: dict = {}  # of these warnings, so that each is given once


def _tell_of(n: N.Surface) -> None:
    color = ", ".join(f"{v:.3g}" if isinstance(v, (int, float)) else "one that moves" for v in n.base("base_color"))
    warnings.warn_explicit(
        f"{n.key or n.type_name} has a color above white ({color}): it gives back more light than falls on it. So the scene counts as one "
        "whose light is painted into its colors: its surfaces send no light on to each other, and where none of its lights casts shadows, "
        "what glows lights nothing. Scene(fill_light=1) turns both on. A sign or a flame that shines by itself says so with emission=, "
        "beside a color of at most white, and then both are on without a word", BrightColorWarning, *(n.site or ("scene", 1))[:2], registry=_TOLD)


def _set_of(order: list[tuple[N.Node, int]], named: str | None, film: str | None, clean: bool):
    from palladion.core import default_light

    figure = any(n.KIND == fb.NodeKind.Rig for n, _ in order)
    return default_light.SETS[named or film or ("clean" if clean else default_light.WITH_A_FIGURE if figure else default_light.DEFAULT)]


def sends_on(order: list[tuple[N.Node, int]], fill: float | None = None, named: str | None = None, film: str | None = None,
             clean: bool = False, defaults: bool = True) -> bool:
    """Whether the build may measure the light that the surfaces of `order` send on (`wants_sent_light`, cpp/eval/src/sent_light.cpp),
    given what `default_lamps` is, which adds to what is stated only with `defaults`. It says so of a few in which nothing is measured."""
    if first_lit(order) is None:
        return False
    lights = [n for n, _ in order if isinstance(n, N.Light)]
    stated, around = {n.light_kind for n in lights}, (fb.LightKind.Sky, fb.LightKind.Environment)
    if any(n.automatic or n.light_kind in around and n.casts_shadows for n in lights):
        return True
    glow = N.Surface.emission.pid
    if any(isinstance(n, N.Surface) and n.lights_others > 0 and (  # of what it is made of inside, or of a Matter, only the build knows
            glow in n._props or n.inside is not None or n.shader is not None and n.shader.matter or any(c.prop.pid == glow for c in n._clips))
           for n, _ in order):
        return True
    if not defaults:
        return False
    what = None if named is None and stated else _set_of(order, named, film, clean)
    return bool(_sent(order, what, fill, clean)) or what is not None and what.sky is not None and not stated - LAMPS


def is_a_picture(order: list[tuple[N.Node, int]], camera: N.Node | None = None, frame: tuple[float, float] = (16.0, 9.0)) -> bool:
    """Whether the scene of `order` is a picture of lit things, as almost every scene is that light falls on: such a one gets a
    film's finish of itself (`finish.OF_A_LIT_SCENE`). Drawings aren't, nor surfaces that keep their own colours, nor
    `clean_mathematics`; nor a page whose solids are seen in a view alone (`P.View`), by the scene's `camera` and its `frame`. Asked
    once, of the whole scene, before any of it is drawn."""
    if not any(_lit_solids(order)) and not any(_lit_solids(order, clouds=True)) or clean_mathematics(order):
        return False
    return not any("seeing" in vars(n) for n, _ in order) or _in_the_frame(order, camera, frame)


def on_a_pale_page(order: list[tuple[N.Node, int]], background: tuple[float, float, float], camera: N.Node | None, frame: tuple[float, float]) -> bool:
    """Whether what is lit stands before a bare page that is nearly white, and not in a place: no ground, wall or sky is in any of the
    frame's corners as the scene starts."""
    r, g, b = background
    if .2126 * r + .7152 * g + .0722 * b <= .5 or any(isinstance(n, N.Light) and (n.light_kind == fb.LightKind.Sky or n.picture is not None) for n, _ in order):
        return False
    if (seen := _through(order, camera, frame)) is None:
        return True
    for _, points in _placed(order, [n if isinstance(n, N.Surface) else None for n, _ in order]):
        x, y, ahead = seen(points)
        if not (ahead > 0).any():
            continue
        if not (ahead > 0).all():  # it goes past the camera
            return False
        if any((x * i).max() >= 1 and (y * j).max() >= 1 and (x * i).min() <= 1 and (y * j).min() <= 1 for i in (1, -1) for j in (1, -1)):
            return False
    return True


def _in_the_frame(order: list[tuple[N.Node, int]], camera: N.Node | None, frame: tuple[float, float]) -> bool:
    """Whether the scene's own camera, as the scene starts, has something lit before it, and no page over that: a filled rectangle as
    large as the frame, under a view. Where the authored values don't tell, it hasn't."""
    start, page = _Start(), False
    for (n, _), place in zip(order, _places(order), strict=True):
        if "seeing" in vars(n) and page:
            return False
        if isinstance(n, N.Path) and n.embedding != fb.Embedding.PlanarInWorld and place is not None and _filled(start, n):
            points = n.points.reshape(-1, 2) @ place[:2, :2].T + place[:2, 3]
            page = page or all((points * corner >= np.array(frame) * (.5 - 1e-6)).all(axis=1).any() for corner in ((1, 1), (1, -1), (-1, 1), (-1, -1)))
    if (seen := _through(order, camera, frame)) is None:
        return False
    for _, points in _placed(order, _lit_solids(order)):
        x, y, ahead = seen(points)
        if (ahead > 0).any() and not ((ahead > 0).all() and any((v > 1).all() for v in (x, -x, y, -y))):  # no side of the frame has all of it beyond
            return True
    return False


def _places(order: list[tuple[N.Node, int]]) -> list[np.ndarray | None]:
    """Where each node stands in the world as the scene starts, or None."""
    start, places = _Start(), []
    for n, parent in order:
        try:
            place = start.placed(n) if parent < 0 else _in(places[parent], start.placed(n))
        except (_Unknown, RecursionError, TypeError):
            place = None
        places.append(place)
    return places


def _through(order: list[tuple[N.Node, int]], camera: N.Node | None, frame: tuple[float, float]):
    """How the scene's own camera sees points as the scene starts: x and y, 1 at the edges of its `frame`, and how far ahead. None where
    the authored values don't tell."""
    eye, at = next(((n, p) for (n, _), p in zip(order, _places(order), strict=True) if isinstance(n, N.Camera) and camera in (None, n)), (None, None))
    if at is None or not abs(np.linalg.det(at)) > 1e-12:
        return None
    start, flat, into = _Start(), eye.projection == fb.Projection.Orthographic, np.linalg.inv(at)
    try:
        tall = start.component(eye, N.P.OrthoHeight, 0) / 2 if flat else math.tan(start.component(eye, N.P.VerticalFov, 0) / 2)
    except _Unknown:
        return None

    def seen(points):
        x, y, z = (points @ into[:3, :3].T + into[:3, 3]).T
        high = tall if flat else np.maximum(np.abs(z), 1e-9) * tall
        return x / (high * frame[0] / frame[1]), y / high, -z
    return seen


def _filled(start: _Start, n: N.Path) -> bool:
    try:
        return n.fill_paint is None and start.component(n, N.P.FillOpacity, 0) * start.component(n, N.P.Opacity, 0) > .99
    except _Unknown:
        return False


def clean_mathematics(order: list[tuple[N.Node, int]]) -> bool:
    """Whether what is lit in the scene of `order` is mathematics on a bare page, which stays as clean as its paper: something in it is
    drawn from a formula or coloured by its values, and all else is there to read that by: axes, lines, a plain floor, and plain bodies
    as markers, a ball on a surface, an arrow. What is made to be looked at makes a picture of it: a model, a mesh that is no marker,
    an image, a shader, colours of its own, metal, a shine, a sky, mist or anything else with an inside. So does a scene of bodies
    alone. A stated roughness doesn't."""
    lit = _lit_solids(order)
    solids = [n for n in lit if n is not None]
    if not any(n.mathematics == "formula" or n.color_by is not None for n in solids) or not all(map(_bare, solids)) or any(
            isinstance(n, N.Density) or isinstance(n, N.Light) and (n.light_kind == fb.LightKind.Sky or n.picture is not None) for n, _ in order):
        return False
    meshes = [n for n in solids if not n.mathematics and n.color_by is None]
    if not meshes:
        return True
    placed = _placed(order, lit)
    floor = _floor(placed)
    # How far each goes in its longest direction and across that: an axis is long and thin.
    far = {id(n): np.sort(np.ptp(at @ np.linalg.eigh(np.cov(at.T))[1], axis=0))[::-1] for n, at in placed if len(at) > 1}
    widest = max((far[id(n)][0] for n in solids if (n.mathematics == "formula" or n.color_by is not None) and id(n) in far), default=0.0)
    return all(n is floor or id(n) in far and far[id(n)][1] <= 0.25 * widest for n in meshes)


def _lit_solids(order: list[tuple[N.Node, int]], clouds: bool = False) -> list[N.Surface | None]:
    """Each node of `order` that is a surface on which light falls, None for any other; or of its `clouds`."""
    out, domains = [], []
    for n, parent in order:
        domains.append(n.domain or (domains[parent] if parent >= 0 else 0))
        out.append(n if (_cloud(n) if clouds else isinstance(n, N.Surface)) and domains[-1] != fb.RadiometricDomain.DisplayReferred else None)
    return out


def _bare(n: N.Surface) -> bool:
    """Whether nothing is said of what `n` is made of but its colour and how rough it is."""
    def said(prop, *rest) -> bool:
        return any(isinstance(v, Expr) or v != at_rest for v, at_rest in zip(n._props.get(prop, rest), rest, strict=True))

    return n.shader is None and not n.maps and n.colors is None and not (said(N.P.Metalness, 0.0) or said(N.P.Emission, 0.0, 0.0, 0.0))


def _placed(order: list[tuple[N.Node, int]], lit: list[N.Surface | None]) -> list[tuple[N.Surface, np.ndarray]]:
    """Of each lit solid some of its points in the world as the scene starts. What the authored values do not place is left out."""
    out = []
    for (n, _), solid, place in zip(order, lit, _places(order), strict=True):
        if solid is None or place is None:
            continue
        try:
            own = n.mesh[0].reshape(-1, 3) if n.mesh is not None else _grid(n)[0]
        except (_Unknown, RecursionError):
            continue
        with np.errstate(all="ignore"):
            at = own[::len(own) // 4096 + 1] @ place[:3, :3].T + place[:3, 3]
        if len(at := at[np.isfinite(at).all(axis=1)]):
            out.append((n, at))
    return out


def _floor(placed: list[tuple[N.Surface, np.ndarray]]) -> N.Surface | None:
    """The flat solid that lies under all the others and reaches past them on every side, if there is one. A function's surface is none:
    it may be a plane that is spoken of."""
    if len(placed) < 2:
        return None
    low, high = np.array([at.min(axis=0) for _, at in placed]), np.array([at.max(axis=0) for _, at in placed])
    for k in np.flatnonzero([n.mesh is not None for n, _ in placed]):
        wide, tall = (high[k] - low[k])[:2], high[k][2] - low[k][2]
        rest = np.arange(len(placed)) != k
        first, last = low[rest].min(axis=0), high[rest].max(axis=0)
        if tall <= 0.25 * wide.min() and high[k][2] <= first[2] + 0.05 * (last[2] - first[2]) and (
                low[k][:2] < first[:2]).all() and (high[k][:2] > last[:2]).all():
            return placed[k][0]
    return None


def _seen(order: list[tuple[N.Node, int]]) -> tuple[np.ndarray, float]:
    """The middle and the size, from there to the rim, of the lit surfaces that the first camera has in its picture as the
    scene starts, and of the lines in space among them, along which things go: of all of them where none is, or where the authored
    values do not say what it sees. One that they do not place is left out. With no surface at all, the middle of the drawings
    that light falls on, whose sizes are not known here: as large as half the camera's picture is at their distance."""
    start, places, inherited, points, drawn, copied, camera, lined = _Start(), [], [], [], [], [], None, []
    for n, parent in order:
        above = inherited[parent] if parent >= 0 else (0, 0)
        inherited.append((n.embedding or above[0], n.domain or above[1]))
        try:
            place = start.placed(n) if parent < 0 else _in(places[parent], start.placed(n))
        except (_Unknown, RecursionError, TypeError):
            place = None
        places.append(place)
        copied.append(_rows_of(order, n, parent, copied, places))
        if camera is None and isinstance(n, N.Camera):
            camera = n, place
        if place is not None and _drawing_in_light(n, *inherited[-1]):
            drawn.append(place[:3, 3])
        if place is not None and isinstance(n, Lines) and copied[-1] is None:
            lined.append(_along_line(n) @ place[:3, :3].T + place[:3, 3])
        if place is None or not isinstance(n, N.Surface) or inherited[-1][1] == fb.RadiometricDomain.DisplayReferred:
            continue
        try:
            own = n.mesh[0].reshape(-1, 3) if n.mesh is not None else _grid(n)[0]
        except (_Unknown, RecursionError):
            continue
        with np.errstate(all="ignore"):
            at = own[::len(own) // 4096 + 1] @ place[:3, :3].T + place[:3, 3]  # enough of a large mesh to tell its size
        points.append(at if copied[-1] is None else copied[-1].points(at))
    inside = None
    try:
        node, place = camera
        back = np.linalg.inv(place)
        wide = node.projection == fb.Projection.Orthographic
        half = float(start.component(node, N.P.OrthoHeight, 0)) / 2 if wide else math.tan(float(start.component(node, N.P.VerticalFov, 0)) / 2)
        inside = lambda at: _in_picture(at @ back[:3, :3].T + back[:3, 3], half, wide)  # noqa: E731
    except (TypeError, _Unknown, RecursionError, np.linalg.LinAlgError):
        place = None
    at = np.concatenate(points + lined) if points else np.zeros((0, 3))
    at = at[np.isfinite(at).all(axis=1)]
    if inside is not None and (seen := inside(at)).any():
        at = at[seen]
    if len(at):
        middle = (at.min(axis=0) + at.max(axis=0)) / 2
        size = float(np.sqrt(((at - middle) ** 2).sum(axis=1).max()))
        if size > 0 and math.isfinite(size):
            return middle, size
    else:
        middle = (np.min(drawn, axis=0) + np.max(drawn, axis=0)) / 2 if drawn else np.zeros(3)
    if place is not None and np.isfinite(place).all():
        size = half * (1.0 if wide else float(np.linalg.norm(place[:3, 3] - middle)))
        if size > 0 and math.isfinite(size):
            return middle, size
    return middle, 1.0


_AT_ONCE = {Op.Add: np.add, Op.Sub: np.subtract, Op.Mul: np.multiply, Op.Div: np.divide, Op.Neg: np.negative, Op.Sin: np.sin, Op.Cos: np.cos,
            Op.Exp: np.exp, Op.Sqrt: np.sqrt}


def _under(roots: list) -> list:
    """The nodes that `roots` are made of, each after its operands; of one that reads no loop's leaf, itself alone."""
    out, seen, stack = [], set(), [(r, False) for r in roots]
    while stack:
        x, done = stack.pop()
        if done:
            out.append(x)
        elif id(x) not in seen:
            seen.add(id(x))
            stack.append((x, True))
            if x.has_loop:
                stack.extend((a, False) for a in x.args)
    return out


class _Unknown(Exception):
    """A value that the properties as authored do not give."""


# Writes a value at moments of the script out in the film's seconds, given the node that has it, where those are known.
WRITTEN: ContextVar[Callable[[Expr, N.Node | None], Expr] | None] = ContextVar("written", default=None)


class _Start(_Eval):
    """The value of an expression at time 0, a property that it reads being as it was authored."""

    def __init__(self) -> None:
        super().__init__()
        self.reading: set = set()
        self.node: N.Node | None = None  # whose property is being read
        self.kept: list[Expr] = []  # what `memo` names by its id
        self.unknown: dict[int, str] = {}  # and why, where that is said

    def at_start(self, e: Expr) -> np.float64:
        """`e`, its operands before it, so that a long sum is not a deep recursion; of a choice only what is chosen."""
        done, stack = set(), [e]
        while stack:
            x = stack[-1]
            if id(x) in self.memo:
                done.add(id(x))
                stack.pop()
                continue
            left = [a for a in (x.args if x.op != Op.Select or x.has_loop else self._chosen(x, done)) if id(a) not in done]
            if left:
                stack.extend(left)
                continue
            done.add(id(x))
            stack.pop()
            if x.has_loop or x.op == Op.Loop or id(x) in self.memo or id(x) in self.unknown:
                continue
            try:
                self.value(x, None)
            except _Unknown as why:  # which an arm not taken may be
                self.unknown[id(x)] = str(why)
        return self.value(e, None)

    def _chosen(self, x: Expr, done: set) -> tuple[Expr, ...]:
        """What of the choice `x` is needed next: what it goes by, then the arm that this takes."""
        if id(x.args[0]) not in done:
            return x.args[:1]
        try:
            return x.args[1:2] if self.value(x.args[0], None) != 0 else x.args[2:]
        except _Unknown:
            return ()

    def value(self, e: Expr, frame) -> np.float64:
        if e.op == Op.Time:
            return np.float64(0.0)
        if e.op in (Op.Param, Op.Column) or id(e) in self.unknown:
            raise _Unknown(self.unknown.get(id(e), ""))
        if e.op == Op.Field and (middle := e.owner.table.supposed(e.owner)) is not None:
            return np.float64(middle)
        if e.op in MOMENTS and (written := WRITTEN.get()) is not None:
            if id(e) not in self.memo:
                self.kept.append(new := written(e, self.node))
                self.memo[id(e)] = self.at_start(new)
            return self.memo[id(e)]
        if e.op == STOPS:
            try:
                return super().value(e, frame)
            except NotImplementedError as why:  # when its stops are isn't known yet
                raise _Unknown(str(why)) from None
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

    def loop(self, e: Expr, frame) -> list:
        """A long sum all at once, which NumPy takes a hundredth of the time for: to a rounding what the engine gets."""
        m = len(e.args) // 2
        if e.has_loop or e.index < 32 or ("loop", id(e)) in self.memo:
            return super().loop(e, frame)
        terms = []
        for j, u in enumerate(e.args[m:]):
            if u.op != Op.Add or u.args[0].op != Op.LoopState or u.args[0].index != j:
                return super().loop(e, frame)
            terms.append(u.args[1])
        got: dict[int, np.ndarray] = {}
        for x in _under(terms):
            if not x.has_loop:
                got[id(x)] = self.value(x, None)
            elif x.op == Op.LoopIndex:
                got[id(x)] = np.arange(e.index, dtype=float)
            elif x.op == Op.Sampled:
                t, at = x.owner, got[id(x.args[0])]
                got[id(x)] = np.interp(at, np.linspace(t.domain_min, t.domain_max, len(t._values)), t._values[:, x.index])
            elif x.op in _AT_ONCE:
                got[id(x)] = _AT_ONCE[x.op](*(got[id(a)] for a in x.args))
            else:
                return super().loop(e, frame)
        out = self.memo["loop", id(e)] = [self.value(a, None) + np.sum(np.broadcast_to(got[id(t)], e.index)) for a, t in zip(e.args[:m], terms)]
        return out

    def component(self, node: N.Node, prop: int, k: int) -> np.float64:
        values = node._props.get(prop, N.UNSET[prop])
        if not isinstance(values, tuple):
            raise _Unknown
        if not isinstance(values[k], Expr):
            return np.float64(values[k])
        before, self.node = self.node, node
        try:
            return self.at_start(values[k])
        finally:
            self.node = before

    def placed(self, node: N.Node) -> np.ndarray:
        """Its whole transform, 4 x 4."""
        out = np.eye(4)
        out[:3, :3] = self.linear(node)
        out[:3, 3] = [self.component(node, N.P.Translation, k) for k in range(3)]
        return out

    def linear(self, node: N.Node) -> np.ndarray:
        """`node`'s own transform without its translation: its rotation, its angle about Z, its skew and its scale, as
        the evaluator has it (cpp/eval/src/properties.cpp, linear_part)."""
        with np.errstate(all="ignore"):
            return _linear(*(self.component(node, prop, k) for prop, n in ((N.P.Rotation, 4), (N.P.Angle, 1), (N.P.Skew, 3), (N.P.Scale, 3)) for k in range(n)))


@functools.lru_cache(maxsize=1024)  # most of a scene's nodes are turned and scaled alike: not at all
def _linear(x, y, z, w, a, xy, xz, yz, *scale) -> np.ndarray:
    c, s = np.cos(a), np.sin(a)
    turned = _turned(np.array([x, y, z, w])) @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
    if xy or xz or yz:
        turned = turned @ np.array([[1, xy, xz], [0, 1, yz], [0, 0, 1]])
    out = turned * np.array(scale)
    out.flags.writeable = False
    return out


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
        if n.clips("skew") or any(isinstance(v, Expr) or v for v in n.base("skew")):
            refuse("leans")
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
    if lamp.light_kind not in (fb.LightKind.Directional, fb.LightKind.Rectangle, fb.LightKind.Ball):
        raise TypeError("aim: a rectangle, a ball or a directional light shines somewhere; this kind comes from all round")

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
    if lamp.light_kind == fb.LightKind.Ball:
        lamp._props[strength.pid] = AimedPower((float(illuminance * 4 * math.pi * distance * distance),))
        return
    width, height = lamp.size[0] * abs(scale[0]), lamp.size[1] * abs(scale[1])
    luminance = illuminance / on_the_axis(width, height, distance)
    lamp._props[strength.pid] = AimedPower((float(luminance * math.pi * width * height * (2 if lamp.two_sided else 1)),))


def _turned(q) -> np.ndarray:
    """The matrix of a quaternion of any length, x, y, z, w."""
    q = np.asarray(q, float)
    norm = np.sqrt(q @ q)
    x, y, z, w = q / norm if norm > 0 else (0.0, 0.0, 0.0, 1.0)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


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
            at = self.value(e.args[0], frame)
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
        if (begins := self.table.begins) is not None and (known := begins.of(column, component)) is not None:
            return np.float64(known[self.row])
        if c.formula is not None:
            return _OfRow(self.table, self.row).at_start(c.formula[component])
        return np.float64(self.sampled(c)[component])

    def there(self) -> bool:
        return not self.table.samples or self.sample()[2] is not None

    def sample(self):
        """The samples that show the start, which of theirs, and the row's place among those that are there, or None."""
        along = float(_Start().component(self.table, type(self.table).value.pid, 0))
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
    """The rows that a child of a Copies is drawn for as the scene starts, some of many: of each its values, how much larger a
    surface is there, and the way it stands, or None where the authored values do not say. `over`: where the Copies does."""

    MOST = 256

    def __init__(self, copies, child: int, over: np.ndarray | None) -> None:
        table, by, names = copies.table, copies.by, [c.name for c in copies.table.columns]
        some = np.unique(np.linspace(0, table.rows - 1, min(table.rows, self.MOST)).astype(int)) if table.rows else []
        self.rows: list[tuple[_OfRow, float]] = []
        self.stand: list[np.ndarray | None] = []
        self.over = over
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
            try:
                stand = np.eye(4)
                stand[:3, :3] = _turned(value("turn", (0.0, 0.0, 0.0, 1.0))) * (size if len(size) == 3 else size * 3)
                stand[:3, 3] = value("place", (0.0, 0.0, 0.0))
            except (_Unknown, RecursionError):
                stand = None
            self.stand.append(stand)

    @property
    def times(self) -> float:
        """How many times as much surface there is as of one, not moved."""
        return sum(w for _, w in self.rows)

    def points(self, at: np.ndarray) -> np.ndarray:
        """The corners of the box about `at`, points of the world as if there were one that is not moved, for each row."""
        try:
            back = np.linalg.inv(self.over)
        except (TypeError, np.linalg.LinAlgError):
            return np.zeros((0, 3))
        with np.errstate(all="ignore"):
            at = at @ back[:3, :3].T + back[:3, 3]
            at = at[np.isfinite(at).all(axis=1)]
            if not len(at):
                return np.zeros((0, 3))
            low, high = at.min(axis=0), at.max(axis=0)
            box = np.array([[(low, high)[i >> k & 1][k] for k in range(3)] for i in range(8)])
            out = [box @ m[:3, :3].T + m[:3, 3] for m in (self.over @ s for s in self.stand if s is not None)]
        return np.concatenate(out) if out else np.zeros((0, 3))


def _rows_of(order: list[tuple[N.Node, int]], n: N.Node, parent: int, copied: list, places: list) -> _Rows | None:
    """The rows that `n` is drawn for, those of its parent or where its parent is a Copies its own; None of what is drawn once."""
    if parent >= 0 and isinstance(over := order[parent][0], Copies):
        return _Rows(over, next(k for k, c in enumerate(over.children) if c is n), places[parent])
    return copied[parent] if parent >= 0 else None


def _along_line(n: Lines, most: int = 64) -> np.ndarray:
    """Points of a line in space, enough to tell how far it reaches: the corners of the box about its rows, or where a formula says
    them, some of the rows; without those that the authored values do not give."""
    place = next(k for k, c in enumerate(n.table.columns) if c.name == n.by["place"])
    if (values := n.table.columns[place].values) is not None:
        low, high = values.min(axis=0), values.max(axis=0)
        return np.array([[(low, high)[i >> k & 1][k] for k in range(3)] for i in range(8)], float)
    out = []
    for r in np.unique(np.linspace(0, n.table.rows - 1, min(n.table.rows, most)).astype(int)):
        with contextlib.suppress(_Unknown, RecursionError):
            of = _OfRow(n.table, int(r))
            out.append([float(of.read(place, k)) for k in range(3)])
    return np.array(out, float).reshape(-1, 3)


def _in(above: np.ndarray | None, place: np.ndarray) -> np.ndarray:
    if above is None:  # nobody can say yet where it stands
        raise _Unknown
    return above @ place


def _in_picture(at: np.ndarray, half: float, wide: bool) -> np.ndarray:
    """Which of these points, in the camera's own space, a picture of 16 to 9 has."""
    with np.errstate(all="ignore"):
        tall = np.where(wide, 1.0, -at[:, 2]) * half
        return (at[:, 2] < 0) & (np.abs(at[:, 1]) <= tall) & (np.abs(at[:, 0]) <= tall * 16 / 9)


# What the rest of a scene's surfaces sends on is not taken darker than this luminance: among dark things what no lamp reaches
# would be black. It is chosen, on pictures.
FILL_LEAST = 0.35


def surfaces(order: list[tuple[N.Node, int]]) -> tuple[tuple[float, float, float], float, tuple[float, float, float], float]:
    """What an automatic fill reads of the surfaces of `order`, as the scene starts and whether they show then or not: what
    they send on evenly of the light on them, the mean of their colours by area, in linear light, metal counting as black, for
    it throws light back one way and lights nothing else evenly; their area in square metres, the middle of the box about them and how far
    from it the farthest of their points is. One whose size or colour the authored values do not give is left out; one whose
    place they do not give counts as if its groups stood at the world's middle."""
    start, places, domains, copied, pictures = _Start(), [], [], [], {}
    total, dull, light = 0.0, 0.0, np.zeros(3)
    corners = []
    for n, parent in order:
        domain = n.domain or (domains[parent] if parent >= 0 else 0)
        domains.append(domain)
        try:
            try:
                place = start.placed(n)
            except (_Unknown, RecursionError, TypeError):
                place = np.eye(4)
                place[:3, :3] = start.linear(n)
            place = place if parent < 0 else _in(places[parent], place)
        except (_Unknown, RecursionError, TypeError):
            place = None
        places.append(place)
        copied.append(rows := _rows_of(order, n, parent, copied, places))
        if place is None or not isinstance(n, N.Surface) or domain == fb.RadiometricDomain.DisplayReferred:
            continue
        try:
            try:
                looks = [(1.0 if rows is None else rows.times, _mean_color(start, n, pictures), 1 - _metal(start, n))]
            except _Unknown:
                if rows is None or not rows.rows:
                    raise
                looks = [(w, _mean_color(of, n, pictures), 1 - _metal(of, n)) for of, w in rows.rows]
            points, sides = (n.mesh[0].reshape(-1, 3), n.mesh[1].reshape(-1, 3)) if n.mesh is not None else _grid(n)
        except (_Unknown, RecursionError):
            continue
        with np.errstate(all="ignore"):
            at = points @ place[:3, :3].T + place[:3, 3]
            a, b, c = (at[sides[:, k]] for k in range(3))
            cross = np.cross(b - a, c - a)
            each = np.sqrt((cross * cross).sum(axis=1)) / 2
        area = float(each[np.isfinite(each)].sum())
        if math.isfinite(area) and all(np.isfinite(color).all() for _, color, _ in looks):
            for times, color, matte in looks:
                total += area * times
                dull += area * times * matte
                light += area * times * matte * color
            at = at if rows is None else rows.points(at)
            if len(at := at[np.isfinite(at).all(axis=1)]):
                corners.append(at)
    mean = np.zeros(3)
    if dull > 0:
        mean = np.maximum(light, 0.0) / dull
        bright = float(mean @ (0.2126, 0.7152, 0.0722))
        mean = (mean * max(1.0, FILL_LEAST / bright) if bright > 0 else np.full(3, FILL_LEAST)) * (dull / total)
    middle, reach = np.zeros(3), 0.0
    if corners:
        middle = (np.min([at.min(axis=0) for at in corners], axis=0) + np.max([at.max(axis=0) for at in corners], axis=0)) / 2
        reach = max(float(np.sqrt(((at - middle) ** 2).sum(axis=1).max())) for at in corners)
    return tuple(float(v) for v in mean), total, tuple(float(v) for v in middle), reach


A_VIDEO = 0.18  # what a video sends on of the light, in the mean: a middle grey, since its frames aren't read here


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


def _metal(start: _Start, n: N.Surface) -> float:
    """How much of `n` is metal, from 0 to 1; a clear solid is as one, since it sends no light back evenly."""
    if n.clear is not None:
        return 1.0
    metal = min(max(float(start.component(n, N.P.Metalness, 0)), 0.0), 1.0)
    for m in n.maps:
        if m.kind == "metal_rough" and m.paint.node.pixels is not None:  # in its blue, a plain number; a video's isn't known
            metal *= float(m.paint.node.pixels[..., 2].mean()) / 255
    return metal


def _mean_color(start: _Start, n: N.Surface, pictures: dict) -> np.ndarray:
    """What the surface sends on of the light on it, for each colour: from nothing to all, also of one stated past that."""
    share = 0.0 if n.color_by is None else min(max(float(start.component(n, N.P.ColorByShare, 0)), 0.0), 1.0)
    mean = np.zeros(3)
    if share < 1:
        mean = mean + (1 - share) * np.array([float(start.component(n, N.P.BaseColor, k)) for k in range(3)])
        for m in n.maps:
            if m.kind == "color" and m.paint.node.pixels is None:
                mean = mean * A_VIDEO
            elif m.kind == "color":
                key = id(m.paint.node.pixels), m.alpha, n.cut
                if key not in pictures:
                    pictures[key] = mean_light(m.paint.node.pixels, m.alpha, n.cut)
                mean = mean * pictures[key]
        if n.colors is not None:
            mean = mean * n.colors.reshape(len(n.mesh[0]) // 3, -1)[:, :3].mean(axis=0)
    if share > 0:
        stops = np.array([c for c, _ in n.color_by.stops])
        mean = mean + share * np.where(stops <= 0.04045, stops / 12.92, ((stops + 0.055) / 1.055) ** 2.4).mean(axis=0)
    return np.clip(mean, 0.0, 1.0)


class _AtPoint(_Start):
    """`_Start` at a point (u, v) of a surface's domain."""

    def __init__(self, u: float, v: float) -> None:
        super().__init__()
        self.point = np.float64(u), np.float64(v)

    def value(self, e: Expr, frame) -> np.float64:
        return self.point[e.index] if e.op == Op.Param else super().value(e, frame)


def _least(a, b):
    return np.where(np.isnan(a), a, np.where(np.isnan(b), b, np.where((a < b) | ((a == b) & np.signbit(a)), a, b)))


def _most(a, b):
    return np.where(np.isnan(a), a, np.where(np.isnan(b), b, np.where((a > b) | ((a == b) & ~np.signbit(a)), a, b)))


# What `_Eval` gets of one number, of an array of them: the same bits. The C library's functions are not here, since NumPy has
# its own of them.
_OF_ARRAYS = {Op.Add: np.add, Op.Sub: np.subtract, Op.Mul: np.multiply, Op.Div: np.true_divide, Op.Neg: np.negative, Op.Sqrt: np.sqrt,
              Op.Abs: np.fabs, Op.Floor: np.floor, Op.Ceil: np.ceil, Op.Min: _least, Op.Max: _most,
              Op.Lt: lambda a, b: (a < b) * 1.0, Op.Le: lambda a, b: (a <= b) * 1.0, Op.Eq: lambda a, b: (a == b) * 1.0,
              Op.Not: lambda a: (a == 0) * 1.0, Op.And: lambda a, b: ((a != 0) & (b != 0)) * 1.0,
              Op.Or: lambda a, b: ((a != 0) | (b != 0)) * 1.0}
_ONE_BY_ONE = {Op.Pow, Op.Sin, Op.Cos, Op.Tan, Op.Asin, Op.Acos, Op.Atan, Op.Atan2, Op.Sinh, Op.Cosh, Op.Tanh, Op.Exp, Op.Log, Op.Mod}


def _sampled_at(t, c: int, x: np.ndarray) -> np.ndarray:
    """`expr._sampled_value` at each of `x`."""
    v, last = t._values[:, c], np.float64(len(t._values) - 1)
    lo, hi = np.float64(t.domain_min), np.float64(t.domain_max)
    inside = (x > lo) & (x < hi)
    s = (np.where(inside, x, lo) - lo) / (hi - lo) * last
    whole = np.minimum(np.floor(s), last - 1)
    i = whole.astype(np.int64)
    a, b = v[i], v[i + 1]
    r, least, most = a + (s - whole) * (b - a), np.where(b < a, b, a), np.where(b > a, b, a)
    r = np.where(least > r, least, r)
    return np.where(inside, np.where(most < r, most, r), np.where(np.isfinite(x), np.where(x <= lo, v[0], v[-1]), np.nan))


def _at_points(roots, u: np.ndarray, v: np.ndarray) -> np.ndarray:
    """What `_AtPoint` gives of each of `roots` at each of the points (u, v), a row for each point: all points at once, and what
    does not depend on the point once."""
    start, each = _Start(), None
    got: dict[int, np.ndarray | None] = {}  # by node its values at the points; None of one that is the same at all of them
    stack = [*roots]

    def of(x: Expr):
        return start.at_start(x) if (values := got[id(x)]) is None else values

    def first(x: Expr) -> tuple:
        """What `x` is worked out from: of a choice only what some point takes."""
        if x.op != Op.Select or x.has_loop or id(x.args[0]) not in got:
            return x.args if x.op != Op.Select or x.has_loop else x.args[:1]
        taken = np.asarray(of(x.args[0]) != 0)
        return (*x.args[1:2] * bool(taken.any()), *x.args[2:] * bool(not taken.all()))

    while stack:
        x = stack[-1]
        if id(x) in got:
            stack.pop()
            continue
        if left := [a for a in first(x) if id(a) not in got]:
            stack.extend(left)
            continue
        stack.pop()
        if x.op == Op.Param:
            got[id(x)] = (u, v)[x.index]
        elif all(got[id(a)] is None for a in (*x.args[:1], *first(x))) or (x.op == Op.Field and x.owner.table.supposed(x.owner) is not None):
            got[id(x)] = None
        elif x.has_loop or x.op == Op.Loop:  # read by what the loop comes to
            got[id(x)] = u
        elif x.op == Op.Select:
            taken = np.asarray(of(x.args[0]) != 0)
            a, b = of(x.args[1]) if taken.any() else 0.0, of(x.args[2]) if not taken.all() else 0.0
            got[id(x)] = np.broadcast_to(np.where(taken, a, b), len(u))
        elif x.op in _OF_ARRAYS:
            got[id(x)] = _OF_ARRAYS[x.op](*map(of, x.args))
        elif x.op in _ONE_BY_ONE:
            rule = _EVAL[x.op]
            got[id(x)] = np.array([rule(*a) for a in zip(*np.broadcast_arrays(u, *map(of, x.args))[1:], strict=True)])
        elif x.op == Op.Sampled:
            got[id(x)] = _sampled_at(x.owner, x.index, of(x.args[0]))
        elif x.op == Op.Field:
            *place, seconds = map(of, x.args)
            got[id(x)] = x.owner.table.values(x.owner.column, place, seconds)[..., x.owner.component]
        else:
            each = each or [*map(_AtPoint, u, v)]
            got[id(x)] = np.array([here.at_start(x) for here in each])
    return np.stack([np.broadcast_to(of(r), len(u)) for r in roots], axis=1).astype(np.float64)


def _grid(n: N.Surface, cells: int = 8) -> tuple[np.ndarray, np.ndarray]:
    """A function's surface as triangles between a few of its points, enough for its size."""
    v, u = (x.ravel() for x in np.meshgrid(np.linspace(*n.v_range, cells + 1), np.linspace(*n.u_range, cells + 1), indexing="ij"))
    of = (n.whole or n.components)[:3]
    with np.errstate(all="ignore"):
        try:
            points = _at_points(of, u, v)
        except Exception:  # of what no point may need, as an arm that none takes: point by point it is said, or not met
            points = np.array([[float(here.at_start(c)) for c in of] for here in map(_AtPoint, u, v)])
    at = np.arange((cells + 1) ** 2).reshape(cells + 1, -1)
    a, b, c, d = (at[i:i - 1 or None, j:j - 1 or None].ravel() for i, j in ((0, 0), (0, 1), (1, 0), (1, 1)))
    return points, np.concatenate([np.stack([a, b, d], axis=1), np.stack([a, d, c], axis=1)])


def curve_lengths(n: N.Surface, cells: int = 8) -> tuple[float, float, float]:
    """Of a function's surface as the scene starts: how long its curves along u are and those along v, on average, and the
    longest side of the box about it. ValueError where the authored values do not say."""
    try:
        at = _grid(n, cells)[0].reshape(cells + 1, cells + 1, 3)  # by v, then u
    except (_Unknown, RecursionError):
        raise ValueError("a surface whose shape other values decide") from None
    with np.errstate(all="ignore"):
        each = [np.sqrt((np.diff(at, axis=a) ** 2).sum(axis=2)).sum(axis=a) for a in (1, 0)]
    lengths = [float(e[np.isfinite(e)].mean()) if np.isfinite(e).any() else 0.0 for e in each]
    points = at.reshape(-1, 3)
    points = points[np.isfinite(points).all(axis=1)]
    size = float(np.ptp(points, axis=0).max()) if len(points) else 0.0
    return *lengths, size
