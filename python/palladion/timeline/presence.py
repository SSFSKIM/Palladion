"""Presence and paint order (C3 AD3, AD5; owner V3): the part of the timeline's compile
(`compile.py`) that writes who is on screen when, and in which order nodes paint.

Native visibility follows the declared introductions, removals and replacements.
Effects do not put their subjects on screen. A member introduced alone brings its
owner on as a frame, with the other members hidden. The authored visibility mask
still applies. One step per solved frame settles endings before new starts.

Paint order is z_index, then paint_rank, then stable sibling order (rule 4 of the core's design
page, 2026-12-23). What comes on later, in time, lies on top; what comes at one instant, in the
order the script has it. What comes back lies under the lowest of what lay over it when it left
and is there, and on top where none of that is. An introduction of what is there already does not
move it. An author's word moves it: to the front or the back of what it is drawn among. The
foreground stays above the rest of its z_index. One walk in time over all of this gives the
ranks (`placement_ranks`); two events the tree does not order are asked of the solve.

A morph takes the first source drawing's occupied slot; its target inherits
that slot. For a part inside an owner this is the outermost owner's slot and
band: the stand-in paints directly above it. Where the stand-in cannot carry
the owner's opacity or plane the action refuses. A group that defers a
member's introduction until cleanup cannot replace it earlier.

The historical comparison arm can instead take placements from a replay
of the scene lists. Whether that replay recognizes a score must not
change the pictures produced by native authoring.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from functools import cmp_to_key, reduce
from operator import mul

from palladion.core import Morph, Node
from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError

from .animation import Animation, Item, Parallel, Sequential, played
from .composition import AnimationGroup, Succession, _written
from palladion.expr import Expr


def _anchored(x: Node, src: Node, after: dict) -> bool:
    """Whether `x` takes `src`'s slot, directly or through a chain of targets: several
    targets of one source (a family) keep their order after it."""
    seen = 0
    while x is not None and seen <= len(after):
        a = after.get(id(x))
        if a is src:
            return True
        x, seen = a, seen + 1
    return False


class PresenceRefused(DiagnosticError, NotImplementedError):
    """A replacement whose subject a group puts on screen only at its end (MANIM_FORM_UNSUPPORTED)."""


class NeverOnScreen(DiagnosticError, ValueError):
    """An animation of an object no `scene.add` or introduction puts on screen
    (MANIM_FORM_UNSUPPORTED), at the animation's line."""


class OffScreenWarning(UserWarning):
    """An animation takes away or changes an object that is not on screen, so nothing is seen."""


class ApartWarning(UserWarning):
    """A morph draws in one place what came on at different times, with something else between."""


class PartOrderWarning(UserWarning):
    """A part of an object drawn as one has a `z_index` that would pass something outside the object."""


class ReadRefused(DiagnosticError, ValueError):
    """A read of a node the scene cannot hold (MANIM_FORM_UNSUPPORTED): another scene's, or
    one nothing puts on screen whose family follows something, at the node's line."""


def _site(item) -> tuple:
    """The (file, line) a refusal of `item` names: its own line, else the caller's."""
    from palladion.expr import call_site

    site = getattr(item, "site", None)
    return tuple(site[:2]) if site is not None and site[1] > 0 else call_site()


