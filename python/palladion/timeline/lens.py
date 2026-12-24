"""What an authored handle stands for when a timeline item begins (AD15).

Who stands for whom is asked of `members.Members`: here are the moments it is asked for, by the times the compile has
worked out. From where a replacement begins, an action of what it took the place of, or of a group that held that, acts on
what stands there now. Nothing here changes an authored handle.

What a `Transform` makes of an object stays that object's (`shapes.py`). Two things of it are known only here: whether
each of its members has a fill now, and what draws an object that drew nothing before.
"""

from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass
from functools import cached_property, cmp_to_key

from palladion.mobject.collection import projection as _group
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import members_now

from .members import Members, WhichOne, _said, swaps
from .members import _family as _in


@dataclass(frozen=True, eq=False)
class Stands:
    tree: Mobject
    nodes: tuple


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


class _When:
    """The moment `item` begins (`members.Members`)."""

    def __init__(self, lens, item):
        self.lens, self.item = lens, item
        self._after: dict[int, bool] = {}
        self._there: dict[int, bool] = {}

    def counts(self, change) -> bool:
        return self.after(change.item)

    def after(self, play) -> bool:
        """Whether `play`, which changes who stands for whom, has begun: at one time that nothing puts in order it comes
        before all but its like, and what starts as a copy."""
        got = self._after.get(id(play))
        if got is None:
            got = None if play is self.item else self.lens.begun(play, self.item)
            got = self._after[id(play)] = not _takes_as_it_was(self.lens, self.item) if got is None else got
        return got

    def there(self, h) -> bool:
        got = self._there.get(id(h))
        if got is None:
            got = self._there[id(h)] = self.lens.there(h, self)
        return got

    def leaves(self, h) -> bool:
        """Whether something that takes `h` off has begun."""
        return self.lens.leaves(h, self)

    def refuse(self, why: str):
        raise WhichOne("MANIM_FORM_UNSUPPORTED", f"{_said(self.item)} {why}", *self.item.site[:2])


