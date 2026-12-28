"""Light between drawings that stand apart in the world (C2, docs/doperpowers/specs/2026-12-28-c2-plane-light.md): a floor that is laid under the
camera, those who stand on it, the wall behind them, a lamp among them.

A layer of the world is a plane there (`mobject/world.py`, `mobject/planes.py`), and the engine knows how any two of them lie. So nothing has to be
said here of where a thing is: what is lit takes a lamp as that stands for its plane, and what throws a shadow stands in its own, in which it is
drawn. That is one Form for a thing (`FormCaster.stands`), wherever its shadow falls, and nothing in it follows the camera or who walks.

What is said here is which drawings those are: a drawing that lies on a plane is level there (`lie`), a lamp that burns at a thing of the world is in
the world with it (`burn`), and what `casts=` names in other layers throws its shadow by its plane (`throw`)."""

from __future__ import annotations

import functools
from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import Form as FormNode
from palladion.core import FormLight, FormPiece
from palladion.core.scene import SceneInvalid
from palladion.ground import Eye
from palladion.ground import Surface as Level
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint

from . import Flat  # which is there by then
from .ground import CRISP, OnSurface, Shadow, Standing, Thing, _row, _sheet, _size, applied, begins_at, outlines, pictured

_THROUGH = ("cut the opening into the wall that stands there and have that throw its shadow, `floor.set_light(sun, casts=P.Difference(wall, window))`; what is of coloured "
            "glass in it says `.set(clear=.8)`")


#: How far into its ground the picture goes by which a thing that stands throws its shadow, of its softness there: that picture has an edge at least as soft as three of its
#: 1024 cells are wide, two of CRISP, and light would come in under the foot of a wall.
SINKS = 4.0


class OnPlane(Flat):
    """The form of what lies on a plane of the world: level there, seen by the camera or drawn as a painter saw it."""

    _lies = True

    def __init__(self, ground: Level | None = None):
        super().__init__()
        #: The ground it was said to be, `form=ground`.
        self.ground = ground

    def _on(self, node, place, body, k: int) -> FormNode:
        return FormNode([FormPiece("plane", (0, 1))], [(0.0, 0.0, 1.0, 0.0), (0.0, 0.0, 0.0, 0.0)])


def _layer(node):
    """The layer that holds a node; None for one that is flat."""
    while node is not None and not node.world:
        node = node.parent
    return node


def lie(nodes: list, compiler) -> None:
    """As a compile begins: what lies on a plane of the world is level there, unless its author said another form."""
    from palladion.mobject import planes, world

    laid, stands = {}, {}  # by the nodes: what lies there, and all that has a place in the world, by what gave it that
    if world.in_use():
        for h in world._handles(compiler):
            if vars(h).get("_stands") is None or not isinstance(h._stands, world.Standing):
                continue
            its = {id(m.node): h for m in h.get_family() if m.node is not None}
            stands |= its
            if (said := planes.of(h)) is not None and said.flat:
                laid |= its
    for node in nodes:
        lit, h = node.lit, laid.get(id(node))
        by = lit.form if isinstance(lit.form, OnPlane) else None
        if h is None:
            if by is not None:
                raise SceneInvalid(f"{_paint._named(node)} is lit as {_said(by.ground)}, and doesn't lie on it: lay it there, `floor.lay_on(ground)`, or say no form= for "
                                   "what stands", node.site)
            if type(lit.form) is Flat and not lit.stuffed and id(node) in stands and (planes.of(stands[id(node)]) is not None or any(
                    stands.get(id(m.node), stands[id(node)]) is not stands[id(node)] for some in lit.named for m in some)):
                node.lit = replace(lit, **_plain())
            continue
        if by is not None and not _is(h, by.ground):
            raise SceneInvalid(f"{_paint._named(node)} is lit as {_said(by.ground)}, and lies on another plane: leave form= out, and it is lit where it lies", node.site)
        if by is None and (lit.form is not None and (type(lit.form) is not Flat or is_expr(lit.form.height) or lit.form.height)):
            continue
        node.lit = replace(lit, form=by or OnPlane(), **({} if lit.stuffed else _plain()))


def _plain() -> dict:
    """The stuff of what is level in a space: marks are laid as we look at a picture, and would tear a soft shadow to blocks."""
    from . import _LAID

    return dict(stuff=_LAID, grain=0.0, brush=0.0, torn=0.0)


