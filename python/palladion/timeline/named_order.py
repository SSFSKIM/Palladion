"""The place beside a named object, `x.set_order(in_front_of=y)` (rule 5 of the core's design page, 2026-12-23): which node
lies directly before or behind which, from one moment of the film to the next. Presence walks the film once for the order
(`presence.placement_ranks`) and tells this what comes, goes, takes another's place or is said; `write` puts the outcome
into the package, as the nodes each may lie beside (`Node.beside`) and steps of the one it does (`paint_order`).

- It holds from the moment it is said, or from where both are on the stage, if that is later, until something else is said.
- Of a group it is the member that lies highest (`in_front_of`) or lowest (`behind`) when it begins; an object drawn in
  several pieces (an arrow with its tip, a text with its backing) is one, whatever pieces it has later.
- What takes the place of `y` is what `x` lies beside from then on, and what takes the place of `x` lies there too, unless
  it was told a place of its own. What is taken off keeps its place, until it comes on again.
- Several on one side of one object lie among themselves by their `z_index`, and else as they do at their own places.

A place beside another is in the pictures that one is in, so a group round `y` that fades has to fade as one (`_fade`)."""

from __future__ import annotations

from dataclasses import dataclass, field
from functools import cmp_to_key
from itertools import pairwise

from palladion.core import Group, Node, Tracker, object_of
from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import in_frame
from palladion.mobject import named_order as words

_GROUPS = {fb.NodeKind.Group, fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer}
_IN_SPACE = {fb.NodeKind.Surface, fb.NodeKind.Lines}  # drawn in the 3D scene, by depth
_DRAWN = {fb.NodeKind.Path2D, fb.NodeKind.Text, fb.NodeKind.Equation, fb.NodeKind.Glyph}  # in the picture's 2D layer


def is_flat(n: Node) -> bool:
    """Whether a node, or a part of it, has a place where one thing lies over another. A value, a shader, a solid and a lamp have
    none, nor has a `P.Lamp`, whose dot nobody sees, nor a group of such."""
    if n.KIND in _GROUPS:
        return not n.children or any(map(is_flat, n.children))
    return n.KIND in _DRAWN and not any(c.KIND == fb.NodeKind.FormLamp for c in n.children)


class _Varies(Exception):
    """Which of two lies higher goes by a `z_index` that follows a value."""


@dataclass(eq=False)
class _Ordered:
    """An object's node, and what it lies beside."""

    node: Node
    said: words.Beside | None = None  # in force now, None where it lies at its own place
    things: list = field(default_factory=list)  # each object that `said` names, as the nodes that draw it
    its: list | None = None  # the nodes of the one of them it is by, once it has begun
    fresh: bool = True  # whether that has changed since the last moment
    host: tuple | None = None  # `(the node it lies beside, whether behind it)`
    steps: list = field(default_factory=list)  # `(moment, edge, host)` for each change of it; the edge None before the film
    told: dict = field(default_factory=dict)  # a host's id -> what was said by which `node` lies beside it
    ranks: list = field(default_factory=list)  # `(edge, its place among those beside one node that are of several groups)`
    seen: dict = field(default_factory=dict)  # `(it, whether behind it, by what was said, how things stood while both were there)`

    def at(self, moment: int) -> tuple | None:
        """What it lies beside at a moment."""
        return next((host for k, _, host in reversed(self.steps) if k <= moment), None)


def things_of(its) -> list[list[Node]]:
    """The nodes that each of the objects `its` is drawn with."""
    return [_drawn(m) for h in its for m in words.objects_in(h)]


def _drawn(h) -> list[Node]:
    from palladion.mobject.style import drawn

    return [x.node for x in drawn(h)]


