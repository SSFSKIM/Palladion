"""Things that fall, slide, stack and roll by themselves: `P.Loose`.

An author says which things are loose, what they are made of and what stands in their way; the engine works out where each is at every
moment. Metres, kilograms and seconds."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import Node, Surface, bakes
from palladion.core import Group as GroupNode
from palladion.mobject import at_line
from palladion.mobject.collection import Group
from palladion.mobject.frame import quaternion_matrix
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.mobject.values import is_expr

from .cloth import Cloth, _nodes
from .copies import Copies
from .solids import _refuse

# Kilograms a cubic metre; how it grips, 0 to 1 and more; how much of its speed a knock gives back; and by how many metres a push
# may pass beside the middle of one that rolls before it goes on: what brings a marble to rest.
KINDS = {
    "wood": (650, .45, .3, 5e-4), "oak": (750, .45, .35, 4e-4), "cardboard": (120, .5, .15, 1e-3), "paper": (700, .45, .1, 1e-3),
    "stone": (2600, .6, .25, 6e-4), "brick": (1800, .65, .2, 8e-4), "concrete": (2400, .65, .2, 8e-4), "clay": (1900, .6, .15, 8e-4),
    "glass": (2500, .35, .5, 2e-4), "porcelain": (2400, .35, .4, 2e-4), "ice": (917, .06, .3, 1e-4),
    "steel": (7850, .4, .55, 1e-4), "brass": (8500, .38, .45, 1e-4), "gold": (19300, .4, .25, 2e-4), "aluminium": (2700, .42, .45, 1e-4),
    "plastic": (1050, .35, .5, 3e-4), "rubber": (1100, .9, .75, 2e-3), "cork": (240, .55, .5, 1.5e-3), "foam": (60, .7, .3, 3e-3),
}


class _Whole(Owner):
    """Several solids that hold together, as one thing."""


class _Hold(Mobject):
    """What holds one loose thing, until it is let go."""

    def __init__(self, thing: Mobject):
        super().__init__(bakes.Pin(np.zeros(0, np.uint32), None, type_name="Hold"))
        self.thing = thing

    def _held_with(self) -> list:
        return [self.thing]  # the film has it as soon as it has the thing

    @property
    def strength(self):
        return self._get_number("strength")

    @strength.setter
    def strength(self, value) -> None:
        self._set_number("strength", value)


class Loose(Group):
    """Things that fall, slide, stack, roll and knock each other over by themselves: `P.Loose(blocks, touches=table, kind="oak")`.

    `things` are solids, meshes and models, one, a list or a group of them, each loose by itself; `together` names groups of them that hold together
    as one, `together=hammer`. They meet each other in any case. `touches` is what else they meet, which only the scene moves: solids, meshes and
    groups, seen or hidden. Nothing else stops them: a floor that isn't named lets them fall.

    From this line of the script on they are loose: whatever was played before, they stand where that left them. What is `held` stays in the hand of the
    script until `loose.release(thing)`, and goes on from there as fast as it was moved: animate a throw, and let go. What is held pushes the others.

    `kind` is what they are made of, which says how heavy they are, how they grip and how they bounce: wood, oak, cardboard, paper, stone,
    brick, concrete, clay, glass, porcelain, ice, steel, brass, gold, aluminium, plastic, rubber, cork or foam; or a dict by thing, `kind={ball: "steel"}`, in which
    also what they touch may stand. `mass` is the kilograms of each, else its size says them; `bounce`, 0 to 1, and `friction` say other than the
    kind. `velocity=(3, 0, 1)`, metres a second, and `spin=(0, 0, 6)`, radians a second about that direction, are how it goes as it is let go. Each of these
    may be a dict by thing.

    While a thing is loose nothing else moves it, but it is coloured, lit and faded as before, and what follows it follows: `scene.camera.look_at=ball`."""

    def __init__(self, *things, touches=None, held=None, together=None, kind="wood", mass=None, bounce=None, friction=None, velocity=None, spin=None):
        bakes.made = True
        whole = _groups(together)
        members = _members(things, whole)
        if not members:
            _refuse("P.Loose(things): solids, meshes and models, one, a list or a group of them")
        made = {id(g): _made_whole(g) for g in whole}
        named = {id(m): made.get(id(m), m) for m in members}  # a dict may name a thing by the group that it was
        members = [named[id(m)] for m in members]
        super().__init__(*members)
        around = _nodes(touches) or []
        if not all(isinstance(t, Node) for t in around):
            _refuse(f"P.Loose(touches={touches!r}): solids and meshes of the scene, one or a list")
        stuffs = {}
        if isinstance(kind, dict):
            for thing, stuff in kind.items():
                for t in _members([thing], whole):
                    stuffs[id(named.get(id(t), t).node)] = _stuff(stuff)
            kind = "wood"
        plain = _stuff(kind)
        self._run = bakes.Loose(tuple(around), {k: (s[1], s[2]) for k, s in stuffs.items()}, named=self)
        self._holds: dict[int, _Hold] = {}

        keep = _members(held, whole) if held is not None else []
        keep = [named.get(id(m), m) for m in keep]
        if odd := [m for m in keep if not any(m is t for t in members)]:
            _refuse(f"P.Loose(held={odd[0]!r}): that is none of its things")

        def of(given, name: str, m: Mobject, take):
            if isinstance(given, dict):
                given = next((v for k, v in given.items() if named.get(id(k), k) is m), None)
            return None if given is None else take(given, name)

        for m in members:
            _may_be_loose(m)
            density, grips, springs, rolls = stuffs.get(id(m.node), plain)
            said, back = of(friction, "friction", m, _number), of(bounce, "bounce", m, _share)
            fast, turns = of(velocity, "velocity", m, _way), of(spin, "spin", m, _way)
            goes = None if fast is None and turns is None else (*(fast or (0., 0., 0.)), *(turns or (0., 0., 0.)))
            m.node.loose = bakes.Thing(self._run, density, grips if said is None else said, springs if back is None else back, rolls, of(mass, "mass", m, _weight), goes, _middle(m))
        state = at_line.script()
        later = state is not None and any(state.holds(m) is not None for m in members)
        for m in members:
            if later or any(m is k for k in keep):
                hold = self._holds[id(m)] = _Hold(m)
                hold.strength = 1
                m.node.loose.pin = hold.node
        if later and (now := [m for m in members if not any(m is k for k in keep)]):
            self.release(*now)

    def release(self, *things) -> Loose:
        """Lets go, from this line of the story on, of these or of all that is held. What was being moved goes on as fast."""
        for m in _members(things, []) if things else [m for m in self._things() if id(m) in self._holds]:
            if (hold := self._holds.get(id(m))) is None:
                _refuse(f"Loose.release({m!r}): it isn't held. Name it in held= where the things are made loose")
            if not at_line.plays(hold, lambda hold=hold: hold.animate(run_time=0).set(strength=0)):
                hold.strength = 0
        return self

    release.plain_read = True

    def _things(self) -> list:
        return [m for m in self._submobjects if m.node is not None and m.node.__dict__.get("loose") is not None]


def _groups(together) -> list:
    if together is None:
        return []
    groups = list(together) if isinstance(together, (list, tuple)) else [together]
    for g in groups:
        if not isinstance(g, Mobject) or g.node is not None or not g.submobjects:
            _refuse(f"P.Loose(together={g!r}): a P.Group of solids that hold together, or a list of these")
    return groups


def _members(things, whole: list) -> list:
    """Each thing by itself: a group is its members, unless it holds together."""
    out = []
    for t in things if isinstance(things, (list, tuple)) else [things]:
        if isinstance(t, (list, tuple)) or isinstance(t, Mobject) and t.node is None and not any(t is g for g in whole):
            out += _members(list(t) if isinstance(t, (list, tuple)) else t.submobjects, whole)
        elif isinstance(t, Mobject):
            out.append(t)
        else:
            _refuse(f"P.Loose({t!r}): solids, meshes and models of the scene")
    return list({id(m): m for m in out}.values())


def _made_whole(group: Mobject) -> _Whole:
    if at_line.script() is not None and any(at_line.script().holds(m) is not None for m in group.submobjects):
        raise NotImplementedError("P.Loose(together=...) of things that a play has shown already is not done yet: make them loose before the first play, held=, and "
                                  "release them when they should fall")
    return _Whole(GroupNode(type_name="Thing"), group)


def _may_be_loose(m: Mobject) -> None:
    if isinstance(m, Cloth):
        _refuse(f"P.Loose({m!r}): a cloth moves by itself already; give what it lies on as its touches=")
    if isinstance(m, Copies):
        raise NotImplementedError("P.Loose of P.Copies is not done yet: make the things one by one, P.Group(*[P.Box(...) for ...])")
    if m.node.__dict__.get("loose") is not None:
        _refuse(f"P.Loose({m!r}): it is loose already, in another P.Loose; things that meet each other are in one")
    stack = [m.node]
    while stack:
        n = stack.pop()
        if isinstance(n, Surface):
            return
        stack.extend(n.children)
    _refuse(f"P.Loose({m!r}): it is no solid. What is drawn flat falls as a P.Extrusion of it; drawings themselves are not done yet")


def _middle(m: Mobject) -> tuple | None:
    """Its middle from its own origin, turned back with it, where that is far from it: a place is truest there between two moments."""
    node = m.node
    try:
        at = np.array([float(v) for v in m.get_center()]) - np.array([float(v) for v in node.base("translation")])
        angle, size = float(node.base("angle")), max(float(m.width), float(m.height), float(m.depth))
        turn = quaternion_matrix([float(v) for v in node.base("rotation")])
    except (TypeError, ValueError, NotImplementedError):
        return None
    turn = turn @ np.array([[math.cos(angle), -math.sin(angle), 0], [math.sin(angle), math.cos(angle), 0], [0, 0, 1]])
    at = at @ turn
    return None if not np.isfinite(at).all() or np.linalg.norm(at) < .3 * size else tuple(float(v) for v in at)


def _stuff(kind) -> tuple:
    if kind not in KINDS:
        _refuse(f"P.Loose(kind={kind!r}): there are {', '.join(KINDS)}")
    return KINDS[kind]


def _way(v, name: str) -> tuple:
    try:
        v = tuple(float(x) for x in v)
    except TypeError:
        v = ()
    if len(v) != 3 or not all(map(math.isfinite, v)):
        _refuse(f"P.Loose({name}=...): three numbers, x, y, z")
    return v


def _number(v, name: str) -> float:
    if is_expr(v) or isinstance(v, bool) or not isinstance(v, (int, float)) or not (math.isfinite(v) and v >= 0):
        _refuse(f"P.Loose({name}={v!r}): a number not below 0")
    return float(v)


def _share(v, name: str) -> float:
    if _number(v, name) > 1:
        _refuse(f"P.Loose({name}={v!r}): from 0, what stays where it lands, to 1, what comes back as fast")
    return float(v)


def _weight(v, name: str) -> float:
    if not _number(v, name):
        _refuse(f"P.Loose({name}={v!r}): kilograms, a number above 0")
    return float(v)


__all__ = ["Loose"]
