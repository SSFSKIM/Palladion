"""Presence and paint order (C3 AD3, AD5; owner V3): the part of the timeline's compile
(`compile.py`) that writes who is on screen when, and in which order nodes paint.

**Presence** (AD5): per node, from each animation's `introduces`, `introduces_at_end`,
`removes` and `replaces` (at its start, the source off screen and the handle on): a node is on screen from frame 0 if `scene.add` put it there, else from
its first introduction; introducing a collection or an owner introduces its members;
introducing an item of an owner that is not on screen brings the owner on as a frame
only. Each change is a write of `visible`: a removal a step at the remover's end, an
introduction a step at its start (where the node is also removed, a span of its frame,
so a removal at that instant comes first), events that the tree places at one
instant merged in Manim's order (what ends, then what begins).

**Paint order** (AD5): at every frame, `z_index` first, then the tree order of each
node's latest placement at or before the frame. A placement is what `scene.add` put on
screen (in its order), an introduction of a node off screen at that instant (never added,
or removed before it), a bring to front or back (`Item.places`); a morph's target, and a
replacement's handle (`replaces`, at the start), take their source's rank, whether or not
the handle is on screen (Manim's `Scene.replace`); of a source that names several nodes, its
first node's. A source drawn inside an owner (a part of an equation, `eq[0]`) leaves alone,
the owner and its other members staying drawn, and its handle takes the outermost owner's
slot and band (its `z_index`, and a foreground mobject's band if it is one), painted
directly above it, as does what takes the handle's slot at the end; what the handle cannot
carry from the owners is refused (an in-world card's plane, an opacity other than 1), and
an owner never on screen is kept in the package, off, for what reads the source. Named
difference: Manim's clean-up `scene.add` draws the target again on top of everything, while
here a target drawn inside an owner keeps its owner's place in the paint order. A replacement is a removal of the source
and an introduction of the handle at the item's start, in authored order, so later
introductions weigh them as any other; a Succession whose member replaces what an earlier
member brings on only at the Succession's cleanup is refused, naming the Sequential. An introduction of a node on screen at that instant places nothing: it keeps
its place, as Manim's `Animation._setup_scene` adds only what is not in the scene and
`Scene.add_mobjects_from_animations` skips introducers (`scene.add` itself, before the
timeline, still moves what it adds again to the top). Named differences, until presence
reads the scene-list model's lists: a play of a group new to the scene whose members are
on (an `AnimationGroup`'s, `LaggedStart`'s or `Succession`'s group, `VGroup(...).animate`,
a fade of a new `VGroup`) places nothing here, where Manim adds the group and its members
move to the end of the list, painted there; a lone `Add` of no length between plays of
what is already on places nothing here, where Manim's `self.add` moves it to the end; and a
replacement whose target is also held in a list Manim's search reaches only after the
source's slot keeps that entry too in Manim, painted there, where here it takes the
source's slot alone. The tree decides "on screen": where it
does not prove the node on screen there (an introduction or a removal of it that the tree
does not order against this one), the introduction places it, as one of a node off screen. The scene's foreground mobjects paint above the rest of their `z_index`.
Ranks never depend on a pin's value or on solved times. The root's children
are in the order of first placement; where a node is placed twice, ranks are written into
`z_index` (`placement_ranks`). Named differences: a later member of a `Succession` inside
a group keeps its tree place (Manim sets it up when it becomes active, above the group's
other introductions); inside an owner (the glyphs of a typeset node) `z_index` orders
among that owner's children only; and an item introduced while its owner is on screen
stays in its owner's order. Manim's counterpart: `Scene.add` of the member makes it a
top-level object placed at that moment, drawn above everything on screen, so something
introduced between two of an owner's members can paint between them; here the members
paint together, in their owner's place.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from palladion.core import Node
from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError

from .animation import Item, Parallel, Sequential, played
from .composition import AnimationGroup, Succession, _written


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

    def _walk_presence(self, item: Item, cleanup) -> None:
        """Each item's presence in the timeline's order: (item, interval its introductions
        start, interval its removals and end introductions end, the two orders). A lagged
        group's members appear at its start and leave at its end, and a Succession's
        members begin at their own starts and are cleaned up at its end (or at the end of
        the outermost group that holds it), as Manim's `_setup_scene` and
        `clean_up_from_scene` run."""
        from palladion.narration.narration import Narration

        item = played(item)
        if isinstance(item, (Sequential, Parallel)):
            for c in item.items:
                self._walk_presence(c, cleanup)
            return
        if isinstance(item, Narration):
            return
        iv = self.intervals[id(item)]
        if isinstance(item, Succession):
            end_iv = cleanup or iv
            for a in item.animations:
                self._walk_presence(a, end_iv)
            extra = _own_presence(item, Succession)  # its own, at its start and its cleanup edge
            if extra:
                self._presence_of(item, iv, end_iv)
                self.presence_methods[id(item)] = extra
            return
        if isinstance(item, AnimationGroup):
            self._group_walk(item, iv, cleanup or iv)
            return
        self._presence_of(item, iv, cleanup or iv)

    def _group_walk(self, g: AnimationGroup, iv, end_iv) -> None:
        """A group's members (nested groups' and Successions' too) and what the group adds
        of its own (an override of `introduces`, `introduces_at_end`, `removes`, `places`
        or `places_at_end`, after its members), walked in member order, as Manim's group
        begins every member and then runs `clean_up_from_scene` on each in member order:
        the orders the walk gave are then dealt again, every start before every cleanup,
        each in the walk's order (a Succession's members' cleanups, at the group's end,
        where the Succession stands among the members)."""
        first = len(self.presence_items)
        self._group_presence(g, iv, end_iv)
        extra = _own_presence(g)
        if extra:
            self._presence_of(g, iv, end_iv)
            self.presence_methods[id(g)] = extra
        walked = self.presence_items[first:]
        numbers = sorted(o for e in walked for o in (e[3], e[4]))
        n = len(walked)
        self.presence_items[first:] = [(a, s_iv, e_iv, numbers[k], numbers[n + k])
                                       for k, (a, s_iv, e_iv, _, _) in enumerate(walked)]

    def _group_presence(self, g: AnimationGroup, iv, end_iv) -> None:
        """A lagged group's members begin with it (nested groups' too); a Succession among
        them makes its own intervals."""
        for a in g._played():
            if isinstance(a, Succession):
                self._walk_presence(a, end_iv)
            elif isinstance(a, AnimationGroup):
                self._group_walk(a, iv, end_iv)
            else:
                self._presence_of(a, iv, end_iv)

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
        unless the arm is `listpresence.TREE_ONLY`. On the model's arm, the default (stage C),
        a scene the model decides is drawn by it (`_model_presence`); a stop, and every scene
        on `listpresence.TREE`, is drawn by the tree's presence throughout."""
        from palladion.mobject.handle import family_nodes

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
        slots: dict[int, tuple] = {}  # a node's paint slot: (order, tie) of its last introduction
        after: dict[int, Node] = {}  # a morph's target -> the source whose slot it takes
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
                if r is not item and not self._before(r, item) and not self._before(item, r):
                    raise NotImplementedError(f"{r!r} takes a member out of its container, and {item!r} brings the "
                                              "container on at a time the timeline's structure does not order against "
                                              "it: write the two in a Sequential, so the introduction knows which "
                                              "members the container has")
            return any(self._before(r, item) and not any(self._before(r, j) and self._before(j, item)
                                                         for j in joined_by.get(nid, ()))
                       for r in released_by.get(nid, ()))

        # Placements (paint order, AD5): (order in the tree, node under the root, "top", "back"
        # or the source whose rank a morph's target takes, event); those before the timeline
        # first, in `scene.add`'s order.
        placements: list[tuple] = [(-1, c, "top", None) for c in self.core.root.children if id(c) in self.present]

        def place(n: Node, how, item: Item, iv, which: str, order: int) -> None:
            placements.append((order, n, how, _Event(0.0, iv, which, item, order)))

        def place_again(n: Node, how: str, item: Item, iv, which: str, order: int) -> None:
            """A bring to front or back: where the same edge of the same item already
            places `n` (its introduction, at the top or in a source's slot), one placement,
            the one asked for, at the later place among that edge's (as a second would
            rank), and no source's slot."""
            for k in range(len(placements) - 1, -1, -1):
                o, m, h, ev = placements[k]
                if m is n and ev is not None and ev.item is item and ev.which == which and o == order:
                    del placements[k]
                    after.pop(id(n), None)
                    break
            place(n, how, item, iv, which, order)

        def slot_of(source, item: Item) -> tuple:
            """`(node, owner)`: the node whose slot a target of `source` takes, its first
            node's, and the owner whose paint band (`z_index`, foreground or not) it takes
            with it, or None. For a node drawn inside an owner, both are the outermost
            owner's, so the target paints directly above that owner (the node's own
            `z_index` orders it among the owner's members only); a target of a node that
            took an owner's slot takes the same. Named difference: Manim's clean-up
            `scene.add` draws the target again on top of everything, while here a target
            drawn inside an owner keeps its owner's place in the paint order."""
            src = self._nodes_at(item, source) if source is not None else []
            if not src:
                return None, None
            n = src[0]
            while n.parent is not None and n.parent is not self.core.root:
                n = n.parent
            return n, n if n is not src[0] else band_of.get(id(n), (None, None))[1]

        def introduce(h, item: Item, iv, which: str, order: int, source=None) -> None:
            slot, band = slot_of(source, item)
            for top in self._nodes_at(item, h):
                if top.parent is None or top.parent is self.core.root:
                    if slot is not None:  # a morph's target takes its source's rank, as Manim's `Scene.replace`
                        place(top, slot, item, iv, which, order)
                    elif not on_screen(top, (id(self.item_of[id(iv)]), which, order)):
                        place(top, "top", item, iv, which, order)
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
                slots.setdefault(id(top), (order, len(slots)))
                if slot is not None:
                    after[id(top)] = slot
                    if band is not None and (top.parent is None or top.parent is self.core.root):
                        band_of[id(top)] = (top, band)
                a = top.parent
                while a is not None and a is not self.core.root:  # an item's owner: a frame only
                    add(a, _Event(1.0, iv, which, item, order, span=which == "start"))
                    frame_only[id(a)] = None
                    top_a = a
                    a = a.parent
                    if a is None or a is self.core.root:
                        if id(top_a) not in slots and id(top_a) not in self.present:  # its first placement only
                            place(top_a, "top", item, iv, which, order)
                        slots.setdefault(id(top_a), (order, len(slots)))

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
            for top in self._nodes_at(item, h):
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
                for h in hs:
                    for n in self._nodes_at(item, h):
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
            for h in of(item, "introduces"):
                introduce(h, item, start_iv, "start", start_order)
            for h, source in of(item, "introduces_at_end"):
                group = self.item_of.get(id(end_iv))
                if end_iv is not self.intervals.get(id(item)) and group is not None:  # a cleanup deferred
                    for n in self._nodes_at(item, h):
                        deferred.setdefault(id(n), []).append((item, group))
                introduce(h, item, end_iv, "end", end_order, source)
            for h in of(item, "removes"):
                remove(h, item, end_iv, end_order)
            for h, how in of(item, "places"):
                for n in self._nodes_at(item, h):
                    while n.parent is not None and n.parent is not self.core.root:
                        n = n.parent
                    place_again(n, "top" if how == "front" else "back", item, start_iv, "start", start_order)
            at_end = None
            for h, how in of(item, "places_at_end"):  # a clean-up's `scene.add` of a node on screen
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
        # A node is drawn where it is present and its authored `visible` holds (AD3): read
        # the authored value before presence writes anything.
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
            targets[nid] = self.presence_target(n, authored[nid], id(n) in self.present)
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
        else:  # the tree's: a scene the model does not decide (a stop) is drawn by it throughout
            # A stopped list model has no off-times. Keep the tree's
            # proof of a sole departure for live owner reads (no return).
            departures = self.__dict__["_tree_departures"] = {}
            for nid in own:
                kept = self.write_presence(targets[nid], events[nid].events, nid in removed)
                if len(kept) == 1 and not kept[0][0].value:
                    departures[nid] = self.item_of.get(id(kept[0][0].interval))
            self._band(band_of)
            self.paint_order(slots, after)
            self.placement_ranks(placements)
        self.core.root.add(*self.presence_trackers)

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
        route: on the model's arm and the default clock, every play whose authored duration is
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
        if getattr(self, "arm", None) in (None, listpresence.TREE, listpresence.TREE_ONLY) or self._manim_clock():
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
        `z_index`, as the tree's `_band` writes it; every other `z_index` stays the author's."""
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

    def _band(self, band_of: dict) -> None:
        """A node in an owner's slot (`slot_of`) paints in that owner's band: its
        `z_index` written as the owner's, and a foreground mobject's band if the owner is
        one (`foreground`)."""
        fg = self.foreground()
        banded = set()
        for nid, (n, owner) in band_of.items():
            seen = {nid}
            while id(owner) in band_of and id(owner) not in seen:  # an owner that took another's slot
                seen.add(id(owner))
                owner = band_of[id(owner)][1]
            n.z_index = owner.base("z_index")
            if id(owner) in fg:
                banded.add(nid)
        self._banded_fg = banded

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

    def _instant_order(self, e: tuple, f: tuple) -> int:
        """-1 when change `e` is at or before change `f`'s instant and taken before it, 1
        when after, 0 when the tree does not order them. Changes are `(kind, item, edge,
        order)`, the item the one whose interval's edge they sit on. At one instant of one
        item, authored order decides (Manim begins a group's members in their order); a
        group's start comes before what its members do, its end (a cleanup) after; then
        the tree's order (`_before`: a removal at an item's end comes before an
        introduction at the next one's start, what ends before what begins); at an
        instant the tree names for both (a Parallel's members' start), authored order."""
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
        if self._instant_of(x, xe) == self._instant_of(y, ye):  # one instant the tree names (a Parallel's start)
            return -1 if xo < yo else 1 if xo > yo else 0
        return 0

    def _instant_of(self, item: Item, edge: str) -> tuple:
        """The instant the tree places `item`'s `edge` at (`canonical`), cached."""
        cache = self.__dict__.setdefault("_instants", {})
        key = (id(item), edge)
        if key not in cache:
            cache[key] = self.canonical(_Event(1.0, self.intervals[id(item)], edge, item, 0))
        return cache[key]

    def _on_screen(self, present: bool, changes: list) -> dict:
        """For each introduction among a top node's `changes` (in authored order), keyed by
        `(id(item), edge, order)`: whether the tree proves the node on screen at its
        instant: the latest of its changes proved before that instant are introductions
        (with none, whether `scene.add` put it there, `present`), and no removal of it is
        left unordered against the instant.

        The work is linear along what the tree orders: the changes split into a run that
        the tree orders change by change (a Sequential's), along which the state is carried
        from the change before, and the rest (an unordered branch), against which each
        introduction is reconciled; only an introduction of that rest is weighed against
        every change."""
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
            if c[0] != "in":
                continue
            key = (id(c[1]), c[2], c[3])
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

    def placement_ranks(self, placements: list) -> None:
        """Paint order at every frame (AD5): `z_index` first, then the tree order of each
        node's latest placement at or before the frame (an introduction of what is off
        screen, again after a removal, a bring to front or back). Where no
        node is placed twice and none to the back, the order of the root's children says
        it (`paint_order`).
        Else each placement takes a rank in the tree's order (to the back below every rank
        before it; a morph's target its source's), written as the node's `paint_rank`, the
        base value then a step at each later placement (`write_ranks`), plus `placements + 1`
        for a foreground node (above the rest of its `z_index`). The engine sorts siblings by
        `z_index`, then `paint_rank`, then the root's order; `z_index` stays the author's."""
        placements.sort(key=lambda p: p[0])  # stable: in the tree's order
        placed = {id(p[1]) for p in placements}  # whatever order the tree visits a morph and its source in
        backs = sum(1 for p in placements if p[2] == "back")
        ranks: dict[int, list] = {}  # node id -> (rank, event, source whose rank it takes at its instant)
        nodes: dict[int, Node] = {}
        tops, low = backs, backs
        k = 0
        while k < len(placements):
            order, n, how, ev = placements[k]
            if how == "back":  # a batch to the back keeps its authored order, below every rank so far
                j = k
                while j < len(placements) and placements[j][2] == "back" and placements[j][0] == order \
                        and placements[j][3].item is ev.item:
                    j += 1
                low -= j - k
                for i, (_, m, _, e) in enumerate(placements[k:j]):
                    nodes[id(m)] = m
                    ranks.setdefault(id(m), []).append((low + i, e, None))
                k = j
                continue
            src = how if isinstance(how, Node) and id(how) in placed else None
            if src is None:  # a placement at the top
                r = tops
                tops += 1
            else:  # a morph's target: its source's rank at the hand-off, resolved below
                r = None
            nodes[id(n)] = n
            ranks.setdefault(id(n), []).append((r, ev, src))
            k += 1

        def fixed(src, seen=()):
            """The one rank a source ever has, or None where time decides it."""
            if src is None or len(ranks[id(src)]) != 1 or id(src) in seen:
                return None
            r, _, s2 = ranks[id(src)][0]
            return r if s2 is None else fixed(s2, (*seen, id(src)))

        for nid, writes in ranks.items():  # a target whose source has one rank takes it
            ranks[nid] = [(fixed(src), ev, None) if src is not None and fixed(src) is not None else (r, ev, src)
                          for r, ev, src in writes]
        if all(len(v) == 1 for v in ranks.values()) and backs == 0:  # a placement at the back is no slot's
            return
        fg = self.foreground()  # above the rest of their z_index: a band of their own
        width = len(placements) + 1

        def offset(nid):
            return width if nid in fg else 0

        for c in self.core.root.children:  # an unplaced foreground node above every rank of its z_index
            if id(c) in fg and id(c) not in ranks:
                c.paint_rank = float(width)
        for nid, writes in ranks.items():
            n = nodes[nid]
            by_instant: dict = {}
            for r, ev, src in writes:  # one write per instant the tree names: the latest in the tree
                key = ("before", None) if ev is None else self.canonical(ev)
                by_instant.pop(key, None)
                by_instant[key] = (r, ev, src)
            first = next(iter(by_instant.values()))[0]
            steps = []
            for r, ev, src in by_instant.values():  # every timed placement steps, its tree order whatever the time
                if ev is None:
                    continue
                if src is not None:  # a morph's target takes the rank its source has at the hand-off
                    steps.append((ev, (src, float(offset(nid) - offset(id(src))))))
                else:
                    steps.append((ev, float(offset(nid) + r)))
            self.write_ranks(n, float(offset(nid) + (first if first is not None else 0)), steps)

    def write_ranks(self, n: Node, base: float, steps: list, skip_equal: bool = False) -> None:
        """Writes `n`'s `paint_rank` (C3 AD17 stage B': presence's place in Manim's list, the
        engine's order after `z_index`): `base` before the timeline, then a step at each of
        `steps`, `[(event, value)]` in order, at the event's edge. A value is a number, or
        `(source, shift)`: the source's `paint_rank` at that instant plus `shift` (a morph's
        target). Steps whose edges fall on one frame are one step, the last of them: two
        steps of one node at one frame are two writers the engine cannot order. The frame is
        the build's solve where the compile can read one, else the one the tree proves; a
        step whose frame neither gives keeps its instant (`canonical`). `skip_equal` leaves
        out a number equal to the value before it."""
        n.paint_rank = base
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
            if skip_equal and not isinstance(v, tuple) and v == current:
                continue
            item = ev.item
            self.current = item
            point = ev.interval.start if ev.which == "start" else ev.interval.end
            step = self.core.beat(0, label="placement", site=item.site)
            self.core.constrain(point, step.start, lo=0, hi=0, label="placement", site=item.site)
            if isinstance(v, tuple):
                src, shift = v
                n.progress("paint_rank", lambda p, cur, src=src, shift=shift: (src.read("paint_rank", 0, captured=True)
                                                                               + shift,),
                           during=step, site=item.site)
                current = None
            else:
                n.tween("paint_rank", start=v, to=v, during=step, site=item.site)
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
        write kept with its step, `(event, step)`, in the instants' order. The writes a
        merge takes are kept beside the step that holds the instant (`presence_merged`,
        `id(step)` -> (the step, every write merged there, in the bucket's order)): where
        Manim makes them among a frame's calls (a removal in a play's clean-up, before an
        introduction the body makes) is the Python stepped bake's to read."""
        node, prop, on, off = target
        value = {1.0: on, 0.0: off}

        def v(x):
            return value[x] if len(on) > 1 else value[x][0]

        buckets: dict[tuple, list] = {}
        for ev in sorted(evs, key=lambda e: e.order):
            buckets.setdefault(self.canonical(ev), []).append(ev)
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
            if len(buckets[key]) > 1:
                self.__dict__.setdefault("presence_merged", {})[id(step)] = (step, list(buckets[key]))
            # the item each step is at, which the freeze's motion check orders (`_moves_during`)
            self.__dict__.setdefault("_presence_writers", {}).setdefault((id(node), prop), []).append(ev.item)
            kept.append((ev, step))
        self.current = None
        return kept

    def _presence_rank(self, ev: _Event, at: list) -> tuple:
        """Where `ev` comes among the writes `at` that one instant merges (the last one
        holds): what ends before what begins, but at an interval of length 0 (members
        finishing at one frame) the timeline's order; and a group's cleanup of a member
        (Manim's `clean_up_from_scene` when the play ends, `end_iv` not the member's own)
        after every introduction and finish there of the members of the group it cleans."""
        group = self.item_of.get(id(ev.interval)) if ev.which == "end" else None
        if group is not None and group is not ev.item and self.intervals.get(id(ev.item)) is not ev.interval:
            inside = [x.order for x in at if x is not ev and id(x.interval) in self.instant_ivs
                      and (x.item is group or self._holds(group, x.item))]
            if inside:
                return (True, max(inside), 1, ev.order)
        return (ev.which == "start" or id(ev.interval) in self.instant_ivs, ev.order, 0, 0)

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
                return ("pin", *self.anchor_key(item._at, item.site))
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
        """Ids of the top nodes of the scene's foreground mobjects (Manim's: painted above
        the rest of their z_index, whatever is added or introduced later), and of the
        nodes that took the slot of one's part (`_band`)."""
        from palladion.mobject.handle import family_nodes

        out = set()
        for n in family_nodes(self.s.foreground_mobjects, "Scene.add_foreground_mobjects"):
            while n.parent is not None and n.parent is not self.core.root:
                n = n.parent
            out.add(id(n))
        return out | self.__dict__.get("_banded_fg", set())

    def never_on_screen(self) -> None:
        from palladion.core import Tracker

        for node, item in self.touched.values():
            if isinstance(node, Tracker):
                continue  # no presence: put on the scene with what reads it (`trackers`)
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
                raise NeverOnScreen(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what} acts on {_name(node)}{held}, which is never on screen; Manim's play puts its subject on "
                    f"screen at the play's start. Write `Sequential(Add(mob), {what}(mob, ...))` in place of "
                    f"`{what}(mob, ...)` (mob being {_name(top)}), which puts it on screen there, or add it before the "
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
        reads = _reads_in_scene(self.core.root, self.extra_exprs + mine)
        stack = [r.node for r in reads] + [n for n, _ in self.touched.values()]
        seen, others = set(), []
        while stack:
            n = stack.pop()
            if id(n) in seen:
                continue
            seen.add(id(n))
            if not isinstance(n, Tracker):
                others.append(n)
                continue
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
        box that something reads takes it in, and a box read ignores the visibility. Its
        updaters are not stepped (the scene does not reach it), as Manim's never-added object's
        do not run. Refused by name, at the node's line: one another scene added (a copy made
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
            what = "time" if leaf.op == Op.Time else "a runtime input"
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
    """The leaf of `e` that changes over the timeline: time, a runtime input, or a read of a
    node that changes (`_changes`); None where `e` answers one value throughout."""
    from palladion.expr import Op, leaves

    for x in leaves(e):
        if x.op in (Op.Time, Op.RuntimeInput) or (x.op == Op.Read and _changes(x.owner, memo)):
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


def _stated_exprs(n: Node) -> list:
    """The expressions `n` holds as authored values: its properties' bases, and its
    geometry's (an expression path's points, a vector's components)."""
    from palladion.core.nodes import Prop
    from palladion.expr import Expr

    exprs = []
    for name in dir(type(n)):
        if isinstance(getattr(type(n), name, None), Prop):
            v = n.base(name)
            exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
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
