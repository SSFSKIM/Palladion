"""Light that comes from what is drawn (C2, docs/doperpowers/specs/2026-12-27-c2-given-light.md): what is lit on a ground, its walls and its
levels gives light to the others there and to who stands there; a picture shines, `P.Lamp(picture=)`; so does the sky, `P.Lamp(sky=)`.

A room is what is lit on one `P.Ground`, and a copy of it is another. It has one WideLight (package.fbs) for all that it lights, and one more for each
other choice of pictures and skies that some of it is lit by. In a film with depth it is what is painted in one layer: between layers no such light goes, and
where an author asks for that it is refused by name (`_in_one_layer`). Its space is that of the drawing as it was lit, moved so that it begins where the eye
looks straight ahead, and lies in one of the room's surfaces: so it goes wherever the room does, and its planes are numbers.

All of it is made once every clip is written and before the rest is left out of a frame that is written alone (`stand`): what is seen at some time is
known by then, and the light names all of that."""

from __future__ import annotations

import functools
import math
import warnings
from collections import Counter

import numpy as np

from palladion import expr as X
from palladion.core import Equation, Group, Path, SoftPicture, Text, WideGiver, WideLight, WideStopper
from palladion.core.scene import SceneInvalid
from palladion.ground import Eye, Plane, Space
from palladion.ir import schema_fb as fb
from palladion.mobject.frame import add, linear_of, mul, standing
from palladion.mobject.style import is_solid
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint
from palladion.rig.reads import as_it_begins

from . import _box, _empty, _goes_with, _paint_of, _seen, _size_of, _under, depth
from . import form as F
from .ground import STILL, Floor, OnSurface, Sheet, _now, _sheet, _shows, applied, maps_of
from .lamp import DRAWN_ALONE, ONE_PLACE, Lamp, _linear

#: How many times the light that a surface is drawn with it gives back: a drawing holds a patch of sun under white, where in a room it is
#: many times too bright for the eye that sees the corner.
FACTOR = 4.0
#: How many times brighter than it is drawn what is a lamp shines at strength 1: a drawing has no more than white for a lit paper and for a neon
#: tube alike, and with that alone a television would hardly be seen on the floor before it.
SHINES = 16.0
#: How much of the light the parts of a room send back that aren't drawn, where one of its walls is.
CLOSED = .5
#: How far before its wall what shines hangs by itself, of how wide its lines are, and at most: so a neon tube keeps its shape in a halo about as wide as it
#: is, and a television has a rim of light round it.
OFF, GAP = .2, .1
#: How wide the strokes of lettering are, of its size.
STEM = .09
#: Into how many ways a horizon of one colour is cut.
ROUND = 8

#: Where nothing is said of a space: the picture seen from infinitely far.
FLAT = Space(Eye(0.0, 0.0, 0.0), np.array([0.0, 1.0, 0.0]), np.array([0.0, 0.0, 1.0]), np.zeros(3))


class Home:
    """The room that what is lit is of, where it is a copy, which one that is a copy `of`, None for the first, and which copy `made` it, by its number."""

    def __init__(self, of: Home | None, made: int):
        self.of, self.made = of, made


def gives_of(node):
    """How much of its light a surface gives back."""
    own, whole = node.__dict__.get("light_gives", (None, None))
    return mul(1.0 if own is None else own, 1.0 if whole is None else whole)


# -- a picture that shines -------------------------------------------------------------------------------------------------
def unseen(core, comes: set, lamps: list[Lamp]) -> None:
    """Before the compile: puts in the film, unseen, what a lamp is a picture of and nothing ever shows."""
    for lamp in lamps:
        if lamp._kind != "picture":
            continue
        nodes = list({id(m.node): m.node for m in _handles(lamp) if m.node is not None}.values())
        tops: dict = {}
        for n in nodes:
            top, known = n, id(n) in comes
            while top.parent is not None:
                top = top.parent
                known = known or id(top) in comes
            if top is core.root or known:
                break
            tops[id(top)] = top
        else:
            if tops:
                core.root.add(group := Group(type_name="Unseen"))
                group.group_part = fb.Part.Source
                group.add(*tops.values())