def _name(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _spoken(h) -> str:
    """An object for a message: its repr, with what a text or an equation says."""
    text = next((t for k in ("tex_string", "text") if isinstance(t := getattr(h, k, None), str)), None)
    if text is None:
        return repr(h)
    return f"{repr(h)[:-1]} {text if len(text) <= 40 else text[:37] + '...'!r}>"


def _warn_off(item, h, rewrite=None, here=None) -> None:
    """`item` acts on `h`, which is off screen: never shown, or left by `rewrite`, after which
    `here` is what is on screen."""
    import warnings

    what = _written(item)
    if rewrite is None:
        said = (f"{what} takes away {_spoken(h)}, which nothing showed before, so no change is seen. Show it first "
                "(`FadeIn(x)`, `scene.add(x)`), or leave this animation out")
    else:
        name = type(rewrite).__name__
        if here is rewrite.mobject:
            how = f"kept its first argument, {_spoken(here)}, on screen in the form of the second"
            chain = f". A chain of rewrites is `{name}(a, b)`, then `{name}(a, c)`"
            then = chain if type(item) is type(rewrite) else ""
        else:
            how, then = f"put its second argument, {_spoken(here)}, in the place of the first", ""
        said = (f"{what} acts on {_spoken(h)}, which is not on screen: the {name} at line {rewrite.site[1]} {how}. "
                f"Give this animation the {'first' if here is rewrite.mobject else 'second'}, which else stays "
                f"there{then}")
    warnings.warn_explicit(OffScreenWarning(said), OffScreenWarning, *_site(item))


def _chain(item) -> tuple:
    """(how a message spells `item`, its object's name in the message): the author's own words
    for an `.animate` chain whose line holds one, else stand-ins."""
    if type(item).__name__ != "AnimationBuilder":
        return _written(item), "x"
    from .authored import animated_text

    name = animated_text(getattr(item, "site", None))
    if name is None or len(name) > 40:
        return "x.animate...", "x"
    return f"{name}.animate...", name


def _warn_unseen(item, h, gone=None, comes=None) -> None:
    """`item` changes `h`, which is off screen all the while: `gone` took it off, or nothing
    showed it before, and `comes` is the first that does afterwards."""
    import warnings

    what, name = _chain(item)
    if gone is not None:
        why = f"which is not on screen then: the {type(gone).__name__} at line {gone.site[1]} took it off"
    else:
        why = "which nothing has shown yet"
        if comes is not None:
            why += f": it first comes on at the {type(comes).__name__} at line {comes.site[1]}"
    said = (f"{what} changes {_spoken(h)}, {why}. The change plays unseen: an animation does not put its object on "
            f"screen by itself. Put it on screen in the same play, `scene.play(Add({name}), {what})`, or show it "
            "before with a FadeIn")
    if comes is not None and gone is None and type(item).__name__ == "AnimationBuilder":
        said += "; to change it before it is seen, leave out `.animate`"
    warnings.warn_explicit(OffScreenWarning(said), OffScreenWarning, *_site(item))


def _on_a_copy(item, node: Node, play) -> str:
    """NeverOnScreen's remedy for `item` acting on `node`, which another scene added: a copy
    made before the timeline, put on screen at the start of `play`, the play holding `item`
    (`_play_holding`). In the author's own call where the line holds it and `node` is of
    its subject (`authored.call_with`), else with a stand-in."""
    import ast

    from palladion.mobject.handle import Mobject, family_nodes

    from .authored import call_with, copied_text

    def holds(anim) -> bool:  # `node` is in the family of `anim`'s subject
        subject = getattr(anim, "mobject", None)
        if not isinstance(subject, Mobject):
            return False
        ours = {id(x) for x in family_nodes([subject], type(anim).__name__)}
        n = node
        while n is not None and id(n) not in ours:
            n = n.parent
        return n is not None

    actor = item  # the animation whose own subject holds it: a member, where a group is the writer
    while isinstance(getattr(actor, "animations", None), list):
        inner = next((a for a in map(played, actor.animations) if holds(a)), None)
        if inner is None:
            break
        actor = inner
    what = type(actor).__name__
    if holds(actor) and getattr(actor, "site", None) is not None:
        def name(arg: str) -> str:  # the copy's name: the author's own with `_copy`, where it is a name
            return f"{arg}_copy" if arg.isidentifier() else "c"

        written, form, arg = call_with(actor.site, what, 0, "mobject", lambda a: ast.Name(name(ast.unparse(a))))
        if form is not None:
            c = name(arg)
            made = f"make `{c} = {copied_text(arg)}` before the timeline and "
            return made + _add_before(actor, play, c, form, written)
    made = "make `c = mob.copy()` before the timeline and "
    return made + _add_before(actor, play, "c", f"{what}(c, ...)", f"{what}(mob, ...)") + f" (mob being {_name(node)})"


def _add_before(item, play, name: str, form: str, written: str) -> str:
    """The words that put `name` on screen at the start of `play` (the play that holds
    `item`, Manim's play that adds the subject) and write `form` in place of `written`:
    `Sequential(Add(name), ...)` in the play's place, the play's own call rewritten where
    its line holds it."""
    from .authored import call_text

    if play is None or play is item:
        return f"write `Sequential(Add({name}), {form})` in place of `{written}`"
    group = type(play).__name__
    outer = call_text(play.site, group) if getattr(play, "site", None) is not None else None
    if outer is not None and written in outer:
        return (f"write `Sequential(Add({name}), {outer.replace(written, form, 1)})` in place of `{outer}` (Manim's "
                f"play of the {group} puts it on screen at the {group}'s start)")
    at = f" at {play.site[0]}:{play.site[1]}" if getattr(play, "site", None) else ""
    return (f"put `Add({name})` on the timeline just before the {group}{at} that holds it (`Sequential(Add({name}), "
            f"...)` in that {group}'s place), and write `{form}` in place of `{written}` inside it")


@dataclass
class _Event:
    """A write of `visible` on a node: `value` at `point` (an interval's start or end,
    `which`), from `item` (whose interval a span would cover), `order` in the timeline."""

    value: float
    interval: object
    which: str
    item: Item
    order: int
    span: bool = False  # an introduction at a start: a span of its frame where the node is also removed


@dataclass(eq=False)
class _Placement:
    """A place taken at an edge (None before the timeline). A transfer takes the
    source's place there, its foreground and any outer owner's band included;
    a move (`move`: "top", "back", or directly `("under", nodes)`, `("over", nodes)`) stays within that band."""

    node: Node
    edge: _Event | None = None
    source: Node | None = None
    inner: bool = False
    move: str | tuple | None = None
    owner: Node | None = None  # whose paint band it borrows, and whether it is in the foreground
    front: bool = False
    # `(the handle, its nodes)` of what it draws together, or (None, the nodes) of what it fades into the place of,
    # where that is several of the scene's
    family: tuple = ()

    @property
    def order(self) -> int:
        return -1 if self.edge is None else self.edge.order


@dataclass
class _Presence:
    events: list = field(default_factory=list)


@dataclass
class ModelOrder:
    """The model's arm's paint order (`PresenceMixin._model_order`), what its order writer
    (`arm.write_order(compiler, order)`) writes: `initial`, the top nodes drawn before the
    timeline, bottom first; `steps`, per boundary `(listpresence.Step, top nodes)`, bottom
    first; `band`, per top node by id, the node whose authored `z_index` it is ordered
    within (its own, or the owner's whose slot it takes)."""

    initial: list = field(default_factory=list)
    steps: list = field(default_factory=list)
    band: dict = field(default_factory=dict)


class PresenceMixin:
    """The compiler's presence: it reads `items`, `places`, `intervals`, `item_of`,
    `touched`, `extra_exprs`, `order` and `core` from the compiler."""

    def _walk_presence(self, item: Item, cleanup) -> list[int]:
        """Each item's presence in the timeline's order: (item, interval its introductions
        start, interval its removals and end introductions end, the two orders). A lagged
        group's members appear at its start and leave at its end, and a Succession's
        members begin at their own starts and are cleaned up at its end (or at the end of
        the outermost group that holds it), as Manim's `_setup_scene` and
        `clean_up_from_scene` run. On the default clock a Succession's member is cleaned up at
        its own end, where its effect is released (a nested group's members at that group's).

        Returns the indices into `presence_items` of the entries whose end edge is `item`'s
        own end, what nothing it holds hands off after: a leaf's entry; a handed
        Succession's last member's (and its own); a group's, or an unhanded Succession's,
        ends at the clean-up edge it was walked with. `_group_walk` deals those among its
        clean-ups where they fall on its end."""
        from palladion.narration.narration import Narration

        item = played(item)
        if isinstance(item, (Sequential, Parallel)):
            for c in item.items:
                self._walk_presence(c, cleanup)
            return []
        if isinstance(item, Narration):
            return []
        iv = self.intervals[id(item)]
        if isinstance(item, Succession):
            end_iv = cleanup or iv
            # Its members' effects end at their hand-offs. On the default clock their end
            # edges do too, so a finished remover's subject is not drawn again, released,
            # and no later cleanup undoes a re-entry. A remover group keeps the group's end.
            handed = not self._manim_clock() and not getattr(item, "remover", False)
            first = len(self.presence_items)
            ends: list[int] = []
            for a in item.animations:  # a handed member's end is a hand-off unless it is the last
                ends = self._walk_presence(a, None if handed else end_iv)
            if not handed:  # every member's end is at the clean-up edge
                ends = [k for k in range(first, len(self.presence_items)) if self.presence_items[k][2] is end_iv]
            extra = _own_presence(item, Succession)  # its own, at its start and its cleanup edge
            if extra:
                self._presence_of(item, iv, end_iv)
                self.presence_methods[id(item)] = extra
                ends = [*ends, len(self.presence_items) - 1]
            return ends
        if isinstance(item, AnimationGroup):  # one a Succession defers ends there only if the Succession says so
            return self._group_walk(item, iv, cleanup or iv, cleanup is None)
        self._presence_of(item, iv, cleanup or iv)
        return [len(self.presence_items) - 1]

    def _group_walk(self, g: AnimationGroup, iv, end_iv, ends_there: bool = True) -> list[int]:
        """A group's members (nested groups' and Successions' too) and what the group adds
        of its own (an override of `introduces`, `introduces_at_end`, `removes`, `places`
        or `places_at_end`, after its members), walked in member order, as Manim's group
        begins every member and then runs `clean_up_from_scene` on each in member order.

        The walk's orders are dealt again by one rule: every edge keeps the order the walk
        gave it (starts in member order, a Succession's hand-offs in its own order), except
        the clean-ups, which come after all of them, in member order. A clean-up is an end
        at `end_iv`'s end: one the group defers there, or a member's own end
        (`_walk_presence`'s return: a handed Succession's last member's, a nested group's
        clean-ups) where its window ends on the group's end in the group's own time
        (`_group_presence`; `ends_there`: whether this group's own end is `end_iv`'s). An
        end that falls earlier, or one a later member of its Succession hands off from,
        keeps its place, so an instant removal and a re-introduction after it stay in that
        order however the Successions around them nest or a group wraps its instant members.
        Returns the clean-ups' indices into `presence_items`: the ends at `end_iv`'s end."""
        first = len(self.presence_items)
        own_ends = self._group_presence(g, iv, end_iv, ends_there)
        extra = _own_presence(g)
        if extra:
            self._presence_of(g, iv, end_iv)
            self.presence_methods[id(g)] = extra
        walked = self.presence_items[first:]
        late = sorted({k for k, e in enumerate(walked) if e[2] is end_iv} | {k - first for k in own_ends})
        cleaned = set(late)
        numbers = sorted(o for e in walked for o in (e[3], e[4]))
        deal = sorted([(e[3], k, 3) for k, e in enumerate(walked)]
                      + [(e[4], k, 4) for k, e in enumerate(walked) if k not in cleaned])
        deal += [(walked[k][4], k, 4) for k in late]  # in member order
        got = [list(e) for e in walked]
        for number, (_, k, which) in zip(numbers, deal, strict=True):
            got[k][which] = number
        self.presence_items[first:] = [tuple(e) for e in got]
        return [first + k for k in late]

    def _group_presence(self, g: AnimationGroup, iv, end_iv, ends_there: bool = True) -> list[int]:
        """A lagged group's members begin with it (nested groups' too); a Succession among
        them makes its own intervals. Returns the members' own ends (`_walk_presence`) that
        fall on `end_iv`'s end: a member's whose window ends at the group's end in the
        group's own time (Manim's timings: a linear group retimes its members uniformly),
        the group's own end being there (`ends_there`)."""
        from .composition import _exact

        ends: list[int] = []
        for (_, stop), a in zip(g.timings, g._played(), strict=True):
            there = ends_there and _exact(stop) == _exact(g.max_end_time)
            if isinstance(a, Succession):
                got = self._walk_presence(a, end_iv)
                ends += got if there else []
            elif isinstance(a, AnimationGroup):
                ends += self._group_walk(a, iv, end_iv, there)
            else:
                self._presence_of(a, iv, end_iv)
                ends.append(len(self.presence_items) - 1)
        return ends

    def _presence_of(self, a: Item, start_iv, end_iv) -> None:
        self.order += 1
        start_order = self.order
        self.order += 1
        self.presence_items.append((a, start_iv, end_iv, start_order, self.order))

    def _present_now(self) -> set[int]:
        """The nodes on screen from frame 0: under the root now, less what the hand-over
        attached as structure (a member a layout container adopted for a later pose)."""
        from palladion.mobject.handle import family_nodes

        structural = set()
        for it in self.items:
            for n in family_nodes(getattr(it, "_structural", list)(), type(it).__name__):
                structural.update(id(x) for x in _subtree(n))
        out, stack = set(), list(self.core.root.children)
        while stack:
            n = stack.pop()
            if id(n) in structural:
                continue
            out.add(id(n))
            stack.extend(n.children)
        return out

    def _nodes_at(self, item, handle):
        """Draw what the handle names at this item, never its future state."""
        lens = self.__dict__.get("lens")
        if lens is not None:
            return lens.at(item, handle).nodes
        from palladion.mobject.handle import family_nodes

        return family_nodes([handle], type(item).__name__)

    def presence(self) -> None:
        """AD5's presence and paint slots (see the module's docstring). The scene-list
        model's verdicts are computed for every scene (`listpresence.verdicts`, C3 AD17)
        unless the arm is `listpresence.TREE_ONLY`. On the historical model's arm,
        a scene the model decides is drawn by it (`_model_presence`); a stop, and every scene
        on `listpresence.TREE`, is drawn by the tree's presence throughout."""
        from palladion.mobject.handle import family_nodes, shown_base
        from palladion.morph.morphing import Morphing

        from . import listpresence

        arm = getattr(self, "arm", None)
        if self.__dict__.get("_on_lists_asked") or self.__dict__.get("_reached_asked"):  # the same run, read for
            # `on_lists`' and `model_reached`'s check as well
            run = listpresence.entries(self)
            self._check_on_lists(run)
            self.model_verdicts = None if arm is listpresence.TREE_ONLY else run[0]
        else:
            self.model_verdicts = None if arm is listpresence.TREE_ONLY else listpresence.verdicts(self)

        events: dict[int, _Presence] = {}
        nodes: dict[int, Node] = {}
        introduced: set[int] = set()
        # Only the historical comparison needs the final node-to-node links.
        after: dict[int, Node] = {}
        frame_only: dict[int, None] = {}
        removed: set[int] = set()
        band_of: dict[int, tuple] = {}  # a node in an owner's slot -> (it, the owner whose paint band it takes)
        inner_sources: set[int] = set()  # replacements' sources drawn inside an owner (a morph's bake reads them)

        def add(n: Node, ev: _Event) -> None:
            nodes[id(n)] = n
            events.setdefault(id(n), _Presence()).events.append(ev)

        # A member a layout container adopts for a pose is structure until that pose: it keeps
        # its own presence (below), and an introduction of its owner brings it on only where
        # the tree proves the introduction follows the pose (time decides, not tree order).
        posed_by: dict[int, list] = {}  # node id -> the poses that bring it on
        joined_by: dict[int, list] = {}  # node id -> the poses that add it to a container
        released_by: dict[int, list] = {}  # node id -> the poses that take it out of one
        posed_tops: set[int] = set()
        for item, *_ in self.presence_items:
            for n in family_nodes(getattr(item, "_structural", list)(), type(item).__name__):
                posed_tops.add(id(n))
                for x in _subtree(n):
                    posed_by.setdefault(id(x), []).append(item)
            if getattr(item, "_layout_calls", None):
                joins, leaves = item._presence()
                for hs, into in ((joins, joined_by), (leaves, released_by)):
                    for n in family_nodes(hs, type(item).__name__):  # the membership edge: the top node
                        into.setdefault(id(n), []).append(item)

        def released_before(nid: int, item: Item) -> bool:
            """Whether a pose the tree orders before `item` took the node out of its
            container, and no pose between them put it back. A release the tree does not
            order against the introduction is refused: which comes first is the solve's."""
            for r in released_by.get(nid, ()):
                if r is not item and not self.before(r, item) and not self.before(item, r):
                    raise NotImplementedError(f"{r!r} takes a member out of its container, and {item!r} brings the "
                                              "container on at a time the timeline's structure does not order against "
                                              "it: write the two in a Sequential, so the introduction knows which "
                                              "members the container has")
            return any(self.before(r, item) and not any(self.before(r, j) and self.before(j, item)
                                                         for j in joined_by.get(nid, ()))
                       for r in released_by.get(nid, ()))

        placements = [_Placement(c) for c in self.core.root.children if id(c) in self.present]

        def place_again(n: Node, how, item: Item, iv, which: str, order: int) -> None:
            """Fold an explicit move into its own introduction. An existing drawing
            keeps the band it already occupies, not a new introduction's band."""
            ev = _Event(0.0, iv, which, item, order)
            for k in range(len(placements) - 1, -1, -1):
                p = placements[k]
                if p.node is n and p.edge is not None and p.edge.item is item and p.order == order:
                    placements.pop(k)
                    after.pop(id(n), None)
                    p.move = how
                    placements.append(p)
                    return
            placements.append(_Placement(n, ev, n, move=how))

        def introduce(h, item: Item, iv, which: str, order: int, source=None, *, stays: bool = False) -> None:
            """`h` comes on, in `source`'s place where one is given; `stays`: which stays on under it."""
            src = self._nodes_at(item, source) if source is not None else []
            slot = its = src[-1 if stays else 0] if src else None
            while slot is not None and slot.parent is not None and slot.parent is not self.core.root:
                slot = slot.parent
            inner = slot is not its
            instant = (id(self.item_of[id(iv)]), which, order)
            # Only a real member is anchored by its parent. A top-level drawing
            # that once borrowed a parent's band can have left in the meantime.
            if which == "start" and slot is not None and not inner and not self._manim_clock() and not (
                    here_at(slot, (self.item_of[id(iv)], which, order)) if stays else on_screen(slot, ("out", *instant))):
                slot = None
            of_several = {id(top_of(n)): top_of(n) for n in src} if stays or which == "start" and isinstance(
                item, Morphing) else {}
            for top in self._nodes_at(item, h):
                if top.parent is None or top.parent is self.core.root:
                    if slot is not None or not on_screen(top, ("in", *instant)):
                        placements.append(_Placement(top, _Event(0.0, iv, which, item, order), slot, inner))
                        placements[-1].family = (None if stays else source, of_several) if len(of_several) > 1 else ()
                skip: set[int] = set()
                for n in _subtree(top):  # introducing a node introduces what it owns
                    if id(n) in skip:
                        continue
                    if n is not top and id(n) in posed_by and not any(self._before(pose, item)
                                                                         for pose in posed_by[id(n)]):
                        continue
                    if n is not top and released_before(id(n), item):  # a member no longer, with its family
                        skip.update(id(x) for x in _subtree(n))
                        continue
                    add(n, _Event(1.0, iv, which, item, order, span=which == "start"))
                introduced.add(id(top))
                if slot is not None and self.model_verdicts is not None:
                    after[id(top)] = slot
                    band = slot if inner else band_of.get(id(slot), (None, None))[1]
                    if band is not None and (top.parent is None or top.parent is self.core.root):
                        band_of[id(top)] = (top, band)
                a = top.parent
                while a is not None and a is not self.core.root:  # an item's owner: a frame only
                    add(a, _Event(1.0, iv, which, item, order, span=which == "start"))
                    frame_only[id(a)] = None
                    top_a = a
                    a = a.parent
                    if a is None or a is self.core.root:
                        if id(top_a) not in introduced and id(top_a) not in self.present:
                            placements.append(_Placement(top_a, _Event(0.0, iv, which, item, order),
                                                         None if self._manim_clock() else slot, inner))
                        introduced.add(id(top_a))

        def brings_on(top: Node, n: Node, item: Item) -> bool:
            """Whether `item`'s introduction of `top` brings `n`, a node under it, on: as
            `introduce` walks it, a member a pose not yet played holds, or one released
            before `item`, stays off with what it holds."""
            while n is not top:
                if id(n) in posed_by and not any(self._before(pose, item) for pose in posed_by[id(n)]):
                    return False
                if released_before(id(n), item):
                    return False
                n = n.parent
            return True

        def remove(h, item: Item, iv, order: int, which: str = "end") -> None:
            lens = self.__dict__.get("lens")
            for top in lens.leaving(item, h) if lens is not None else self._nodes_at(item, h):
                for n in _subtree(top):  # what an owner draws leaves with it: a later frame-only
                    add(n, _Event(0.0, iv, which, item, order))  # return of the owner brings none of it
                    removed.add(id(n))

        def of(item, name: str) -> list:
            only = self.presence_methods.get(id(item))
            if only is not None and name not in only:
                return []
            # replacements: the compile's one answer per item, which the proof of points reads too
            return list(self.replacements.of(item)) if name == "replaces" else getattr(item, name)()

        # Each top node's own introductions and removals (an owner brought on as a frame only
        # is not introduced), in authored order, to tell whether an introduction finds it on
        # screen (`_on_screen`): (kind, the item whose interval it is at, its edge, order).
        changes_of: dict[int, list] = {}
        frames_of: dict[int, list] = {}  # top node id -> its members' introductions (for `on_screen_at` alone)
        for item, start_iv, end_iv, start_order, end_order in self.presence_items:
            swaps = of(item, "replaces")  # at the start, the source off and the handle on in its slot
            for kind, edge, iv, order, hs in (
                    ("out", "start", start_iv, start_order, [source for _, source in swaps]),
                    ("in", "start", start_iv, start_order, [h for h, _ in swaps]),
                    ("in", "start", start_iv, start_order, of(item, "introduces")),
                    ("in", "end", end_iv, end_order, [h for h, _ in of(item, "introduces_at_end")]),
                    ("out", "end", end_iv, end_order, of(item, "removes"))):
                # A family can declare one replacement per member, all taking
                # the same source. They observe one departure, not each other.
                seen = set()
                for h in hs:
                    for n in self._nodes_at(item, h):
                        if id(n) in seen:
                            continue
                        seen.add(id(n))
                        if n.parent is None or n.parent is self.core.root:
                            changes_of.setdefault(id(n), []).append((kind, self.item_of[id(iv)], edge, order))
                        elif kind == "in":  # a member brought on brings its top owner on as a frame
                            top = n
                            while top.parent is not None and top.parent is not self.core.root:
                                top = top.parent
                            frames_of.setdefault(id(top), []).append((kind, self.item_of[id(iv)], edge, order))
        verdicts: dict[int, dict] = {}

        def on_screen(top: Node, key: tuple) -> bool:
            if id(top) not in verdicts:
                verdicts[id(top)] = self._on_screen(id(top) in self.present, changes_of.get(id(top), []))
            return verdicts[id(top)][key]

        def here_at(top: Node, instant: tuple) -> bool:
            """Whether `top` is on screen when what comes on at `instant` (an item, its edge, the order) does."""
            return self._verdict_at(id(top) in self.present, changes_of.get(id(top), []), ("in", *instant))

        def on_screen_at(top: Node, end_iv, order: int) -> bool:
            """Whether `top` is on screen at the end edge `end_iv` (the item whose interval it
            is, as the recorded changes name it, `order` among what happens there), before
            what happens there at `order`: the one question, against the node's own changes
            and its members' introductions (which bring it on as a frame), none of which it
            adds to."""
            probe = ("in", self.item_of[id(end_iv)], "end", order)
            return self._verdict_at(id(top) in self.present,
                                    changes_of.get(id(top), []) + frames_of.get(id(top), []), probe)

        def inside(item: Item, group) -> bool:
            while item is not None:
                if item is group:
                    return True
                item = self.places[id(item)].parent
            return False

        deferred: dict[int, list] = {}  # node id -> (item, group) whose cleanup at the group's end puts it on
        # What the script says at a moment, `(edge, node, value)`: a `z_index`, whether it shows, whether it
        # is in the foreground; and the parts of an owner sent to its front or back, by the owner.
        z: list = []
        shows: list = []
        fronts: list = []
        inner: dict[int, list] = {}

        def top_of(n: Node) -> Node:
            while n.parent is not None and n.parent is not self.core.root:
                n = n.parent
            return n

        def say(what: str, h, value, ev: _Event) -> None:
            if what in ("z_index", "visible"):
                if h.node is not None:
                    (z if what == "z_index" else shows).append(
                        (ev, h.node, value if what == "z_index" else shown_base(value)))
                return
            nodes = self._nodes_at(ev.item, h)
            for shell in {id(n.parent): n.parent for n in nodes if n.parent is not None and n.parent.type_name == "Morphs"
                          }.values():  # said of all a morph drew together, it is said of their group
                if self._drawn_together(ev.item, shell) <= {id(n) for n in nodes}:
                    nodes = [shell, *(n for n in nodes if n.parent is not shell)]
            if what == "foreground":
                fronts.extend((ev, n, value) for n in dict.fromkeys(map(top_of, nodes)))
                return
            if isinstance(value, tuple):  # ("under", another) or ("over", another)
                tops = list(dict.fromkeys(map(top_of, nodes)))
                where, by = value[0], [t for t in map(top_of, self._nodes_at(ev.item, value[1]))
                                       if all(t is not n for n in tops)]
                for n in tops if where == "under" else reversed(tops):
                    place_again(n, (where, by), ev.item, ev.interval, "start", ev.order)
                return
            for n in nodes:
                if top_of(n) is not n:
                    inner.setdefault(id(n.parent), []).append((ev, n, value))
                elif value != "last" or not any(p.node is n and p.edge is not None and p.edge.item is ev.item
                                                for p in placements):  # "last": in front if it is there already
                    place_again(n, "back" if value == "back" else "top", ev.item, ev.interval, "start", ev.order)
        for item, start_iv, end_iv, start_order, end_order in self.presence_items:
            for h, source in of(item, "replaces"):  # the source leaves as the handle takes its slot
                # a source drawn inside an owner leaves alone; the handle takes the owner's slot
                src = self._nodes_at(item, source)
                ids = {id(n) for n in src}
                for n in src:
                    if n.parent is not None and n.parent is not self.core.root and id(n.parent) not in ids:
                        self._refuse_inner_source(item, n)
                        inner_sources.add(id(n))
                    x = n  # brought back with it: by its own introduction, or by an owner's that brings it on
                    while x is not None and x is not self.core.root:
                        for earlier, group in deferred.get(id(x), ()):
                            if x is not n and not brings_on(x, n, earlier):
                                continue  # a member no longer when the owner comes back: it stays off
                            if inside(item, group):  # it would come back at the group's end, after this took it off
                                with_owner = "" if x is n else f" with {_name(x)}"
                                raise PresenceRefused(
                                    "MANIM_FORM_UNSUPPORTED",
                                    f"{type(item).__name__} replaces {_name(n)}, which {type(earlier).__name__} puts "
                                    f"on screen{with_owner} only when the {type(group).__name__} that holds both ends "
                                    "(Manim cleans a group's members up at its end): write the two in a Sequential, "
                                    f"`Sequential({_written(earlier)}, {_written(item)})` in "
                                    f"place of the {type(group).__name__}, which plays as two plays do",
                                    *_site(item))
                        x = x.parent
                remove(source, item, start_iv, start_order, "start")
                introduce(h, item, start_iv, "start", start_order, source)
            # what fades into another's place: what it brings on lies directly over that one, and leaves its order alone
            whose = None if self._manim_clock() else getattr(item, "_takes_place_of", lambda: None)()
            brought = of(item, "introduces")
            for h in brought:
                introduce(h, item, start_iv, "start", start_order, whose, stays=whose is not None)
            brought = [] if whose is None else [*brought, *(h for h, _ in of(item, "replaces"))]
            if brought and not any(here_at(
                    top_of(n), (self.item_of[id(start_iv)], "start", start_order)) for n in self._nodes_at(item, whose)):
                whose = brought[-1]  # that one isn't there: what came on in its stead has a place of its own
            for h, source in of(item, "introduces_at_end"):
                group = self.item_of.get(id(end_iv))
                if end_iv is not self.intervals.get(id(item)) and group is not None:  # a cleanup deferred
                    for n in self._nodes_at(item, h):
                        deferred.setdefault(id(n), []).append((item, group))
                introduce(h, item, end_iv, "end", end_order, source or whose, stays=source is None and whose is not None)
            for h in of(item, "removes"):
                remove(h, item, end_iv, end_order)
            said = _Event(0.0, getattr(item, "during", None) or start_iv, "start", item, start_order)
            for what, h, value in item._said():  # a group's member says it at its own start
                say(what, h, value, said)
            for h, how in of(item, "places") if whose is None else ():
                for n in self._nodes_at(item, h):
                    while n.parent is not None and n.parent is not self.core.root:
                        n = n.parent
                    place_again(n, "top" if how == "front" else "back", item, start_iv, "start", start_order)
            at_end = None
            for h, how in of(item, "places_at_end") if whose is None else ():  # a clean-up's `scene.add` of a node on screen
                if at_end is None:  # what the item brings on at its end
                    at_end = {id(n) for h2, _ in of(item, "introduces_at_end")
                              for n in self._nodes_at(item, h2)}
                for n in self._nodes_at(item, h):
                    if n.parent is not None and n.parent is not self.core.root:
                        continue  # drawn inside an owner: it keeps the owner's place (a named difference)
                    if id(n) not in at_end and not on_screen_at(n, end_iv, end_order):
                        continue  # off screen there: nothing to place again
                    # one the item brings on there folds into its introduction (`place_again`)
                    place_again(n, "top" if how == "front" else "back", item, end_iv, "end", end_order)

        z = self._z_of_morphs(z)
        self._warn_off_screen(events, of)
        # Which nodes keep their own visibility: an introduced top node, a removed node,
        # and every member of an owner brought on as a frame only (each waits for its own
        # introduction or its owner's whole one). The rest follow their parent.
        own: dict[int, None] = {}  # in the order the timeline names the nodes: the wire is stable
        for nid, n in nodes.items():
            if id(n) in self.present and nid not in removed:
                continue  # on screen from frame 0, never removed: nothing to write
            p = n.parent
            if nid in removed or p is None or p is self.core.root or id(p) in frame_only or nid in posed_tops \
                    or id(p) in self.present and id(n) not in self.present:
                own[nid] = None
        with_owner = {} if self._manim_clock() else self._shown_with_owner(own, nodes, events)
        # A node is drawn where it is present and its authored `visible` holds (AD3): read
        # the authored value before presence writes anything.
        for n, steps in _by_node(self._shows_of_morphs(shows)):
            self._write_said(n, "visible", steps, apart=id(n) in own)
        authored = {nid: _authored_visible(nodes[nid]) for nid in own}
        targets: dict[int, tuple] = {}
        for nid in list(own):
            n = nodes[nid]
            if n.parent is None:
                self.core.root.add(n)  # attached in its slot below
            elif nid in inner_sources:  # a source in an owner never on screen: kept, off, for the bake to read
                top = n
                while top.parent is not None and top.parent is not self.core.root:
                    top = top.parent
                if top.parent is None and top is not self.core.root and top.type_name != "Scene" \
                        and id(top) not in own:
                    self.core.root.add(top)
                    top.visible = 0.0
            targets[nid] = self.presence_target(n, authored[nid], id(n) in self.present or nid in with_owner)
        self._keep_copied_sources()
        # Members of a frame-only owner that nothing introduces stay off.
        for oid in frame_only:
            for c in nodes[oid].children:
                if id(c) not in own and id(c) not in self.present:
                    c.visible = 0.0
        model = self.model_verdicts
        if arm not in (None, listpresence.TREE_ONLY, listpresence.TREE) and model is not None and model.stop is None:
            self.__dict__["_model_drew"] = True
            self._model_presence(model, arm, events, own, targets, removed, after, band_of)
        else:
            # Keep proof of a sole departure for live owner reads (no return).
            departures = self.__dict__["_tree_departures"] = {}
            edges = self.__dict__["_presence_edges"] = {}  # node id -> its writes of presence (a trail's start)
            for nid in own:
                evs = events[nid].events[with_owner.get(nid, 0):]
                kept = self.write_presence(targets[nid], evs, nid in removed)
                edges[nid] = [ev for ev, _ in kept]
                if len(kept) == 1 and not kept[0][0].value:
                    departures[nid] = self.item_of.get(id(kept[0][0].interval))
            for nid, seq in frames_of.items():
                changes_of.setdefault(nid, []).extend(seq)
            self.placement_ranks(placements, changes_of, z, fronts)
        self._order_parts([p.node for p in placements], inner)
        self.core.root.add(*self.presence_trackers)

    def _shown_with_owner(self, own: dict, nodes: dict, events: dict) -> dict[int, int]:
        """Node id -> how many of its first edges its owner's presence makes for it. A node whose
        `visible` an animation writes (a reveal of a plane's lines, which changes its two forms over)
        cannot take its introduction there as well: one absolute clip at a time. Where it comes on with
        its owner, the owner's presence shows it, and only the edges of its own that follow are
        written; one that has none is left out of `own`."""
        def edge(ev: _Event) -> tuple:
            return id(ev.item), id(ev.interval), ev.which, ev.value

        out = {}
        for nid in list(own):
            n = nodes[nid]
            if n.parent is None or id(n.parent) not in own or not n.clips("visible"):
                continue
            mine, owners = events[nid].events, events[id(n.parent)].events
            k = 0
            while k < min(len(mine), len(owners)) and edge(mine[k]) == edge(owners[k]):
                k += 1
            if k == len(mine) and k:
                del own[nid]
            elif k and mine[0].value:
                out[nid] = k
        return out

    def _warn_off_screen(self, events: dict, of) -> None:
        """Warns of an animation whose object is not on screen when it starts: one that a
        rewrite left for another (`Transform(a, b)` keeps `a`, `ReplacementTransform(a, b)` puts
        `b` in its place) while the other stays there, a fade of one that was never shown, or a
        change of one that nothing has shown yet or that something took off (`_unseen`)."""
        from palladion.mobject.animate import AnimationBuilder
        from palladion.morph.fade import FadeTransform
        from palladion.morph.matching import TransformMatchingShapes
        from palladion.morph.transform import ReplacementTransform, Transform

        if self._manim_clock():
            return
        rewrites = (Transform, ReplacementTransform, TransformMatchingShapes, FadeTransform)
        left: dict[int, list] = {}  # node id -> (a rewrite after which it is off, what it is of, what is on instead)
        leaving: dict[int, list] = {}  # node id -> the animations that take it off
        for item, *_ in self.presence_items:
            if _at_line(item):
                continue
            if isinstance(item, rewrites):
                here, off = item.mobject, item.target_mobject
                if not isinstance(item, Transform):
                    here, off = off, here
                for n in self._nodes_at(item, off):
                    left.setdefault(id(n), []).append((item, off, here))
            for h in of(item, "removes"):
                for n in self._nodes_at(item, h):
                    leaving.setdefault(id(n), []).append(item)

        def together(x, y) -> bool:
            return not self.before(x, y) and not self.before(y, x)

        for item, start_iv, _, order, _ in self.presence_items:
            if not isinstance(item, Animation) or _at_line(item):
                continue
            now = ("out", self.item_of[id(start_iv)], "start", order)
            for h in item.mobjects:
                rewritten = isinstance(item, rewrites)
                fades = not rewritten and any(x is h for x in of(item, "removes"))
                if not (fades or rewritten or isinstance(item, AnimationBuilder) and item.length[1] > 0):
                    self._unseen(events, of, item, h, now)
                    continue
                nodes = self._nodes_at(item, h)
                after = [r for n in nodes for r in left.get(id(n), ()) if self.before(r[0], item)]
                if not after:
                    if fades and nodes and not any(self._ever_shown(events, n, now) for n in nodes):
                        _warn_off(item, h)
                    elif not fades:
                        self._unseen(events, of, item, h, now)
                    continue
                states = {id(n): self._shown(events, n, now) for n in nodes}
                if not fades and any(states.values()):
                    continue  # a group moved with what is on screen in it
                for rewrite, off, here in reversed(after):
                    stays = self._nodes_at(item, here)
                    if not any(states.get(id(n)) for n in self._nodes_at(rewrite, off)) \
                            and any(self._shown(events, n, now) for n in stays) \
                            and not any(together(x, item) for n in stays for x in leaving.get(id(n), ())):
                        _warn_off(item, off, rewrite, here)
                        break
                else:
                    if fades and not any(self._ever_shown(events, n, now) for n in nodes):
                        _warn_off(item, h)

    def _unseen(self, events: dict, of, item: Animation, h, now: tuple) -> None:
        """Warns where `item` changes `h` over some time and `h` is off screen from its start to
        its end: an effect does not put its subject on screen. One that brings something on
        itself, one that acts on what draws nothing, and one whose subject may come on while
        it plays say nothing here; one of an object nothing ever shows is refused by name
        (`never_on_screen`)."""
        if item.length[1] <= 0 or isinstance(item, AnimationGroup) \
                or any(of(item, name) for name in ("introduces", "introduces_at_end", "replaces", "removes")):
            return
        from palladion.core import Tracker

        view = self.s.__dict__.get("_view")  # the camera's (`view.py`), which has no presence, as a tracker has none
        nodes = [n for n in self._nodes_at(item, h) if n is not view and not isinstance(n, Tracker)]
        if not nodes or any(self._shown(events, n, now) for n in nodes):
            return
        gone = comes = None
        edges = [ev for i in {id(x): x for n in nodes for x in self._near(n)} for ev in
                 (events[i].events if i in events else ())]
        for ev in edges:
            if ev.value:
                if not self.before(item, ev.item):
                    return  # it comes on while this plays, or in an order the timeline leaves open
                if comes is None or self.before(ev.item, comes):
                    comes = ev.item
            elif self.before(ev.item, item) and (gone is None or self.before(gone, ev.item)):
                gone = ev.item
        if edges:
            _warn_unseen(item, h, gone, comes)

    def _near(self, node: Node) -> list[Node]:
        """`node`, the nodes it holds and those that hold it."""
        near = _subtree(node)
        while (node := node.parent) is not None and node is not self.core.root:
            near.append(node)
        return near

    def _ever_shown(self, events: dict, node: Node, now: tuple) -> bool:
        """Whether something put `node`, or one it holds or is held by, on screen by `now`; one
        whose order is not known did."""
        for x in self._near(node):
            if id(x) in self.present:
                return True
            for ev in events[id(x)].events if id(x) in events else ():
                e = ("in" if ev.value else "out", self.item_of[id(ev.interval)], ev.which, ev.order)
                if self._instant_order(e, now) < (1 if ev.value else 0):
                    return True
        return False

    def _shown(self, events: dict, node: Node, now: tuple) -> bool:
        """Whether `node`, or one it holds or is held by, is on screen at `now`. One whose order
        is not known is."""
        for x in self._near(node):
            on, latest = id(x) in self.present, None
            for ev in events[id(x)].events if id(x) in events else ():
                e = ("in" if ev.value else "out", self.item_of[id(ev.interval)], ev.which, ev.order)
                first = self._instant_order(e, now)
                if first == 0 and ev.value:
                    return True
                if first < 0 and (latest is None or self._instant_order(latest, e) <= 0):
                    latest, on = e, bool(ev.value)
            if on:
                return True
        return False

    def _keep_copied_sources(self) -> None:
        """A morph's source that nothing puts on screen (`TransformFromCopy(x, t)` of an `x`
        never added: Manim's play adds only its subject, the target, and copies `x`, never
        drawing it) is kept, off, for the bake to read, as a source inside an owner never on
        screen is: its outermost owner joins the scene with `visible` 0. One that an item
        acts on is left out, so `never_on_screen` names it (Manim's play of that item puts
        it on screen, which a kept-off owner would not draw). Whether one follows what changes
        is asked once every kept tree is on the scene (`_check_following_kept`)."""
        from palladion.core.nodes import Morph

        def outermost(n):
            while n.parent is not None and n.parent is not self.core.root:
                n = n.parent
            return n

        acted = {id(outermost(n)) for n, _ in self.touched.values()}
        stack = list(self.core.root.children)
        while stack:
            x = stack.pop()
            stack.extend(x.children)
            if not isinstance(x, Morph) or not isinstance(x.source, Node):
                continue
            top = outermost(x.source)
            if top.parent is None and top is not self.core.root and top.type_name != "Scene" and id(top) not in acted:
                self.__dict__.setdefault("_following", []).append((x.source, top, "a morph's source"))
                self.core.root.add(top)
                top.visible = 0.0
                self.__dict__.setdefault("_kept_off", set()).add(id(top))

    def classify_sub_frame_plays(self) -> None:
        """Once per compile, before the declaration pass and every `on_lists` answer on either
        route: on the comparison arm and the default clock, every play whose authored duration is
        under one frame (`_sub_frame`), a remover or not, where the model stops
        (`listpresence._verdicts`) and the tree decides its timing, as on trunk. Manim draws such
        a play once; parity is to come as a proved feature in the compile's timing solve, not in
        presence (C3's ruling D on the fail-closed wave's fourth read). Read from the authored
        run times and the frame rate, never an interval; it calls no author method (SDK
        properties such as `Write.length` may compute lazily), so no `removes()` is asked before
        its `_plan`, and every reader of the model sees the one classification."""
        from . import listpresence
        from .animation import Animation as SdkAnimation

        out: list = []
        self.__dict__["_sub_frame"] = out
        # A native score need not draw from the replay for an explicit
        # membership query to need its sub-frame boundary.
        if getattr(self, "arm", None) in (None, listpresence.TREE) or self._manim_clock():
            return
        fps = float(self.s.frame_rate)
        out.extend(it for it in self.items if isinstance(it, SdkAnimation) and it.length[0] == "fixed"
                   and 0 < float(it.length[1]) * fps < 1)

    def _model_presence(self, model, arm, events: dict, own: dict, targets: dict, removed: set, after: dict,
                        band_of: dict | None = None) -> None:
        """The model's arm (C3 AD17, design M): every top node the model names is on screen
        where the model's lists draw it at each boundary (`listpresence.Step`), except from
        the set-up of the leaf that replaces it (its play's start, or a lagged group's frame
        for it) until that play's end (the play draws it through a node of its own, the
        morph); every other node keeps the tree's presence
        (nodes the model has no name for, and below an owner's node: named differences).
        The order at each boundary is the model's, with each node the model does not name
        that a play brings on put after the node whose slot it takes (`after`: a morph's
        source, a part's outermost owner), else on top; `arm.write_order` writes it."""
        from .listpresence import _leaves as leaves

        root = self.core.root
        named = model.named
        for n in named.values():
            if n.parent is None:
                root.add(n)  # the model draws it: on the scene, in the root's order below
        for nid in own:
            if nid not in named:
                self.write_presence(targets[nid], events[nid].events, nid in removed)
        drawn = [{id(n) for n in s.drawn} for s in model.steps]

        def sources(items) -> set:  # the top nodes `items` replace
            got = set()
            for it in items:
                for _, source in self.replacements.of(it):
                    for n in self._nodes_at(it, source):
                        if n.parent is root:
                            got.add(id(n))
            return got

        def key_of(s) -> int:
            return id(s.play[0]) if s.play else id(s.item)

        later: dict = {}  # play -> the leaves a lagged group sets up at a frame of their own
        for s in model.steps:
            if s.kind == "frame":
                later.setdefault(key_of(s), set()).update(id(x) for x in leaves([s.item]))
        replaced: list = []  # per step, the top nodes an open play draws through a node of its own
        current: dict = {}  # play -> the top nodes it replaces so far
        for s in model.steps:
            key = key_of(s)
            if s.kind == "begin":  # from each leaf's own set-up: the play's start, its frame, or its finish
                current[key] = sources(x for x in leaves(s.play)
                                       if id(x) not in later.get(key, ()) and id(x) not in model.finish)
            elif s.kind == "frame":
                # every leaf under the member set up here: right only because a Succession
                # holding a Succession is a stop (`listpresence._unported`), so no leaf under
                # it has a set-up, or a finish, of its own
                current.setdefault(key, set()).update(sources(leaves([s.item])))
            elif s.kind == "end":
                current.pop(key, None)
                # a leaf set up only in the finish draws through its morph from the end alone
                replaced.append(set().union(*current.values(), sources(x for x in leaves(s.play)
                                                                         if id(x) in model.finish)))
                continue
            replaced.append(set().union(*current.values()))
        initial = {id(n) for n in model.initial}
        for nid, n in named.items():
            on0 = nid in initial
            target = targets.get(nid)
            if target is None:
                target = self.presence_target(n, _authored_visible(n), on0)
            else:  # its base is the model's, before the timeline
                node, prop, on, off = target
                if prop == "visible":
                    node.visible = on[0] if on0 else off[0]
                else:
                    node.value = on if on0 else off
            evs, cur = [], on0
            for s, d, r in zip(model.steps, drawn, replaced, strict=True):
                v = nid in d and nid not in r
                if v != cur:  # an introduction holds its frame, as the tree's do (`write_presence`)
                    evs.append(_Event(1.0 if v else 0.0, self.intervals[id(s.item)], s.edge, s.item, s.index,
                                      span=v))
                    cur = v
            if evs:
                self.write_presence(target, evs, True)
        self.paint_order({}, after)  # the root's order, as the tree's: the ranks the arm writes decide
        arm.write_order(self, self._model_order(model, events, named, after, band_of or {}))

    def _model_order(self, model, events: dict, named: dict, after: dict, band_of: dict | None = None) -> ModelOrder:
        """The paint order before the timeline and at each boundary (`_model_presence`):
        the model's, with each top node it does not name inserted from the boundary where
        a play brings it on, after the node whose slot it takes (directly after it and the
        others taking that slot so far), else on top. A replacement's node whose source is a
        group of several (a matching transform's morph, drawing its matched members) takes
        the slot of the group's first member the model draws (`morph.matching`: in the place
        of the source's first)."""
        from palladion.mobject.handle import family_nodes

        root = self.core.root
        stood: dict = {}  # id(a replacement's top node) -> the top nodes of its source, in family order
        for it in self.items:
            for stand, source in self.replacements.of(it):  # the compile's one frozen answer (`replacements`)
                if stand is None or source is None:
                    continue
                for top in self._nodes_at(it, stand):
                    if top.parent is root and id(top) not in after:
                        stood.setdefault(id(top), [n for n in self._nodes_at(it, source)
                                                   if n.parent is root])
        at_step: dict = {}  # (id(item), edge) -> the first step on that edge
        for k, s in enumerate(model.steps):
            for it in (s.play if s.kind != "frame" else [s.item]):
                at_step.setdefault((id(it), s.edge), k)
        tops = list(root.children)
        copied: dict = {}  # id(a fade's copy's top node) -> its source: Manim's group (source, copy) of the fade
        copy_of: dict = {}  # id(that top node) -> the ids its fade's SDK item goes by (a step's `copies`)
        for it in self.items:
            copies = getattr(it, "_copies", None)
            if copies is None or getattr(it, "mobject", None) is None:
                continue
            for top in family_nodes(list(copies()), type(it).__name__):
                if top.parent is root:
                    copied.setdefault(id(top), it.mobject.node)
                    copy_of.setdefault(id(top), (id(it), id(played(it))))
        intro: dict = {}  # id(node) -> the step a play brings it on at
        outro: dict = {}  # id(node) -> the first step after that where it goes off: it leaves the order there
        anchor: dict = {}  # id(node) -> the top node whose slot it takes
        stands: dict = {}  # id(node) -> the replaced top node whose band it paints in (a stand-in's, not a copy's)
        for c in tops:
            if id(c) in named or id(c) not in events:
                continue
            for ev in events[id(c)].events:
                k = at_step.get((id(ev.item), ev.which)) if ev.value == 1.0 else None
                if k is not None:
                    intro.setdefault(id(c), k)
            if id(c) in intro:
                offs = [at_step.get((id(ev.item), ev.which)) for ev in events[id(c)].events if ev.value == 0.0]
                offs = [k for k in offs if k is not None and k > intro[id(c)]]
                if offs:
                    outro[id(c)] = min(offs)
            for src, into in ((after.get(id(c)), stands), (after.get(id(c), copied.get(id(c))), anchor)):
                while src is not None and src.parent is not None and src.parent is not root:
                    src = src.parent
                if src is not None:
                    into[id(c)] = src
        out = ModelOrder(initial=list(model.initial))
        active: list = []
        for k, s in enumerate(model.steps):
            active = [c for c in active if outro.get(id(c), len(model.steps)) > k]  # a finished stand-in leaves
            active += [c for c in tops if intro.get(id(c)) == k]
            seq = list(s.drawn)
            placed: dict = {}  # id(c) -> the top node it went in above, this step (a fade's slot or its anchor)
            rank: dict = {}  # id(a fade's copy placed this step) -> its fade's place among the step's copies
            order = {i: r for r, i in enumerate(s.copies)}  # Manim's paint order of the open fades' copies
            bottom: list = []  # the ranks of the fade copies drawn below every top node, this step
            for c in active:
                a = anchor.get(id(c))
                mine = next((i for i in copy_of.get(id(c), ()) if i in s.copies), None)
                slot = s.copies[mine] if mine is not None else False
                if mine is not None:
                    rank[id(c)] = order[mine]
                if slot is None:  # a fade's copy drawn below every top node: copies of fades that share
                    # the place keep Manim's order of their fades, and each fade's its members' order
                    at = sum(r <= order[mine] for r in bottom)
                    seq.insert(at, c)
                    bottom.insert(at, order[mine])
                    continue
                if slot is not False:  # where the model's lists draw the copy (`listpresence._drawn_and_copies`)
                    a = slot
                if a is None and id(c) in stood:  # the first member of its source the model draws here
                    a = next((n for n in stood[id(c)] if any(x is n for x in seq)), None)
                at = next((i + 1 for i, x in enumerate(seq) if x is a), None) if a is not None else None
                if at is None:
                    seq.append(c)
                    continue
                # past what went in above the same node before it: a fade's copies keep their
                # members' order, as Manim's group draws them (L'.0 ... L'.N), and copies of fades
                # that share the place Manim's order of their fades (`s.copies`)
                while at < len(seq) and placed.get(id(seq[at]), anchor.get(id(seq[at]))) is a and \
                        (id(c) not in rank or rank.get(id(seq[at]), -1) <= rank[id(c)]):
                    at += 1
                seq.insert(at, c)
                placed[id(c)] = a
            parts: dict = {}  # id(owner) -> its parts' targets drawn here, in the model's order
            for x in seq:
                got = (band_of or {}).get(id(x))
                if got is not None and id(x) in named and any(o is got[1] for o in seq):
                    parts.setdefault(id(got[1]), (got[1], []))[1].append(x)
            for owner, block in parts.values():  # a part's target paints directly above its owner, where
                # Manim's replace puts it among the owner's members (the tree's `_band`; a named difference):
                # an owner's targets move as one block, in the model's order
                seq = [x for x in seq if not any(x is n for n in block)]
                at = next(i for i, x in enumerate(seq) if x is owner) + 1
                seq[at:at] = block
            out.steps.append((s, seq))
        band = {id(n): n for n in named.values()}
        for nid, (_, owner) in (band_of or {}).items():  # one in an owner's slot (a part's target): the owner's
            if nid in band:
                band[nid] = owner
        for c in tops:
            if id(c) in intro:  # a stand-in orders by the z_index of the node it replaces; a fade's copy keeps
                # its own, as Manim's camera sorts the target's copy by its own z_index
                band[id(c)] = stands.get(id(c), c)
        out.band = band
        return out

    def write_model_order(self, order: ModelOrder) -> None:
        """The model's arm's order writer (C3 AD17 stage B'; stage A's was a test's fold into
        `z_index`): each top node's `paint_rank` is its place in the model's order, as a base
        before the timeline and a step at each boundary where it changes (`write_ranks`, one
        step per frame); a top node no order holds sits below every placed node of its
        `z_index`. A node in an owner's slot (`ModelOrder.band`) takes the owner's authored
        `z_index`, as in a native slot; every other `z_index` stays the author's."""
        root = self.core.root
        for n in root.children:
            b = order.band.get(id(n), n)
            if b is not n:
                n.z_index = b.base("z_index")
        base: dict = {}
        for pos, n in enumerate(order.initial):
            base[id(n)] = float(pos)
        for _, seq in order.steps:
            for pos, n in enumerate(seq):
                base.setdefault(id(n), float(pos))
        by_instant: dict = {}  # canonical instant -> [its latest step's event, {id(node): place}]
        for s, seq in order.steps:
            ev = _Event(0.0, self.intervals[id(s.item)], s.edge, s.item, s.index)
            got = by_instant.setdefault(self.canonical(ev), [ev, {}])
            got[0] = ev
            for pos, n in enumerate(seq):
                got[1][id(n)] = float(pos)
        for n in root.children:
            start = base.get(id(n), -1.0)
            steps, last = [], start
            for ev, places in by_instant.values():  # in time order: only the boundaries where it changes
                v = places.get(id(n))
                if v is not None and v != last:
                    steps.append((ev, v))
                    last = v
            self.write_ranks(n, start, steps, skip_equal=True)  # changes that cancel on one frame drop there

    def _refuse_inner_source(self, item: Item, n: Node) -> None:
        """A replacement's source `n` drawn inside an owner: its handle is drawn among the
        scene's own objects, so what its owners give it as it is drawn and the handle
        cannot carry is refused, naming the rewrite: an owner that places it on an
        in-world card (or in 3D), and an owner's opacity other than 1 at the start."""
        where = f"{type(item).__name__} at {item.site[0]}:{item.site[1]} replaces {_name(n)}"
        a = n  # the nearest embedding set, the node's own or an owner's, is where it is drawn (the evaluator's)
        while a is not None and a is not self.core.root and a.embedding == Node.EMBEDDINGS["inherit"]:
            a = a.parent
        if a is not None and a is not self.core.root and a.embedding in (Node.EMBEDDINGS["planar_in_world"],
                                                                         Node.EMBEDDINGS["curve_3d"]):
            card = "the in-world card" if a.embedding == Node.EMBEDDINGS["planar_in_world"] else "3D content"
            raise NotImplementedError(
                f"{where}, which is drawn on {card} {_name(a)}: the handle is drawn on the screen, among the "
                "scene's own objects, and a camera places the card, so the two have no fixed relation. Replace "
                f"{_name(a)} itself, or replace shapes drawn on the screen")
        a = n.parent
        while a is not None and a is not self.core.root:
            held = self.held(a, "opacity", at=item)
            if held != (1.0,):
                value = "not a number known at compile" if held is None else f"{held[0]:g}"
                raise NotImplementedError(
                    f"{where}, which is drawn inside {_name(a)}, whose opacity at the start is {value}: the handle "
                    "is drawn among the scene's own objects, without its owners' opacity, so it would jump to full "
                    f"opacity. Bring {_name(a)} to opacity 1 before the replacement (fade its members instead), or "
                    f"replace {_name(a)} itself")
            a = a.parent

    def _instant_order(self, e: tuple, f: tuple, *, as_written: bool = False) -> int:
        """-1 when change `e` is at or before change `f`'s instant and taken before it, 1
        when after, 0 for a tie or an unresolved comparison. Changes are `(kind, item, edge,
        order)`, the item the one whose interval's edge they sit on. At one instant of one
        item, authored order decides (Manim begins a group's members in their order); a
        group's start comes before what its members do, its end (a cleanup) after; then
        the tree's order (`_before`: a removal at an item's end comes before an
        introduction at the next one's start, what ends before what begins); at an
        instant shared by branches, phase then authored order (`as_written`: what ends, then the
        rest as authored, an instant edit no sooner than a start). Across branches
        compare their proved windows or the build's solved frames."""
        (_, x, xe, xo), (_, y, ye, yo) = e, f
        if x is y:
            if xe == ye:
                return -1 if xo < yo else 1 if xo > yo else 0
            return -1 if xe == "start" else 1
        if self._holds(x, y):
            return -1 if xe == "start" else 1
        if self._holds(y, x):
            return 1 if ye == "start" else -1
        if self._before(x, y):
            return -1
        if self._before(y, x):
            return 1
        a, b = self._instant_of(x, xe), self._instant_of(y, ye)
        iv, jv = self.intervals[id(x)], self.intervals[id(y)]
        if a != b:
            # A timed branch can already have placed or released the slot.
            # Ask only for this pair, and only where structure did not decide.
            ex, ey = _Event(0.0, iv, xe, x, xo), _Event(0.0, jv, ye, y, yo)
            frames = self._rank_frames([ex, ey])
            if a in frames and b in frames:
                if frames[a] != frames[b]:
                    return -1 if frames[a] < frames[b] else 1
            else:  # disjoint windows need not pin an exact frame
                wa, wb = self._rank_window(ex), self._rank_window(ey)
                if wa is not None and wb is not None:
                    if wa[1] < wb[0]:
                        return -1
                    if wb[1] < wa[0]:
                        return 1
                return 0
        left, right = self._phase(iv, xe), self._phase(jv, ye)
        left, right = ((left > 0, xo), (right > 0, yo)) if as_written else ((left, xo), (right, yo))
        return (left > right) - (left < right)

    def _phase(self, iv, edge: str) -> int:
        """Visibility and placement see one cut: releases, instant edits, starts."""
        if id(iv) in self.instant_ivs:
            return 1
        return 0 if edge == "end" else 2

    def _instant_of(self, item: Item, edge: str) -> tuple:
        """The instant the tree places `item`'s `edge` at (`canonical`), cached."""
        cache = self.__dict__.setdefault("_instants", {})
        key = (id(item), edge)
        if key not in cache:
            cache[key] = self.canonical(_Event(1.0, self.intervals[id(item)], edge, item, 0))
        return cache[key]

    def _on_screen(self, present: bool, changes: list) -> dict:
        """For each introduction or replacement start among a top node's changes,
        keyed by `(kind, id(item), edge, order)`: whether the node is on screen at its
        instant: the latest of its changes proved before that instant are introductions
        (with none, whether `scene.add` put it there, `present`), and no removal of it is
        left unordered against the instant.

        The work is linear along what the tree orders: the changes split into a run that
        the tree orders change by change (a Sequential's), along which the state is carried
        from the change before, and the rest (an unordered branch), against which each
        introduction is reconciled; only an introduction of that rest is weighed against
        every change."""
        if present and all(c[0] == "in" for c in changes):
            return {(kind, id(item), edge, order): True for kind, item, edge, order in changes}
        order = self._instant_order
        run: list[int] = []
        rest: list[int] = []
        for k in range(len(changes)):
            if not run or order(changes[run[-1]], changes[k]) < 0:
                run.append(k)
            elif len(run) == 1:  # a leading change the next does not follow: the run starts again
                rest.append(run.pop())
                run.append(k)
            else:
                rest.append(k)
        prev = {k: (run[i - 1] if i else None) for i, k in enumerate(run)}

        def verdict(c: tuple, latest: list, against: list) -> bool:
            for j in against:
                e = changes[j]
                if e is c:
                    continue
                r = order(e, c)
                if r == 0 and e[0] == "out":
                    return False
                if r < 0 and not any(order(e, m) < 0 for m in latest):
                    latest = [m for m in latest if order(m, e) >= 0] + [e]
            return all(e[0] == "in" for e in latest) if latest else present

        out: dict[tuple, bool] = {}
        for k, c in enumerate(changes):
            if c[0] != "in" and c[2] != "start":
                continue
            key = (c[0], id(c[1]), c[2], c[3])
            if k in prev:
                p = prev[k]
                out[key] = verdict(c, [changes[p]] if p is not None else [], rest)
            else:
                out[key] = verdict(c, [], range(len(changes)))
        return out

    def _verdict_at(self, present: bool, changes: list, c: tuple) -> bool:
        """`_on_screen`'s verdict for one introduction `c` that is not among `changes`,
        weighed against every change once: whether the latest changes the tree proves
        before it are introductions (with none, `present`) and no removal is left
        unordered against it."""
        order = self._instant_order
        latest: list = []
        for e in changes:
            r = order(e, c)
            if r == 0 and e[0] == "out":
                return False
            if r < 0 and not any(order(e, m) < 0 for m in latest):
                latest = [m for m in latest if order(m, e) >= 0] + [e]
        return all(e[0] == "in" for e in latest) if latest else present

    def _drawn_together(self, item: Item, shell: Node) -> set[int]:
        """The ids of what `shell`, the group a morph's shapes are drawn in, shows when `item` starts."""
        play = next(v.result.transform for v in self.lens.versions()
                    if v.result is not None and v.result.node.parent is shell)
        return {id(n) for n in self.lens.at(item, play.mobject).nodes} & {id(n) for n in shell.children}

    def _shows_of_morphs(self, shows: list) -> list:
        """`shows`, where what a Transform draws anew is hidden as what it draws was, before it and since."""
        said = {id(n): steps for n, steps in _by_node(shows)}
        drew = [v.result for v in self.lens.versions() if v.result is not None]
        source = {id(r.node): (r.node, r.transform._ready()[r.index].source.handle.node) for r in drew}

        def carry(drawn: Node, n: Node) -> None:
            now = {}  # what it draws, and each owner that is drawn or hidden with it
            while n is not None and n is not self.core.root and n.type_name != "MorphPoints":  # which no author hides
                if id(n) in source:
                    carry(*source.pop(id(n)))
                now[id(n)] = _authored_visible(n)
                n = n.parent
            if not said.keys() & now.keys() and all(not isinstance(v, Expr) and v == 1. for v in now.values()):
                return
            drawn.visible = reduce(mul, now.values())
            steps = []
            for ev, n, v in (x for g in self._in_time([x for i in now for x in said.get(i, ())]) for x in g):
                now[id(n)] = v
                steps.append((ev, drawn, reduce(mul, now.values())))
            said[id(drawn)] = steps + said.get(id(drawn), [])

        while source:
            carry(*source.pop(next(iter(source))))
        return [x for steps in said.values() for x in steps]

    def _z_of_morphs(self, z: list) -> list:
        """`z` (`placement_ranks`), where a `z_index` said of every shape a morph drew in one group is that group's.
        One said of some of them is refused: they lie among one another, and nothing outside lies between them."""
        said: dict[tuple, list] = {}  # (the edge's item and order, the group) -> its entries
        for e, n, v in z:
            if n.parent is not None and n.parent.type_name == "Morphs":
                said.setdefault((id(e.item), e.order, id(n.parent)), []).append((e, n, v))
        out = list(z)
        for its in said.values():
            (e, n, v), shell = its[0], its[0][1].parent
            if not self._drawn_together(e.item, shell) <= {id(x) for _, x, _ in its} or any(
                    w is not v and (isinstance(w, Expr) or isinstance(v, Expr) or w != v) for _, _, w in its):
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED",
                    "set_z_index gives parts of an object a z_index of their own, and a Transform before it drew that "
                    "object's parts together, so that nothing outside can lie between them. Give the whole object the "
                    "z_index, or write ReplacementTransform there and give it to the parts of its target", *_site(e.item))
            out.append((e, shell, v))
        return out

    def placement_ranks(self, placements: list[_Placement], changes: dict | None = None, z: list = (),
                        fronts: list = ()) -> None:
        """Which of the scene's own objects lies over which, through the film: one walk in time over what
        comes, leaves, takes another's place or is moved. `changes`: each node's comings and goings
        (`(kind, item, edge, order)`); `z`: `(edge, node, value)` for each change of `z_index`;
        `fronts`: `(edge, node, whether)` for each change of the foreground.

        What comes on lies on top. What takes another's place lies directly above it, with its `z_index`
        if it has said none of its own, and counts as it for whatever lay under it. What comes back lies
        directly under the lowest of what lay over it when it left and is there, and on top where none of
        that is. An order between two of these that the tree does not prove is the solve's (`_in_time`)."""
        placements.sort(key=lambda p: p.order)
        written = list({id(p.node): None for p in placements})  # whose ranks are written, in the script's order
        fg = self.foreground()
        stack = self._as_said([p for p in placements if p.edge is None])
        writes: dict[int, list[_Placement]] = {}
        for p in stack:
            p.front = id(p.node) in fg
            writes[id(p.node)] = [p]
        places: dict[int, list] = {}
        for p in placements:
            if (seq := places.setdefault(id(p.node), [])) == [] and p.edge is not None and p.source is None \
                    and p.move is None and (said := _order_said(p.node)):
                p.move = "back" if said[1] == "back" else "top"  # where it comes on the first time
            seq.append(p)
        events = [(p.edge, p, None) for p in placements if p.edge is not None]
        events += [(e, "front", (n, on)) for e, n, on in fronts]
        events += [(e, "z", (n, v)) for e, n, v in z]
        # what comes on by itself, having a place already or been told one
        again = {nid for nid, seq in places.items() if any(p.move is not None for p in seq) or len(seq) > 1 and any(
            p.source is None and p.edge is not None for p in seq)} if not self._manim_clock() else set()
        if again or fronts or any(p.family for p in placements) and not self._manim_clock():
            for nid, of in (changes or {}).items():
                events += [(_Event(0.0, self.intervals[id(item)], edge, item, order), kind, nid)
                           for kind, item, edge, order in of]
        here = {id(p.node) for p in stack}
        stands = {}  # node id -> the ids of what it counts as: itself, and what it took the place of
        over: dict[int, frozenset] = {}  # node id -> what lay over it when it left
        zs = {}  # node id -> its z_index now, a number or what it follows
        z_said = {id(n) for _, n, _ in z}
        inherited: list = []  # the changes of `z_index` that come with another's place
        last: dict[_Placement, _Placement] = {}  # a placement -> the latest that took its place

        def z_of(n):
            return zs[id(n)] if id(n) in zs else n.base("z_index")

        def level(p) -> tuple:
            v = z_of(p.owner or p.node)
            return None if isinstance(v, Expr) else float(v), p.front

        def above(nid: int) -> frozenset:
            """What lies over `nid`, there now."""
            seq = writes.get(nid)
            if seq is None:
                return frozenset()
            p, out = seq[-1], set()
            (mine, front), at = level(p), {}
            for q in stack:
                at[q] = len(at)
            for other in here:
                if other == nid or other not in writes:
                    continue
                q = writes[other][-1]
                its, forward = level(q)
                if (forward, at[q]) > (front, at[p]) if None in (its, mine) else (its, forward, at[q]) > (
                        mine, front, at[p]):
                    out |= stands.get(other, {other})
            return frozenset(out)

        def put(p: _Placement, at: int | None = None) -> None:
            stack.insert(len(stack) if at is None else at, p)
            writes.setdefault(id(p.node), []).append(p)

        def tail(p: _Placement) -> _Placement:
            while p in last:
                p = last[p]
            return p

        def carried(p: _Placement) -> None:
            """What stands in for a part of `p`'s node goes where the node goes."""
            k = stack.index(p)
            for q in [q for q in stack if q.owner is p.node and writes[id(q.node)][-1] is q and id(q.node) in here]:
                moved = _Placement(q.node, p.edge, q.node)
                moved.owner, moved.front = q.owner, q.front
                placements.append(moved)
                k += 1
                put(moved, k)

        def takes_z(n: Node, source: _Placement, edge: _Event) -> None:
            """`n`, in `source`'s place, has its `z_index`, unless it has said one of its own."""
            stand_in = isinstance(n, Morph) or n.type_name == "Morphs"  # which has its source's of before the film
            said = getattr(n, "_z_said", False) or id(n) in z_said or isinstance(
                n.base("z_index"), Expr) or n.base("z_index") != 0
            if self._manim_clock() or source.owner is not None or said and not stand_in:
                return
            v = z_of(source.node)
            if v is not z_of(n) and (isinstance(v, Expr) or v != z_of(n)):
                zs[id(n)] = v
                inherited.append((edge, n, v))

        def refuse_apart(p: _Placement, its: list) -> None:
            """Refuses a morph that draws in one place `its`, which lie in several. Where they only came on at
            different times it says so: from there on the morph lies where the first of them did."""
            from palladion.morph.morphing import apart

            item, (handle, tops), bands = p.edge.item, p.family, []
            for v in (z_of(q.node) for q in its):
                if all(v is not b and (isinstance(v, Expr) or isinstance(b, Expr) or v != b) for b in bands):
                    bands.append(v)
            if len(bands) > 1:
                raise apart(item, handle, bands=bands)
            own = {id(n) for n in item.subjects()} | tops.keys()
            at = [stack.index(q) for q in its]
            for q in stack[min(at, default=0):max(at, default=0)]:
                if id(q.node) in here and id(q.node) not in own and writes[id(q.node)][-1] is q and level(q) == level(its[0]):
                    e = apart(item, handle, between=q.node)
                    if any(x.move is not None or id(x.node) in z_said for x in (q, *its)) or any(
                            q.node is n for n in item._between):
                        raise e
                    import warnings

                    told = self.__dict__.setdefault("_apart_told", set())
                    if id(item) not in told:
                        told.add(id(item))
                        warnings.warn_explicit(ApartWarning(str(e)), ApartWarning, *_site(item))
                    return

        batch = None  # the last move to the back: its item's others go above it
        for group in self._in_time(events):
            over.update({nid: above(nid) for nid in [x for _, kind, x in group if kind == "out"]
                         if nid in here and nid in again})
            for edge, what, arg in group:
                if what == "out":
                    here.discard(arg)
                elif what == "in":
                    here.add(arg)
                elif what == "z":
                    zs[id(arg[0])] = arg[1]
                elif what == "front":
                    n, on = arg
                    if id(n) in writes and writes[id(n)][-1].front != on:
                        p = _Placement(n, edge, n)
                        p.owner, p.front = writes[id(n)][-1].owner, on
                        placements.append(p)
                        put(p)
                    (fg.add if on else fg.discard)(id(n))
                else:
                    p, n = what, what.node
                    if p.family and not self._manim_clock():
                        its = [writes[k][-1] for k in p.family[1] if k in writes and (
                            k in here or any(kind == "out" and x == k for _, kind, x in group))]
                        if p.family[0] is not None:
                            refuse_apart(p, its)
                        elif its:  # over the highest of them
                            p.source = max(its, key=lambda q: (level(q)[0] or 0., stack.index(q))).node
                    seq = writes.get(id(p.source), ()) if p.source is not None else ()
                    prior = seq[-1] if seq else None
                    p.owner = None if prior is None else prior.owner
                    if p.owner is None and p.inner:
                        p.owner = p.source
                    p.front = id(n) in fg or id(p.source) in fg or prior is not None and prior.front
                    if p.move == "back":
                        k = 0 if batch is None or batch.edge.order != edge.order else stack.index(batch) + 1
                        batch = p
                        put(p, k)
                    elif isinstance(p.move, tuple):
                        by = [stack.index(tail(writes[id(t)][-1])) for t in p.move[1] if id(t) in here and id(t) in writes]
                        put(p, stack.index(seq[-1]) + 1 if not by and (seq := writes.get(id(n), ())) else None if not by
                            else min(by) if p.move[0] == "under" else max(by) + 1)
                    elif prior is not None and p.move is None:
                        stands[id(n)] = stands.get(id(p.source), {id(p.source)}) | {id(n)}
                        put(p, stack.index(tail(prior)) + 1)
                        last[prior] = p
                        if not p.inner:
                            takes_z(n, prior, edge)
                    else:
                        lay = over.get(id(n), ()) if p.move is None and id(n) in writes else ()
                        mine = level(p)
                        under = [writes[y][-1] for y in here if y != id(n) and y in writes
                                 and not stands.get(y, {y}).isdisjoint(lay)] if lay else []
                        under = [stack.index(q) for q in under if level(q) == mine or
                                 q.front == p.front and None in (level(q)[0], mine[0])]
                        put(p, min(under, default=None))
                    if p.move is None:
                        here.add(id(n))  # those that come after it in this instant find it there
                    elif id(n) not in here:  # said of one that is away
                        lie = here if p.move == "back" else map(id, p.move[1]) if p.move[0] == "under" else ()
                        over[id(n)] = frozenset(x for y in lie for x in stands.get(y, {y}))
                    if len(writes[id(n)]) > 1:
                        carried(p)

        self._warn_parts(z, [(p.node, *level(p)) for p in stack if writes[id(p.node)][-1] is p])

        width = len(placements) + 1
        rank = {p: k + (width if p.front else 0) for k, p in enumerate(stack)}

        # One placement per drawing: the stable sibling order alone suffices.
        # For a moved drawing the tracks below decide, not its sibling index.
        root = self.core.root
        final = {nid: rank[seq[-1]] for nid, seq in writes.items()}
        root.children.sort(key=lambda n: final.get(id(n), width * (2 if id(n) in fg else 1) - 1))
        rerank = any(len(seq) > 1 for seq in writes.values()) or any(p.move == "back" for p in placements)
        said = {id(n): (n, steps) for n, steps in _by_node([*z, *inherited])}
        lent = {id(p.node) for p in stack if p.owner is not None and p.owner is not p.node}
        for nid, (n, steps) in said.items():
            if nid not in lent:
                self._write_said(n, "z_index", steps)
        # Save the owners' authored expressions before any borrowing is applied.
        authored = {id(p.owner): p.owner.base("z_index") for p in stack if p.owner is not None}
        for seq in (writes[nid] for nid in written):
            n = seq[0].node
            if rerank:
                steps = [(p.edge, float(rank[p])) for p in seq if p.edge is not None]
                self.write_ranks(n, float(rank[seq[0]]), steps)
            if id(n) in lent:
                self._owner_z(n, [(p, p.owner, rank[p]) for p in seq], authored, said.get(id(n), (n, []))[1])

    def _warn_parts(self, z: list, stack: list) -> None:
        """Says where a part's `z_index` would pass an object outside the one it is drawn with, among whose parts
        alone it counts. `stack`: `(node, its z_index, whether it is in the foreground)` from the back to the
        front, as the film leaves them."""
        import warnings

        at = {id(n): (k, its, front) for k, (n, its, front) in enumerate(stack)}
        said = [(n, n.base("z_index"), n.__dict__.get("_z_site")) for o, _, _ in stack for n in _subtree(o) if n is not o]
        said += [(n, v, _site(e.item)) for e, n, v in z]
        found: dict = {}  # (the line, the whole) -> (how deep the part is in it, the part, its z_index, what it does not pass)
        for n, v, site in said:
            top, deep = n, 0
            while top.parent is not None and top.parent is not self.core.root:
                top, deep = top.parent, deep + 1
            if site is None or top is n or id(top) not in at or isinstance(v, Expr) or n.parent.type_name == "Morphs":
                continue
            k, its, front = at[id(top)]
            passed = None if its is None else next(
                (o for j, (o, w, f) in enumerate(stack) if w is not None and f == front and o is not top and (
                    v > w and (w, j) > (its, k) or v < w and (w, j) < (its, k))), None)
            if passed is not None and deep < found.get((site, id(top)), (deep + 1,))[0]:
                found[site, id(top)] = deep, n, top, float(v), passed
        told = self.__dict__.setdefault("_parts_told", set())
        for key, (_, n, top, v, passed) in found.items():
            if key in told:
                continue
            told.add(key)
            lies = "over" if v > at[id(passed)][1] else "under"
            warnings.warn_explicit(PartOrderWarning(
                f"z_index {v:g} orders {_name(n)} among the parts of {_name(top)} alone, which is drawn as one, so "
                f"{_name(passed)} still lies {lies} it. To pass what is outside, give the whole the z_index: "
                f"`x.set_z_index({v:g})`, x being the {_name(top)}"), PartOrderWarning, *key[0])

    @staticmethod
    def _as_said(stack: list) -> list:
        """What stands beside one another before the film, each sent to the front or the back as the
        script said (`Mobject.set_order`), in turn. A `_Placement` or a node."""
        said: dict = {}  # when -> [(its place among what was sent with it, "front" or "back", what)]
        for x in stack:
            if got := _order_said(getattr(x, "node", x)):
                said.setdefault(got[0], []).append((got[2], got[1], x))
        for when in sorted(said):
            its = [x for _, _, x in sorted(said[when], key=lambda s: s[0])]
            rest = [x for x in stack if all(x is not y for y in its)]
            stack = its + rest if said[when][0][1] == "back" else rest + its
        return stack

    def _order_parts(self, tops: list, moves: dict) -> None:
        """The order of the parts one owner draws, where the script sent some to its front or its back:
        before the film (`_order_said`), or at a moment (`moves`, by the owner: `(edge, node, how)`)."""
        said = {id(n.parent): n.parent for top in {id(n): n for n in tops}.values() for n in _subtree(top)
                if n is not top and _order_said(n)}
        for owner in {**said, **{k: m[0][1].parent for k, m in moves.items()}}.values():
            timed = self._in_time(moves.get(id(owner), []))
            base = self._as_said(sorted(owner.children, key=lambda n: n.base("paint_rank")))
            stack, turn = [(n, None) for n in base], {}
            for group in timed:
                back, order = 0, None
                for e, n, how in group:
                    turn[id(e), id(n)] = len(turn)
                    if how == "back":
                        back, order = back + 1 if e.order == order else 0, e.order
                        stack.insert(back, (n, e))
                    else:
                        stack.append((n, e))
            for n in base:
                steps = sorted(((e, float(k)) for k, (m, e) in enumerate(stack) if m is n and e is not None),
                               key=lambda x: turn[id(x[0]), id(n)])
                self.write_ranks(n, float(next(k for k, (m, e) in enumerate(stack) if m is n and e is None)), steps)

    def _write_said(self, n: Node, prop: str, steps: list, apart: bool = False) -> None:
        """`n`'s `prop` as the script says it from moment to moment (`steps`: `(edge, node, value)`): what was
        said last holds, and follows what it is where it follows something. `apart`: presence writes it too."""
        from palladion import expr as X
        from palladion.core import Tracker

        steps = [x for g in self._in_time(steps) for x in g]
        if not apart and not any(isinstance(v, Expr) for v in (n.base(prop), *(v for _, _, v in steps))):
            self.write_ranks(n, n.base(prop), [(e, float(v)) for e, _, v in steps], skip_equal=True, prop=prop)
            return
        t = Tracker(label=f"{prop} of {_name(n)}")
        t.site = n.site
        value = X.lift(n.base(prop))
        for k, (_, _, v) in enumerate(steps, 1):
            value = X.where(t.read("value", 0) > k - .5, v, value)
        self.write_ranks(t, 0.0, [(e, float(k)) for k, (e, _, _) in enumerate(steps, 1)], prop="value")
        setattr(n, prop, value)
        self.presence_trackers.append(t)

    def _in_time(self, events: list) -> list[list]:
        """`events` (each led by its `_Event`) in time, in lists of those at one instant: what ends there,
        then the rest, each as authored. Where the tree does not say which of two comes first, their
        frames do (`_instant_order`), and where nothing does, the order they were written in."""
        groups: dict[tuple, list] = {}
        for e in events:
            groups.setdefault((self.canonical(e[0]), self._ends(e[0])), []).append(e)

        def at(g: list) -> tuple:
            e = g[0][0]
            return "in", self.item_of[id(e.interval)], e.which, e.order

        def compare(a: list, b: list) -> int:
            x, y = at(a), at(b)
            return self._instant_order(x, y, as_written=True) or (x[3] > y[3]) - (x[3] < y[3])

        first = {"out": 0, "z": 1, "front": 1, "in": 3}  # at one edge of one item; a placement is 2

        def place(e: tuple) -> tuple:
            return e[0].order, first[e[1]] if isinstance(e[1], str) else 2

        out: list[list] = []
        for g in sorted(groups.values(), key=cmp_to_key(compare)):
            if out and self._one_time(out[-1][-1][0], g[0][0]):
                out[-1] += g
            else:
                out.append(g)
        for g in out:
            g.sort(key=place)
        return out

    def _ends(self, e: _Event) -> bool:
        return self._phase(e.interval, e.which) == 0

    def _one_time(self, a: _Event, b: _Event) -> bool:
        """Whether two ends, or two of what is no end, are at one time, neither before the other."""
        x, y = self.item_of[id(a.interval)], self.item_of[id(b.interval)]
        if x is y or self._ends(a) != self._ends(b):
            return x is y and a.which == b.which
        if self._before(x, y) or self._before(y, x):
            return False
        instants = self.canonical(a), self.canonical(b)
        if instants[0] == instants[1]:
            return True
        frames = self._rank_frames([a, b])
        return frames.get(instants[0]) is not None and frames.get(instants[0]) == frames.get(instants[1])

    def _owner_z(self, n: Node, places: list, authored: dict, said: list) -> None:
        """An inner replacement borrows its outer owner's z only for that
        placement, or until something is `said` of its own. The rank already selects the cut; use it to
        switch between live expressions rather than capturing a number at the hand-off."""
        from palladion import expr as X

        z, steps = n.base("z_index"), []
        for p, owner, rank in places:
            if owner is None or owner is n:
                steps.append((p.edge, n, n.base("z_index")))
                continue
            band = owner.read("z_index") if owner.clips("z_index") else authored[id(owner)]
            steps.append((p.edge, n, band))
            if len(places) == 1:
                z = band
            else:
                z = X.where(X.eq(n.read("paint_rank"), float(rank)), band, z)
        if said:
            self._write_said(n, "z_index", [x for x in steps if x[0] is not None] + said)
        else:
            n.z_index = z

    def write_ranks(self, n: Node, base: float, steps: list, skip_equal: bool = False, prop: str = "paint_rank") -> None:
        """Write `n`'s `paint_rank` (or `prop`): `base` before the timeline, then each (event,
        rank) in order at its edge. Edges on one frame keep the last step: two
        steps of one node at one frame are two writers the engine cannot order. The frame is
        the build's solve where the compile can read one, else the one the tree proves; a
        step whose frame neither gives keeps its instant (`canonical`). `skip_equal` leaves
        out a number equal to the value before it."""
        two = getattr(type(n), prop).components == 2  # a tracker's
        setattr(n, prop, (base, 0.0) if two else base)
        frames = self._rank_frames([ev for ev, _ in steps])
        collapsed: dict = {}
        for ev, v in steps:
            c = self.canonical(ev)
            f = frames.get(c)
            key = ("frame", f) if f is not None else ("instant", c)
            collapsed.pop(key, None)
            collapsed[key] = (ev, v)
        current = base
        for ev, v in collapsed.values():
            if skip_equal and v == current:
                continue
            item = ev.item
            self.current = item
            point = ev.interval.start if ev.which == "start" else ev.interval.end
            step = self.core.beat(0, label="placement", site=item.site)
            self.core.constrain(point, step.start, lo=0, hi=0, label="placement", site=item.site)
            held = (v, 0.0) if two else v
            n.tween(prop, start=held, to=held, during=step, site=item.site)
            current = v
        self.current = None

    def _rank_frames(self, evs: list) -> dict:
        """`canonical instant -> frame` for one node's rank steps at `evs` (`write_ranks`),
        where the frame decides which of them are one step; an instant missing is a step of
        its own. A compile pays for a solve only where a result depends on it: a node with one
        instant needs no frame; where the solve was read already (an order asked it at step 3,
        or an earlier node), its frames are taken; else the frames the tree proves (each
        edge's window, `compile._proved_frames`) answer where they settle every pair, two
        windows apart or both one same frame; only a node with two instants the tree leaves
        unsettled reads the solve, through the step-3 read's entry (`Compiler._read_solve`,
        held by the end check, `check_solve`). Where no solver answers, a compile for a build
        is refused (`solve.NoSolverAnswered`, as an order's is) and any other compile keeps the
        frames the tree proves. Under Manim's frame clock no solve is read (the solve page's
        B1): the frames are the option's own arithmetic (`_option_frames`)."""
        from . import solve

        keys = {}
        for ev in evs:
            keys.setdefault(self.canonical(ev), ev)
        if len(keys) < 2:
            return {}
        if self._manim_clock():  # the option's own arithmetic, no solve (B1)
            frames = self._option_frames()
            got = {k: frames.get(id(ev.interval)) for k, ev in keys.items()}
            return {k: span[0 if keys[k].which == "start" else 1] for k, span in got.items() if span is not None}
        if self.__dict__.get("_solved") is None:
            windows = {k: self._rank_window(ev) for k, ev in keys.items()}
            ws = list(windows.values())
            settled = all(a is not None and b is not None
                          and (a[1] < b[0] or b[1] < a[0] or a[0] == a[1] == b[0] == b[1])  # apart, or one frame
                          for i, a in enumerate(ws) for b in ws[i + 1:])
            proved = {k: w[0] for k, w in windows.items() if w is not None and w[0] == w[1]}
            if settled:
                return proved
            missing = solve.tool() is None or self.__dict__.get("_solver_missing")
            if self.for_build:  # a build's wire never rests on a comparison no solver answered, as an order's
                if missing:
                    self.__dict__["_asked_solve"] = True
                    raise solve.NoSolverAnswered(solve.why_missing())
                self._frames(need=False)  # NoSolverAnswered where none answers (another schema's included)
            elif missing or self._frames(need=False) is None:
                return proved  # a compile not built from: the tree's frames, else the instants
        return {k: self.solved_frame(ev.interval, ev.which) for k, ev in keys.items()}

    def _option_frames(self) -> dict:
        """`id(interval) -> (start frame, end frame)` under Manim's frame clock, for every
        interval of the timeline's tree: there every length is fixed (F2 refuses an elastic
        one and an anchor) and is Manim's count (F1: a root child's frames, a play's own, a
        `Succession` member's from hand-off to hand-off; `Compiler._f1_counts`), so a sequence
        lays its children end to end and a parallel starts them together, from the scene's
        start. A subtree with a length that is not fixed is left out."""
        got = self.__dict__.get("_option_spans")
        if got is not None:
            return got
        f = self.core.frame
        out: dict = {}
        lengths: dict = {}

        def length(iv) -> int | None:
            if id(iv) not in lengths:
                if iv.group == T.LEAF:
                    lengths[id(iv)] = iv.min if iv.min == iv.max else None
                else:
                    parts = [length(c) for c in iv.children]
                    lengths[id(iv)] = None if any(x is None for x in parts) else \
                        (sum(parts) if iv.group == T.SEQUENTIAL else max(parts, default=0))
            return lengths[id(iv)]

        def place(iv, at: int) -> None:
            n = length(iv)
            if n is None:
                return
            out[id(iv)] = (at // f, (at + n) // f)
            t = at
            for c in iv.children:
                place(c, t)
                if iv.group == T.SEQUENTIAL:
                    t += length(c)

        if self.core.timeline is not None:
            place(self.core.timeline, 0)
        self.__dict__["_option_spans"] = out
        return out

    def _rank_window(self, ev) -> tuple | None:
        """The frames the tree proves `ev`'s edge may fall on, `(lo, hi)`, for the item whose
        interval the edge is (`_edge_owner`; `compile._proved_frames`, the windows route's);
        None where it proves none."""
        from .compile import _proved_frames

        owner = self._edge_owner(ev)
        if owner is None:
            return None
        proved = self.__dict__.get("_proved")
        if proved is None:
            proved = self.__dict__["_proved"] = _proved_frames(self.root_item, self.core.frame)
        got = proved.get(id(self.stood.get(id(owner), owner)))
        lo, hi = (None, None) if got is None else got[0 if ev.which == "start" else 1]
        return None if lo is None else (lo, hi)

    def _edge_owner(self, ev):
        """The item whose interval `ev`'s edge lies on (`item_of`): the event's own item, or the
        group whose interval a member's placement carries (a grouped animation's clean-up sits
        on the group's end); None for an interval no item owns."""
        owner = self.item_of.get(id(ev.interval))
        if owner is None and self.__dict__.get("intervals", {}).get(id(ev.item)) is ev.interval:
            owner = ev.item
        return owner

    def presence_target(self, node: Node, authored, present: bool) -> tuple:
        """Where `node`'s presence is written, as `(node, property, value of present,
        value of absent)`. With an authored `visible` that is a number, its own `visible`:
        present and authored, both. With one that is an expression, a tracker of its own
        holds presence and `visible` is that expression and a read of it, so the
        expression is read live at every instant (a step's value is held from its
        instant, which would fix the expression's value there)."""
        from palladion import expr as X
        from palladion.core import Tracker

        if not isinstance(authored, X.Expr):
            on = 1.0 if authored != 0 else 0.0
            if not present:
                node.visible = 0.0
            return node, "visible", (on,), (0.0,)
        t = Tracker(label=f"presence of {_name(node)}")
        t.site = node.site  # its provenance is the node's, whichever line asked for the wire
        t.value = (1.0 if present else 0.0, 0.0)
        # the author's predicate in a tracker of its own, so a suspension freezes it alone
        # and presence stays live
        holds = authored if authored.type == X.Type.Bool else X.logical_not(X.eq(authored, 0.0))
        pred = Tracker(label=f"visibility of {_name(node)}")
        pred.site = node.site
        pred.value = (X.where(holds, 1.0, 0.0), 0.0)
        self.predicates[id(node)] = pred
        self.presence_trackers.extend([t, pred])
        node.visible = X.where(X.logical_and(pred.read("value", 0) > 0.5, t.read("value", 0) > 0.5), 1.0, 0.0)
        return t, "value", (1.0, 0.0), (0.0, 0.0)

    def write_presence(self, target: tuple, evs: list, removed: bool) -> list:
        """The node's writes of presence (`presence_target`): merged where the tree puts
        them at one instant (what ends there before what begins), each a step, an
        introduction a span of its frame where the node is also removed. Returns each
        write kept with its step, `(event, step)`, in the instants' order."""
        node, prop, on, off = target
        value = {1.0: on, 0.0: off}

        def v(x):
            return value[x] if len(on) > 1 else value[x][0]

        # A parallel child's end and the start following its parent
        # need not share a structural key. Like paint ranks, visibility
        # has only one value per solved frame, even across that join.
        frames = {} if self._manim_clock() else self._rank_frames(evs)
        buckets: dict[tuple, list] = {}
        for ev in sorted(evs, key=lambda e: e.order):
            instant = self.canonical(ev)
            key = ("frame", frames[instant]) if instant in frames else instant
            buckets.setdefault(key, []).append(ev)
        # at a tie (one item's edge removes and introduces the node: a replacement whose target
        # shares it) the removal comes first, so the introduction holds
        merged = {key: max(at, key=lambda e, at=at: (*self._presence_rank(e, at), e.value))
                  for key, at in buckets.items()}
        f = self.core.frame
        kept = []
        for key, ev in merged.items():
            self.current = ev.item
            point = ev.interval.start if ev.which == "start" else ev.interval.end
            # an introduction where the node is also removed holds its own frame: a removal
            # at that instant (a step) comes before it, one at the next frame after it, and
            # two introductions at different frames never share one
            length = T.Flicks(f) if ev.span and removed and ev.value == 1.0 else 0
            step = self.core.beat(length, label="presence", site=ev.item.site)
            self.core.constrain(point, step.start, lo=0, hi=0, label="presence", site=ev.item.site)
            node.tween(prop, start=v(ev.value), to=v(ev.value), during=step, site=ev.item.site)
            # the item each step is at, which the freeze's motion check orders (`_moves_during`)
            self.__dict__.setdefault("_presence_writers", {}).setdefault((id(node), prop), []).append(ev.item)
            kept.append((ev, step))
        self.current = None
        return kept

    def _presence_rank(self, ev: _Event, at: list) -> tuple:
        """Where `ev` comes among the writes `at` that one instant merges (the last one
        holds): endings, instant edits in timeline order, then starts. A group's cleanup of a member
        (Manim's `clean_up_from_scene` when the play ends, `end_iv` not the member's own)
        follows every introduction and finish there of the members of the group it cleans."""
        group = self.item_of.get(id(ev.interval)) if ev.which == "end" else None
        if group is not None and group is not ev.item and self.intervals.get(id(ev.item)) is not ev.interval:
            inside = [x.order for x in at if x is not ev and id(x.interval) in self.instant_ivs
                      and (x.item is group or self._holds(group, x.item))]
            if inside:
                return (1, max(inside), 1, ev.order)
        return (self._phase(ev.interval, ev.which), ev.order, 0, 0)

    def canonical(self, ev: _Event) -> tuple:
        """The instant the tree places `ev` at (`_canonical`), one name for the start and
        the end of an interval of length 0, so writes there merge (two steps of one
        property at one instant have no order the engine can take)."""
        alias = self.__dict__.get("_instant_alias")
        if alias is None:
            alias = self.__dict__["_instant_alias"] = {}

            def find(k):
                while k in alias:
                    k = alias[k]
                return k

            for iv in self.instant_ivs.values():
                item = self.item_of.get(id(iv))
                if item is None:
                    continue
                a = find(self._canonical(_Event(1.0, iv, "start", item, 0)))
                b = find(self._canonical(_Event(1.0, iv, "end", item, 0)))
                if a != b:
                    alias[b] = a
        k = self._canonical(ev)
        while k in alias:
            k = alias[k]
        return k

    def _canonical(self, ev: _Event) -> tuple:
        """An instant the tree places `ev` at, named so that events the tree puts at one
        instant share it: a start follows its chain back (a Sequential child starts where
        the one before it ends, a group or not, and a Succession's member likewise; a
        Parallel child, and a first child, with its group) to a pin,
        named by its anchor and offset; an end climbs to the outermost Sequential or
        Succession it ends (the last child's end is its parent's). Introductions the tree
        cannot place at one instant (two pins to different anchors that the solve puts
        together) stay two steps, each writing the same constant."""
        iv, which = ev.interval, ev.which
        if which == "start":
            item = self.item_of.get(id(iv))
            while item is not None and item._at is None:
                place = self.places.get(id(item))
                if place is None or place.parent is None:
                    break
                parent = place.parent
                if isinstance(parent, (Sequential, Succession)) and place.index > 0:
                    parts = parent.items if isinstance(parent, Sequential) else parent.animations
                    prev = parts[place.index - 1]
                    if id(prev) in self.intervals:  # it starts where the one before ends, `until` or not
                        return self._end_key(self.intervals[id(prev)])
                    break
                if isinstance(parent, (Sequential, Parallel, Succession)) and id(parent) in self.intervals:
                    item = parent
                    iv = self.intervals[id(parent)]
                    continue
                break
            if item is not None and item._at is not None:  # pinned: one instant per anchor and offset
                return ("pin", *self.anchor_key(item._at, item.site, item))
            return (which, id(iv))
        return self._end_key(iv)

    def _end_key(self, iv) -> tuple:
        """The end of `iv` named by the outermost Sequential or Succession whose last child
        ends there: a sequence's end is its last part's unless its own `until` holds it
        after that part (the solve puts an end no constraint holds at its earliest)."""
        item = self.item_of.get(id(iv))
        while item is not None:
            place = self.places.get(id(item))
            if place is None or place.parent is None:
                break
            parent = place.parent
            parts = parent.items if isinstance(parent, Sequential) else \
                parent.animations if isinstance(parent, Succession) else None
            if parts is None or place.index != len(parts) - 1 or id(parent) not in self.intervals \
                    or parent._until is not None:  # `until` may hold the sequence after its last child
                break
            item, iv = parent, self.intervals[id(parent)]
        return ("end", id(iv))

    def paint_order(self, slots: dict, after: dict) -> None:
        root = self.core.root
        first = [c for c in root.children if id(c) in self.present]
        kept = {id(c) for c in first}
        late = [c for c in root.children if id(c) not in kept]
        late.sort(key=lambda c: slots.get(id(c), (self.order + 1, 0)))
        on_root = {id(c) for c in root.children}
        # a morph's target takes its source's slot whichever the tree visits first: the
        # others in order, then each target after its source (a chain after its own source),
        # one already on screen moved there too, so a family keeps its listed (slot) order
        targets = [c for c in root.children if after.get(id(c)) is not None and id(after[id(c)]) in on_root]
        targets.sort(key=lambda c: slots.get(id(c), (self.order + 1, 0)))
        order = [c for c in list(first) + late if not any(c is t for t in targets)]
        while targets:
            ready = [t for t in targets if any(x is after[id(t)] for x in order)]
            if not ready:  # sources that wait on one another: none is anchored, so in slot order
                order.extend(targets)
                break
            for t in ready:
                src = after[id(t)]
                at = next(i for i, x in enumerate(order) if x is src) + 1
                while at < len(order) and _anchored(order[at], src, after):  # after src's targets placed so far
                    at += 1
                order.insert(at, t)
            targets = [t for t in targets if not any(t is r for r in ready)]
        fg = self.foreground()
        root.children[:] = [c for c in order if id(c) not in fg] + [c for c in order if id(c) in fg]

    def foreground(self) -> set[int]:
        """Ids of the scene's authored foreground nodes, above their z_index peers."""
        from palladion.mobject.handle import family_nodes

        out = set()
        for n in family_nodes(self.s._foreground, "Scene.add_foreground_mobjects"):
            while n.parent is not None and n.parent is not self.core.root:
                n = n.parent
            out.add(id(n))
        return out

    def never_on_screen(self) -> None:
        from palladion.core import Tracker

        for node, item in self.touched.values():
            if isinstance(node, Tracker) or _at_line(item):
                continue  # no presence: put on the scene with what reads it (`trackers`), as what a line edits
            top = node
            while top.parent is not None:
                top = top.parent
            if top is not self.core.root and top is not self.s.__dict__.get("_view"):  # the camera's (`view.py`)
                what = type(item).__name__
                if top.parent is None and top.type_name == "Scene":  # another scene's tree, which this one cannot add
                    raise NeverOnScreen(
                        "MANIM_FORM_UNSUPPORTED",
                        f"{what} acts on {_name(node)}, which another scene added: a node is drawn by the one scene "
                        "whose tree holds it, so this scene cannot put it on screen. Act on a copy made for this "
                        f"scene: {_on_a_copy(item, node, self._play_holding(item))}", *_site(item))
                held = "" if top is node else f", held by {_name(top)}, which is what to put on screen"
                if what == "AnimationBuilder":  # an `.animate` chain: named as the author wrote it
                    chain, name = _chain(item)
                    raise NeverOnScreen(
                        "MANIM_FORM_UNSUPPORTED",
                        f"`{chain}` acts on {_name(node)}{held}, which is never on screen: an animation does not put "
                        f"its object there by itself. Put it there in the same play, `scene.play(Add({name}), "
                        f"{chain})`, or show it before with a FadeIn", *_site(item))
                raise NeverOnScreen(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what} acts on {_name(node)}{held}, which is never on screen. "
                    f"Write `Sequential(Add(mob), {what}(mob, ...))` in place of "
                    f"`{what}(mob, ...)` (mob being {_name(top)}), or add it before the "
                    "timeline with `scene.add(mob)`", *_site(item))

    def _play_holding(self, item):
        """The play on the timeline that holds `item`: `item` where it is one, else the
        outermost Parallel or group holding it below the Sequentials (Manim's one play of
        them all, whose members start together); None where neither is found."""
        def members(g) -> list:
            return list(g.items) if isinstance(g, (Sequential, Parallel)) else list(getattr(g, "animations", ()))

        def holds(g) -> bool:
            stack = members(g)
            while stack:
                a = played(stack.pop())
                if a is item:
                    return True
                stack.extend(members(a))
            return False

        stack = [] if self.root_item is None else [self.root_item]
        while stack:
            x = played(stack.pop())
            if isinstance(x, Sequential):
                stack.extend(x.items)
            elif x is item or holds(x):
                return x
        return None

    def trackers(self) -> None:
        """Puts on the scene every value tracker the scene reads or animates that is not on
        it: a tracker has no geometry and no presence, and a read names a node of the scene.
        Then keeps every other node the scene reads that nothing puts on it, off
        (`_keep_read_node`)."""
        from palladion.core import Tracker

        view = self.s.__dict__.get("_view")  # the camera's group, put in only at the end (`view.py`)
        # its values (a followed centre); its clips are the camera's changes, already among extra_exprs
        mine = [] if view is None else _stated_exprs(view)
        if self.only is not None:  # those of what the frame reaches (`oneframe.py`)
            stack = [r.node for r in self.only.reads()]
        else:
            reads = _reads_in_scene(self.core.root, self.extra_exprs + mine)
            stack = [r.node for r in reads] + [n for n, _ in self.touched.values()]
        seen, others, trackers = set(), [], []
        while stack:
            n = stack.pop()
            if id(n) in seen:
                continue
            seen.add(id(n))
            if not isinstance(n, Tracker):
                others.append(n)
                continue
            trackers.append(n)
            top = n
            while top.parent is not None:
                top = top.parent
            if top is not self.core.root:
                if top.parent is None and top.type_name == "Scene":
                    what = n.key or n.type_name
                    raise ReadRefused(  # a copy keeps the class and the base, and calls no constructor
                        "MANIM_FORM_UNSUPPORTED",
                        f"this scene reads tracker {what!r}, which is on another scene: a scene reads only its own "
                        "trackers. Make one for this scene with its value, `mine = tracker.copy()` before the "
                        f"timeline, and read `mine` (tracker being {what!r})", *n.site[:2])
                self.core.root.add(top)
                stack.extend(r.node for r in _reads_in_scene(top, ()))
        from palladion.animation.updaters import refuse_idle

        refuse_idle(self, [*trackers, *others])
        kept: set[int] = set()
        for n in others:
            self._keep_read_node(n, view, kept)
        self._check_following_kept()

    def _check_following_kept(self) -> None:
        """Refuses each tree kept off (a morph's source, a read's node: `_following`) whose family
        follows what changes (`_refuse_following`), or whose own layout varies (`_refuse_laid_out`),
        asked once every kept tree is attached, so that what the movement model reads of the
        scene (its poses, avoids and layout lengths) is everything the build lays out, whatever
        keeps a tree."""
        pending = self.__dict__.pop("_following", [])
        if not pending:
            return
        attached = _subtree(self.core.root)
        poses = self.core._layout_poses
        scene = {"posed": {id(p.container) for p in poses},
                 "layout": bool(poses) or _layout_lengths_vary(attached),
                 "avoids": any(x.avoid is not None for x in attached)}
        for n, top, role in pending:
            self._refuse_following(n, top, role, scene)
            self._refuse_laid_out(n, top, role, poses)

    def _refuse_laid_out(self, n: Node, top: Node, role: str, poses) -> None:
        """Refuses keeping `top` off (for `n`, read or a morph's source) where a layout of its
        own family varies (`_own_layout`): Manim never lays out again an object it never added,
        so `n` stands where its layout put it when made, and kept here the build would move it.
        At the reader's line (`_reader_site`; a morph's source, at its own), naming that layout
        made fixed where its node is made."""
        own = _own_layout(top, poses)
        if own is None:
            return
        x, why, fix = own
        site = n.site if role != "read" else self._reader_site(top, n)
        verb = "reads" if role == "read" else "morphs from"
        held = "" if x is n else f", which {_name(x)} lays out"
        raise ReadRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"this scene {verb} {_name(n)}, which nothing puts on screen{held}, and the layout of {_name(x)} varies "
            f"({why}): Manim never lays out again an object it never added, so {_name(n)} stands where that layout "
            f"put it when made, and kept off here it would move. Fix that layout where {_name(x)} is made, at "
            f"{x.site[0]}:{x.site[1]}, which every read of it then takes: {fix}", *site[:2])

    def _reader_site(self, top: Node, n: Node) -> tuple:
        """The line of what reads into `top`'s family: the first node, in the scene's order, whose
        values do, else the first clip that does (an updater's); `n`'s own where none is found."""
        from palladion.expr import Expr

        ours = {id(x) for x in _subtree(top)}

        def reads(exprs) -> bool:
            return any(id(t.node) in ours for t in _read_targets(exprs))

        others = [x for x in _subtree(self.core.root) if id(x) not in ours]
        for x in others:
            if reads(_stated_exprs(x)):
                return x.site
        for x in others:
            for c in x.clips():
                values = [v for w in (c.start, c.end, c.rate, *c.expr) for v in (w if isinstance(w, tuple) else (w,))]
                if reads([v for v in values if isinstance(v, Expr)]):
                    return c.site
        return n.site

    def _keep_read_node(self, n: Node, view, kept: set) -> None:
        """A node the scene reads that nothing puts on it (`d2.always.next_to(d1, UP)` of a `d1`
        never added: Manim's updater reads it where it stands, and never draws it) is kept, off:
        its outermost owner joins the scene at its top level with `visible` 0, so no group's
        box that something reads takes it in, and a box read ignores the visibility. Under
        Manim's clock its updaters are not stepped (the scene does not reach it), as Manim's
        never-added object's do not run; else one that has any was refused (`refuse_idle`). Refused by name, at the node's line: one another scene added (a copy made
        for this scene reads the same), and one whose owner's family follows something that
        changes (`_follows`), where Manim's object stands still and the one kept would move."""
        top, outer = n, n
        while top.parent is not None:
            outer, top = top, top.parent
        if top is self.core.root and id(outer) in self.__dict__.get("_kept_off", ()):
            # kept for the bake (`_keep_copied_sources`): read too
            self.__dict__.setdefault("_following", []).append((n, outer, "read"))
            return
        if top is self.core.root or top is view or id(top) in kept:
            return
        name = _name(n)
        if top.parent is None and top.type_name == "Scene":
            raise ReadRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"this scene reads {name}, which another scene added: a node is drawn and read by the one scene "
                "whose tree holds it. Read a copy made for this scene in its place: make `mob_copy = mob.copy()` "
                f"before the timeline and read `mob_copy` (mob being {name})", *n.site[:2])
        self.__dict__.setdefault("_following", []).append((n, top, "read"))
        kept.add(id(top))
        self.core.root.add(top)
        top.visible = 0.0

    def _refuse_following(self, n: Node, top: Node, role: str, scene: dict) -> None:
        """Refuses keeping `top` off (for `n`, read or a morph's source) where a value of its
        family follows something that changes (`_follows`): Manim never updates an object it
        never added, so it keeps the values its own lines gave it, and kept here it would move.
        At `n`'s line, naming those values written as numbers, which every morph from it and
        read of it then takes: a tracker's base where it is a number, else the number meant;
        the method without `.always` where what it reads moves by a clip or a value; the point
        meant where a layout places what it reads (Python reads no layout that varies), or
        what that reads in turn. `scene`: the facts of the scene with every kept tree attached
        (`_check_following_kept`)."""
        from palladion.core import Tracker
        from palladion.expr import Expr, Op

        follows = _follows(top, scene)
        if follows is None:
            return
        holder, leaf = follows
        by_layout = leaf.op == Op.Read and _reaches_layout(leaf.owner, scene)

        if leaf.op == Op.Read and isinstance(leaf.owner.node, Tracker):
            tracker = leaf.owner.node
            key = tracker.key or tracker.type_name
            what = f"tracker {key!r}, which changes"
            base = tracker.base("value")
            if all(not isinstance(c, Expr) or c.op == Op.Const for c in (base if isinstance(base, tuple) else (base,))):
                form = f"`tracker.base` in place of `tracker.get_value()` (tracker being {key!r})"
            else:  # its base follows another value: `.base` would follow it too
                form = (f"the number it should hold there in place of `tracker.get_value()` (tracker being {key!r}, "
                        "whose base is itself an expression)")
        elif leaf.op == Op.Read and by_layout:
            other = _name(leaf.owner.node)
            direct = leaf.owner.channel != "property" and any(_laid_out(x, scene) for x in _scope(leaf.owner.node))
            what = f"{other}, which {'' if direct else 'follows what '}a layout places and may move"
            form = (f"`mob.move_to((x, y, 0))` in place of the call that places it by other (`mob.always.f(other, "
                    f"...)`, or one reading `other.live`), x and y the point it should stand at (mob being "
                    f"{_name(holder)}, other being {other})")
        elif leaf.op == Op.Read:
            other = _name(leaf.owner.node)
            what = f"{other}, which changes"
            form = (f"`mob.f(...)` in place of `mob.always.f(...)`, and `other` in place of `other.live` (mob being "
                    f"{_name(holder)}, other being {other})")
        else:
            what = "time"
            form = "a number in place of the expression"
        verb = "reads" if role == "read" else "morphs from"
        raise ReadRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"this scene {verb} {_name(n)}, which nothing puts on screen, and {_name(holder)} holds a value that "
            f"follows {what}: Manim never updates an object it never added, so it keeps the values its own lines "
            "gave it, and kept off here it would move. Write those values as numbers where "
            f"{_name(holder)} is made or placed, which every morph from it and read of it then takes: {form}",
            *n.site[:2])


