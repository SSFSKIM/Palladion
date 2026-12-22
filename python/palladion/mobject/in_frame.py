"""`mob.fix_in_frame()`: an object held in its place in the frame while the 2D camera moves (a
title, a counter in a corner), as ManimGL's.

The camera's view group (`timeline/view.py`) carries the picture; what is held stays out of it,
beside it and painted after it. So a held object is the same pixels at every zoom, its strokes
included, stands over the picture whatever the picture's `z_index` (below it with a negative
one of its own), and takes part in plays as any object does. Its coordinates are the frame's as
the camera stands at rest: `to_corner`, `to_edge` and `move_to` place it on screen.

- **It holds for the whole scene.** The package's tree says which side of the camera a node is
  on, and a tree does not change with time: so it is said before the first play of the object.
- **What goes around it goes with it** (`goes_with`): an `Underline`, a `Brace`, a
  `SurroundingRectangle`, a `Flash` or a `Circumscribe` of a held object is held with it.
- **One side for a morph.** What a held object turns into is held too; a target shown as an
  object of its own that is not is refused (`sides`), and so is an object of one side placed at
  every frame by where one of the other stands: the camera moves the two apart.

A value read of the picture (a counter of `dot.live.get_x()`) is the picture's, as everywhere.
"""

from __future__ import annotations

from palladion.core import Morph, Node, Tracker

_MARK, _WITH = "_in_frame", "_goes_with"
_PLACES = ("translation", "scale", "angle", "rotation")
_SPATIAL = ("world", "anchor_box", "points_box")
_OWN = ("Morphs", "MorphPoints")  # a morph's own groups (`morph/morphing.py`): on the side of what they morph


def fix(handle) -> None:
    from .handle import _guard_edit, family_nodes, is_view

    if is_view(handle):
        raise NotImplementedError("fix_in_frame() is no change to play: an object is held in the frame for the whole "
                                  "scene. Write `mob.fix_in_frame()` where the object is made")
    _guard_edit(handle)
    if handle.node is None:  # a group: what joins it later is held with it (`membership.link`)
        handle.__dict__[_MARK] = True
        for m in handle.submobjects:
            fix(m)
        return
    for n in family_nodes([handle], "fix_in_frame"):
        setattr(n, _MARK, True)


def held_group(handle) -> bool:
    return _MARK in handle.__dict__


def joined(members) -> None:
    """`members` joined a group that is held in the frame: held with it."""
    for m in members:
        if _MARK not in (m.__dict__ if m.node is None else m.node.__dict__):
            fix(m)


def goes_with(made, *subjects) -> None:
    """`made`, drawn about `subjects`, is held in the frame where any of them is."""
    from .handle import family_nodes

    nodes = tuple(family_nodes([getattr(s, "_real", None) or s for s in subjects], "goes_with"))
    if nodes:
        for n in family_nodes([made], "goes_with"):
            setattr(n, _WITH, n.__dict__.get(_WITH, ()) + nodes)


def _held(node: Node, seen: frozenset = frozenset()) -> bool:
    """Whether `node` is held: marked, below what is, or about what is."""
    n = node
    while n is not None:
        d = n.__dict__
        if _MARK in d:
            return True
        about = d.get(_WITH)
        if about is not None and id(n) not in seen and any(_held(x, seen | {id(n)}) for x in about):
            return True
        n = n.parent
    return False


def sides(root: Node) -> list[Node]:
    """The children of the scene's `root` that are held in the frame, in order. Refuses a node
    held inside one that is not, a morph across the camera, and a node of one side placed at
    every frame by where one of the other stands."""
    held: dict[int, bool | None] = {}
    trees = {id(c): _subtree(c) for c in root.children}
    top_of = {id(n): c for c in root.children for n in trees[id(c)]}
    if not any(_MARK in n.__dict__ for t in trees.values() for n in t) \
            and not any(_WITH in n.__dict__ and _held(n) for t in trees.values() for n in t):
        return []
    for c in root.children:
        inner = next((n for n in trees[id(c)] if _held(n)), None)
        if c.type_name in _OWN or isinstance(c, Morph):
            held[id(c)] = True if inner is not None else None  # else as what it morphs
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
    out = [c for c in root.children if held[id(c)]]
    _places(root, trees, top_of, held)
    return out


def _morphs(trees: dict, top_of: dict, held: dict) -> None:
    """Settles the side of each morph's own groups from what they morph (`held`, by top)."""
    ties = []
    for tree in trees.values():
        for m in tree:
            if isinstance(m, Morph):
                ties += [(m, end) for end in (m.source, m.target) if id(end) in top_of]
    changed = True
    while changed:
        changed = False
        for m, end in ties:
            a, b = id(top_of[id(m)]), id(top_of[id(end)])
            if held[a] is None and held[b] is not None:
                held[a] = held[b]
                changed = True
            elif held[b] is None and held[a] is not None:
                held[b] = held[a]
                changed = True
    for m, end in ties:
        a, b = held[id(top_of[id(m)])], held[id(top_of[id(end)])]
        if bool(a) != bool(b):
            one, other = top_of[id(m.source)], top_of[id(m.target)]
            if not held[id(one)]:
                one, other = other, one
            raise NotImplementedError(
                f"{_name(one)}, held in the frame (fix_in_frame), and {_name(other)}, which is not, are morphed into "
                f"one another at {_line(m)}: the camera moves only the second. Call fix_in_frame() on "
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
            values = [v for k, v in n.stated_properties().items() if k in _PLACES]
            values += [v for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children")]
            values += [(k.start, k.end, k.expr) for k in n.clips() if k.prop.name in _PLACES]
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


__all__ = ["fix", "goes_with", "joined", "sides"]