class NamedOrder:
    def __init__(self, compiler, before: list):
        self.c, self.root = compiler, compiler.core.root
        self.of: dict[int, _Ordered] = {}  # by the node's id
        self.now: dict[int, list] = {}  # node id -> the nodes that took its place
        self.meanwhile: dict[int, tuple] = {}  # the id of a node at an end of a swap that plays -> `(it, what is drawn for it)`
        self.own: dict[int, tuple] = {}  # node id -> `(what it was told itself, the objects that names)`, while it is what it comes out of
        self.told: list = []  # the nodes of which something was said since the last moment
        self.rows: dict[int, list] = {}  # an owner's id -> its parts, from the back to the front
        self.sent: tuple = (None, 0)  # the last that sent parts to the back, and how many it has sent
        self.events: list = []  # what presence finds as it goes through the items: `(edge, what, its arguments)`
        self.stands: dict = {}  # how things stand before the camera (`world.ways`)
        self.whose: dict = {}  # a node's id -> that of the object that stands so
        self.held: dict = {}  # a node's id -> whether it is held in the frame from the start
        self.here, self.lies, self.moment = set(), None, 0
        self.at_first: frozenset = frozenset()  # what was there as this moment began
        for n, said in sorted(before, key=lambda x: x[1].turn):
            self.say([n], said, things_of(said.its))

    @classmethod
    def of_film(cls, compiler) -> NamedOrder | None:
        """None where the script says no such order."""
        if not words.SAID[0]:
            return None
        nodes = {id(h.node): h.node for h in compiler._declaring_handles() if h.node is not None}
        before = [(n, said) for n in nodes.values() if (said := words.said(n)) is not None]
        items = compiler.__dict__.get("presence_items", ())
        if not before and not any(what == "beside" and v is not None for item, *_ in items for what, _, v in item._said()):
            return None
        return cls(compiler, before)

    def see(self) -> None:
        """Takes in how things stand before the camera, and what changes it."""
        from palladion.mobject import world

        self.stands, changes, self.whose = world.ways(self.c)
        self.events += [(edge, "stands", x) for edge, x in changes]

    # -- what happens ------------------------------------------------------------------------------
    def happens(self, edge, what: str, arg: tuple) -> None:
        if what == "part":
            self._sent(edge, *arg)
        elif what == "stands":
            h, k, value = arg
            was = self.stands[id(h)]
            self.stands = {**self.stands, id(h): (value, was[1]) if k == 0 else (was[0], value)}
        elif what == "joins":  # a piece more of one that is ordered
            tops, by = arg
            for o in [o for n in by if (o := self.of.get(id(n))) is not None and o.said is not None][:1]:
                for n in tops:
                    self._lies_as(n, o)
        else:
            (self.say if what == "beside" else self._takes)(*arg)

    def say(self, nodes, said, things) -> None:
        for n in nodes:
            self.own.pop(id(n), None)
            if n.casts is None:  # what an object casts goes with it (`effects.gather`)
                o = self.of[id(n)] = self.of.pop(id(n), None) or _Ordered(n)  # in the order in which they are said
                o.said, o.things, o.its, o.fresh = said, things, None, True
                if said is None:
                    o.host = None
                self.told.append(n)

    def _takes(self, item, which: str, source: list, tops: list, stays: bool) -> None:
        """`tops` come on, in the place of the nodes `source`, if any; `stays`: over those, which are there till `item` ends."""
        for n in tops:
            self.now.pop(id(n), None)
        tops = [n for n in tops if n.casts is None]
        self._plays(item, which, source, tops, stays)
        if not source:
            return
        pairs = pairs_of(item, which)
        if which == "start" and pairs:  # till it is itself (`itself`) it lies where that one lay
            for n in (n for _, n in pairs if (o := self.of.get(id(n))) is not None and o.said is not None):
                mine = self.of[id(n)].said, self.of[id(n)].things
                self.say([n], None, [])
                self.own[id(n)] = mine
        gone = {id(x): x for n in [*source, *(a for a, _ in pairs)] for x in _subtree(n)}
        whole = {id(a) for a, _ in pairs}  # what each of `tops` is ordered as; a source where it holds these, or none is known
        whole |= {id(n) for n in source if not pairs or any(id(x) in whole for x in _subtree(n))}

        def out_of(n: Node) -> list:
            of = [n] if which == "start" or not any(n is x for x in source) else pairs_of(item, "start") and _paired(n, pairs_of(item, "start"))
            return [b for m in of for b in _paired(m, pairs)] or tops

        stays = stays and which == "start"
        for o in sorted((o for o in self.of.values() if o.said is not None), key=lambda o: -o.said.turn):  # of two words the last
            into = out_of(o.node) if id(o.node) in whole else []
            apart = _others(o.things if o.its is None else [o.its], lambda m: out_of(m) if id(m) in gone else (), into)
            if not apart:
                continue
            if o.its is not None and any(id(n) in gone for n in o.its):
                new = [b for n in o.its if id(n) in gone for b in out_of(n)]
                o.its, o.fresh = _once([*(n for n in o.its if stays or id(n) not in gone), *new]), True
            for n in into:
                self._lies_as(n, o, o.things if o.its is not None else apart)
        if not stays:
            self.now.update((k, out_of(n)) for k, n in gone.items())

    def itself(self, n: Node) -> None:
        """`n` has turned into itself: what it was told before holds, where nothing else was said of it since."""
        if (own := self.own.get(id(n))) is not None:
            self.say([n], *own)

    def stood(self, item, x: Node, n: Node) -> Node:
        """In whose place `n`, which comes out of `x`, finds it: in `x`'s own, or, where that lies beside another that `n`
        takes the place of as well, in that one's."""
        pairs = pairs_of(item, "start")
        source = {id(a) for h in item.mobjects for a in _drawn(h)} if pairs else ()
        while (o := self.of.get(id(x))) is not None and o.host is not None and id(o.host[0]) in source and not any(
                a is o.host[0] and b is not n for a, b in pairs):
            x = o.host[0]
        return x

    def _lies_as(self, n: Node, o: _Ordered, things: list | None = None) -> None:
        """`n` is ordered as `o` is, unless it was told a place of its own."""
        new = self.of.setdefault(id(n), _Ordered(n))
        if new.said is None or new.said is o.said and new.its is None:
            new.said, new.things, new.its, new.fresh = o.said, o.things if things is None else things, o.its and list(o.its), True

    def _plays(self, item, which: str, source: list, tops: list, stays: bool) -> None:
        """While `item` puts one thing in the place of another, what is said of either is said of what it draws."""
        if which == "end":
            self.meanwhile = {k: x for k, x in self.meanwhile.items() if x[0] is not item}
            return
        self.told = [n for n in self.told if not any(n is x for x in source)]  # said before: `_takes` hands it on
        starts, ends = pairs_of(item, "start"), [(b, a) for a, b in pairs_of(item, "end")]
        for n in source:
            self.meanwhile[id(n)] = item, _paired(n, starts) or tops
        for _, what, arg in self.events:
            for n in arg[3] if what == "takes" and arg[0] is item and arg[1] == "end" else ():  # what comes on at its end
                self.meanwhile[id(n)] = item, _paired(n, ends) or [*tops, *(source if stays else ())]

    def _sent(self, edge, node: Node, how: str) -> None:
        """A part goes to the front or the back of the object it is drawn with (`presence._order_parts`)."""
        row = self._row(node.parent)
        row.remove(node)
        if how == "back":
            self.sent = (edge.order, self.sent[1] + 1 if self.sent[0] == edge.order else 0)
        row.insert(self.sent[1] if how == "back" else len(row), node)

    def _row(self, owner: Node) -> list:
        if id(owner) not in self.rows:
            self.rows[id(owner)] = list(self.c._as_said(sorted(owner.children, key=lambda n: n.base("paint_rank"))))
        return self.rows[id(owner)]

    # -- who lies where, once all of a moment has happened -----------------------------------------
    def settle(self, edge, here: set, lies) -> None:
        """`here`: the ids of the scene's own nodes on the stage; `lies(n)`: the `z_index` of a node, and of one of the
        scene's own its place among them."""
        self.here, self.lies = here, lies
        for n in self.told:
            o, drawn = self.of[id(n)], self.meanwhile.get(id(n), (None, ()))[1]
            things = _others(o.things, lambda m: [*self._followed(m), *self.meanwhile.get(id(m), (None, ()))[1]], drawn)
            if drawn and (things or o.said is None):
                self.say(drawn, o.said, things)
        self.told = []
        for o in self.of.values():
            if o.fresh:
                o.host = None  # so that two that change places at one moment make no circle on the way
        begin = [o for o in self.of.values() if o.said is not None and o.its is None]
        for o in sorted(begin, key=lambda o: len(o.things) > 1):  # a group's highest goes by where the others lie by now
            o.its = self._begins(o)
            if o.its is not None:
                self._moves(o)
        changed, rounds = True, 0
        while changed and rounds <= len(self.of):  # what the pieces of one object lie beside may order those of another
            changed, rounds = False, rounds + 1
            for o in self.of.values():
                if o.said is not None and o.its is not None and (o.fresh or len(o.its) > 1):
                    changed |= self._moves(o)
        for o in self.of.values():
            if not _same(o.host, o.steps[-1][2] if o.steps else None):
                o.steps.append((self.moment, edge, o.host))
            if self.stands and o.host is not None and self._there(o.node) and self._there(o.host[0]):
                ways = o.seen.setdefault((id(o.host[0]), o.host[1]), (*o.host, o.said, []))[-1]
                if not ways or ways[-1] is not self.stands:
                    ways.append(self.stands)
        self.moment += 1
        self.at_first = frozenset(here)
        self._rank_groups(edge)

    def _moves(self, o: _Ordered) -> bool:
        """Has `o` lie beside what it is ordered by, and says whether it did not already."""
        o.fresh, host = False, (self._host(o), o.said.behind)
        if _same(o.host, host):
            return False
        self._refuse(o, host[0])
        o.host = host
        return True

    def _begins(self, o: _Ordered) -> list | None:
        """The nodes `o` lies beside from now on; None while it or what it names is not on the stage."""
        if not self._there(o.node):
            return None
        found = [_once(x for n in thing for x in self._followed(n)) for thing in o.things]
        found = [(self._end(there, o), nodes) for nodes in found if (there := [n for n in nodes if self._there(n)])]
        if not found:
            return None
        end = self._end([n for n, _ in found], o)
        return next(nodes for n, nodes in found if n is end)

    def _there(self, n: Node, here: set | None = None) -> bool:
        while n.parent is not None and n.parent is not self.root:
            n = n.parent
        return id(n) in (self.here if here is None else here)

    def _followed(self, n: Node, seen=()) -> list:
        """The nodes that have taken the place of `n`, one after another, by now."""
        then = self.meanwhile[id(n)][1] if id(n) in self.meanwhile and not self._there(n) else self.now.get(id(n))
        if then is None or any(n is x for x in seen):
            return [n]
        return [x for m in then for x in self._followed(m, (*seen, n))]

    def _host(self, o: _Ordered) -> Node:
        return self._end([x for x in o.its if self._there(x)] or o.its, o)

    def _end(self, nodes: list, o: _Ordered) -> Node:
        """Of `nodes`, the one drawn last, or first for one that lies behind them."""
        ids = {id(n) for n in nodes}  # less what is drawn inside another of them
        nodes = [n for n in _once(nodes) if not any(id(a) in ids and side == 0 for (_, a), (side, _) in pairwise(self._way(n)))]
        best = nodes[0]
        try:
            for n in nodes[1:]:
                if (self._over(n, best) < 0) is o.said.behind:
                    best = n
        except _Varies:
            raise _refusal(o.said, o.node, f"which of the parts of y, {_spoken(o.said.by)}, lies "
                           f"{'lowest' if o.said.behind else 'highest'} goes by a z_index that follows a value.",
                           "Name the part it is to lie beside.") from None
        return best

    # -- which of two is drawn over the other ------------------------------------------------------
    def _over(self, a: Node, b: Node) -> int:
        """1 where `a` is drawn over `b`, -1 where under it; neither holds the other."""
        return self._along(self._way(a), self._way(b))

    def _way(self, n: Node) -> list:
        """From the scene down to `n`, `(side, node)` for each place on the way: 0 a place in a group, 1 one in front of the
        node before it, -1 one behind that."""
        o = self.of.get(id(n))
        if o is not None and o.host is not None:
            return [*self._way(o.host[0]), (-1 if o.host[1] else 1, n)]
        return self._own(n)

    def _own(self, n: Node) -> list:
        up = n.parent
        return [*(() if up is None or up is self.root else self._way(up)), (0, n)]

    def _along(self, a: list, b: list) -> int:
        for (side, m), (other, n) in zip(a, b):
            if m is n:
                continue
            if side != other:
                return 1 if side > other else -1
            (z, at), (w, by) = self._key(m), self._key(n)
            if z is not w and (isinstance(z, Expr) or isinstance(w, Expr)):
                raise _Varies
            if z is not w and z != w:
                return 1 if z > w else -1
            if side and m.parent is not n.parent:  # of several groups: as at their own places
                return self._along(self._own(m), self._own(n))
            return 1 if at > by else -1
        if len(a) > len(b):  # `a` lies beside `b`
            return -1 if a[len(b)][0] < 0 else 1
        return 1 if b[len(a)][0] < 0 else -1

    def _key(self, n: Node) -> tuple:
        z, at = self.lies(n)
        if n.parent is self.root and not isinstance(z, Expr):
            z = z + self._raised(n, z)
        return z, at if at is not None else next(k for k, x in enumerate(self._row(n.parent)) if x is n)

    def _raised(self, n: Node, z) -> float:
        """How far over its `z_index` one of the scene's own objects lies: what is fixed to the frame lies over the picture,
        and with a negative one under it."""
        from palladion.mobject.world import FIXED, OVER

        if self.stands.get(self.whose.get(id(n)), (None,))[0] == FIXED:
            return OVER
        if id(n) not in self.held:
            self.held[id(n)] = in_frame.is_held(n)
        return 0. if not self.held[id(n)] else OVER if z >= 0 else -OVER

    def places(self, n: Node) -> bool:
        """Whether `n` lies beside another now, or will once all of this moment has happened."""
        o = self.of.get(id(n))
        if o is None or o.said is None or o.its is not None:
            return o is not None and o.said is not None
        here = self.here | self.at_first
        return self._there(n, here) and any(self._there(x, here) for thing in o.things for m in thing for x in self._followed(m))

    def top(self, nid: int) -> int:
        """The id of the one of the scene's own objects in whose place the node of that id, one of them too, is drawn."""
        o = self.of.get(nid)
        while o is not None and o.host is not None:
            way = [n for n in (o.host[0], *_above(o.host[0])) if n is not self.root]
            o = next((x for n in way if (x := self.of.get(id(n))) is not None and x.host is not None), None)
            nid = id(way[-1])
        return nid

    def _rank_groups(self, edge) -> None:
        """Those beside one node on one side have a place among themselves, by their `paint_rank`; where they are of
        several groups, whose ranks have nothing to do with one another, one that is told them apart."""
        beside: dict[tuple, list] = {}
        for o in self.of.values():
            if o.host is not None:
                beside.setdefault((id(o.host[0]), o.host[1]), []).append(o)
        rank = {}
        for its in beside.values():
            if len({id(o.node.parent) for o in its}) > 1:
                def compare(a, b) -> int:
                    try:
                        return self._along(self._own(a.node), self._own(b.node))
                    except _Varies:
                        return 0

                rank.update({id(o.node): k for k, o in enumerate(sorted(its, key=cmp_to_key(compare)), 1)})
        for k, o in self.of.items():
            if rank.get(k, 0) != (o.ranks[-1][1] if o.ranks else 0):
                o.ranks.append((edge, rank.get(k, 0)))

    # -- what cannot be ----------------------------------------------------------------------------
    def _refuse(self, o: _Ordered, host: Node) -> None:
        """Refuses the order of `o` beside `host` where the picture has no place for it, at the author's line."""
        n, y = o.node, _spoken(o.said.by)
        o.told[id(host)] = o.said

        def refuse(why: str, fix: str):
            raise _refusal(o.said, n, why, fix)

        if host is n:
            refuse(f"y is x itself, or {y} holds it.", "Name another object.")
        if any(a is n for a in _above(host)):
            refuse(f"y, {_name(host)}, is a part of x, which is drawn as one.",
                   "Say it of the parts of x, or name an object outside x.")
        if any(a is host for a in _above(n)):
            refuse(f"x is a part of y, {_name(host)}, which is drawn as one.",
                   '`x.set_order("front")` puts it before the other parts and `x.set_order("back")` behind them; or name one of '
                   "those parts.")
        for m, name in (n, "x"), (host, "y"):
            if found := self._not_flat(m):
                refuse(f"{name}, {_name(m)}, {found[0]}.", f"{found[1]}.")
        for a in _above(n):
            if a is self.root or any(a is b for b in _above(host)):
                break
            if what := _acts(a):
                refuse(f"x lies in {_name(a)}, which has a {what}: that acts on the picture of all that the layer holds, and beside "
                       f"{_name(host)} x would be out of that picture.",
                       f"Put the two in one layer, or give the {what} to a layer that x is not in.")
        if (circle := self._circle(n, host)) is not None:
            told = [f"{_name(m)} lies {'behind' if self.of[id(m)].said.behind else 'in front of'} {_name(self.of[id(m)].host[0])} "
                    f"since {_line(self.of[id(m)].said.site)}" for m in circle]
            refuse(f"y is {_name(host)}, and {', and '.join(told)}: a circle, in which none has a place.",
                   "End the other order first, `y.set_order()`, or say both of x: `x.set_order(in_front_of=y)`, and later "
                   "`x.set_order(behind=y)`.")

    def _not_flat(self, n: Node) -> tuple | None:
        """Why a node has no place in the drawing order of the picture, and what to do; None where it has one."""
        world, flat = "where what is nearer the camera hides the rest", (Node.EMBEDDINGS["inherit"], Node.EMBEDDINGS["screen"])
        if next((m.embedding for m in (n, *_above(n)) if m.embedding != flat[0]), flat[1]) != flat[1]:
            return f"lies on a plane in the 3D world, {world}", (
                "Move it nearer the camera or away from it; among what one plane holds, `x.set_order(\"front\")` and "
                "`x.set_z_index(n)` say the order")
        held = _subtree(n)
        if any(m.KIND in _IN_SPACE or m.embedding not in flat for m in held):
            return f"holds what is drawn in the 3D world, {world}", "Name what is drawn on the screen alone"
        if n.group_part in (fb.Part.Clip, fb.Part.Mask):
            return f"is the {'clip' if n.group_part == fb.Part.Clip else 'mask'} of a layer, which is not drawn", "Name the layer"
        if n.KIND not in _GROUPS | _DRAWN or not any(m.KIND in _DRAWN for m in held):
            return "draws nothing", "Name what is drawn there"
        return None

    def _circle(self, n: Node, host: Node) -> list | None:
        """The nodes whose orders lead from `host` back to `n`."""
        ways, seen = [(host, [])], set()
        while ways:
            m, by = ways.pop()
            if m is n:
                return by
            if id(m) in seen:
                continue
            seen.add(id(m))
            if (o := self.of.get(id(m))) is not None and o.host is not None:
                ways.append((o.host[0], [*by, m]))
            if m.parent is not None:
                ways.append((m.parent, by))
        return None

    # -- the package -------------------------------------------------------------------------------
    def write(self) -> None:
        its = [o for o in self.of.values() if any(h is not None for *_, h in o.steps) and _above(o.node)[-1:] == [self.root]]
        self._open_circles(its)
        for o in its:
            n, base, steps = o.node, 0.0, []
            for _, edge, host in o.steps:
                k = 0.0 if host is None else float(n.beside(host[0], behind=host[1]))
                if edge is None:
                    base = k
                else:
                    steps.append((edge, k))
            self.c.write_ranks(n, base, steps, skip_equal=True, prop="paint_order")
            if o.ranks:
                self._write_ranks(o)
        for o in its:
            n = o.node
            n.__dict__["_ordered_at"] = {id(h): said.site[:2] for h, _ in n.order_by if (said := o.told.get(id(h)) or o.said)}
            n.__dict__["_ordered_steps"] = [(k, host and (id(host[0]), host[1])) for k, _, host in o.steps]
            n.__dict__["_ordered_while"] = [(h, behind, said.site[:2], ways) for h, behind, said, ways in o.seen.values()]
            for host, _ in n.order_by:
                for a in _above(host):
                    if a is self.root or any(a is b for b in _above(o.node)):
                        break
                    self._fade(a, o)
        if self.c.only is None:
            self._warn()

    def _open_circles(self, its: list) -> None:
        """No circle may be among all that nodes lie beside through the film, though none is there at any one time (a lies
        over b, and later b over a: `core.nodes.Node.beside`). Where there is one, the film is taken in stretches that have
        none, and in each what lies beside a node of the circle lies beside a mark in its stead: a group that draws nothing,
        next to it, and beside whatever it lies beside in that stretch."""
        def hosts(when, its=its) -> dict:
            return {id(o.node): (o.node, [h for h in map(o.at, when) if h is not None]) for o in its}

        edges = {k: edge for o in its for k, edge, _ in o.steps}
        moments = sorted(edges)
        if not (loops := _circles(hosts(moments))):
            return
        of, stretch = {id(o.node): o for o in its}, {}  # a circle, a moment -> since which moment none of the circle's is closed
        for circle in set(loops.values()):
            those, since = [o for o in its if loops.get(id(o.node)) == circle], 0
            changes = {k for o in those for k, *_ in o.steps}
            for i, k in enumerate(moments):
                if k in changes and _circles(hosts(moments[since:i + 1], those)):
                    since = i
                stretch[circle, k] = since
        marks: dict = {}

        def stands(host, k: int):
            """`host`, or the mark in its stead at the moment `k`."""
            if host is None or id(host[0]) not in loops or host[0].parent.KIND not in _GROUPS:
                return host
            h, behind = host
            circle = loops[id(h)]
            key = id(h), behind, stretch[circle, k]
            if key not in marks:
                its.append(mark := self._mark(h, behind, by := of.get(id(h))))
                marks[key] = mark
                if by is not None:
                    since = {x for x in moments if stretch[circle, x] == key[-1]}
                    mark.steps = moved(by, since)
            return marks[key].node, behind

        def moved(o: _Ordered, when) -> list:
            return [(k, edges[k], stands(o.at(k), k) if k in when else None) for k in moments]

        said, always = list(its), set(moments)
        for o, steps in zip(said, [moved(o, always) for o in said]):
            for (*_, was), (*_, host) in zip([(k, o.at(k)) for k in moments], steps):
                if host is not None and id(was[0]) in o.told:
                    o.told[id(host[0])] = o.told[id(was[0])]
            o.steps = steps
        left = _circles(hosts(moments))
        for o in (o for o in said if id(o.node) in left):
            for h, _ in (h for *_, h in o.steps if h is not None and id(h[0]) in left):
                y = h.__dict__[in_frame._WITH][0][0][0] if h.type_name == "Mark" else h
                n, other, part = _name(o.node), next(a for a in (h, *_above(h)) if id(a) in left and a.type_name != "Mark"), _name(y)
                back = next((q.said for q in said if q.node is other and q.said is not None), o.said)
                raise _refusal(
                    next(iter(o.told.values())), o.node, f"at one time of the film {n} is ordered by {part}, a part of {_name(other)}, and "
                    f"at another {_name(other)} by a part of {n}, and no package holds an order that goes both ways through two groups.",
                    f"Say the other of the part that this one names, `b.set_order("
                    f"{'behind' if back is not None and back.behind else 'in_front_of'}=M)`, b being {part} and M {n}.")

    def _mark(self, h: Node, behind: bool, by: _Ordered | None) -> _Ordered:
        """A group that draws nothing, directly behind or before `h` wherever that is."""
        mark, up = Group(type_name="Mark"), h.parent
        mark.site = h.site
        setattr(mark, in_frame._WITH, (((h,),),))  # held in the frame or at a distance where that is
        for name in ("z_index", "paint_rank"):
            fixed = not isinstance(h.base(name), Expr) and not h.clips(name) and not (by is not None and by.ranks)
            setattr(mark, name, h.base(name) if fixed else h.read(name))
        if up.KIND != fb.NodeKind.Group:
            mark.set_layout_item(in_flow=False)
        up.add(mark)
        up.children.insert(next(k for k, c in enumerate(up.children) if c is h) + (not behind), up.children.pop())
        return _Ordered(mark)

    def _write_ranks(self, o: _Ordered) -> None:
        from palladion import expr as X

        n = o.node
        t = Tracker(label=f"place of {_name(n)} beside another")
        t.site = n.site
        base = next((float(k) for edge, k in o.ranks if edge is None), 0.0)
        n.give(t, ("paint_rank",))
        self.c.write_ranks(t, base, [(edge, float(k)) for edge, k in o.ranks if edge is not None], prop="value")
        n.paint_rank = X.where(t.read("value", 0) > .5, t.read("value", 0), t.read("paint_rank"))
        self.c.presence_trackers.append(t)

    def _fade(self, a: Node, o: _Ordered) -> None:
        """What lies in the picture of `a` by its order fades with it, so `a` fades as one."""
        opacity = a.base("opacity")
        if a.isolate or a.blend != fb.BlendMode.Normal or opacity == 1. and not isinstance(opacity, Expr) and not a.clips("opacity"):
            return
        for m in _subtree(a)[1:]:
            solid = m.KIND in _IN_SPACE
            if solid or m.blend != fb.BlendMode.Normal and m.casts is None:
                raise _refusal(o.said, o.node, f"y lies in {_name(a)}, which fades, and {_name(m)} in it is "
                               f"{'a thing of the 3D scene' if solid else 'blended with what lies below it'}, so the two can't fade as one picture.",
                               f"Take {_name(m)} out of it." if solid else f"Put what {_name(a)} holds in a `P.Layer(...)`.")
        if a.KIND == fb.NodeKind.Group:
            a.isolate = True
        else:
            a.fades_as_one = True

    def _warn(self) -> None:
        import warnings

        from .presence import OffScreenWarning

        told = set()
        for o in self.of.values():
            if o.said is None or o.its is not None or id(o.said) in told or not self._there(o.node):
                continue
            told.add(id(o.said))
            warnings.warn_explicit(OffScreenWarning(
                f"{o.said.written()} names {_spoken(o.said.by)}, which is not on screen then or later, so nothing changes. "
                "Show it (`FadeIn(y)`, `scene.add(y)`), or name what is there"), OffScreenWarning, *o.said.site[:2])