def _said(ground) -> str:
    from palladion.ground import Ground

    if not isinstance(ground, Ground):
        return repr(ground)
    return f"P.Ground({'below' if ground.ground.below > 0 else 'above'}={abs(ground.ground.below):g})"


def _is(h, ground: Level) -> bool:
    """Whether what lies there is as high as a ground."""
    from palladion.mobject import planes

    from palladion.ground import Ground

    said = planes.of(planes._root(h))
    if not isinstance(ground, Ground):
        return said.surface is ground
    return said.height is not None and abs(said.height + ground.ground.below) < 1e-9


# -- once the layers are written ----------------------------------------------------------------------------------------------
class _Way:
    """How the layers of a compile lie, by their nodes (`world.place`)."""

    def __init__(self, compiler):
        self.by = compiler.__dict__.get("_world_layers", {})
        self.compiler = compiler
        self._planes = None

    @property
    def planes(self):
        from palladion.mobject import planes

        if self._planes is None:
            self._planes = planes.Planes(self.compiler.s)
        return self._planes

    def grounded(self, layer) -> bool:
        """Whether it lies on a plane, is turned as one or stands on a ground of the world, so that it has a place there."""
        from palladion.mobject import planes

        x = self.by.get(id(layer))
        return x is not None and planes.of(x.handle) is not None

    def lies(self, layer) -> bool:
        """Whether it lies flat, as a floor and a table do."""
        from palladion.mobject import planes

        x = self.by.get(id(layer))
        return x is not None and (said := planes.of(x.handle)) is not None and said.flat

    def leans(self, layer) -> bool:
        return layer is not None and any(e.plane != "upright" for e in layer.world)

    def unit(self, layer) -> float:
        """How long a length of its layout is in the world as the film begins."""
        from palladion.rig.reads import as_it_begins

        x, eye = self.by[id(layer)], self.planes.eye
        if x.laid is not None and x.laid.shift is not None:
            return 1 / x.laid.size
        if x.laid is not None and x.laid.lies:
            far = self.planes.flat(x.handle).meets(eye, x.laid.anchor)
            return 1 / eye.size(far) if far is not None else 1.0
        d = layer.base("distance")
        d = as_it_begins(d) if is_expr(d) else float(d)
        return 1 / eye.size(d) if d > eye.on else 1.0


def _named(lit) -> list[tuple]:
    """What `casts=` names, the shapes of each in the layer that holds them: (layer, shapes)."""
    out = []
    for shapes in lit.named:
        some: dict = {}
        for m in shapes:
            layer = _layer(m.node)
            some.setdefault(id(layer), (layer, []))[1].append(m)
        out += [(layer, tuple(them)) for layer, them in some.values()]
    return out


def throwers(compiler) -> set:
    """The ids of all that `casts=` names in the film."""
    from . import _under

    if (known := compiler.__dict__.get("_throwers")) is None:
        lit = (n.__dict__.get("lit") for n in _under(compiler.core.root))
        known = compiler.__dict__["_throwers"] = {id(m.node) for one in lit if one is not None for shapes in one.named for m in shapes}
    return known


def apart(way: _Way, node) -> list[tuple]:
    """Those of them that stand in another layer of the world than what is lit."""
    mine, out = _layer(node), []
    for layer, shapes in _named(node.lit):
        if layer is mine:
            continue
        if layer is not None and mine is not None:
            out.append((layer, shapes))
        elif way.leans(layer or mine) or way.grounded(layer or mine):
            flat, there = (shapes[0].node, node) if layer is None else (node, shapes[0].node)
            raise SceneInvalid(f"casts=: {_paint._named(shapes[0].node)} throws its shadow on {_paint._named(node)}, and {_paint._named(flat)} is flat while {_paint._named(there)} is in the "
                               "world: give it its place there too, `x.stand_on(ground, at=(3, 12))` or `x.at_distance(12)`", node.site)
    return out


def burns_in(lamp):
    """The layer that a lamp stands in, or what it burns at; None for one that is flat."""
    if (own := lamp.node.__dict__.get("in_world") or _layer(lamp.node)) is not None:
        return own
    layers = list(_bulbs(lamp).values())
    return layers[0] if len(layers) == 1 else None


def _bulbs(lamp) -> dict:
    """The layers of what a lamp burns at, by their ids; None is that of what is flat."""
    at = next(iter(lamp._stands_at.them), None)
    return {} if at is None else {id(v): v for m in at.get_family() if m.node is not None for v in (_layer(m.node),)}


