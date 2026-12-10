"""What a source stands for at a timeline item (C3 AD15; V5): the SDK's one answer, the
seam V3's per-item table takes over.

After `Transform(a, b)` each drawable of `a`'s family stands, for every item the tree
orders after the transform, for its result: a Morph node of the transform's own, held at
its end (`Result`). `a` as authored never changes (AD2), and `b` is never `a`'s. This first
cut answers for two kinds of item that name the handle `a` itself (`stands_for`): a later
`Transform` of it, whose source is the earlier transform's results (`results_tree`), pair
by pair in that transform's aligned tree, so the build aligns the earlier morph's aligned
points (V2's held endpoint); a plain `FadeOut(a)`, which fades the results by their node
opacity (`results`); and an `Indicate(a)` of a result of one pair (`view`), whose paint
shows on the result after its morph ends (V2's paint head, schema 21).

**Closed by default.** Until the per-item lens (V3's table: `m -> its results` for each
item), every route by which something after the transform reaches a member of `a`'s
family is refused by one text (`_refuse`), unless the use is on the allow list the goldens
cover (`_allowed`): an item that names the member (its subject, its target, a point or a
path it reads, a collection that holds it, a wrapper's stand-in: `routes`, before any clip
is written), an expression that reads it (a follow, `always`, a live read in a base or a
clip: `reads`, after), and a writer of a result's node. Around the play itself: the target
holds still while it runs (`hold_still`), and the source is drawn by the scene, not inside
an owner with a node (`refuse_inner`), and follows nothing (`refuse_followers`).

**Order at the hand-over.** The hand-over prepares the timeline's items in authored
order (preorder), after a pass that asks every item `_members_needed`, and with no
compiler. An item that asks is stamped when that pass lists it (`listed`), and a transform also
when it is set up (`prepared`), from one counter; a transform of the same handle set up
after the asking item was listed was set up in this hand-over, before it, so it is the
one the handle stands for (the latest such). The compile then proves the order from the tree (`routes`): a link the tree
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
        ends' values where the bake samples them, at the progress the rate function ends
        on (its final value), as the bake interpolates them; None where an end's value is
        not a number."""
        pairs = self.transform._ready()
        pr = pairs[self.index]
        r = float(self.transform._progress(1.0, self.index, len(pairs)))
        s, e = self._sampled(pr.source, prop), self._sampled(pr.target, prop)
        if isinstance(s, tuple) and isinstance(e, tuple):
            if not all(isinstance(x, (int, float)) for x in (*s, *e)):
                return None
            return tuple((1 - r) * float(x) + r * float(y) for x, y in zip(s, e, strict=True))
        if isinstance(s, (int, float)) and isinstance(e, (int, float)):
            return (1 - r) * float(s) + r * float(e)
        return None

    def _sampled(self, end, prop: str):
        """An end's paint `prop` as the earlier bake samples it: its authored value where
        no clip writes it, else the value the timeline holds when the transform starts
        (`Compiler.held`), which is the value at its end too, since its target holds still
        while it plays (`hold_still`) and its source is read at its start; refused where
        the compile cannot prove that value."""
        from .morphing import _paint_of

        node = None if end.point or isinstance(end.handle, Result) else getattr(end.handle, "node", None)
        if node is None or not node.clips(prop):
            return _paint_of(end, prop)
        t = self.transform
        compiler = t.__dict__.get("_compiler")
        got = None if compiler is None else compiler.held(node, prop, at=t._held_at)
        if got is None:
            raise NotImplementedError(
                f"{type(t).__name__}{_at(t)}: an animation changes the {prop} of {end.handle!r}, an end of it, to a "
                "value the compile cannot prove where the morph samples it (an expression, a spring, or a clip the "
                f"timeline does not order against it), and a later {type(t).__name__} of its source starts from that "
                f"paint: change it with a plain animation the Sequential orders before the {type(t).__name__}")
        return got[0] if len(got) == 1 else tuple(got)

    def __repr__(self) -> str:
        t = self.transform
        site = getattr(t, "site", None)
        at = f" at {site[0]}:{site[1]}" if site is not None else ""
        return f"the result {self.index} of {type(t).__name__}{at} (of {t.mobject!r})"


