"""The questions `Transform` asks of V3's per-item table (C3 AD15; V5): one seam each.

AD15 makes `Transform(a, b)`'s source stand for the morph's results after the play. What a
handle reaches after a play, and what writes a node during one, resolve through V3's
per-item table and its one accessor (the lens), never through a walk of families standing
in for it. Until the lens lands, each function here is the one place a question is asked,
and raises `WaitsForLens` where its answer needs the table.

**Where a seam answers today.** Only where the table cannot change the answer: the
substitutions a `Transform` adds are in force from its finish, ordered by the tree
(AD15, "the clock is the tree"), so at an item that the tree orders before every other
`Transform` of the timeline (`_table_free`), and in a timeline with no `Transform` at all,
a handle stands for itself and the morph's question is answered from what the compile
already holds. A replacement's write into a plain group is `AD14`'s on trunk, which
refuses an owner Manim wrote into, so "nothing written" is trunk's answer too.

Each seam takes the compile asking (`compiler`: the timeline's items, their order and the
record of the clips written) and the item or play in context. `Transform` asks them while
the compile plans and checks it (`Animation._plan`, `Animation._check`); the hand-over,
which sets the morph up, has no compile, so it sets up from the handles as authored and
`_plan` confirms that the lens agrees (`Transform._asked`).
"""

from __future__ import annotations


class WaitsForLens(NotImplementedError):
    """A seam's answer needs V3's per-item table, which is not built yet. Each seam raises
    its own subclass (`WAITING`), so a test can name the one it waits for."""

    seam = ""


WAITING = {name: type(f"WaitsForLens_{name}", (WaitsForLens,), {"seam": name})
           for name in ("stands_for", "members_at", "writers", "reads", "unordered")}


def stands_for(compiler, item, handle) -> list:
    """What `handle` stands for when `item` begins: `[handle]`, or, for a member `m` of a
    finished `Transform`'s source, its results (handles drawn by the morph's nodes, held at
    their end: `results.Result`).

    AD15: "Each drawable `m` of `a`'s family stands, after the transform, for the results
    aligned from it; a collection stands for its members as they then stand" (the table's
    `m → its results`)."""
    if _table_free(compiler, item):
        return [handle]
    raise WAITING["stands_for"]("what a handle stands for at an item waits for V3's lens (AD15)")


def members_at(compiler, item, group) -> list:
    """The members the plain group `group` holds when `item` begins, each replacement's
    write in force.

    AD15: "`in g: p → t`, for each `ReplacementTransform` whose clean-up wrote into a
    plain group `g`"."""
    if _table_free(compiler, item):
        return list(group.submobjects)
    raise WAITING["members_at"]("what a plain group holds at an item waits for V3's lens (AD15)")


def writers(compiler, item, node) -> list[tuple]:
    """The writers of `node`, a node of a result, by a clip the tree does not order before
    `item`: `(writer, property)` for each clip, `writer` None for a clip no item recorded
    (a raw clip of the core, which the compile's record does not list).

    AD15: "Every resolution of an item's handles to nodes reads through it": an item writes
    a result where its handles resolve to it."""
    if not _table_free(compiler, item):
        raise WAITING["writers"]("the writers of a result's nodes during an item wait for V3's lens (AD15)")
    out = []
    for prop in dict.fromkeys(type(node)._prop_names().values()):
        clips = node.clips(prop)
        if not clips:
            continue
        recs = compiler.written.get((id(node), prop), [])
        for leaf, by, _, _ in recs:
            if not compiler.before(leaf, item):
                out.extend((w, prop) for w in by)
        if len(clips) > len(recs):  # a result's node is a morph's: the compile writes it only by its record
            out.append((None, prop))
    return list(dict.fromkeys(out))


def reads(compiler, reader, play) -> bool:
    """Whether `reader` reads a result of `play`, a `Transform`: an item of the timeline that
    names a handle, or a node whose own expressions read live state (a follow, a live read
    in its base, a clip no item recorded), which reads at every instant.

    AD15: "`.animate` chains and live reads go through the table below, and so read the
    results, which is Manim's answer"."""
    from palladion.timeline.animation import Item

    if _table_free(compiler, reader if isinstance(reader, Item) else None):
        return False
    raise WAITING["reads"]("whether an item reads a Transform's results waits for V3's lens (AD15)")


def unordered(compiler, play) -> list:
    """The items the tree does not order against `play`, a `Transform`, that name or reach a
    member of its source's family (each refused by name, with the `Sequential` that orders
    them). Its own groups, the members it holds and its copies are not among them.

    AD15: "An item that names or reaches a member of `a`'s family and that the tree does not
    order against the transform is refused, naming both and the `Sequential` that orders
    them"."""
    beside = [x for x in compiler.items if names(x) and not related(compiler, x, play)
              and not compiler.before(x, play) and not compiler.before(play, x)]
    if all(_table_free(compiler, x) for x in beside):
        return []
    raise WAITING["unordered"]("which items beside a Transform reach its source waits for V3's lens (AD15)")


def _table_free(compiler, item) -> bool:
    """Whether no `Transform` of the timeline other than `item` can be in force at `item`
    or beside it: the tree orders each after `item` (`item` None: at every instant, so
    the timeline holds none)."""
    from .transform import Transform

    return all(x is item or (item is not None and compiler.before(item, x))
               for x in compiler.items if isinstance(x, Transform))


def names(item) -> list:
    """The handles `item` names: a leaf's own, a group's suspended `group`."""
    from palladion.mobject.handle import Mobject
    from palladion.timeline.animation import Animation

    if not isinstance(item, Animation):
        return []
    if getattr(item, "animations", None) is not None:
        hs = [getattr(item, "group", None)]
    else:
        hs = item._handles()
    return [h for h in hs if isinstance(h, Mobject)]


def related(compiler, x, play) -> bool:
    """Whether `x` is `play`, a copy of it (a wrapper's stand-in), or a group that holds it."""
    y = x
    while y is not None:
        if y is play:
            return True
        y = y.__dict__.get("_copy_of")
    place = compiler.places.get(id(play))
    while place is not None and place.parent is not None:
        if place.parent is x:
            return True
        place = compiler.places.get(id(place.parent))
    return False


__all__ = ["WAITING", "WaitsForLens", "members_at", "reads", "stands_for", "unordered", "writers"]