def _handles(lamp: Lamp) -> list:
    """What a lamp is a picture of: the objects it was given, and those that it holds since."""
    shows = lamp.node.shows
    return list({id(m): m for m in (*shows.members, *shows.handle.get_family())}.values())


def _ever(nodes, after: dict, named=()) -> list:
    """Some nodes, and what is drawn in the place of one that has turned into another, `after` it, but for what is `named` by itself."""
    out = list(nodes)
    had = {*named, *map(id, out)}
    for n in out:
        for x in after.get(id(n), ()):
            if id(x) not in had:
                had.add(id(x))
                out.append(x)
    return out


def drawn_so(picture) -> tuple | None:
    """How wide the lines of a drawing are, twice its area by how long its outlines are, with where its middle is; None of one that has no outlines of its own."""
    area, around, places = 0.0, 0.0, []
    for m in picture.get_family():
        node = m.node
        letters = isinstance(node, (Text, Equation))
        if not letters and (not isinstance(node, Path) or isinstance(node.points, tuple)):
            continue
        try:
            m = _paint._scene_from_local(node)
        except (NotImplementedError, ValueError):  # it follows a value
            m = _paint._scene_from_local(node, placed=False)
        m = np.reshape(m, (3, 2))
        if letters:  # whose outlines the build makes
            em = node.style.font_size * abs(float(np.linalg.det(m[:2]))) ** .5
            much = .1 * em * em * len(node.source)
            area, around = area + much, around + 2 * much / (STEM * em)
            places.append(m[2:])
            continue
        lines = [np.vstack([p, p[:1]]) @ m[:2] + m[2] for p in F.flattened(node.verbs, node.points)]
        if not lines:
            continue
        places += lines
        filled = not _never(node, "fill_opacity")
        if not filled and not _never(node, "stroke_opacity") and (width := node.base("stroke_width")) and not is_expr(width):  # its line alone
            long = sum(float(np.hypot(*np.diff(p[:-1], axis=0).T).sum()) for p in lines)
            area, around = area + long * float(width), around + 2 * long
        else:
            area += abs(sum(float(p[:-1, 0] @ p[1:, 1] - p[1:, 0] @ p[:-1, 1]) for p in lines)) / 2
            around += sum(float(np.hypot(*np.diff(p, axis=0).T).sum()) for p in lines)
    if not area:
        return None
    p = np.vstack(places)
    return 2 * area / around, tuple(map(float, (p.min(0) + p.max(0)) / 2))


def _never(node, name: str) -> bool:
    v = node.base(name)
    return not is_expr(v) and float(v) == 0 and not node.clips(name)


def _pictured(lamp: Lamp, after: dict, there: set) -> tuple:
    """The nodes that ever draw it: its members, and what is drawn in the place of one that has turned into another, `after` it. One that lies
    in another of them goes with that."""
    handles = _handles(lamp)
    if any(map(is_solid, handles)):
        raise SceneInvalid(DRAWN_ALONE, lamp.node.site)
    more = _ever({id(m.node): m.node for m in handles if m.node is not None and not isinstance(m, Lamp)}.values(), after)
    nodes, out = set(map(id, more)), []
    for n in more:
        up = n.parent
        while up is not None and id(up) not in nodes:
            up = up.parent
        if up is None and id(n) in there:
            out.append(n)
    return tuple(out)


