"""The timeline's compile (C3 AD5, AD7; owner V3): the timeline tree to the core's
intervals, constraints, clips, presence steps and paint order, at the hand-over.

It runs inside the core's transaction (`Scene.compiling(also=...)`), writes the wire,
and rolls everything back, so the scene is left as it was and can be emitted again.
The solve stays the build's: nothing here places anything in time.

**Intervals.** A leaf is a beat of its length; `Sequential` and `Parallel` are the
core's groups; a lagged group (`AnimationGroup`, `LaggedStart`, `LaggedStartMap`) is
one leaf, and a `Succession` among its members a `Sequential` placed at the member's
offset, rounded to a frame; a `Succession` is a `Sequential` of its members.

**Anchors.** `.at(point)` is a constraint from the anchor to the item's start,
`.until(point)` one to its end. In a `Sequential` (and in a `Parallel`, and at the
root) a pinned item is preceded by an implicit hold. The hold is a *group's* hold,
which the solve shortens first, so elastic content before it stretches, when the pin
cannot move: its anchor is a time or a cue of a narration placed so, or an item's point
fixed by such pins and fixed lengths, and nothing before the hold in its chain is
placed by an anchor that can move. Otherwise it is a free wait, so the hold pulls on
no anchor: a pin follows the item it names and never changes that item (the solve
trades holds against lengths, and a hold an anchor could shorten would move it).

**Presence** (AD5): per node, from each animation's `introduces`, `introduces_at_end`
and `removes`: a node is on screen from frame 0 if `scene.add` put it there, else from
its first introduction; introducing a collection or an owner introduces its members;
introducing an item of an owner that is not on screen brings the owner on as a frame
only. Each change is a write of `visible`: a removal a step at the remover's end, an
introduction a step at its start (a span over the introducer, where the node is also
removed, so a removal at that instant comes first), events that the tree places at one
instant merged in Manim's order (what ends, then what begins).

**Paint order** (AD5) is the order of first introduction in the tree, always: what
`scene.add` put on screen, in its order, then each node the timeline introduces, at its
first introduction in the tree's order, a morph's target in its source's slot. It never
depends on a pin's value or on solved times; authors change it with `z_index` (which the
engine sorts before slots) and Manim's order methods. Named differences: a node introduced
again keeps its slot (Manim's `add` moves it to the top), and a later member of a
`Succession` inside a group keeps its tree place (Manim sets it up when it becomes
active, above the group's other introductions).
"""

from __future__ import annotations

from dataclasses import dataclass, field
from fractions import Fraction

from palladion.core import FROM_CURRENT, Node
from palladion.core import timing as T

from .animation import Animation, Change, Hold, Item, Parallel, Sequential, TimePoint
from .composition import AnimationGroup, Succession

INT64_MAX = T.INT64_MAX


class _Rollback(BaseException):
    """Raised inside `compiling()` once the wire is written, so the transaction puts the
    scene back as it was."""

    def __init__(self, wire: bytes):
        super().__init__()
        self.wire = wire


