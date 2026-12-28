"""Presence and paint order (C3 AD3, AD5; owner V3): the part of the timeline's compile
(`compile.py`) that writes who is on screen when, and in which order nodes paint.

Native visibility follows the declared introductions, removals and replacements.
Effects do not put their subjects on screen. A member introduced alone brings its
owner on as a frame, with the other members hidden. The authored visibility mask
still applies. One step per solved frame settles endings before new starts.

Paint order is z_index, then paint_rank, then stable sibling order (rule 4 of the core's design
page, 2026-12-23). What comes on later, in time, lies on top; what comes at one instant, in the
order the script has it. What comes back lies under the lowest of what lay over it when it left
and is there, and on top where none of that is; a lamp, a value or a solid lies over nothing. An
introduction of what is there already does not move it. An author's word moves it: to the front or
the back of what it is drawn among. The foreground stays above the rest of its z_index. One walk in
time over all of this gives the ranks (`placement_ranks`); two events the tree does not order are
asked of the solve.

An object changes its shape where it stands, so a `Transform` moves nothing here. What takes the
place of another (`ReplacementTransform`) comes on in its slot when the change begins; for a part
inside an owner this is the outermost owner's slot and band, directly above it. A group that defers
a member's introduction until cleanup cannot replace it earlier.
"""

from __future__ import annotations

from contextlib import nullcontext
from dataclasses import dataclass, field
from functools import cached_property, cmp_to_key
from itertools import islice

from palladion.core import Camera, Density, Node, Shader, Surface, object_of
from palladion.core import rigs
from palladion.core import tables as row_tables
from palladion.core import timing as T
from palladion.core.nodes import Group, outline_exprs
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import NodeKind
from palladion.mobject.membership import SEAT

from .animation import Animation, Item, Parallel, Sequential, played
from .composition import AnimationGroup, Succession, _called, _written
from .in_time import InTime
from .members import WhichOne, which
from palladion.expr import Expr, reads_in
from .named_order import NamedOrder, is_flat, pairs_of, things_of

# What stands among the scene's nodes and is no picture in their order: it lights them, looks at them, cuts them, is done
# to the whole picture, or says a value. The engine refuses a place in the order of some of them (a finish, a shader).
_NOT_PAINTED = frozenset({
    NodeKind.Camera, NodeKind.Light, NodeKind.WideLight, NodeKind.Cutter, NodeKind.FrameFinish, NodeKind.Shader, NodeKind.ShaderValue,
    NodeKind.SampledField, NodeKind.FieldSet, NodeKind.Table, NodeKind.Inside, NodeKind.ColorScale, NodeKind.Rig, NodeKind.AudioStemNode,
    NodeKind.Tracker, NodeKind.Bake, NodeKind.Wind, NodeKind.Pin, NodeKind.Vent})


class PresenceRefused(DiagnosticError, NotImplementedError):
    """A replacement whose subject a group puts on screen only at its end (MANIM_FORM_UNSUPPORTED)."""


class NeverOnScreen(DiagnosticError, ValueError):
    """An animation of an object no `scene.add` or introduction puts on screen
    (MANIM_FORM_UNSUPPORTED), at the animation's line."""


class OffScreenWarning(UserWarning):
    """An animation takes away or changes an object that is not on screen, so nothing is seen."""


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


def _which(n: Node) -> str:
    """A node for a message that isn't about its own line: one without a key by where it was made, a figure's joint by its name."""
    called = f" {n.label!r}" if n.label and n.type_name == "Joint" else ""
    return _name(n) if n.key is not None else f"{n.type_name}{called} (made at {n.site[0].rpartition('/')[2]}:{n.site[1]})"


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
        said = (f"{what} acts on {_spoken(h)}, which is not on screen: the {_called(rewrite)} at line {rewrite.site[1]} {how}. "
                f"Give this animation the {'first' if here is rewrite.mobject else 'second'}, which else stays "
                f"there{then}")
    warnings.warn_explicit(OffScreenWarning(said), OffScreenWarning, *_site(item))


def _warn_stays(item, h, stays: list) -> None:
    """`item`, a `scene.remove`, takes `h` off, and what took its place stays."""
    import warnings

    now = which(stays[0]) if len(stays) == 1 else f"{len(stays)} others"
    said = (f"{which(h)} was replaced by {now}, which {'stays' if len(stays) == 1 else 'stay'}: `scene.remove` "
            f"{'that one' if len(stays) == 1 else 'those'} to take {'it' if len(stays) == 1 else 'them'} off")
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
        why = f"which is not on screen then: the {_called(gone)} at line {gone.site[1]} took it off"
    else:
        why = "which nothing has shown yet"
        if comes is not None:
            why += f": it first comes on at the {_called(comes)} at line {comes.site[1]}"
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
    family: tuple = ()  # the ids of what it comes in the place of, where that is several of the scene's
    over: bool = True  # whether it lies over all of those
    until: _Event | None = None  # when it goes by its own `z_index` again: the end of a replacement
    piece: int | None = None  # of what comes out of several objects, each piece out of its own: that one's number among them

    @property
    def order(self) -> int:
        return -1 if self.edge is None else self.edge.order


@dataclass
class _Presence:
    events: list = field(default_factory=list)


@dataclass(frozen=True)
class _Coming:
    """What an item (`by`) brings `"in"` or takes `"out"` at an `edge` of the interval of `item`: `objects`, as the item
    names them, and `nodes`, what stands for them then. `own`: the edge from which what a replacement brings on is drawn
    as itself."""

    kind: str
    item: Item
    edge: str
    order: int
    by: Item
    objects: list
    nodes: list
    own: tuple | None = None

    @property
    def change(self) -> tuple:
        return self.kind, self.item, self.edge, self.order


def first_what_gives_way(group: list, compiler) -> list:
    """What comes and goes at one instant, `(edge, kind, ...)` each in turn, with what a replacement takes off, as it begins or
    where it gives way (`Lens.late`), ahead of what comes on at once with it: that may bring it on again. What the timeline puts
    before the replacement stays there."""
    out = []
    for e in group:
        k = len(out)
        gives = e[1] == "out" and (e[0].which == "start" or compiler.lens.late(e[0].item))
        while gives and k and out[k - 1][1] == "in" and not compiler._before(out[k - 1][0].item, e[0].item):
            k -= 1
        out.insert(k, e)
    return out