def _own_presence(g: AnimationGroup, base=AnimationGroup) -> frozenset:
    """The presence methods a group (of class `base`) overrides: what it adds beyond its members'."""
    return frozenset(k for k in ("introduces", "introduces_at_end", "removes", "replaces", "places",
                                 "places_at_end")
                     if getattr(type(g), k) is not getattr(base, k))


def _by_node(steps: list) -> list:
    """`(edge, node, value)` steps as `(node, its steps)`, in the order the nodes are first named."""
    out: dict = {}
    for x in steps:
        out.setdefault(id(x[1]), (x[1], []))[1].append(x)
    return list(out.values())


def _order_said(node) -> tuple | None:
    """What `Mobject.set_order` said of `node` before the film: `(when in the script, "front" or "back", its
    place among what was sent there with it)`."""
    return node.__dict__.get("_order_said")


def _authored_visible(node: Node):
    """The `visible` an author gave the node (a number or an expression), unset as 1."""
    v = node.base("visible")
    from palladion import expr as X

    if isinstance(v, X.Expr):
        return v.value if v.op == X.Op.Const else v
    return float(v)


def _subtree(n: Node) -> list[Node]:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(x.children)
    return out


# The paint channels a clip of which moves no place and no box. Colour, never: the flow's
# stage reads a node's Translation, Rotation, Angle and Scale alone (`Items::base`,
# cpp/daemon/jobs/src/layout_items.cpp), the SDK's layout no property, and the avoid stage
# no colour. Fill and stroke opacity only where nothing avoids: an obstacle's footprint is
# what its fill and stroke opacity show (range.cpp `Impl::footprint`), and the avoid stage
# places by it (layout_avoid.cpp). Visible and Opacity, never: the avoid stage places by
# presence, which reads Visible (range.cpp `Impl::visible`), and the footprint by Opacity.
_COLOUR = frozenset({"fill_color", "stroke_color"})
_PAINT = _COLOUR | {"fill_opacity", "stroke_opacity"}


