"""The questions `Transform` asks of V3's per-item table (C3 AD15; V5): one seam each.

AD15 makes `Transform(a, b)`'s source stand for the morph's results after the play. What a
handle reaches after a play, and what a live read reaches, resolve through V3's per-item
table and its one accessor (the lens), never through a walk of families standing in for it.
Until the lens lands, each function here is the one place a question is asked, and raises
`WaitsForLens` where its answer needs the table.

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
           for name in ("stands_for", "members_at", "reads")}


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


def reads(compiler, node, play) -> bool:
    """Whether `node`, which reads live state at every instant (a follow, a live read in its
    base, a clip no item recorded: `transform._live_readers`), reads a result of `play`, a
    `Transform`. The lens will answer it from V3's reverse index by authored node
    (`substituted(node)` or its equal): which `Transform`s make the node a read reaches stand
    for results, and from which finish. An item after or beside the play reads through its
    handles, which resolve at the item (`stands_for`).

    AD15: "`.animate` chains and live reads go through the table below, and so read the
    results, which is Manim's answer"."""
    if _table_free(compiler, None):
        return False
    raise WAITING["reads"]("whether a live read reaches a Transform's results waits for V3's lens (AD15)")


def _table_free(compiler, item) -> bool:
    """Whether no `Transform` of the timeline other than `item` can be in force at `item`
    or beside it: the tree orders each after `item` (`item` None: at every instant, so
    the timeline holds none)."""
    from .transform import Transform

    return all(x is item or (item is not None and compiler.before(item, x))
               for x in compiler.items if isinstance(x, Transform))


__all__ = ["WAITING", "WaitsForLens", "members_at", "reads", "stands_for"]
