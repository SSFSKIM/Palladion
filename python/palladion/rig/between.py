"""Where what a drawn hand is closed on is painted: in the hand, over its palm and under the thumb and the fingers that close on it, and so under a coat
or before it as the arm is. That is what the hand holds and what it is `round`, a rope, a rail, another's wrist.

A thing keeps its own place in the picture while no hand is near. From when one comes for it, before the two meet, until that has let go and gone, it is
painted at the hand's place (`Node.order_by`), wherever that is painted then: so it goes with an arm that comes to lie before the body, and it is
in every picture that the hand is in, faded, clipped and shaded with it. **Of several hands on one thing the one painted last has it**, and the others'
thumbs, or of a hand that says none the whole of it, are painted right after it, so each hand holds it. But what one figure hands to another whose hand
lies over all of it stays in the first's until that lets go: no hand leaves its cuff. **Where the script itself says what the thing lies
beside** (`x.set_order(in_front_of=coat)`) it lies there, and the fingers come to it.

Beside what a node is painted is an entry of that node, and entries may make no circle, so a hand's place is a node that draws nothing (`_mark`), put
before what lies over the thing, or after the hand. All of this is made for one compile, as the groups are that hold what is held (`holding.place`)."""

from __future__ import annotations

import functools
import operator
from typing import NamedTuple

from palladion import expr as X
from palladion.core import Group
from palladion.core.nodes import Node
from palladion.ir import schema_fb as fb
from palladion.mobject import membership

from . import holding
from .places import Follow

ROUND = [False]  # whether a pose of this process has ever had a hand round something


#: How near a hand is to a limb that it comes for as the two are painted as they will be, in lengths of the hand.
NEAR = 3.0


class _Hand(NamedTuple):
    """A hand that is on a thing at some time. `rank`: when it is painted among all there is; `n`: its number, if it ever has the thing."""

    rank: int
    figure: object
    name: str
    n: int | None


def place(of: holding.Held, node, core) -> None:
    """Has what is held, in its group `node`, painted in the hands of the drawn figures of a scene."""
    hands = _hands(of.thing(), of, core)
    if not hands:
        return
    middle = of.seen(of.lies())
    has, had = of.kept[holding.WHO, 0].node.read("value", 0), of.kept[holding.HAD, 0].node.read("value", 0)
    near = {}
    for h in hands:
        close = _close(h, middle, of.size)
        mine = _reaches_for(h, of) & close | _round(h, of.thing())
        if h.n is not None:
            mine = mine | X.eq(has, float(h.n)) | (of.free(has) & X.eq(had, float(h.n)) & close)
        near[h] = mine
    _paint([node], hands, near, core)


def place_round(core) -> None:
    """And what drawn hands are round that none of them holds."""
    from .hands import DrawnHands
    from .points import Joint

    things, painted, found, limbs = {c[1][1] for f in holding._FIGURES if isinstance(f, DrawnHands) for c in f._said if c[1][0] == "round"}, _painted(core.root), [], []
    for what in things:
        if what is None or (of := what.of.__dict__.get("_lent")) is not None and of.hands:
            continue
        if isinstance(what.of, Joint):
            limbs.append(what)
            continue
        if nodes := [n for n in _nodes(what.of) if core.root in _above(n)]:
            found.append((painted[id(nodes[0])], what, nodes))
    for _, what, nodes in sorted(found, key=lambda e: e[0]):  # in one order in every run
        if hands := _hands(what.of, None, core):
            _paint(nodes, hands, {h: _round(h, what.of) for h in hands}, core)
    # Of two hands that are joined the one painted first goes first, and what of the other one is over it goes by it.
    for what in sorted(limbs, key=lambda w: -max((painted.get(id(n), -1) for n in _of_limb(w.of.rig._itself, w.of.name, True)), default=-1)):
        _round_a_limb(what, core)


def _but_for(n: Node, parts: set) -> Node:
    """The last thing painted of a drawing, but for some parts of it."""
    def holds(m: Node) -> bool:
        return id(m) in parts or any(map(holds, m.children))

    while n.children and holds(n) and (rest := [c for c in n.children if id(c) not in parts]):
        n = rest[-1]
    return n


