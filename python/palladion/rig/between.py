"""Where what a drawn hand holds is painted: in the hand, over its palm and under the thumb and the fingers that close on it, and so under a coat or
before it as the arm is.

A thing keeps its own place in the picture while no hand is near. From when one comes for it, before the two meet, until that has let go and gone, it is
painted at the hand's place (`Node.order_by`), wherever that is painted then: so it goes with an arm that comes to lie before the body, and it is
in every picture that the hand is in, faded, clipped and shaded with it. **Of several hands on one thing the one painted last has it**, and the others'
thumbs are painted right after it, so each hand holds it.

Beside what a node is painted is an entry of that node, and entries may make no circle, so a hand's place is a node that draws nothing (`_mark`), put
before what lies over the thing. All of this is made for one compile, as the groups are that hold what is held (`holding.place`)."""

from __future__ import annotations

from typing import NamedTuple

from palladion import expr as X
from palladion.core import Group
from palladion.core.nodes import Node
from palladion.ir import schema_fb as fb
from palladion.mobject import membership

from . import holding
from .places import Follow


class _Hand(NamedTuple):
    """A hand that is on a thing at some time. `rank`: when it is painted among all there is; `n`: its number, if it ever has the thing."""

    rank: int
    figure: object
    name: str
    n: int | None


def place(of: holding.Held, node, core) -> None:
    """Has what is held, in its group `node`, painted in the hands of the drawn figures of a scene."""
    hands = _hands(of, core)
    if not hands or _stands_in_the_world(node) or not _may_leave(node, core.root):
        return
    it, middle = X, of.seen(of.lies())
    has, had = of.kept[holding.WHO, 0].node.read("value", 0), of.kept[holding.HAD, 0].node.read("value", 0)
    near = {}
    for h in hands:
        close = _close(h, middle, of.size)
        mine = _reaches_for(h, of) & close
        if h.n is not None:
            mine = mine | X.eq(has, float(h.n)) | (X.eq(has, 0.0) & X.eq(had, float(h.n)) & close)
        near[h] = mine
    order, over = X.lift(0.0), {}
    for h in hands:  # the later one goes over those before it
        lies = h.figure._says(h.name, "lies")
        within = _mark(h, node)
        at = float(within[-1][1])
        for when, k in reversed(within[:-1]):
            at = float(k) if when is None else it.where(when, float(k), at)
        whole = h.figure._drawn_hand(h.name)
        at = it.where(lies > .5, float(node.beside(whole)), it.where(lies < -.5, float(node.beside(_before(whole), behind=False)), at))
        order = it.where(near[h], at, order)
        over[h] = lies
    node.paint_order = order
    for h in hands:
        later = [near[g] for g in hands if g.rank > h.rank]
        parts = [n for part in h.figure._grips[h.name].over for n in _nodes(part)] if h.name in h.figure._grips else []
        if not later or not parts:
            continue
        other = later[0]
        for more in later[1:]:
            other = other | more
        for n in parts:
            n.paint_order = it.where(near[h] & other & (abs(over[h]) < .5), float(n.beside(node)), 0.0)


def _hands(of, core) -> list[_Hand]:
    """The hands of drawn figures that are ever on it, in the order in which they are painted."""
    from .hands import DrawnHands

    out = {(id(f()), name): (f(), name, n) for n, (f, name) in enumerate(of.hands, 1) if isinstance(f(), DrawnHands)}
    for f in holding._FIGURES:
        if isinstance(f, DrawnHands):
            for name, what in f._said:
                if isinstance(what, tuple) and what[0] == "on" and isinstance(what[1], Follow) and holding.of_point(what[1].point) is of:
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


def _mark(h: _Hand, node) -> list:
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
            within.append((when, node.beside(_before(first[0]))))
    whole = f._drawn_hand(h.name)
    return [*within, (None, node.beside(whole) if within else node.beside(_before(whole)))]


def _before(n: Node) -> Node:
    """A node that draws nothing right before another among what lies with it."""
    among = n.parent.children
    i = next(k for k, c in enumerate(among) if c is n)
    if i and among[i - 1].type_name == "InHand":
        return among[i - 1]
    mark = Group(type_name="InHand")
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


__all__ = ["place"]