# -- rooms -----------------------------------------------------------------------------------------------------------------
class Room:
    """What is lit on one ground, by the `floors` it is; or without one a `space`, in which pictures shine."""

    def __init__(self, root, floors: list[Floor], space: Space, closed: float = 0.0):
        self.root, self.floors, self.space, self.closed = root, floors, space, closed
        self.landed: list = []  # what is drawn in the place of a surface once that has changed as one shape
        self.within: dict = {}  # and what is while it does, in the picture that is bent, by its plane: the nodes, and those that are painted with the picture
        self.lights: dict = {}
        self._group = None

    @functools.cached_property
    def frame(self) -> Floor:
        """The surface whose coordinates it has: one of those that go the same way as the most of them, and by what holds them all if they can."""
        if not self.floors:
            return Floor(None, self.space)
        ways = [(id(goes), tuple(np.round((*m, *f.goes), 6))) for f in self.floors for goes, m in [_goes_with(f.node)]]
        by, many = [], Counter(ways)
        for f, way in zip(self.floors, ways):
            goes = _goes_with(f.node)[0]
            by.append((-many[way], goes is f.node, len(by), f))
        return min(by, key=lambda b: b[:3])[3]

    @property
    def group(self) -> Group:
        """What its light lies in, whose own coordinates are the drawing's from the place that its eye looks straight at."""
        if self._group is None:
            frame, eye = self.frame, self.space.eye
            self._group = group = Group(type_name="Room")
            a, b, c, d, _, _ = m = frame.inner
            if m != STILL:
                size = _size_of(m)
                group.rotation, group.angle, skew, group.scale = standing(np.array([[a, c, 0.0], [b, d, 0.0], [0.0, 0.0, size]]))
                if any(skew):
                    group.skew = skew
            group.translation = (*map(float, applied(m, eye.x, eye.y)), 0.0)
            (self.root if frame.node is None else frame.node).add(group)
        return self._group

    def sheet(self, plane, rows, numbers=(1.0, 0.0, 0.0, 0.0)):
        """A plane of the drawing's space, by its row, for what is drawn in it."""
        eye = self.space.eye
        return _sheet(self.group, (1.0, 0.0, 0.0, 1.0, -eye.x, -eye.y), plane, rows, numbers)

    @functools.cached_property
    def planes(self) -> list[tuple]:
        """Its planes, each with the nodes that are drawn on it."""
        planes: dict = {}
        for f in self.floors:
            planes.setdefault(_plane_key(f), (f.surface.plane, []))[1].append(f.node)
        for node in self.landed:
            plane = node.lit.form.surface.plane
            planes.setdefault(tuple(np.round(plane.row, 9)), (plane, []))[1].append(node)
        for key, (nodes, carriers) in self.within.items():
            its = planes.setdefault(key, (nodes[0].lit.form.surface.plane, []))[1]
            its += [n for n in carriers if not any(n is m for m in its)]
        return list(planes.values())

    @functools.cached_property
    def surfaces(self) -> list[tuple]:
        """The same, each as a sheet."""
        return [(self.sheet(plane.row, self.space.eye.rows), nodes, self.within.get(tuple(np.round(plane.row, 9)), ([], []))) for plane, nodes in self.planes]


def _plane_key(f: Floor) -> tuple:
    return tuple(np.round(f.surface.plane.row, 9))


def _painted_with(root) -> dict:
    """The nodes that are painted with a picture of something that is drawn for it alone, by the ids of what that is of."""
    out: dict = {}
    for n in _under(root):
        use = getattr(n, "fill_paint", None)
        if use is not None and isinstance(use.node, SoftPicture) and not use.node.tinted and use.node.source is not None and use.node.source.group_part == fb.Part.Source:
            out.setdefault(id(use.node.source), []).append(n)
    return out


def _carriers(node, painted: dict) -> list:
    """What is seen of a node that is drawn only in pictures: the nodes on the scene that are painted with them, or with pictures in which these are."""
    out, pending = {}, [node]
    while pending:
        n = pending.pop()
        while n is not None and n.group_part != fb.Part.Source:
            n = n.parent
        for user in painted.get(id(n), ()) if n is not None else ():
            if _is_source(user):
                pending.append(user)
            else:
                out[id(user)] = user
    return list(out.values())