def _same(a: tuple | None, b: tuple | None) -> bool:
    return a is b or None not in (a, b) and a[0] is b[0] and a[1] == b[1]


def _circles(hosts: dict) -> dict:
    """The nodes that lead back to themselves, by their ids, each with a number for those that lead to one another, where
    each is followed to its parent and to what it lies beside: `hosts`, a node's id -> `(the node, [(what it lies beside,
    whether behind it)])`."""
    def on(n: Node) -> list:
        return [*([] if n.parent is None else [n.parent]), *(h for h, _ in hosts.get(id(n), (n, ()))[1])]

    # Tarjan's: a node is closed with all that were opened since it and lead no further back than it.
    opened, back, waiting, out = {}, {}, [], {}
    for first in [n for n, its in hosts.values() if its]:
        if id(first) in opened:
            continue
        ways = [(first, iter(on(first)))]
        opened[id(first)] = back[id(first)] = len(opened)
        waiting.append(first)
        while ways:
            n, left = ways[-1]
            m = next(left, None)
            if m is None:
                ways.pop()
                if ways:
                    up = id(ways[-1][0])
                    back[up] = min(back[up], back[id(n)])
                if back[id(n)] == opened[id(n)]:
                    k = next(i for i, x in enumerate(waiting) if x is n)
                    if len(those := waiting[k:]) > 1:
                        out.update((id(x), opened[id(n)]) for x in those)
                    del waiting[k:]
                    back.update((id(x), float("inf")) for x in those)
            elif id(m) in opened:
                back[id(n)] = min(back[id(n)], back[id(m)])
            else:
                opened[id(m)] = back[id(m)] = len(opened)
                waiting.append(m)
                ways.append((m, iter(on(m))))
    return out