class Lens:
    """One compile's answer to who stands for whom at any point of it."""

    def __init__(self, compiler):
        self.compiler = compiler
        self._restore: list[tuple] = []
        self._bound: list[tuple] = []
        self._origins: dict[int, tuple] = {}
        self._begun: dict[tuple, bool | None] = {}
        self._moments: dict[int, _When] = {}
        self._swaps: dict[int, list] = {}
        self._shows: dict[tuple, set] = {}  # what an item brings on or takes off, by the ids of the nodes
        self._absent: dict[tuple, set] = {}

    def moved(self) -> None:
        """Some objects have another node above them now (`Seats.take`)."""
        self._moments.clear()
        self._shows.clear()

    # -- the moments ------------------------------------------------------------------------------
    def begun(self, play, item) -> bool | None:
        """Whether `play` has begun when `item` begins; None where they begin at one time and nothing puts them in order."""
        key = id(play), id(item)
        if key not in self._begun:
            self._begun[key] = self._has_begun(play, item)
        return self._begun[key]

    def _has_begun(self, play, item) -> bool | None:
        c = self.compiler
        if play is item or c._holds(play, item) or c._holds(item, play):
            return False
        if c._before(play, item):
            return True
        if c._before(item, play):
            return False
        a, b = self.interval(play), self.interval(item)
        if a is b or c._instant_of(c.item_of[id(a)], "start") == c._instant_of(c.item_of[id(b)], "start"):
            return None
        if c._frames(need=False) is None or (got := c._solved_pair(a, b)) is None:
            from .shapes import ShapeOrder

            raise ShapeOrder(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(item)} reaches what {_said(play)} changes, and the timeline does not say which begins first. "
                "Put the two in a Sequential, or start one `.at(other.start + seconds)`", *item.site[:2])
        return None if got[0][0] == got[1][0] else got[0][0] < got[1][0]

    def interval(self, item):
        return self.compiler._timed(self.played(item))

    def played(self, item):
        """`item`, or the lagged group it is a member of, with which it begins (`Compiler.clock`)."""
        while (group := self.compiler.member_group.get(id(item))) is not None:
            item = group
        return item

    def moment(self, item) -> _When:
        got = self._moments.get(id(item))
        if got is None:
            got = self._moments[id(item)] = _When(self, item)
        return got

    def swaps(self, item) -> list:
        """`(what goes, what takes its place)` of each replacement that `item` is."""
        got = self._swaps.get(id(item))
        if got is None:
            got = self._swaps[id(item)] = swaps(item)
        return got

    @cached_property
    def changers(self) -> list[list]:
        """The items that change who stands for whom, those that begin at one time together, in time."""
        items = self.compiler.items
        gone = {id(m) for item in items for source, _ in self.swaps(item) for m in _family(source)}
        written = {id(item): k for k, item in enumerate(items)}
        items = [item for item in items if self.swaps(item) or gone and any(
            id(m) in gone for h in _comes(item) for m in _family(h))]

        def compare(x, y) -> int:
            begun = self.begun(x, y)
            return written[id(x)] - written[id(y)] if begun is None or x is y else -1 if begun else 1

        out = []
        for item in sorted(items, key=cmp_to_key(compare)):
            if out and all(self.begun(x, item) is None for x in out[-1]):
                out[-1].append(item)
            else:
                out.append([item])
        return out

    @cached_property
    def members(self) -> Members:
        out = Members()
        self.__dict__["members"] = out  # each change is worked out from those before it
        for items in self.changers:
            out.begin()
            whens = [_When(self, item) for item in items]
            for item, when in zip(items, whens):
                for source, target in self.swaps(item):
                    out.take(item, source, target, when)
            for item, when in zip(items, whens):
                for h in _comes(item):
                    out.take(item, None, h, when)
        return out

    # -- who is on the screen, for the few questions that go by it ------------------------------------
    def there(self, h, when: _When) -> bool:
        """Whether `h`, or something in it, is on the screen as `when.item` begins, by what has begun and what is over."""
        from .presence import _Event

        c, item = self.compiler, when.item
        mine, events = {id(n) for n in h.family_nodes()}, []
        for k, play in enumerate(c.items):
            begun = play is not item and (self.begun(play, item) is True or bool(self.swaps(play)) and when.after(play))
            for edge, kinds in (("start", ("out", "in") if begun else ()), ("end", ("out",) if self.over(play, item) else ())):
                events += [(_Event(0.0, self.interval(play), edge, play, 2 * k + (edge == "end")), kind)
                           for kind in kinds if not self._moves(play, kind, edge).isdisjoint(mine)]
        on = not mine.isdisjoint(c.present)
        for group in c._in_time(events):
            for _, kind in group:
                on = kind == "in"
        return on

    def leaves(self, h, when: _When) -> bool:
        mine = {id(n) for n in h.family_nodes()}
        return any(play is not when.item and self.begun(play, when.item) is not False and
                   not self._moves(play, "out", "end").isdisjoint(mine) for play in self.compiler.items)

    def over(self, play, item) -> bool:
        """Whether `play` is over when `item` begins."""
        c = self.compiler
        if c.before(play, item):
            return True
        got = c._solved_pair(self.interval(play), self.interval(item))
        return got is not None and got[0][1] <= got[1][0]

    def _moves(self, play, kind: str, edge: str) -> set:
        """The ids of the nodes that `play` brings on (`kind` "in") or takes off at its `edge`."""
        from .presence import _subtree

        got = self._shows.get((id(play), kind, edge))
        if got is None:
            its = [t for _, t in self.swaps(play)] + _comes(play) if kind == "in" else [
                s for s, _ in self.swaps(play)] if edge == "start" else _goes(play)
            got = {id(n) for h in its for top in self.at(play, h, itself=kind == "in").nodes for n in _subtree(top)}
            self._shows[id(play), kind, edge] = got
        return got

    # -- the question ----------------------------------------------------------------------------------
    def _origin(self, h):
        return self._origins[id(h)][1] if id(h) in self._origins else h

    def itself(self, item, h) -> bool:
        """Whether `item` means `h` itself, whatever stands for it: it brings it on, or takes it off as `scene.remove`
        does, or turns something into it."""
        return h is getattr(item, "target_mobject", None) or _is_remove(item) or any(
            h is x for x in (*_comes(item), *(t for _, t in self.swaps(item))))

    def name(self, item, handle):
        """What the name `handle` means in `item`."""
        h = self._origin(handle)
        return self.members.name(h, self.moment(item), itself=self.itself(item, h))

    def family(self, item, handle, but=()) -> list:
        """What `handle` means in `item` and what that holds then, at any depth. `but`: the ids of nodes, what is in the
        objects of which is left out."""
        h, when = self.name(item, handle), self.moment(item)
        if not but and not self.members.touches(h):
            return h.get_family()
        return list(_in(h, lambda x: () if x.node is not None and id(x.node) in but else self.members.members(x, when)).values())

    def slots(self, item, h, itself: bool = False) -> tuple[tuple, frozenset]:
        """What is in `h` as `item` begins, and by which changes. `itself`: for what `item` means by its own name."""
        places = self.members.places(h, self.moment(item), itself=itself)[0]
        return tuple(p.h for p in places), frozenset(id(p.by) for p in places if p.by is not None or p.beside is not None)

    def at(self, item, handle, *, itself: bool | None = None) -> Stands:
        """What `handle` stands for as `item` begins: itself, or a stand-in with what is in it then."""
        root, members, shapes = self._origin(handle), self.members, self.compiler.shapes
        if not members.touches(root) and not shapes.carries:
            return Stands(root, tuple(root.family_nodes()))
        when = self.moment(item)
        itself = self.itself(item, root) if itself is None else itself
        if _is_remove(item) and members.replaced(root, when) is not None:
            return Stands(root, tuple(root.family_nodes()))  # none of it is there any more
        answers, seen, its = {}, set(), {id(m) for m in _family(root)}

        def inside(h) -> list:
            if itself:
                places, lacks = members.places(h, when, itself=True)
                if not _is_remove(item):
                    members._refuse_part(h, lacks, when)
                places = [p.h for p in places]
            else:
                places = members.acts(h, when)
            had, seats = {id(m) for m in members_now(h)}, self.compiler.__dict__.get("seats")
            return [m for m in places if (id(m) in had or id(m) not in its)  # what came into it and is elsewhere in the root
                    and (h.node is not None or seats is None or (s := seats.seat_of(m)) is None or id(s.owner) not in its)]

        def resolve(h):
            key = id(h)
            if key in answers:
                return answers[key]
            if key in seen:
                raise RuntimeError("a cycle in a substituted family")
            seen.add(key)
            old = tuple(members_now(h))
            now = tuple(resolve(self._origin(k)) for k in (*inside(h), *shapes.drawn_for(item, h)))
            if len(old) == len(now) and all(a is b for a, b in zip(old, now)):
                view = h
            elif h.node is None or stands_apart(h, item):
                view = _group(h, now)
            elif getattr(item, "_layout_calls", None):
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} sets the slots of {h!r} after a ReplacementTransform of one of "
                    "its items, whose new shape stands where the target stood and has no slot. Play the pose before the "
                    "transform, or move the items themselves (`item.animate.shift(...)`).")
            elif h._owns_members() and any(id(m) not in {id(x) for x in old} and id(m) not in self._origins and (
                    (s := self.compiler.seats.seat_of(m)) is None or s.owner is not h) for m in now):
                view = h  # what came stands beside it, in the scene (`seats.py`)
            else:
                view = _beside(h, now)
            if view is not h:
                self._origins[id(view)] = (view, h)
            answers[key] = view
            seen.remove(key)
            return view

        tree = resolve(members.name(root, when, itself=itself))
        return Stands(tree, tuple(tree.family_nodes()))

    def out_of(self, item, top) -> set:
        """The ids of the nodes under `top`, one that `item` brings on, of what isn't in it then: what another took the
        place of, and what takes a place in it later."""
        from .presence import _subtree

        got = self._absent.get((id(item), id(top)))
        if got is None:
            got, seats = set(), self.compiler.__dict__.get("seats")
            for owner in {id(o): o for n in _subtree(top) if (o := getattr(n, "_palladion_owner", None)) is not None
                          and o.node is n and not getattr(o, "LAYS_OUT", False) and self.members.touches(o)}.values():
                its = {id(m.node) for m in owner.get_family() if m.node is not None}
                its |= {k for k, s in (seats.under if seats is not None else {}).items() if s.owner is owner}
                got |= its - {id(m.node) for m in self.at(item, owner, itself=True).tree.get_family() if m.node is not None}
            self._absent[id(item), id(top)] = got
        return got

    def left_by(self, item) -> list:
        """`(what a scene.remove was given, what took its place and stays on the screen)` for each it finds replaced."""
        if not _is_remove(item) or not self.changers:
            return []
        when, out = self.moment(item), []
        gone = {id(n) for h in item.removes() for n in self.at(item, h).nodes}
        for h in item.removes():
            its = self.members.replaced(h, when) or ()
            if stays := [x for x in its if self.there(x, when) and not all(id(n) in gone for n in x.family_nodes())]:
                out.append((h, stays))
        return out

    def view(self, item, handle):
        return self.at(item, handle).tree

    def prepare(self, item):
        """Keep projected operands through planning, emission and checking.

        The list model must see authored handles, both before planning and
        at presence. Products of the preparation live until the transaction
        ends; projected operands are restored before the second model run.
        """
        from palladion.mobject.handle import settling

        old, its = vars(item).copy(), _operands(item)
        self._restore.append((item, old))
        for h in its:
            self.compiler.shapes.settle(item, h)
        views = {id(h): self.view(item, h) for h in its}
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
            if replay is not None and (changed or item._fills_anew()):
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

        def check(node, exprs, item=None):
            for read in _read_targets(exprs):
                if read.drawing is not None:
                    continue  # a change of shape's, taken once as it begins
                consumers.setdefault(id(read.node), []).append((node, item))
                if read.channel == "world" and node is not read.node and (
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
                    for n in _subtree(it._between.node)} | compiler.__dict__.get("_kept_for", {})
        for node in nodes:
            check(node, _stated_exprs(node), drawn_by.get(id(node)))
            for clip in node.clips():
                fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
                check(node, _exprs(fields, []), compiler.item_of.get(id(clip.interval)))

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
                if any(off is None or not before(off[0], play) for _, off in compiler.on_screen(node)):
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