class PresenceMixin:
    """The compiler's presence: it reads `items`, `places`, `intervals`, `item_of`,
    `touched`, `extra_exprs`, `order` and `core` from the compiler."""

    def _walk_presence(self, item: Item, cleanup) -> list[int]:
        """Each item's presence in the timeline's order: (item, interval its introductions
        start, interval its removals and end introductions end, the two orders). A lagged
        group's members appear at its start and leave at its end, and a Succession's
        members begin at their own starts and are cleaned up at its end (or at the end of
        the outermost group that holds it), as Manim's `_setup_scene` and
        `clean_up_from_scene` run. A Succession's member is cleaned up at its own end, where its effect is released (a nested group's members at that group's).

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
            # Its members' effects end at their hand-offs. Their end edges do too, so a finished remover's subject is not drawn again, released,
            # and no later cleanup undoes a re-entry. A remover group keeps the group's end.
            handed = not getattr(item, "remover", False)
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

    def comings(self) -> list[_Coming]:
        """What comes on the screen and what goes, worked out once, when every item is planned, from the objects the
        author gave."""
        if (got := self.__dict__.get("_comings")) is None:
            self.presence_items: list = []
            self.presence_methods: dict[int, frozenset] = {}  # a group's own presence methods, layered on its members
            with self.lens.authored_operands() if "lens" in self.__dict__ else nullcontext():
                self._walk_presence(played(self.root_item), None)
                got = self.__dict__["_comings"] = [c for entry in self.presence_items for c in self._comings_of(*entry)]
        return got

    def _comings_of(self, item: Item, start_iv, end_iv, start_order: int, end_order: int) -> list[_Coming]:
        swaps = self._declared(item, "replaces")  # at the start, the source off and the handle on in its slot
        start, end = self.item_of[id(start_iv)], self.item_of[id(end_iv)]
        return [_Coming(kind, at, edge, order, item, hs, [n for h in hs for n in self._nodes_at(item, h)] if (kind, edge) !=
                        ("out", "end") else self._taken_off(item, hs), *own)
                for kind, at, edge, order, hs, *own in (
                    ("out", start, "start", start_order, [source for _, source in swaps]),
                    ("in", start, "start", start_order, [h for h, _ in swaps], (end, "end")),
                    ("in", start, "start", start_order, [*self._declared(item, "introduces"), *self._put_on(item)]),
                    ("in", end, "end", end_order, [h for h, _ in self._declared(item, "introduces_at_end")]),
                    ("out", end, "end", end_order, self._declared(item, "removes"))) if hs]

    def _taken_off(self, item, objects) -> list[Node]:
        """What `item` takes off at its end: not what it put in the place of that, which may hold a part of it. Each is
        drawn by itself: a node that holds one that stays is left with what it holds."""
        own = [t for _, t in self.lens.swaps(item)]
        stay = {id(n) for t in self.lens.puts(item) for top in self._nodes_at(item, t) for n in _subtree(top)}
        out = []
        for h in objects:
            for top in self._nodes_at(item, h):
                under = _subtree(top)
                if any(h is t for t in own) or all(id(n) not in stay for n in under):
                    out.append(top)
                else:
                    out += [n for n in under if id(n) not in stay]
        return [n for n in out if self.returns.of(item, n) is None]  # else something later has it, or takes it off itself

    def _declared(self, item, name: str) -> list:
        """What `item` says of who is there (`name`, one of its presence methods)."""
        only = self.presence_methods.get(id(item))
        if only is not None and name not in only:
            return []
        out = list(getattr(item, name)())
        if not self._beside(item):
            return out
        its = item.replaces()  # what the target comes in the place of draws the change, and gives way at the end
        return {"replaces": [], "introduces_at_end": [*out, *its], "removes": [*out, *(h for _, h in its)]}.get(name, out)

    def _beside(self, item) -> bool:
        return getattr(item, "_changes_shape", False) and self.shapes.beside(item)

    def _put_on(self, item) -> list:
        """What a change of shape puts on as it begins, where it isn't there: what draws it."""
        its = [*getattr(item, "_comes_on", tuple)()]
        if self._beside(item):
            its += [source for _, source in item.replaces()]
        return its

    def on_screen(self, what, itself: bool = False) -> list[tuple]:
        """When `what`, an object or a node, is on the screen: `(on, off)` for each time, each `(item, edge)`, or None
        for the film's start or its end. A group is there while one of its members is. What draws nothing is there from
        the film's start, or from where the script first brings it on, until it is taken off; a value that belongs to
        an object, while that is. `itself`: what a replacement brings on counts from where that is over."""
        from palladion.core import Shader, Tracker
        from palladion.mobject.handle import Mobject, family_nodes

        what = (self.__dict__.get("_belongs") or {}).get(id(what), (None, what))[1]
        if isinstance(getattr(what, "node", None), Shader):
            return [(None, None)]  # on no list of objects: it keeps time all through
        nodes = [n for n in ([what] if isinstance(what, Node) else family_nodes([what], "on_screen"))
                 if not isinstance(n, Tracker)]
        holds: dict[int, list] = {}  # a node's id -> those of `nodes` it is or holds
        for n in nodes:
            x = n
            while x is not None and x is not self.core.root:
                holds.setdefault(id(x), []).append(n)
                x = x.parent

        def its(c: _Coming) -> set:
            if nodes:
                return {id(n) for top in c.nodes for n in holds.get(id(top), ()) if c.kind == "out" or self._brings(top, n, c.by)}
            return {0} if any(m is what for h in c.objects if isinstance(h, Mobject) for m in h.get_family()) else set()

        events = [(_Event(0.0, self.intervals[id(c.item)], c.edge, c.by, c.order), c.kind, ids, c)
                  for c in self.comings() if (ids := its(c))]
        if nodes:
            here = {id(n) for n in nodes if id(n) in self.present}
        else:
            first = any(m is what for h in self.s._handles for m in h.get_family()) or all(kind == "out" for _, kind, *_ in events)
            here = {0} if first else set()
        out, on = [], None
        for group in (first_what_gives_way(g, self) for g in self._in_time(events)):
            was = bool(here)
            for _, kind, ids, _ in group:
                here = here | ids if kind == "in" else here - ids
            if bool(here) == was:
                continue
            by = next(c for *_, c in (group if here else reversed(group)) if (c.kind == "in") == bool(here))
            if here:
                on = itself and by.own or (by.item, by.edge)
            else:
                out.append((on, (by.item, by.edge)))
        return [*out, (on, None)] if here else out

    @cached_property
    def _poses(self) -> tuple[dict, dict, dict]:
        """What layouts take in and let go in the film, by the node's id: the poses that bring it on, those that add it
        to a container, and those that take it out of one. Until its pose a member is structure, and keeps its own
        presence: an introduction of what holds it brings it on only where the tree proves that it follows the pose."""
        from palladion.mobject.handle import family_nodes

        on, joined, released = {}, {}, {}
        for item, *_ in self.presence_items:
            for n in family_nodes(getattr(item, "_structural", list)(), type(item).__name__):
                for x in _subtree(n):
                    on.setdefault(id(x), []).append(item)
            if getattr(item, "_layout_calls", None):
                for hs, into in zip(item._presence(), (joined, released)):
                    for n in family_nodes(hs, type(item).__name__):  # the membership edge: the top node
                        into.setdefault(id(n), []).append(item)
        return on, joined, released

    def _released_before(self, nid: int, item: Item) -> bool:
        """Whether a pose the tree orders before `item` took the node out of its
        container, and no pose between them put it back. A release the tree does not
        order against the introduction is refused: which comes first is the solve's."""
        _, joined, released = self._poses
        for r in released.get(nid, ()):
            if r is not item and not self.before(r, item) and not self.before(item, r):
                raise NotImplementedError(f"{r!r} takes a member out of its container, and {item!r} brings the "
                                          "container on at a time the timeline's structure does not order against "
                                          "it: write the two in a Sequential, so the introduction knows which "
                                          "members the container has")
        return any(self.before(r, item) and not any(self.before(r, j) and self.before(j, item) for j in joined.get(nid, ()))
                   for r in released.get(nid, ()))

    def _waits(self, n: Node, item: Item) -> bool:
        """Whether a pose that comes after `item` brings `n` on."""
        poses = self._poses[0].get(id(n), ())
        return bool(poses) and not any(self._before(pose, item) for pose in poses)

    def _brings(self, top: Node, n: Node, item: Item) -> bool:
        """Whether `item`'s introduction of `top` brings `n`, a node under it, on: a member a pose not yet played
        holds, or one released before `item`, stays off with what it holds."""
        out = self.lens.out_of(item, top) if n is not top and self.lens.changers else ()
        while n is not top:
            if id(n) in out or self._waits(n, item) or self._released_before(id(n), item) or self._still_waits(n, item):
                return False
            n = n.parent
        return True

    @cached_property
    def _by_itself(self) -> tuple[dict, dict]:
        """What brings on by itself a node that waits (`Node.waits`), or one that lies in such a node, by its id; and what
        brings on something in a node, by the id of each up to the outermost that waits."""
        shown, framed = {}, {}

        def note(n: Node, item: Item) -> None:
            above = [x for x in _above(n)[1:] if x is not self.core.root]
            last = max((k for k, x in enumerate(above) if x.waits), default=-1)
            if n.waits or last >= 0:
                shown.setdefault(id(n), []).append(item)
            for x in above[:last + 1]:
                framed.setdefault(id(x), []).append(item)

        for c in self.comings():
            for n in {id(n): n for n in c.nodes if c.kind == "in"}.values():
                note(n, c.by)
        for item, *_ in self.presence_items:
            for what, h, value in item._said():  # `hat.visible = True` brings on a part that waits
                if what == "visible" and value is not False and h.node is not None and h.node.waits:
                    note(h.node, item)
        return shown, framed

    def _still_waits(self, n: Node, item: Item) -> bool:
        """Whether `n` waits (`Node.waits`) and nothing brought it on by itself, or a part of it, before `item`; or lies
        in one of which only other parts were brought on."""
        shown, framed = self._by_itself

        def was(by: dict, x: Node) -> bool:
            return any(self._before(first, item) for first in by.get(id(x), ()))

        up = n.parent
        if not n.waits and (up is None or not was(framed, up) or was(shown, up)
                            or any(first is item for first in shown.get(id(up), ()))):
            return False
        return not was(shown, n) and not was(framed, n)

    def _present_now(self) -> set[int]:
        """The nodes on screen from frame 0: under the root now, less what the hand-over
        attached as structure (a member a layout container adopted for a later pose)."""
        from palladion.mobject.handle import family_nodes

        structural = set()
        for n in family_nodes(self.s._handles, "Scene.add"):  # a waiting part the script added by itself
            if n.waits:
                n.visible, n.waits = 1.0, False
        for it in self.items:
            for n in family_nodes(getattr(it, "_structural", list)(), type(it).__name__):
                structural.update(id(x) for x in _subtree(n))
        out, stack = set(), list(self.core.root.children)
        while stack:
            n = stack.pop()
            if id(n) in structural or n.waits:
                continue
            out.add(id(n))
            stack.extend(n.children)
        return out

    def _nodes_at(self, item, handle):
        """Draw what the handle names at this item, never its future state (a node: itself)."""
        if isinstance(handle, Node):
            return [handle]
        return self.lens.at(item, handle).nodes

    def presence(self) -> None:
        """AD5's presence and paint slots (see the module's docstring)."""
        from palladion.animation.remove import Remove
        from palladion.mobject.handle import family_nodes, shown_base

        self._canonicals: dict = {}  # `canonical`'s answers from here on
        comings = self.comings()
        events: dict[int, _Presence] = {}
        nodes: dict[int, Node] = {}
        introduced: set[int] = set()
        frame_only: dict[int, None] = {}
        removed: set[int] = set()
        inner_sources: set[int] = set()  # replacements' sources drawn inside an owner (the build captures them)

        def add(n: Node, ev: _Event) -> None:
            if n.type_name == "Unpaired" or vars(n).get("_by_choice"):
                return  # what a change of shape draws beside a leaf goes by the leaf (`Shapes.plan`)
            nodes[id(n)] = n
            events.setdefault(id(n), _Presence()).events.append(ev)

        posed_tops = {id(n) for item, *_ in self.presence_items
                      for n in family_nodes(getattr(item, "_structural", list)(), type(item).__name__)}
        placements = [_Placement(c) for c in self.core.root.children if id(c) in self.present]
        named = NamedOrder.of_film(self)  # who lies beside whom by name; None where the script says nothing of the kind

        def place_again(n: Node, how, item: Item, iv, which: str, order: int) -> None:
            """Fold an explicit move into its own introduction. An existing drawing
            keeps the band it already occupies, not a new introduction's band."""
            ev = _Event(0.0, iv, which, item, order)
            for k in range(len(placements) - 1, -1, -1):
                p = placements[k]
                if p.node is n and p.edge is not None and p.edge.item is item and p.order == order:
                    placements.pop(k)
                    p.move = how
                    placements.append(p)
                    return
            placements.append(_Placement(n, ev, n, move=how))

        def introduce(h, item: Item, iv, which: str, order: int, source=None, *, stays: bool = False) -> None:
            """`h` comes on, in `source`'s place where one is given; `stays`: which stays on under it."""
            src = [n for n in self._nodes_at(item, source) if n.casts is None] if source is not None else []
            instant = (id(self.item_of[id(iv)]), which, order)

            def place(its: Node | None) -> tuple:
                """`(the scene's own object that `its` is drawn in, whether it is a part of that)`, None where it isn't there."""
                slot = None if its is None else top_of(its)
                inner = slot is not its and not any(slot is n for n in src)
                # Only a real member is anchored by its parent. A top-level drawing
                # that once borrowed a parent's band can have left in the meantime.
                leaves = ("out", *instant) in {(kind, id(it), edge, k) for kind, it, edge, k in changes_of.get(id(slot), ())}
                if which == "start" and slot is not None and not inner and not (
                        on_screen(slot, ("out", *instant)) if leaves and not stays else
                        here_at(slot, (self.item_of[id(iv)], which, order))):
                    slot = None
                return slot, inner

            whole = place(src[-1 if stays else 0] if src else None)
            slots = item._out_of(which == "end") if src and hasattr(item, "_out_of") else {}
            of_several = {id(top_of(n)): top_of(n) for n in src} if stays or which == "start" and named is not None else {}
            if named is not None:
                named.events.append((_Event(0.0, iv, which, item, order), "takes",
                                     (item, which, src, self._nodes_at(item, h), stays)))
            seated: dict[int, Node] = {}  # of what comes into an owner, by the id of what it takes the place of: the last
            for top in self._nodes_at(item, h):
                # each object of a replacement's target lies where the one it comes out of lay
                its = next((slots[id(n)] for n in _subtree(top) if id(n) in slots), None) if slots else None
                if (seat := getattr(top.parent, SEAT, None)) is not None and seat.item is item:
                    of_it = its or (src[0] if src else None)
                    how = "front" if of_it is None and seat.before is None else ("under", seat.before) if of_it is None else (
                        "over", seated.get(id(of_it), of_it))
                    seated[id(of_it)] = top
                    turns = slots and of_it is not None and which == "start"
                    parts.setdefault(id(seat.owner.node), []).append((
                        _Event(0.0, iv, which, item, order), top, how, _Event(0.0, ends_at[id(item)], "end", item, order + 1) if turns else None))
                slot, inner = whole if its is None else place(its)
                if top.parent is None or top.parent is self.core.root:
                    if slot is not None or not on_screen(top, ("in", *instant)):
                        placements.append(p := _Placement(top, _Event(0.0, iv, which, item, order), slot, inner))
                        p.piece = None if its is None else next((k for k, n in enumerate(src) if n is slot), None)
                        p.family, p.over = tuple(of_several) if len(of_several) > 1 and (stays or its is None) else (), stays
                        if slots and slot is not None and which == "start":
                            p.until = _Event(0.0, ends_at[id(item)], "end", item, order + 1)
                out = self.lens.out_of(item, top) if self.lens.changers else ()
                skip = {id(x) for n in _subtree(top) if id(n) in out for x in _subtree(n)} if out else set()
                for n in _subtree(top):  # introducing a node introduces what it owns
                    if id(n) in skip:
                        continue
                    if n is not top and self._waits(n, item):
                        continue
                    if n is not top and (self._released_before(id(n), item) or self._still_waits(n, item)):  # with its family
                        skip.update(id(x) for x in _subtree(n))
                        continue
                    add(n, _Event(1.0, iv, which, item, order, span=which == "start"))
                introduced.add(id(top))
                a = top.parent
                while a is not None and a is not self.core.root:  # an item's owner: a frame only
                    add(a, _Event(1.0, iv, which, item, order, span=which == "start"))
                    frame_only[id(a)] = None
                    top_a = a
                    a = a.parent
                    if a is None or a is self.core.root:
                        if id(top_a) not in introduced and id(top_a) not in self.present:
                            placements.append(_Placement(top_a, _Event(0.0, iv, which, item, order), slot, inner))
                        introduced.add(id(top_a))

        def remove(tops: list[Node], item: Item, iv, order: int, which: str = "end") -> None:
            for top in tops:
                for n in _subtree(top):  # what an owner draws leaves with it: a later frame-only
                    add(n, _Event(0.0, iv, which, item, order))  # return of the owner brings none of it
                    removed.add(id(n))

        # Each top node's own introductions and removals (an owner brought on as a frame only
        # is not introduced), in authored order, to tell whether an introduction finds it on
        # screen (`_on_screen`): (kind, the item whose interval it is at, its edge, order).
        of = self._declared
        ends_at = {id(item): end_iv for item, _, end_iv, *_ in self.presence_items}
        changes_of: dict[int, list] = {}
        frames_of: dict[int, list] = {}  # top node id -> its members' introductions (for `on_screen_at` alone)
        for c in comings:
            # A family can declare one replacement per member, all taking
            # the same source. They observe one departure, not each other.
            for n in {id(n): n for n in c.nodes}.values():
                if n.parent is None or n.parent is self.core.root:
                    changes_of.setdefault(id(n), []).append(c.change)
                elif c.kind == "in":  # a member brought on brings its top owner on as a frame
                    top = n
                    while top.parent is not None and top.parent is not self.core.root:
                        top = top.parent
                    frames_of.setdefault(id(top), []).append(c.change)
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
        # are in the foreground (its nodes together); and the parts of an owner sent to its front or back, by the owner.
        z: list = []
        shows: list = []
        fronts: list = []
        parts: dict[int, list] = {}

        def top_of(n: Node) -> Node:
            while n.parent is not None and n.parent is not self.core.root:
                n = n.parent
            return n

        def say(what: str, h, value, ev: _Event) -> None:
            if what in ("z_index", "visible"):
                if h.node is not None:
                    if what == "visible" and value is not False and h.node.waits and self._still_waits(h.node, ev.item):
                        off = {id(x) for n in _subtree(h.node) if n is not h.node and self._still_waits(n, ev.item) for x in _subtree(n)}
                        for n in _subtree(h.node):
                            if id(n) not in off:
                                add(n, _Event(1.0, ev.interval, "start", ev.item, ev.order, span=True))
                    (z if what == "z_index" else shows).append(
                        (ev, h.node, value if what == "z_index" else shown_base(value)))
                return
            nodes = self._nodes_at(ev.item, h)
            if what == "beside":
                if named is not None:
                    named.events.append((ev, what, (nodes, value, () if value is None else things_of(
                        [self.lens.at(ev.item, m).tree for m in value.its]))))
                return
            if what == "foreground":
                fronts.append((ev, h, tuple(dict.fromkeys(map(top_of, nodes))), value))
                return
            if isinstance(value, tuple):  # ("under", another) or ("over", another)
                tops = list(dict.fromkeys(map(top_of, nodes)))
                where, by = value[0], [t for t in map(top_of, self._nodes_at(ev.item, value[1]))
                                       if all(t is not n for n in tops)]
                if named is not None and where == "over":
                    named.events.append((ev, "joins", (tops, by)))
                for n in tops if where == "under" else reversed(tops):
                    place_again(n, (where, by), ev.item, ev.interval, "start", ev.order)
                return
            comes = {id(p.node): p for p in placements if p.edge is not None and p.edge.item is ev.item}
            for n in nodes:
                if top_of(n) is not n:
                    parts.setdefault(id(_among(n).parent), []).append((ev, n, "back" if value == "back" else "front", None))
                elif value != "last" or id(n) not in comes:  # "last": in front if it is there already
                    place_again(n, "back" if value == "back" else "top", ev.item, ev.interval, "start", ev.order)
                elif len(comes) < len(nodes):  # some are there already: all in their own order
                    placements.remove(comes[id(n)])
                    placements.append(comes[id(n)])
        def gone(n: Node) -> bool:
            return id(n) in events and not events[id(n)].events[-1].value

        for item, start_iv, end_iv, start_order, end_order in self.presence_items:
            for h, source in of(item, "replaces"):  # the source leaves as the handle takes its slot
                # a source drawn inside an owner leaves alone; the handle takes the owner's slot
                src = self._nodes_at(item, source)
                ids = {id(n) for n in src}
                for n in src:
                    if n.parent is not None and n.parent is not self.core.root and id(n.parent) not in ids:
                        inner_sources.add(id(n))
                    x = n  # brought back with it: by its own introduction, or by an owner's that brings it on
                    while x is not None and x is not self.core.root:
                        for earlier, group in deferred.get(id(x), ()):
                            if x is not n and not self._brings(x, n, earlier):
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
                remove(src, item, start_iv, start_order, "start")
                introduce(h, item, start_iv, "start", start_order, source)
            for h in self._put_on(item):
                for n in self._nodes_at(item, h):
                    if not here_at(top_of(n), (self.item_of[id(start_iv)], "start", start_order)) or top_of(n) is not n and gone(n):
                        introduce(n, item, start_iv, "start", start_order)
                        continue
                    stack = [*n.children]  # and what of it had been put away by itself
                    while stack:
                        if gone(m := stack.pop()):
                            introduce(m, item, start_iv, "start", start_order)
                        else:
                            stack.extend(m.children)
            # what fades into another's place: what it brings on lies directly over that one, and leaves its order alone
            whose = getattr(item, "_takes_place_of", lambda: None)()
            brought = of(item, "introduces")
            for h in brought:
                by, under = getattr(h, "_lies_beside", (whose, False))  # what a change of shape draws more out of a leaf (`shapes._Drawings`)
                introduce(h, item, start_iv, "start", start_order, None if under else by, stays=by is not None and not under)
                if by is not None and by is not whose:
                    say("order", h, ("under" if under else "over", by), _Event(0.0, start_iv, "start", item, start_order))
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
            if named is not None and of(item, "replaces") and not of(item, "introduces_at_end"):  # over, and nothing comes on
                named.events.append((_Event(0.0, end_iv, "end", item, end_order), "takes", (item, "end", [], [], False)))
            remove(self._taken_off(item, of(item, "removes")), item, end_iv, end_order)
            for h in of(item, "removes") if isinstance(item, Remove) else ():  # Manim's `scene.remove`, from both its lists
                say("foreground", h, None, _Event(0.0, end_iv, "end", item, end_order))
            said = _Event(0.0, getattr(item, "during", None) or start_iv, "start", item, start_order)
            for what, h, value in item._said():  # a group's member says it at its own start
                say(what, h, value, said)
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
            elif n.waits:  # its own coming on, whatever its owner does
                own[nid] = None
        with_owner = self._shown_with_owner(own, nodes, events)
        # A node is drawn where it is present and its authored `visible` holds (AD3): read
        # the authored value before presence writes anything.
        said = self.__dict__["_visible_said"] = {}  # node id -> that value, and `(edge, node, value)` of each later one in time (a video's sound)
        for n, steps in _by_node(shows):
            if id(top_of(n)) in self.present or id(top_of(n)) in introduced:  # else it is never there to show
                said[id(n)] = _authored_visible(n), [x for g in self._in_time(steps) for x in g]
                self._write_said(n, "visible", steps, apart=id(n) in own)
        authored = {nid: _authored_visible(nodes[nid]) for nid in own}
        for nid, v in authored.items():
            said.setdefault(nid, (v, []))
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
        self._keep_ends()
        # Members of a frame-only owner that nothing introduces stay off; what a change of shape draws there goes by its
        # choice (`Shapes.plan`).
        for oid in frame_only:
            for c in nodes[oid].children:
                if id(c) not in own and id(c) not in self.present and c.type_name not in ("Unpaired", "Drawings") and not vars(c).get("_by_choice"):
                    c.visible = 0.0
        edges = self.__dict__["_presence_edges"] = {}  # node id -> its writes of presence (a trail's start)
        for nid in own:
            evs = events[nid].events[with_owner.get(nid, 0):]
            kept = self.write_presence(targets[nid], evs, nid in removed)
            edges[nid] = [ev for ev, _ in kept]
        for nid, seq in frames_of.items():
            changes_of.setdefault(nid, []).extend(seq)
        if named is not None:
            named.events += [(e, "part", (n, how)) for moves in parts.values() for e, n, how, _ in moves if isinstance(how, str)]
            named.see()
        self.placement_ranks(placements, changes_of, z, fronts, named)
        self._order_parts([p.node for p in placements], parts, z)
        if named is not None:
            named.write()
        self.core.root.add(*self.presence_trackers)

    def still_order(self) -> None:
        """What a scene that plays nothing says of its order, before the film."""
        named = NamedOrder.of_film(self)
        tops = [c for c in self.core.root.children if not c.waits]
        if named is None and not any(_order_said(n) for top in tops for n in _subtree(top)):
            return
        self.presence_trackers, self._canonicals = [], {}
        if named is not None:
            named.see()
        self.placement_ranks([_Placement(c) for c in tops], named=named)
        self._order_parts(tops, {}, ())
        if named is not None:
            named.write()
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
                    if self.returns.of(item, n) is None:
                        leaving.setdefault(id(n), []).append(item)

        def together(x, y) -> bool:
            return not self.before(x, y) and not self.before(y, x)

        for item, start_iv, _, order, _ in self.presence_items:
            if (told := self.lens.left_by(item)):
                for h, stays in told:
                    _warn_stays(item, h, stays)
                continue
            if not isinstance(item, Animation) or _at_line(item) or getattr(item, "_keeps_source", bool)():
                continue  # the last reads its object, and leaves it as it is
            now = ("at", self.item_of[id(start_iv)], "start", order)
            its = item if isinstance(item, rewrites) else None  # brings on what it acts on
            for h in item.mobjects:
                rewritten = isinstance(item, rewrites)
                fades = not rewritten and any(x is h for x in of(item, "removes"))
                if not (fades or rewritten or isinstance(item, AnimationBuilder) and item.length[1] > 0):
                    self._unseen(events, of, item, h, now, left)
                    continue
                nodes = self._nodes_at(item, h)
                after = [r for n in nodes for r in left.get(id(n), ()) if self.before(r[0], item)]
                if not after:
                    if fades and nodes and not any(self._ever_shown(events, n, now) for n in nodes):
                        _warn_off(item, h)
                    elif not fades:
                        self._unseen(events, of, item, h, now, left)
                    continue
                states = {id(n): self._shown(events, n, now, its) for n in nodes}
                if not fades and any(states.values()):
                    continue  # a group moved with what is on screen in it
                for rewrite, off, here in reversed(after):
                    try:
                        stays = self._nodes_at(item, here)
                    except WhichOne:  # one of a group that came is back, and what took its place is there
                        break
                    if not any(states.get(id(n)) for n in self._nodes_at(rewrite, off)) \
                            and any(self._shown(events, n, now, its) for n in stays) \
                            and not any(together(x, item) for n in stays for x in leaving.get(id(n), ())):
                        _warn_off(item, off, rewrite, here)
                        break
                else:
                    if fades and not any(self._ever_shown(events, n, now) or id(n) in left for n in nodes):
                        _warn_off(item, h)

    def _unseen(self, events: dict, of, item: Animation, h, now: tuple, left: dict) -> None:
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
            elif not self.before(ev.item, item):
                if not self.before(item, ev.item):
                    return  # it goes as this begins
            elif gone is None or self.before(gone, ev.item):
                gone = ev.item
        if not edges:  # what another object will take the form of
            comes = next((r[0] for n in nodes for r in left.get(id(n), ()) if not self.before(r[0], item)), None)
        if edges or comes is not None:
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

    def _shown(self, events: dict, node: Node, now: tuple, but: Item | None = None) -> bool:
        """Whether `node`, or one it holds or is held by, is on screen at `now`, by what others than `but` do. One
        whose order is not known is."""
        for x in self._near(node):
            on, latest = id(x) in self.present, None
            for ev in events[id(x)].events if id(x) in events else ():
                if ev.item is but:
                    continue
                e = ("in" if ev.value else "out", self.item_of[id(ev.interval)], ev.which, ev.order)
                first = self._instant_order(e, now)
                if first == 0 and ev.value:
                    return True
                if first < 0 and (latest is None or self._instant_order(latest, e) <= 0):
                    latest, on = e, bool(ev.value)
            if on:
                return True
        return False

    def _keep_ends(self) -> None:
        """What a change of shape goes from or to (`Transform(x, b)`'s `b`) joins the scene, off, where nothing puts it
        there: the build takes its outline as it stands when the change begins. A source that an item acts on is left
        out, so that `never_on_screen` names it; a target is seen as what changes into it."""
        if "shapes" not in self.__dict__:
            return
        acted, into = set(), self.shapes.targets()
        for n, _ in self.touched.values():
            while n.parent is not None:
                n = n.parent
            acted.add(id(n))
        keys, apart = {x.key for x in self.core.root.children}, set()  # what a key names among the scene's own stays that
        for end in self.shapes.ends():
            n = end
            while n.parent is not None and n.parent is not self.core.root and id(n.parent) not in apart:
                n = n.parent
            if n.parent is None and n is not self.core.root and n.type_name != "Scene" \
                    and (id(n) not in acted or id(end) in into):
                if n.key is not None and n.key in keys:
                    self.core.root.add(own := Group(type_name="End"))
                    apart.add(id(own))
                    own.add(n)
                else:
                    self.core.root.add(n)
                    keys.add(n.key)
                n.visible = 0.0
                self.__dict__.setdefault("_kept_off", set()).add(id(n))
            if id(n) in self.__dict__.get("_kept_off", ()):
                self.__dict__.setdefault("_following", []).append((end, n))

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
        (xk, x, xe, xo), (yk, y, ye, yo) = e, f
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
        left, right = self._phase(iv, xe, xk != "out"), self._phase(jv, ye, yk != "out")
        left, right = ((left > 0, xo), (right > 0, yo)) if as_written else ((left, xo), (right, yo))
        return (left > right) - (left < right)

    def _phase(self, iv, edge: str, comes: bool = False) -> int:
        """Visibility and placement see one cut: releases, instant edits, starts, and of those what leaves as another
        takes its place before what comes on: an object may leave its place and come into it again at once."""
        if self._takes_no_frame(iv):
            return 1
        return 0 if edge == "end" else 2 + comes

    def _takes_no_frame(self, iv) -> bool:
        """Whether `iv` starts and ends on one frame, by its length or by the solve: what it says at its start is over
        at its end."""
        if id(iv) in self.instant_ivs:
            return True
        frames = None if self.__dict__.get("_solved") is None else self._interval_frames(iv, self._solved)
        return id(iv) in self.brief if frames is None else frames[0] == frames[1]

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

    @cached_property
    def _changes_in_time(self) -> InTime:
        return InTime(lambda e, f: self._instant_order(e, f) < 0)

    def _verdict_at(self, present: bool, changes: list, c: tuple) -> bool:
        """`_on_screen`'s verdict for one introduction `c` that is not among `changes`,
        weighed against every change once: whether the latest changes the tree proves
        before it are introductions (with none, `present`) and no removal is left
        unordered against it."""
        order = self._instant_order
        latest: list = []
        if self.__dict__.get("_solved") and (n := self._changes_in_time.count(changes, lambda e: order(e, c) < 0)) is not None:
            for e in islice(changes, n, None):
                if (r := order(e, c)) > 0:
                    break
                if r == 0 and e[0] == "out":
                    return False
            return changes[n - 1][0] == "in" if n else present
        for e in changes:
            r = order(e, c)
            if r == 0 and e[0] == "out":
                return False
            if r < 0 and not any(order(e, m) < 0 for m in latest):
                latest = [m for m in latest if order(m, e) >= 0] + [e]
        return all(e[0] == "in" for e in latest) if latest else present

    def placement_ranks(self, placements: list[_Placement], changes: dict | None = None, z: list = (),
                        fronts: list = (), named: NamedOrder | None = None) -> None:
        """Which of the scene's own objects lies over which, through the film: one walk in time over what
        comes, leaves, takes another's place or is moved. `changes`: each node's comings and goings
        (`(kind, item, edge, order)`); `z`: `(edge, node, value)` for each change of `z_index`;
        `fronts`: `(edge, object, its nodes, whether)` for each change of the foreground (`Item._said`).

        What comes on lies on top. What takes another's place lies directly above it, with its `z_index`
        if it has said none of its own, and counts as it for whatever lay under it. What comes back lies
        directly under the lowest of what lay over it when it left and is there, and on top where none of
        that is. What lies beside another by name (`named`) lies over and under others where that one does.
        An order between two of these that the tree does not prove is the solve's (`_in_time`)."""
        placements.sort(key=lambda p: p.order)
        nodes = {id(p.node): p.node for p in placements}
        written = list({id(p.node): None for p in placements})  # whose ranks are written, in the script's order
        listed = self.foreground()
        if not listed and not any(on for *_, on in fronts):
            fronts = ()
        fg = set().union(*(ids for _, ids in listed))
        stack = self._as_said([p for p in placements if p.edge is None])
        writes: dict[int, list[_Placement]] = {}
        for p in stack:
            p.front = id(p.node) in fg
            writes[id(p.node)] = [p]
        places: dict[int, list] = {}
        for p in placements:
            places.setdefault(id(p.node), []).append(p)
        # Where the script sent what is still to come on, before the film: it holds until it comes, or something
        # else is said of it.
        sent = {nid: "back" if said[1] == "back" else "top" for nid, (p, *_) in places.items()
                if p.edge is not None and nid not in writes and (said := _order_said(p.node))}
        events = [(p.edge, p, None) for p in placements if p.edge is not None]
        events += [(e, "front", x) for e, *x in fronts]
        events += [(e, "z", (n, v)) for e, n, v in z]
        events += named.events if named is not None else ()
        # what comes on by itself, having a place already or been told one
        again = {nid for nid, seq in places.items() if nid in sent or any(p.move is not None for p in seq)
                 or len(seq) > 1 and any(p.source is None and p.edge is not None for p in seq)}
        events += [(p.until, "own z", p.node) for p in placements if p.until is not None]
        if again or fronts or named is not None or any(p.family or p.piece is not None for p in placements):
            for nid, of in (changes or {}).items():
                events += [(_Event(0.0, self.intervals[id(item)], edge, item, order), kind, nid)
                           for kind, item, edge, order in of]
        here = {id(p.node) for p in stack}
        stands = {}  # node id -> the ids of what it counts as: itself, and what it took the place of
        over: dict[int, frozenset] = {}  # node id -> what lay over it when it left; `here` itself, all there is
        ceded: set = set()  # the ids of what gave its place to another
        zs = {}  # node id -> its z_index now, a number or what it follows
        flat: dict[int, bool] = {}  # node id -> whether it is drawn in the picture's order (`is_flat`)
        z_given: set = set()  # what has been given a z_index by now
        inherited: list = []  # the changes of `z_index` that come with another's place
        last: dict[_Placement, _Placement] = {}  # a placement -> the latest that took its place

        def z_of(n):
            n = object_of(n)  # a shadow has its object's
            return zs[id(n)] if id(n) in zs else n.base("z_index")

        def level(p) -> tuple:
            v = z_of(p.owner or p.node)
            return None if isinstance(v, Expr) else float(v), p.front

        def drawn(nid: int) -> _Placement | None:
            """The place in which `nid` is drawn now: its own, or that of what it lies beside by name."""
            nid = nid if named is None else named.top(nid)
            return writes[nid][-1] if nid in writes else None

        def by_name(n: Node) -> bool:
            return named is not None and named.places(n)

        def settle(edge) -> None:
            if named is None:
                return
            at = {q: k for k, q in enumerate(stack)}

            def lies(n: Node) -> tuple:
                p = writes[id(n)][-1] if id(n) in writes else None
                return (z_of(n), None) if p is None else (z_of(p.owner or n), (p.front, at[p]))

            named.settle(edge, here, lies)

        def above(nid: int) -> frozenset:
            """What lies over `nid`, there now."""
            seq = writes.get(nid)
            if seq is None:
                return frozenset()
            p, out = seq[-1], set()
            (mine, front), at = level(p), {}
            flat.setdefault(nid, is_flat(nodes[nid]))
            for q in stack:
                at[q] = len(at)
            for other in here:
                q = drawn(other) if other in writes else None
                if q is None or q is p or other == nid:  # which may lie beside something above its own place
                    continue
                if other not in flat:
                    flat[other] = is_flat(nodes[other])
                if flat[nid] and not flat[other]:
                    continue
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

        def has_own(n: Node) -> bool:
            return getattr(n, "_z_said", False) or id(n) in z_given or isinstance(
                n.base("z_index"), Expr) or n.base("z_index") != 0

        def takes_z(p: _Placement, source: _Placement, z, edge: _Event) -> None:
            """What comes in `source`'s place has its `z_index`; where it has said one of its own, only for as long as it
            turns into itself (`p.until`)."""
            n = p.node
            if n.casts is None and source.owner is None and (p.until is not None or not has_own(n)):
                inherits(n, z, edge)

        def inherits(n: Node, v, edge: _Event) -> None:
            said, own = has_own(n), z_of(n)
            if v is not own and (isinstance(v, Expr) or v != own):
                zs[id(n)] = v
                inherited.append((edge, n, v))
                if said:
                    lent_z[id(n)] = own

        def in_their_order(its: list) -> None:
            """What came at once out of several objects, each piece over the one it comes out of, lies in its own order where those
            lay in theirs and nothing else lies among them."""
            if any(p.owner is not None or by_name(p.node) for p in its):
                return
            at, of = sorted(map(stack.index, its)), {id(p.source): p.piece for p in its}
            lay = [of[id(q.node)] for q in stack if id(q.node) in of and writes[id(q.node)][-1] is q]
            if lay == sorted(lay) and all(q in its or id(q.node) in of or id(q.node) not in here or writes[id(q.node)][-1] is not q for q in stack[at[0]:at[-1]]):
                for k, p in zip(at, its, strict=True):
                    stack[k] = p

        lent_z: dict = {}  # node id -> its own z_index, while it has another's
        batch = None  # the last move to the back: its item's others go above it
        settle(None)
        for group in self._in_time(events):
            group = first_what_gives_way(group, self)
            leaving: dict = {}  # what leaves together, as each finds the others: all that ends, else one item's
            for e, kind, nid in group:
                if kind == "out":
                    leaving.setdefault(None if self._ends(e) else id(e.item), []).append(nid)
            takes = [p for _, p, _ in group if isinstance(p, _Placement) and p.source is not None and p.move is None]
            both = {id(p.node) for p in takes} & {k for p in takes for k in (id(p.source), *p.family)} if len(takes) > 1 else ()
            def finds(k: int) -> tuple:
                """The place of the node with the id `k`, its `z_index`, the names by which it is in front, and what it counts as."""
                return writes[k][-1], z_of(writes[k][-1].node), [x for x, its in listed if k in its], stands.get(k, {k})

            stood = {k: finds(k) for k in both if k in writes}  # of what takes a place while another takes its own
            if stood:
                over.update({nid: above(nid) for its in leaving.values() for nid in its if nid in here and nid in again})
                leaving.clear()

            def found(k: int, p: _Placement) -> tuple | None:
                """What `p`, which takes the place of the node with the id `k`, finds of that (`finds`). What another gave the
                node at this moment comes with that one."""
                if k in stood and not any(self._before(q.edge.item, p.edge.item) for q in takes if id(q.node) == k):
                    return stood[k]
                return finds(k) if k in writes else None

            def leave(which) -> None:
                over.update({nid: above(nid) for nid in leaving.pop(which, ()) if nid in here and nid in again})

            leave(None)
            for edge, what, arg in group:
                if what == "out":
                    leave(id(edge.item))
                    here.discard(arg)
                elif what == "in":
                    here.add(arg)
                elif what == "z":
                    zs[id(arg[0])] = arg[1]
                    lent_z.pop(id(arg[0]), None)
                    z_given.add(id(arg[0]))
                elif what == "own z":
                    if named is not None:
                        named.itself(arg)
                    if id(arg) in lent_z:
                        zs[id(arg)] = lent_z.pop(id(arg))
                        inherited.append((edge, arg, zs[id(arg)]))
                elif what == "front":
                    h, ns, on = arg
                    ids = {id(n) for n in ns}
                    if on is None:  # what is listed by itself stays
                        ids -= set().union(*(its for x, its in ((x, its - ceded) for x, its in listed) if its < ids or (
                            its == ids and x is not h and h.node is None and (
                                x.node is not None or any(x is m for m in h.get_family())))))
                    listed = [(x, left) for x, its in listed if (left := its - ids)] + ([(h, ids)] if on else [])
                    fg, ceded = (fg | ids, ceded - ids) if on else (fg - ids, ceded)
                    for n in ns:
                        if id(n) in ids and id(n) in writes and writes[id(n)][-1].front != bool(on):
                            p = _Placement(n, edge, n)
                            p.owner, p.front = writes[id(n)][-1].owner, bool(on)
                            placements.append(p)
                            put(p)
                        if on:  # one that is away comes on at the front
                            over.pop(id(n), None)
                            sent.pop(id(n), None)
                elif isinstance(what, str):
                    if what == "takes":  # each piece of what several things become has the `z_index` of the one it was
                        for a, b in pairs_of(arg[0], arg[1]):
                            if by_name(a) and arg[2] and not has_own(b):
                                inherits(b, z_of(a), edge)
                    named.happens(edge, what, arg)
                else:
                    p, n = what, what.node
                    if id(n) in ceded or p.source is not None and id(n) in stood:  # back, and another has its place there
                        listed, fg = [(x, its - {id(n)}) for x, its in listed], fg - {id(n)}
                    ceded.discard(id(n))
                    if (how := sent.pop(id(n), None)) is not None and p.source is None and p.move is None:
                        p.move = how
                    if p.family:
                        its = [found(k, p)[0] for k in p.family if k in writes and (
                            k in here or any(kind == "out" and x == k for _, kind, x in group))]
                        if not p.over:  # the first of them that has a place of its own, where it is not by name
                            its = [q for q in its if not by_name(q.node)]
                            if its and by_name(p.source):
                                p.source = its[0].node
                        elif its:  # over the highest of them
                            if any(by_name(q.node) for q in its):  # or, where these lie by name, over its own
                                own = [writes[id(a)][-1] for a, b in pairs_of(edge.item, edge.which) if b is n and id(a) in writes]
                                its = own or [q for q in its if not by_name(q.node)] or its
                            p.source = max(its, key=lambda q: (level(q)[0] or 0., stack.index(q))).node
                    elif p.until is not None and by_name(p.source) and not p.inner:
                        p.source = named.stood(edge.item, p.source, n)
                    prior, its_z, names, counts = p.source is not None and found(id(p.source), p) or (None, None, (), ())
                    p.owner = None if prior is None else prior.owner
                    if p.owner is None and p.inner:
                        p.owner = p.source
                    p.front = id(n) in fg or bool(names) or prior is not None and prior.front
                    if p.move == "back":
                        k = 0 if batch is None or batch.edge.order != edge.order else stack.index(batch) + 1
                        batch = p
                        put(p, k)
                    elif isinstance(p.move, tuple):
                        by = [stack.index(tail(writes[id(t)][-1])) for t in p.move[1] if id(t) in here and id(t) in writes]
                        put(p, stack.index(seq[-1]) + 1 if not by and (seq := writes.get(id(n), ())) else None if not by
                            else min(by) if p.move[0] == "under" else max(by) + 1)
                    elif prior is not None and p.move is None:
                        stands[id(n)] = counts | {id(n)}
                        if p.owner is None and names:  # else it is in front as what draws it is
                            listed = [(x, its | {id(n)} if any(x is y for y in names) else its) for x, its in listed]
                            fg |= {id(n)}
                        if not (id(p.source) in stood and writes[id(p.source)][-1] is not prior):  # which has another by now
                            ceded.add(id(p.source))
                        put(p, stack.index(tail(prior)) + 1)
                        last[prior] = p
                        if not p.inner:
                            takes_z(p, prior, its_z, edge)
                    else:
                        lay = over.get(id(n), ()) if p.move is None and id(n) in writes else ()
                        mine = level(p)
                        under = [drawn(y) for y in here if y != id(n) and y in writes
                                 and not stands.get(y, {y}).isdisjoint(lay)] if lay else []
                        under = [stack.index(q) for q in under if q is not None and q.node is not n and (
                            level(q) == mine or q.front == p.front and None in (level(q)[0], mine[0]))]
                        put(p, 0 if lay is here else min(under, default=None))
                    if p.move is None:
                        here.add(id(n))  # those that come after it in this instant find it there
                    elif id(n) not in here:  # said of one that is away: where it comes on
                        under = p.move[1] if p.move[0] == "under" else ()
                        over[id(n)] = here if p.move == "back" else frozenset(
                            x for t in under for x in stands.get(id(t), {id(t)}))
                    if len(writes[id(n)]) > 1:
                        carried(p)
            pieces: dict = {}
            for edge, p, _ in group:
                if isinstance(p, _Placement) and p.piece is not None:
                    pieces.setdefault(id(edge.item), []).append(p)
            for its in pieces.values():
                in_their_order(its)
            settle(group[-1][0])

        self._warn_parts([x for x in z if not by_name(x[1])], [(p.node, *level(p)) for p in stack if writes[
            id(p.node)][-1] is p and not by_name(p.node)], by_name)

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

    def _warn_parts(self, z: list, stack: list, by_name) -> None:
        """Says where a part's `z_index` would pass an object outside the one it is drawn with, among whose parts
        alone it counts. `stack`: `(node, its z_index, whether it is in the foreground)` from the back to the
        front, as the film leaves them, less what lies beside another (`by_name`)."""
        import warnings

        at = {id(n): (k, its, front) for k, (n, its, front) in enumerate(stack)}
        said = [(n, n.base("z_index"), n.__dict__.get("_z_site")) for o, _, _ in stack for n in _subtree(o) if n is not o]
        said += [(n, v, _site(e.item)) for e, n, v in z]
        found: dict = {}  # (the line, the whole) -> (how deep the part is in it, the part, its z_index, what it does not pass)
        for n, v, site in said:
            top, deep = n, 0
            while top.parent is not None and top.parent is not self.core.root:
                top, deep = top.parent, deep + 1
            if site is None or top is n or id(top) not in at or by_name(n) or isinstance(v, Expr):
                continue
            k, its, front = at[id(top)]
            passed = None if its is None else next(
                (o for j, (o, w, f) in enumerate(stack) if w is not None and f == front and object_of(o) is not top and (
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
                f"{_name(passed)} still lies {lies} it. To pass that one, say so: `x.set_order("
                f"{'in_front_of' if lies == 'over' else 'behind'}=y)`, x being {_name(n)} and y {_name(passed)}. Or give the "
                f"z_index to the whole: `x.set_z_index({v:g})`, x being the {_name(top)}"),
                PartOrderWarning, *key[0])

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

    def _order_parts(self, tops: list, moves: dict, z: list) -> None:
        """The order of the parts one owner draws, where the script sent some to its front or its back before the film
        (`_order_said`) or at a moment, and where something comes among them: `moves`, by the owner, `(edge, node, how,
        until)`. `how`: "front", "back", or `("over" or "under", a part)`. What takes a part's place has its `z_index` too,
        and one that has said its own has that again from `until` on. `z`: the changes of that, `(edge, node, value)`."""
        said = {id(n.parent): n.parent for top in {id(n): n for n in tops}.values() for n in _subtree(top)
                if n is not top and _order_said(n) and not hasattr(n.parent, SEAT)}
        for owner in {**said, **{k: _among(m[0][1]).parent for k, m in moves.items()}}.values():
            its = [(e, _among(n), how, until) for e, n, how, until in moves.get(id(owner), [])]
            if any(isinstance(how, tuple) or hasattr(n, SEAT) for _, n, how, _ in its):
                self._part_z(owner, its, z)
            timed = self._in_time(its)
            base = self._as_said(sorted(owner.children, key=lambda n: n.base("paint_rank")))
            if not any(isinstance(how, str) for _, _, how, _ in its) and all(a is b for a, b in zip(base, owner.children)):
                continue  # each lies where it was put as it was given its seat
            stack, turn = [(n, None) for n in base], {}
            now = {id(n): x for x in stack for n in x[:1]}  # where each lies by now
            for group in timed:
                back, order = 0, None
                for e, n, how, _ in group:
                    turn[id(e), id(n)] = len(turn)
                    at = len(stack)
                    if how == "back":
                        at = back = back + 1 if e.order == order else 0
                        order = e.order
                    elif how != "front":
                        lies = now[id(_among(how[1], owner))]
                        at = next(k for k, x in enumerate(stack) if x is lies) + (how[0] == "over")
                    now[id(n)] = x = n, e
                    stack.insert(at, x)
            for n in base:
                steps = sorted(((e, float(k)) for k, (m, e) in enumerate(stack) if m is n and e is not None),
                               key=lambda x: turn[id(x[0]), id(n)])
                self.write_ranks(n, float(next(k for k, (m, e) in enumerate(stack) if m is n and e is None)), steps)

    def _part_z(self, owner: Node, moves: list, z: list) -> None:
        """The `z_index` of each seat of `owner` through the film: that of what it holds, or of what that takes the place
        of."""
        kids = {id(n) for n in owner.children}
        own = {id(n): n.children[0].base("z_index") if hasattr(n, SEAT) else n.base("z_index") for n in owner.children}
        given = {id(n) for n in owner.children if isinstance(own[id(n)], Expr) or own[id(n)] != 0 or getattr(
            n.children[0] if hasattr(n, SEAT) else n, "_z_said", False)}
        events = [(e, "z", (n, v)) for e, x, v in z if id(n := _among(x)) in kids and (n is x or n is x.parent)]
        events += [(e, "takes", (n, _among(how[1], owner), until)) for e, n, how, until in moves if isinstance(how, tuple) and how[0] == "over"]
        events += [(until, "own z", (n,)) for *_, n, _, until in moves if until is not None]
        now, steps = dict(own), {id(n): [] for n in owner.children if hasattr(n, SEAT)}
        for e, what, (n, *more) in (x for group in self._in_time(events) for x in group):
            if what == "takes":
                source, until = more
                if id(n) in given and until is None:
                    continue
                v = now[id(source)]
                if id(n) not in given:
                    own[id(n)] = v
            elif what == "z":
                v = own[id(n)] = more[0]
                given.add(id(n))
            else:
                v = own[id(n)]
            now[id(n)] = v
            if id(n) in steps:
                steps[id(n)].append((e, n, v))
        for n in owner.children:
            if hasattr(n, SEAT):
                n.z_index = n.children[0].base("z_index")
                if any(v is not n.base("z_index") and (isinstance(v, Expr) or v != n.base("z_index")) for *_, v in steps[id(n)]):
                    self._write_said(n, "z_index", steps[id(n)])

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
        value = X.lift(_authored_visible(n) if prop == "visible" else n.base(prop))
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

        # at one edge of one item; a placement is 2
        first = {"out": 0, "own z": 0, "z": 1, "front": 1, "beside": 1, "joins": 1, "part": 1, "stands": 1, "in": 3, "takes": 4}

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
        """Whether two ends, or two of what is no end, are at one time: of ends, neither before the other."""
        x, y = self.item_of[id(a.interval)], self.item_of[id(b.interval)]
        if x is y or self._ends(a) != self._ends(b):
            return x is y and a.which == b.which
        if self._ends(a) and (self._before(x, y) or self._before(y, x)):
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
        if prop == "paint_rank" and (n.KIND in _NOT_PAINTED or getattr(n, "space", None) is not None):  # a set beside the scene is no picture in it
            return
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
            step = self._step_at(ev, 0, "placement")
            if prop == "choice":  # asked for by what reads the object at one instant (`mapped._Before`)
                self.item_of[id(step)] = item
                if (at := self._solved_pair(ev.interval, ev.interval)) is not None:
                    f = at[0][ev.which == "end"]
                    self.__dict__.setdefault("_span_frames", {})[id(step)] = f, f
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
        frames the tree proves."""
        from . import solve

        keys = {}
        for ev in evs:
            keys.setdefault(self.canonical(ev), ev)
        if len(keys) < 2:
            return {}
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
        frames = self._rank_frames(evs)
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
            # an introduction where the node is also removed holds its own frame: a removal
            # at that instant (a step) comes before it, one at the next frame after it, and
            # two introductions at different frames never share one
            length = T.Flicks(f) if ev.span and removed and ev.value == 1.0 else 0
            step = self._step_at(ev, length, "presence")
            node.tween(prop, start=v(ev.value), to=v(ev.value), during=step, site=ev.item.site)
            # the item each step is at, which the freeze's motion check orders (`_moves_during`)
            self.__dict__.setdefault("_presence_writers", {}).setdefault((id(node), prop), []).append(ev.item)
            kept.append((ev, step))
        self.current = None
        return kept

    def _step_at(self, ev: _Event, length, label: str) -> T.Interval:
        """An interval of `length` from the edge `ev` is at, for a clip of presence or paint order: one for each
        clip, or for the frame alone (`oneframe.py`) one for all that begin there."""
        site, steps = ev.item.site, None if self.only is None else self.__dict__.setdefault("_steps", {})
        key = id(ev.interval), ev.which, int(length)
        if steps is not None and key in steps:
            return steps[key]
        step = self.core.beat(length, label=label, site=site)
        point = ev.interval.start if ev.which == "start" else ev.interval.end
        self.core.constrain(point, step.start, lo=0, hi=0, label=label, site=site)
        if steps is not None:
            steps[key] = step
        return step

    def _presence_rank(self, ev: _Event, at: list) -> tuple:
        """Where `ev` comes among the writes `at` that one instant merges (the last one
        holds): endings, instant edits in timeline order, then starts. A group's cleanup of a member
        (Manim's `clean_up_from_scene` when the play ends, `end_iv` not the member's own)
        follows every introduction and finish there of the members of the group it cleans."""
        group = self.item_of.get(id(ev.interval)) if ev.which == "end" else None
        if group is not None and group is not ev.item and self.intervals.get(id(ev.item)) is not ev.interval:
            inside = [x.order for x in at if x is not ev and self._takes_no_frame(x.interval)
                      and (x.item is group or self._holds(group, x.item))]
            if inside:
                return (1, max(inside), 1, ev.order)
        return (self._phase(ev.interval, ev.which, bool(ev.value)), ev.order, 0, 0)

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
        named = self.__dict__.get("_canonicals")  # presence's own, once every interval is made: nodes share edges
        key = id(ev.interval), ev.which
        if named is not None and key in named:
            return named[key]
        k = self._canonical(ev)
        while k in alias:
            k = alias[k]
        if named is not None:
            named[key] = k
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

    def foreground(self) -> list:
        """Each object the scene's foreground lists with the ids of its nodes, which lie above their z_index peers."""
        from palladion.mobject.handle import family_nodes

        out = []
        for h in self.s._foreground:
            out.append((h, set()))
            for n in family_nodes([h], "Scene.add_foreground_mobjects"):
                while n.parent is not None and n.parent is not self.core.root:
                    n = n.parent
                out[-1][1].add(id(n))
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
                        f"{what} acts on {_which(node)}, which another scene added: a node is drawn by the one scene "
                        "whose tree holds it, so this scene cannot put it on screen. Act on a copy made for this "
                        f"scene: {_on_a_copy(item, node, self._play_holding(item))}", *_site(item))
                held = "" if top is node else f", held by {_which(top)}, which is what to put on screen"
                if what == "AnimationBuilder":  # an `.animate` chain: named as the author wrote it
                    chain, name = _chain(item)
                    raise NeverOnScreen(
                        "MANIM_FORM_UNSUPPORTED",
                        f"`{chain}` acts on {_which(node)}{held}, which is never on screen: an animation does not put "
                        f"its object there by itself. Put it there in the same play, `scene.play(Add({name}), "
                        f"{chain})`, or show it before with a FadeIn", *_site(item))
                raise NeverOnScreen(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what} acts on {_which(node)}{held}, which is never on screen. "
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
        it: a tracker has no geometry and no presence, and a read names a node of the scene. A
        shader that a surface is made of is one.
        Then keeps every other node the scene reads that nothing puts on it, off
        (`_keep_read_node`)."""
        from palladion.core import Inside, Shader, Tracker, bakes
        from palladion.core.fields import SampledField

        view = self.s.__dict__.get("_view")  # the camera's group, put in only at the end (`view.py`)
        # its values (a followed centre); its clips are the camera's changes, already among extra_exprs
        mine = [] if view is None else _stated_exprs(view)
        fields = [t for t in _bring_tables(self.core.root, self.extra_exprs + mine)[1] if isinstance(t, SampledField)]
        from palladion.theme.tokens import Writing

        tokens = Writing(self.s._tokens)
        if self.only is not None:  # those of what the frame reaches (`oneframe.py`)
            changed = [n for ns in tokens.trackers().values() for n in ns]
            stack = [r.node for r in self.only.reads(changed)] + changed + _materials(self.only.reached.nodes.values())
        else:
            reads = _reads_in_scene(self.core.root, self.extra_exprs + mine)
            stack = [r.node for r in reads] + [n for n, _ in self.touched.values()] + _materials(_subtree(self.core.root))
        stack += [m for f in fields for m in (*f.makers(), *f.follows)] + bakes.goes_by(self.core.root)
        seen, others, trackers = set(), [], []
        pane = self.s.__dict__.get("_glass")  # the frame in a value (`mobject/world.py`): a node of no tree
        while stack:
            n = stack.pop()
            if hasattr(n, "swatch") and (n := tokens.own(n)) is None:  # a number all along, written as that
                continue
            if id(n) in seen:
                continue
            seen.add(id(n))
            if n is pane:
                continue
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
                brought, read = _bring_tables(self.core.root, (), top)
                for x in (top, *brought):
                    stack.extend(r.node for r in _reads_in_scene(x, ()))
                stack.extend(m for f in read if isinstance(f, SampledField) for m in (*f.makers(), *f.follows))
                if isinstance(top, (Shader, SampledField, Inside)):
                    stack.extend((*top.makers(), *getattr(top, "follows", ())))
        from palladion.animation.updaters import refuse_idle

        refuse_idle(self, [*trackers, *others])
        kept: set[int] = set()
        for n in others:
            self._keep_read_node(n, view, kept)
        self._check_following_kept()

    def _check_following_kept(self) -> None:
        """Refuses each tree kept off for a change of shape or a read of it (`_following`) whose family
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
        for n, top in pending:
            self._refuse_following(n, top, scene)
            self._refuse_laid_out(n, top, poses)

    def _refuse_laid_out(self, n: Node, top: Node, poses) -> None:
        """Refuses keeping `top` off (for `n`, read or an end of a change of shape) where a layout of its
        own family varies (`_own_layout`): Manim never lays out again an object it never added,
        so `n` stands where its layout put it when made, and kept here the build would move it.
        At the reader's line (`_reader_site`; an end's, at its own), naming that layout
        made fixed where its node is made."""
        own = _own_layout(top, poses)
        if own is None:
            return
        x, why, fix = own
        verb = self._taken(n)
        site = self._reader_site(top, n) if verb == "reads" else n.site
        held = "" if x is n else f", which {_which(x)} lays out"
        raise ReadRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"this scene {verb} {_which(n)}, which nothing puts on screen{held}, and the layout of {_which(x)} varies "
            f"({why}): Manim never lays out again an object it never added, so {_which(n)} stands where that layout "
            f"put it when made, and kept off here it would move. Fix that layout where {_which(x)} is made, at "
            f"{x.site[0]}:{x.site[1]}, which every read of it then takes: {fix}", *site[:2])

    def _taken(self, n: Node) -> str:
        """What the scene does with `n`, which it only keeps."""
        ends = self.shapes.taken() if "shapes" in self.__dict__ else {}
        return {"source": "morphs from", "target": "morphs into"}.get(ends.get(id(n)), "reads")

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
            # kept for a change of shape (`_keep_ends`): read too
            self.__dict__.setdefault("_following", []).append((n, outer))
            return
        if top is self.core.root or top is view or id(top) in kept:
            return
        name = _which(n)
        if top.parent is None and top.type_name == "Scene":
            raise ReadRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"this scene reads {name}, which another scene added: a node is drawn and read by the one scene "
                "whose tree holds it. Read a copy made for this scene in its place: make `mob_copy = mob.copy()` "
                f"before the timeline and read `mob_copy` (mob being {name})", *n.site[:2])
        # Keeping geometry off stage does not hand its figure over or bring the rig's inputs.
        if any(isinstance(x, rigs.Rig) and "_figure" in vars(x) for x in _subtree(top)):
            raise ReadRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"this scene reads {name} of a figure it never added. To read its solved frame, add the figure "
                "to the scene (`scene.add(figure)`); hide it if only its motion should show", *n.site[:2])
        self.__dict__.setdefault("_following", []).append((n, top))
        kept.add(id(top))
        self.core.root.add(top)
        top.visible = 0.0

    def _refuse_following(self, n: Node, top: Node, scene: dict) -> None:
        """Refuses keeping `top` off (for `n`, read or an end of a change of shape) where a value of its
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
            other = _which(leaf.owner.node)
            direct = leaf.owner.channel != "property" and any(_laid_out(x, scene) for x in _scope(leaf.owner.node))
            what = f"{other}, which {'' if direct else 'follows what '}a layout places and may move"
            form = (f"`mob.move_to((x, y, 0))` in place of the call that places it by other (`mob.always.f(other, "
                    f"...)`, or one reading `other.live`), x and y the point it should stand at (mob being "
                    f"{_which(holder)}, other being {other})")
        elif leaf.op == Op.Read:
            other = _which(leaf.owner.node)
            what = f"{other}, which changes"
            form = (f"`mob.f(...)` in place of `mob.always.f(...)`, and `other` in place of `other.live` (mob being "
                    f"{_which(holder)}, other being {other})")
        else:
            what = "time"
            form = "a number in place of the expression"
        verb = self._taken(n)
        if verb == "morphs into":
            form += ". Or write ReplacementTransform there, after which it is on the screen itself and follows on"
        raise ReadRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"this scene {verb} {_which(n)}, which nothing puts on screen, and {_which(holder)} holds a value that "
            f"follows {what}: Manim never updates an object it never added, so it keeps the values its own lines "
            "gave it, and kept off here it would move. If it is to move, add it, `scene.add(...)`, transparent where it isn't to be "
            "seen (`.set_opacity(0)`). If it is to stand: Write those values as numbers where "
            f"{_which(holder)} is made or placed, which every morph from it and read of it then takes: {form}",
            *n.site[:2])


def _own_presence(g: AnimationGroup, base=AnimationGroup) -> frozenset:
    """The presence methods a group (of class `base`) overrides: what it adds beyond its members'."""
    return frozenset(k for k in ("introduces", "introduces_at_end", "removes", "replaces", "places",
                                 "places_at_end")
                     if getattr(type(g), k) is not getattr(base, k))


