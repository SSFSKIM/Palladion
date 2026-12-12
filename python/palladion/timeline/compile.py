"""The timeline's compile (C3 AD5, AD7; owner V3): the timeline tree to the core's
intervals, constraints, clips, presence steps and paint order, at the hand-over.

It runs inside the core's transaction (`Scene.compiling(also=...)`), writes the wire,
and rolls everything back, so the scene is left as it was and can be emitted again.
The solve stays the build's: nothing here places anything in time.

**Intervals.** A leaf is a beat of its length; `Sequential` and `Parallel` are the
core's groups; a lagged group (`AnimationGroup`, `LaggedStart`, `LaggedStartMap`) is
one leaf, and a `Succession` among its members a `Sequential` placed at the member's
offset, rounded to a frame; a `Succession` is a `Sequential` of its members. An item
that stands for what it holds (`Item._stands_for`) is compiled as its stand-in (`played`).

**Anchors.** `.at(point)` is a constraint from the anchor to the item's start,
`.until(point)` one to its end. In a `Sequential` (and in a `Parallel`, and at the
root) a pinned item is preceded by an implicit hold. The hold is a *group's* hold,
which the solve shortens first, so elastic content before it stretches, when the pin
cannot move: its anchor is a time or a cue of a narration placed so, or an item's point
fixed by such pins and fixed lengths, and nothing before the hold in its chain is
placed by an anchor that can move. Otherwise it is a free wait, so the hold pulls on
no anchor (the solve trades holds against lengths, and a hold an anchor could shorten
would move it). In a `Sequential` a pin then follows the item it names and never changes
that item. In a `Parallel` it can: a pinned sibling that ends later than the group's
named child (the child with the latest preferred end) holds the group's end, and an
elastic named child stretches to it (C1 FD6's fill rule): the pin lengthens that child,
even a pin to the child's own start.

**Presence and paint order** are `presence.py`'s.
"""

from __future__ import annotations

from dataclasses import dataclass
from fractions import Fraction
from functools import cmp_to_key

from palladion import expr as X
from palladion.core import FROM_CURRENT, Node
from palladion.core.nodes import FromCurrent
from palladion.core import timing as T
from palladion.ir.schema_fb import ExprOp

from .animation import _STAND_INS, Animation, Change, Hold, Item, Parallel, Sequential, TimePoint, played
from .composition import AnimationGroup, Succession, _finish_of
from . import owners
from .presence import PresenceMixin, _Event, _name

INT64_MAX = T.INT64_MAX


class _Rollback(BaseException):
    """Raised inside `compiling()` once the wire is written, so the transaction puts the
    scene back as it was."""

    def __init__(self, wire: bytes):
        super().__init__()
        self.wire = wire


@dataclass(frozen=True, eq=False)
class Clock:
    """What an animation's own clips (`Animation._write_clips`) run on (C3 AD5,
    `Compiler.clock`): `interval`, whose linear progress p runs from 0 to 1, and the
    animation's window there, `start` to `end`, exact fractions of that progress. An
    animation on a clock of its own has the window (0, 1). `frames` is the whole number
    of frames the interval spans at the scene's rate, None where its authored length is not
    whole frames (the core then places the beat on the nearer frame at build) or is solved
    at build; a lagged group's clock counts as whole only where the group's length is
    fixed and whole frames. A lagged group's member runs on
    the group's clock, as `AnimationGroup.begin` begins every member at the group's start:
    what it captures is captured there, and its progress is Manim's member alpha.
    `Compiler.warp` and `Compiler.tween` take one as `during` (a morph's progress clip is
    a tween of `morph_progress`; its `Morph` node is made `during=clock.interval`)."""

    interval: T.Interval
    start: Fraction = Fraction(0)
    end: Fraction = Fraction(1)
    frames: int | None = None  # the whole frames the authored length spans at the scene's rate; None where it is not whole

    def progress(self, p):
        """The animation's linear progress at the clock's progress `p` (an expression or a
        number): Manim's `clip((p - start) / (end - start), 0, 1)`; a window of no length
        is 0 before its start and 1 from it, as Manim's group finishes a member of no run
        time once begun."""
        if (self.start, self.end) == (0, 1):
            return p
        from palladion import expr as X

        s, e = float(self.start), float(self.end)
        if isinstance(p, X.Expr):
            if e == s:
                return X.where(p >= s, 1.0, 0.0)
            return X.minimum(X.maximum((p - s) / (e - s), 0.0), 1.0)
        if e == s:
            return 1.0 if p >= s else 0.0
        return min(max((p - s) / (e - s), 0.0), 1.0)


@dataclass
class _Place:
    """Where an item sits in the tree: its parent group and its index there."""

    parent: Item | None
    index: int


@dataclass(eq=False)
class _Restore:
    """A remover's restore moved to its clean-up (`Compiler.change`, `_emit_restores`):
    member `a`, the item `root` whose clean-up removes it, the property, its `finish` (the
    restore, of the components it began from), its own interval, whether that is of no
    length, and for one of no length: `begin()`, those components known at compile (None
    where not), and `flip()`, which makes its clip end on its own end value."""

    a: object
    root: object
    node: Node
    prop: str
    finish: object
    interval: object
    zero: bool
    begin: object = None
    flip: object = None


def wire(scene, arm=None) -> bytes:
    """The scene's wire: the timeline compiled into its core scene, emitted, and rolled back.
    `arm`: which presence draws the scene (`presence.PresenceMixin.presence`); None, the
    default, is the tree's, with the scene-list model's verdicts computed beside it."""
    token = _STAND_INS.set({})  # one stand-in per wrapper for the whole compile (`played`)
    view = scene.__dict__.get("_view")  # the camera's view group, before any hook may make it (`view.py`)
    try:
        compiler = Compiler(scene, arm)
        core = scene.core
        made = scene.__dict__.get("_view")  # as the indexing left it: a hook may have made or set it
        with core.compiling(also=compiler.outside() + ([made] if made is not None else [])):
            compiler.compile()
            from .view import emit

            emit(scene, compiler)
            raise _Rollback(core.to_wire())
    except _Rollback as done:
        return done.wire
    finally:
        scene._view = view  # a group made during the compile, its indexing included, goes with it
        _STAND_INS.reset(token)


def _placed_at(parent, index: int, item):
    """Where `item` was placed as item `index` of `parent`: the line of the group that holds it,
    or of the `.add()` that added it; the item's own for the root."""
    if parent is None:
        return item.site
    site_of = getattr(parent, "_site_of", None)
    return site_of(index) if site_of is not None else parent.site


def _current(cur):
    """`begin(current)` of a clip that starts from the property's current value."""
    return cur


