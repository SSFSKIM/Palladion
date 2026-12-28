"""A lamp that is added to a drawn world lights all that stands there (C4, docs/doperpowers/specs/2026-12-28-c4-light-in-drawn-worlds-design.md).

`scene.add(lamp)` is on the scene, and `fox.set_light(lamp)` on the fox alone. What the package has of the first is one record
(Composition.world_light): the lamps' FormLamps, each a layer of the world or in one, and the light that is there without them; and of each layer
who lights it and whether as a surface or as the picture of something round (Node.lit), with an answer of its own for what in it is lit otherwise. No
drawing changes for it, and the engine multiplies the light in as it lays the layers down.

What is flat, a title, is no part of the world and is not lit. What has a light of its own keeps that, and what is `unlit` its colours."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import FormLamp, lighting
from palladion.core import nodes as N
from palladion.core import timing as T
from palladion.core.scene import SceneInvalid
from palladion.mobject.values import is_expr
from palladion.paint import node as _paint

from . import Flat, Form, depth
from .lamp import SPREADS_THERE

#: How much light there is where no lamp comes, of a drawing's own colours, unless `P.Scene(fill_light=)` says it.
FILL = .3
#: How large a lamp is that is made at a place and not at a drawing, in the world's units.
BULB = .05
_PLACE = "`lamp.stand_on(ground, at=(3, 12), above=2.4)`, `lamp.at_distance(12)`, or have it burn at something that has one, `P.Lamp(bulb)`"


def shine(compiler) -> None:
    """Once every layer is written: has the lamps that are on the scene light those of its world."""
    from .lamp import PANEL, _lamps

    order = lighting.preorder(compiler.core.root)
    shone = {id(lamp) for lamp in _shine(compiler, order)}
    lamps = {id(x): x for x in _lamps(n for n, _ in order)}
    for n, _ in order:
        if (lit := n.__dict__.get("lit")) is not None:
            lamps |= {id(x): x for x in lit.lamps}
    for lamp in lamps.values():
        if lamp._kind == "near" and id(lamp) not in shone and (word := next((w for w in ("only", "exclude", "casts_shadows", "diffuse", "radius") if lamp.__dict__.get("_" + w) is not None), None)):
            raise SceneInvalid(f"{word}= is of a lamp that lights a whole scene, and this one lights the drawings it is given to, `fox.set_light(lamp)`. In a drawn world add it, "
                               f"`scene.add(lamp)`, and give it a place there, {_PLACE}; for solids, {PANEL}", lamp.node.site)


def _shine(compiler, order: list) -> list:
    from .lamp import _lamps

    core = compiler.core
    core.world_light = None
    if not compiler.__dict__.get("_world_layers"):
        return []
    kept_off = compiler.__dict__.get("_for_drawings", ())
    lamps = [x for x in _lamps(n for n, _ in order) if id(x.node) not in kept_off]
    if not lamps or lighting.first_lit(order) is not None:  # solids have their own lamps, and drawings among them wait (`C12-cards`)
        return []
    given = {id(x) for n, _ in order if n.__dict__.get("lit") is not None for x in (*n.lit.lamps, *n.lit.wide)}
    way, there = depth._Way(compiler), []
    for lamp in lamps:
        if id(lamp) in given and not _added(lamp.node, core.root):
            continue
        if lamp.wide or lamp._kind == "panel":
            if id(lamp) in given:
                continue
            raise SceneInvalid({"picture": "a lamp that is a picture lights the drawings it is given to, `fox.set_light(lamp)`, and no whole world yet: stand a lamp there beside it, `P.Lamp(screen)`",
                                "sky": "a sky lights the drawings it is given to, `fox.set_light(lamp)`. What a drawn world has from all round is `P.Scene(fill_light=.4)`"}.get(
                                    lamp._kind, "a panel lights solids. In a drawn world a lamp is at a place, `P.Lamp(bulb)`, or far away, `P.Lamp(direction=(-.8, .5, .3))`"), lamp.node.site)
        if lamp._screens:
            if id(lamp) in given:
                continue
            raise SceneInvalid(f"what a lamp shines {lamp._screens[0].word} is drawn in the picture, and this one lights a world: {depth._THROUGH}", lamp.node.site)
        if lamp.far:
            _above_all(lamp)
        else:
            if id(lamp) in given and depth._layer(lamp.node) is None and not any(v is not None for v in depth._bulbs(lamp).values()):
                continue  # it is nowhere in the world, and lights in the picture what it is given to
            if lamp.over is not None:
                raise SceneInvalid(f"front=ground.under(...) says where a lamp is in a painted room, and this one lights what stands in the world: stand it there, {_PLACE}", lamp.node.site)
            if id(lamp) not in given:
                lamp.node.__dict__["in_world"] = None
            if lamp.node.__dict__.get("in_world") is None:
                depth.into(way, lamp, "what stands in the world")
        there.append(lamp)
    if not there:
        return []
    if len(there) > 32:
        raise SceneInvalid(f"{len(there)} lamps on a drawn world, which has 32 at most: give those that light one thing to it alone, `fox.set_light(lamp)`", there[32].node.site)
    for lamp in there:
        _burn(way, lamp, id(lamp) in given)
    fill = FormLamp(key="palladion.world_fill")
    # As light: the strength goes on a lamp's colour once that is linear.
    fill.fill_color, fill.gain = core.fill_color or (1.0, 1.0, 1.0), FILL if core.fill_light is None else core.fill_light
    core.root.add(fill)
    core.world_light = tuple(lamp._lamp for lamp in there), fill, tuple(lamp._casts_shadows is not False for lamp in there)
    said = _said(way)
    for x in way.by.values():
        _light(x, said, there)
    return there


def _added(node, root) -> bool:
    """Whether a lamp was added to the scene itself. One in a group with what it is given to is there to go with that, and lights it alone."""
    while (up := node.parent) is not None and up is not root and len(up.children) == 1:
        node = up
    return up is root


def _above_all(lamp) -> None:
    """One far away stands nowhere, and its direction is as the first picture has it: that of a layer that nothing else is in."""
    node = lamp.node
    if depth._layer(node) is None:
        node.world, node.world_choice, node.distance = (N.WorldLayer(T.SCENE_START, "world", False, False),), 1.0, 1.0


def _burn(way, lamp, given: bool) -> None:
    from . import _middle
    from . import _now as colour
    from .lamp import _now

    lamp._lamp.fill_color = colour(lamp.node)
    if lamp.__dict__.get("_diffuse") is not None and not given:
        lamp._lamp.gain = lamp._shown(_now(lamp._strength) * _now(lamp._diffuse))
    lamp._lamp.radius = _wide(lamp)
    if lamp.far:
        return
    if not given:
        lamp._lamp.translation = (*(_middle(lamp) or lamp._lamp.base("translation")[:2]), depth.front(lamp))
    reach = lamp._reach.node
    if not reach.clips("value") and not is_expr(b := reach.base("value")[0]) and b == 0 and not given:
        lamp._lamp.reach = _to_the_middle(way, lamp)


def _wide(lamp):
    """How large it is, for the softness of its shadows: its radius in its own units, or of one far away the tangent of half the angle that it is wide. By its `radius=`,
    its `soft=`, which says how much wider an edge gets for each unit it comes, or the drawing that it burns at."""
    if lamp.far:
        return lamp._soft.value * .5 if lamp._soft is not None else math.tan(lamp._angular_size / 2) if lamp._angular_size is not None else SPREADS_THERE / 2
    if lamp.__dict__.get("_radius") is not None:
        return lamp._radius.value
    if lamp._soft is not None:
        return lamp._soft.value * .5
    at = next(iter(lamp._stands_at.them), None)
    if at is None:
        return BULB
    from palladion.rig.reads import as_it_begins

    wide, high = (float(as_it_begins(v)) if is_expr(v) else float(v) for v in (at.width, at.height))
    return .5 * math.sqrt(max(wide * high, 1e-6))


def _to_the_middle(way, lamp) -> float:
    """How far a lamp is from the middle of what the camera first sees, in its own units: there its light is half as strong as beside it."""
    from palladion.rig.reads import as_it_begins

    layer, eye = lamp.node.__dict__["in_world"], way.planes.eye
    number = lambda v: float(as_it_begins(v)) if is_expr(v) else float(v)  # noqa: E731
    far = lambda x: number(x.node.base("distance"))  # noqa: E731
    stand = sorted(d for x in way.by.values() if x.node is not layer and not way.leans(x.node) and x.nodes and (d := far(x)) > eye.on)
    own = way.by[id(layer)]
    d = far(own)
    at = np.array([number(v) for v in tuple(lamp.get_center())[:2]])
    if own.laid is not None and own.laid.shift is not None:  # drawn in true size round its foot
        at = at * own.laid.size + np.array(own.laid.shift)
    middle = eye.place(eye.middle, stand[len(stand) // 2]) if stand else eye.place(eye.middle, d * 1.5)
    away = float(np.linalg.norm(eye.place(at, d) - middle))
    return max(away, 1e-3) / (way.unit(layer) * float(lamp._lamp.base("scale")[0]))


# -- who is lit, and as what ------------------------------------------------------------------------------------------------
def _said(way) -> dict:
    """What authors said of things in the world, by their nodes: `("unlit",)`, or `("form", whether that is flat)`. What is said of a part goes before what is said of the whole."""
    from palladion.mobject.membership import everything

    out: dict = {}
    for h in everything([x.handle for x in way.by.values()]):
        d = h.__dict__
        words = {}
        if d.get("_shows_itself"):
            words["unlit"] = True
        if isinstance(form := d.get("form"), Form):
            words["body"] = not isinstance(form, Flat)
        if words:
            for m in h.get_family():
                if m.node is not None:
                    out[id(m.node)] = {**out.get(id(m.node), {}), **words}
    return out


def _light(x, said: dict, lamps: list) -> None:
    """Writes who lights a layer, and what in it is lit otherwise."""
    from palladion.mobject import planes

    top = x.node
    if top is None or any(top is lamp.node for lamp in lamps):
        return
    # A wall is never guessed from an outline: what was laid down on a plane is one, and all else a picture of something round, a door that turns too.
    plane = planes.of(x.handle)
    body = plane is None or not plane.flat
    only = [None if lamp._only is None else {id(n) for n in lamp._only.nodes()} for lamp in lamps]
    without = [() if lamp._exclude is None else {id(n) for n in lamp._exclude.nodes()} for lamp in lamps]

    def of(n, up) -> tuple:
        """How a node is lit in what is lit as `up`: a bit for each lamp, whether round, and whether not at all."""
        by, body, unlit = up
        by = tuple((lit or o is not None and id(n) in o) and id(n) not in w for lit, o, w in zip(by, only, without, strict=True))
        words = said.get(id(n), {})
        return by, words.get("body", body), unlit or words.get("unlit", False) or n.__dict__.get("lit") is not None

    begins = tuple(o is None for o in only), body, False
    now = of(top, begins)
    if top not in x.nodes and len(alike := {of(n, now) for n in x.nodes}) == 1:  # a group that the compile put round it
        now, = alike
    stack = [(top, now)]
    _write(top, now)
    while stack:
        n, up = stack.pop()
        for c in n.children:
            its = of(c, up)
            if its != up:
                _write(c, its)
            stack.append((c, its))


def _write(n, how: tuple) -> None:
    by, body, unlit = how
    n.world_lit = N.WorldLit(unlit=True) if unlit else N.WorldLit(tuple(k for k, lit in enumerate(by) if lit), body)