def _among(n: Node, owner: Node | None = None) -> Node:
    """The part of its owner by which `n` lies where it does among the others: the seat of what came into it later; with
    `owner`, the one of that node's own that holds `n`."""
    if owner is None:
        return n.parent if hasattr(n.parent, SEAT) else n
    while n.parent is not owner:
        n = n.parent
    return n


def _by_node(steps: list) -> list:
    """`(edge, node, value)` steps as `(node, its steps)`, in the order the nodes are first named."""
    out: dict = {}
    for x in steps:
        out.setdefault(id(x[1]), (x[1], []))[1].append(x)
    return list(out.values())


def _order_said(node) -> tuple | None:
    """What `Mobject.set_order` said of `node`, or of the object it is a shadow of, before the film: `(when in the
    script, "front" or "back", its place among what was sent there with it)`."""
    return object_of(node).__dict__.get("_order_said")


def _authored_visible(node: Node):
    """The `visible` an author gave the node (a number or an expression), unset as 1. The 0 of one that waits is
    presence's."""
    v = node.base("visible")
    from palladion import expr as X

    if node.waits and not isinstance(v, X.Expr):
        return 1.0
    if isinstance(v, X.Expr):
        return v.value if v.op == X.Op.Const else v
    return float(v)


def _above(n: Node) -> list[Node]:
    """`n` and what it is drawn in, outwards."""
    out = []
    while n is not None:
        out.append(n)
        n = n.parent
    return out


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
    if hasattr(node, "swatch"):  # a theme's: what is seen of the object goes over with that (`themed.py`)
        return False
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


