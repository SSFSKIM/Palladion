"""`mob.fix_in_frame()`: an object held in its place in the frame while the 2D camera moves (a
title, a counter in a corner), as ManimGL's.

The camera's view group (`timeline/view.py`) carries the picture; what is held stays out of it,
beside it and painted after it. So a held object is the same pixels at every zoom, its strokes
included, stands over the picture whatever the picture's `z_index` (below it with a negative
one of its own), and takes part in plays as any object does. Its coordinates are the frame's as
the camera stands at rest: `to_corner`, `to_edge` and `move_to` place it on screen.

- **Said before the first play, it holds for the whole scene:** the package's tree says which side
  of the camera the node is on. Said or undone after a play, it is an entry (`mobject/world.py`),
  which holds from that moment on.
- **What is made about it goes with it** (`goes_with`): a `Brace`, a `Cutout`, a `Flash` of a
  held object (each shape that takes another's: `geometry._params.classified`, `targets`), what
  held axes draw or label (`keeps_with_it`), and a line between two objects that are both held.
  A `Dot(ax.c2p(1, 2))` is made of numbers, which say nothing of the axes: it is held by itself.
- **One side for a change of shape.** What a held object turns into, or out of, is held too; one on
  the scene that is not is refused (`sides`), and so is an object of one side placed at
  every frame by where one of the other stands: the camera moves the two apart.

A value read of the picture (a counter of `dot.live.get_x()`) is the picture's, as everywhere.
"""

from __future__ import annotations

import functools
import types

from palladion.core import PLACING, Node, Tracker

_MARK, _WITH = "_in_frame", "_goes_with"  # `_goes_with`: what a node was made about, as `goes_with` was told
_SPATIAL = ("world", "anchor_box", "points_box")
_OWN = ("Drawings", "Between")  # what a change of shape draws in: on the side of what it draws


def fix(handle) -> None:
    from .handle import _guard_edit, family_nodes, is_view

    if is_view(handle):
        raise NotImplementedError("`.animate.fix_in_frame()`: an object is held in the frame from a moment on, where it is seen "
                                  "then: write `mob.fix_in_frame()` on a line of its own")
    _guard_edit(handle)
    if handle.__dict__.get("_stands") is not None:
        handle._stands = None
    handle.__dict__.pop("_copy_of", None)
    if handle.node is None:  # a group: what joins it later is held with it (`membership.link`)
        handle.__dict__[_MARK] = True
        for m in handle.submobjects:
            fix(m)
        return
    for n in family_nodes([handle], "fix_in_frame"):
        setattr(n, _MARK, True)


def release(handle) -> None:
    """Undoes `fix`, before the timeline takes the object."""
    from .handle import family_nodes

    for m in handle.get_family():
        m.__dict__.pop(_MARK, None)
    for n in family_nodes([handle], "at_distance"):
        unmark(n)


def unmark(node: Node) -> None:
    node.__dict__.pop(_MARK, None)


def joined(parent, members) -> None:
    """`members` joined `parent`: held in the frame with it (a group's, and what a shape is given beside its
    own node: an arrow's tip, a label on a line)."""
    if parent.node is None:
        if _MARK in parent.__dict__:
            for m in members:
                if _MARK not in (m.__dict__ if m.node is None else m.node.__dict__):
                    fix(m)
        return
    d = parent.node.__dict__
    if (_MARK in d or _WITH in d) and not parent._owns_members():
        for m in members:
            goes_with(m, parent)


def goes_with(made, *subjects, both: bool = False) -> None:
    """`made`, drawn about `subjects`, is held in the frame where any of them is (`both`: where each is)."""
    about = [nodes for s in subjects if (nodes := _nodes(s))]
    _tie(made, [tuple(about)] if both and about else [(nodes,) for nodes in about])


def held_with(of: Node, node: Node) -> None:
    """`node`, which is made to hold `of`, is held in the frame where that is."""
    if is_held(of):
        setattr(node, _MARK, True)


def _nodes(handle) -> tuple:
    from palladion.mobject.handle import family_nodes

    h = vars(handle).get("_real", handle)
    return (h.node,) if h.node is not None else tuple(family_nodes([h], "goes_with"))


def _tie(made, ways: list) -> None:
    """Notes on `made` what holds it: every one of a way's subjects, each by any of its nodes."""
    if not ways:
        return
    from palladion.mobject.handle import family_nodes

    for n in family_nodes([made], "goes_with"):
        was = n.__dict__.get(_WITH, ())
        setattr(n, _WITH, (*was, *(w for w in ways if w not in was)))


_PARTS = frozenset(("get_axes", "get_axis", "get_x_axis", "get_y_axis", "get_z_axis"))  # its own, asked at every point


def keeps_with_it(cls):
    """Class decorator: what the public methods of `cls` that draw or label something (`plot...`, `get_...`) make
    is held in the frame with the object they are called on."""
    for name, fn in list(vars(cls).items()):
        if name.startswith(("plot", "get_")) and name not in _PARTS and isinstance(fn, types.FunctionType) \
                and not hasattr(fn, "plain_read"):
            setattr(cls, name, _keeping(name, fn))
    return cls


def keeping(fn):
    """One such method, of a name that a class's plain reads have (`get_vector`)."""
    return _keeping(fn.__name__, fn)


def _keeping(name: str, fn):
    @functools.wraps(fn)
    def make(self, *args, **kwargs):
        from palladion.mobject.handle import Mobject

        made = fn(self, *args, **kwargs)
        if isinstance(made, Mobject) and (nodes := _nodes(self)):
            _tie(made, [(nodes[:1],)])  # one of its nodes says it of a group held as one
        return made

    make.__code__ = make.__code__.replace(co_name=name)  # read as the author's method (`handle._authored_method`)
    return make