def _rooms(root, floors: list[Floor], there: set) -> dict:
    """The rooms, by the ids of the nodes that are surfaces of them."""
    by: dict = {}
    walls: set = set()
    room_at = lambda f: (id(f.surface.ground), id(depth._layer(f.node)))  # noqa: E731  (what stands in another layer of the world is in another picture)
    for f in floors:
        by.setdefault((room_at(f), f.node.lit.home), []).append(f)
        if not f.surface.is_level and id(f.node) in there:
            walls.add(room_at(f))
    at_once: dict = {}
    for (ground, home), some in sorted(((k, v) for k, v in by.items() if k[1] is not None), key=lambda b: (b[0][1].made, _depth(b[0][1]))):
        at_once.setdefault((home.made, ground), []).append((home, some))
    for (_, ground), copied in at_once.items():  # what one copy made is of one room if what it copied was
        rooms: dict = {}
        for home, some in copied:
            of = home.of
            while of is not None and (ground, of) not in by:
                of = of.of
            first = by.get((ground, of))
            rooms.setdefault(id(first), (first, []))[1].append((home, some))
        for first, those in rooms.values():
            if first is None:  # it isn't in the film, and the planes say it
                first = those[0][1]
                by |= {(ground, home): _joined(some, first) for home, some in those[1:]}
                continue
            some = _joined([f for _, part in those for f in part], first)
            by |= {(ground, home): some for home, _ in those}
    out: dict = {}
    for some in {id(v): v for v in by.values()}.values():
        ground = some[0].surface.ground
        closed = ground.closed if ground.closed is not None else CLOSED if room_at(some[0]) in walls else 0.0
        room = Room(root, some, ground.space(), closed)
        out |= {id(f.node): room for f in some}
    return out


def _depth(home: Home | None) -> int:
    return 0 if home is None else 1 + _depth(home.of)


def _joined(some: list[Floor], room: list[Floor]) -> list[Floor]:
    """The room that copies of some of a `room` are of: that one, or theirs."""
    if not _is_a_part(some, room):
        return some
    room += some
    return room


def _is_a_part(some: list[Floor], room: list[Floor]) -> bool:
    """Whether copies of surfaces are more of the same room, a rug laid twice, and no room of their own, which has all its planes: some are missing,
    or all of it lies on what isn't copied with it."""
    if not {_plane_key(f) for f in room} <= {_plane_key(f) for f in some}:
        return True
    had = {(id(f.node.lit.body), f.node.lit.k) for f in some}
    others = [f for f in room if (id(f.node.lit.body), f.node.lit.k) not in had]
    return all(any(_plane_key(f) == _plane_key(g) and _lies_on(f, g) for g in others) for f in some)


def _lies_on(f: Floor, g: Floor) -> bool:
    lines = f.node.lit.body.lines[f.node.lit.k]
    if not lines:
        return False
    lo, hi = _box(lines, STILL)
    middle, corners = (lo + hi) / 2, np.array([lo, (lo[0], hi[1]), hi, (hi[0], lo[1])])
    points = np.stack(applied(f.goes, *(middle + .98 * (corners - middle)).T), 1)
    return all(g.holds(p) for p in g.back(points))


def _turn_of(node) -> tuple | None:
    """How a node is turned in the scene, four numbers or values that make nothing larger; None where it isn't."""
    from palladion.rig.reads import is_scene

    M, up = np.identity(3), node
    while up is not None and not is_scene(up):
        if any(up.clips(p) or any(is_expr(v) for v in _paint._base(up, p)) for p in ("rotation", "angle", "skew", "scale")):
            return _evened(_now(node)[:4])
        M, up = linear_of(up) @ M, up.parent
    out = _evened((M[0, 0], M[1, 0], M[0, 1], M[1, 1]))
    return None if out is None or np.allclose(out, (1, 0, 0, 1), atol=1e-9) else tuple(map(float, out))


def _evened(m) -> tuple | None:
    area = m[0] * m[3] - m[1] * m[2]
    if not is_expr(area):
        return tuple(v / abs(area) ** .5 for v in m) if area else None
    much = X.where(area == 0, 1.0, X.sqrt(abs(area)))
    return tuple(fold(v / much) for v in m)


def _times(m, n) -> tuple | None:
    """What two turns do, `n` first."""
    if m is None or n is None:
        return m if n is None else n
    return (*(add(mul(m[k], n[0]), mul(m[k + 2], n[1])) for k in (0, 1)), *(add(mul(m[k], n[2]), mul(m[k + 2], n[3])) for k in (0, 1)))


def _back(m) -> tuple | None:
    """What undoes a turn, or a turn and a mirror."""
    if m is None:
        return None
    a, b, c, d = m
    area = a * d - b * c
    one = X.where(area < 0, -1.0, 1.0) if is_expr(area) else math.copysign(1.0, area)
    return tuple(fold(mul(one, v)) for v in (d, mul(-1.0, b), mul(-1.0, c), a))