def _refusal(said, n: Node, why: str, fix: str) -> DiagnosticError:
    return DiagnosticError("ORDER_INVALID", f"{said.written()}, x being {_name(n)}: {why}", *said.site[:2], fix=fix)


def pairs_of(item, which: str) -> list[tuple]:
    """Of a change of shape in which one object comes in the place of another, at its start or where that one draws it at its
    end: `(node, the node that is drawn in its place)` for each pair of shapes. Of a crossfade too: what comes on at its end
    is what its copy drew, and by pieces each takes the place of one."""
    from palladion.morph.fade import FadeTransform, FadeTransformPieces
    from palladion.morph.matching import TransformMatchingShapes

    from .shapes import leaf_of

    if isinstance(item, FadeTransform):
        old, new = (item.mobject, item._copies()[0]) if which == "start" else (item._copies()[0], item.target_mobject)
        old, new = words.objects_in(old), words.objects_in(new)
        if len(old) != len(new) or which == "start" and not isinstance(item, FadeTransformPieces):
            return []
        return [(n, m) for x, y in zip(old, new) for n in _drawn(x) for m in _drawn(y)]
    if isinstance(item, TransformMatchingShapes):
        item = item._morph
    shape = vars(item).get("_shape")
    if shape is None or shape.stays or (shape.drawer == "target") is not (which == "start"):
        return []
    its = [(leaf_of(p.source), p.node) if which == "start" else (p.node, leaf_of(p.target)) for p in shape.pairs
           if p.own and not (p.source if which == "start" else p.target).point]
    return [(a, b) for a, b in its if a is not None and b is not None]