def _follows(top: Node, scene: dict) -> tuple | None:
    """(the node, the leaf) of a value in `top`'s family that follows something that changes
    (`_varies`): time, an input, or a read of what changes (a tracker a clip animates; a node a
    clip other than paint moves, or a layout may: one in a layout container, one that avoids,
    or one a pose's subtree holds, where the scene's layout may vary); None where nothing does.
    `scene`: `posed`, the ids of the poses' containers; `layout`, whether the scene has a pose,
    an avoid or a layout length that is an expression; `avoids`, whether a node avoids. The
    model fails closed: a layout counts as moving what it places wherever it may vary. A clip
    of its own is not counted: only an updater of an object the scene adds writes one, and
    Manim runs that too (manim/scene/scene.py `Scene.update_mobjects`), so the object kept
    moves as Manim's does."""
    memo: dict = {"scene": scene}
    for x in _subtree(top):
        for e in _stated_exprs(x):
            leaf = _varies(e, memo)
            if leaf is not None:
                return x, leaf
    return None


def _laid_out(x, scene: dict) -> bool:
    """Whether a layout may move `x`: one in a layout container, one that avoids, or one a
    pose's subtree holds (`scene["posed"]`), where the scene's layout may vary."""
    from palladion.core import nodes as N

    return scene["layout"] and (isinstance(x.parent, N._Container) or x.avoid is not None
                                or id(x) in scene["posed"])


