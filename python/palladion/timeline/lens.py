"""What an authored handle stands for when a timeline item begins (AD15).

A replacement edits an owner's list: after `ReplacementTransform(p, t)`, a listed `VGroup(p, r)` stands for `t` and `r`.
Keep the edits keyed by identity, not by drawable node: an object can be in two lists when only one of them is edited.
While it runs `t` is already in `p`'s place, so `p` itself stands for `t`, and so does its slot in a list; an action of
`p` or of the list that begins meanwhile acts on `t`. Nothing here changes an authored handle.

What a `Transform` makes of an object stays that object's (`shapes.py`). Two things of it are known only here: whether
each of its members has a fill now, and what draws an object that drew nothing before.
"""

from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass

from palladion.mobject.collection import projection as _group
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import members_now


@dataclass(frozen=True, eq=False)
class Stands:
    tree: Mobject
    nodes: tuple
    via: tuple


def _site(item):
    path, line = item.site[:2]
    return f"{type(item).__name__} at {path}:{line}"


def _family(root):
    seen, stack = set(), [root]
    while stack:
        h = stack.pop()
        if id(h) not in seen:
            seen.add(id(h))
            yield h
            stack.extend(reversed(members_now(h)))


class Lens:
    """One compile's history of the lists its replacements edit; consumers may ask about any point of it."""

    def __init__(self, compiler):
        self.compiler = compiler
        self._restore: list[tuple] = []
        self._bound: list[tuple] = []
        self._origins: dict[int, tuple] = {}
        self._replacing: dict[int, list] = {}  # handle id -> the replacements of it
        for it in compiler.items:
            if _replaces(it) and getattr(it, "_between", None) is None:
                self._replacing.setdefault(id(it.mobject), []).append(it)
        # What a `set(placement=...)` puts back, and what goes beside a layout of those once one of its items stands apart.
        self._put_back = {id(h) for it in compiler.items for targets in vars(it).get("_placements", ()) for h, _ in targets}
        self._besides: dict[int, Mobject] = {}

    def _origin(self, h):
        return self._origins[id(h)][1] if id(h) in self._origins else h

    def _in_place(self, item, h, inside=()) -> tuple:
        """What stands in the place of `h` as `item` begins, the target of a replacement of it that runs then, and the
        replacements that say so, `inside` among them: what one of them put there may hold what it took away."""
        while (play := next((r for r in self._replacing.get(id(h), ()) if not any(r is x for x in inside)
                             and self._runs(r, item)), None)) is not None:
            inside = (*inside, play)
            h = play.target_mobject
        return h, inside

    def _runs(self, play, item) -> bool:
        """Whether `item` begins while `play`, another one, runs, and what `play` puts in the other's place has it by
        then. What puts one thing in another's place finds both as they are, though another such play begins with it."""
        shapes = self.compiler.shapes
        return not (play is item or self.compiler._holds(play, item) or self.compiler._holds(item, play)
                    or shapes.began(item, play) or shapes.over(play, item) or shapes.beside(play)
                    or (_replaces(item) or getattr(item, "_changes_shape", False) or hasattr(item, "_takes_place_of"))
                    and not shapes.began(play, item))

    def at(self, item, handle, *, kind="start"):
        """Resolve lists and members separately: another collection still holds its original identity."""
        from .owners import held_selection

        root = self._origin(handle)
        if getattr(item, "_layout_calls", None) and any(
                self.compiler.shapes.last_of(h, item) is not None for h in _family(root)):
            raise NotImplementedError(
                f"TRANSFORM_OWNER: {_site(item)} sets the slots of {root!r} after a Transform of one of its items, and a "
                "layout gives each item the room of the shape it was made with. Play the pose before the Transform, or "
                "move the items themselves (`item.animate.shift(...)`).")
        via, answers, seen = {}, {}, set()

        def resolve(h, inside=()):
            origin, inside = self._in_place(item, self._origin(h), inside)
            key = (id(origin), *map(id, inside))
            if key in answers:
                return answers[key]
            if key in seen:
                raise RuntimeError("a cycle in a substituted family")
            seen.add(key)
            held = held_selection(origin, lambda h: self.compiler.owners.held(item, h, kind))
            old = tuple(members_now(origin))
            children = old
            if held is not None:
                if origin.node is not None and held.changed and not stands_apart(origin, item):
                    raise NotImplementedError(
                        f"OWNER_REPLACED: {_site(item)} reads a changed owner with its own node. "
                        "Name a VGroup of the replacement target and the remaining members instead.")
                children = held.members
                via.update((id(e.item), e.item) for e in held.edges)
            children = (*children, *self.compiler.shapes.drawn_for(item, origin))
            now = tuple(resolve(k, inside) for k in children)
            if len(old) == len(now) and all(a is b for a, b in zip(old, now)):
                view = origin
            elif origin.node is None or stands_apart(origin, item):
                view = _group(origin, now)
                self._origins[id(view)] = (view, origin)
                if origin.node is not None and id(origin) in self._put_back:
                    from palladion.mobject.pose import Beside

                    if id(origin) not in self._besides:
                        self._besides[id(origin)] = Beside(origin, self.compiler)
                    self._besides[id(origin)].stand_beside(view, item)
            elif getattr(item, "_layout_calls", None):
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} sets the slots of {origin!r} after a ReplacementTransform of one of "
                    "its items, whose new shape stands where the target stood and has no slot. Play the pose before the "
                    "transform, or move the items themselves (`item.animate.shift(...)`).")
            else:
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} reaches a changed member of {origin!r} "
                    "which has its own node. Transform the whole owner instead.")
            answers[key] = view
            seen.remove(key)
            return view

        tree = resolve(root)
        return Stands(tree, tuple(tree.family_nodes()), tuple(via.values()))

    def view(self, item, handle, *, kind="start"):
        return self.at(item, handle, kind=kind).tree

    def prepare(self, item):
        """Keep projected operands through planning, emission and checking.

        The list model must see authored handles, both before planning and
        at presence. Products of the preparation live until the transaction
        ends; projected operands are restored before the second model run.
        """
        from palladion.mobject.handle import settling

        old = vars(item).copy()
        self._restore.append((item, old))

        for h in _operands(item):
            self.compiler.shapes.settle(item, h)
        views = {id(h): self.view(item, h) for h in _operands(item)}
        changed = any(id(v) != key for key, v in views.items())
        if not _can_prepare(item):
            if changed:
                raise NotImplementedError(
                    f"TRANSFORM_CONSUMER: {_site(item)} uses a prebuilt shape or copy of an object one of whose "
                    "members was replaced. Name a VGroup of the replacement's target and the other members.")
            return

        if (check := getattr(item, "_check_view_operands", None)) is not None:
            check(views)
        if (check := getattr(item, "_check_view_defaults", None)) is not None:
            check(views[id(item.mobject)])
        with settling():
            replay = getattr(item, "_replay_views", None)
            if replay is not None and (changed or item._says_anew()):
                replay(views)
            if changed:
                operands = {k: v for k, v in old.items() if id(v) in views and views[id(v)] is not v}
                self._bound.append((item, operands, old["mobjects"]))
                # Stage compile-local views, never author new operands on a played item.
                vars(item)["mobjects"] = tuple(views.get(id(h), h) for h in old["mobjects"])
                vars(item).update((k, views[id(v)]) for k, v in operands.items())
            if replay is None:
                item._prepare()

    def check_live(self):
        """A live read of a member a replacement took out of its list, or of the list's box, keeps reading the member,
        and one of a point that Python worked out from the shape an object was made with keeps to that shape after a
        `Transform` of it: refused where what reads it is seen after that began."""
        from palladion.ir.schema_fb import PropertyId

        from .owners import _desc
        from .presence import _read_targets, _stated_exprs, _subtree
        from .shapes import _above
        from .view import _exprs

        compiler = self.compiler
        affected = {}
        for edge in compiler.owners.edges:
            # A plain group's live box has already reduced to reads of its
            # members, and another group reading a member that changes would
            # see it move too.
            if edge.index is not None:
                for h in _family(edge.source):
                    if h.node is not None:
                        affected.setdefault(id(h.node), []).append(edge)
            if edge.owner.node is not None:  # e.g. the equation draws its parts
                affected.setdefault(id(edge.owner.node), []).append(edge)
        redrawn = compiler.shapes.redraws() if "shapes" in compiler.__dict__ else {}
        if not affected and not redrawn:
            return

        made = compiler.shapes.made if redrawn else lambda n: n
        candidates, consumers, points = {}, {}, {}
        frames = compiler.model_frames() or {}
        paints = (PropertyId.FillOpacity, PropertyId.StrokeOpacity, PropertyId.StrokeWidth,
                  PropertyId.FillColor, PropertyId.StrokeColor)

        def before(item, play):
            if item is None:
                return False
            if compiler.before(item, play):
                return True
            # The tree alone cannot order siblings under Parallel.
            a, b = frames.get(id(item)), frames.get(id(play))
            return a is not None and b is not None and a[1] <= b[0]

        shapes = compiler.__dict__.get("shapes")
        begins = {id(s.clock.interval) for s in shapes.all} if shapes is not None else ()

        def check(node, exprs, item=None, taken=False):
            """`taken`: a change of shape's own clip, which takes how its ends stand as it begins."""
            for read in _read_targets(exprs):
                if read.drawing is not None:
                    continue  # a change of shape's, taken once as it begins
                consumers.setdefault(id(read.node), []).append((node, item))
                if not taken and read.channel == "world" and all(made(n) is not read.node for x in (
                        node, *vars(node).get("_moves", ())) for n in _above(x)) and (
                        play := redrawn.get(id(read.node))) is not None and item is not play and not before(item, play):
                    points[id(node), id(play)] = node, read.node, play
                paint = read.channel == "property" and read.property in paints
                if not read.captured and (paint or read.channel in ("anchor_box", "points_box")):
                    for edge in affected.get(id(read.node), ()):
                        if paint and read.node is edge.owner.node or item is edge.item:
                            continue  # list edits do not change the owner's own paint
                        if not before(item, edge.item):
                            candidates[id(node), id(edge)] = (node, edge, paint)

        nodes = _subtree(compiler.core.root)
        if (view := compiler.s.__dict__.get("_view")) is not None:
            nodes += _subtree(view)
        # What a replacement draws itself shows while it plays, and reads its two ends for that.
        drawn_by = {id(n): it for it in compiler.items if getattr(it, "_own_changes", None) is not None
                    for m in it._between.submobjects for n in _subtree(m.node)} | compiler.__dict__.get("_kept_for", {})
        for node in nodes:
            if node.casts is not None or node.parent is not None and node.parent.casts is not None:
                continue  # an object's shadow, which leaves with the drawing it reads
            # Where a change of shape finds its two ends is read once, as it begins.
            taken = {id(x) for d in getattr(node, "drawings", ()) for x in (*d.source.move, *d.target.move)}
            check(node, [x for x in _stated_exprs(node) if id(x) not in taken], drawn_by.get(id(node)))
            for clip in node.clips():
                fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
                item = compiler.item_of.get(id(clip.interval))
                check(node, _exprs(fields, []), item, getattr(item, "_changes_shape", False) or id(clip.interval) in begins)

        def gone(follower, play):
            # Presence retains removed nodes. A leaf may go before the
            # replacement yet still feed another, visible follower.
            stack, seen = [follower], set()
            while stack:
                node = stack.pop()
                if id(node) in seen:
                    continue
                seen.add(id(node))
                if node.parent is not compiler.core.root or node.children:
                    return False
                departure = compiler.__dict__.get("_tree_departures", {}).get(id(node))
                if not before(departure, play):
                    handle = next((h for h in compiler._reached if h.node is node), None)
                    if handle is None:
                        return False
                    listed = compiler.on_lists(handle)
                    if listed.stop is not None or not listed.spans or any(
                            span.off is None or not before(span.off.item, play) for span in listed.spans):
                        return False
                stack.extend(n for n, item in consumers.get(id(node), ()) if not before(item, play))
            return True

        for node, of, play in points.values():
            if not gone(node, play):
                name = of.key or of.type_name
                raise NotImplementedError(
                    f"TRANSFORM_LIVE: {node.key or node.type_name} follows a point of {name} worked out from the shape it "
                    f"was made with, and {_site(play)} gives it another. Follow its box, which is that of the shape it "
                    f"has at each moment (`x.always.next_to({name}, UP)`, `{name}.live.get_right()`), or write "
                    "`ReplacementTransform(a, b)` there and follow b.")
        for node, edge, paint in candidates.values():
            if gone(node, edge.item):
                continue
            if paint:
                raise NotImplementedError(
                    f"LIVE_OWNER: {_site(edge.item)} changes a member of {_desc(edge.owner)}. "
                    "Manim morphs the member's paint during the play. This live read keeps the original paint. "
                    "To use the final paint from the start, read the replacement target directly, "
                    "giving up the in-flight colour change.")
            raise NotImplementedError(
                f"LIVE_OWNER: {_site(edge.item)} changes the members of {_desc(edge.owner)}. "
                "In Manim a live follower tracks the moving member through the hand-over, "
                "then the changed list. This build keeps reading the original list. "
                "To follow the final members from the start instead, read a fresh Group of those members.")

    @contextmanager
    def authored_operands(self):
        """A membership query reads the score, not a partially projected plan."""
        planned = []
        try:
            for item, operands, subjects in reversed(self._bound):
                state = vars(item)
                planned.append((state, {k: state[k] for k in (*operands, "mobjects")}))
                state.update(operands, mobjects=subjects)
            yield
        finally:
            for state, saved in reversed(planned):
                state.update(saved)

    def restore_operands(self):
        for item, operands, subjects in reversed(self._bound):
            vars(item)["mobjects"] = subjects
            vars(item).update(operands)
        self._bound.clear()

    def close(self):
        self.restore_operands()
        for item, old in reversed(self._restore):
            vars(item).clear()
            vars(item).update(old)
        self._restore.clear()