def _materials(nodes) -> list:
    """The shaders that surfaces among `nodes` are made of, and what their bodies are inside, that draw things in space and that paths are painted with, the scales
    that colour surfaces, what a camera's roll is found by (`Upright`) and what fields follow over the film."""
    from palladion.core.fields import SampledField

    out = []
    for n in nodes:
        if isinstance(n, Surface):
            out += [n.shader, n.color_scale, n.inside]
        elif isinstance(n, Density):
            out.append(n.shader)
        elif isinstance(n, Camera) and n.upright is not None:
            out += n.upright.nodes()
        elif isinstance(n, SampledField):
            out += n.follows
        out += [u.node for u in (getattr(n, "fill_paint", None), getattr(n, "stroke_paint", None))
                if u is not None and isinstance(u.node, Shader)]
    return [x for x in out if x is not None]


def _reads_in_scene(root: Node, extra) -> list:
    """The read targets of every expression held by the nodes under `root` (their
    authored properties and geometry, and their clips: an updater's step clips read what
    its function reads) and of `extra`."""
    return _read_targets([*extra, *(x for n in _subtree(root) for x in _exprs_of(n))])


def _exprs_of(n: Node) -> list:
    """Every expression that `n` holds: as authored, and in its clips."""
    exprs = _stated_exprs(n)
    for c in n.clips():
        for v in (c.start, c.end, c.rate, *c.expr):
            exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
    return exprs