# -- the numbers of a light --------------------------------------------------------------------------------------------------
class _Numbers(list):
    def put(self, v) -> int:
        """Where a number or a value is among them, once each."""
        v = fold(v)
        for k, had in enumerate(self):
            if had is v or not is_expr(v) and not is_expr(had) and had == v:
                return k
        self.append(v)
        return len(self) - 1

    def six(self, way, color) -> int:
        """Where a way of a sky begins, which has six in a row."""
        self.extend((*map(fold, way), *map(fold, color)))
        return len(self) - 6


def _much(lamp: Lamp):
    """How strong a picture or a sky is, as far as its lamp is there (`Lamp.__init__` has it so for the others)."""
    out = lamp._strength.value
    for name in ("opacity", "visible", "stroke_opacity"):
        out = mul(out, _still_or_read(lamp.node, name))
    return out


def _still_or_read(node, name: str):
    v = node.base(name)
    return node.read(name) if node.clips(name) or is_expr(v) else float(v)


def _value(tracker):
    v = tracker.node.base("value")[0]
    return tracker.node.read("value", 0) if tracker.node.clips("value") or is_expr(v) else float(v)


def _begins(tracker) -> float:
    v = tracker.node.base("value")[0]
    return as_it_begins(v) if is_expr(v) else float(v)


def _sky(lamp: Lamp, room: Room, numbers: _Numbers) -> WideGiver:
    """Light from all round: the ways that are said, a horizon as `ROUND` of them, and below it, where none is said, half of what the horizon has."""
    much, space = _much(lamp), room.space
    colors = [[mul(much, _linear(_value(t))) for t in them] for them in lamp._sky_colors]
    up, front = space.up, space.front
    if lamp._sky_form == "ways":
        said = [[_value(t) for t in them] for them in lamp._sky_ways]
        # For the whole film as it begins: a way that goes up or down in it brings and takes no light at once.
        below = any(_share([_begins(t) for t in them], up) < -.5 for them in lamp._sky_ways)
        lies = None if room.frame.node is None else _times(_turn_of(room.frame.node), _evened(room.frame.inner[:4]))  # the room, in the scene
        turned = _times(_back(lies), _turn_of(lamp.node))
        if turned is not None:
            a, b, c, d = turned
            said = [(add(mul(a, x), mul(c, y)), add(mul(b, x), mul(d, y)), z) for x, y, z in said]
        ways = list(zip(said, colors))
        high = [_share(way, up) for way in said]
        if not below:
            level = [_level(h) for h in high]
            whole = functools.reduce(add, level)
            ways.append((-up, [fold(.5 * functools.reduce(add, (mul(v, c[k]) for v, c in zip(level, colors))) / whole)
                               for k in range(3)]))
    else:
        above, horizon = colors[0], colors[-1]
        side = np.cross(up, front)
        ways = [(up, above), *((math.cos(t) * side + math.sin(t) * front, horizon) for t in np.arange(ROUND) * 2 * math.pi / ROUND), (-up, [mul(.5, v) for v in horizon])]
    return WideGiver("sky", tuple(numbers.six(way, color) for way, color in ways))


def _share(way, up):
    """How far up a way goes, of its length."""
    long = functools.reduce(add, (mul(v, v) for v in way))
    return fold(functools.reduce(add, (mul(v, float(u)) for v, u in zip(way, up))) / (X.sqrt(X.maximum(long, 1e-12)) if is_expr(long) else math.sqrt(long)))


def _level(high):
    """How much a way counts for the horizon: where all go straight up or down, as much each."""
    left = 1.0 - mul(high, high)
    return X.sqrt(X.maximum(left, 1e-8)) if is_expr(left) else math.sqrt(max(left, 1e-8))


def _space_of(lamp: Lamp, sheets: dict) -> Space | None:
    """By whose eye a picture is seen; None for that of who looks at the rest."""
    if lamp._kind == "sky":
        return None
    if (away := lamp.node.shows.away) is not None:
        return away.ground.space()
    if some := sheets.get(id(lamp)):
        return some[0].floor.space
    return None if lamp.over is None else lamp.over.ground.space()