def _operands(item):
    """Only operands consumed by this item. A group's children each have
    their own start, possibly after an earlier member of a Succession."""
    from .composition import AnimationGroup
    from .owners import _named

    if isinstance(item, AnimationGroup):
        yield from (h for h, _ in _named(item, AnimationGroup))
    else:
        yield from (h for h in item._handles() if isinstance(h, Mobject))
    if (source := item.__dict__.get("_copied_source")) is not None:
        yield source


def _can_prepare(item):
    from .composition import AnimationGroup, LaggedStart

    # A plain group's group= is a suspension operand, not a precomputed
    # family like LaggedStartMap's. Each member prepares its own operands.
    plain = type(item) in (AnimationGroup, LaggedStart) and item.group is not None
    return (plain or hasattr(item, "_replay_views") or getattr(item, "_can_defer", False)) and not getattr(
        item, "_requires_authored_family", False)


def stands_apart(h, item) -> bool:
    """Whether `item` may act member by member on `h`, a layout container whose items a morph
    changed: the container draws nothing, so each item faded, moved or turned with the others
    is the same picture. A key pose sets the slots of the items it was made with."""
    return getattr(h, "LAYS_OUT", False) and not getattr(item, "_layout_calls", None)


def can_project_slots(item):
    # A change of shape reads its objects' families as they are when it begins (`Shapes.tree`).
    from palladion.morph.morphing import Morphing

    return _can_prepare(item) and not isinstance(item, Morphing)