def _scope(node) -> list:
    """What a place or box read of `node` is computed from: its family, and its owners."""
    scope, a = _subtree(node), node.parent
    while a is not None:
        scope.append(a)
        a = a.parent
    return scope


def _reaches_layout(target, scene: dict) -> bool:
    """Whether the read `target`, or a read the values it is computed from make in turn (clips'
    included), lands on a place or a box a layout may move (`_laid_out`): every read walked,
    whatever else moves it, so that a clip met first hides no layout behind it."""
    from palladion.core import nodes as N
    from palladion.expr import Expr

    def flat(v) -> list:
        return [x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr)]

    stack, seen = [target], set()
    while stack:
        t = stack.pop()
        key = (id(t.node), t.channel, t.property)
        if key in seen:
            continue
        seen.add(key)
        if t.channel == "property":
            name = next((k for cls in type(t.node).__mro__ for k, v in vars(cls).items()
                         if isinstance(v, N.Prop) and v.pid == t.property), None)
            exprs = flat(t.node.base(name)) if name is not None else []
            clips = [c for c in t.node.clips() if c.prop.pid == t.property]
        else:
            scope = _scope(t.node)
            if any(_laid_out(x, scene) for x in scope):
                return True
            exprs = [e for x in scope for e in _stated_exprs(x)]
            clips = [c for x in scope for c in x.clips()]
        for c in clips:
            for v in (c.start, c.end, c.rate, *c.expr):
                exprs.extend(flat(v))
        stack.extend(_read_targets(exprs))
    return False