def _operands(item) -> list:
    """What `item` itself acts on or reads. A lagged group's members each have their own start, so of a group these are the
    `group` it was given and what it names beside its members (what a `Circumscribe` goes round)."""
    from .composition import AnimationGroup

    out = [h for h in item._handles() if isinstance(h, Mobject)]
    if isinstance(item, AnimationGroup):
        inner = {id(_real(m)) for a in item.animations for m in a._handles() if isinstance(m, Mobject)}
        out = [_real(h) for h in (item.group, *out) if isinstance(h, Mobject) and (h is item.group or id(_real(h)) not in inner)]
    if (source := item.__dict__.get("_copied_source")) is not None:
        out.append(source)
    return list({id(h): h for h in out}.values())


def _real(h):
    """The handle of a view (`.animate`'s, `.live`'s), else `h`."""
    return h.__dict__.get("_real", h)


def _takes_as_it_was(lens, item) -> bool:
    """Whether `item` starts from its object as that is before all that begins with it: a replacement, or a copy's change."""
    from palladion.morph.morphing import Morphing

    return bool(lens.swaps(item)) or isinstance(item, Morphing) and item._reshapes is None


def _comes(item) -> list:
    """What `item` brings on by its own name."""
    from .animation import Animation
    from .composition import AnimationGroup

    if not isinstance(item, Animation) or isinstance(item, AnimationGroup):
        return []
    on = getattr(item, "introducer", None)
    if on is None:
        return [*item.introduces(), *(h for h, _ in item.introduces_at_end())]
    return [*(item.mobjects if on else ()), *getattr(item, "_comes_on", tuple)()]