class Compiler(PresenceMixin):
    def __init__(self, scene, arm=None):
        self.s, self.core = scene, scene.core
        self.arm = arm
        self.root_item = scene.timeline
        if self.root_item is not None and not isinstance(self.root_item, Item):
            raise TypeError(f"scene.timeline is a Sequential, Parallel or animation, not "
                            f"{type(self.root_item).__name__}: wrap it in one")
        self.places: dict[int, _Place] = {}
        self.items: list[Item] = []
        self.stood: dict[int, Item] = {}  # a wrapper's id -> the stand-in played in its place (`played`)
        if self.root_item is not None:
            self._index(self.root_item, None, 0)
        # Per timeline item, which owners Manim's clean-up has written into by its start and
        # what each holds then (`owners.py`): the timeline as authored, played once through
        # Manim's scene lists. Its one consumer is `owners.refuse`, at the start of `compile`.
        self.owners = owners.table(self)
        self.intervals: dict[int, T.Interval] = {}
        self.cues: dict[tuple, T.Cue] = {}
        self.brief: set[int] = set()  # intervals of a fixed length that rounds to no frames
        self.instant_ivs: dict[int, object] = {}  # intervals of length 0: their start is their end
        self.fixed_flicks: dict[int, int] = {}  # interval id -> its fixed length in flicks (`beat`)
        self.predicates: dict[int, Node] = {}  # node id -> the tracker of its authored visibility predicate
        self.leaf_writers: dict[tuple, list] = {}  # (node id, property) -> the leaves whose clips write it
        self.absolute_writers: dict[tuple, list] = {}  # (node id, property) -> the leaves of its absolute clips
        self.authors: dict[tuple, list] = {}  # (node id, property) -> the animations that write it (`writers`)
        self.written: dict[tuple, list] = {}  # (node id, property) -> (leaf, authors, end, begin) per clip
        self.freezes: list = []  # (item, node, property, interval): a followed property its animation holds
        self.order = 0  # the timeline's order of events, for paint slots
        self.current: Item | None = None

    # -- the nodes the transaction restores --------------------------------------------
    def outside(self) -> list[Node]:
        """Every node outside the scene's root that the compile may attach and write, for
        the transaction to put back: the trees of the nodes the timeline names, and, in
        turn, of every node that a node of the scene's tree or of one of those trees reads
        through its authored values or its clips' expressions (a tracker a hook made and
        bound a subject to, which no item lists)."""
        from palladion.expr import Expr
        from palladion.mobject.membership import reachable

        from .presence import _read_targets, _stated_exprs, _subtree

        root = self.core.root
        out, seen = [], {id(root)}

        def top_of(n):
            while n.parent is not None:
                n = n.parent
            if id(n) not in seen:
                seen.add(id(n))
                out.append(n)

        handles = [m for it in self.items for m in it._handles()] + self._explicit_groups()
        for h in reachable(handles):
            if getattr(h, "node", None) is not None:
                top_of(h.node)
        view = self.s.__dict__.get("_view")  # the camera's group, put in only at the end (`view.py`)
        k, trees, walked = 0, [root] + ([view] if view is not None else []), set()  # an expression many trees
        # share is walked once
        while k < len(trees) + len(out):  # each tree walked once, those its reads bring in after it
            tree = trees[k] if k < len(trees) else out[k - len(trees)]
            k += 1
            exprs = []
            for n in _subtree(tree):
                exprs.extend(_stated_exprs(n))
                for c in n.clips():
                    for v in (c.start, c.end, c.expr, c.rate, c.spring):
                        exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
            for r in _read_targets(exprs, walked):
                top_of(r.node)
        return out

    def _index(self, item: Item, parent: Item | None, index: int) -> None:
        stand = played(item)
        for x in (item, stand) if stand is not item else (item,):
            if id(x) in self.places:
                placed_twice = getattr(x, "placed_twice", None)  # a generated video: its own diagnostic
                if placed_twice is not None:
                    first = self.places[id(x)]
                    raise placed_twice(_placed_at(first.parent, first.index, x), _placed_at(parent, index, x))
                raise ValueError(f"a {type(x).__name__} appears twice in the timeline: write a second animation "
                                 "for the second time")
            self.places[id(x)] = _Place(parent, index)
        if stand is not item:  # the wrapper's place, anchors and interval are its stand-in's
            self.stood[id(item)] = stand
            item = stand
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

    def _explicit_groups(self) -> list:
        """The groups given to animation groups (`AnimationGroup(group=...)`): what they
        suspend, which the compile may write and the transaction restores. One on another
        scene is refused here, before anything is written."""
        from palladion.mobject.handle import family_nodes

        out = []
        for it in self.items:
            g = getattr(it, "group", None) if isinstance(it, AnimationGroup) else None
            if g is None:
                continue
            for n in family_nodes([g], type(it).__name__):
                top = n
                while top.parent is not None:
                    top = top.parent
                if top is not self.core.root and top.type_name == "Scene":
                    raise ValueError(f"{type(it).__name__}(group=...) holds {n.key or n.type_name!r}, which is on "
                                     "another scene: the group a scene's animation suspends is its own; give it "
                                     "this scene's objects")
            out.append(g)
        return out

    # -- the compile ---------------------------------------------------------------------
    def compile(self) -> None:
        root = self.root_item
        self.touched: dict[int, tuple] = {}  # node id -> (node, the animation that writes it)
        self.turners: dict[int, list] = {}  # node id -> the animations that turn it
        self.tilters: dict[int, list] = {}  # node id -> (node, animation, chain) that may turn it out of the plane
        self.stretchers: dict[int, list] = {}  # node id -> (node, animation) that stretch it unevenly
        self.deepeners: dict[int, list] = {}  # node id -> (animation, chain) that scale it unevenly in depth alone
        self.scene_turners: dict[int, list] = {}  # node id -> (animation, chain) that turn it from the scene's coordinates
        self.frame_turners: dict[int, list] = {}  # node id -> (animation, chain) that turn it
        self.frame_stretchers: dict[int, list] = {}  # node id -> (node, animation, chain) that stretch it unevenly
        self.extra_exprs: list = []  # expressions of the clips written, for the trackers they read
        if root is None:  # a still scene: what it reads must still be on it
            self._emit_base_warps()
            self._settle_forms()
            self._check_conditioning()
            self.trackers()
            return
        owners.refuse(self)  # the one place the compile reads the owners' table
        self.present = self._present_now()
        self.leaves: list = []  # (animation, interval) whose emit writes its clips
        self.remapped: list = []  # a Succession's members under a rate function other than linear
        self.fold_of: dict[int, tuple] = {}  # a remapped member -> (Succession, its run, its index there)
        self.runs = 0  # runs of members finishing at one frame, numbered for the compile
        self.member_clips: list = []  # (member, its own interval): a lagged group's member that writes its own clips
        self.member_span: dict[int, tuple] = {}  # member id -> (first frame, end frame, the group's frames)
        self.member_clock: dict[int, Clock] = {}  # member id -> the outermost lagged group's clock, its window
        self.member_group: dict[int, AnimationGroup] = {}  # member id -> the outermost lagged group holding it
        self.clock_writes: list = []  # (node, property, member, its group): a clip on a lagged group's clock
        self.item_of: dict[int, Item] = {}  # core interval id -> the item it is
        iv = self.item(root)
        root = played(root)
        if root._at is not None:
            iv = self.at(root, self.core.seq(self.hold(root), iv, label="hold", site=root.site))
        self.core.timeline = iv
        self._emit_base_warps()
        for wid, stand in self.stood.items():  # a pin to a wrapper is one to its stand-in
            if id(stand) in self.intervals:
                self.intervals[wid] = self.intervals[id(stand)]
        self.pins()
        self._check_member_targets()
        self._assign_during()
        self._hooks("_plan")
        self._write_generated()
        self._updaters("_plan_updaters")
        self.emit_leaves()
        self._updaters("_emit_updaters")
        self._check_clocked()
        self._check_stretches()
        self._check_tilts()
        self._hooks("_check")
        self._settle_forms()
        self._check_conditioning()
        self.presence_items: list = []
        self.presence_methods: dict[int, frozenset] = {}  # a group's own presence methods, layered on its members
        self.presence_trackers: list = []
        self._walk_presence(root, None)
        self.presence()
        self.freeze_unwritten()  # after presence: a frozen visibility predicate is the author's, not presence
        self.never_on_screen()
        self.trackers()

    @staticmethod
    def at(item: Item, made):
        made.site = item.site
        return made

    # -- intervals -----------------------------------------------------------------------
    def item(self, item: Item) -> T.Interval:
        from palladion.narration.narration import Narration

        item = played(item)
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
        elif isinstance(item, AnimationGroup) and item._branches():
            iv = self.lagged_with_branches(item)
        elif isinstance(item, Animation):
            iv = self.leaf(item)
        else:
            raise TypeError(f"{type(item).__name__} is not a timeline item: give the timeline animations, "
                            "Sequentials, Parallels or narrations")
        self.intervals[id(item)] = iv
        self.item_of[id(iv)] = item
        return iv

    def beat(self, a: Animation, *, label: str | None = None, length=None) -> T.Interval:
        label = label or a.key or type(a).__name__
        kind = a.length if length is None else length
        if kind[0] == "fixed":
            iv = self.core.beat(kind[1], label=label, site=a.site)
            self.fixed_flicks[id(iv)] = T.to_flicks(kind[1])
            if T.to_flicks(kind[1]) == 0:  # its start and its end are one instant
                self.instant_ivs[id(iv)] = iv
            if int(self.core.frame_offset(T.to_flicks(kind[1]))) == 0:  # rounds to no frames
                self.brief.add(id(iv))
            return iv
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
        function of its linear progress, times its members' total) reaches the end of the
        member before it, as Manim's `Succession.interpolate` hands off. Each member's
        progress is the group's time over its own window (from its lagged start: under a
        lag_ratio below 1 it begins part-way, as Manim's does), so rounding a boundary to a frame never
        rescales a member: the frames show the group's time. Where every boundary is the
        member's own run time in whole frames, the member is its own leaf."""
        if g.length[0] != "fixed":
            raise NotImplementedError(f"{g.key or 'Succession'} has an elastic run_time: its members run on a clock of "
                                      "whole frames fixed at build, which cannot stretch with the solve; give it a "
                                      "fixed run_time, or write the members in a Sequential (an elastic member "
                                      "stretches there)")
        for a in g._played():
            if a._at is not None or a._until is not None:
                raise ValueError(f"{type(a).__name__} is a member of a Succession, which places it after the one "
                                 "before it: anchor the Succession, or write the members in a Sequential")
        f = self.core.frame
        N, bounds = g.clock(f)
        exact = g._linear() and T.to_flicks(g.run_time) == T.to_flicks(g.max_end_time)
        members = g._played()
        self._seat(g, N, [(a, bounds[k], bounds[k + 1]) for k, a in enumerate(members)], ordered=True)
        # Members whose windows close on one frame (a lag of 0, a long member outlasting short
        # ones, those a rate never reaches) finish there in member order: their clips are
        # folded into one step per property (`_emit_folded`), as two simultaneous clips of one
        # property have no order the engine can take.
        runs, k = [], 0
        while k < len(members):
            j = k
            while j < len(members) and bounds[j + 1] == bounds[j]:
                j += 1
            if j - k >= 2:
                runs.append(range(k, j))
            k = max(j, k + 1)
        folded = {m for r in runs for m in r}
        tokens = [self._new_run() for _ in runs]  # a run's name for the whole compile
        parts = []
        for k, a in enumerate(members):
            frames = bounds[k + 1] - bounds[k]
            # its own leaf where its boundaries are its own run time, compared as the emitter writes it
            own = exact and k not in folded and \
                T.to_flicks(g.timings[k][1]) - T.to_flicks(g.timings[k][0]) == frames * f \
                and T.to_flicks(g.timings[k][0]) == bounds[k] * f
            if k in folded and (not a._groupable() or a._writes_own_clips()
                                or isinstance(a, (Succession, AnimationGroup)) and (isinstance(a, Succession)
                                                                                     or a._branches())):
                names = ", ".join(f"{i + 1} ({type(members[i]).__name__})" for r in runs if k in r for i in r)
                raise NotImplementedError(
                    f"{g.key or 'Succession'}: members {names} finish at one frame (Manim finishes them there in "
                    f"member order), and {type(a).__name__} is not a value of its progress, so its finish cannot be "
                    "folded with the others into one step: write the members in a Sequential, or give them windows "
                    "of their own (a lag_ratio of 1)")
            if isinstance(a, (Succession, AnimationGroup)) and (isinstance(a, Succession) or a._branches()):
                if not own:
                    raise NotImplementedError("a group with intervals of its own inside a Succession that rescales "
                                              "or remaps time, or whose members are not whole frames, is left to "
                                              "Manim's frame sampling, which V5 registers: write the Succession as "
                                              "a Sequential, or give it a linear rate and its members' run time")
                parts.append(self.item(a))
                continue
            if not own and (not a._groupable() or a._writes_own_clips()):
                raise TypeError(f"{type(a).__name__} in a Succession that maps its members' time (a rate function "
                                "other than linear, a run time of its own, a lag_ratio below 1, or members that are "
                                "not whole frames): "
                                "its motion is not a value of its progress, so the group's clock cannot be applied: "
                                "write the members in a Sequential")
            ivk = self.beat(a, length=("fixed", T.Flicks(frames * f)))
            self.intervals[id(a)] = ivk
            self.item_of[id(ivk)] = a
            if own:
                self.leaves.append((a, ivk))
            else:
                self.remapped.append((g, k, (bounds[k], bounds[k + 1], N), a, ivk))
                if k in folded:
                    self.fold_of[id(a)] = (g, tokens[next(i for i, r in enumerate(runs) if k in r)], k)
            parts.append(ivk)
        return self.core.seq(*parts, label=g.key or "Succession", site=g.site)

    def lagged_with_branches(self, g: AnimationGroup) -> T.Interval:
        """A lagged group with members on intervals of their own (`_branches`): the
        group's composed changes as one leaf, each `Succession` a `Sequential` from its
        offset, rounded to a frame, and each member that writes clips of its own a beat from
        its start to its end on the group's clock (its run time in whole frames, which the
        group's own beat then is; a uniform linear retiming scales the windows): its
        `_write_clips` written there, its changes still composed into the group's clip. Its
        clock (`clock`) is the group's, its window its exact start and end there."""
        found = g._branches()
        retimed = Fraction(g.run_time) != Fraction(g.max_end_time)
        if not g._linear() or (retimed and any(isinstance(a, Succession) for a, _, _ in found)):
            raise NotImplementedError(f"{type(g).__name__} with a Succession, or a member that writes clips of its "
                                      "own, among its members and a rate function other than linear (or a Succession "
                                      "and a run time other than its members'), is left to Manim's frame sampling, "
                                      "which V5 registers: give the group a linear rate (and, around a Succession, "
                                      "its members' run time), or write it as a Parallel of Sequentials")
        f = self.core.frame
        M = Fraction(g.max_end_time)
        R = Fraction(g.run_time)
        N = (2 * T.to_flicks(R) + f) // (2 * f)  # the group's clock: its run time in whole frames
        # `Clock.frames`: N only where the group's length is fixed and whole frames (an
        # elastic group's run time is its lower bound)
        whole = N if g.length[0] == "fixed" and T.to_flicks(R) == N * f else None

        def frame_at(x) -> int:  # a time of the group's own, as a frame of its clock
            return min(N, (2 * T.to_flicks(Fraction(x) / M * R) + f) // (2 * f)) if M else 0

        clocked = any(not isinstance(a, Succession) for a, _, _ in found)
        iv = self.beat(g, length=("fixed", T.Flicks(N * f))) if clocked else self.beat(g)
        self.leaves.append((g, iv))
        branches = [iv]
        for a, start, end in found:
            if isinstance(a, Succession):
                offset = float(start) / float(M) * float(R) if M else 0.0
                flicks = T.to_flicks(offset)
                wait = self.core.beat(T.Flicks((2 * flicks + f) // (2 * f) * f), label="lag", site=a.site)
                self._seat(g, N, [(played(a), (2 * flicks + f) // (2 * f), None)])
                branches.append(self.core.seq(wait, self.item(a), label="lagged Succession", site=a.site))
                continue
            b0, b1 = frame_at(start), frame_at(end)
            wait = self.core.beat(T.Flicks(b0 * f), label="lag", site=a.site)
            ivm = self.beat(a, length=("fixed", T.Flicks((b1 - b0) * f)))
            self.intervals[id(a)] = ivm
            self.item_of[id(ivm)] = a
            self.member_clips.append((a, ivm))
            self.member_span[id(a)] = (b0, b1, N)
            self.member_clock[id(a)] = (Clock(iv, Fraction(start) / M, Fraction(end) / M, whole) if M
                                        else Clock(iv, Fraction(0), Fraction(0), whole))
            self.member_group[id(a)] = g
            branches.append(self.core.seq(wait, ivm, label="lagged member", site=a.site))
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
                raise ValueError(f"{p!r}: anchored to an item that is not in this scene's timeline: put the item in "
                                 "the timeline, or anchor to one that is")
            return (iv.start if p.which == "start" else iv.end), T.Flicks(0)
        if isinstance(p, NarrationCue):
            n = self.own(p.narration)
            if id(n) not in self.intervals:
                raise ValueError(f"{p!r}: narration {n.asset_id!r} is not in this scene's timeline; add it, "
                                 "so the speech plays where its words are cued")
            return self.intervals[id(n)].start, self.core.frame_offset(p.offset)
        return self.cue(f"t={p}", T.to_flicks(p), site), T.Flicks(0)

    def anchor_key(self, p, site=None) -> tuple:
        """A point's instant as the tree names it, by what persists: an item's interval and
        edge, a narration's interval and offset, or a time's cue (one per frame)."""
        from palladion.narration.narration import NarrationCue

        _, offset = self.point(p, site)  # checks the point as the pin does
        if isinstance(p, TimePoint):
            return ("item", id(self.intervals[id(p.item)]), p.which, int(offset))
        if isinstance(p, NarrationCue):
            return ("narration", id(self.intervals[id(self.own(p.narration))]), int(offset))
        return ("time", int(self.core.frame_offset(T.to_flicks(p))))

    def cue(self, name: str, flicks: int, site) -> T.Cue:
        """The cue of a time on the frame grid (visual events are on it), one per frame
        whatever its spelling, named and placed by the first pin to it."""
        key = int(self.core.frame_offset(flicks))
        if key not in self.cues:
            self.cues[key] = self.core.cue(name, T.Flicks(key), site=site)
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
        item = played(item)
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
        item = played(item)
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
        item = played(item)
        if item._at is not None and not self.fixed_anchor(item._at):
            return True
        if item._until is not None and not self.fixed_anchor(item._until):
            return True
        return any(self._moved_within(c) for c in getattr(item, "items", ()))

    # -- clips ---------------------------------------------------------------------------
    # -- updater suspension (AD7): Manim's `suspend_mobject_updating` ---------------------
    # While an animation that suspends updating plays, the properties of its frozen nodes
    # whose authored value follows an expression stop following it: a clip the animation
    # writes there is released (V1's `Clip.release`: from its end the expression is back,
    # as Manim's `finish` resumes updating with `update(0)`), and a followed property it
    # does not write is held at its start value by a released clip. Under the default
    # frame clock ("exact") a freeze lasts the animation's own interval. An interval
    # guaranteed to solve to no frames (a fixed length that rounds to 0) writes nothing on
    # a followed property: the expression overrides it at once. Not frozen: `z_index`
    # (paint ranks are written there), and of `visible` only the author's predicate, never
    # presence. An animation that does not suspend the node's updating (Manim's
    # `suspend_mobject_updating=False`: `MoveAlongPath`, `UpdateFromFunc`) writes no clip on
    # a followed property: Manim runs the updater after the animation's frame, so the
    # expression keeps the property during the play and after it. Whether a property
    # follows is decided for the whole property (`_follows`: any component).
    def frozen(self, item: Item) -> list[Node]:
        """The nodes whose followed properties `item` suspends while it plays: the item's
        answer (`Animation._suspends_nodes`; a group's, the whole group's, less every
        Succession's members at any depth)."""
        return played(item)._suspends_nodes()

    def suspended(self, item: Item) -> list[Node]:
        """Every node whose followed properties `item` suspends: the frozen nodes and what
        they draw (an owner's members' nodes), where `frozen` gives the roots alone."""
        from .presence import _subtree

        cache = self.__dict__.setdefault("_suspended", {})
        if id(item) not in cache:
            out: dict[int, Node] = {}
            for top in self.frozen(item):
                for n in _subtree(top):
                    out.setdefault(id(n), n)
            cache[id(item)] = out
        return list(cache[id(item)].values())

    def released(self, node: Node, prop: str, interval) -> bool | None:
        """Whether the animation being compiled writes `node.prop` as a released clip (see
        above); None where it writes nothing there (an interval of no frames, or a followed
        property no suspension it may overlap holds). The conservative rule: a writer that
        suspends the node writes a released clip, refused where a lagged group holding it
        suspends the node beyond its own window; one that does not suspend it writes
        nothing where every suspending leaf on the node is proved disjoint from it
        (`_before` either way), a released clip where those it may overlap are groups
        holding it and it spans their window, and is refused otherwise, naming the
        rewrite (`_refuse_uncovered`)."""
        if self.current is not None and self._is_live(node, prop, self.current):
            return None  # the updater's value shows, not the animation's (`live`)
        if self.current is None or prop == "z_index" or not _follows(node, prop):
            return False
        item = self.current
        suspenders = self._suspenders(node)
        # A clip on its lagged group's clock (`clock`) covers that group's whole window, and
        # so the window of any suspender at or below it, not of one above it.
        clock = self.member_clock.get(id(item))
        if clock is not None and interval is clock.interval:
            above = {id(x) for x in self._ancestors(self.member_group[id(item)])}

            def spans(x) -> bool:
                return id(x) not in above
        else:
            def spans(x) -> bool:
                return self._spans(item)
        if id(node) in self._suspended_ids(item):  # it suspends the node itself
            ids = self._suspender_ids(node)
            groups = [x for x in self._ancestors(item) if id(x) in ids]
            uncovered = [x for x in groups if not spans(x)]
            if uncovered:
                self._refuse_uncovered(node, prop, item, uncovered[0])
        else:  # a writer that does not suspend: only inside a suspension proved to span it
            overlapping = [o for o in suspenders if o is not item and not self._before(o, item)
                           and not self._before(item, o)]
            if not overlapping:
                return None  # Manim's updater runs after the animation's frame: the expression keeps it
            if not all(spans(o) and self._holds(o, item) for o in overlapping):
                self._refuse_uncovered(node, prop, item, overlapping[0])
        return None if id(interval) in self.brief else True

    def _suspender_ids(self, node: Node) -> set:
        cache = self.__dict__.setdefault("_suspender_ids_of", {})
        if id(node) not in cache:
            cache[id(node)] = {id(o) for o in self._suspenders(node)}
        return cache[id(node)]

    def _ancestors(self, item: Item) -> list:
        out, x = [], self.places[id(item)].parent
        while x is not None:
            out.append(x)
            x = self.places[id(x)].parent
        return out

    def _suspended_ids(self, item: Item) -> set:
        cache = self.__dict__.setdefault("_suspended_ids_of", {})
        if id(item) not in cache:
            cache[id(item)] = {id(n) for n in self.suspended(item)}
        return cache[id(item)]

    def suspenders(self, node: Node, prop: str | None = None) -> list[tuple[Item, T.Interval]]:
        """The items whose updater suspension holds `node` (AD7: it is a node of a frozen
        subject's subtree, `suspended`), each with the span it suspends over, in the
        compile's order of leaves. Answers from `Animation._plan` on: the leaves and a
        Succession's remapped members are known once the timeline's intervals are made.

        A span is the core interval the item's clips are written over: under the default
        frame clock the animation's own interval (a leaf's, or a remapped Succession
        member's), not its play's. Its `start` and `end` are the solver's anchors, which a
        clip placed against them follows (`during=`), not numbers: no time is solved while
        the compile runs. `prop` is accepted and not yet read: today an item suspends every
        followed property of the nodes it holds (`frozen`, per node). The answer is taken
        from the families as they stand when it is first asked in a compile, so an item
        that grows a frozen subject's subtree in a later `_plan` or `emit` is not seen by
        an earlier ask; nothing does that today. What a stepped property's split goes
        around is `suspension_spans`, these leaves clustered as the freeze clusters them,
        not these spans one by one."""
        del prop  # per node until the live and frozen rule makes it per property (AD7)
        spans = self.__dict__.get("_suspender_spans")
        if spans is None:
            spans = self.__dict__["_suspender_spans"] = dict(self._suspending())
        return [(a, spans[id(a)][1]) for a in self._suspenders(node)]

    def on_lists(self, handle) -> listpresence.OnLists:
        """Where Manim's scene list holds `handle`, as the scene-list model plays the timeline
        (C3 AD17's model, `listpresence.entries`): each `Span(on, off)` over which the handle
        is in the family of the list's entries (Manim's `get_mobject_family_members`, the
        objects whose updaters Manim calls), each end an `Edge(child, item, at)`. It
        comes on at a play's "begin" (after the play's own additions: its introducers, an
        absent animated object's add), a `Succession` member's "setup" mid-play, a play's
        "end" (a replacement's target), or the root's "begin" for a handle listed before
        the timeline; it goes off at a play's "end" (the item whose clean-up it is: a
        remover's play, a `Succession`'s or a lagged group's play for a member, Manim
        cleaning members up at the group's end), where a replace edits it out of a listed
        owner among them. `off` None: to the scene's end. Asked from `Animation._plan` on.

        Where the model stops (`stop`, a `listpresence.ModelStops` whose `fact` is the stop
        as a clause), the spans are right up to the stop and nothing after it is known: a
        span open at the stop ends `STOPPED`. The model is run for this at the first ask,
        from authored handles and flags; `presence` runs it again as before, and every
        answer given here is checked against that run (`_check_on_lists`), an internal
        error where they part, until the lens's contract 6 (the model never sees planning)
        makes the second run unneeded. The lens's `at` does not subsume it: `at` answers
        which nodes a handle stands for, this when Manim's lists hold the authored handle;
        a read needing both calls both."""
        if "leaves" not in self.__dict__:
            raise RuntimeError("internal: on_lists is asked before the timeline's intervals are made (ask it from "
                               "Animation._plan on)")
        run = self.__dict__.get("_on_lists_run")
        if run is None:
            from . import listpresence as LP

            run = self.__dict__["_on_lists_run"] = LP.entries(self)
        got = self._on_lists_of(run, handle)
        self.__dict__.setdefault("_on_lists_asked", {})[id(handle)] = (handle, got)
        return got

    def model_reached(self, item: Item, at: str = "begin") -> bool:
        """Whether the scene-list model's run applied the instant `at` ("begin", "setup" or
        "end", `listpresence.Edge`'s) of the timeline item `item` (as played: a wrapper's
        stand-in), in the model's own order: True where the model played the whole timeline
        (no stop), or where its run applied that instant before it stopped, an event that
        changed no list included (a `Remove` of what the lists do not hold). False at the
        stop's own instant and past it, and where it stopped before the timeline (an unported
        class, an owner edit, a `Remove`'s place, the frame limit, two edits with no proven
        order: nothing is applied). While it
        stopped, False also means "the model keys no event to this item": the instants it
        keys are a play's "begin" and "end" at the play's own item, the items of the play's
        direct animations and the item `on_lists`' edges sit on (every `(item, at)` an
        `on_lists` `Edge` can name), a `Succession` member set up mid-play (at a frame) at
        "setup", and the timeline's root at "begin" (where the root is a play itself, that
        play's begin); not a `Succession`'s first member's or a finish-only member's
        "setup", not a member nested deeper in a group (an
        `AnimationGroup`'s members' own begins), a call between plays or a narration. V5's
        `Remove` is always keyed where the model plays it (its own play, a child of the
        root `Sequential`); anywhere else the model stops before the timeline. A read of
        `on_lists` that must tell a stop before an item from one after it asks this, never
        orders items itself. The run is `on_lists`', and every answer is checked against
        `presence`'s as `on_lists`' are (`_check_on_lists`). Asked from `Animation._plan`
        on."""
        from . import listpresence as LP

        if at not in ("begin", "setup", "end"):
            raise ValueError(f"model_reached: `at` is 'begin', 'setup' or 'end', not {at!r}")
        if "leaves" not in self.__dict__:
            raise RuntimeError("internal: model_reached is asked before the timeline's intervals are made (ask it "
                               "from Animation._plan on)")
        run = self.__dict__.get("_on_lists_run")
        if run is None:
            run = self.__dict__["_on_lists_run"] = LP.entries(self)
        got = self._reached_of(run, item, at)
        self.__dict__.setdefault("_reached_asked", {})[(id(item), at)] = (item, at, got)
        return got

    @staticmethod
    def _reached_of(run, item, at: str) -> bool:
        verdicts, _ = run
        return verdicts.stop is None or (id(played(item)), at) in verdicts.reached

    def _on_lists_of(self, run, handle):
        """`on_lists`' answer for `handle` from one run of the model (`listpresence.entries`)."""
        from . import listpresence as LP

        verdicts, spans = run

        def entry(where):
            item, edge = where
            return LP.Edge(self._root_child(item), item, edge)

        stop = None if verdicts.stop is None else LP.ModelStops(verdicts.fact or verdicts.stop, verdicts.stop)
        out = tuple(LP.Span(entry(on), entry(off) if off is not None else (LP.STOPPED if stop else None))
                    for on, off in spans.get(id(handle), ()))
        return LP.OnLists(out, stop)

    def _root_child(self, item: Item) -> Item:
        """The child of the timeline's root `Sequential` that holds `item` (the root's first
        child for the root itself); the root where it is not a `Sequential`. Each as played
        (`played`: a wrapper's stand-in), as the model's events and `places` name items, so
        one child has one identity in every `Edge`."""
        root = self.root_item
        if not isinstance(played(root), Sequential):
            return played(root)
        if item is root or item is played(root):
            return played(played(root).items[0])
        top = {id(root), id(played(root))}
        x = item
        while True:
            place = self.places.get(id(x))
            if place is None or place.parent is None or id(place.parent) in top:
                return x
            x = place.parent

    def _check_on_lists(self, run) -> None:
        """Every answer `on_lists` gave, against the same read on `presence`'s run of the
        model: an internal error naming the handle where they part (a stop's place
        included)."""
        def same(x, y) -> bool:
            if not (isinstance(x, tuple) and isinstance(y, tuple)):
                return x is y  # an item, None or STOPPED (an `Edge` against STOPPED included)
            return len(x) == len(y) and all(a is b or (isinstance(a, str) and a == b) or same(a, b)
                                            for a, b in zip(x, y))

        for handle, early in self.__dict__.get("_on_lists_asked", {}).values():
            late = self._on_lists_of(run, handle)
            if not same(early.spans, late.spans) or (early.stop is None) != (late.stop is None) or (
                    early.stop is not None and str(early.stop) != str(late.stop)):
                name = _name(handle.node) if hasattr(handle, "node") else repr(handle)
                raise RuntimeError(f"internal: on_lists({name}) answered {early!r} while planning and {late!r} at "
                                   "presence: the scene-list model read something planning changed")
        for item, at, early in self.__dict__.get("_reached_asked", {}).values():
            late = self._reached_of(run, item, at)
            if early != late:
                raise RuntimeError(f"internal: model_reached({type(item).__name__}, {at!r}) answered {early} while "
                                   f"planning and {late} at presence: the scene-list model read something planning "
                                   "changed")

    def _suspending(self) -> list:
        """`(id(item), (item, interval))` for every leaf whose clips may suspend a node:
        the leaves, then a Succession's remapped members (what `emit_leaves` writes)."""
        if "leaves" not in self.__dict__:
            raise RuntimeError("internal: the suspending leaves are read before the timeline's intervals are made "
                               "(ask from Animation._plan on)")
        return [(id(a), (a, iv)) for a, iv in self.leaves] + [(id(a), (a, iv)) for *_, a, iv in self.remapped]

    def _suspenders(self, node: Node) -> list:
        """The suspending leaves whose suspension holds `node`, indexed once per compile."""
        index = self.__dict__.get("_suspenders_of")
        if index is None:
            index = self.__dict__["_suspenders_of"] = {}
            for _, (a, _iv) in self._suspending():
                for nid in self._suspended_ids(a):
                    index.setdefault(nid, []).append(a)
        return index.get(id(node), [])

    def _spans(self, item: Item) -> bool:
        """Whether `item` runs over the whole window of the lagged group that holds it: a
        member writing on its own interval from the group's first frame to its last (the
        outermost group's clock, `member_span`)."""
        span = self.member_span.get(id(item))
        return span is not None and span[0] == 0 and span[1] == span[2]

    def _refuse_uncovered(self, node: Node, prop: str, item: Item, other: Item) -> None:
        """Refuses a clip of a followed property that a suspension the tree does not prove
        to match may outlast or overlap in part: Manim holds the property while the
        suspension lasts, which neither a released clip (the expression is back from its
        end) nor the suspender's hold (left out beside a writer it does not order) writes."""
        raise NotImplementedError(
            f"{type(item).__name__} writes {_name(node)}'s {prop}, which follows an expression, while "
            f"{type(other).__name__} suspends its updating over a window the timeline's structure does not "
            f"prove to be the writer's: Manim holds the property while the suspension lasts. Write the two in a "
            f"Sequential, or give {type(item).__name__} the whole window of the group that suspends the node, or "
            "let it suspend updating itself")

    def stepped(self, node: Node, prop: str) -> None:
        """Declares that the updater emitter writes `node.prop` as a stepped track (AD13's
        step clip): the step clip is that property's writer for AD7, so `freeze_unwritten`
        writes no hold on it. Called by the emitter, for each property it steps, from
        `Animation._plan` on and before `freeze_unwritten` plans its holds (a later call is
        an internal error).

        What follows is the emitter's: Manim's suspension of the object is the emitter's
        split of its step clip around `suspension_spans(node, prop)`, each piece's end
        value held until the next piece starts (AD7: a clip's end value is held), which is
        the object frozen and resuming.

        Beside the frame clock's planned `declare_steps(node, span)` (frame_clock="manim",
        part 1 of its plan; not built yet): the same emitter will declare the same
        updaters twice, per node and span before the intervals are made (what makes a
        wait step), and per property here, at planning (what the freeze leaves to it)."""
        if self.__dict__.get("_freeze_planned"):
            raise RuntimeError(f"internal: {_name(node)}'s {prop} was declared stepped after freeze_unwritten "
                               "planned its holds; declare it from Animation._plan on, before the freeze")
        self.__dict__.setdefault("_stepped", set()).add((id(node), prop))

    def live(self, node: Node, prop: str | None, item: Item) -> None:
        """Declares that while `item` plays, `node.prop` stays live (AD7's live case: the
        animation's copies are live and an updater writes the property through its
        argument, so Manim shows the updater's value and not the animation's). `item`'s
        own clips of that property are not written (`released` answers that it writes
        nothing there), a member's of `item` included, the freeze holds nothing on it for
        `item`, and `item` is no suspension of it (`suspension_spans`). Called by the
        updater emitter, only by declaration (the compile never infers it), from
        `Animation._plan` on and before the leaves' clips are written (a later call is an
        internal error); a declaration for an item that does not write the property
        changes nothing but its suspension.

        With `prop` None, the declaration is the carrier's: the updaters `node` carries run
        through `item` (its copies run them), so `item` is no suspension in
        `suspension_spans(node, None)`, the split of a step that writes something else;
        `released` and the freeze, which ask of a property, do not read it. A declaration
        for a property says as much of the carrier (live copies run all its updaters), so
        `suspension_spans(node, None)` drops that item too."""
        if self.__dict__.get("_leaves_emitting"):
            what = "updaters" if prop is None else prop
            raise RuntimeError(f"internal: {_name(node)}'s {what} was declared live for {type(item).__name__} after "
                               "the leaves' clips began to be written; declare it from Animation._plan on, before "
                               "emit_leaves")
        self.__dict__.setdefault("_live", set()).add((id(node), prop, id(item)))

    def _is_live(self, node: Node, prop: str | None, item: Item) -> bool:
        """Whether `item`, or an item that holds it, declared `node.prop` live (`live`); with
        `prop` None, any property of `node`."""
        live = self.__dict__.get("_live")
        if not live:
            return False
        scope = {id(x) for x in (item, *self._ancestors(item))}
        if prop is None:
            return any(nid == id(node) and xid in scope for nid, _, xid in live)
        return any((id(node), prop, xid) in live for xid in scope)

    def freeze_unwritten(self) -> None:
        """Holds the followed properties a suspending leaf's frozen nodes have and it does
        not write, planned over all leaves together so each property has one writer at any
        instant (`_freeze_plan`), each a released hold over its gap (`_gaps`). A property
        declared `stepped` is not held: its freeze is the emitter's split around
        `suspension_spans`.

        The plan: each suspending leaf of a frame or more that holds the node, unless the
        node is read-only and the leaf is not its owner's (`_suspends`, the leaves
        `suspension_spans` takes), freezes the followed properties (`_followed`; `z_index`
        never) of that node that it does not write, unless an author's clip of the property
        is not ordered against it, or the emitter declared it `live` for that leaf. Leaves
        the tree does not order against one another are grouped (connected groups, after
        the leaves above are dropped): one leaf's gap is its own interval; a group whose
        leaves provably start together shares one gap from that start to the latest of
        their ends (an interval the solve puts at the earliest it may); a group whose
        starts the tree does not prove equal has no gap (the property follows its
        expression meanwhile, a named difference)."""
        self.__dict__["_freeze_planned"] = True
        stepped = self.__dict__.get("_stepped", set())  # the emitter's split is their freeze (`stepped`)
        for (nid, prop), (n, holds) in self._freeze_plan().items():
            if (nid, prop) in stepped:
                continue
            target, tprop = (self.predicates[nid], "value") if prop == "visible" and nid in self.predicates \
                else (n, prop)
            for items, during in self._gaps(n, prop, holds):
                self.current = items[0]
                self._enroll(target)  # a hold is not an authored change (`_wrote`), but its node is restored
                self._exprs(target.progress(tprop, lambda p, *cur: cur, during=during, release=True,
                                            site=items[0].site))
        self.current = None

    def suspension_spans(self, node: Node, prop: str | None = None) -> list[tuple[tuple[Item, ...], T.Interval]]:
        """Where Manim's suspension holds `node`'s updaters still (AD7), clustered: each
        span with the suspending items it stands for, in timeline order (each cluster by
        its first item; leaves of two clusters are ordered by the tree, `_before`). What
        the emitter splits a step clip of `node.prop` around (`stepped`), and, with `prop`
        None, the step of an updater `node` carries that writes something else (another
        object, or a value kept in Python).

        The leaves: every suspending leaf of a frame or more whose suspension holds the
        node (`suspenders`), the leaves that write the property included, unless the node
        is read-only and the leaf is not its owner's (`_suspends`), less those the emitter
        declared `live` for `node.prop` (with `prop` None, for any property of the node).
        They are clustered by the freeze's own code (`_clusters`, `_gap`): one leaf's span
        is its own interval; leaves the tree does not order against one another that
        provably start together share one span from that start to the latest of their
        ends; a cluster whose starts the tree does not prove equal has no span. The freeze
        (`freeze_unwritten`) is the same leaves under its own filter (a followed property
        the leaf does not write, `z_index` never), clustered by the same code.

        Asked from `emit_leaves` on, once `live` is closed: it reads no writer, so any
        hook after that may ask it. The same span is the same interval each time it is
        asked; an interval of its own, not the freeze's (a stepped property has no hold)."""
        if not self.__dict__.get("_leaves_emitting"):
            raise RuntimeError("internal: suspension_spans is asked before `live` is closed (ask it from "
                               "emit_leaves on: Animation.emit, Mobject._emit_updaters, Animation._check)")
        ids = self._suspender_ids(node)
        holds = [(a, iv) for a, iv in self.suspending if id(a) in ids and self._suspends(a, iv, node)
                 and not self._is_live(node, prop, a)]
        spans = list(self._clustered(("suspension", id(node), prop), holds))
        # `_clustered` gives the clusters as they close and `suspending` lists a remapped
        # Succession's members last: neither is the timeline's order, which a split needs.
        return sorted(spans, key=cmp_to_key(lambda x, y: -1 if self._before(x[0][0], y[0][0]) else 1))

    def _suspends(self, item: Item, iv, node: Node) -> bool:
        """Whether `item`, a suspending leaf over `iv` that holds `node` (`suspended`), takes
        part in its suspension: an interval of a frame or more, and the node not read-only
        unless the leaf writes as its owner (`_foreign_to`: its follow is the owner's to
        hold). The leaves `suspension_spans` and the freeze both start from."""
        return id(iv) not in self.brief and not self._foreign_to(node, item)

    def _gaps(self, node: Node, prop: str, holds: list):
        """The freeze's gaps for one property's `[(item, interval)]` (`_clustered`), one
        group at a time: the freeze writes each hold before the next group's interval is
        made, as it did before the plan was shared; an interval per property."""
        return self._clustered((id(node), prop), holds)

    def _clustered(self, key: tuple, holds: list):
        """`[(item, interval)]` in connected groups of leaves the tree does not order against
        one another (`_clusters`), each with its interval (`_gap`), lazily, the interval made
        once per compile for `key` and the group's leaves; a group with none is skipped."""
        made = self.__dict__.setdefault("_freeze_gaps", {})
        for cluster in _clusters(holds, lambda x, y: not self._ordered(x[0], y[0])):
            k = (*key, *(id(item) for item, _ in cluster))
            if k not in made:
                made[k] = self._gap(cluster)
            if made[k] is not None:
                yield tuple(item for item, _ in cluster), made[k]

    def _ordered(self, x: Item, y: Item) -> bool:
        return self._before(x, y) or self._before(y, x)

    def _freeze_plan(self) -> dict:
        """`(id(node), prop) -> (node, [(item, interval)])`: the suspending leaves that
        freeze each followed property, in the order of `suspending` (`freeze_unwritten`).
        Asked once the leaves' writers are all written, as the freeze is."""
        live = self.__dict__.get("_live", set())
        plan: dict[tuple, tuple] = {}
        for item, iv in self.suspending:
            for n in self.suspended(item):
                if not self._suspends(item, iv, n):  # brief, or a read-only node's follow (its owner's)
                    continue
                for prop in _followed(n):
                    if prop == "z_index" or (live and self._is_live(n, prop, item)):
                        continue
                    writers = self.leaf_writers.get((id(n), prop), ())
                    if any(w is item for w in writers) or any(not self._ordered(w, item) for w in writers):
                        continue
                    plan.setdefault((id(n), prop), (n, []))[1].append((item, iv))
        return plan

    def _gap(self, cluster: list):
        """The interval one group of unordered suspending leaves freezes over (`_clustered`),
        or None where their starts are not proved equal."""
        if len(cluster) == 1:
            return cluster[0][1]
        starts = {self.canonical(_Event(1.0, iv, "start", item, 0)) for item, iv in cluster}
        if len(starts) > 1:
            return None
        site = cluster[0][0].site
        during = self.core.beat(0, min=0, max=T.Flicks(INT64_MAX), weight=0, label="suspension", site=site)
        self.core.constrain(cluster[0][1].start, during.start, lo=0, hi=0, label="suspension", site=site)
        for _, iv in cluster:  # the latest end: the earliest solve puts it there
            self.core.constrain(iv.end, during.end, lo=0, label="suspension", site=site)
        return during

    def _seat(self, g, frames: int, members, ordered: bool = False) -> None:
        """Where each of `g`'s members starts in `g` (a Succession, `ordered`: each member
        after the ones before it; or a lagged group's Succession branch from its lag, beside
        the group's other members), in frames, and where it ends (None: not asked), and `g`'s
        frames: read by `_cleanup_after`."""
        seats = self.__dict__.setdefault("_seats", {})
        self.__dict__.setdefault("_seat_frames", {})[id(g)] = frames
        for a, b0, b1 in members:
            seats[id(a)] = (g, b0, b1, ordered)

    def _cleanup_after(self, a):
        """The item whose clean-up removes `a`, a member of a Succession at any depth (the
        outermost Succession or group holding it, presence's `_walk_presence`), where that
        clean-up comes after `a`'s own end: by the frames of the clocks that place them
        (`_seat`), or because that item's length is elastic (the solve may end it later).
        None where `a` is no Succession member, or its clean-up is its own end (a last member
        of a Succession that ends with it, and the Succession the last of its own, ...)."""
        seats = self.__dict__.get("_seats", {})
        if id(a) not in seats or seats[id(a)][2] is None:
            return None
        end, x, root = seats[id(a)][2], a, None
        while id(x) in seats:
            up, at, _, _ = seats[id(x)]
            if x is not a:
                end += at
            x = root = up
        if end < self.__dict__["_seat_frames"][id(root)] or root.length[0] != "fixed":
            return root
        return None

    @staticmethod
    def _own_end(c: Change):
        """`end(current)`, what the animation that writes `c`'s property last leaves at its
        own end (its own `value(1, current)`, what Manim's `finish()` leaves), where its finish
        is a remover's restore (FadeOut's `interpolate(0)`, ShowPassingFlash's whole paths,
        FadeTransform's source); else None. `c` is that animation's own change, or a group's
        composing its members' (`Change.by`), whose last member is asked again for its change
        of the property: never the group's composed value, which a rate function turning back
        takes elsewhere at its progress 1."""
        if not c.by:
            return None if c.finish is None else (lambda cur: tuple(c.value(1.0, cur)))
        last = played(c.by[-1])
        own = [x for x in last.changes() if x.node is c.node and x.prop == c.prop] \
            if isinstance(last, Animation) else []
        if len(own) != 1 or own[0].finish is None or own[0].by:
            return None
        return lambda cur, o=own[0]: tuple(o.value(1.0, cur))

    def _path(self, item) -> tuple:
        """`item`'s place in the timeline: its index in each item holding it, from the root
        down; inside one group, the order Manim cleans its members up in."""
        out, x = [], item
        while x is not None:
            place = self.places[id(x)]
            out.append(place.index)
            x = place.parent
        return tuple(out[::-1])

    def _emit_restores(self) -> None:
        """Writes the restores `change` (and a folded run) moved to their member's clean-up
        (`_Restore`), once every clip is written. Per node, property and clean-up, the last
        member in clean-up order alone writes one (Manim's `clean_up_from_scene` runs each
        member's in member order, so the last restore is what holds): one instant of no
        length at the clean-up item's solved end, where presence removes the node. Its value
        is the member's finish of the value the member began from. A member of positive
        length takes that value by capture: trackers of its own (`_capture`) read the
        property at the member's start, with a captured read, which leaves out the member's
        own clip (a clip of positive length starting there) and takes every other write
        there (a clip ending there, a writer beside it). A member of no length cannot be
        captured at its own instant (a capture there takes clips of no length that end
        then, its own), so its begin is `held` at compile; where that is not a number known
        at compile, the member keeps the restore at its own end (`_Restore.flip` not taken:
        its emission unchanged), a limit. Two restores of no length that are not the last
        keep theirs at their own end too.

        The instant against other clips of the property at that frame, by the release's runs
        (docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/removers_review.out): a clip
        that ends there (E6, a FadeIn of the node in another branch of its group) ends before
        it, and the restore holds from the clean-up, as Manim's clean-ups run after every
        member's `finish()`; a clip that starts there (E1, a later play's FadeIn; E5, an
        `.animate` after an Add) starts after it and from it (its current value resolves to
        the restore, the latest writer ending at its start), as the release's begins from the
        restored mobject; of two restores of one property at one clean-up the last member's
        holds (E4). A property that is not followed holds the member's end value across the
        stretch and the restore from the clean-up. A followed one's clip is released on the
        member's own interval, so it has no restore to move: its follow resumes from the
        member's end, as the release's updater does, and a follower of the node reads that
        follow across the stretch and at the clean-up (case 3: FadeOut(sq, shift=UP) of a node
        that follows another, its follower drawn as with the restore at FadeOut's own end).
        """
        pending = list(self.__dict__.get("_restores", ()))
        made: dict = {}  # id(member) -> restores written for it, to name its trackers
        for r in pending:
            key = (id(r.node), r.prop, id(r.root))
            if self._last_restore(key) is not r:
                continue  # a later member's restore holds at that clean-up
            self.current = r.a
            k = made[id(r.a)] = made.get(id(r.a), -1) + 1
            if r.zero:
                begin = r.begin()
                value = None if begin is None else _numbers(tuple(r.finish(begin)),
                                                            getattr(type(r.node), r.prop).components)
                if value is None:  # not known at compile: its restore stays at its own end
                    rec = self.__dict__["_restore_keys"].pop(key)
                    self.written[(id(r.node), r.prop)].remove(rec)
                    del self.__dict__["_restore_records"][id(rec)]
                    self._pending_restore(r, -1)
                    continue
                r.flip()
                self._write_restore(r, value)
            else:
                self._write_restore(r, tuple(r.finish(self._capture(r, k))))
        self.current = None

    def _pend_restore(self, r) -> None:
        """Queues restore `r` for `_emit_restores`, and records once per node, property and
        clean-up item the restore's end for `held` (`_restore_value`), at that item: what
        holds once it ends, which a later animation's reads at compile (a morph's opacity)
        take before the instant is written."""
        self.__dict__.setdefault("_restores", []).append(r)
        key = (id(r.node), r.prop, id(r.root))
        keys = self.__dict__.setdefault("_restore_keys", {})
        if key in keys:
            return
        rec = keys[key] = (r.root, (r.root,), lambda cur, key=key: self._restore_value(key), _current)
        self.written.setdefault((id(r.node), r.prop), []).append(rec)
        self.__dict__.setdefault("_restore_records", {})[id(rec)] = r.root
        self._pending_restore(r, 1)

    def _pending_restore(self, r, by: int) -> None:
        """Counts the restore records of `r`'s property whose instant is not written yet (`held`)."""
        pending = self.__dict__.setdefault("_pending_restores", {})
        pending[(id(r.node), r.prop)] = pending.get((id(r.node), r.prop), 0) + by

    def _last_restore(self, key):
        """Of the restores queued for one node, property and clean-up item, the last member's
        in clean-up order, which holds there."""
        rs = [r for r in self.__dict__.get("_restores", ()) if (id(r.node), r.prop, id(r.root)) == key]
        return max(rs, key=lambda r: self._path(r.a))

    def _restore_value(self, key):
        """The components the restore of `key` writes, where known at compile (`held`)."""
        r = self._last_restore(key)
        if r.zero:
            begin = r.begin()
            return None if begin is None else tuple(r.finish(begin))
        return self._restored(r)

    def _capture(self, r, k: int) -> tuple:
        """Reads of the components of `r.node.r.prop` as they were where member `r.a`
        began: trackers of its own (two components each), each with one clip over the
        member's own interval whose value is the property read captured at its start. A
        tracker's key is the member's place in the timeline (its key, else its path), the
        restore's number among the member's and the pair's, so two compiles agree. They are
        put on the scene with the trackers the scene reads (`trackers`, after presence): no
        scene list, presence or paint order has them, and no writer of a handle is theirs."""
        from palladion.core import Tracker

        a, node, prop = r.a, r.node, r.prop
        name = a.key or "timeline" + "".join(f"/{i}" for i in self._path(a))
        n = getattr(type(node), prop).components
        begin: list = []
        for j in range(0, n, 2):
            comps = tuple(range(j, min(j + 2, n)))
            t = Tracker(key=f"{name}.restore{k}.{j // 2}", label=f"{prop} of {_name(node)} where {type(a).__name__} "
                                                                f"begins")
            t.site = a.site
            t.progress("value", lambda p, *cur, comps=comps: tuple(node.read(prop, i, captured=True) for i in comps)
                       + (0.0,) * (2 - len(comps)), during=r.interval, site=a.site)
            begin.extend(t.read("value", i, captured=True) for i in range(len(comps)))
        return tuple(begin)

    def _restored(self, r):
        """The restore's components known at compile (`_restore_value`): the member's finish
        of what it began from, None where that is not a number known at compile."""
        begin = self.held(r.node, r.prop, at=r.a)
        return None if begin is None else tuple(r.finish(begin))

    def _write_restore(self, r, value: tuple) -> None:
        """Restore `r` as one instant of no length at its clean-up item's solved end, of
        `value` (its record for `held` is `_pend_restore`'s)."""
        site = r.a.site
        step = self.core.beat(0, label="restore at clean-up", site=site)
        self.core.constrain(self.intervals[id(r.root)].end, step.start, lo=0, hi=0, label="restore at clean-up",
                            site=site)
        self._exprs(r.node.progress(r.prop, lambda p, *cur: value, during=step, site=site))
        self._pending_restore(r, -1)

    def change(self, c: Change, interval, *, own: Change | None = None, hold: dict | None = None) -> None:
        """Writes `c` over `interval`: a tween where it is one, else a clip of progress and
        of the value at the start (AD7), at the author's line of the animation; released
        where it suspends a followed property. A Succession member that is a remover, whose
        clean-up comes after its own end (`_cleanup_after`), ends on its own end value there,
        and its restore (its finish) is written at the clean-up (`_emit_restores`): Manim
        restores it inside `clean_up_from_scene`, with its removal, and until then it shows
        what its `finish()` left; not where a later write of the paint may come, which that end
        value would hide (`_may_show_later`), nor for a member of no length whose begin is not
        known at compile: there the restore stays at its own end, today's emission. `own`:
        the animation's own change where `c` maps it (a Succession member on the group's
        clock), whose end value that is (`_own_end`).
        `hold`: given by a caller that moves restores itself (a folded run), which `change`
        then leaves alone; `hold["retrace"]()` traces the clip again."""
        node = c.node
        if _draws_nothing(node):
            return
        self._touch(node)
        release = self.released(node, c.prop, interval)
        if release is None:
            return
        self._wrote(node, c.prop, c.stretches, c.from_scene, c.chain, deepens=c.deepens,
                    planar=c.tween is not None and _about_out(c.tween[0]) and _about_out(c.tween[1]), by=c.by)
        site = self.current.site if self.current is not None else None
        if c.tween is not None:
            start, end, rate = c.tween
            clip = node.tween(c.prop, start=start, to=end, during=interval, rate=rate, release=release, site=site)
            self._exprs(clip)
            self._clip_written(node, c.prop, c.by, None if release else _tween_end(start, end, rate, c.prop),
                               begin=_tween_at(FROM_CURRENT if start is None else start, end, rate, c.prop, 0.0))
            return
        prop = getattr(type(node), c.prop)
        n = prop.components

        finish = c.finish
        moves = {} if hold is None else hold  # "end": what it ends on where its restore is moved
        moved = None
        if finish is not None and not release and hold is None and self.current is not None:
            moved = self._move_restore(own if own is not None else c, interval)
            if moved is not None and not moved[2]:
                moves["end"] = moved[1]

        def fn(p, *cur):
            out = tuple(c.value(p, cur))
            if finish is not None:  # the clip ends on what finish() leaves (its end value is at p = 1)
                at_end = moves["end"](cur) if "end" in moves else finish(cur)
                out = tuple(_select_end(p, f, v) for f, v in zip(at_end, out, strict=True))
            if len(out) != n:
                raise ValueError(f"{type(self.current).__name__}: a change of {c.prop} has {n} component(s), not "
                                 f"{len(out)}")
            return out

        clip = self._exprs(node.progress(c.prop, fn, during=interval, release=release, site=site))
        self._clip_written(node, c.prop, c.by, None if release else (lambda cur: fn(1.0, *cur)))

        def retrace():
            clip.expr = X.trace(fn, 1 + n)
            self._exprs(clip)

        moves["retrace"] = retrace
        if moved is not None:
            root, end, zero = moved
            a = played(self.current)
            flip = (lambda: (moves.__setitem__("end", end), retrace())) if zero else None
            self._pend_restore(_Restore(a, root, node, c.prop, finish, interval, zero,
                                        begin=(lambda: self.held(node, c.prop, at=a)) if zero else None, flip=flip))

    def _move_restore(self, c: Change, interval):
        """`(clean-up item, own end value, of no length)` where the animation being written is a
        Succession member that is a remover whose clean-up comes after its own end, written
        on its own interval; else None (its restore stays at its own end)."""
        a = played(self.current)
        if interval is not self.intervals.get(id(a)):
            return None
        target = self._restore_target(a, c)
        if target is None:
            return None
        _, b0, b1, _ = self.__dict__["_seats"][id(a)]
        return (*target, b1 == b0)

    def _restore_target(self, a, c: Change):
        """`(clean-up item, own end value)` where member `a`'s change `c` carries a remover's
        restore that moves to its clean-up (`_cleanup_after`, `_own_end`) and nothing may draw
        what its end value would hide (`_may_show_later`), else None: the one place both
        `change` and a folded run ask."""
        root = self._cleanup_after(a)
        if root is None:
            return None
        end = self._own_end(c)
        if end is None or self._may_show_later(a):
            return None
        return root, end

    def _may_show_later(self, a) -> bool:
        """Whether, in the play holding member `a`, a write of a paint opacity (`fill_opacity`,
        `stroke_opacity`: what `set_fill`, `set_stroke`, `set_opacity` and a colour's alpha
        write) of a node `a` animates (its handles' families, and every node under them) may
        come other than before `a` begins. A remover's end value is on a node's own `opacity`
        (FadeOut's, a factor on its paint), and in Manim a later write of the paint takes over
        from it, as both are the one opacity there: held to the clean-up here, it would hide
        that write, so where one may come the restore stays at the member's own end, today's
        emission. A write of the `opacity` itself (a FadeIn) takes over at its start and does
        not count. Fails toward today: True where it is not known, as each of these is:
        - a leaf of the play the tree does not prove ends before `a` begins (`_before`; a
          leaf of another branch of a Parallel or group is not proved), other than `a`
          itself, whose handles' families reach those nodes, and which either is not known
          to write only its changes (it writes clips of its own, or emits otherwise), or whose
          changes cannot be asked or write such a property of one of them;
        - an updater stepping (`stepped`), or a follow or live expression (`_follows`)
          writing, such a property of one of them.
        A leaf whose handles reach none of them writes none of them. Asked once per member,
        before any of its clips is written; it only chooses between the two emissions."""
        cache = self.__dict__.setdefault("_shows_later", {})
        if id(a) not in cache:
            cache[id(a)] = self._paint_may_follow(a)
        return cache[id(a)]

    def _paint_may_follow(self, a) -> bool:
        from palladion.mobject.animate import AnimationBuilder
        from palladion.mobject.handle import family_nodes

        from .presence import _subtree

        def reach(item) -> set | None:  # the nodes an item's handles stand for and all under them
            try:
                return {id(m) for h in family_nodes(item._handles(), type(item).__name__) for m in _subtree(h)}
            except Exception:  # noqa: BLE001 (not known: counts)
                return None

        mine = reach(a)
        if mine is None:
            return True
        stepped = self.__dict__.get("_stepped", set())
        for h in family_nodes(a._handles(), type(a).__name__):
            for n in _subtree(h):
                for prop in _PAINT_OPACITY:
                    if hasattr(type(n), prop) and ((id(n), prop) in stepped or _follows(n, prop)):
                        return True
        play = a
        while self.places[id(play)].parent is not None and not isinstance(self.places[id(play)].parent, Sequential):
            play = self.places[id(play)].parent
        for leaf in _leaves(play):
            if leaf is a or not hasattr(leaf, "_handles") or self._before(leaf, a):
                continue
            theirs = reach(leaf)
            if theirs is None:
                return True
            if not theirs & mine:
                continue
            if not isinstance(leaf, Animation) or leaf._writes_own_clips() or \
                    type(leaf).emit not in (Animation.emit, AnimationBuilder.emit):
                return True
            try:
                changes = leaf.changes()
            except Exception:  # noqa: BLE001 (not known: counts)
                return True
            if any(c.prop in _PAINT_OPACITY and id(c.node) in mine for c in changes):
                return True
        return False

    def tween(self, node: Node, prop: str, **kw):
        """A tween on `node` for the animation being compiled, at its author's line.
        `during` is an interval or a `Clock`: on a clock, the tween is written over its
        interval, its rate given the animation's progress there (`Clock.progress`)."""
        clock = kw["during"] if isinstance(kw["during"], Clock) else None
        if clock is not None:
            kw["during"], kw["rate"] = clock.interval, _rate_on(clock, kw.get("rate"))
        if _draws_nothing(node):
            return None
        self._touch(node)
        release = self.released(node, prop, kw["during"])
        if release is None:
            return None
        self._wrote(node, prop, planar=_about_out(kw.get("start", FROM_CURRENT)) and _about_out(kw.get("to")),
                    additive=bool(kw.get("additive")))
        clip = self._exprs(node.tween(prop, site=self.current.site, release=release, **kw))
        if clock is not None:
            self._on_clock(clock, node, prop, clip, additive=bool(kw.get("additive")))
        self._clip_written(node, prop, (), None if release or kw.get("additive")
                           else _tween_end(clip.start, clip.end, kw.get("rate"), prop),
                           begin=None if kw.get("additive") else _tween_at(clip.start, clip.end, kw.get("rate"), prop,
                                                                           0.0))
        return clip

    def spring(self, node: Node, prop: str, **kw):
        if _draws_nothing(node):
            return None
        self._touch(node)
        release = self.released(node, prop, kw["during"])
        if release is None:
            return None
        self._wrote(node, prop)
        clip = self._exprs(node.spring(prop, site=self.current.site, release=release, **kw))
        self._clip_written(node, prop, (), None)  # where a spring settles is the build's
        return clip

    def warp(self, node: Node, fn, *, during, **kw):
        """A warp of `node`'s geometry (`fn(p, x, y) -> (x', y')`, the core's `warp`) for
        the animation being compiled, at its author's line: recorded as `tween` and
        `spring` record theirs, released where it suspends followed geometry, nothing
        written over an interval of no frames. A node with no geometry is refused, naming
        the animation. `during` is an interval or a `Clock`: on a clock, the warp is
        written over its interval (the points captured at its start) and `fn` is given
        the animation's progress there (`Clock.progress`)."""
        clock = during if isinstance(during, Clock) else None
        if clock is not None:
            during, fn = clock.interval, _on(clock, fn)
        if not hasattr(node, "warp"):
            raise TypeError(f"{type(self.current).__name__}: a {node.type_name} node has no geometry to warp")
        if _draws_nothing(node):
            return None
        self._touch(node)
        release = self.released(node, "geometry", during)
        if release is None:
            return None
        self._wrote(node, "geometry")
        clip = self._exprs(node.warp(fn, during=during, release=release, site=self.current.site, **kw))
        if clock is not None:
            self._on_clock(clock, node, "geometry", clip)
        self._clip_written(node, "geometry", (), None)
        return clip

    def _on_clock(self, clock: Clock, node: Node, prop: str, clip, additive: bool = False) -> None:
        """Checks `clip`, written on a lagged group's clock, as the core built it. One whose
        window is not the whole clock reading live state (a read not captured, the scene's
        time) is refused: Manim holds what the member wrote outside its window, which a
        clip over the group's interval evaluating its reads at every instant cannot read
        back, as a group's change refuses (`AnimationGroup._holds`). A capture is offered
        where the clip can hold one (a warp's map; a tween's endpoint cannot). A member's
        absolute clip on its group's clock is recorded, to be checked against every other
        clip of the property once all are written (`_check_clocked`)."""
        from .composition import _reads_live

        item = self.current
        exprs = [x for v in (clip.start, clip.end, clip.rate, *clip.expr) for x in _values(v)]
        if (clock.start, clock.end) != (0, 1) and _reads_live(exprs):
            capture = ("read the value captured (`node.read(prop, component, captured=True)`, its value at the "
                       "group's start), or " if clip.kind == "warp" else "")
            raise NotImplementedError(
                f"{type(item).__name__} writes {_name(node)}'s {prop} on its lagged group's clock from state it reads "
                "live, and Manim holds what a member wrote outside its window (before it, what it wrote at the "
                "group's start; after, what it wrote last), which a clip over the group's interval cannot read back: "
                f"{capture}give the member the group's whole window, or put it beside the group in a Parallel")
        if not additive and id(item) in self.member_group and clock.interval is not self.intervals.get(id(item)):
            self.clock_writes.append((node, prop, item, self.member_group[id(item)]))

    def _check_clocked(self) -> None:
        """Refuses an absolute clip of a property that overlaps a member's clip of it on its
        lagged group's clock, which covers the group's whole interval whatever the member's
        window: a sibling member's, the group's own (its members' changes), another clip of
        the member's, or a writer the tree does not order against the group. The engine
        holds one absolute clip of a property at a time (PROPERTY_CONFLICT)."""
        for node, prop, m, g in self.clock_writes:
            writers = self.absolute_writers.get((id(node), prop), [])
            mine = sum(1 for w in writers if w is m)
            for w in [m] * (mine - 1) + [w for w in writers if w is not m]:
                if w is m or not (self._before(w, g) or self._before(g, w)):
                    raise NotImplementedError(
                        f"{type(m).__name__} writes {_name(node)}'s {prop} on its lagged group's clock, a clip over "
                        f"the group's whole interval whatever its window, and {type(w).__name__} writes it too while "
                        "that interval lasts, where the engine holds one clip of a property at a time: play them one "
                        "after the other in a Succession or a Sequential, so each has its own interval")

    def _assign_during(self) -> None:
        """Each animation's own interval (`Animation.during`), before any is asked anything."""
        for it in self.items:
            if isinstance(it, Animation):
                it.during = None
        for a, iv in self.leaves:
            a.during = iv
        for *_, a, iv in self.remapped:
            a.during = iv
        for a, iv in self.member_clips:
            a.during = iv

    def _clip_written(self, node: Node, prop: str, by: tuple, end, begin=_current) -> None:
        """Records a clip written on `node.prop` for `held`: the leaf it is written over,
        its authors, `end(current) -> components` (None where its end is not known at
        compile), and `begin(current)`, the value it starts from (the current value by
        default; a tween's under its rate; None where it is not known: an additive tween's)."""
        self.written.setdefault((id(node), prop), []).append((self.current, tuple(by) or (self.current,), end,
                                                              begin))

    # -- what an animation's hooks ask (`Animation._plan`, `Animation._check`) ------------
    def _hooks(self, name: str) -> None:
        """Asks every animation of the tree, each lagged group and each of its members, in
        authored order, its hook `name` with this compiler."""
        for it in self.items:
            if isinstance(it, Animation):
                getattr(it, name)(self)

    def _updaters(self, name: str) -> None:
        """Hands the updater emitter every handle the scene and its timeline reach, in
        Manim's update order (`reachable`: the scene's handles in `scene.mobjects` order,
        each before its members), once per compile per phase, through the handle class's
        hook `name` (`Mobject._plan_updaters`, before the leaves' clips are written, where
        `stepped` and `live` are declared; `Mobject._emit_updaters`, after them, where
        `writers` is known). The SDK's hooks do nothing; the emitter fills them, so the
        timeline imports nothing of it."""
        from palladion.mobject.handle import Mobject
        from palladion.mobject.membership import reachable

        handles = self.__dict__.get("_reached")
        if handles is None:
            handles = self.__dict__["_reached"] = reachable(list(self.s._handles) + self.s._timeline_handles())
        getattr(Mobject, name)(self, list(handles))

    def _settle_forms(self) -> None:
        """Asks each handle the scene reaches that settles its form once the clips are
        written (`_settle_form(compiler)`: a NumberPlane picks its lattice or Manim's fixed
        lines, V7), once per compile, in `reachable` order, before presence reads the
        authored bases. The contract: `_settle_form` sets only base values of nodes the
        handle already owns (their visibility, their opacity, which of its existing children
        draw); it adds no node, writes no clip and changes no membership. It runs inside
        `wire`'s transaction, so what it sets goes with the compile."""
        from palladion.mobject.membership import reachable

        for h in reachable(list(self.s._handles) + self.s._timeline_handles()):
            settle = getattr(h, "_settle_form", None)
            if settle is not None:
                settle(self)

    def _check_conditioning(self) -> None:
        """The scene's generated requests' conditioning frames against the timeline (anchors
        placed, frames on the grid, no ring the structure proves): `generation`'s."""
        if getattr(self.s, "generated", None):
            from palladion.generation.generation import check_conditioning

            check_conditioning(self)

    def _write_generated(self) -> None:
        """The placed generated videos' records, in declaration order: `generation`'s."""
        if getattr(self.s, "generated", None):
            from palladion.generation.generation import write_records

            write_records(self)

    def before(self, a: Item, b: Item) -> bool:
        """Whether `a` is proved to end no later than `b` starts by the timeline's structure
        alone (see `_before`): what an animation's check orders two items by. Both are
        items of this timeline."""
        return self._before(a, b)

    def clock(self, item: Item) -> Clock:
        """The clock `item`'s own clips run on (`Clock`): for a member of a lagged group
        that writes clips of its own (its `_write_clips` is handed its own interval), the
        outermost group's, with the member's exact window on it; else `item`'s own
        interval, with the window (0, 1). Pass it as `during` to `warp` and `tween`, and
        make a node that captures at its start (a `Morph`) `during=clock.interval`."""
        got = self.member_clock.get(id(item))
        if got is not None:
            return got
        iv = self.intervals[id(item)]
        flicks, f = self.fixed_flicks.get(id(iv)), self.core.frame
        return Clock(iv, frames=None if flicks is None or flicks % f else flicks // f)

    def may_change_during(self, node: Node, item: Item) -> bool:
        """Whether `node` may change while `item` plays, decided from the tree before any
        clip is written, conservatively: True when another animation the tree does not
        prove to end before `item` starts or to start after it ends carries `node`, or a
        node that draws it, among its subjects' families' nodes, or when a transform
        property of `node` or of a node that draws it follows an expression (`always`, a
        live read); else False. `item`'s own groups and members are not "another". For a
        member of a lagged group the window runs from the group's start, where its captured
        reads are taken (one clip of the group), to its end: every other member of the group
        counts, whatever its lag; a `Succession`'s member starts its own clip, after the one
        before it."""
        chain = []
        n = node
        while n is not None:
            chain.append(n)
            n = n.parent
        if any(_follows(x, prop) for x in chain for prop in ("translation", "rotation", "angle", "scale")):
            return True
        ids = {id(x) for x in chain}
        mine = set()  # item, the groups that hold it and the members it holds
        x = item
        while x is not None:
            mine.add(id(x))
            x = self.places[id(x)].parent
        subjects = self.__dict__.setdefault("_subject_ids", {})
        for other in self.items:
            if not isinstance(other, Animation) or id(other) in mine or self._holds(item, other) \
                    or self._before(other, item) or self._before(item, other):
                continue
            if id(other) not in subjects:
                subjects[id(other)] = {id(x) for x in other.subjects()}
            if subjects[id(other)] & ids:
                return True
        return False

    def _holds(self, outer: Item, inner: Item) -> bool:
        x = self.places[id(inner)].parent
        while x is not None:
            if x is outer:
                return True
            x = self.places[id(x)].parent
        return False

    def writers(self, node: Node, prop: str) -> list[Animation]:
        """The animations whose clips write `node.prop`, in the order they were emitted: a
        leaf's own, and of a lagged group's clip the members whose changes it composes.
        Known once every clip is written (in `Animation._check`); presence and paint order,
        written after, are not among them."""
        return list(dict.fromkeys(self.authors.get((id(node), prop), ())))

    def held(self, node: Node, prop: str, *, at: Item) -> tuple[float, ...] | None:
        """The components `node.prop` holds when `at` starts, read from the clips written
        (in `Animation._check`): the base, then the end of each clip the tree proves to end
        before `at` starts, in that order. None when that is not a number known at compile:
        an expression, a clip the tree does not order against `at` or against another one
        before it, a clip whose end is not a number (a spring, an additive tween, a value
        reading the engine's state), or a clip on the property this compile did not write.
        `at`'s own clips (and a group's clip `at` alone writes) are not before it."""
        recs = self.written.get((id(node), prop), [])
        p = getattr(type(node), prop)
        pending = self.__dict__.get("_pending_restores", {}).get((id(node), prop), 0)  # restores recorded, unwritten
        if len(node.clips(prop)) + pending != len(recs):  # a clip this compile did not write
            return None
        value = _numbers(node.base(prop), p.components)
        if value is None:
            return None
        before = []
        restores = self.__dict__.get("_restore_records", {})
        for k, rec in enumerate(recs):
            leaf, by, end, _ = rec
            if leaf is at or by == (at,):
                continue
            root = restores.get(id(rec))
            if root is not None and (at is root or self._holds(root, at)):
                continue  # a restore at the clean-up of an item holding `at`: after it
            if self._before(leaf, at):
                before.append((k, leaf, end, root is not None))
            elif not self._before(at, leaf):
                return None

        def ordered(x, y) -> bool:  # x before y; a restore after what the item it cleans up holds
            return self._before(x[1], y[1]) or (y[3] and not x[3] and self._holds(y[1], x[1]))

        for i, a in enumerate(before):  # each pair ordered: a chain, in the tree's order
            for b in before[i + 1:]:
                if a[1] is not b[1] and not ordered(a, b) and not ordered(b, a):
                    return None
        before.sort(key=lambda r: sum(1 for o in before if o[1] is not r[1] and ordered(o, r)))
        for _, _, end, _ in before:
            if end is None:
                return None
            try:
                value = _numbers(end(value), p.components)
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None  # a value that needs the engine's state, not numbers
            if value is None:
                return None
        return value

    def beside(self, node: Node, prop: str, *, at: Item) -> list[tuple[tuple, tuple | None, tuple | None]]:
        """The clips written on `node.prop` that the tree orders neither before nor after
        `at` (in `Animation._check`): each as `(authors, start, end)`, the components it
        starts from (`held` at its leaf) and those it ends on, each None where that is not
        a number known at compile: each end as the clip writes it (a tween's under its rate),
        from the value held when it starts where it reads that. `at`'s own clips are not
        among them."""
        out = []
        components = getattr(type(node), prop).components

        def known(f, cur):  # an end that does not read the current value is known without it
            if f is None:
                return None
            try:
                return _numbers(f(cur), components)
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None  # a value that needs the engine's state, or the current value that is not known

        restores = self.__dict__.get("_restore_records", {})
        for rec in self.written.get((id(node), prop), []):
            leaf, by, end, begin = rec
            if leaf is at or by == (at,) or self._before(leaf, at) or self._before(at, leaf):
                continue
            if id(rec) in restores and self._holds(leaf, at):
                continue  # a restore at the clean-up of an item holding `at`: after it
            cur = self.held(node, prop, at=leaf)
            out.append((by, known(begin, cur), known(end, cur)))
        return out

    def _touch(self, node: Node) -> None:
        self.touched.setdefault(id(node), (node, self.current))
        self._enroll(node)

    def _enroll(self, node: Node) -> None:
        """Before a clip is written on `node`: its tree joins the transaction (`Scene.enroll`),
        so what the compile writes there goes when the wire is done: a node only the
        compile's own clips reach, which `outside()` could not list before they were
        written. A tree the transaction holds already is left as it is."""
        top = node
        while top.parent is not None:
            top = top.parent
        self.core.enroll(top)

    def _wrote(self, node: Node, prop: str, stretches: bool = False, from_scene: bool = False,
               chain: object = None, planar: bool = False, deepens: bool = False, by: tuple = (),
               additive: bool = False) -> None:
        """Who writes a node's property, who turns a node and who stretches it: a stretch
        along the scene's axes of a node another animation turns is a shear, which its
        transform cannot hold. A clip on a read-only handle's node by any item but its
        owner is refused here (`handle.read_only`)."""
        self._refuse_read_only(node, prop, by or (self.current,))
        self.leaf_writers.setdefault((id(node), prop), []).append(self.current)
        if not additive:
            self.absolute_writers.setdefault((id(node), prop), []).append(self.current)
        self.authors.setdefault((id(node), prop), []).extend(by or (self.current,))
        if prop in ("angle", "rotation"):
            self.turners.setdefault(id(node), []).append(self.current)
        if prop == "rotation" and not planar:  # a writer not known to stay about OUT may tilt it
            self.tilters.setdefault(id(node), []).append((node, self.current, chain))
        if stretches:
            self.stretchers.setdefault(id(node), []).append((node, self.current))
        if prop in ("angle", "rotation"):
            self.frame_turners.setdefault(id(node), []).append((self.current, chain))
        if stretches:
            self.frame_stretchers.setdefault(id(node), []).append((node, self.current, chain))
        if from_scene:
            self.scene_turners.setdefault(id(node), []).append((self.current, chain))
        if deepens:
            self.deepeners.setdefault(id(node), []).append((self.current, chain))

    def _refuse_read_only(self, node: Node, prop: str, writers: tuple) -> None:
        """READ_ONLY_HANDLE, at the writer's line, when `node` is a read-only handle's
        (`handle.read_only`, marked on the node however the write reaches it) and a writer
        of its clip is not that handle's owner (`_owned_by`)."""
        from palladion.mobject.handle import read_only_by, read_only_node, refuse_read_only

        h = read_only_node(node)
        if h is None:
            return
        owner = read_only_by(h)[0]
        for w in writers:
            if w is not None and not self._owned_by(w, owner):
                refuse_read_only(h, f"{type(w).__name__}'s clip on {prop}", site=w.site)

    def _foreign_to(self, node: Node, item: Item) -> bool:
        """Whether `node` is read-only (`handle.read_only`) and `item` does not write as its owner."""
        from palladion.mobject.handle import read_only_by, read_only_node

        h = read_only_node(node)
        return h is not None and not self._owned_by(item, read_only_by(h)[0])

    def _owned_by(self, w: Item, owner) -> bool:
        """Whether `w` writes as `owner`: it is the owner, a copy of it (`Item.copy`, the
        stand-in a wrapper plays, followed back through `_copy_of`), the stand-in played in
        the owner's place, or an item one of those holds."""
        x = w
        while x is not None:
            if x is self.stood.get(id(owner)):
                return True
            y = x
            while y is not None:
                if y is owner:
                    return True
                y = y.__dict__.get("_copy_of")
            place = self.places.get(id(x))
            x = place.parent if place is not None else None
        return False

    def _check_stretches(self) -> None:
        """Refuses an uneven stretch of a node another animation turns, unless the stretch
        is proved to come before every turn: the two in one Sequential or Succession, the
        stretch's branch listed first (a straight run of the timeline keeps its order;
        under any other parent the order is left to the solve, and refused)."""
        for nid, writers in self.stretchers.items():
            for node, a in writers:
                others = [t for t in self.turners.get(nid, ()) if t is not a and not self._before(a, t)]
                if others:
                    raise NotImplementedError(
                        f"{type(a).__name__} stretches {_name(node)} unevenly, and {type(others[0]).__name__} turns "
                        "it: along the scene's axes the stretch of a turned node is a shear, which a node's transform "
                        "cannot hold. Stretch it before the timeline (a base edit), or write the shear as a warp "
                        "(ApplyMatrix, V5)")
        self._check_member_turns()

    def _check_tilts(self) -> None:
        """Refuses a turn about OUT lowered from the scene's coordinates (an `angle` change
        with `from_scene`), or a scale uneven in depth alone (`deepens`), not proved to come
        before every writer of the `rotation` of its node, or of a node it is drawn inside,
        that is not known to stay about OUT: a node's transform is `T · R · Rz(angle) · S`,
        so once `R` above or at it is not about OUT, a change of `angle` turns the node
        about its own normal, not the scene's OUT, and a scale in depth stretches along a
        tilted axis. Writers are told apart by their chain, so two in one group, which run
        together, are weighed against each other. A clip of the node's own angle is what
        that transform draws, and is not refused."""
        from palladion.mobject.lowering import _chain

        changes = [(nid, a, a_chain, "turns {} about OUT") for nid, ws in self.scene_turners.items()
                   for a, a_chain in ws]
        changes += [(nid, a, a_chain, "stretches {} in depth") for nid, ws in self.deepeners.items()
                    for a, a_chain in ws]
        for nid, a, a_chain, what in changes:
            node = self.touched[nid][0]
            for n in (node, *_chain(node)):
                later = [t for _, t, t_chain in self.tilters.get(id(n), ())
                         if not _one_chain(a_chain, t_chain) and not self._before(a, t)]
                if later:
                    whose = "its rotation" if n is node else f"the rotation of {_name(n)}, which draws it"
                    raise NotImplementedError(
                        f"{type(a).__name__} {what.format(_name(node))}, and {type(later[0]).__name__} writes "
                        f"{whose}, which may turn it out of the plane, before it or beside it: that change of a "
                        "node turned out of the plane is not available yet (its angle would turn it about its own "
                        "normal, its depth scale stretch it along a tilted axis). Make the change before the "
                        "rotation is written")

    def _check_member_turns(self) -> None:
        """Refuses a member's turn taken from the scene's coordinates (`Change.from_scene`)
        while a node it is drawn inside is stretched unevenly, and a member's uneven stretch
        while one is turned, unless the member's change is proved to come first: its map is
        taken into that node's frame as it stands at its start, where it is the same map only
        while the frame does not turn or stretch the plane unevenly
        (`lowering._member_changes`). After it, the owner carries it as Manim's points are
        carried. A clip of a member's own angle asks nothing of the scene's coordinates, and
        one chain's edits of an owner and its member are ordered by its lowering
        (`lowering._in_start_frame`)."""
        from palladion.mobject.lowering import _chain

        def refuse(inner, node, outer, owner, what):
            raise NotImplementedError(
                f"{type(inner).__name__} {what[0].format(_name(node))}, drawn inside {_name(owner)}, and "
                f"{type(outer).__name__} {what[1].format(_name(owner))}: through the owner's transform the member's "
                "change is a shear, which its node cannot hold. Change the member first in a Sequential, or animate "
                "the owner")

        for nid, turns in self.scene_turners.items():
            node = self.touched[nid][0]
            for owner in _chain(node):
                for _, s, s_chain in self.frame_stretchers.get(id(owner), ()):
                    for t, t_chain in turns:
                        if not self._before(t, s) and not _one_chain(t_chain, s_chain):
                            refuse(t, node, s, owner, ("turns {}", "stretches {} unevenly"))
        for nid, writers in self.frame_stretchers.items():
            for node, a, a_chain in writers:
                for owner in _chain(node):
                    for t, t_chain in self.frame_turners.get(id(owner), ()):
                        if not self._before(a, t) and not _one_chain(a_chain, t_chain):
                            refuse(a, node, t, owner, ("stretches {} unevenly", "turns {}"))

    def _check_member_targets(self) -> None:
        """Refuses a `.animate` chain that edits the members of a layout container which a
        chain before it in the timeline's order (Manim's statements) adopts into or releases
        from it: each chain is written before any of them runs, so it holds the members as
        they were, where Manim's target copy, made when its statement runs, holds those the
        earlier one left. A chain beside it (Parallel: one statement) holds them as they
        were in Manim too."""
        changers = [a for a in self.items if getattr(a, "_layout_calls", None) and a._changes_members()]
        for a in changers:
            container = a.mobjects[0]
            for b in self.items:
                if b is a or not hasattr(b, "_edits_members_of") or not self._before(a, b):
                    continue
                if b._edits_members_of(container):
                    where = f" (at {a.site[0]}:{a.site[1]})" if a.site[1] > 0 else ""
                    raise NotImplementedError(
                        f"{b!r} edits the members of {container!r}, whose members {a!r}{where} changes before it: "
                        "a chain is written before any animation runs, so it holds the members as they were, where "
                        "Manim's would hold those the earlier chain left. Put the edit in the adopting chain "
                        "(`container.animate.add(x).set_opacity(...)`), or address the member directly "
                        "(`x.animate.set_opacity(...)`)")

    def _before(self, a: Item, b: Item) -> bool:
        """Whether `a` ends before `b` begins by the timeline's structure alone: their
        nearest common item is a Sequential or Succession, and `a`'s branch is listed
        before `b`'s."""
        paths = self.__dict__.setdefault("_paths", {})

        def path(item):  # (item, its index in its parent), from the root down
            got = paths.get(id(item))
            if got is None:
                out, x = [], item
                while x is not None:
                    place = self.places[id(x)]
                    out.append((x, place.index))
                    x = place.parent
                got = paths[id(item)] = out[::-1]
            return got

        pa, pb = path(a), path(b)
        k = 0
        while k + 1 < min(len(pa), len(pb)) and pa[k + 1][0] is pb[k + 1][0]:
            k += 1
        if k + 1 >= len(pa) or k + 1 >= len(pb):
            return False  # one holds the other
        common = pa[k][0]
        return isinstance(common, (Sequential, Succession)) and pa[k + 1][1] < pb[k + 1][1]

    def _emit_base_warps(self) -> None:
        """A typeset node's control-point edits before the timeline (`apply_function`,
        `make_smooth`; `Typeset._base_warp_entry`), as one warp clip of length 0 at the
        scene's first instant: the outline drawn from the first frame is the edited one,
        and a clip that starts there (a `Homotopy`) starts from it. An equation drawn by
        its glyph nodes has the warp on each glyph, Manim's members."""
        from palladion.core import Glyph
        from palladion.mobject.membership import reachable

        work = []
        for h in reachable(list(self.s._handles) + self.s._timeline_handles()):
            got = getattr(h, "_base_warp_scene", None)
            got = got() if got is not None else None
            if got is not None:
                glyphs = [c for c in h.node.children if isinstance(c, Glyph)]
                work.append((glyphs or [h.node], *got, h._base_warp_site))
        if not work:
            return
        site = work[0][3]  # the first edit's line, never the compile's caller's: the package is the scene's alone
        start = self.core.beat(0, label="the edits of outlines before the timeline", site=site)
        root = self.core.timeline
        self.core.timeline = start if root is None else self.core.par(start, root, label="the scene", site=site)
        for nodes, fn, smooth, site in work:
            for node in nodes:
                self._exprs(node.warp(fn, during=start, smooth_handles=smooth, site=site))

    def _exprs(self, clip):
        from palladion.expr import Expr

        for v in (clip.start, clip.end, clip.expr, (clip.rate,)):
            if isinstance(v, tuple):
                self.extra_exprs.extend(x for x in v if isinstance(x, Expr))
        return clip

    def _new_run(self) -> int:
        self.runs += 1
        return self.runs

    def _emit_folded(self, g, run: list, changes: dict) -> None:
        """Members `run` ((index, member, its interval), in member order) of Succession `g`
        whose windows close on one frame: per node and property, one step on the interval
        of the last member that writes it, its value each writer's finish in member order
        from the value before (Manim's `finish()` of each, in turn); a property one member
        writes is its own. A step whose value reads captured state is refused
        (`_refuse_read_in_fold`)."""
        writers: dict[tuple, list] = {}
        for index, a, iv in run:
            for c in changes[id(a)]:
                writers.setdefault((id(c.node), c.prop), []).append((index, a, iv, c))
        for ws in writers.values():
            _, a, iv, last = ws[-1]
            finishes = [_finish_of(c) for *_, c in ws]
            hold: dict = {}
            # a remover whose clean-up comes after its own end: in the step, its own end value, once its
            # restore is written at the clean-up (`_emit_restores`, with its begin known at compile)
            moved = [(i, *target) for i, (_, w, _, c) in enumerate(ws)
                     for target in (self._restore_target(w, c),) if target is not None]
            steps = list(finishes)
            for i, _, end in moved:
                steps[i] = lambda cur, f=finishes[i], e=end: (e if "moved" in hold else f)(cur)

            def composed(cur, steps=steps):
                for fin in steps:
                    cur = tuple(fin(cur))
                return cur

            self._refuse_read_in_fold(g, run, ws)
            self.current = a
            self.change(Change(last.node, last.prop, lambda p, cur, fn=composed: fn(cur), finish=composed,
                               stretches=any(c.stretches for *_, c in ws), from_scene=any(c.from_scene for *_, c in ws),
                               chain=last.chain if all(c.chain is last.chain for *_, c in ws) else None,
                               deepens=any(c.deepens for *_, c in ws),
                               by=tuple(dict.fromkeys(m for _, x, _, c in ws for m in (c.by or (x,))))), iv, hold=hold)
            for i, root, _ in moved:
                self._pend_restore(_Restore(
                    ws[i][1], root, last.node, last.prop, finishes[i], ws[i][2], True,
                    begin=lambda ws=ws, i=i: self._begun(ws, i),
                    flip=lambda hold=hold: (hold.__setitem__("moved", True), hold["retrace"]())))
        self.current = None

    def _begun(self, ws: list, i: int):
        """The components the property holds where writer `i` of a folded run's writers `ws`
        begins, known at compile: `held` where the run begins, then the finishes of the
        writers before it, in member order; None where that is not numbers."""
        c0 = ws[0][3]
        n = getattr(type(c0.node), c0.prop).components
        cur = self.held(c0.node, c0.prop, at=ws[0][1])
        for *_, c in ws[:i]:
            if cur is None:
                return None
            try:
                cur = _numbers(tuple(_finish_of(c)(cur)), n)
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None
        return cur

    def _refuse_read_in_fold(self, g, run: list, ws: list) -> None:
        """Refuses the step of one property that a folded run writes (its writers `ws`,
        `(index, member, interval, change)` in member order) where the value it emits reads
        a node captured at the step's start (a box, a world transform, a property): the
        engine captures a step of no length after every step at its instant, where Manim's
        member reads what the members before it left, and which of the run's writes such a
        read depends on is the engine's to know. The value is composed as the step emits
        it, each finish from what the one before returned, and the member whose finish
        brings the read in is named. A finish that chains through the value before it (a
        relative edit) or is a constant folds."""
        from palladion import expr as X
        from palladion.ir.schema_fb import ExprOp as Op

        def captured(values):
            stack, seen = [x for x in values if isinstance(x, X.Expr)], set()
            while stack:
                e = stack.pop()
                if id(e) in seen:
                    continue
                seen.add(id(e))
                if e.op == Op.Read and e.owner.captured:
                    return e.owner.node
                stack.extend(e.args)
            return None

        c0 = ws[0][3]
        cur = tuple(X.param(i) for i in range(getattr(type(c0.node), c0.prop).components))
        for index, a, _, c in ws:
            cur = tuple(_finish_of(c)(cur))
            node = captured(cur)
            if node is not None:
                raise NotImplementedError(
                    f"{g.key or 'Succession'}: members {run[0][0] + 1} to {run[-1][0] + 1} finish at one frame "
                    f"(Manim finishes them there in member order), and member {index + 1} ({type(a).__name__}) "
                    f"ends on a value that reads {_name(node)} captured when that step starts, which is not the "
                    "state the members before it leave. Write their edits as one `.animate` chain in member order "
                    "(`a.animate.shift(...).move_to(...)`), which reads each edit's result, or give the members "
                    "windows of their own (a lag_ratio of 1)")

    def emit_leaves(self) -> None:
        for a, _ in self.leaves:
            _rate_traces(a)
        for g, _, _, a, _ in self.remapped:
            _rate_traces(g)
            _rate_traces(a)
        self.__dict__["_leaves_emitting"] = True  # `live` is declared before this
        self.suspending = [pair for _, pair in self._suspending()]
        for a, iv in self.leaves:
            self.current = a
            a.emit(self, iv)
        changes = {id(a): a.changes() for *_, a, _ in self.remapped}  # each member asked once
        runs: dict[int, tuple] = {}
        for g, k, span, a, iv in self.remapped:
            if id(a) in self.fold_of:
                group, token, index = self.fold_of[id(a)]
                runs.setdefault(token, (group, []))[1].append((index, a, iv))
                continue
            self.current = a
            for c in changes[id(a)]:
                # it ends on its finish, not on the last sample of the group's clock (on its own end
                # value where its restore moves to its clean-up: `change`)
                self.change(Change(c.node, c.prop, g.member_value(k, span, c), finish=_finish_of(c),
                                   stretches=c.stretches, from_scene=c.from_scene, chain=c.chain,
                                   deepens=c.deepens, by=c.by), iv, own=c)
        for group, run in runs.values():
            self._emit_folded(group, run, changes)
        for a, iv in self.member_clips:  # a lagged group's member, on its own interval
            self.current = a
            a._write_clips(self, iv)
        self.current = None
        self._emit_restores()


def _values(v) -> list:
    """The expressions among a clip's values (an expression, or components of one: a
    tuple, a list, an array)."""
    import numpy as np

    if isinstance(v, (tuple, list, np.ndarray)):
        return [x for c in (v.reshape(-1) if isinstance(v, np.ndarray) else v) for x in _values(c)]
    return [v] if isinstance(v, X.Expr) else []


def _on(clock: Clock, fn):
    """`fn(p, x, y)` of the animation's progress, as a map of `clock`'s progress."""
    if (clock.start, clock.end) == (0, 1):
        return fn
    return lambda p, x, y: fn(clock.progress(p), x, y)


def _rate_on(clock: Clock, rate):
    """A tween's rate of the animation's progress (None: linear), as a rate of `clock`'s."""
    if (clock.start, clock.end) == (0, 1):
        return rate
    return clock.progress if rate is None else (lambda p: rate(clock.progress(p)))


def _draws_nothing(node: Node) -> bool:
    """Whether `node` draws nothing and holds nothing at any instant: a path of no control
    points (its points are fixed at build; a clip never adds one) with no children (a
    handle's `VMobject()` with no points, a Table's dummy corner). Manim interpolates such a
    mobject to no effect, so the compile writes nothing on it: no clip, and it is not an
    object the animation acts on (`never_on_screen`). A read of one of its properties sees
    its base (a named difference: Manim's colour of it changes, which draws nothing)."""
    from palladion.core.nodes import ExprPath, Path

    return isinstance(node, (Path, ExprPath)) and len(node.points) == 0 and not node.children


def _about_out(q) -> bool:
    """Whether a quaternion value is known to be a turn about OUT (x = y = 0)."""
    if hasattr(q, "tolist"):  # an array, as the core takes one
        q = q.tolist()
    return (isinstance(q, (tuple, list)) and len(q) == 4
            and all(isinstance(c, (int, float)) and c == 0 for c in q[:2]))


def _tween_end(start, end, rate, prop: str):
    """`end(current)` of a tween clip: where the engine holds it, its value at its rate's end,
    `start + (end - start) · rate(1)` (`start` FROM_CURRENT reads the current value; no rate
    is linear). A turn (`rotation`) that stops short of its target is the engine's slerp,
    not that blend: not known here (a TypeError, which `held` reads as None)."""
    return _tween_at(start, end, rate, prop, 1.0)


def _tween_at(start, end, rate, prop: str, p: float):
    """`value(current)` of a tween clip at linear progress `p` (0 or 1): `start + (end -
    start) · rate(p)`, as `_tween_end` reads its end; a turn is known only where the rate is
    at one of its ends (0 or 1)."""
    def at(cur):
        if rate is None:
            r = p
        else:
            got = _numbers(rate(p), 1)
            if got is None:
                raise TypeError("a rate whose value there is not a number at compile")
            r = got[0]
        s = cur if isinstance(start, FromCurrent) else start
        s, e = (tuple(v) if isinstance(v, tuple) else (v,) for v in (s, end))
        if prop == "rotation":
            if r == 0.0:
                return s
            if r != 1.0:
                raise TypeError("a turn stopped short of its target is a slerp")
            return _turn_end(s, e)
        if r == 1.0:
            return e
        if r == 0.0:
            return s
        return tuple(a + (b - a) * r for a, b in zip(s, e, strict=True))

    return at


def _turn_end(start, end) -> tuple:
    """Where the evaluator holds a turn's tween at its end: the target normalized (the
    identity for one of no length), on the shortest arc from the start (the negated
    quaternion where the two lie more than a half turn apart: the same turn)."""
    from palladion.mobject.frame import unit_quaternion

    s, e = _numbers(start, 4), _numbers(end, 4)
    if s is None or e is None:
        raise TypeError("a turn between values that are not numbers at the compile")  # held: None
    s, e = unit_quaternion(s), unit_quaternion(e)
    return tuple(0.0 - c for c in e) if sum(a * b for a, b in zip(s, e, strict=True)) < 0 else e


def _numbers(v, components: int) -> tuple[float, ...] | None:
    """A property's value as its components when each is a number, else None."""
    from palladion.expr import Expr

    items = tuple(v) if isinstance(v, tuple) else (v,)
    out = []
    for x in items:
        if isinstance(x, Expr):
            if x.op != ExprOp.Const:
                return None
            x = x.value
        if isinstance(x, bool) or not isinstance(x, (int, float)):
            return None
        out.append(float(x))
    return tuple(out) if len(out) == components else None


def _one_chain(a: object, b: object) -> bool:
    """Whether two changes came from one `.animate` chain (`Change.chain`), wherever they sit."""
    return a is not None and a is b


def _clusters(xs: list, linked) -> list[list]:
    """`xs` split into the connected groups of `linked`, each in the order of `xs`."""
    groups: list[list] = []
    for x in xs:
        joined = [g for g in groups if any(linked(x, y) for y in g)]
        merged = [y for g in joined for y in g] + [x]
        groups = [g for g in groups if not any(g is j for j in joined)] + [merged]
    return [sorted(g, key=lambda y: next(i for i, z in enumerate(xs) if z is y)) for g in groups]


def _follows(node: Node, prop: str) -> bool:
    """Whether `node.prop`'s authored value follows an expression of live state (`always`,
    a `live` read, the scene's time) or of a runtime input: what Manim keeps by an
    updater. A path's `geometry` follows one when its control points do (an expression
    path's points)."""
    from palladion.expr import Expr

    from .composition import _reads_live

    if prop == "geometry":
        v = getattr(node, "points", None)
        v = v if isinstance(v, tuple) else ()
    else:
        v = node.base(prop)
        v = v if isinstance(v, tuple) else (v,)
    exprs = [x for x in v if isinstance(x, Expr)]
    return bool(exprs) and (_reads_live(exprs) or any(x.has_runtime_input for x in exprs))


def _followed(node: Node) -> list[str]:
    """The animatable properties of `node` that follow an expression, by name. A path's
    points that follow one are not among them (a named difference: they would need their
    geometry held)."""
    from palladion.core.nodes import Prop

    names = [k for cls in type(node).__mro__ for k, v in vars(cls).items() if isinstance(v, Prop)]
    return [k for k in dict.fromkeys(names) if k != "geometry" and _follows(node, k)]


_PAINT_OPACITY = ("fill_opacity", "stroke_opacity")  # a shape's paint opacities (`Compiler._may_show_later`)


def _leaves(item):
    """The leaves of `item` as played (a wrapper's stand-in), through Sequentials,
    Parallels and groups, in tree order."""
    item = played(item)
    if isinstance(item, (Sequential, Parallel)):
        for c in item.items:
            yield from _leaves(c)
    elif isinstance(item, AnimationGroup):
        for m in item._played():
            yield from _leaves(m)
    else:
        yield item


def _select_end(p, at_end, inside):
    from palladion.timeline.composition import _ge, _where

    return _where(_ge(p, 1.0), at_end, inside)


def _rate_traces(a: Item) -> None:
    """Refuses, naming the form to write, an animation (or a member of it) whose
    `rate_func` does not trace: a Python branch on its argument."""
    from palladion.expr import trace

    members = a._played() if isinstance(a, AnimationGroup) else getattr(a, "animations", ())
    for x in [a, *members]:  # the members as they play: a wrapper's stand-in, under the rate it gives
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


def _seconds_of(v) -> float:
    return float(v)


__all__ = ["Clock", "Compiler", "wire"]
_ = FROM_CURRENT, Hold