def _round_a_limb(what, core) -> None:
    """Has what of a hand lies over somebody's wrist, or its own other one, painted after that, and its palm before: the thumb or the fingers that its figure says, or of one that
    says none the whole hand. Here it is the hand that goes, for an arm has its own place before a body or behind it. Of two hands that are joined the one painted later lies over
    the other, whose thumb or fingers come round it."""
    from .clasp import Clasp

    figure, painted = what.of.rig._itself, _painted(core.root)
    its = [n for n in _of_limb(figure, what.of.name, isinstance(what, Clasp)) if id(n) in painted]
    if not its:
        return
    first, last = min(its, key=lambda n: painted[id(n)]), max(its, key=lambda n: painted[id(n)])
    for h in _hands(what, None, core):
        node, when, lies = h.figure._drawn_hand(h.name), _round(h, what) | _comes_for(h, what), X.lift(h.figure._says(h.name, "lies"))
        if not _may_leave(node, core.root) or not _may_leave(first, core.root):
            continue
        says, over = (h.name, "lies") in h.figure._said, not _whole(h)
        if isinstance(what, Clasp):
            back, later = X.lift(figure._says(what.of.name, "lies")), h.rank > painted[id(last)]
            on_top = X.where(abs(lies) > .5, lies < 0, X.where(abs(back) > .5, back > 0, X.lift(float(later)) > .5))
            palm = _but_for(last, {id(n) for part in getattr(figure._grips.get(what.of.name), "over", ()) for n in _nodes(part)})  # its thumb comes round this one, as this one's round it
            if not later:  # of the two it is this one that goes, or each would be told by the other
                _beside(node, first, False, when & ~on_top)
                if says or (what.of.name, "lies") in figure._said:
                    _beside(node, palm, True, when & on_top)
            if over:
                _parts_after(h, palm, when & ~on_top)
            continue
        over_it = lies < -.5 if over else lies < .5
        if over or says:
            _beside(node, first, False, when & ~over_it)
        if h.rank < painted[id(first)]:
            _beside(node, last, True, when & over_it)
            for n in _comes_along(h, painted):  # and not from behind what the limb lies before, a face
                _beside(n, first, False, when)
        if over:
            _parts_after(h, last, when & (abs(lies) < .5))


def _comes_for(h: _Hand, what):
    """Whether a hand is on its way to a limb and near it, or on its way from it: how the two are painted is settled before they meet."""
    (x, y, _), (a, b, c, d) = h.figure._limb_at(h.name)[0], (h.figure.node.read_world(i) for i in (0, 1, 4, 5))
    far, comes = (NEAR * h.figure._hand_long(h.name)) ** 2 * abs(a * d - b * c), X.lift(0.0) > .5
    for on in h.figure._on_limbs.get((h.name, what), ()):
        u, v = h.figure._limb_at(on)[0][:2] if isinstance(on, str) else on.point  # its own other wrist, or somebody's
        comes = comes | ((h.figure._says(h.name, "on", on) * h.figure._says(h.name, "reach") > .02) & ((x - u) * (x - u) + (y - v) * (y - v) < far))
    return comes


def _comes_along(h: _Hand, painted: dict) -> list[Node]:
    """What a hand's arm is drawn with, if that lies before its body."""
    figure, name = h.figure, h.name
    hand, arm = set(map(id, _of_limb(figure, name, True))), [n for n in _of_limb(figure, name, False) if id(n) in painted]
    sides = figure.skeleton.limbs()
    body = [painted[id(n)] for c, js in figure.skeleton.chains.items() if not sides & {js[-1]} for part in figure._along_chain.get(c, ()) for n in _nodes(part) if id(n) in painted]
    return [n for n in arm if id(n) not in hand and painted[id(n)] > max(body, default=-1)]


def _of_limb(figure, joint: str, hand: bool) -> list[Node]:
    """What a limb is drawn with about a joint: the parts along the chains that have the bone to it, or that lie on the joint before it, and what is drawn from there on; `hand`: this alone."""
    before = figure.skeleton.parent[joint]
    parts = [] if hand else [h for c, js in figure.skeleton.chains.items() if joint in js and before in js for h in figure._along_chain.get(c, ())]
    on = [figure._places[j] for j in ((joint,) if hand else (joint, before))]
    parts += [h for h in figure.get_family() if any(getattr(h, "_joint", None) is j for j in on)]
    return [n for h in parts for n in _nodes(h)]


def _beside(n: Node, other: Node, over: bool, when) -> None:
    """Has a node painted right before another, or right after what lies `over` that, at the times `when`."""
    if _goes_by(other, n):
        return
    was = _order(n) if n.order_by else 0.0
    k = n.beside(other, behind=not over) if other.order_by else n.beside(_mark(other, over=over))  # a mark stays behind when that goes somewhere
    n.paint_order, n.__dict__["_lies_by"] = X.where(when, float(k), was), n.order_by[k - 1]


def _parts_after(h: _Hand, other: Node, when) -> None:
    """The same of the parts of a hand that lie over what it is on."""
    for part in h.figure._grips[h.name].over:
        for n in _nodes(part):
            _beside(n, other, True, when)