def burn(compiler) -> None:
    """Once every layer is written: puts each lamp that burns at something of the world where that is, if it lights what lies there, what stands in
    another layer or what one throws its shadow on."""
    if (lit := compiler.__dict__.get("_lit")) is None:
        return
    for lamp in (lamp for node in lit[0] for lamp in node.lit.lamps):
        lamp.node.__dict__["in_world"] = None
    if not compiler.__dict__.get("_world_layers"):
        return
    way, lamps = _Way(compiler), {}
    for node in lit[0]:
        mine = _layer(node)
        needs, painted = way.leans(mine) or bool(apart(way, node)), isinstance(node.lit.form, OnSurface)
        for lamp in node.lit.lamps:
            had = lamps.setdefault(id(lamp), [lamp, None, True])
            its = [mine] if lamp.far else [_layer(lamp.node)] if _layer(lamp.node) is not None else list(_bulbs(lamp).values())
            there = len(its) == 1 and None not in (mine, its[0]) and its[0] is not mine and not painted
            had[1] = had[1] or (needs or there) and node
            had[2] = had[2] and painted
    for lamp, needs, painted in lamps.values():
        if lamp.far or painted:  # a painted room has a space of its own
            continue
        if lamp.over is not None and needs:
            raise SceneInvalid("front=ground.under(...) says where a lamp is in a painted room, and this one lights what lies in the world: stand it there, "
                               "`lamp.stand_on(ground, at=(3, 12), above=2.4)`", lamp.node.site)
        own = _layer(lamp.node)
        if own is None:
            layers = _bulbs(lamp)
            layer = next(iter(layers.values())) if len(layers) == 1 else None
            if layer is None or not (needs or way.grounded(layer)):
                if needs:
                    raise SceneInvalid(f"a lamp lights {_paint._named(needs)}, which is in the world, and has no place there: `lamp.stand_on(ground, at=(3, 12), above=2.4)`, "
                                       "`lamp.at_distance(12)`, or have it burn at something that has one, `P.Lamp(bulb)`", lamp.node.site)
                continue
            node = lamp.node
            node.world, node.world_choice = layer.world, layer.read("world_choice") if layer.clips("world_choice") else layer.base("world_choice")
            node.distance = layer.read("distance") if layer.clips("distance") else layer.base("distance")
            node.plane_turn = tuple(layer.read("plane_turn", k) for k in range(4)) if layer.clips("plane_turn") else layer.base("plane_turn")
            x = way.by[id(layer)]
            if x.laid is not None and x.laid.shift is not None:
                lamp._lamp.scale = (x.laid.size, x.laid.size, 1.0)
            lamp.node.__dict__["in_world"] = layer
        elif needs or way.grounded(own):
            lamp.node.__dict__["in_world"] = own


def front(lamp):
    """How far before the picture a lamp is, in its layer: just where it burns unless its author said how far, for one that has a place in the world."""
    if lamp.node.__dict__.get("in_world") is None:
        return lamp.front.value
    said = lamp._front_said or lamp._front.node.clips() or is_expr(b := lamp._front.node.base("value")[0]) or b != 1.5
    size = lamp._lamp.base("scale")[0]
    return lamp.front.value * size if said else 0.0


def settle(core, nodes: list, compiler) -> None:
    """Gives what lies as a painter saw it its plane, and has what `casts=` names in other layers take the lamps from what they shine on."""
    if not compiler.__dict__.get("_world_layers"):
        return
    way = _Way(compiler)
    for node in nodes:
        if isinstance(node.lit.form, OnPlane) and (layer := _layer(node)) is not None:
            _stays(layer, node, node)
            if layer.world[0].plane == "as_seen":
                _as_painted(way, node, layer)
    some = [(node, them) for node in nodes if node.lit.said.shades() and (them := apart(way, node))]
    for node, them in some:
        for layer, shapes in ((_layer(node), None), *them):
            _stays(layer, shapes[0].node if shapes else node, node)
    across = {id(node) for node, _ in some}
    for node in nodes:
        if way.leans(layer := _layer(node)) or id(node) in across or layer is not None and way.grounded(layer):
            for lamp in node.lit.lamps:
                if lamp._screens:
                    raise SceneInvalid(f"what a lamp shines {lamp._screens[0].word} is drawn in the picture, and {_paint._named(node)} is lit as it stands in the world: {_THROUGH}", lamp.node.site)
    if not some:
        return
    from palladion.rig.reads import beginning

    from . import _begun, _limbs, _outlined, _seen

    there, things = _seen(core.root), {}
    with beginning() as number:
        for node, them in some:
            for layer, shapes in them:
                if (key := tuple(id(m.node) for m in shapes)) not in things:
                    things[key] = _Thrower(way, core, layer, shapes, there, number, functools.partial(pictured, _outlined), functools.partial(_limbs, core))
    for node, them in some:
        _take(core, way, node, [things[tuple(id(m.node) for m in shapes)] for _, shapes in them], _begun)