def _stands(lamp: Lamp, sheets: dict, room: Room, eye) -> tuple:
    """The plane that a picture shines in, as a row, as a room sees it: the one it stands in, or, where that is a wall's, one a little before that. It is drawn
    where it was, by the `eye` that sees it."""
    *n, r = row = _stands_at(lamp, sheets, room)

    def gap_to(wall: Plane):
        if lamp.gap is not None:
            return _value(lamp._gap)
        wide, middle = lamp.node.shows.drawn or (math.inf, (eye.x, eye.y))
        return min(GAP, OFF * wide * (1 - eye.k * wall.drawn(eye, *middle)[2]))  # farther off, more is drawn as wide

    if (away := lamp.node.shows.away) is not None:
        return (*n, fold(add(r, mul(-1.0, gap_to(away.plane)))))
    if any(map(is_expr, n)):
        return row  # it turns, and lies along no wall
    for wall in {_plane_key(f): f.surface.plane for f in room.floors if not f.surface.is_level}.values():
        if wall.n @ n < 1 - 1e-6:
            continue
        gap, before = gap_to(wall), add(wall.r, mul(-1.0, r))
        if any(map(is_expr, (gap, before))):
            r = fold(X.where(abs(before) < gap, add(wall.r, mul(-1.0, gap)), r))
        elif abs(before) < gap:
            r = wall.r - gap
    return *n, r


def _stands_at(lamp: Lamp, sheets: dict, room: Room) -> tuple:
    """The plane that a picture stands in, as a row, as a room sees it."""
    if (away := lamp.node.shows.away) is not None:
        return away.plane.row
    if some := sheets.get(id(lamp)):
        mine = {id(f.node) for f in room.floors}
        return next((s for s in some if s.floor.node is room.frame.node), next((s for s in some if id(s.floor.node) in mine), some[0])).plane
    z = _value(lamp._front)
    if lamp.over is not None and (hung := lamp._front.node.__dict__.get("hung")) is not None:
        x, y = room.frame.seen(hung.at)
        z = lamp.over.ground.drawn(x, y)[2]
        if lamp.over.leans:
            z = add(z, mul(lamp.over.leans, add(room.frame.seen(lamp.node.shows.handle)[1], mul(-1.0, y))))
    return 0.0, 0.0, 1.0, fold(mul(-1.0, z))