def _paint(nodes: list[Node], hands: list[_Hand], near: dict, core) -> None:
    """Has `nodes`, which are one thing, painted in the hands at the times when they are on it (`near`)."""
    if any(_stands_in_the_world(n) or not _may_leave(n, core.root) for n in nodes):
        return
    it, painted, has = X, _painted(core.root), {}
    for i, h in enumerate(hands):  # one that is over all it is on leaves a thing in the hand of another figure that is painted before it
        others = [near[g] for g in hands[:i] if g.figure is not h.figure] if _whole(h) else []
        has[h] = near[h] & ~functools.reduce(operator.or_, others) if others else near[h]
    for node in nodes:
        lies = [n for n in _within(node) if n.order_by]
        for n in lies:  # where the script says
            for h in hands:
                over = sum((it.where(X.eq(_order(n), float(k)), 1.0, 0.0) for k, (host, _) in enumerate(n.order_by, 1) if painted.get(id(host), -1) > h.rank), X.lift(0.0))
                _after(n, h, near[h] & (over > .5))
        if lies:
            continue
        order = X.lift(0.0)
        for h in hands:  # the later one goes over those before it
            lies = h.figure._says(h.name, "lies")
            within = _places(h, node)
            at = float(within[-1][1])
            for when, k in reversed(within[:-1]):
                at = float(k) if when is None else it.where(when, float(k), at)
            whole = h.figure._drawn_hand(h.name)
            at = it.where(lies > .5, float(node.beside(_mark(whole, over=True))), it.where(lies < -.5, float(node.beside(_mark(whole))), at))
            order = it.where(has[h], at, order)
        node.paint_order = order
        node.__dict__["_lies_by"] = node.order_by[int(within[0][1]) - 1]  # as shadows have it that parts throw on one another (`light._painted`)
    last = nodes[-1]
    for h in hands if last.order_by and all(n.order_by for n in nodes) else ():
        if later := [has[g] for g in hands if g.rank > h.rank]:
            _after(last, h, near[h] & functools.reduce(operator.or_, later))


def _after(node: Node, h: _Hand, when) -> None:
    """Has what of a hand lies over what it is on painted right after that, at the times `when`: what its figure says, or of a hand that says nothing
    all of it."""
    parts = [h.figure._drawn_hand(h.name)] if _whole(h) else [n for part in h.figure._grips[h.name].over for n in _nodes(part)]
    for n in parts:
        if not _goes_by(node, n):
            was = n.base("paint_order") if n.order_by else 0.0
            k = n.beside(node)
            n.paint_order, n.__dict__["_lies_by"] = X.where(when & (abs(h.figure._says(h.name, "lies")) < .5), float(k), was), n.order_by[k - 1]


def _whole(h: _Hand) -> bool:
    """Whether all of a hand lies over what it is on: nobody has said what of it does."""
    return h.name not in h.figure._grips or not h.figure._grips[h.name].over


def _order(n: Node):
    return n.read("paint_order") if n.clips("paint_order") else n.base("paint_order")


def _goes_by(n: Node, other: Node) -> bool:
    """Whether where `n` is painted goes by where `other` is."""
    stack, seen = [n], set()
    while stack:
        if (m := stack.pop()) is other:
            return True
        if id(m) not in seen:
            seen.add(id(m))
            stack += [host for host, _ in m.order_by] + ([m.parent] if m.parent is not None else [])
    return False


def _above(n: Node) -> list[Node]:
    out = []
    while (n := n.parent) is not None:
        out.append(n)
    return out


def _within(node: Node) -> list[Node]:
    """It, or, of a group that holds what is held, what lies in that."""
    return [node, *node.children] if node.type_name == "Held" else [node]


def _round(h: _Hand, thing):
    """Whether its poses have the hand round a thing."""
    return X.lift(h.figure._says(h.name, "round", thing if isinstance(thing, holding.Thing) else holding.Thing(thing))) > .02


def _hands(thing, of, core) -> list[_Hand]:
    """The hands of drawn figures that are ever on a thing, in the order in which they are painted."""
    from .hands import DrawnHands

    whole = thing if isinstance(thing, holding.Thing) else holding.Thing(thing)
    out = {} if of is None else {(id(f()), name): (f(), name, n) for n, (f, name) in enumerate(of.hands, 1) if isinstance(f(), DrawnHands)}
    for f in holding._FIGURES:
        if isinstance(f, DrawnHands):
            for name, what in f._said:
                if isinstance(what, tuple) and (what[0] == "on" and of is not None and isinstance(what[1], Follow) and holding.of_point(what[1].point) is of
                                                or what[0] == "round" and what[1] == whole):
                    out.setdefault((id(f), name), (f, name, None))
    painted = _painted(core.root)
    hands = [_Hand(painted[id(w)], f, name, n) for f, name, n in out.values() if name in f.skeleton.rest and id(w := f._drawn_hand(name)) in painted]
    return sorted(hands, key=lambda h: h.rank)