def _others(things: list, stands, into: list) -> list:
    """Those of `things`, each the nodes that draw one, for which nothing of `into` stands: `stands(node)`, what does. What
    takes the place of an object and of what that lies beside lies beside neither."""
    return [t for t in things if not any(b is n for m in t for b in stands(m) for n in into)]


def _paired(n: Node, pairs: list) -> list:
    """What `pairs` has for `n` and what it holds, where `n` is a part of all they are; none for the whole."""
    its = {id(x) for x in _subtree(n)}
    found = [b for a, b in pairs if id(a) in its]
    return found if len(found) < len(pairs) else []


def _acts(a: Node) -> str | None:
    """What a group has that acts on the picture of all it holds as one, which a part of it that lies elsewhere can't take
    along."""
    if any(c.casts == "blur" and object_of(c) is a for c in (a.parent.children if a.parent is not None else ())):
        return "blur"
    for c in (a, *a.children):
        if c.group_part in (fb.Part.Clip, fb.Part.Mask):
            return "clip" if c.group_part == fb.Part.Clip else "mask"
    return "blend mode" if a.blend != fb.BlendMode.Normal else None


def _above(n: Node) -> list[Node]:
    out = []
    while (n := n.parent) is not None:
        out.append(n)
    return out


def _subtree(n: Node) -> list[Node]:
    from .presence import _subtree as subtree

    return subtree(n)


def _once(nodes) -> list[Node]:
    return list({id(n): n for n in nodes}.values())


def _name(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _spoken(h) -> str:
    from .presence import _spoken as spoken

    return spoken(h)


def _line(site) -> str:
    return f"{str(site[0]).rsplit('/', 1)[-1]}:{site[1]}"