# -- as the package is written -----------------------------------------------------------------------------------------------
def stand(compiler, nodes: list, floors: list[Floor], at: dict, shown: dict, after: dict) -> None:
    """Gives the paint of each of the lit `nodes` the light that comes to it from what is drawn. `floors`: those of them that are surfaces, also what a change
    as one shape draws in the place of one; `at`: the sheets
    that others stand in, by the nodes' ids, and `shown` those that pictures stand in, by their lamps'; `after`: by a node, what is drawn in its place later."""
    root = compiler.core.root
    there = _seen(root)
    floors = [f for f in floors if not _empty(f.node) and id(f.node) in there]
    landed = {id(f.node): f for f in floors if "light_of" in vars(f.node) and not _is_source(f.node)}
    room_of = _rooms(root, [f for f in floors if "light_of" not in vars(f.node)], there)
    rooms = list({id(r): r for r in room_of.values()}.values())
    spaces: dict = {}  # where nothing is lit on a ground
    pictures: dict = {}

    def in_space(space: Space) -> Room:
        key = tuple(np.round((space.eye.x, space.eye.y, space.eye.k, *space.up), 9))
        return spaces.setdefault(key, Room(root, [], space))

    copies = {}  # what a change as one shape draws in the place of a lit node, with that one: it is in the same room, and gives light by what holds it

    def room_in(node) -> Room | None:
        """The room of a surface that is drawn in the place of another: that one's, if it is on the same ground in the same layer, else one there."""
        layer, ground = depth._layer(node), node.lit.form.surface.ground
        fits = lambda r: r is not None and r.floors[0].surface.ground is ground and depth._layer(r.floors[0].node) is layer  # noqa: E731
        return first if fits(first := room_of.get(id(node.light_of))) else next(filter(fits, rooms), None)

    changed = [n for n in nodes if "light_of" in vars(n)]
    copies |= {id(n): n.light_of for n in changed}
    changed = [n for n in changed if isinstance(n.lit.form, OnSurface)]
    if first := [landed[id(n)] for n in changed if id(n) in landed and room_in(n) is None]:  # nothing was lit on its ground before
        room_of |= _rooms(root, first, there)
        rooms = list({id(r): r for r in room_of.values()}.values())
    painted = _painted_with(root) if changed else {}
    for node in changed:
        if id(node) in room_of or (room := room_in(node)) is None:
            continue
        room_of[id(node)] = room
        if id(node) not in there:
            continue
        if not _is_source(node):
            room.landed.append(node)
        elif carriers := _carriers(node, painted):
            its, by = room.within.setdefault(tuple(np.round(node.lit.form.surface.plane.row, 9)), ([], []))
            its.append(node)
            by += [n for n in carriers if not any(n is m for m in by)]
    for node in nodes:
        lit, paint, like = node.lit, _paint_of(node), copies.get(id(node), node)
        if paint is None or id(node) not in there or isinstance(lit.form, OnSurface) and id(node) not in room_of:
            continue
        lamps = tuple({id(lamp): lamp for lamp in lit.wide}.values())
        for lamp in lamps:
            if lamp._kind == "picture" and id(lamp) not in pictures:
                if id(lamp) in shown and lamp.said_far:
                    raise SceneInvalid(ONE_PLACE, lamp.node.site)
                pictures[id(lamp)] = _pictured(lamp, after, there)
                if not pictures[id(lamp)]:
                    warnings.warn(f"P.Lamp(picture=...): nothing is drawn of {lamp.picture!r}, so {_paint._named(node)} has no light of it. "
                                  "Put in it what shines", stacklevel=2)
        lamps = tuple(lamp for lamp in lamps if lamp._kind == "sky" or pictures[id(lamp)])
        layer = depth._layer(node)
        room = room_of.get(id(node)) or _room_of(node, at.get(id(like)), [r for r in rooms if depth._layer(r.floors[0].node) is layer])
        _in_one_layer(node, layer, lamps, pictures, room)
        if room is None:
            if not lamps:
                continue
            sheet = at.get(id(like))
            room = in_space(sheet.floor.space if sheet is not None else next((s for lamp in lamps if (s := _space_of(lamp, shown)) is not None), FLAT))
        if not lamps and (_gives_none(room) or id(node) in room_of and not room.closed and len(room.planes) == 1):
            continue
        paint.wide = _light(room, lamps, pictures, shown, after, there)
    for figure in {id(n.lit.figure): n.lit.figure for n in nodes if "light_gives" in n.__dict__}:
        some = [n for n in nodes if id(n.lit.figure) == figure]
        if not any(isinstance(n.lit.form, OnSurface) for n in some):
            why = "lies in the world, and gives no light to what stands there yet" if any(isinstance(n.lit.form, depth.OnPlane) for n in some) else "is lit on no ground"
            warnings.warn(f"set_light(gives=...): {_paint._named(some[0])} {why}: only what is lit on a painted ground gives light to a room, `form=P.Ground(-2.6, horizon=.9)`", stacklevel=2)


def _in_one_layer(node, layer, lamps: tuple, pictures: dict, room: Room | None) -> None:
    """Refuses the light of a picture or a sky where it would have to go through the world: it is worked out in one picture, whose layer is `layer`."""
    for lamp in lamps:
        what = "a sky" if lamp._kind == "sky" else "what a picture shines"
        if isinstance(node.lit.form, depth.OnPlane) or room is None and layer is not None and any(e.plane != "upright" for e in layer.world):
            raise SceneInvalid(f"{_paint._named(node)} lies on a plane of the world, and {what} lights only what is painted in one picture yet. Light it by lamps at a place or far "
                               "away, `P.Lamp(bulb)`, or paint the room as it is seen, `form=P.Ground(-2.6, horizon=.9)`, and give the whole of it one distance", node.site)
        if lamp._kind == "sky":
            continue
        its = {id(v): v for v in map(depth._layer, pictures[id(lamp)])}
        own = depth._layer(lamp.node)
        if any(v is not layer for v in its.values()) or own not in (None, layer):
            raise SceneInvalid(f"{_paint._named(node)} is lit by a picture that is at another distance in the world, `P.Lamp(picture=...)`, and such light goes only through one picture "
                               "yet: draw both in one group and give that the distance, or light it by a lamp that burns there, `P.Lamp(screen)`", node.site)