def _goes(item) -> list:
    """What `item` takes off at its end."""
    from .animation import Animation
    from .composition import AnimationGroup

    if not isinstance(item, Animation) or isinstance(item, AnimationGroup):
        return []
    off = getattr(item, "remover", None)
    return list(item.removes() if off is None else item.mobjects if off else ())


def _is_remove(item) -> bool:
    from palladion.animation.remove import Remove

    return isinstance(item, Remove)


def _beside(h, now) -> Mobject:
    """A stand-in for `h`, which draws something itself, with `now` beside that."""
    out = object.__new__(type(h))
    vars(out).update({k: v for k, v in vars(h).items() if k != "_members_view"}, _submobjects=list(now), _parents={})
    return out


def _can_prepare(item):
    from .composition import AnimationGroup, LaggedStart

    # A plain group's group= is a suspension operand, not a precomputed
    # family like LaggedStartMap's. Each member prepares its own operands.
    plain = type(item) in (AnimationGroup, LaggedStart) and item.group is not None
    return plain or hasattr(item, "_replay_views") or getattr(item, "_can_defer", False)


def stands_apart(h, item) -> bool:
    """Whether `item` may act member by member on `h`, a layout container whose items a morph
    changed: the container draws nothing, so each item faded, moved or turned with the others
    is the same picture. A key pose sets the slots of the items it was made with."""
    return getattr(h, "LAYS_OUT", False) and not getattr(item, "_layout_calls", None)