def _layout_lengths_vary(nodes) -> bool:
    """Whether a node of `nodes` avoids, or holds a layout length (a container's table, an
    item's) that is an expression and not a constant."""
    from palladion.core import nodes as N
    from palladion.expr import Expr, Op

    def deep(v) -> list:
        if isinstance(v, (tuple, list)):
            return [x for y in v for x in deep(y)]
        if isinstance(v, dict):
            return [x for y in v.values() for x in deep(y)]
        return [v]

    for n in nodes:
        if n.avoid is not None:
            return True
        values = deep(n.layout_item or {})
        if isinstance(n, N._Container):
            values += deep([getattr(n, m) for m in N.LAYOUT_TABLES[n.TABLE]])
        if any(isinstance(v, Expr) and v.op != Op.Const for v in values):
            return True
    return False


def _own_layout(top: Node, poses) -> tuple | None:
    """(the node, why, the form that fixes it) of a layout in `top`'s family that varies: a node
    that avoids, a container a pose re-arranges (`poses`), or a layout length that is an
    expression and not a constant (a container's table, an item's); None where none does."""
    from palladion.core import nodes as N
    from palladion.expr import Expr, Op

    def varies(v) -> bool:
        if isinstance(v, (tuple, list)):
            return any(varies(y) for y in v)
        if isinstance(v, dict):
            return any(varies(y) for y in v.values())
        return isinstance(v, Expr) and v.op != Op.Const

    posed = {id(p.container): p for p in poses}
    for x in _subtree(top):
        if x.avoid is not None:
            return x, "it avoids, and the layout stage places it by its obstacles", \
                "leave out its avoid (its `set_avoid(...)`)"
        if id(x) in posed:
            p = posed[id(x)]
            return x, f"a layout pose at {p.site[0]}:{p.site[1]} re-arranges it", \
                f"leave out the layout pose at {p.site[0]}:{p.site[1]}"
        members = list((x.layout_item or {}).items())
        if isinstance(x, N._Container):
            members += [(m, getattr(x, m)) for m in N.LAYOUT_TABLES[x.TABLE]]
        for member, v in members:
            if varies(v):
                return x, f"its {member} is an expression", \
                    f"`{member}=` the number it holds when it is made, in place of the expression"
    return None