def view(t):
    """A handle that draws `t`'s result where it is one pair whose target end is a
    drawable of the target: a copy of that drawable (the result's terminal shape and
    place, which a box read with an item in context answers, AD15) whose node is the
    result's Morph node, so an animation recorded on it (`Indicate`) writes the result.
    None otherwise."""
    pairs = t._ready()
    if len(pairs) != 1:
        return None
    end = pairs[0].target
    h = end.handle
    if end.faded or end.point or not hasattr(h, "copy") or h.submobjects:
        return None
    v = h.copy()
    v.node = t._nodes[0]
    return v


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


def routes(t, compiler) -> None:
    """Before any clip is written, for `t`, a `Transform` of `a`: every item that names a
    member of `a`'s family (a subject, a target, a point or path it reads, a collection
    that holds the member, a wrapper's or group's stand-in) is ordered before `t`, or is
    on the allow list the goldens cover and names it only as that use (`_allowed`); else
    refused by the one text (`_refuse`). The link `t` follows is ordered before it."""
    from palladion.mobject.handle import Mobject, family_nodes
    from palladion.timeline.animation import Animation

    a = t.mobject
    prior = t.__dict__.get("_earlier")
    if prior is not None and not compiler.before(_played(compiler, prior), t):
        _unordered(t, prior)
    family = _family(t)
    for it in compiler.items:
        if it is t or not isinstance(it, Animation):
            continue
        if getattr(it, "animations", None) is not None:  # a group: its members are items too; its own group
            handles = [g for g in (getattr(it, "group", None),) if isinstance(g, Mobject)]
        else:
            handles = [h for h in it._handles() if isinstance(h, Mobject)]
        exempt = a if _allowed(it, t, compiler) else None
        for h in handles:
            if h is exempt:
                continue
            hit = next((n for n in family_nodes([h], type(it).__name__) if id(n) in family), None)
            if hit is None:
                continue
            if compiler.before(it, t):
                break
            if not compiler.before(t, it):
                _unordered(it, t)
            _refuse(t, f"{type(it).__name__}{_at(it)}", family[id(hit)])
        else:
            if exempt is not None and not compiler.before(it, t) and not compiler.before(t, it):
                _unordered(it, t)


def reads(t, compiler) -> None:
    """After every clip is written, for `t`: nothing reads a member of `a`'s family
    through an expression (a follow, `always`, a live read in a base, or in a clip that
    the tree does not order before `t`), and nothing but `t` and the items on the allow
    list writes a result's node; else refused by the one text (`_refuse`)."""
    from palladion.timeline.presence import _read_targets, _stated_exprs

    family = _family(t)
    mine = {id(n) for n in t._nodes}
    for (nid, prop), writers in compiler.authors.items():  # a result's node: its transform and its readers
        if nid in mine:
            for w in writers:
                if w is not t and not (w is not None and _allowed(w, t, compiler)):
                    _refuse(t, f"{type(w).__name__}{_at(w)}, writing {prop} on a result,", "a result")
    for n in _scanned(compiler):
        if id(n) in family or n.type_name in _OWN:
            continue  # the source's own (`refuse_followers`), and the morph's own ends
        for r in _read_targets(_stated_exprs(n)):
            if id(r.node) in family:
                _refuse(t, f"the base of {_name(n)} (a follow, or a live read)", family[id(r.node)])
        names = _prop_names(n)
        for c in n.clips():
            hit = next((r.node for r in _read_targets(_clip_exprs(c)) if id(r.node) in family), None)
            if hit is None:
                continue
            prop = names[id(c.prop)]
            same = n.clips(prop)
            recs = compiler.written.get((id(n), prop), [])
            k = next(i for i, x in enumerate(same) if x is c)
            by = recs[k][1] if k < len(recs) and len(recs) == len(same) else ()
            if by and all(w is t or compiler.before(w, t) for w in by):
                continue
            who = ", ".join(f"{type(w).__name__}{_at(w)}" for w in by) or f"a clip on {_name(n)}"
            _refuse(t, f"{who}, reading it live,", family[id(hit)])


def refuse_followers(t) -> None:
    """At the hand-over: a member of the source's family that follows something (an
    `always` placement, a live read in its base) is refused. Manim resumes the source's
    updaters on its new shape; a result does not inherit the binding."""
    from palladion.mobject.handle import family_nodes
    from palladion.timeline.compile import _follows, _followed

    what = type(t).__name__
    for n in family_nodes([t.mobject], what):
        props = _followed(n) + (["points"] if _follows(n, "geometry") else [])
        if props:
            raise NotImplementedError(
                f"{what}{_at(t)}: {_name(n)}, of its source {t.mobject!r}, follows something ({', '.join(props)}: "
                "an always placement, or a live read in its base), which Manim keeps on the source's new shape and "
                "a result does not inherit. Write ReplacementTransform(a, b) and put the binding on b "
                "(b.always.next_to(...))")


