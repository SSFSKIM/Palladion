"""What a source stands for at a timeline item (C3 AD15; V5): the SDK's one answer, the
seam V3's per-item table takes over.

After `Transform(a, b)` each drawable of `a`'s family stands, for every item the tree
orders after the transform, for its result: a Morph node of the transform's own, held at
its end (`Result`). `a` as authored never changes (AD2), and `b` is never `a`'s. This first
cut answers for two kinds of item that name the handle `a` itself (`stands_for`): a later
`Transform` of it, whose source is the earlier transform's results (`results_tree`), pair
by pair in that transform's aligned tree, so the build aligns the earlier morph's aligned
points (V2's held endpoint); and a plain `FadeOut(a)`, which fades the results by their
node opacity (`results`). Every other item that names a member of `a`'s family after the
transform, or beside it, is refused by name (`check`), as is any write on a result's node
by another item: what such an item reads of `a` is the results, and reading them is the
per-item lens's (V3's table: `m -> its results` for each item).

**Order at the hand-over.** The hand-over prepares the timeline's items in authored
order (preorder), after a pass that asks every item `_members_needed`, and with no
compiler. An item that asks is stamped when that pass lists it (`listed`), and a transform also
when it is set up (`prepared`), from one counter; a transform of the same handle set up
after the asking item was listed was set up in this hand-over, before it, so it is the
one the handle stands for (the latest such). The compile then proves the order from the tree (`check`): a link the tree
does not order after the one it follows is refused, naming both.
"""

from __future__ import annotations

import itertools
import weakref

from .family import _Mob

_CLOCK = itertools.count(1)
_LISTED: dict[int, weakref.ref] = {}  # id(transform) -> the transform, while it lives


def listed(item, transform: bool = False) -> None:
    """Stamps `item` as listed by this hand-over's first pass (`_members_needed`); a
    `transform` is also one a handle may stand for."""
    item._listed_at = next(_CLOCK)
    if transform:
        key = id(item)
        _LISTED[key] = weakref.ref(item, lambda r, key=key: _LISTED.pop(key, None))


def prepared(t) -> None:
    """Stamps `t` as set up, so a later link of its source finds it (`earlier`)."""
    t._prepared_at = next(_CLOCK)


def stands_for(item, handle):
    """The transform whose results `handle` stands for when `item` begins: the transform
    of that handle set up last in this hand-over before `item` (the module's docstring),
    or None, where `handle` stands for itself."""
    since = item.__dict__.get("_listed_at")
    if since is None:
        return None
    best = None
    for ref in list(_LISTED.values()):
        o = ref()
        if o is None or o is item or getattr(o, "mobject", None) is not handle:
            continue
        at = o.__dict__.get("_prepared_at", 0)
        if at > since and (best is None or at > best._prepared_at):
            best = o
    return best


class Result:
    """A drawable a `Transform` leaves in its source's place: pair `index`'s Morph node,
    held at its end, as the end of a later morph (`End.handle`). It has its own points
    (the morph's aligned terminal geometry) and no members."""

    def __init__(self, transform, index: int, node):
        self.transform, self.index, self.node = transform, index, node

    @property
    def submobjects(self) -> list:
        return []

    def _has_own_points(self) -> bool:
        return True

    def paint(self, prop: str):
        """The paint `prop` the bake holds at the morph's last progress: the pair's two
        ends' values at the progress the rate function ends on (its final value), as the
        bake interpolates them; None where an end's value is not a number."""
        from .morphing import _paint_of

        pairs = self.transform._ready()
        pr = pairs[self.index]
        r = float(self.transform._progress(1.0, self.index, len(pairs)))
        s, e = _paint_of(pr.source, prop), _paint_of(pr.target, prop)
        if isinstance(s, tuple) and isinstance(e, tuple):
            if not all(isinstance(x, (int, float)) for x in (*s, *e)):
                return None
            return tuple((1 - r) * float(x) + r * float(y) for x, y in zip(s, e, strict=True))
        if isinstance(s, (int, float)) and isinstance(e, (int, float)):
            return (1 - r) * float(s) + r * float(e)
        return None

    def __repr__(self) -> str:
        t = self.transform
        site = getattr(t, "site", None)
        at = f" at {site[0]}:{site[1]}" if site is not None else ""
        return f"the result {self.index} of {type(t).__name__}{at} (of {t.mobject!r})"