def _moves(node) -> bool:
    """Whether its place, its turn or its size changes in the film."""
    of = lambda v: v if isinstance(v, tuple) else (v,)  # noqa: E731
    return any(node.clips(name) or any(is_expr(fold(v)) for v in of(node.base(name))) for name in ("translation", "rotation", "angle", "scale", "skew"))


def _stays(layer, which, node) -> None:
    """Light between layers goes by one plane of each for the whole film: refuses what is flat for a time, or painted on several."""
    ways = {(e.stands, e.plane) for e in layer.world}
    if len(ways) > 1 or len(layer.world) > 1 and layer.world[0].plane == "as_seen":
        raise SceneInvalid(f"{_paint._named(which)} doesn't stay in the world as it is there first, and the light on {_paint._named(node)} goes by where it is for the whole film: let it go "
                           "by `P.FadeOut(...)` and not `at_distance(None)`, or light a copy that is there for the other time", node.site)


class _Thrower:
    """What throws its shadow out of its layer: its pictures and limbs (`ground.Shadow`), and the Forms of its plane, one for each lamp and part."""

    def __init__(self, way: _Way, core, layer, shapes: tuple, there: set, number, drawn, limbs):
        from . import _lies_of

        self.way, self.layer = way, layer
        points = [p for _, p in outlines(shapes, number)]
        self.points = np.vstack(points) if points else np.zeros((1, 2))
        self.standing = Standing(Thing(shapes, self.points, _lies_of(shapes)), number)
        self.shadow = Shadow(core.root, self.standing, there, drawn, limbs) if points else None
        self.forms: dict = {}

    def sheet(self, lamp, k: int, much, clear) -> FormNode:
        """The plane that it stands in, with where its places are drawn there: itself."""
        if (key := (id(lamp), k, id(much) if is_expr(much) else much)) not in self.forms:
            inner = _paint._inverse(begins_at(self.layer))
            crisp = CRISP * self.standing.size * _size(inner)
            numbers = much, crisp, lamp.spreads_there, 0.0 if clear is None else clear
            if self.layer.world[0].plane == "as_seen":
                row, painter = _painted(self.way, self.layer)
                self.forms[key] = _sheet(self.layer, inner, row, painter.rows, numbers)
            else:  # whatever moves the layer's own drawing leaves this as it is
                row = (0.0, 1.0, 0.0, 0.0) if self.way.lies(self.layer) else self._sunk(inner, SINKS * crisp)
                self.layer.add(form := FormNode([FormPiece("plane", (0, 1))], [(0.0, 0.0, 1.0, 0.0), (1.0, 0.0, 0.0, 0.0), row, (0.0, 0.0, 0.0, 1.0), numbers]))
                self.forms[key] = form
        return self.forms[key]

    def _sunk(self, inner, by: float) -> tuple:
        """The row that says where a height of it is drawn: its lowest place goes so far into the ground, and its highest stays."""
        high = np.array([applied(inner, *p)[1] for p in self.points], float)
        low, tall = high.min(), np.ptp(high)
        by = min(by, .1 * tall)
        return (0.0, float(1 - by / tall), 0.0, float(by + low * by / tall)) if tall > 0 else (0.0, 1.0, 0.0, 0.0)


