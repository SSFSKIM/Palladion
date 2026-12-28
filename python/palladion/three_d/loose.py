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
from .copies import Copies, _One
from .joints import Hinge, Tether, _before_a_play
from .rope import Rope
from .shards import Shard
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

# Metres a second at which what is broken into P.Shards begins to break where it hits something hard.
HOLDS = {
    "glass": 1.2, "porcelain": 2, "clay": 2, "ice": 1.5, "paper": 1.5, "brick": 2, "stone": 3, "concrete": 3, "foam": 4, "cardboard": 6, "cork": 7,
    "wood": 8, "oak": 10, "plastic": 10, "gold": 30, "brass": 40, "aluminium": 40, "rubber": 60, "steel": 80,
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

    `joints` hold some of them to each other, to what they touch or to a place: `joints=[P.Hinge(door, frame, at=..., axis=P.UP), P.Tether(lamp, to=(0, 0, 3))]`.

    `P.Shards` hold together until something hits them too hard, and then break: `P.Loose(P.Shards(vase, 60), touches=floor, kind="porcelain")`.

    A `P.Rope` is one of the things too, and pulls what it is tied to: `P.Loose(rope, bucket, touches=beam)`.

    `P.Copies` are loose one by one: a heap of thousands is `P.Loose(P.Copies(P.Sphere(radius=.01), P.Rows(place=places)), touches=bowl)`. Columns of
    their rows named `velocity`, `spin` and `mass` say each one's own, `size` how large it is, and `kind={coin: "gold"}` may name what is copied.

    While a thing is loose nothing else moves it, but it is coloured, lit and faded as before, and what follows it follows: `scene.camera.look_at=ball`."""

    def __init__(self, *things, touches=None, held=None, together=None, kind="wood", mass=None, bounce=None, friction=None, velocity=None, spin=None, joints=None):
        bakes.made = True
        whole = _groups(together)
        ropes = _ropes(things)
        members = _members(things, whole)
        if not members:
            _refuse("P.Loose(things): solids, meshes and models, one, a list or a group of them")
        made = {id(g): _made_whole(g) for g in whole}
        named = {id(m): made.get(id(m), m) for m in members}  # a dict may name a thing by the group that it was
        members = [named[id(m)] for m in members]
        for m in members:
            _may_be_loose(m)
        super().__init__(*members, *(r.submobjects[1] for r in ropes))
        around = _nodes(touches) or []
        if not all(isinstance(t, Node) for t in around):
            _refuse(f"P.Loose(touches={touches!r}): solids and meshes of the scene, one or a list")
        for m in members:  # and one that is copied, by the group that it was
            named.update({id(c.submobjects[0]): c for c in m.submobjects if isinstance(c, _One)} if isinstance(m, Copies) else {})
        stuffs, by_kind = {id(r.rods.node): r.stuff for r in ropes}, {}
        if isinstance(kind, dict):
            for thing, stuff in kind.items():
                for t in [thing] if id(thing) in named else _members([thing], whole):
                    t = named.get(id(t), t)
                    if not any(t.node is n for n in (*around, *(m.node for m in members), *(c.node for m in members if isinstance(m, Copies) for c in m.submobjects))):
                        _refuse(f"P.Loose(kind={{{thing!r}: {stuff!r}}}): that is none of its things, and none of what they touch")
                    stuffs[id(t.node)], by_kind[id(t)] = _stuff(stuff), stuff
            kind = "wood"
        plain = _stuff(kind)
        joints = [(q, *self._holds_what(q, ropes, named, made, members, around)) for q in (joints if isinstance(joints, (list, tuple)) else () if joints is None else (joints,))]
        ties = {id(t): self._named(t, ropes, named, made, members, around) for r in ropes for t in r._ties if isinstance(t, Mobject)}
        for r in ropes:
            _before_a_play("P.Rope(ties=...)", *(t for t in r._ties if isinstance(t, Mobject)))
            r._settle()
        self._run = bakes.Loose(tuple(around), {k: (s[1], s[2]) for k, s in stuffs.items()}, named=self)
        self._holds: dict[int, _Hold] = {}
        self._whole = made  # by the id of a group that holds together, what it is as one thing
        self._groups = whole  # and keeps those ids

        keep = _members(held, whole) if held is not None else []
        keep = [named.get(id(m), m) for m in keep]
        if odd := [m for m in keep if not any(m is t for t in members)]:
            _refuse(f"P.Loose(held={odd[0]!r}): that is none of its things")

        def by_thing(given, name: str) -> dict | None:
            if not isinstance(given, dict):
                return None
            out = {}
            for thing, value in given.items():
                for t in _members([thing], whole):
                    if not any((t := named.get(id(t), t)) is m for m in members):
                        _refuse(f"P.Loose({name}={{{thing!r}: {value!r}}}): that is none of its things")
                    out[id(t)] = value
            return out

        given = {name: (v, by_thing(v, name)) for name, v in dict(friction=friction, bounce=bounce, velocity=velocity, spin=spin, mass=mass).items()}

        def of(name: str, m: Mobject, take):
            plainly, each = given[name]
            v = plainly if each is None else each.get(id(m))
            return None if v is None else take(v, name)

        for m in members:
            density, grips, springs, rolls = stuffs.get(id(m.node), plain)
            said, back = of("friction", m, _number), of("bounce", m, _share)
            fast, turns = of("velocity", m, _way), of("spin", m, _way)
            goes = None if fast is None and turns is None else (*(fast or (0., 0., 0.)), *(turns or (0., 0., 0.)))
            if isinstance(m, Copies):
                other = lambda stuff: tuple(a if v is None else v for a, v in zip(stuff, (None, said, back, None), strict=True))  # noqa: E731, B023
                looks = {id(c.node): other(s) for c in m.submobjects if (s := stuffs.get(id(c.node))) is not None}
                m.node.loose = bakes.Thing(self._run, *other((density, grips, springs, rolls)), copied=_copied(m, other((density, grips, springs, rolls)), looks, goes, of("mass", m, _weight)))
                continue
            m.node.loose = bakes.Thing(self._run, density, grips if said is None else said, springs if back is None else back, rolls, of("mass", m, _weight), goes, _middle(m))
        for r in ropes:
            r._follow()
            self._run.joints += r._joints(ties)
        self._run.joints += _glued({id(m.node): (m.node, HOLDS[by_kind.get(id(m), kind)]) for m in members if isinstance(m, Shard)})
        self._run.joints += [q._joint(a, b) for q, a, b in joints]
        state = at_line.script()
        for m in members:
            if not any(m is k for k in keep):
                self._let_go(m)
        later = state is not None and any(state.holds(m) is not None for m in members)
        for m in members:
            if later or any(m is k for k in keep):
                hold = self._holds[id(m)] = _Hold(m)
                hold.strength = 1
                m.node.loose.pin = hold.node
        if later and (now := [m for m in members if not any(m is k for k in keep)]):
            self.release(*now)

    @staticmethod
    def _let_go(m) -> None:
        state = at_line.script()
        m._goes_loose = 0 if state is None else state.plays, "is loose from there on: where it falls is worked out as the film is built"

    @staticmethod
    def _holds_what(q, ropes: list, named: dict, made: dict, members: list, around: list) -> tuple[Mobject, Mobject | None]:
        """The two that a joint holds together, as this run has them."""
        if not isinstance(q, (Hinge, Tether)):
            _refuse(f"P.Loose(joints={q!r}): a P.Hinge or a P.Tether, or a list of these")
        what = f"P.{type(q).__name__}"
        _before_a_play(what, *q.things)
        a, b = (m if m is None or isinstance(m, Rope) else named.get(id(m), made.get(id(m), m)) for m in q.things)
        if odd := [m for m in (a, b) if isinstance(m, Rope) and not any(m is r for r in ropes)]:
            _refuse(f"P.Loose(joints=...): {odd[0]!r} is none of its things")
        if isinstance(a, Rope):
            _refuse(f"{what}({a!r}, ...): name what holds on to the rope first, {what}(lantern, rope)")
        if a is b:
            _refuse(f"{what}({q.things[0]!r}, {q.things[1]!r}): these are one thing here")
        loose = [any(m is k for k in members) for m in (a, b)]
        if isinstance(b, Rope):
            if not loose[0]:
                _refuse(f"P.Loose(joints=...): what holds on to {b!r} is none of its things: give the rope that thing as one of its ties")
            return a, b
        if not any(loose):
            _refuse(f"P.Loose(joints=...): neither {a!r} nor {b!r} is one of its things")
        if not loose[0]:
            raise NotImplementedError(f"{what}({a!r}, {b!r}): name the loose one first")
        if b is not None and (b.node is None or not (loose[1] or any(b.node is n or _under(b.node, n) or _under(n, b.node) for n in around))):
            _refuse(f"P.Loose(joints=...): {b!r} is none of its things and none of what they touch. Name it in touches=, or hold {a!r} to a place alone")
        return a, b

    @staticmethod
    def _named(m, ropes: list, named: dict, made: dict, members: list, around: list):
        """What a rope is tied to."""
        if any(m is r for r in ropes):
            return m
        t = named.get(id(m), made.get(id(m), m))
        if isinstance(t, Copies):
            raise NotImplementedError(f"P.Rope(ties=...): {t!r}: of copies none is held by itself yet; make that one a thing of its own")
        if isinstance(t, Rope) or t.node is None or not (any(t is k for k in members) or any(t.node is n or _under(t.node, n) or _under(n, t.node) for n in around)):
            _refuse(f"P.Rope(ties=...): {t!r} is none of the things of its P.Loose and none of what they touch. Name it among the things or in touches=")
        return t

    def release(self, *things) -> Loose:
        """Lets go, from this line of the story on, of these or of all that is held. What was being moved goes on as fast."""
        given = [self._whole.get(id(m), m) for m in _members(things, self._groups)]
        for m in given if things else [m for m in self._things() if id(m) in self._holds]:
            if (hold := self._holds.get(id(m))) is None:
                _refuse(f"Loose.release({m!r}): it isn't held. Name it in held= where the things are made loose")
            if not at_line.plays(hold, lambda hold=hold: hold.animate(run_time=0).set(strength=0)):
                hold.strength = 0
            self._let_go(m)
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


def _ropes(things) -> list:
    out, stack = [], list(things)
    while stack:
        t = stack.pop(0)
        if isinstance(t, Rope):
            out.append(t)
        elif isinstance(t, (list, tuple)):
            stack += t
        elif isinstance(t, Mobject) and t.node is None:
            stack += t.submobjects
    return list({id(r): r for r in out}.values())


def _members(things, whole: list) -> list:
    """Each thing by itself: a group is its members, unless it holds together, and a rope its rods."""
    out = []
    for t in things if isinstance(things, (list, tuple)) else [things]:
        if isinstance(t, (list, tuple)) or isinstance(t, Mobject) and t.node is None and not isinstance(t, Rope) and not any(t is g for g in whole):
            out += _members(list(t) if isinstance(t, (list, tuple)) else t.submobjects, whole)
        elif isinstance(t, Rope):
            out.append(t.rods)
        elif isinstance(t, Mobject):
            out.append(t)
        else:
            _refuse(f"P.Loose({t!r}): solids, meshes and models of the scene")
    return list({id(m): m for m in out}.values())


def _under(n: Node | None, top: Node) -> bool:
    while n is not None and n is not top:
        n = n.parent
    return n is top


def _glued(pieces: dict) -> list:
    """What holds the pieces of each P.Shards together. `pieces`: by the id of its node, each and at what speed it begins to break by its kind."""
    out = []
    for node, by_kind in pieces.values():
        holds = by_kind if node.piece.holds is None else node.piece.holds
        for q in node.piece.breaks if holds > 0 else ():
            if id(q.other) in pieces and any(o is node for o in q.other.piece.beside):  # and not one that this is a copy beside
                out.append(bakes.Joint(node, q.other, np.hstack([q.places, q.places]), knock=0. if math.isinf(holds) else holds, area=q.area, way=q.way))
    return out


def _made_whole(group: Mobject) -> _Whole:
    if at_line.script() is not None and any(at_line.script().holds(m) is not None for m in group.submobjects):
        raise NotImplementedError("P.Loose(together=...) of things that a play has shown already is not done yet: make them loose before the first play, held=, and "
                                  "release them when they should fall")
    return _Whole(GroupNode(type_name="Thing"), group)


def _may_be_loose(m: Mobject) -> None:
    if isinstance(m, Cloth):
        _refuse(f"P.Loose({m!r}): a cloth moves by itself already; give what it lies on as its touches=")
    if m.node.__dict__.get("loose") is not None:
        _refuse(f"P.Loose({m!r}): it is loose already, in another P.Loose; things that meet each other are in one")
    stack = [m.node]
    while stack:
        n = stack.pop()
        if isinstance(n, Surface):
            return
        stack.extend(n.children)
    _refuse(f"P.Loose({m!r}): it is no solid. What is drawn flat falls as a P.Extrusion of it; drawings themselves are not done yet")


def _copied(m: Copies, stuff: tuple, stuffs: dict, goes: tuple | None, mass: float | None) -> bakes.Copied:
    """Where the copies begin, what they look like and how they go; from here on their rows say where they are."""
    node, table, count = m.node, m.rows.table, len(m.rows)
    columns = {c.name: c for c in table.columns}

    def told(name: str, by: str | None = None) -> np.ndarray | None:
        c = columns.get(by or name)
        if c is not None and c.values is None:
            _refuse(f"P.Loose({m!r}): its rows' {name} is a function or samples, and what is loose begins somewhere: give {name}= an array of numbers")
        return None if c is None else c.values.astype(float)

    if "loose place" in columns:
        _refuse(f"P.Loose({m!r}): its rows are loose already, in other P.Copies of them: give each its own P.Rows")
    if table.samples:
        _refuse(f"P.Loose({m!r}): its rows are moved by samples")
    if node.by["shown"] is not None:
        _refuse(f"P.Loose({m!r}): its rows have a column shown. Leave out the rows that aren't there")
    if (place := told("place", node.by["place"])) is None:
        _refuse(f"P.Loose({m!r}): its rows have no place=, so all lie in each other")
    for name in ("translation", "rotation", "angle", "scale", "skew"):
        if node.clips(name) or np.asarray(node.base(name)).dtype == object:
            raise NotImplementedError(f"P.Loose({m!r}): these copies are moved as a whole by a play or follow a value, which is not done yet: make them loose where they stand")
    turn = told("turn", node.by["turn"])
    turn = np.tile([0., 0., 0., 1.], (count, 1)) if turn is None else turn / np.linalg.norm(turn, axis=1, keepdims=True)
    size = told("size", node.by["size"])
    size = np.ones((count, 3)) if size is None else np.broadcast_to(size, (count, 3))
    # What the whole is moved, turned and sized by becomes each one's own.
    scale = np.broadcast_to(np.asarray(node.base("scale"), float), 3)
    if np.any(np.asarray(node.base("skew"), float)) or np.ptp(scale) > 1e-9 * abs(scale[0]) or not scale[0] > 0:
        raise NotImplementedError(f"P.Loose({m!r}): copies that are stretched, skewed or mirrored as a whole are not done yet; give their rows a size")
    half = .5 * float(np.ravel(node.base("angle"))[0])
    whole = _after(np.asarray(node.base("rotation"), float), np.array([0, 0, math.sin(half), math.cos(half)]))
    place = np.asarray(node.base("translation"), float) + (scale[0] * place) @ quaternion_matrix(list(whole)).T
    turn, size = _after(whole, turn), size * scale[0]
    if scale[0] != 1:
        table.constant("loose size", size.astype(np.float32))
        node.by["size"] = "loose size"
    node.translation, node.rotation, node.angle, node.scale = (0, 0, 0), (0, 0, 0, 1), 0, (1, 1, 1)
    names = ("loose place", "loose turn", "loose speed", "loose spin")
    table.sampled(names[0], 3, "place", rate=names[2]), table.sampled(names[1], 4, "turn", rate=names[3]), table.sampled(names[2], 3), table.sampled(names[3], 3)
    node.by["place"], node.by["turn"] = names[:2]

    which = told("which", node.by["which"])
    which = np.zeros(count, int) if which is None else np.floor(which[:, 0] + .5).astype(int)
    large = size.max(1)
    if not (size > 0).all():
        _refuse(f"P.Loose({m!r}): copy {int(np.argmin(size.min(1)))} has no size, or one below 0")
    if odd := [k for k in which if not 0 <= k < len(m.submobjects)]:
        _refuse(f"P.Loose({m!r}): its rows' which= names thing {odd[0]}, and there are {len(m.submobjects)}")
    alike, of = np.unique(np.column_stack([which, np.round(size / large[:, None], 6)]), axis=0, return_inverse=True)
    of, looks = of.reshape(-1), []
    for k, (thing, *shape) in enumerate(alike):
        rows, thing = np.flatnonzero(of == k), m.submobjects[int(thing)]
        _may_be_loose(thing)
        looks.append(bakes.Look(thing.node, stuffs.get(id(thing.node), stuff), tuple(float(v) for v in shape), rows, large[rows]))

    fast, spin, masses = told("velocity"), told("spin"), told("mass")
    for name, given, width in (("velocity", fast, 3), ("spin", spin, 3), ("mass", masses, 1)):
        if given is not None and (given.shape[1] != width or not np.isfinite(given).all()):
            _refuse(f"P.Loose({m!r}): its rows' {name} is {'three numbers' if width == 3 else 'a number'} a row")
    if masses is not None and not (masses > 0).all():
        _refuse(f"P.Loose({m!r}): its rows' mass is kilograms, above 0")
    given = np.tile(np.zeros(6) if goes is None else np.array(goes, float), (count, 1))
    if fast is not None:
        given[:, :3] = fast
    if spin is not None:
        given[:, 3:] = spin
    return bakes.Copied(names, np.column_stack([place, turn]).astype(np.float32), looks, given if fast is not None or spin is not None or goes is not None else None,
                        masses[:, 0] if masses is not None else None if mass is None else np.full(count, mass))


def _after(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """The turns `b` and then `a`, x y z w."""
    (ax, ay, az, aw), (bx, by, bz, bw) = a, np.moveaxis(b, -1, 0)
    return np.stack([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz], -1)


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