def results(t) -> list:
    """`t`'s results' nodes, in Manim's order of its source's members."""
    return list(t._nodes)


def results_tree(t) -> _Mob:
    """`t`'s results as a family for the next link: `t`'s aligned source tree (groups and
    padding as Manim's alignment leaves them), each member with points its pair's
    `Result`, in Manim's order (pre-order, as `family._with_points` zips them)."""
    nodes = t._nodes
    index = itertools.count()

    def walk(m: _Mob) -> _Mob:
        h = m.handle
        if m.points:
            i = next(index)
            h = Result(t, i, nodes[i])
        return _Mob(h, m.points, [walk(k) for k in m.kids])

    out = walk(t._aligned)
    if next(index) != len(nodes):
        raise AssertionError(f"internal: {type(t).__name__}'s results tree and its {len(nodes)} pairs differ")
    return out


def check(t, compiler) -> None:
    """After emission, for `t`, a `Transform` of `a`: the link it follows is ordered before
    it by the tree, and every other item that names a member of `a`'s family is ordered
    before `t` (the module's docstring), else refused, naming both."""
    from palladion.mobject.handle import Mobject, family_nodes
    from palladion.timeline.animation import Animation

    what = type(t).__name__
    a = t.mobject
    here = _at(t)
    prior = t.__dict__.get("_earlier")
    if prior is not None and not compiler.before(prior, t):
        _unordered(t, prior)
    family = {id(n) for n in family_nodes([a], what)}
    mine = {id(n) for n in t._nodes}
    for (nid, prop), writers in compiler.authors.items():  # a result's node is written by its reader only
        if nid not in mine:
            continue
        for w in writers:
            if w is t or (w is not None and _reader_of(w, t)):
                continue
            paint = prop in ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")
            why = ("paint written on a result after its morph waits for the engine to keep it (V2's paint cure): "
                   "write ReplacementTransform(a, b) and paint b, its target") if paint else (
                "a result is reached through its source, which stands for it, and an item other than FadeOut or a "
                "later Transform of the source waits for the per-item lens (C3 AD15, V3's table): write "
                "ReplacementTransform(a, b) and animate b, its target")
            raise NotImplementedError(f"{type(w).__name__}{_at(w)} writes {prop} on a result of {what}{here} "
                                      f"(of {a!r}): {why}")
    for it in compiler.items:
        if it is t or not isinstance(it, Animation) or getattr(it, "animations", None):
            continue
        handles = [h for h in it._handles() if isinstance(h, Mobject)]
        if not any(id(n) in family for n in family_nodes(handles, type(it).__name__)):
            continue
        if compiler.before(it, t):
            continue
        if isinstance(it, type(t)) and it.mobject is a:  # a link of the chain
            if not compiler.before(t, it):
                _unordered(it, t)
            continue
        if _reader_of(it, t):  # a FadeOut of the source, of these results
            if not compiler.before(t, it):
                _unordered(it, t)
            continue
        if not compiler.before(t, it):
            _unordered(it, t)
        name = type(it).__name__
        raise NotImplementedError(
            f"{name}{_at(it)} names {a!r}, or a member of its family, after {what}{here} morphed it: from then on "
            f"{a!r} stands for that morph's results, and an item that reads them, other than a later {what} of "
            f"the same source, waits for the per-item lens (C3 AD15, V3's table). Write ReplacementTransform(a, b) "
            f"for the morph and then {name} on b, its target, which stands where the results do")


def _reader_of(item, t) -> bool:
    """Whether `item` reads `t`'s results through its source (it asked `stands_for` and
    was answered `t`, or a copy of it that shares its pairs)."""
    got = item.__dict__.get("_standing")
    return got is not None and got._nodes is t._nodes


def _unordered(it, t) -> None:
    raise NotImplementedError(
        f"{type(it).__name__}{_at(it)} and {type(t).__name__}{_at(t)} both name {t.mobject!r}, and the timeline "
        f"does not order them: a {type(t).__name__}'s source stands for its results only for what the tree orders "
        "after it. Write the two in a Sequential, one after the other, as Manim plays them")


def _at(item) -> str:
    site = getattr(item, "site", None)
    return f" at {site[0]}:{site[1]}" if site is not None and site[1] > 0 else ""


__all__ = ["Result", "check", "listed", "prepared", "results", "results_tree", "stands_for"]