def _painted(root: Node) -> dict:
    """Which of the nodes under it is painted when, as far as that stands still."""
    out, stack = {}, [root]
    while stack:
        n = stack.pop()
        out[id(n)] = len(out)
        stack.extend(reversed(sorted(n.children, key=lambda c: tuple(0.0 if isinstance(v, X.Expr) else float(v) for v in (c.base("z_index"), c.base("paint_rank"))))))
    return out


def _reaches_for(h: _Hand, of):
    """Whether its poses have the hand on it."""
    f, much = h.figure, X.lift(0.0)
    for name, what in f._said:
        if name == h.name and isinstance(what, tuple) and what[0] == "on" and isinstance(what[1], Follow) and holding.of_point(what[1].point) is of:
            much = much + f._says(name, "on", what[1])
    return much * f._says(h.name, "reach") > .02


def _close(h: _Hand, middle: tuple, size: float):
    """Whether the hand is so near that the two may touch."""
    f = h.figure
    (x, y, _), a, b, c, d = f._limb_at(h.name)[0], *(f.node.read_world(i) for i in (0, 1, 4, 5))
    long = f._hand_long(h.name) * X.sqrt(abs(a * d - b * c))
    far = size + long
    return (x - middle[0]) * (x - middle[0]) + (y - middle[1]) * (y - middle[1]) < far * far


def _places(h: _Hand, node) -> list:
    """Where in the hand it lies: `[(while what holds, the value of the thing's order)]`, the last at any other time. A hand of which nobody has said what
    lies over what it holds is painted over that whole, as fingers are that close on a stick; one of which that is said shows us its palm in its other
    drawings."""
    f, within = h.figure, []
    grip = f._grips.get(h.name)
    for part in grip.over if grip is not None else ():
        when, up = None, part
        while up is not None and up is not f:
            if type(up).__name__ == "One":  # one of several drawings of the hand
                seen = X.lift(up.node.base("visible"))
                seen = seen if seen.type == X.Type.Bool else seen > .5
                when = seen if when is None else when & seen
            up = membership.owner_of(up) or f._within(up)
        if first := _nodes(part)[:1]:
            within.append((when, node.beside(_mark(first[0]))))
    whole = f._drawn_hand(h.name)
    return [*within, (None, node.beside(_mark(whole, over=bool(within))))]


def _mark(n: Node, over=False) -> Node:
    """A node that draws nothing right before another among what lies with it, or right after, `over` it."""
    among = n.parent.children
    i = next(k for k, c in enumerate(among) if c is n) + over
    at = i if over else i - 1
    if 0 <= at < len(among) and among[at].type_name == ("OverHand" if over else "InHand"):
        return among[at]
    mark = Group(type_name="OverHand" if over else "InHand")
    mark.site, mark.parent = n.site, n.parent
    mark.z_index, mark.paint_rank = n.base("z_index"), n.base("paint_rank")
    among.insert(i, mark)
    return mark


def _nodes(part) -> list[Node]:
    """The nodes of a part of a drawing that hang on what is no part of it."""
    if (own := part.node) is not None and own.parent is not None:
        return [own]
    nodes = [m.node for m in part.get_family() if m.node is not None and m.node.parent is not None]
    ids = set(map(id, nodes))
    return [n for n in nodes if id(n.parent) not in ids]


def _stands_in_the_world(node: Node) -> bool:
    stack = [node]
    while stack:
        n = stack.pop()
        if n.KIND in (fb.NodeKind.Surface, fb.NodeKind.Rig) or n.embedding in (Node.EMBEDDINGS["planar_in_world"], Node.EMBEDDINGS["curve_3d"]):
            return True
        stack.extend(n.children)
    return False


def _may_leave(node: Node, root: Node) -> bool:
    """Whether nothing that holds it does something to all it holds as one picture, which can't go along."""
    while (node := node.parent) is not None and node is not root:
        if node.blend != fb.BlendMode.Normal or node.embedding not in (Node.EMBEDDINGS["inherit"], Node.EMBEDDINGS["screen"]) or \
                any(c.group_part in (fb.Part.Clip, fb.Part.Mask) for c in node.children) or node.group_part != fb.Part.Content:
            return False
    return True


__all__ = ["place", "place_round"]