def _varies(e, memo: dict):
    """The leaf of `e` that changes over the timeline: time, or a read of a
    node that changes (`_changes`); None where `e` answers one value throughout."""
    from palladion.expr import Op, leaves

    for x in leaves(e):
        if x.op == Op.Time or (x.op == Op.Read and _changes(x.owner, memo)):
            return x
    return None


def _changes(target, memo: dict) -> bool:
    """Whether what the read `target` (`ReadTarget`) answers can change: for a property, a
    clip of it on the node, or its value varying; for a place or a box, on the node, an owner
    or a member, a place a layout may move (`_laid_out`), a clip of other than paint (`_PAINT`,
    `_COLOUR` where a node avoids), or a value varying. A read met again while it is being
    answered (a cycle) adds nothing."""
    from palladion.core import nodes as N

    key = (id(target.node), target.channel, target.property)
    if key in memo:
        return memo[key]
    memo[key] = False
    node, scene = target.node, memo["scene"]
    if target.channel == "property":
        name = next((k for cls in type(node).__mro__ for k, v in vars(cls).items()
                     if isinstance(v, N.Prop) and v.pid == target.property), None)
        v = node.base(name) if name is not None else ()
        exprs = [x for x in (v if isinstance(v, tuple) else (v,)) if hasattr(x, "op")]
        answer = any(c.prop.pid == target.property for c in node.clips()) or \
            any(_varies(x, memo) is not None for x in exprs)
    else:
        scope = _scope(node)
        paint = _COLOUR if scene["avoids"] else _PAINT
        answer = any(_laid_out(x, scene) for x in scope) or \
            any(any(c.prop.name not in paint for c in x.clips()) or
                any(_varies(e, memo) is not None for e in _stated_exprs(x)) for x in scope)
    memo[key] = answer
    return answer