def refuse_inner(t) -> None:
    """At the hand-over: a member of the source's family drawn inside an owner that has a
    node of its own (a part or letter of an equation or text, a member of a card, a layout
    container or axes) is refused: that node does not parent the results. A plain group
    has no node, so its members are the scene's."""
    from palladion.mobject.handle import family_nodes
    from palladion.mobject.membership import _is_root

    what = type(t).__name__
    nodes = family_nodes([t.mobject], what)
    ids = {id(n) for n in nodes}
    for n in nodes:
        p = n.parent
        if p is not None and not _is_root(p) and id(p) not in ids:
            raise NotImplementedError(
                f"{what}{_at(t)}: {_name(n)}, of its source {t.mobject!r}, is drawn inside {_name(p)}, an owner with "
                "a node of its own (a part or letter of an equation or text, a member of a card, a layout container "
                "or axes), which would not parent the results. Write ReplacementTransform(a, b)")


def hold_still(t, compiler) -> None:
    """After every clip is written: the target holds still while `t` plays. Manim copies
    it when the play begins and the build reads it where the play ends, so a clip on a
    node of its family, or of an owner that draws it, that the tree does not order before
    or after `t` is refused, whatever writes it, and so is one of those nodes following
    something (a live read in its base)."""
    from palladion.mobject.handle import family_nodes
    from palladion.mobject.membership import _is_root
    from palladion.timeline.compile import _follows, _followed

    what = type(t).__name__
    held, seen = [], set()
    for n in family_nodes([t.target_mobject], what):
        while n is not None and not _is_root(n) and n.type_name not in _OWN_GROUPS and id(n) not in seen:
            seen.add(id(n))
            held.append(n)
            n = n.parent
    ids = {id(n): n for n in held}
    for (nid, prop), writers in compiler.authors.items():
        if nid not in ids:
            continue
        for w in writers:
            if w is t or w is None or compiler.before(w, t) or compiler.before(t, w):
                continue
            raise NotImplementedError(
                f"{type(w).__name__}{_at(w)} changes {_name(ids[nid])} ({prop}) while {what}{_at(t)} plays, and that "
                f"is its target {t.target_mobject!r}, which Manim copies when the play begins: hold the target still "
                f"while it plays; change it before the {what} or after it, in a Sequential")
    for n in held:
        props = _followed(n) + (["points"] if _follows(n, "geometry") else [])
        if props:
            raise NotImplementedError(
                f"{what}{_at(t)}: its target {t.target_mobject!r} follows something ({_name(n)}: {', '.join(props)}), "
                "so it may move while the play runs, and Manim copies it when the play begins: place the target "
                "once (next_to before the timeline, not always), or follow it after the play")


def writers_of_results(t, compiler):
    """The item that owns `t`'s results' read-only nodes for this compile: `t`, or, where
    a plain `FadeOut` reads them through the source, the nearest item of the tree that
    holds `t` and every such fade, so the fade writes their opacity as well
    (`handle.read_only`); `reads` refuses by name any other writer of them."""
    readers = [it for it in compiler.items if it is not t and _reader_of(it, t) and _allowed(it, t, compiler)]
    if not readers:
        return t
    chain, x = [], t
    while x is not None:
        chain.append(x)
        x = compiler.places[id(x)].parent
    k = 0
    for it in readers:
        x = it
        while not any(x is c for c in chain):
            x = compiler.places[id(x)].parent
        k = max(k, next(i for i, c in enumerate(chain) if c is x))
    return chain[k]


def _allowed(item, t, compiler) -> bool:
    """Whether `item` is on the allow list for `t`'s results (the goldens cover it), and
    then names the source as that use only: a later `Transform` that takes the source as
    its source, or a plain `FadeOut` or an `Indicate` (of one pair, `view`) that reads
    the results of `t` or of a later link of the chain the tree orders after `t`
    (`stands_for`), played as it was written (no
    wrapper's stand-in) and not a member of a lagged group."""
    from palladion.timeline.composition import AnimationGroup, Succession

    if isinstance(item, type(t)) and item.mobject is t.mobject:
        return True
    read = item.__dict__.get("_standing")
    if read is None or item.__dict__.get("_copy_of") is not None:
        return False
    if not _reader_of(item, t) and not (read.mobject is t.mobject and compiler.before(t, _played(compiler, read))):
        return False
    place = compiler.places.get(id(item))
    parent = None if place is None else place.parent
    return isinstance(parent, Succession) or not isinstance(parent, AnimationGroup)