def can_project_slots(item):
    # A change of shape reads its objects' families as they are when it begins (`Shapes.tree`).
    from palladion.morph.morphing import Morphing

    return _can_prepare(item) and not isinstance(item, Morphing)


def slot_sources(root, replaced):
    """Only an enclosing collection can address a changed slot. Naming
    the original member directly still names that member."""
    return (m for m in _family(root) if m is not root and id(m) in replaced)


def at_script_cut(item, slots):
    """Re-record a leaf against the projected operands without changing
    the actual animation or registering the projection as a parent."""
    from palladion.mobject.handle import settling
    from palladion.mobject.plain_reads import Off

    if not can_project_slots(item) or getattr(item, "_layout_calls", None):
        return item  # a key pose sets the slots of the items the layout was made with: the build refuses it
    views = {id(h): slots.view(h) for h in _operands(item)}
    if not any(id(v) != k for k, v in views.items()):
        return item
    with settling(), Off():
        return _bound(item, views)


def _bound(item, views):
    """`item` with the stand-ins of `views` (by the id of what each stands for) in place of what it names."""
    import copy

    local = copy.copy(item)
    replay = getattr(local, "_replay_views", None)
    if replay is not None:
        replay(views)
    vars(local)["mobjects"] = tuple(views.get(id(h), h) for h in item.mobjects)
    vars(local).update((k, views[id(v)]) for k, v in vars(item).items() if id(v) in views)
    return local


def members_needed(items) -> list:
    """What the items need the members of (`Item._members_needed`): of their own objects, and of what an item written
    before one puts in the place of an object that it acts on."""
    from .animation import Animation

    over, out = {}, []

    def later(h) -> list:
        its = list(over.get(id(h), ()))
        for x in its:
            its += [t for t in over.get(id(x), ()) if all(t is not y for y in its)]
        return its

    for item in items:
        its = item._members_needed()
        out += its
        if over and isinstance(item, Animation):
            own = {id(h) for h in _comes(item)}
            out += [x for h in its if id(h) not in own for m in _family(h) for x in later(m)]
            out += [m for h in _operands(item) if id(h) not in own for x in later(h)
                    for m in _bound(item, {id(h): x})._members_needed()]
        for source, target in swaps(item):
            over.setdefault(id(source), []).append(target)
    return out


def prepare_items(items):
    """Every item's set-up at the hand-over, but that of an item whose object is or holds what another replaces or
    changes the shape of: that one's is made where the timeline is known (`Lens.prepare`)."""
    from palladion.morph.morphing import Morphing

    from .animation import Animation

    by = {}
    for item in items:
        for source in (*(s for s, _ in swaps(item)), *(() if item._reshapes is None else (item._reshapes,))):
            for m in _family(source):
                by.setdefault(id(m), {})[id(item)] = None
    for item in items:
        item.__dict__.pop("_deferred", None)
        # A change of shape reads its objects as they are when it begins (`Shapes.tree`).
        if by and isinstance(item, Animation) and not isinstance(item, Morphing) and any(
                by.get(id(m), {}).keys() - {id(item)} for h in _operands(item) for m in _family(h)):
            item._deferred = True
            if _can_prepare(item):
                item.__dict__.pop("_prepared", None)
                item.__dict__.pop("_framed", None)
                continue
        item._prepare()