def _reads_in_scene(root: Node, extra) -> list:
    """The read targets of every expression held by the nodes under `root` (their
    authored properties and geometry, and their clips: an updater's step clips read what
    its function reads) and of `extra`."""
    from palladion.expr import Expr

    exprs = list(extra)
    for n in _subtree(root):
        exprs.extend(_stated_exprs(n))
        for c in n.clips():
            for v in (c.start, c.end, c.rate, *c.expr):
                exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
    return _read_targets(exprs)


def _at_line(item) -> bool:
    """Whether `item` is what a line after a play does (`mobject.at_line`), to an object on the stage or not."""
    return item is not None and "_line" in vars(item)


def _stated_exprs(n: Node) -> list:
    """The expressions `n` holds as authored values: its properties' bases, and its
    geometry's (an expression path's points, a vector's components)."""
    exprs = [x for _, es in n.authored_exprs() for x in es]
    for attr in ("points", "components"):
        v = getattr(n, attr, None)
        if isinstance(v, tuple):
            exprs.extend(x for x in v if isinstance(x, Expr))
    return exprs


def _read_targets(exprs, seen: set | None = None) -> list:
    """The read targets (`ReadTarget`) of `exprs`, each expression walked once; `seen`, the
    ids of expressions already walked, is shared by a caller walking several sets."""
    from palladion.ir.schema_fb import ExprOp

    out, stack = [], list(exprs)
    seen = set() if seen is None else seen
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        if e.op == ExprOp.Read:
            out.append(e.owner)
        stack.extend(e.args)
    return out