def _take(core, way: _Way, node, throwers: list, begun) -> None:
    """Has what is lit take its lamps from what stands in other layers."""
    from . import _RAMP, _top

    lit, paint = node.lit, node.fill_paint.node
    if isinstance(lit.form, OnSurface):
        raise SceneInvalid(f"{_paint._named(node)} is lit on a ground as it is painted, by its painter's eye, and what `casts=` names stands in another layer: light doesn't go "
                           "between the two. Give the painted floor its own place, `floor.at_distance(below=1.6)`, without form=, or draw both in one group and give that the distance", node.site)
    own, shadow, lamps, casters = bool(paint.casters), lit.said.shadow.value, lit.lamps, []
    if not lamps:
        raise SceneInvalid(f"casts=: {_paint._named(node)} is lit by a sky or a picture alone, and what stands in another layer of the world takes nothing from that yet: give it a lamp "
                           "at a place or far away too, `P.Lamp(direction=(.3, .8, .4))`, or draw both in one group and give that the distance", node.site)
    for t in throwers:
        if t.shadow is None or not t.shadow.parts:
            continue
        forms = {(id(lamp), k): t.sheet(lamp, k, 1.0 if clear is None and not own else shadow, clear) for lamp in lamps for k, clear, _ in t.shadow.parts}
        new = t.shadow.on(_Forms(forms), lamps, lambda lamp: _most(lamp, begun))
        # What else is drawn with it has a reach and a softness of its own, which its limbs would take.
        casters += [replace(c, shadow=False) for c in new if c.picture is not None] if own else new
    if not casters:
        return
    if not own:
        if type(lit.form) is Flat:
            _level(paint, node)
        size = way.unit(_layer(node)) * _size(begins_at(node))
        big = max(t.standing.size * way.unit(t.layer) for t in throwers) / max(size, 1e-9)
        paint.shadow = (0.0, _RAMP * CRISP * big, 0.0, _RAMP * max(_most(lamp, begun) for lamp in lamps))
        for light in (c for c in paint.children if isinstance(c, FormLight)):
            light.shadowed = shadow
    if _top(lit.said.shadow.node) is not core.root:
        core.root.add(lit.said.shadow.node)
    paint.casters = (*paint.casters, *casters)


def _most(lamp, begun) -> float:
    """The most that the edge of its shadow gains for each unit it comes, in the film."""
    return lamp.spreads_most(begun) if is_expr(lamp.spreads_there) else float(lamp.spreads_there)


class _Forms:
    def __init__(self, forms: dict):
        self.forms = forms


def _replaced(node, paint, form: FormNode) -> None:
    node.children.remove(paint.form)
    paint.form.parent = None
    node.add(form)
    paint.form = form


def _level(paint, node) -> None:
    """A wall as the plane it is, on which a shadow is looked for at every place."""
    high = node.lit.form.height * _size(_paint._inverse(node.lit.now(node)))
    _replaced(node, paint, FormNode([FormPiece("plane", (0, 1))], [(0.0, 0.0, 1.0, -high), (0.0, 0.0, 0.0, 0.0)]))


def _painted(way: _Way, layer) -> tuple[np.ndarray, Eye]:
    """What was painted as a painter saw it: the plane that it lies on and who saw it, in the layout and over the card there that the engine has for it, which faces the
    camera as far away as its layer's anchor (world_layers.h laid_plane)."""
    x, eye = way.by[id(layer)], way.planes.eye
    flat = way.planes.flat(x.handle)
    far = flat.meets(eye, x.laid.anchor)
    unit = 1 / eye.size(far)
    n = np.cross(flat.u, flat.v)
    row = np.array([unit * n[0], unit * n[1], -unit * n[2], n @ (np.array([*(eye.middle - unit * eye.horizon), far]) - flat.at)])
    painter = Eye(*map(float, eye.horizon), unit / (far - eye.on))
    row = row / np.linalg.norm(row[:3])
    return (row if row @ (painter.x, painter.y, 1 / painter.k, 1) > 0 else -row), painter


def _as_painted(way: _Way, node, layer) -> None:
    """Has what is lit lie on that plane."""
    up = node
    while up is not None:
        if _moves(up):
            raise SceneInvalid(f"{_paint._named(node)} moves in a painting that lies in the world as it was painted, and its light goes by where it was drawn: draw it from above, "
                               "`x.lay_flat(below=1.6)`, and it may move", node.site)
        up = None if up is layer else up.parent
    row, painter = _painted(way, layer)
    inner = _paint._inverse(begins_at(node))
    row = np.asarray(_row(inner, row), float)
    _replaced(node, node.fill_paint.node, FormNode([FormPiece("plane", (0, 1))], [
        tuple(map(float, row / np.linalg.norm(row[:3]))), (*map(float, applied(inner, painter.x, painter.y)), painter.k / _size(inner), 0.0)]))