def _at_line(item) -> bool:
    """Whether `item` is what a line after a play does (`mobject.at_line`), to an object on the stage or not."""
    return item is not None and "_line" in vars(item)


def _stated_exprs(n: Node) -> list:
    """The expressions `n` holds as authored values: its properties' bases, and its
    geometry's (an expression path's points, a vector's components)."""
    return [x for _, es in n.authored_exprs() for x in es] + list(outline_exprs(n)) + [
        x for x in (n.shown_frame, n.own_time) if x is not None] + (list(n.expressions()) if isinstance(n, (row_tables.Table, rigs.Rig)) else [])


def _bring_tables(root: Node, extra, of: Node | None = None) -> tuple[list[Node], list[Node]]:
    """Puts on the scene the tables and the fields that it reads, copies by or draws lines of, and those that they read: they draw nothing.
    `of`: what is read under this node alone. Gives those it put there, and all that are read."""
    if not row_tables.made:
        return [], []
    exprs, tables, brought = list(extra), [], []
    for n in _subtree(root if of is None else of):
        exprs.extend(_exprs_of(n))
        if isinstance(n, (row_tables.Copies, row_tables.Lines, Density)) and n.table is not None:
            tables.append(n.table)
    seen: dict = {}
    while exprs or tables:
        tables.extend(row_tables.tables_in(exprs))
        exprs = []
        while tables:
            t = tables.pop()
            if id(t) in seen:
                continue
            seen[id(t)] = t
            top = t
            while top.parent is not None:
                top = top.parent
            if top is not root:
                if top.type_name == "Scene":
                    raise ReadRefused(
                        "MANIM_FORM_UNSUPPORTED",
                        f"this scene reads {_name(t)}, which is on another scene: a scene reads only its own. Give each scene one, "
                        f"`mine = it.copy()` before the timeline, and read `mine` here", *t.site[:2])
                root.add(top)
                brought.append(top)
            exprs.extend(_exprs_of(t))
    return brought, list(seen.values())


def _read_targets(exprs) -> list:
    """The read targets (`ReadTarget`) of `exprs`, each expression walked once."""
    return reads_in(list(exprs))