def _replaces(item) -> bool:
    from palladion.morph.transform import ReplacementTransform

    return isinstance(item, ReplacementTransform)


def slot_sources(root, replaced):
    """Only an enclosing collection can address a changed slot. Naming
    the original member directly still names that member."""
    return (m for m in _family(root) if m is not root and id(m) in replaced)


def at_script_cut(item, slots):
    """Re-record a leaf against the projected operands without changing
    the actual animation or registering the projection as a parent."""
    import copy

    from palladion.mobject.handle import settling
    from palladion.mobject.plain_reads import Off

    if not can_project_slots(item) or getattr(item, "_layout_calls", None):
        return item  # a key pose sets the slots of the items the layout was made with: the build refuses it
    views = {id(h): slots.view(h) for h in _operands(item)}
    if not any(id(v) != k for k, v in views.items()):
        return item
    with settling(), Off():
        local = copy.copy(item)
        replay = getattr(local, "_replay_views", None)
        if replay is not None:
            replay(views)
        vars(local)["mobjects"] = tuple(views.get(id(h), h) for h in item.mobjects)
        vars(local).update((k, views[id(v)]) for k, v in vars(item).items() if id(v) in views)
        return local


def prepare_items(items):
    """Every item's set-up at the hand-over, but that of an item whose object is or holds what a replacement takes out,
    or what a `Transform` changes: that one's is made where the timeline is known (`Lens.prepare`)."""
    from .animation import Animation

    changed = {id(it.mobject) for it in items if _replaces(it)}
    changed.update(id(m) for it in items if it._reshapes is not None for m in _family(it._reshapes))
    for item in items:
        item.__dict__.pop("_deferred", None)
        if changed and isinstance(item, Animation) and can_project_slots(item) and any(
                id(x) in changed for h in _operands(item) for m in _family(h) for x in (m, *vars(m).get("_stood", ()))):
            item._deferred = True
            item.__dict__.pop("_prepared", None)
            item.__dict__.pop("_framed", None)
            continue
        item._prepare()