def _refuse(t, use: str, member) -> None:
    a = t.mobject
    member = member if isinstance(member, str) else repr(member)
    raise NotImplementedError(
        f"{use} reaches {member}, of {a!r}, after Transform{_at(t)}: from then on {a!r} stands for that "
        "Transform's results, and until the per-item lens (C3 AD15, V3's table) only a later Transform of it, a "
        "plain FadeOut of it and an Indicate of a result of one pair read them. Write ReplacementTransform(a, b) for "
        "the morph and name b afterwards")


def _family(t) -> dict:
    """Node id -> the handle of `t.mobject`'s family that draws it."""
    from palladion.mobject.handle import Mobject, family_nodes

    out, stack = {}, [t.mobject]
    while stack:
        h = stack.pop()
        if not isinstance(h, Mobject):
            continue
        if h.node is not None:
            out.setdefault(id(h.node), h)
        stack.extend(h.submobjects)
    for n in family_nodes([t.mobject], type(t).__name__):
        out.setdefault(id(n), t.mobject)
    return out


def _scanned(compiler) -> list:
    """Every node the compile may emit: the scene's tree and the trees outside it that
    the timeline names (`Compiler.outside`), once per compile."""
    from palladion.timeline.presence import _subtree

    got = compiler.__dict__.get("_standing_scanned")
    if got is None:
        got, seen = [], set()
        for top in [compiler.core.root, *compiler.outside()]:
            for n in _subtree(top):
                if id(n) not in seen:
                    seen.add(id(n))
                    got.append(n)
        compiler.__dict__["_standing_scanned"] = got
    return got


def _prop_names(n) -> dict:
    """id(Prop) -> its name, for the animatable properties of `n`'s class."""
    from palladion.core.nodes import Prop

    return {id(v): k for cls in type(n).__mro__ for k, v in vars(cls).items() if isinstance(v, Prop)}


def _clip_exprs(c) -> list:
    from palladion.expr import Expr

    out = []
    for v in (c.start, c.end, c.expr, c.rate, c.spring):
        out.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
    return out


def _name(n) -> str:
    return n.key or n.type_name or type(n).__name__


# The morph's own nodes that read its ends (a point at a member's centre, a faded copy).
_OWN = ("MorphPoint", "MorphFaded")
_OWN_GROUPS = ("MorphPoints",)


def _played(compiler, t):
    """The item the compile plays for `t`: `t`, or the stand-in a wrapper plays in its
    place (a copy whose provenance leads to `t`)."""
    if id(t) in compiler.places:
        return t
    for x in compiler.items:
        y = x
        while y is not None:
            if y is t:
                return x
            y = y.__dict__.get("_copy_of")
    return t


def _reader_of(item, t) -> bool:
    """Whether `item` reads `t`'s results through its source (it asked `stands_for` and
    was answered `t`, or a copy of it that shares its pairs)."""
    got = item.__dict__.get("_standing")
    return got is not None and got._nodes is t._nodes


def _unordered(it, t) -> None:
    """Refuses `it` and `t`, a `Transform`, which both name its source and which the tree
    does not order, naming the Sequential that builds for each order."""
    what, name = type(t).__name__, type(it).__name__
    if isinstance(it, type(t)) and it.mobject is t.mobject:  # two links: either order is a chain
        form = (f"in the order meant (either builds): Sequential({what}(a, b), {name}(a, c))")
    else:
        form = (f"Sequential({name}(a), {what}(a, b)) for {name} first, or Sequential(ReplacementTransform(a, b), "
                f"{name}(b)) for it after the morph")
    raise NotImplementedError(
        f"{name}{_at(it)} and {what}{_at(t)} both name {t.mobject!r}, and the timeline does not order them: a "
        f"{what}'s source stands for its results only for what the tree orders after it. Write the two in a "
        f"Sequential{',' if form.startswith('in') else ':'} {form}")


def _at(item) -> str:
    site = getattr(item, "site", None)
    return f" at {site[0]}:{site[1]}" if site is not None and site[1] > 0 else ""


__all__ = ["Result", "hold_still", "listed", "prepared", "reads", "refuse_followers", "refuse_inner", "results",
           "results_tree", "routes", "stands_for", "writers_of_results"]