def _name(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


@dataclass
class _Place:
    """Where an item sits in the tree: its parent group and its index there."""

    parent: Item | None
    index: int


@dataclass
class _Event:
    """A write of `visible` on a node: `value` at `point` (an interval's start or end,
    `which`), from `item` (whose interval a span would cover), `order` in the timeline."""

    value: float
    interval: object
    which: str
    item: Item
    order: int
    span: bool = False  # an introduction at a start: may be a span over `interval`


@dataclass
class _Presence:
    events: list = field(default_factory=list)


def wire(scene) -> bytes:
    """The scene's wire: the timeline compiled into its core scene, emitted, and rolled back."""
    compiler = Compiler(scene)
    core = scene.core
    try:
        with core.compiling(also=compiler.outside()):
            compiler.compile()
            raise _Rollback(core.to_wire())
    except _Rollback as done:
        return done.wire


class Compiler:
    def __init__(self, scene):
        self.s, self.core = scene, scene.core
        self.root_item = scene.timeline
        if self.root_item is not None and not isinstance(self.root_item, Item):
            raise TypeError(f"scene.timeline is a Sequential, Parallel or animation, not "
                            f"{type(self.root_item).__name__}")
        self.places: dict[int, _Place] = {}
        self.items: list[Item] = []
        if self.root_item is not None:
            self._index(self.root_item, None, 0)
        self.intervals: dict[int, T.Interval] = {}
        self.cues: dict[tuple, T.Cue] = {}
        self.order = 0  # the timeline's order of events, for paint slots
        self.current: Item | None = None

    # -- the nodes the transaction restores --------------------------------------------
    def outside(self) -> list[Node]:
        """Every node the timeline names that is not under the scene's root now: the compile
        may attach and write them, and the transaction puts them back."""
        from palladion.mobject.membership import reachable

        out, seen = [], set()
        handles = [m for it in self.items for m in it._handles()]
        for h in reachable(handles):
            n = getattr(h, "node", None)
            while n is not None and n.parent is not None:
                n = n.parent
            if n is not None and n is not self.core.root and id(n) not in seen:
                seen.add(id(n))
                out.append(n)
        return out

    def _index(self, item: Item, parent: Item | None, index: int) -> None:
        if id(item) in self.places:
            raise ValueError(f"a {type(item).__name__} appears twice in the timeline")
        self.places[id(item)] = _Place(parent, index)
        self.items.append(item)
        for k, c in enumerate(getattr(item, "items", ())):
            self._index(c, item, k)
        if isinstance(item, AnimationGroup):
            for k, c in enumerate(item.animations):
                if (c._at is not None or c._until is not None) and not isinstance(item, Succession):
                    raise ValueError(f"{type(c).__name__} is a member of a {type(item).__name__}, which places it by "
                                     "its lag inside one interval: anchor the group, or write the members in a "
                                     "Sequential or Parallel to anchor them")
                self._index(c, item, k)

    # -- the compile ---------------------------------------------------------------------
    def compile(self) -> None:
        root = self.root_item
        self.touched: dict[int, tuple] = {}  # node id -> (node, the animation that writes it)
        self.turners: dict[int, list] = {}  # node id -> the animations that turn it
        self.stretchers: dict[int, list] = {}  # node id -> (node, animation) that stretch it unevenly
        self.extra_exprs: list = []  # expressions of the clips written, for the trackers they read
        if root is None:  # a still scene: what it reads must still be on it
            self.trackers()
            return
        self.present = self._present_now()
        self.leaves: list = []  # (animation, interval) whose emit writes its clips
        self.remapped: list = []  # a Succession's members under a rate function other than linear
        self.item_of: dict[int, Item] = {}  # core interval id -> the item it is
        iv = self.item(root)
        if root._at is not None:
            iv = self.at(root, self.core.seq(self.hold(root), iv, label="hold", site=root.site))
        self.core.timeline = iv
        self.pins()
        self.emit_leaves()
        self._check_stretches()
        self.presence_items: list = []
        self.presence_trackers: list = []
        self._walk_presence(root, None)
        self.presence()
        self.never_on_screen()
        self.trackers()

    def _walk_presence(self, item: Item, cleanup) -> None:
        """Each item's presence in the timeline's order: (item, interval its introductions
        start, interval its removals and end introductions end, the two orders). A lagged
        group's members appear at its start and leave at its end, and a Succession's
        members begin at their own starts and are cleaned up at its end (or at the end of
        the outermost group that holds it), as Manim's `_setup_scene` and
        `clean_up_from_scene` run."""
        from palladion.narration.narration import Narration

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
            return
        if isinstance(item, AnimationGroup) and item._successions():
            self._group_presence(item, iv, cleanup or iv)
            return
        self._presence_of(item, iv, cleanup or iv)

    def _group_presence(self, g: AnimationGroup, iv, end_iv) -> None:
        """A lagged group's members begin with it (nested groups' too); a Succession among
        them makes its own intervals."""
        for a in g.animations:
            if isinstance(a, Succession):
                self._walk_presence(a, end_iv)
            elif isinstance(a, AnimationGroup) and a._successions():
                self._group_presence(a, iv, end_iv)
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

    @staticmethod
    def at(item: Item, made):
        made.site = item.site
        return made

    # -- intervals -----------------------------------------------------------------------
    def item(self, item: Item) -> T.Interval:
        from palladion.narration.narration import Narration

        site = item.site
        if isinstance(item, Sequential):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                if c._at is not None:
                    parts.append(self.hold(c))
                parts.append(ivc)
            iv = self.core.seq(*parts, label="Sequential", site=site)
        elif isinstance(item, Parallel):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                parts.append(self.core.seq(self.hold(c), ivc, label="hold", site=c.site) if c._at is not None
                             else ivc)
            iv = self.core.par(*parts, label="Parallel", site=site)
        elif isinstance(item, Narration):
            iv = self.narration(item)
        elif isinstance(item, Succession):
            iv = self.succession(item)
        elif isinstance(item, AnimationGroup) and item._successions():
            iv = self.lagged_with_successions(item)
        elif isinstance(item, Animation):
            iv = self.leaf(item)
        else:
            raise TypeError(f"{type(item).__name__} is not a timeline item")
        self.intervals[id(item)] = iv
        self.item_of[id(iv)] = item
        return iv

    def beat(self, a: Animation, *, label: str | None = None, length=None) -> T.Interval:
        label = label or a.key or type(a).__name__
        kind = a.length if length is None else length
        if kind[0] == "fixed":
            return self.core.beat(kind[1], label=label, site=a.site)
        _, lo, hi = kind
        return self.core.beat(lo, min=lo, max=T.Flicks(INT64_MAX) if hi is None else hi, weight=a.weight,
                              label=label, site=a.site)

    def leaf(self, a: Animation) -> T.Interval:
        iv = self.beat(a)
        self.leaves.append((a, iv))
        return iv

    def narration(self, item) -> T.Interval:
        from palladion.narration.narration import UnboundSpeech

        self.own(item)
        e = item.entry
        if e is None:
            raise UnboundSpeech([item])
        return self.core.narration(e["blob"].removeprefix("sha256:"), size=e["size"],
                                   duration_flicks=e["media"]["duration_flicks"], key=item.key,
                                   label=item.key or item.asset_id, site=item.site)

    def succession(self, g: Succession) -> T.Interval:
        """A `Sequential` of the members on one clock, the group's: its run time in whole
        frames, and member k from the first frame at which the group's time (its rate
        function of its linear progress, times its members' total) reaches the member's
        start, as Manim's `Succession.interpolate` hands off. Each member's progress is
        the group's time over its window, so rounding a boundary to a frame never
        rescales a member: the frames show the group's time. Where every boundary is the
        member's own run time in whole frames, the member is its own leaf."""
        for a in g.animations:
            if a._at is not None or a._until is not None:
                raise ValueError(f"{type(a).__name__} is a member of a Succession, which places it after the one "
                                 "before it: anchor the Succession, or write the members in a Sequential")
        N, bounds = g.clock(self.core.frame_rate)
        f = self.core.frame
        exact = g._linear() and Fraction(g.run_time) == Fraction(g.max_end_time)
        parts = []
        for k, a in enumerate(g.animations):
            frames = bounds[k + 1] - bounds[k]
            own = exact and Fraction(g.timings[k][1] - g.timings[k][0]) * self.core.frame_rate == frames
            if isinstance(a, (Succession, AnimationGroup)) and (isinstance(a, Succession) or a._successions()):
                if not own:
                    raise NotImplementedError("a group with intervals of its own inside a Succession that rescales "
                                              "or remaps time, or whose members are not whole frames, is left to "
                                              "Manim's frame sampling, which V5 registers")
                parts.append(self.item(a))
                continue
            if not own and not a._groupable():
                raise TypeError(f"{type(a).__name__} in a Succession that maps its members' time (a rate function "
                                "other than linear, a run time of its own, or members that are not whole frames): "
                                "its motion is not a value of its progress, so the group's clock cannot be applied")
            ivk = self.beat(a, length=("fixed", T.Flicks(frames * f)))
            self.intervals[id(a)] = ivk
            self.item_of[id(ivk)] = a
            if own:
                self.leaves.append((a, ivk))
            else:
                self.remapped.append((g, k, (bounds[k], bounds[k + 1], N), a, ivk))
            parts.append(ivk)
        return self.core.seq(*parts, label=g.key or "Succession", site=g.site)

    def lagged_with_successions(self, g: AnimationGroup) -> T.Interval:
        """A lagged group with `Succession` members: the others as one leaf, each
        `Succession` a `Sequential` from its offset, rounded to a frame."""
        if not g._linear() or Fraction(g.run_time) != Fraction(g.max_end_time):
            raise NotImplementedError(f"{type(g).__name__} with a Succession among its members and a rate function "
                                      "other than linear, or a run time other than its members', is left to Manim's "
                                      "frame sampling, which V5 registers")
        iv = self.beat(g)
        self.leaves.append((g, iv))
        branches = [iv]
        M = float(g.max_end_time)
        R = _seconds_of(g.run_time)
        f = self.core.frame
        for a, start in g._successions():
            offset = float(start) / M * R if M else 0.0
            flicks = T.to_flicks(offset)
            wait = self.core.beat(T.Flicks((2 * flicks + f) // (2 * f) * f), label="lag", site=a.site)
            branches.append(self.core.seq(wait, self.item(a), label="lagged Succession", site=a.site))
        return self.core.par(*branches, label=g.key or type(g).__name__, site=g.site)

    # -- anchors -------------------------------------------------------------------------
    def hold(self, item: Item) -> T.Interval:
        """The implicit hold before a pinned `item` (see the module's docstring)."""
        if self.fixed_anchor(item._at) and not self.moved_before(item):
            return self.at(item, self.core.seq(label="hold", site=item.site))
        return self.at(item, self.core.beat(0, min=0, max=T.Flicks(INT64_MAX), weight=0, label="hold",
                                            site=item.site))

    def pins(self) -> None:
        for it in self.items:
            if id(it) not in self.intervals:
                continue
            iv = self.intervals[id(it)]
            for point, edge, what in ((it._at, iv.start, "at"), (it._until, iv.end, "until")):
                if point is None:
                    continue
                anchor, offset = self.point(point, it.site)
                self.core.constrain(anchor, edge, lo=offset, hi=offset, label=f"{type(it).__name__}.{what}",
                                    site=it.site)

    def point(self, p, site=None):
        """The anchor a pin is written from and its offset in Flicks."""
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
            iv = self.intervals.get(id(p.item))
            if iv is None:
                place = self.places.get(id(p.item))
                if place is not None and isinstance(place.parent, AnimationGroup) \
                        and not isinstance(place.parent, Succession):
                    raise ValueError(f"{p!r}: a member of a {type(place.parent).__name__} has no start or end of its "
                                     "own (the solve cannot name a time inside an interval): anchor to the group, or "
                                     "write the members in a Sequential or Parallel")
                raise ValueError(f"{p!r}: anchored to an item that is not in this scene's timeline")
            return (iv.start if p.which == "start" else iv.end), T.Flicks(0)
        if isinstance(p, NarrationCue):
            n = self.own(p.narration)
            if id(n) not in self.intervals:
                raise ValueError(f"{p!r}: narration {n.asset_id!r} is not in this scene's timeline; add it, "
                                 "so the speech plays where its words are cued")
            return self.intervals[id(n)].start, self.core.frame_offset(p.offset)
        return self.cue(f"t={p}", T.to_flicks(p), site), T.Flicks(0)

    def cue(self, name: str, flicks: int, site) -> T.Cue:
        """The cue of a time, one per time, at the line of the first pin to it."""
        key = (name, flicks)
        if key not in self.cues:
            self.cues[key] = self.core.cue(name, T.Flicks(flicks), site=site)
        return self.cues[key]

    def own(self, narration):
        if narration.scene is not self.s:
            raise ValueError(f"narration {narration.asset_id!r} belongs to another scene: declare it with this "
                             "scene's narrate()")
        return narration

    # Whether a point's time is fixed by pins and fixed lengths alone (so a hold before a
    # pin to it can stretch what precedes without moving it), and whether the start of a
    # pinned item's hold is placed by an anchor that can move.
    def fixed_anchor(self, p, depth: int = 0) -> bool:
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
            return self._fixed_start(p.item, depth) if p.which == "start" else self._fixed_end(p.item, depth)
        if isinstance(p, NarrationCue):
            return id(p.narration) in self.places and self._fixed_start(p.narration, depth)
        return True

    def _fixed_start(self, item: Item, depth: int = 0) -> bool:
        if depth > len(self.items):
            return False  # a cycle of anchors: the solve reports it
        if item._at is not None:
            return self.fixed_anchor(item._at, depth + 1)
        place = self.places.get(id(item))
        if place is None:
            return False
        parent = place.parent
        if parent is None:
            return True
        if isinstance(parent, Succession) and place.index > 0:
            return self._fixed_end(parent.animations[place.index - 1], depth + 1)
        if isinstance(parent, Sequential) and place.index > 0:
            return self._fixed_end(parent.items[place.index - 1], depth + 1)
        return self._fixed_start(parent, depth + 1)

    def _fixed_end(self, item: Item, depth: int = 0) -> bool:
        if depth > len(self.items):
            return False
        if item._until is not None:
            return self.fixed_anchor(item._until, depth + 1)
        if isinstance(item, Sequential):
            return bool(item.items) and self._fixed_end(item.items[-1], depth + 1)
        if isinstance(item, Parallel):
            return all(self._fixed_end(c, depth + 1) for c in item.items)
        if isinstance(item, Succession):
            return bool(item.animations) and self._fixed_end(item.animations[-1], depth + 1)
        return self._fixed_length(item) and self._fixed_start(item, depth + 1)

    def _fixed_length(self, item: Item) -> bool:
        from palladion.narration.narration import Narration

        if isinstance(item, Narration):
            return True
        place = self.places.get(id(item))
        if place is not None and isinstance(place.parent, Succession):
            return True  # whole frames on the group's clock
        if isinstance(item, Animation):
            if item.length[0] != "fixed":
                return False
            return T.to_flicks(item.length[1]) % self.core.frame == 0
        return False

    def moved_before(self, item: Item) -> bool:
        """Whether what precedes `item`'s hold in its chain is placed by an anchor that can move."""
        place = self.places.get(id(item))
        while place is not None and place.parent is not None:
            parent = place.parent
            if isinstance(parent, Sequential):
                for sib in parent.items[:place.index]:
                    if self._moved_within(sib):
                        return True
            if parent._at is not None and not self.fixed_anchor(parent._at):
                return True
            place = self.places.get(id(parent))
        return False

    def _moved_within(self, item: Item) -> bool:
        if item._at is not None and not self.fixed_anchor(item._at):
            return True
        if item._until is not None and not self.fixed_anchor(item._until):
            return True
        return any(self._moved_within(c) for c in getattr(item, "items", ()))

    # -- clips ---------------------------------------------------------------------------
    def change(self, c: Change, interval) -> None:
        """Writes `c` over `interval`: a tween where it is one, else a clip of progress and
        of the value at the start (AD7), at the author's line of the animation."""
        node = c.node
        self._touch(node)
        self._wrote(node, c.prop, c.stretches)
        site = self.current.site if self.current is not None else None
        if c.tween is not None:
            start, end, rate = c.tween
            clip = node.tween(c.prop, start=start, to=end, during=interval, rate=rate, site=site)
            self._exprs(clip)
            return
        prop = getattr(type(node), c.prop)
        n = prop.components

        finish = c.finish

        def fn(p, *cur):
            out = tuple(c.value(p, cur))
            if finish is not None:  # the clip ends on what finish() leaves (its end value is at p = 1)
                out = tuple(_select_end(p, f, v) for f, v in zip(finish(cur), out, strict=True))
            if len(out) != n:
                raise ValueError(f"{type(self.current).__name__}: a change of {c.prop} has {n} component(s), not "
                                 f"{len(out)}")
            return out

        self._exprs(node.progress(c.prop, fn, during=interval, site=site))

    def tween(self, node: Node, prop: str, **kw):
        """A tween on `node` for the animation being compiled, at its author's line."""
        self._touch(node)
        self._wrote(node, prop)
        return self._exprs(node.tween(prop, site=self.current.site, **kw))

    def spring(self, node: Node, prop: str, **kw):
        self._touch(node)
        self._wrote(node, prop)
        return self._exprs(node.spring(prop, site=self.current.site, **kw))

    def _touch(self, node: Node) -> None:
        self.touched.setdefault(id(node), (node, self.current))

    def _wrote(self, node: Node, prop: str, stretches: bool = False) -> None:
        """Who turns a node and who stretches it: a stretch along the scene's axes of a node
        another animation turns is a shear, which its transform cannot hold."""
        if prop in ("angle", "rotation"):
            self.turners.setdefault(id(node), []).append(self.current)
        if stretches:
            self.stretchers.setdefault(id(node), []).append((node, self.current))

    def _check_stretches(self) -> None:
        for nid, writers in self.stretchers.items():
            for node, a in writers:
                others = [t for t in self.turners.get(nid, ()) if t is not a]
                if others:
                    raise NotImplementedError(
                        f"{type(a).__name__} stretches {_name(node)} unevenly, and {type(others[0]).__name__} turns "
                        "it: along the scene's axes the stretch of a turned node is a shear, which a node's transform "
                        "cannot hold. Stretch it before the timeline (a base edit), or write the shear as a warp "
                        "(ApplyMatrix, V5)")

    def _exprs(self, clip):
        from palladion.expr import Expr

        for v in (clip.start, clip.end, clip.expr, (clip.rate,)):
            if isinstance(v, tuple):
                self.extra_exprs.extend(x for x in v if isinstance(x, Expr))
        return clip

    def never_on_screen(self) -> None:
        from palladion.core import Tracker

        for node, item in self.touched.values():
            if isinstance(node, Tracker):
                continue  # no presence: put on the scene with what reads it (`trackers`)
            top = node
            while top.parent is not None:
                top = top.parent
            if top is not self.core.root:
                raise ValueError(f"{type(item).__name__} acts on {_name(node)}, which is never on screen: add it with "
                                 "scene.add, or introduce it first (FadeIn, ...)")

    def emit_leaves(self) -> None:
        for a, _ in self.leaves:
            _rate_traces(a)
        for g, _, _, a, _ in self.remapped:
            _rate_traces(g)
            _rate_traces(a)
        for a, iv in self.leaves:
            self.current = a
            a.emit(self, iv)
        for g, k, span, a, iv in self.remapped:
            self.current = a
            for c in a.changes():
                self.change(Change(c.node, c.prop, g.member_value(k, span, c), finish=c.finish), iv)
        self.current = None

    # -- presence ------------------------------------------------------------------------
    def presence(self) -> None:
        """AD5's presence and paint slots (see the module's docstring)."""
        from palladion.mobject.handle import family_nodes

        events: dict[int, _Presence] = {}
        nodes: dict[int, Node] = {}
        slots: dict[int, tuple] = {}  # a node's paint slot: (order, tie) of its last introduction
        after: dict[int, Node] = {}  # a morph's target -> the source whose slot it takes
        frame_only: dict[int, None] = {}
        removed: set[int] = set()

        def add(n: Node, ev: _Event) -> None:
            nodes[id(n)] = n
            events.setdefault(id(n), _Presence()).events.append(ev)

        def introduce(h, item: Item, iv, which: str, order: int, source=None) -> None:
            for top in family_nodes([h], type(item).__name__):
                for n in _subtree(top):  # introducing a node introduces what it owns
                    add(n, _Event(1.0, iv, which, item, order, span=which == "start"))
                slots.setdefault(id(top), (order, len(slots)))
                if source is not None:
                    src = family_nodes([source], type(item).__name__)
                    if src:
                        after[id(top)] = src[0]
                a = top.parent
                while a is not None and a is not self.core.root:  # an item's owner: a frame only
                    add(a, _Event(1.0, iv, which, item, order, span=which == "start"))
                    frame_only[id(a)] = None
                    top_a = a
                    a = a.parent
                    if a is None or a is self.core.root:
                        slots.setdefault(id(top_a), (order, len(slots)))

        def remove(h, item: Item, iv, order: int) -> None:
            for n in family_nodes([h], type(item).__name__):
                add(n, _Event(0.0, iv, "end", item, order))
                removed.add(id(n))

        for item, start_iv, end_iv, start_order, end_order in self.presence_items:
            for h in item.introduces():
                introduce(h, item, start_iv, "start", start_order)
            for h, source in item.introduces_at_end():
                introduce(h, item, end_iv, "end", end_order, source)
            for h in item.removes():
                remove(h, item, end_iv, end_order)

        # Which nodes keep their own visibility: an introduced top node, a removed node,
        # and every member of an owner brought on as a frame only (each waits for its own
        # introduction or its owner's whole one). The rest follow their parent.
        own: dict[int, None] = {}  # in the order the timeline names the nodes: the wire is stable
        for nid, n in nodes.items():
            if id(n) in self.present and nid not in removed:
                continue  # on screen from frame 0, never removed: nothing to write
            p = n.parent
            if nid in removed or p is None or p is self.core.root or id(p) in frame_only \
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
            targets[nid] = self.presence_target(n, authored[nid], id(n) in self.present)
        # Members of a frame-only owner that nothing introduces stay off.
        for oid in frame_only:
            for c in nodes[oid].children:
                if id(c) not in own and id(c) not in self.present:
                    c.visible = 0.0
        for nid in own:
            self.write_presence(targets[nid], events[nid].events, nid in removed)
        self.paint_order(slots, after)
        self.core.root.add(*self.presence_trackers)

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
        self.presence_trackers.append(t)
        holds = authored if authored.type == X.Type.Bool else X.logical_not(X.eq(authored, 0.0))
        node.visible = X.where(X.logical_and(holds, t.read("value", 0) > 0.5), 1.0, 0.0)
        return t, "value", (1.0, 0.0), (0.0, 0.0)

    def write_presence(self, target: tuple, evs: list, removed: bool) -> None:
        """The node's writes of presence (`presence_target`): merged where the tree puts
        them at one instant (what ends there before what begins), each a step, an
        introduction a span over its introducer where the node is also removed."""
        node, prop, on, off = target
        value = {1.0: on, 0.0: off}

        def v(x):
            return value[x] if len(on) > 1 else value[x][0]

        merged: dict[tuple, _Event] = {}
        for ev in sorted(evs, key=lambda e: (e.which == "start", e.order)):
            key = self.canonical(ev)
            merged[key] = ev
        for key, ev in merged.items():
            self.current = ev.item
            if ev.span and removed and ev.value == 1.0:
                node.tween(prop, start=v(1.0), to=v(1.0), during=ev.interval, site=ev.item.site)
                continue
            point = ev.interval.start if ev.which == "start" else ev.interval.end
            step = self.core.beat(0, label="presence", site=ev.item.site)
            self.core.constrain(point, step.start, lo=0, hi=0, label="presence", site=ev.item.site)
            node.tween(prop, start=v(ev.value), to=v(ev.value), during=step, site=ev.item.site)
        self.current = None

    def canonical(self, ev: _Event) -> tuple:
        """An instant the tree places `ev` at, named so that events the tree puts at one
        instant share it: a start follows its chain back (a Sequential child starts where
        the one before it ends, a Parallel child with its group) to a pin, named by its
        anchor and offset. Introductions the tree cannot place at one instant (two pins
        to different anchors that the solve puts together) stay two steps, each writing
        the same constant."""
        iv, which = ev.interval, ev.which
        if which == "start":
            item = self.item_of.get(id(iv))
            while item is not None and item._at is None:
                place = self.places.get(id(item))
                if place is None or place.parent is None:
                    break
                parent = place.parent
                if isinstance(parent, Sequential) and place.index > 0:
                    prev = parent.items[place.index - 1]
                    if prev._until is None and id(prev) in self.intervals and not _is_group(prev):
                        return ("end", id(self.intervals[id(prev)]))
                    break
                if isinstance(parent, (Sequential, Parallel)) and id(parent) in self.intervals:
                    item = parent
                    iv = self.intervals[id(parent)]
                    continue
                break
            if item is not None and item._at is not None:  # pinned: one instant per anchor and offset
                anchor, offset = self.point(item._at, item.site)
                return ("pin", id(anchor), int(offset))
        return (which, id(iv))

    def paint_order(self, slots: dict, after: dict) -> None:
        root = self.core.root
        first = [c for c in root.children if id(c) in self.present]
        kept = {id(c) for c in first}
        late = [c for c in root.children if id(c) not in kept]
        late.sort(key=lambda c: slots.get(id(c), (self.order + 1, 0)))
        order = list(first)
        for c in late:
            src = after.get(id(c))
            if src is not None and src in order:
                order.insert(order.index(src) + 1, c)
            else:
                order.append(c)
        root.children[:] = order

    # -- trackers ------------------------------------------------------------------------
    def trackers(self) -> None:
        """Puts on the scene every value tracker the scene reads or animates that is not on
        it: a tracker has no geometry and no presence, and a read names a node of the scene."""
        from palladion.core import Tracker

        reads = _reads_in_scene(self.core.root, self.extra_exprs)
        stack = [r.node for r in reads] + [n for n, _ in self.touched.values()]
        seen = set()
        while stack:
            n = stack.pop()
            if id(n) in seen or not isinstance(n, Tracker):
                continue
            seen.add(id(n))
            top = n
            while top.parent is not None:
                top = top.parent
            if top is not self.core.root:
                self.core.root.add(top)
                stack.extend(r.node for r in _reads_in_scene(top, ()))


def _select_end(p, at_end, inside):
    from palladion.timeline.composition import _ge, _where

    return _where(_ge(p, 1.0), at_end, inside)


def _rate_traces(a: Item) -> None:
    """Refuses, naming the form to write, an animation (or a member of it) whose
    `rate_func` does not trace: a Python branch on its argument."""
    from palladion.expr import trace

    for x in [a, *getattr(a, "animations", ())]:
        rate = getattr(x, "rate_func", None)
        if rate is None:
            continue
        if x is not a:
            _rate_traces(x)
            continue
        try:
            trace(rate)
        except TypeError as e:
            name = getattr(rate, "__name__", repr(rate))
            where = f" (at {x.site[0]}:{x.site[1]})" if x.site[1] > 0 else ""
            raise TypeError(
                f"{type(x).__name__}{where}: its rate_func {name} does not trace: it branches on its argument (an "
                "`if`, a comparison, `min` or `max`), and the argument is an expression of progress, not a number. "
                "Write the branch with `where(condition, a, b)` (and `minimum`, `maximum`), which the engine "
                "evaluates. A rate function that cannot be traced will be sampled at build instead (C3 AD13's "
                f"`Sampled`, which C1 builds as K1.h) once that lands. ({e})") from None


def _authored_visible(node: Node):
    """The `visible` an author gave the node (a number or an expression), unset as 1."""
    v = node.base("visible")
    from palladion import expr as X

    if isinstance(v, X.Expr):
        return v.value if v.op == X.Op.Const else v
    return float(v)


def _is_group(item: Item) -> bool:
    return isinstance(item, (Sequential, Parallel, Succession)) or (
        isinstance(item, AnimationGroup) and bool(item._successions()))


def _subtree(n: Node) -> list[Node]:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(x.children)
    return out


def _seconds_of(v) -> float:
    return float(v)


def _reads_in_scene(root: Node, extra) -> list:
    """The read targets of every expression held by the nodes under `root` (their
    authored properties and geometry) and of `extra`."""
    from palladion.core.nodes import Prop
    from palladion.expr import Expr
    from palladion.ir.schema_fb import ExprOp

    exprs = list(extra)
    for n in _subtree(root):
        for name in dir(type(n)):
            if isinstance(getattr(type(n), name, None), Prop):
                v = n.base(name)
                exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
        for attr in ("points", "components"):
            v = getattr(n, attr, None)
            if isinstance(v, tuple):
                exprs.extend(x for x in v if isinstance(x, Expr))
    out, seen, stack = [], set(), exprs
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        if e.op == ExprOp.Read:
            out.append(e.owner)
        stack.extend(e.args)
    return out


__all__ = ["Compiler", "wire"]
_ = FROM_CURRENT, Hold