def _is_source(node) -> bool:
    """Whether it is drawn only as a picture that something else is painted with."""
    while node is not None and node.group_part != fb.Part.Source:
        node = node.parent
    return node is not None


def _gives_none(room: Room) -> bool:
    return all(not is_expr(g := gives_of(n)) and g == 0 for n in (*(f.node for f in room.floors), *room.landed, *(n for its, _ in room.within.values() for n in its)))


def _room_of(node, sheet: Sheet | None, rooms: list[Room]) -> Room | None:
    """The room of what is no surface: where it stands, or of those that a lamp of its own lights the one that has gone the same way as it, and in which it is."""
    if sheet is not None:
        if sheet.floor.node is not None and (stood := node.__dict__.get("stood")) is not None and sheet.floor.surface.ground is not stood.on.ground:
            return None  # on that one nothing is lit
        return next((r for r in rooms if any(f.node is sheet.floor.node for f in r.floors)), None)
    lit, goes = node.lit, maps_of(node)[2]
    mine = {id(lamp) for lamp in (*lit.lamps, *lit.wide)}
    of = [(k, r) for k, r in enumerate(rooms) if any(id(lamp) in mine for f in r.floors for lamp in (*f.node.lit.lamps, *f.node.lit.wide))]
    if len(of) < 2:
        return of[0][1] if of else None

    def far(v: tuple) -> tuple:
        k, room = v
        return (not any(f.node.lit.home is lit.home for f in room.floors), round(min(float(np.abs(np.subtract(f.goes, goes)).max()) for f in room.floors), 6), k)

    return min(of, key=far)[1]


def _light(room: Room, lamps: tuple, pictures: dict, shown: dict, after: dict, there: set) -> WideLight:
    """The light of a room and what shines there."""
    key = tuple(sorted(map(id, lamps)))
    if key in room.lights:
        return room.lights[key]
    numbers = _Numbers()
    factor = numbers.put(FACTOR)
    # What is painted with a picture of others gives as they do, and nothing by itself.
    gives = [WideGiver("surface", tuple(numbers.put(0.0 if any(n is c for c in carriers) else gives_of(n)) for n in nodes), tuple(nodes), sheet,
                       tuple(within), tuple(numbers.put(gives_of(n)) for n in within))
             for sheet, nodes, (within, carriers) in room.surfaces]
    for lamp in lamps:
        if lamp._kind == "sky":
            gives.append(_sky(lamp, room, numbers))
            continue
        eye = (_space_of(lamp, shown) or room.space).eye
        sheet = room.sheet(_stands(lamp, shown, room, eye), eye.rows)
        gives.append(WideGiver("picture", (numbers.put(mul(SHINES, _much(lamp))),), pictures[id(lamp)], sheet))
    light = room.lights[key] = WideLight(numbers, gives, _stoppers(room, after, there), factor=factor, closed=room.closed)
    room.group.add(light)
    return light


def _stoppers(room: Room, after: dict, there: set) -> list[WideStopper]:
    """What stands in the way: what throws its shadow on a surface, each part of it as clear as it is, and so what is drawn in its place `after` it."""
    if "stoppers" not in room.__dict__:
        room.stoppers, sheets = [], {}
        for f in (room.frame, *room.floors):
            for sheet in _paint_of(f.node).laid if f.node is not None else ():
                if f.node.lit.said.shades():
                    sheets.setdefault(sheet.thing.key, (sheet, f.node.lit.said.shadow))
        named = {id(n) for sheet, _ in sheets.values() for _, nodes in sheet.thing.parts for n in nodes}
        for sheet, shadow in sheets.values():
            for clear, nodes in sheet.thing.parts:
                nodes = tuple(n for n in _ever(nodes, after, named) if id(n) in there and _shows(n))
                if nodes:
                    much = _value(shadow)
                    room.stoppers.append(WideStopper(nodes, room.sheet(sheet.plane, sheet.floor.space.eye.rows, (much, 0.0, 0.0, 0.0 if clear is None else clear))))
    return room.stoppers