def is_held(node: Node, seen: frozenset = frozenset()) -> bool:
    """Whether `node` is held: marked, below what is, or about what is."""
    n = node
    while n is not None:
        d = n.__dict__
        if _MARK in d:
            return True
        if _WITH in d and id(n) not in seen:
            now = seen | {id(n)}
            if any(all(any(is_held(x, now) for x in nodes) for nodes in way) for way in d[_WITH]):
                return True
        n = n.parent
    return False


def sides(root: Node) -> list[Node]:
    """The children of the scene's `root` that are held in the frame, in order. Refuses a node
    held inside one that is not, a change of shape across the camera, and a node of one side placed at
    every frame by where one of the other stands."""
    held: dict[int, bool | None] = {}
    trees = {id(c): _subtree(c) for c in root.children}
    top_of = {id(n): c for c in root.children for n in trees[id(c)]}
    if not any(_MARK in n.__dict__ for t in trees.values() for n in t) \
            and not any(_WITH in n.__dict__ and is_held(n) for t in trees.values() for n in t):
        return []
    for c in root.children:
        inner = next((n for n in trees[id(c)] if is_held(n)), None)
        if c.type_name in _OWN or _never_drawn(c):
            held[id(c)] = True if inner is not None else None  # else as what it draws, or what draws from it
        elif isinstance(c, Tracker):
            held[id(c)] = None
        elif inner is not None and inner is not c:
            raise NotImplementedError(
                f"{_name(inner)} is held in the frame (fix_in_frame) and {_name(c)}, which holds it, is not: the "
                f"camera would move the one and not the other. Call fix_in_frame() on {_name(c)}, or keep the held "
                "object out of it")
        else:
            held[id(c)] = inner is not None
    _morphs(trees, top_of, held)
    for c in root.children:
        if c.type_name == "Mark":  # a place beside another (`timeline/named_order.py`)
            held[id(c)] = held[id(c.__dict__[_WITH][0][0][0])]
    out = [c for c in root.children if held[id(c)]]
    _places(root, trees, top_of, held)
    return out


def _never_drawn(n: Node) -> bool:
    """Whether `n` is there only for the build to read (a `Transform`'s target)."""
    shows = n.base("visible")
    return isinstance(shows, (int, float)) and shows == 0 and not n.clips("visible")


def _morphs(trees: dict, top_of: dict, held: dict) -> None:
    """Settles the side of what draws a change of shape from what it draws (`held`, by top)."""
    ties = []
    for tree in trees.values():
        for m in tree:
            for d in getattr(m, "drawings", ()):
                ties += [(m, end.node, d) for end in (d.source, d.target) if id(end.node) in top_of]
    changed = True
    while changed:
        changed = False
        for m, end, _ in ties:
            a, b = id(top_of[id(m)]), id(top_of[id(end)])
            if held[a] is None and held[b] is not None:
                held[a] = held[b]
                changed = True
            elif held[b] is None and held[a] is not None:
                held[b] = held[a]
                changed = True
    for m, end, d in ties:
        a, b = held[id(top_of[id(m)])], held[id(top_of[id(end)])]
        if bool(a) != bool(b):
            one, other = top_of[id(m)], top_of[id(end)]
            if not held[id(one)]:
                one, other = other, one
            raise NotImplementedError(
                f"{_name(one)}, held in the frame (fix_in_frame), and {_name(other)}, which is not, are morphed into "
                f"one another at {d.site[0].rsplit('/', 1)[-1]}:{d.site[1]}: the camera moves only the second. Call fix_in_frame() on "
                f"both, or on neither; to pass from the frame to the picture, write "
                "`FadeOut(one), FadeIn(other)`")


def _places(root: Node, trees: dict, top_of: dict, held: dict) -> None:
    from palladion.expr.containers import expressions
    from palladion.ir.schema_fb import ExprOp

    def across(side: bool, values):
        stack, seen = expressions(values, []), set()
        while stack:
            e = stack.pop()
            if id(e) in seen:
                continue
            seen.add(id(e))
            if e.op == ExprOp.Read and e.owner.channel in _SPATIAL:
                top = top_of.get(id(e.owner.node))
                if top is not None and held[id(top)] is not None and held[id(top)] != side:
                    return e.owner.node
            stack.extend(e.args)
        return None

    for c in root.children:
        if held[id(c)] is None:
            continue
        for n in trees[id(c)]:
            values = [v for k, v in n.stated_properties().items() if k in PLACING]
            values += [v for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children")]
            values += [(k.start, k.end, k.expr) for k in n.clips() if k.prop.name in PLACING]
            other = across(held[id(c)], values)
            if other is None:
                continue
            fixed, free = (n, other) if held[id(c)] else (other, n)
            raise NotImplementedError(
                f"{_name(n)} is placed by where {_name(other)} stands, and one of the two is held in the frame "
                f"(fix_in_frame: {_name(fixed)}) while the camera moves the other ({_name(free)}), so they would come "
                f"apart. Call fix_in_frame() on both, or on neither")


def _subtree(n: Node) -> list[Node]:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(x.children)
    return out


def _name(n: Node) -> str:
    if n.key is not None:
        return f"{n.type_name} {n.key!r}"
    return f"the {n.type_name} of {_line(n)}" if n.site[1] > 0 else f"a {n.type_name}"


def _line(n: Node) -> str:
    return f"{n.site[0].rsplit('/', 1)[-1]}:{n.site[1]}"


__all__ = ["fix", "goes_with", "is_held", "joined", "keeping", "keeps_with_it", "release", "sides", "unmark"]
