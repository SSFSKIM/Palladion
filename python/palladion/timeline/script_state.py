"""The script's pose after each play, separate from the authored scene.

The proved list (_decide) establishes the endpoint. A play's animations
are taken one by one, each after those it follows in time (order.py).
Two that share an object in no order leave it unknown, but for edits with
a common start and disjoint writes, taken as one. A live value that a hold
covers comes back at the end of its clip. Cut evaluates the compiler's
per-carrier writes into a private graph of shadows. The originals still build the timeline. A read
consults those shadows, including inside new selections; a copy gets its
own graph. Unknown writes, updaters and placement left to the solve
refuse dependent reads by name rather than guessing a pose.
"""

from __future__ import annotations

import bisect
import contextlib
import copy
import heapq
import math
import weakref

from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.cuts import counted, is_cutter, without_along
from palladion.rate import linear

from .animation import TRANSFORM
from .facts import WHOLE, Facts, own_z

CODE = "PLAY_READ_UNKNOWN"
_WHERE = {*TRANSFORM, "value"}  # by which something stands where it does
_TOL = 1e-12


def current():
    """The script state that answers reads now, or None (`plain_reads.HOOK`)."""
    from palladion.mobject import plain_reads

    return plain_reads.HOOK[0]


def follow(scene) -> None:
    """Goes through a declared `scene.timeline`, which no play has carried out, as through a play, with a state of its own that answers meanwhile."""
    from palladion.mobject import plain_reads

    before, state = plain_reads.HOOK[0], ScriptState(scene)
    plain_reads.HOOK[0] = state
    try:
        state.played(scene._timeline, declared=True)
    finally:
        plain_reads.HOOK[0] = before


def follow_timeline(scene) -> None:
    """Has what sets out from where something stands (`_starts_here`) learn in a declared timeline where that is when its turn comes, as in a play."""
    stack = [scene._timeline]
    while stack:
        item = stack.pop()
        if hasattr(item, "_starts_here"):
            follow(scene)
            return
        stack += [*getattr(item, "items", ()), *getattr(item, "animations", ())]


_NO_NUMBER = ("ends on a rate function that gives no number at its end (a rate that reads a tracker or the time "
              "varies, and a play's end is never forced from it)")
_NOOP, _EDIT, _REPLACE, _POINTS_MOVED, _PARTIAL, _UNKNOWN = "noop", "edit", "replace", "points", "partial", "unknown"

# What a read reads, for a mark that leaves some reads answered (`_Unknown.reads`): paint, a
# box or position (what a morph's aligned points leave as they were), or the points
# themselves (everything else that reads the shape: a point, a curve, a length, a coordinate
# map); a copy reads everything.
_PAINT_READS = frozenset({
    "get_color", "get_colors", "get_fill_color", "get_fill_colors", "get_fill_opacity", "get_fill_opacities",
    "get_stroke_color", "get_stroke_colors", "get_stroke_width", "get_stroke_opacity", "get_stroke_opacities",
    "get_opacity", "get_brightness", "get_sheen_direction", "get_sheen_factor", "get_style", "color", "fill_color",
    "stroke_color", "emission", "emission_strength", "roughness", "metalness", "motion_blur"})
_BOX_READS = frozenset({
    "get_gradient_start_and_end_points", "get_critical_point", "get_edge_center", "get_corner", "get_center",
    "get_bounding_box", "get_top", "get_bottom", "get_right", "get_left", "get_zenith", "get_nadir",
    "length_over_dim", "get_width", "get_height", "get_depth", "get_coord", "get_x", "get_y", "get_z",
    "width", "height", "depth"})
_PAINT, _POINTS = frozenset({"paint"}), frozenset({"points"})
# The properties of a node that say nothing of where it is, how large or of what shape.
_PAINTED = frozenset({"fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "opacity", "layer_opacity",
                      "base_color", "emission", "roughness", "metalness", "motion_blur", "visible", "z_index", "brightness"})
_PLACING = frozenset({"box", "points"})  # what a placement moves: every read but paint
# The reads a translation leaves as they were: on an object placed by avoidance as a whole (it,
# or an owner above it, avoids) they answer, since a placement only translates (package.fbs Avoid).
_TRANSLATION_FREE = frozenset({
    "get_width", "get_height", "get_depth", "length_over_dim", "width", "height", "depth", "get_length",
    "get_arc_length", "get_angle", "get_slope", "get_vector", "get_unit_vector", "get_num_points", "get_num_curves",
    "get_nth_curve_length", "get_nth_curve_length_pieces"})


def _category(name: str) -> str:
    if name in _PAINT_READS or name.startswith("get_background_stroke_"):
        return "paint"
    if name in _BOX_READS:
        return "box"
    return "whole" if name == "copy" else "points"


class _Decision:
    """What the leaf of a one-animation play does to the script state (`ScriptState._decide`):
    nothing, an edit of its subject's shadow that reads `operands`, the source of a
    replacement, new places for its subject's own points (`_Moved`), a mark that leaves some reads answered (`reads`, on `marks`), or unknown
    (`why`)."""

    __slots__ = ("kind", "subject", "operands", "why", "reads", "marks")

    def __init__(self, kind, subject=None, operands=(), why="", reads=None, marks=()):
        self.kind, self.subject, self.operands = kind, subject, operands
        self.why, self.reads, self.marks = why, reads, list(marks)

    @classmethod
    def edit(cls, subject, operands):
        return cls(_EDIT, subject, list(operands))

    @classmethod
    def unknown(cls, why: str):
        return cls(_UNKNOWN, why=why)

    @classmethod
    def partial(cls, marks, reads, why: str):
        return cls(_PARTIAL, why=why, reads=reads, marks=marks)


_NOOP_DECISION = _Decision(_NOOP)


class _Leaf:
    """One animation of a play. `place`: the item of the play whose times are its own (itself,
    or the outermost group or wrapper that gives it none). `written`: the animation as the
    script wrote it, where `item` acts on what now stands in its groups' slots, and `end` the
    progress a ChangeSpeed leaves it at. `clip`: the item whose clip carries its changes.
    `groups`: the animation groups it is in, out to the nearest sequence (`sealed` once met). `group_holds`:
    whether one of them asks for its members' live values to be held;
    `held`: the nodes a hold covers while it plays (`ScriptState._held`). `tangle`: another
    leaf it shares an object with in no usable order, why, and a remedy. `span`: its part of the time of `place`
    (None where that is not known), and `shown`, the part from its introductions to its removals. `spans`: the frames it
    runs over beside others of its object, for each way that their times may fall (`ScriptState._times`), and `looks`,
    whether it goes by what it finds where it starts; `kept`: the distances and orders among them that this goes by and
    that hold only as long as none of them waits (`Order.assumed`). `begun`: it knows from where it starts
    (`ScriptState._begins`), and `found`: the ids of all those that were over as it did. `follows`: those of its play that
    share an object with it and are over as it begins, but for what these follow in turn. `within`: the outermost
    `ChangeSpeed` that has it alone, by whose rate it goes."""

    __slots__ = ("within", "item", "decision", "place", "written", "end", "clip", "groups", "group_holds", "held",
                 "tangle", "sealed", "span", "shown", "spans", "looks", "kept", "begun", "follows", "found")

    def seats(self, other) -> tuple:
        """The items by which it and `other` are told apart in an order: of two on one group's clock those of a sequence in it have intervals of
        their own."""
        return (self.place, other.place) if self.place is not other.place else (self.clip, other.clip)

    def __init__(self, item, decision: _Decision, place, written=None, end=None):
        self.item, self.decision, self.place, self.written, self.end = item, decision, place, written, end
        self.clip, self.groups, self.group_holds, self.held = place, (), False, {}
        self.tangle, self.sealed, self.begun, self.within = None, False, False, None
        self.follows: list = []
        self.found: frozenset | None = None
        self.span = self.shown = WHOLE
        self.spans, self.looks, self.kept = (), True, {}


def _leave_the_same(a, b) -> bool:
    """Whether two lists of cuts leave the same, what follows a value included."""
    from .mapped import _apart, _numbers, _Some

    def left(cuts):
        return {(id(h) if isinstance(prop, str) else prop, prop if isinstance(prop, str) else None, style): value
                for cut in cuts for h, prop, value, style in cut.writes}

    a, b = left(a), left(b)
    return a.keys() == b.keys() and all(
        x is y or None not in (x, y) and not _apart(*(_numbers([v], _Some(0).leaf) for v in (x, y))).any()
        for k in a for x, y in zip(a[k], b[k], strict=True))


class _Turns:
    """A play as the film comes to it: `(leaf, None)` where one that learns from where it starts (`_starts_here`) begins, and `(None, unit)` where the
    leaves of a unit are over, which is when they are carried out. They come by their frames (`clocks.When`): at one frame first is over what has
    lasted, then come the steps, which take no frame, and then what goes on begins; those of one kind as the tree has them. What is proved of two that
    share an object (`_Leaf.follows`) holds before that, for of a frame that only the build knows there is but the least here."""

    def __init__(self, units: list, order):
        self.lay(units, order)

    def lay(self, units: list, order) -> None:
        """Has these, which are all that is left of the play, come by the frames that `order` knows."""
        self.when = None if order is None else order.when
        self.events: list = []  # (the leaf, None) or (None, the unit), each after what it waits for where the frames say nothing
        self.waits: list = []  # how many events have to come before it
        self.then: list = []  # the events that wait for it
        self.nth = {id(leaf): k for k, leaf in enumerate(leaf for unit in units for leaf in unit)}  # as the tree has them
        over: dict[int, int] = {}  # id(leaf) -> the event at which it is over
        for unit in units:
            starts = [self._event(leaf, None, [over[id(x)] for x in leaf.follows if id(x) in over]) for leaf in unit
                      if hasattr(leaf.item, "_starts_here") and not leaf.begun]
            it = self._event(None, unit, [*starts, *(over[id(x)] for leaf in unit for x in leaf.follows if id(x) in over)])
            over.update((id(leaf), it) for leaf in unit)
        self.ready = [(self._key(i), i) for i, n in enumerate(self.waits) if not n]
        heapq.heapify(self.ready)

    def _event(self, leaf, unit, after: list) -> int:
        self.events.append((leaf, unit))
        self.waits.append(len(after))
        self.then.append([])
        for i in after:
            self.then[i].append(len(self.events) - 1)
        return len(self.events) - 1

    def _key(self, i: int) -> tuple:
        leaf, unit = self.events[i]
        if leaf is not None:
            first, end = self._frames(leaf)
            return first, 2 if end > first else 1, self.nth[id(leaf)]
        return max((end, 0 if end > first else 1, self.nth[id(leaf)]) for leaf in unit for first, end in (self._frames(leaf),))

    def _frames(self, leaf) -> tuple[int, int]:
        when = self.when
        if when is None or leaf.clip not in when:
            return 0, 0
        first, end = when.frames(leaf.clip)
        if end > first and leaf.clip is not leaf.item and leaf.item in when:  # it has come to its end before its group's one clip has
            end = max(first + 1, min(end, math.ceil(when.own(leaf.item)[1] - 1e-6)))
        return first, end

    def __iter__(self):
        while self.ready:
            _, i = heapq.heappop(self.ready)
            for j in self.then[i]:
                self.waits[j] -= 1
                if not self.waits[j]:
                    heapq.heappush(self.ready, (self._key(j), j))
            yield self.events[i]


class _Uses:
    """The ids of what a leaf writes, of the owners above that, and of what it reads; `own`,
    whether it reads the box of what it writes. Two leaves meet where one writes what the
    other writes or reads."""

    __slots__ = ("writes", "above", "reads", "own")

    def __init__(self, writes: set, above: set, reads: set, own: bool):
        self.writes, self.above, self.reads, self.own = writes, above, reads, own

    def both_write(self, other) -> bool:
        return not (self.writes.isdisjoint(other.writes) and self.writes.isdisjoint(other.above)
                    and self.above.isdisjoint(other.writes))

    def reads_from(self, other) -> bool:
        return not self.reads.isdisjoint(other.writes)


class _Chains:
    """The leaves that write each object, in lists that each play one after another."""

    def __init__(self, uses, before):
        self.before = before
        self.across: dict[tuple, list] = {}
        self.turns: dict[tuple, list] = {}
        self.of: dict[int, tuple] = {}  # an object's id -> (its chains, {leaf: (chain, place in it)})
        writers: dict[int, list] = {}
        for i, u in enumerate(uses):
            for k in u.writes:
                writers.setdefault(k, []).append(i)
        made: dict[tuple, tuple] = {}
        for k, ws in writers.items():
            if (got := made.get(tuple(ws))) is None:
                chains: list[list] = []
                for i in ws:
                    for chain in chains:
                        at = self._place(chain, i)
                        if at[0] == at[1]:
                            chain.insert(at[0], i)
                            break
                    else:
                        chains.append([i])
                got = made[tuple(ws)] = chains, {i: (c, n) for c, chain in enumerate(chains)
                                                 for n, i in enumerate(chain)}
            self.of[k] = got

    def _place(self, chain, i) -> tuple[int, int]:
        """How many of `chain` end before `i` starts, and the first that starts after it ends."""
        if self.before(chain[-1], i):
            return len(chain), len(chain)
        lo = bisect.bisect_left(chain, True, key=lambda j: not self.before(j, i))
        return lo, bisect.bisect_left(chain, True, lo=lo, key=lambda j: self.before(i, j))

    def around(self, k, i):
        """For each chain of `k`'s writers: the last before `i`, those in no order with it, and
        the first after it."""
        chains, places = self.of.get(k, ((), {}))
        c, n = places.get(i, (None, 0))
        for at, chain in enumerate(chains):
            if at == c:
                lo, hi = n, n + 1
            elif c is None or len(chains[c]) <= len(chain):
                lo, hi = self._place(chain, i)
            else:  # the fewer placed in the longer, once for all of it
                pair = id(chains), c, at
                if pair not in self.across:
                    self.across[pair] = list(zip(*(self._place(chains[c], j) for j in chain)))
                last_before, first_after = self.across[pair]
                lo, hi = bisect.bisect_right(first_after, n), bisect.bisect_right(last_before, n)
            yield (chain[lo - 1] if lo else None, () if at == c else chain[lo:hi],
                   chain[hi] if hi < len(chain) else None)

    def past(self, k, i, in_turn):
        """The first writer in `i`'s chain of `k` that is not a step in turn with it, or None."""
        chains, places = self.of[k]
        c, n = places[i]
        if (at := self.turns.get((id(chains), c))) is None:
            chain = chains[c]
            at = self.turns[id(chains), c] = [len(chain)] * len(chain)
            for m in range(len(chain) - 2, -1, -1):
                at[m] = at[m + 1] if in_turn(chain[m], chain[m + 1]) else m + 1
        return chains[c][at[n]] if at[n] < len(chains[c]) else None


def _with_what_is_amid(units: list[set], after: list[set]) -> list[set]:
    """The `units`, each with the indices that follow some of it and that others of it follow; those that then share one
    are one."""
    then: list[set] = [set() for _ in after]
    for i, earlier in enumerate(after):
        for j in earlier:
            then[j].add(i)
    out, left = [], [*units]
    while left:
        unit = left.pop()

        def beyond(step):
            """All that comes that way from the unit, the others taken whole."""
            seen, stack = set(), [*unit]
            while stack:
                for j in step[stack.pop()] - seen - unit:
                    new = next((u for u in (*out, *left) if j in u), {j}) - seen
                    seen |= new
                    stack += new
            return seen

        if amid := beyond(after) & beyond(then):
            left = [u for u in (*out, *left) if u.isdisjoint(amid)] + [unit.union(amid)]
            out = []
        else:
            out.append(unit)
    return out


def _in_turn(after: list[set], together: list) -> list[list]:
    """The indices as listed, but each after those it follows; each list in `together` takes
    one place."""
    unit = {i: group[0] for group in together for i in group}
    whole = {group[0]: group for group in together}
    waits: dict[int, set] = {unit.get(i, i): set() for i in range(len(after))}
    for i, earlier in enumerate(after):
        waits[unit.get(i, i)].update(unit.get(j, j) for j in earlier)
    follows: dict[int, list] = {i: [] for i in waits}
    for i, earlier in waits.items():
        earlier.discard(i)
        for j in earlier:
            follows[j].append(i)
    left = {i: len(earlier) for i, earlier in waits.items()}
    ready = [i for i, n in left.items() if not n]
    heapq.heapify(ready)
    out = []
    while left:
        i = heapq.heappop(ready) if ready else min(left)
        if left.pop(i, None) is None:
            continue
        out.append(whole.get(i, [i]))
        for j in follows[i]:
            if j in left:
                left[j] -= 1
                if not left[j]:
                    heapq.heappush(ready, j)
    return out


def _bystander(item) -> bool:
    """Whether a leaf never writes what it names (a narration, a wait, an add, what is only said, its own
    shapes or copies), so nothing else in its play is affected by it."""
    import palladion.animation.add as _add
    import palladion.animation.remove as _remove
    from palladion.animation.indication import Circumscribe, Flash, FocusOn, ShowPassingFlashWithThinningStrokeWidth
    from palladion.animation.specialized import Broadcast
    from palladion.layout.avoidance import Rechoose
    from palladion.mobject.animate import AnimationBuilder
    from palladion.narration.narration import Narration
    from palladion.timeline.animation import Hold, Wait

    if type(item) is AnimationBuilder and not item._layout_calls and item._said() and not any(
            v._ops or v._paint or v._values or v.__dict__.get("_cast_ends") for v in item._views.views.values()):
        return True  # a `z_index`, an order or whether it shows, which `Facts` keep
    return isinstance(item, (Narration, Wait, Hold, _add.Add, _add._Say, _remove.Remove, Flash, Circumscribe, Broadcast, Rechoose,
                             ShowPassingFlashWithThinningStrokeWidth, FocusOn))


def _paints_only(item) -> bool:
    """Whether a leaf writes its subject's paint alone at every instant, whatever its rate
    and whatever else the play does: an `.animate` chain of paint methods (its target's points
    are its subject's own, read at its line) or a FadeToColor."""
    from palladion.animation.transform import FadeToColor
    from palladion.mobject.animate import AnimationBuilder

    if type(item) is FadeToColor:
        return True
    return type(item) is AnimationBuilder and bool(item._calls) and not item._layout_calls and \
        not any(v._ops or v._values for v in item._views.views.values())


_PAINTS = frozenset({"set_color", "set_fill", "set_stroke", "set_opacity"})


def _only_shifts(item) -> bool:
    """Whether a leaf adds a displacement and reads no place, its subject's included."""
    from palladion.mobject.animate import AnimationBuilder

    return type(item) is AnimationBuilder and all(name == "shift" for name, _, _ in item._calls)


def _goes_along(leaf, subject) -> bool:
    """Whether an edit does to what a change of `subject`'s shape makes of it what it would do to `subject`: it gives a paint
    that goes by none before, shifts, or, of `subject` itself, sizes and turns about its middle. What goes to a place or about a point of the
    scene does not: the way to the target's place is added to that."""
    from palladion.animation.rotation import Rotate
    from palladion.mobject.animate import AnimationBuilder

    item = leaf.item
    if leaf.decision.operands:
        return False
    if type(item) is Rotate:
        return item.about_point is None and item.about_edge is None and item.mobject is subject
    if type(item) is not AnimationBuilder:
        return _paints_only(item)
    if (_paints_only(item) or _only_shifts(item)) and all(name in _PAINTS or name == "shift" for name, _, _ in item._calls):
        return True
    return item.mobject is subject and all(
        name == "shift" or name in _PAINTS or name in ("scale", "rotate", "turn_to") and not kw.keys() & {"about_point", "about_edge", "scale_stroke"}
        for name, _, kw in item._calls)


def _own_values(h, item=None) -> list:
    """The trackers that `h` has beside its members, whose values others read by themselves: the fields of a shader. Of `item`,
    an `.animate` of it, those that it changes."""
    from palladion.core.shaders import Shader

    if not isinstance(h.node, Shader):
        return []
    asked = None if (views := getattr(item, "_views", None)) is None else {id(v._real) for v in views.views.values() if v._values}
    return [x for of in vars(h).get("fields", {}).values() for x in of if asked is None or id(x) in asked]


def _touched(item) -> list:
    """The objects a leaf writes: the one Manim animates where that is not its first
    argument (a TransformFromCopy's target, `_grouped_mobjects`), else its subjects."""
    if getattr(item, "_layout_calls", None):
        # The compile adopts these items at hand-over. They already
        # participate in the pose even though they have no owner yet.
        joins, leaves = item._presence()
        return [*item.mobjects, *joins, *leaves]
    grouped = getattr(item, "_grouped_mobjects", None)
    return list(grouped()) if callable(grouped) else list(getattr(item, "mobjects", ()) or ())


def _values_only(item) -> tuple[set, set]:
    """The ids of the trackers' nodes a leaf changes where it changes nothing else (an act, `hand.animate.set(fist=1)`,
    `girl["left elbow"].animate.rotate(a)`) or, as a walk does, where its figure stands, none where it changes anything of an object itself; and of those it reads as it
    starts, through what follows them (the hand it reaches for)."""
    from palladion.core import Tracker
    from palladion.mobject.animate import AnimationBuilder

    if getattr(type(item), "_COMES_BACK", False):  # what it says: values of the line's own
        return {id(item), *(id(h.node) for h in item._written())}, set()
    if getattr(type(item), "_SETS_VALUES", False):
        return {id(h.node) for h in item._written()}, set()
    if getattr(type(item), "_SETS_PLACE", False):  # a figure's walk: its steps, and where it stands, which is no act's of it
        return {id(h.node) for h in item._handles()}, set()
    if type(item) is not AnimationBuilder or not getattr(item.mobjects[0], "_SETS_VALUES", False):
        return set(), set()  # an ordinary object's changes are not worked out before their time
    try:
        changes = item.changes()
    except (TypeError, ValueError, NotImplementedError):  # it says why where it is carried out
        return set(), set()
    if not all(isinstance(c.node, Tracker) or c.node is item.mobjects[0].node and _only_shifts(item) for c in changes):
        return set(), set()
    return {id(c.node) for c in changes}, _values_read([c.destination for c in changes])


def _of_a_figure(item) -> bool:
    """Whether a leaf changes how a figure is posed, or where one stands."""
    from palladion.mobject.animate import AnimationBuilder

    kind = type(item)
    return getattr(kind, "_SETS_VALUES", False) or getattr(kind, "_SETS_PLACE", False) or kind is AnimationBuilder and getattr(item.mobjects[0], "_SETS_VALUES", False)


def _poses(item) -> bool:
    """Whether a leaf `_of_a_figure` changes how that is posed."""
    from palladion.core import Tracker
    from palladion.mobject.animate import AnimationBuilder

    if type(item) is not AnimationBuilder:
        return not getattr(type(item), "_SETS_PLACE", False)
    try:
        return any(isinstance(c.node, Tracker) for c in item.changes())
    except (TypeError, ValueError, NotImplementedError):
        return True


def _values_read(values) -> set:
    """The ids of the trackers' nodes that `values` read, through whatever follows them."""
    from palladion.core import Tracker
    from palladion.expr.containers import expressions

    from .presence import _read_targets, _stated_exprs

    out, seen, exprs = set(), set(), expressions(values, [])
    while exprs:
        found, exprs = _read_targets(exprs), []
        for t in found:
            n = t.node
            while n is not None and id(n) not in seen:
                seen.add(id(n))
                if isinstance(n, Tracker):
                    out.add(id(n))
                if (figure := n.__dict__.get("_figure")) is not None:  # a joint's: its expressions as they now are
                    figure()._settle()
                exprs += _stated_exprs(n)
                n = n.parent
    return out


def _written(item) -> str:
    """An animation's name as the author wrote it (`.animate` for a builder, `scale(...)` for a line after a play)."""
    from palladion.mobject.animate import AnimationBuilder

    if (line := vars(item).get("_written_as")) is not None:
        return line
    return ".animate" if isinstance(item, AnimationBuilder) else type(item).__name__


def _number(v) -> float | None:
    """`v` as a float where it is known when the timeline is built (a number, or an expression
    of no free variable: `fading.known_number`); None for anything else (an expression of a
    tracker or the time is never forced: it varies)."""
    from palladion.animation.fading import known_number

    try:
        return known_number(v)
    except (TypeError, ValueError):
        return None


def _ends(item, p: float, end, *, rate_only: bool = False) -> float | None:
    """The progress every member of `item` stands at at linear progress `p` (Manim's
    `get_sub_alpha` for each member, reversal included; `rate_only`: the rate function of
    `p` itself, for the animations that apply it so); `end` where a ChangeSpeed gave it.
    None where any member's is not a plain number or the members' differ (a lag under a
    rate function that does not hold its end)."""
    if end is not None:
        return _snap(end)
    try:
        if rate_only:
            values = [item.rate_func(p)]
        else:
            n = 1
            if getattr(item, "lag_ratio", 0):
                from palladion.mobject.membership import reachable

                n = max(1, len(reachable(list(item.mobjects))))
            values = [item.alpha(p, i, n) for i in range(n)]
    except Exception:  # noqa: BLE001 - a rate function that fails here: not known
        return None
    got = [_number(v) for v in values]
    if any(v is None for v in got) or max(got) - min(got) > _TOL:
        return None
    return _snap(got[0])


def _snap(r: float) -> float:
    """0 or 1 within rounding (a remapped rate's end is 1 - 1e-16), else `r`."""
    return 0.0 if abs(r) <= _TOL else 1.0 if abs(r - 1.0) <= _TOL else r


def _partway(r) -> _Decision:
    if r is None:
        return _Decision.unknown(_NO_NUMBER)
    return _Decision.unknown(f"ends partway to its target (its rate function gives {r:g} at the end)")


def _uncovered(r, ends) -> _Decision:
    """A proved entry at a rate end its records do not cover (`ends`)."""
    if r is None:
        return _Decision.unknown(_NO_NUMBER)
    said = " or ".join(f"{e:g}" for e in ends)
    return _Decision.unknown(f"ends where its rate function gives {r:g}, and its end is proved here only where it "
                             f"gives {said}")


def _operands_of(values) -> list:
    """Handles in the container forms that expr.containers.mapped rewrites."""
    import numpy as np

    from palladion.mobject.handle import Mobject

    out: list = []

    def walk(v):
        if isinstance(v, Mobject):
            out.append(v)
        elif isinstance(v, (list, tuple)):
            for x in v:
                walk(x)
        elif isinstance(v, dict):
            for x in v.values():
                walk(x)
        elif isinstance(v, np.ndarray) and v.dtype == object:
            for x in v.flat:
                walk(x)

    walk(values)
    return out


_CONSTANT = ("Or pass the point it reads, taken at this line, instead of the object (`.move_to(c.get_center())`, "
             "`.next_to(c.get_top(), UP)`): a point read here is a constant, the state Manim's play reads when it builds "
             "its target at this line, so the play stands apart and answers. ")
_EARLIER = ("This is a read of state an earlier play left unknown: make that play's end known (a read right after it "
            "is refused, naming how) and this one answers again; the boundary-execution design will answer it as "
            "written. ")
_WHICH_SHAPE = ("a member is replaced on the frame where the other one starts, and nothing says which of the two "
                "shapes that one finds")
_ONE_FRAME = "Or give the first a run_time of a frame, or put a P.Wait of a frame between the two. "
_SPLIT = ("To read it here, say which plays first and which after it: put them in one `P.Sequential(...)` inside the play, in their order "
          "(`.at(...)` still works in it), or start the later one `.at(first.end)`; or play them in separate s.play "
          "calls, which run one after another and so changes the timing. ")


class _Unknown:
    """Why a handle's state at the script's line is not known: the item that left it so.
    `reads`: None where no read is known, else the kinds of read refused (`_category`: a
    paint-only writer leaves the geometry known, an aligning morph the box). `remedy`: a
    remedy of its own, given before the general ones (`_remedy`)."""

    __slots__ = ("item", "why", "reads", "remedy", "fields")

    def __init__(self, item, why: str, reads=None, remedy: str = "", *, fields=None):
        self.item, self.why, self.reads, self.remedy, self.fields = item, why, reads, remedy, fields

    def refuses(self, name: str, h, x) -> bool:
        if self.reads is None:
            return True
        kind = _category(name)
        if self.fields and kind in _PLACING:
            from .settled import TRANSFORM

            if self.fields.keys() & TRANSFORM == {"translation"}:
                if name in _TRANSLATION_FREE and _moves_whole(h, x) and (
                        x is not h or not h._submobjects or h._owns_members()):
                    return False
                if name in ("get_x", "get_y", "get_z") and not _owners_above(x):
                    return "xyz".index(name[-1]) in self.fields["translation"]
        if self.fields and kind == "paint":
            prop = name.removeprefix("get_")
            prop = prop.replace("opacities", "opacity").removesuffix("s")
            if prop in ("emission", "emission_strength"):
                return prop in self.fields
            if prop in ("roughnes", "metalnes"):
                return f"{prop}s" in self.fields
            if prop in ("fill_opacity", "fill_color") and "opacity" in self.fields:
                return True
            if h._is_line() and prop == "stroke_opacity":
                return "opacity" in self.fields
            if prop in ("fill_opacity", "stroke_opacity", "stroke_width", "background_stroke_opacity",
                        "background_stroke_width"):
                return prop in self.fields
            if prop in ("fill_color", "stroke_color", "background_stroke_color"):
                return prop in self.fields or prop.replace("color", "opacity") in self.fields or (
                    prop == "fill_color" and "base_color" in self.fields)
        return kind == "whole" or kind in self.reads


class _ShadowUnavailable(Exception):
    """A handle cannot stand in an independent snapshot of this play."""


def _following(h) -> list:
    """The numbers in `h` that follow a value."""
    from palladion.tex.numbers import DecimalNumber

    out, stack, seen = [], [h], set()
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        if isinstance(x, DecimalNumber) and x.value_tracker is not None:
            out.append(x)
        else:
            stack.extend(x._placed_members())
    return out


def _shadow_family(h) -> list:
    """What a shadow of `h` copies. A number that follows a value has declared its digits by then: its
    shadow shares the stores that place them, which the number itself makes."""
    from palladion.mobject.copying import _handles

    for x in _following(h):
        x._declare()
    return _handles(h)


class _ValueUnknown(Exception):
    """What a value is where a box is read is not known (`ScriptState.shown`), and why."""


class ScriptState:
    """One play-form scene's shadows (the module's docstring)."""

    def __init__(self, scene):
        self.assumed = {}  # the order of two that a read takes from the moments they are held to (`order.Order`)
        self.if_kept: dict[int, list] = {}  # id(real) -> what is to be in `assumed` once a read goes by how it stands
        self._found: list = []  # the same of what the edits being taken go by
        self._occupants = None  # ownership graph, lazy until the first ordered replacement
        self._introductions = []
        self._replacements: dict[int, list] = {}  # unresolved member -> possible later occupants
        self.controls = {}
        self.shows: dict[int, object] = {}  # id(the node of a number's own value) -> the number
        self._sources = {}  # nodes taken by the scene or a play, not by a selection read
        self._updater_seen = False
        self.reading = False
        self.carriers: dict = {}  # id -> what has updaters of the script's own calls on it
        self.then: list = []  # what the functions that ran until each change of a group's members go by (`regroup`)
        self._read: dict = {}  # id -> each node that what the film holds reads
        self._walked: set = set()  # the ids of the values `_reads` has been through
        self._scene = weakref.ref(scene)
        self._include(scene._handles + scene._effect_handles())
        self.facts = Facts(self, scene)  # who is there and in front, each z_index, and what shows
        self.memo: dict = {}  # copy_placed's memo: id(real handle or node) -> its shadow
        self.pinned: list = []  # every real a shadow or a mark names, alive as long as the state
        self.unknown: dict[int, _Unknown] = {}  # id(real) -> why its state is not known
        # id(layout container) -> why an item's is not. Its other items keep their slots, so
        # only a read of the container itself is refused for it.
        self.item_unknown: dict[int, _Unknown] = {}
        self.poses_unknown: dict[int, _Unknown] = {}  # id(a figure) -> what left its pose not known, whatever else is not known of it
        self._acting: tuple = (), None  # the leaves of the play that is taken, and their order
        self._carried: set = set()  # the ids of those that are over by now
        self.ahead: float | None = None  # the second of the play as of which it answers for now (`meanwhile`)
        self.cut = None  # the edit being taken (`settled.Cut`): a box is then read where it starts
        self._over: tuple = ({}, 0)  # the pinned objects by the ids of their nodes, and how many of them are in it
        self._lengths: list = []  # how many flicks each play lasts, or None (`_time`)
        self._laid: list = []  # the frames of each play so far, once something is held to a second of the scene or to one of them (`_just_before`)
        self.updated: dict[int, int] = {}  # id(real) -> the play an `AddUpdater` attached it at
        self._taken: list = []  # the plays, in order
        self._schedule: list = []  # (the play, the item) of each updater item, in order
        self.replaced: dict[int, _Unknown] = {}  # datasets invalidated by a drawing replacement
        self.worn: set[int] = set()  # ids of the sources whose shadow is a copy of their target
        self.drawn: dict = {}  # id(handle) -> `mobject.pose.Drawn`, of what a play or a line drew as another object
        self._inside: dict[int, object] = {}  # id(a part of such a source) -> the source, whose shadow has other parts
        self.in_layers: dict[int, tuple] = {}  # id(a part of a layer) -> (it, the last item that changed it)
        self.redrawn: set[int] = set()  # ids of what a play gave another outline, so that its node stands otherwise than its shadow's
        self.turned: dict[int, list] = {}  # id(real) -> what turned its node (`mobject.turn_to`)
        self.outlines: dict = {}  # what the outline of each path that follows values depends on (`mapped._joined`)
        self.plays = 0  # the plays applied
        self.line = 0  # where the last one stands in the order the script made things (`making_order`)
        self.frame = None  # the camera's frame after them, `((x, y), height)`; None: as authored
        self.nearest = None  # the least height it had at the end of any, in numbers
        self.frame_unknown = None  # `(the animation, why)` where that is not known
        self._framing = False  # whether the play being taken moves it
        self._answers: dict[int, tuple] = {}  # id(handle) -> (weakref, version, what a read of it answers)
        self._copying = "", False  # the edit that a copy made now is for (`copy_for`), and whether for its place alone
        self._temps: dict[int, weakref.ref] = {}  # copies made for one read, read as shadows (`_temporary`)

    # -- the shadows ---------------------------------------------------------------------
    def shadowed(self, h) -> bool:
        return id(h) in self.memo and _is_handle(self.memo[id(h)])

    def touch(self, h):
        """`h`'s shadow, made with its outermost owner's (and that owner's family) the first time."""
        got = self.memo.get(id(h))
        if got is not None and _is_handle(got):
            return got
        from palladion.mobject.copying import copy_placed, shadowing
        from palladion.mobject.plain_reads import Off

        top = _top(h)
        with Off(), shadowing():  # a copy reads what the objects hold, never the script's state
            family = _shadow_family(top)
            # A selection can hold just one child of a transformed owner.
            # Keep that owner's frame: lowered writes are child-local, not
            # scene coordinates as in an author's detached copy.
            for member in family:
                root = _top(member)
                if root is not member and root is not top and not self.shadowed(root):
                    other = _shadow_family(root)
                    copy_placed(root, self.memo, family=other)
                    self.pinned.extend(other)
            copy_placed(top, self.memo, family=family)
            self.pinned.extend(family)
            got = self.memo.get(id(h))
            if got is None:  # not reached from its owner (a part an owner holds beside its members)
                family = _shadow_family(h)
                copy_placed(h, self.memo, family=family)
                self.pinned.extend(family)
                got = self.memo[id(h)]
        return got

    def state(self, h):
        """The last committed pose, or the untouched handle."""
        got = self.memo.get(id(h))
        return got if got is not None and _is_handle(got) else h

    def holds(self, h) -> set | None:
        """The ids of `h`'s family where the film holds one of it, reads one or keeps how one stands: an edit of it is
        then a play of its own."""
        from palladion.mobject import stage
        from palladion.mobject.handle import _marked, _taken_node

        from .asked import reaches
        from .regroup import _functions

        out, stack, held = set(), [h], False
        while stack:  # the family as it stands, as `handle.take` marks it
            x = stack.pop()
            if id(x) in out:
                continue
            out.add(id(x))
            held = held or id(x) in self.facts.here or id(x) in self.memo or id(x.node) in self._read or \
                _marked(x, "_taken_by", _taken_node) is not None
            stack.extend((*x._taken_with(), *x._held_with()))
            if not x.__dict__.get("_lazy"):
                stack.extend(x._submobjects)
        # What stands on a stage comes on with no play of its own: with the first view of that.
        held = held or stage.in_film(h, [x for k, x in self.facts.pinned.items() if k in self.facts.seen]) is not None
        return out if held or reaches([fn for x in self.with_updaters() for fn in _functions(self, x)], out) else None

    def with_updaters(self) -> list:
        """What has, or had, an updater so far."""
        out = dict(self.carriers)
        for _, item in self._schedule:
            out.setdefault(id(item.mobject), item.mobject)
        return list(out.values())

    def _reads(self, values) -> None:
        """Keeps what `values`, which the film holds, read, and what that follows in turn."""
        from palladion.expr.containers import expressions

        exprs = expressions(values, [])
        if not exprs:
            return
        from palladion.timeline.presence import _read_targets, _stated_exprs, _subtree

        while exprs:
            targets = _read_targets([e for e in exprs if id(e) not in self._walked])
            self._walked.update(map(id, exprs))
            exprs = []
            for t in targets:
                above, n = [], t.node.parent
                while n is not None and n is not self._scene().core.root:
                    above.append(n)
                    n = n.parent
                for n in (*_subtree(t.node), *above):
                    if id(n) not in self._read:
                        self._read[id(n)] = n
                        exprs += _stated_exprs(n)

    def _include(self, subjects):
        """A later introduction can bring a control or a foreign updater. Returns what
        `subjects` reach where that holds a part of an equation with no page yet, else None."""
        from palladion.core.shaders import Shader
        from palladion.mobject.samples import AlongSamples
        from palladion.mobject.tracker import ValueTracker

        from palladion.timeline.presence import _stated_exprs, _subtree

        reach, cold = _reach_uncompiled(subjects)
        for h in reach:
            if h.node is not None and id(h.node) not in self._sources:
                self._sources[id(h.node)] = h.node
                self._reads([e for n in _subtree(h.node) for e in _stated_exprs(n)])
            for x in (h, *_own_values(h)):
                if isinstance(x, (ValueTracker, AlongSamples)) or x is h and isinstance(h.node, Shader):  # an effect's own is its reach
                    self.controls[id(x.node)] = x
            if (follow := vars(h).get("_follow")) is not None:
                self.shows[id(follow.value.node)] = h
            if "_updaters" in vars(h):
                self.carriers.setdefault(id(h), h)
            if _carries_updater(h) is not None:
                self._updater_seen = True
        return reach if cold else None

    def _reads_control(self, node):
        """An implicit tracker must be reachable from an actual declaration,
        not just from an offstage handle in a mixed read. Walk the compiler's
        authored roots only on an index miss, following dependent trackers."""
        from palladion.core import Tracker

        from .presence import _read_targets, _stated_exprs

        stack, seen = list(self._sources.values()), set()
        while stack:
            current = stack.pop()
            if id(current) in seen:
                continue
            seen.add(id(current))
            for read in _read_targets(_stated_exprs(current)):
                if read.node is node:
                    return True
                if isinstance(read.node, Tracker):
                    stack.append(read.node)
        return False

    def resolve_controls(self, roots, writing=None, known=None):
        """Fold only tracker components proved constant at this cut. Like
        the compiler, follow the read, even for an implicit tracker with
        no explicit handle on stage. An updater can write a different
        handle through a closure: before admission there is no write set.
        A lowered play supplies the affected node IDs in writing (possibly
        empty); a plain read supplies no such authority. `known`, a dictionary the caller keeps, carries what was found from
        one call to the next at the same cut."""
        from palladion import expr as X
        from palladion.core import Copies, Tracker
        from palladion.mobject.handle import Mobject, take
        from palladion.mobject.values import fold

        if self._updater_seen or self.updated:
            return roots
        held = {} if known is None else known.setdefault("held", {})
        from_read = writing is None
        if from_read:
            writing = ()

        def resolve(e):
            if e.op != X.Op.Read:
                return None
            target = e.owner
            node = getattr(target, "node", None)
            if target.channel == "property" and "_follows" in getattr(node, "__dict__", ()):  # nothing but its expressions
                v = node.__dict__.get("_at_rest") or node.base(node.property_names()[target.property])
                v = fold(X.replace_leaves((X.lift(v[target.component] if isinstance(v, tuple) else v),), resolve)[0])
                return None if isinstance(v, X.Expr) else X.lift(v)
            if target.channel == "world" and isinstance(node, Copies):  # by which one of the copies is where the whole is (`field[17]`)
                key = id(node), "world"
                if key not in held:
                    held[key] = self._where_stands(node, writing)
                M = held[key]
                return None if M is None else X.lift(float(M[target.component % 4, target.component // 4]) if target.component % 4 < 3 else float(target.component == 15))
            if (not isinstance(node, Tracker) or not node.takes_over or target.channel != "property" or  # a part of a paint
                    target.property != type(node).value.pid or id(node) in writing or node.clips("value")):
                return None
            key = id(node), target.component
            if key in held:
                return held[key]
            held[key] = None  # a cycle has no proved literal
            h = self.controls.get(id(node))
            if h is None:
                # Lowered writes are timeline declarations. Plain reads
                # need independent evidence before they may take a node.
                if from_read and not self._reads_control(node):
                    return None
                # The compiler includes implicit trackers. Take the same
                # base-edit guard here so later edits cannot rewrite the cut.
                h = self.controls[id(node)] = Mobject(node)
                take([h], self._play)
            if self._marked(h, whole=True, operand=True):
                return None
            # An implicit handle can be new even when a figure has already moved
            # this tracker through its own handle. Both read the same node shadow.
            v = self.memo.get(id(node), node).base("value")
            v = v[target.component] if isinstance(v, tuple) else v  # one number of a field's or a table's moment, or an effect's reach
            if isinstance(v, X.Expr):
                v = fold(X.replace_leaves((v,), resolve)[0])
                if isinstance(v, X.Expr):
                    return None
            held[key] = v
            return v

        return X.replace_leaves(roots, resolve, done=None if known is None else known.setdefault("done", {}))

    def _where_stands(self, node, writing):
        """A node's transform in the scene as the plays so far have left it, 3 by 4 numbers; None where that is not known, or
        where it is not on the scene, so that a line may move it still."""
        import numpy as np

        from palladion.core import PLACING
        from palladion.core.nodes import _Container
        from palladion.flow.start import stands

        n = node
        while n is not None and n is not self._scene().core.root:
            h = self.of_node(n)
            if h is None and id(n) not in self._sources or id(n) in writing or any(map(n.clips, PLACING)) or isinstance(n.parent, _Container):
                return None
            if h is not None and self._marked(h, whole=True, operand=True):
                return None
            n = n.parent
        M = stands(node)
        return M if np.isfinite(M).all() else None

    def mark_unknown(self, h, item, why: str, *, reads=None, remedy: str = "") -> None:
        """`h`'s family, and every owner above it, end the play in a state not known here
        (`reads`: the kinds of read refused, None for every read). A mark refusing every read
        stands over one that refuses some; two that refuse some refuse what either does."""
        from palladion.mobject.membership import reachable

        mark = _Unknown(item, why, reads, remedy)
        if _of_a_figure(item) and _poses(item):
            self.poses_unknown.setdefault(id(getattr(h, "_itself", h)), mark)
        for real in reachable([h]):
            for x in (real, *_own_values(real)):
                self._mark(x, mark)
        self._mark_above(h, mark)

    def _mark(self, real, mark: _Unknown, marks=None) -> None:
        marks = self.unknown if marks is None else marks
        cur = marks.get(id(real))
        if cur is None or (cur.reads is not None and mark.reads is None):
            marks[id(real)] = mark
        elif cur.reads is not None and (cur.fields or not mark.reads <= cur.reads):
            cause = mark if cur.fields else cur
            marks[id(real)] = _Unknown(cause.item, cause.why, cur.reads | mark.reads, cause.remedy)
        self.pinned.append(real)

    def _mark_above(self, h, mark: _Unknown) -> None:
        if is_cutter(h):  # it stands in no box, that of what it goes along with neither
            return
        for owner in _owners_above(h):
            self._mark(owner, mark, self.item_unknown if getattr(owner, "LAYS_OUT", False) else None)

    def _marks(self, family):
        """Each object a read of `family` depends on that is not known here, with why."""
        within = {id(x) for x in family}
        for x in _contributors(family):
            for marks in (self.unknown, self.item_unknown) if id(x) in within else (self.unknown,):
                if (mark := marks.get(id(x))) is not None:
                    yield x, mark

    def regrouped(self, old: dict) -> None:
        """The author's groups have new members, and `old[id(group)]` stands for each in the plays so far."""
        from .owners import SequentialSlots

        for h in [h for h in self.pinned if id(h) in old]:
            if h.node is None and (shadow := self.memo.pop(id(h), None)) is not None:
                vars(h).update(_style=dict(shadow._style), _background=dict(shadow._background), _z_index=shadow._z_index,
                               _visible=vars(shadow).get("_visible", True))
                self.worn.discard(id(h))  # it answers by its members again, each of which that play left unknown
                self.drawn.pop(id(h), None)
        self._introductions = [old.get(id(h), h) for h in self._introductions]
        if self._occupants is not None:
            self._occupants = SequentialSlots(self._scene()._manim, self, [
                (item, [old.get(id(h), h) for h in entries]) for item, entries in self._occupants.changes])
        self._answers.clear()

    # -- a play ------------------------------------------------------------------------
    def _introduced(self, item) -> None:
        from palladion.animation.add import lists

        if lists(item):
            self._introductions.extend(getattr(item, "_subjects_given", item.mobjects))

    def _slots(self, leaf, ordered: bool) -> None:
        """Apply one leaf's structural change; fall back to possible occupants where its
        place among the changes of the same play is not known (`ordered`).

        A replacement may edit one of several lists holding the same member,
        or remove the target from a different list. Never pick a list here.
        Mark those collections (not the target itself) unreadable. For an
        edit that can project onto changed slots, include every possible
        occupant, transitively, even within the same Succession.
        """
        from palladion.morph.transform import ReplacementTransform
        from palladion.timeline.lens import can_project_slots, slot_sources
        from palladion.timeline.owners import SequentialSlots
        from palladion.timeline.scenelist import ManimRaises, Unmodelled

        item = leaf.item
        self._introduced(item)
        scene = self._scene()
        if (type(item) is ReplacementTransform and ordered and not self._replacements
                and not scene._manim.members):
            if self._occupants is None:
                self._occupants = SequentialSlots(scene._manim, self)
            try:
                self._occupants.change(item, self._introductions)
            except (ManimRaises, Unmodelled):
                pass  # the compile gives the list-order diagnostic
            else:
                self._introductions.clear()
                return

        if isinstance(item, ReplacementTransform):
            source, target = item.mobject, item.target_mobject
            self._replacements.setdefault(id(source), []).append(target)
            mark = _Unknown(item, "can change this collection's slots",
                            remedy="Read a fresh Group of the intended members instead. ")
            for h in (source, target):
                for ref in h._parents.values():
                    if (parent := ref()) is not None:
                        self._mark(parent, mark, self.item_unknown if getattr(parent, "LAYS_OUT", False) else None)
        if not self._replacements or leaf.decision.kind == _NOOP or not can_project_slots(item):
            return
        seen = set()
        for subject in _touched(item):
            pending = list(slot_sources(subject, self._replacements))
            while pending:
                source = pending.pop()
                if id(source) in seen:
                    continue
                seen.add(id(source))
                for target in self._replacements[id(source)]:
                    self.mark_unknown(target, item, f"may reach {target!r} through a replaced slot of {subject!r}",
                                      reads=_PAINT if _paints_only(item) else None,
                                      remedy="Animate a fresh Group of the intended members instead. ")
                    if id(target) in self._replacements:
                        pending.append(target)
                    pending.extend(slot_sources(target, self._replacements))

    def played(self, item, declared: bool = False) -> None:
        """Take one play: each of its animations at the end it has alone, in the order the
        script puts them. Two that write one object with no order between them leave it unknown.
        So a `declared` timeline is taken too, as one play.

        **What an animation keeps of where things stand** it says by three hooks, whatever the tree they are in. `_in_play(play, later, about)`: the
        script has come to the play, before any of it starts: the play's number, how many seconds after its begin the animation's own time starts at
        the least (a member of a group that overlaps, or goes at another pace, is come to when that is), and what gives that of a word or of an
        item's edge. `_starts_here(state)`: it begins, and the state is what all that is over by then have left, and nothing that plays beside it; they
        begin one after another by the frames at which the compile begins them (`clocks.When`), those of one frame as the tree has them, and where only
        the build knows a frame, after what is proved to be over by then. `_has_played()`: all of
        the play is over. (The speed that an act leaves a value with is met where the clips are written, `rests`.)"""
        from palladion.mobject.making_order import SEQ
        from palladion.mobject.membership import CHANGES

        from .order import Order

        self.plays += 1
        self._taken.append(item)
        self.line = next(SEQ)
        self._play = item
        leaves: list[_Leaf] = []
        self._leaves(item, leaves, end=None)
        self._framed(item, leaves)
        # What a replacement puts on that is in sight stays as it is, so what acts on the other one is not for it.
        self._in_sight = {id(h) for leaf in leaves if (h := getattr(leaf.item, "target_mobject", None)) is not None
                          and self.facts.on_stage(h)}
        holds = self._holds(leaves)
        self._clock = self._when_of(item) if len(leaves) > 1 or holds or any(hasattr(leaf.item, "_in_play") for leaf in leaves) else None
        order = Order(item, self._scene().core, self.assumed, when=self._clock) if len(leaves) > 1 or holds else None
        self._acting = leaves, order
        for told in CHANGES:
            told()
        self._comes_to(leaves, order)
        self.facts.play(leaves, order)
        for leaf in leaves:
            self._reads(list(vars(leaf.item).values()))
        acting = []
        for leaf in leaves:
            # Follow the same handles the timeline takes. A replacement
            # target can carry an updater even when only the source moves.
            reach = self._include(leaf.item._handles())
            if reach is None:
                if not _bystander(leaf.item):
                    acting.append(leaf)
                else:
                    self._introduced(leaf.item)
                continue
            # The build compiles the TeX; until then nothing says which glyphs the part has.
            mark = _Unknown(leaf.item, "moves a part of an external equation that is not compiled yet",
                            remedy="Bind the equation with scene.materialize_tex(eq) before this play. ")
            for h in reach:
                self._mark(h, mark)
                self._mark_above(h, mark)
        # Record the actual source family before a parallel play can
        # conservatively mark *everyone's* endpoint pose unknown.
        from palladion.mobject.membership import reachable
        from palladion.morph.transform import ReplacementTransform, Transform

        for leaf in acting:
            if isinstance(leaf.item, (Transform, ReplacementTransform)):
                mark = _Unknown(leaf.item, "changes the source drawing without defining a dataset for the result")
                for h in reachable([leaf.item.mobject]):
                    self.replaced.setdefault(id(h), mark)
                    self.pinned.append(h)
        units = self._in_order(acting, order)
        # A control read in a lowered expression is live, not necessarily
        # captured at this leaf's start. Use its held literal only if the
        # entire play leaves it alone (irrespective of argument order).
        writing = set()
        if (self.controls or self.shows) and len(acting) > 1:
            writing = {id(x.node) for leaf in acting for h in reachable(_touched(leaf.item)) for x in (h, *_own_values(h, leaf.item))}
            writing.update(id(t.node) for leaf in acting if (t := vars(leaf.item).get("tracker")) is not None)
        for leaf in acting:
            if leaf.tangle is not None and isinstance(leaf.item, ReplacementTransform):
                self._slots(leaf, False)  # the others may meet either shape, whichever is taken first
        waiting = self._fits(acting, order)
        filled = self._filled()
        learns = [leaf for leaf in acting if hasattr(leaf.item, "_starts_here")]
        turns = _Turns(units, order) if learns else ((None, unit) for unit in units)
        self._acting, self._carried, settled = (acting, order), set(), []  # what figures of this play come to, for those that begin after it: the others start from what it was
        for begins, unit in turns:
            if begins is not None:
                if begins.begun:
                    continue
                settled, long = self._publish(settled, None, order), [leaf.item.length for leaf in learns]
                self._begins(begins, declared)
                if [leaf.item.length for leaf in learns] != long and order is not None:  # one is as long as its way is from where it has turned out to begin
                    self._clock = self._when_of(item)
                    order = Order(item, self._scene().core, self.assumed, when=self._clock)
                    left = [leaf for leaf in acting if id(leaf) not in self._carried]
                    self._acting = acting, order
                    self._comes_to([leaf for leaf in left if not leaf.begun], order)
                    turns.lay(self._in_order(left, order), order)
                continue
            self._carried.update(map(id, unit))
            settled = self._publish(settled, unit[0] if len(unit) == 1 and _of_a_figure(unit[0].item) else None, order)
            for leaf in unit:
                self._as_held(leaf.item)
            if self._filled() != filled:  # an earlier leaf filled a slot
                unit = [self._refilled(leaf) for leaf in unit]
                self._carried.update(map(id, unit))
            self._found = []
            for leaf in unit:
                leaf.held = self._held(leaf, holds, order)
                self._fits_now(leaf, waiting)
                if self.worn and leaf.decision.kind != _NOOP:
                    self._apart_from_its_whole(leaf.item)
            if (len(unit) > 1 or unit[0].spans) and self._together(unit, writing):
                self._goes_by(unit, unit[0].kept)
                continue
            for leaf in unit:
                self._slots(leaf, leaf.tangle is None)
                if leaf.tangle is not None:
                    self._tangle(leaf, *leaf.tangle)
                elif self._settle(leaf):
                    cut = self._prepared(leaf, writing)
                    if cut is not None and _of_a_figure(leaf.item):
                        settled.append((leaf, cut))
                    elif cut is not None:
                        cut.publish()
            self._goes_by(unit)
        self._publish(settled, None, order)
        self._acting = (), None
        self._answers.clear()
        for leaf in acting:
            if (then := getattr(leaf.item, "_has_played", None)) is not None:
                then()

    @staticmethod
    def _as_held(item) -> None:
        """Notes how a hand has what changes its shape, as that begins: from there its outlines are taken (`rig.holding.place`)."""
        from palladion.mobject import membership

        if not membership.HELD[0] or not getattr(item, "_changes_shape", False):
            return
        for h in {id(h): h for m in (item.mobject, item.target_mobject) if m is not None for h in m.get_family()}.values():
            if (of := vars(h).get("_lent")) is not None and of.hands:
                with contextlib.suppress(DiagnosticError):  # not known at this line: they are taken from where it is in the film
                    vars(item).setdefault("_held_at", {})[id(of.node)] = of.matrix_now()

    def _comes_to(self, leaves, order) -> None:
        """Tells what asks for it (`_in_play`) that the script has come to its play, and when in that it begins."""
        for leaf in leaves:
            if (comes := getattr(leaf.item, "_in_play", None)) is not None:
                comes(self.plays, self._seconds(leaf, order)[0], lambda point: self._about(point, order))

    def _ended(self, leaf, other, order) -> bool:
        """Whether a leaf of the play has ended as another begins."""
        if other.found is not None:
            return id(leaf) in other.found
        a, b = leaf.seats(other)
        if a is b:  # two of one group, on its clock
            return self._seconds(leaf, order)[1] <= self._seconds(other, order)[0] + 1e-6
        return order.when.apart(a, b) or order.before(a, b)

    def _publish(self, settled: list, leaf, order) -> list:
        """Has the script know the ends in `settled`, `[(a leaf, its cut)]`: of those that are over as a leaf begins, or of all. The rest comes back."""
        left = []
        for x, cut in settled:
            if leaf is None or self._ended(x, leaf, order):
                cut.publish()
            else:
                left.append((x, cut))
        return left

    def beside(self, item) -> list:
        """What else of this play goes on as one of its animations begins, and since when at the least: `[(that, seconds)]`."""
        acting, order = self._acting
        this = next((leaf for leaf in acting if leaf.item is item), None)
        if this is None or order is None:
            return []
        begins = self._seconds(this, order)[0]
        return [(leaf.item, begins - at) for leaf in acting if leaf is not this and not self._ended(leaf, this, order) and (at := self._seconds(leaf, order)[0]) < begins]

    @contextlib.contextmanager
    def meanwhile(self, seconds: float, nodes: set):
        """While it is asked how things are so many seconds after the play begins, by the frame that then comes, as far as they go by what `nodes` (their ids) hold:
        the edits beside the animation that asks have come so far. Gives a list that comes to say whether any have (`"moved"`), and of any that nobody can say here (`"unknown"`)."""
        from palladion.mobject.animate import AnimationBuilder
        from palladion.mobject.membership import reachable

        from .animation import played
        from .settled import Cut

        acting, order = self._acting
        rate, was, out = self._scene().frame_rate, [], []
        at = math.ceil(seconds * rate - 1e-6) / rate
        late = [(self._seconds(leaf, order)[0], k, leaf) for k, leaf in enumerate(acting) if id(leaf) not in self._carried and not hasattr(leaf.item, "_starts_here")]
        try:
            for _, _, leaf in sorted(late, key=lambda e: e[:2]):
                share = self._share(leaf, order, at)
                if not share or share >= 1 and leaf.decision.kind == _NOOP or not any(h.node is not None and id(h.node) in nodes for h in reachable(_touched(leaf.item))):
                    continue
                try:
                    follows = leaf.decision.kind == _EDIT or share < 1 and leaf.decision.kind == _NOOP and type(leaf.item) is AnimationBuilder  # there and back
                    rate = None if share >= 1 or leaf.within is None else played(leaf.within).rate_func
                    writes = Cut(self, leaf, set(), min(share, 1.0), rate).writes if follows and leaf.tangle is None else None
                except Exception:  # noqa: BLE001 - one that needs the solve
                    writes = None
                if writes is None or any(None in result for _, prop, result, _ in writes if prop in _WHERE):
                    out.append("unknown")
                for h, prop, result, _ in writes or ():
                    if prop in _WHERE and None not in result:
                        node = self.touch(h).node
                        was.append((node, prop, node.base(prop)))
                        setattr(node, prop, tuple(result) if len(result) > 1 else result[0])
                        out.append("moved")
                self._answers.clear()
            self.ahead = at if was else None
            yield out
        finally:
            self.ahead = None
            for node, prop, v in reversed(was):
                setattr(node, prop, v)
            self._answers.clear()

    def _share(self, leaf, order, second: float) -> float:
        """How much of a leaf's own time has gone by a second of its play, at the pace of the groups that it is in."""
        when, frame = self._clock if order is None else order.when, second * float(self._scene().frame_rate)
        item = next((x for x in (leaf.within, leaf.written, leaf.item) if x is not None and x in when), None)
        if item is not None:
            return when.share(item, frame)
        begins, ends = self._seconds(leaf, order)
        return 1.0 if second >= ends - 1e-6 else max((second - begins) / (ends - begins), 0.0)

    def pace(self, item) -> tuple | None:
        """Of an animation of the play that the script has come to, in something whose rate is its own: `(the play's second at a share of its time, that at a second)`."""
        acting, order = self._acting
        leaf = next(leaf for leaf in acting if leaf.item is item)
        when, rate = self._clock if order is None else order.when, float(self._scene().frame_rate)
        if item not in when or not any(g.rate_func is not linear for g in leaf.groups):
            return None
        return (lambda share: when.when(item, share) / rate), (lambda second: when.share(item, second * rate))

    def times(self, item) -> tuple[float, float]:
        """How many seconds after its play an animation of the one that the script has come to begins, and is over, at the least."""
        acting, order = self._acting
        return self._seconds(next(leaf for leaf in acting if leaf.item is item), order)

    def acts_with(self, item) -> list:
        """What else is in the play that an animation of it is in, each with its times as this one begins: `[(that, "over" by then or None, its start less this one's,
        its end less that)]`, in seconds, of which those two are known at the least."""
        acting, order = self._acting
        this = next((leaf for leaf in acting if leaf.item is item), None)
        if this is None:
            return []
        begins = self._seconds(this, order)[0]
        return [(leaf.item, "over" if order is not None and self._ended(leaf, this, order) else None, *(t - begins for t in self._seconds(leaf, order))) for leaf in acting if leaf is not this]

    def since(self, item, that) -> tuple[float, float] | None:
        """How many seconds before `item`, which begins now, another animation did that the script has come past, and how many it lasts, at the least; None where that isn't known."""
        for x, _, begins, over in self.acts_with(item):
            if x is that:
                return -begins, over - begins
        now, rate = self._clock.begins() if self._clock is not None else None, self._scene().frame_rate
        if now is None or (was := self._was_at(that)) is None:
            return None
        return float(now - was[0]) / float(rate) + self.times(item)[0], float(was[1] - was[0]) / float(rate)

    def begins_with(self, item) -> None:
        """Has another animation of the play that starts with one that starts now, or before it, learn from where, as that one goes by it."""
        for leaf in self._acting[0]:
            if leaf.item is item and not leaf.begun:
                self._begins(leaf)

    @contextlib.contextmanager
    def as_it_begins(self, cut):
        """While an edit asks for what the play leaves alone until that starts: only what goes on by then has changed it."""
        from palladion.mobject.membership import reachable

        was = cut.writing
        cut.writing = {id(h.node) for item, _ in self.beside(cut.item) for h in reachable(_touched(item))} & set(was or ())
        try:
            yield
        finally:
            cut.writing = was

    def _begins(self, leaf, declared: bool = False) -> None:
        """`leaf` learns from where it starts, as things stand now. One of which that isn't known goes from where its object stood when it was made."""
        subject = leaf.item.mobjects[0]
        leaf.begun, leaf.found = True, frozenset(self._carried)
        try:
            self.touch(subject)
            leaf.item._starts_here(self)
        except _ShadowUnavailable:
            pass  # it is said where the leaf is carried out
        except DiagnosticError as e:
            if e.code != CODE or not (declared or leaf.tangle is not None or leaf.decision.kind != _EDIT or self._marked(subject, whole=False)):
                raise

    def _seconds(self, leaf, order) -> tuple[float, float]:
        """How many seconds after its play a leaf's own time starts, and ends, at the least."""
        when = self._clock if order is None else order.when
        item = next((x for x in (leaf.written, leaf.item, leaf.clip) if x in when), leaf.place)
        starts, ends = when.own(item) if item in when else (0.0, float(leaf.place.run_time or 0) * self._scene().frame_rate)
        return tuple(float(k / self._scene().frame_rate) for k in (starts, ends))

    def _about(self, point, order) -> float:
        """How many seconds after its play a word or an item's edge is at the least."""
        return float((self._clock if order is None else order.when).point(point)[0] / self._scene().frame_rate)

    def _when_of(self, play):
        """The frames of `play`, which the script comes to now."""
        from .clocks import When

        return When(play, self._scene().core, self._just_before, self._was_at)

    def _just_before(self):
        """The frames of the play before the one that is taken; None for the first."""
        from .clocks import When
        from .delays import settled

        core = self._scene().core
        for play in self._scene()._plays[len(self._laid):]:
            before = self._laid[-1] if self._laid else None
            with settled(play, core.frame):
                self._laid.append(When(play, core, lambda before=before: before, self._was_at))
            self._laid[-1].begins()
        return self._laid[-1] if self._laid else None

    def _was_at(self, item) -> tuple | None:
        """`(begins, over, how much later each may be)` of what was played before, by the scene's frames."""
        for when in reversed(self._laid):
            if item in when and (begins := when.begins()) is not None:
                first, last = when.frames(item)
                return begins + first, begins + last, *when.later(item)
        return None

    def _fits(self, acting, order) -> dict:
        """Checks each motion into an area (`layout/moving_in.py`) that starts from what stands before the play.
        Gives those that another animation of the play may come before, `{id(its fits): that one}`."""
        out = {}
        if not any("_placed_in" in vars(leaf.item) for leaf in acting):
            return out
        from palladion.layout import moving_in
        from palladion.mobject.membership import reachable

        for leaf in acting:
            if not (placed := vars(leaf.item).get("_placed_in")):
                continue
            family = {id(x) for x in reachable(leaf.item.mobjects)}
            from_start = not leaf.sealed and not any(g.lag_ratio for g in leaf.groups)
            first = next((x for x in acting if x is not leaf and not family.isdisjoint(map(id, reachable(_touched(x.item))))
                          and not (from_start and order.no_sooner(leaf.place, x.place))), None)
            moving_in.check_updaters(self, leaf, order)
            if first is None:
                moving_in.check(self, leaf.item)
            else:
                out[id(placed)] = first
        return out

    def _fits_now(self, leaf, waiting: dict) -> None:
        first = waiting.pop(id(vars(leaf.item).get("_placed_in")), None)
        if first is None:
            return
        from palladion.layout import moving_in

        if leaf.tangle is not None:
            moving_in.refuse_changed(leaf.item, leaf.tangle[0].item, known=False)
        moving_in.check(self, leaf.item, first.item)

    def standing(self, h):
        """A copy of `h` as what has been carried out leaves it, to be measured; None where that is not known
        (what its updaters move is `moved_by`'s to say)."""
        from palladion.mobject.membership import reachable

        family = reachable([h])
        if any(mark.refuses("get_corner", h, x) for x, mark in self._marks(counted(h, family))):
            return None
        return self._made_for_read(h, family, {})

    def has_updaters(self, h) -> bool:
        from palladion.mobject.membership import reachable

        return any(id(x) in self.updated or "_updaters" in vars(x) for x in _contributors(counted(h, reachable([h]))))

    def updated_since(self, h, since: int, leaf=None, order=None) -> list:
        """The updaters that may have run on what a box of `h` goes by between the line that follows play
        `since` and now, or the start of `leaf` in the play being taken (`order`, its): `(carrier, function,
        site)` each."""
        from palladion.animation.updaters import _events
        from palladion.mobject.membership import reachable

        from .order import Order, length

        frame = self._scene().core.frame
        now = self.plays - (leaf is not None)
        if leaf is not None and order is None:
            order = Order(self._play, self._scene().core, self.assumed)

        def passes(play: int, item, end: int, at) -> bool:
            """Whether time may pass from the line after `play`, or `item` of the play being taken, to the line
            after `end`, or the start of `at` in the play being taken."""
            if item is None and any(length(x, frame) != 0 for x in self._taken[max(play, since):end]):
                return True
            return at is not None and not order.no_sooner(at, self._play if item is None else item)

        out = []
        for x in _contributors(counted(h, reachable([h]))):
            on, held = [], False  # what is attached, and whether it is suspended, as its calls and the items leave it
            for play, kind, fn, site, item in (*((0, e.kind, e.fn, e.site, None) for e in _events(x)),
                                               *self._items_on(x)):
                here = item if play > now else None  # an item of the play being taken
                if here is not None and order.listed(leaf.place, item):
                    break
                if kind == "add":
                    on.append((x, fn, site, play, here))
                elif kind == "resume":
                    held, on = False, [(*u[:3], play, here) for u in on]
                else:
                    gone = [u for u in on if kind != "remove" or u[1] == fn]
                    if play > since and not held:  # it ran until then
                        out += [u for u in gone if passes(*u[3:], now if here is not None else play - 1, here)]
                    if kind == "suspend":
                        held = True
                    else:
                        on = [u for u in on if not any(u is g for g in gone)]
            if not held:
                lagged = leaf is not None and any(g.lag_ratio for g in leaf.groups)
                out += [u for u in on if lagged or passes(*u[3:], now, None if leaf is None else leaf.place)]
        return [u[:3] for u in out]

    def _items_on(self, x):
        """`(play, kind, function, site, item)` of each updater item that acts on `x`."""
        from palladion.animation.updaters import _family

        for play, item in self._schedule:
            whole = item.kind in ("clear", "suspend", "resume") and item.recursive
            if any(m is x for m in _family(item.mobject, whole)):
                yield play, item.kind, item.update_function, item.site, item

    def moved_by(self, h, updaters: list):
        """The first of `updaters` that writes, or may write, where a part of `h` is, its size or its points:
        `(carrier, function, site, whether that is known)`; None where they only paint."""
        from palladion.animation.updaters import trace
        from palladion.core.timing import FLICKS_PER_SECOND
        from palladion.mobject.membership import reachable

        family = reachable([h])
        parts = {id(x.node) for x in family if x.node is not None}
        above = {id(x.node) for x in _contributors(family)} - parts
        for x, fn, site in updaters:
            try:
                writes = trace([fn], x, dt=self._scene().core.frame / FLICKS_PER_SECOND).writes.values()
            except Exception:  # noqa: BLE001 - one that is only known as it runs
                return x, fn, site, False
            for w in writes:
                if w.prop in _PAINTED:
                    continue
                node = w.node
                if id(node) in above:
                    return x, fn, site, True
                while node is not None:
                    if id(node) in parts:
                        return x, fn, site, True
                    node = node.parent
        return None

    def _framed(self, play, leaves) -> None:
        """The camera's frame at the end of `play`: each of its animations in time order."""
        from palladion.plot.camera import FrameAnimation

        moves = [leaf for leaf in leaves if isinstance(leaf.item, FrameAnimation)]
        self._framing = bool(moves)
        if not moves or self.frame_unknown is not None:
            return
        from .order import Order
        from .view import frame_of

        order = Order(play, self._scene().core, self.assumed) if len(moves) > 1 else None
        left, (centre, height) = moves, self.frame or frame_of(self._scene())
        while left:
            first = [a for a in left if all(a is b or order.before(a.item, b.item) for b in left)]
            if len(first) != 1:
                self.frame_unknown = left[1].item, "plays beside another animation of the frame, in no known order"
                return
            (leaf,), left = first, [a for a in left if a is not first[0]]
            r = _ends(leaf.item, 1.0, leaf.end)
            if r is None:
                self.frame_unknown = leaf.item, _NO_NUMBER
                return
            centre, height = leaf.item.ends_at(centre, height, r)
        self.frame = centre, height
        if not isinstance(height, Expr):  # of one that follows a value nothing is known here
            self.nearest = min(height, self.nearest or height)

    def _refilled(self, leaf):
        """`leaf` on what now stands in its groups' slots."""
        if leaf.written is None:
            return leaf
        new, now = self._leaf(leaf.written, leaf.end, leaf.place), copy.copy(leaf)
        now.item, now.decision = new.item, new.decision
        return now

    @staticmethod
    def _holds(leaves) -> dict:
        """`{id(node): [the leaves whose clip keeps its live values still]}`."""
        from palladion.mobject.membership import reachable

        out: dict[int, list] = {}
        for leaf in leaves:
            asked = vars(leaf.item).get("suspend_mobject_updating")
            subjects = leaf.item._handles() if leaf.group_holds else leaf.item.mobjects if asked else ()
            try:
                family = reachable(subjects)
            except ValueError:  # what it edits is not known either (`_in_order`)
                continue
            for h in family:
                if h.node is not None:
                    out.setdefault(id(h.node), []).append(leaf)
        return out

    def _held(self, leaf, holds: dict, order) -> dict:
        """The nodes a hold covers for the whole of `leaf`'s clip, `{id(node): True}`: their live
        values come back at the end, so what `leaf` makes of them does not last. None where
        nothing says whether the two play at once."""
        if not holds:
            return {}
        out, brief = {}, self._brief(leaf, order)
        for node, others in holds.items():
            for other in others:
                if other.clip is leaf.clip or (brief and any(g is x for g in leaf.groups for x in other.groups)):
                    out[node] = True
                    break
                short = self._brief(other, order)
                if brief or short or order.before(leaf.place, other.place) or order.before(other.place, leaf.place):
                    continue
                if brief is False and short is False and order.together(leaf.clip, other.clip):
                    out[node] = True  # the build takes only equal windows
                    break
                out[node] = None
        return out

    def _brief(self, leaf, order) -> bool | None:
        """Whether `leaf`'s clip rounds to no frames; None where its group's clock decides."""
        from palladion.core import timing as T

        from .composition import AnimationGroup

        kind, lo, *_ = leaf.clip.length
        if kind != "fixed":
            return False
        flicks = T.to_flicks(lo)
        if leaf.clip is not leaf.place:  # a member of a sequence inside a lagged group, or an instant one
            return True if not flicks else False if flicks >= 2 * order.core.frame else None
        if not flicks or not isinstance(order.places.get(id(leaf.clip), (None,))[0], AnimationGroup):
            return T.rounds_away(flicks, order.core.frame)
        return False if order.lasts(leaf.clip) else None

    def _filled(self) -> int:
        return 0 if self._occupants is None else len(self._occupants.owners.edges)

    def _prepared(self, leaf, writing):
        try:
            return self._prepare(leaf, writing)
        except _ShadowUnavailable as e:
            self.mark_unknown(leaf.decision.subject, leaf.item,
                              f"has no independent snapshot at the script's line ({e})")
        return None

    def _together(self, leaves, writing) -> bool:
        """Takes edits of one object that overlap as the compile makes them one (`settled.Together`), where they leave the
        same whichever way their times fall."""
        from .settled import Together

        edits = [leaf for leaf in leaves if leaf.decision.kind != _NOOP]
        if (swap := next((leaf for leaf in edits if leaf.decision.kind == _REPLACE), None)) is not None:
            for leaf in leaves:
                if leaf not in edits:
                    self._slots(leaf, True)
            return self._beside_a_shape(swap, [leaf for leaf in edits if leaf is not swap], writing)
        if any(self._marked(leaf.decision.subject, whole=False) for leaf in edits):
            return False
        made, *others = [Together(self, edits, x, writing).cuts for x in zip(*(leaf.spans for leaf in edits))] or [None if edits else ()]
        if made is None or not all(got is not None and _leave_the_same(made, got) for got in others):
            return False
        for leaf in leaves:
            self._slots(leaf, True)
        for cut in made:
            cut.publish()
        return True

    def _beside_a_shape(self, swap, leaves, writing) -> bool:
        """`swap`, a change of shape, and the edits of the same object that start with it: they leave what it makes of
        the object as they would have found it, had they come after it."""
        from palladion.morph.transform import ReplacementTransform

        from .lens import at_script_cut

        if any(self._marked(leaf.decision.subject, whole=False) for leaf in leaves):
            return False
        self._slots(swap, True)
        if not self._settle(swap):
            return False
        cut = self._prepared(swap, writing)
        if cut is not None:
            cut.publish()
        if isinstance(swap.item, ReplacementTransform):
            stands = _InPlace(swap.item.mobject, swap.item.target_mobject, self._occupants)
            for leaf in leaves:
                leaf.item = at_script_cut(leaf.written, stands)
                leaf.decision = self._decide(leaf.item, leaf.end)
        if self._together(leaves, writing):
            return True
        for leaf in leaves:
            self._tangle(leaf, swap, "both change one object", "")
        return True

    def _goes_by(self, leaves, kept=None) -> None:
        """Keeps that where `leaves` leave their objects goes by `kept`, and by what that of the objects they read does."""
        from palladion.mobject.membership import reachable

        if not kept and not self.if_kept:
            return
        for leaf in leaves:
            try:
                written = reachable(_touched(leaf.item))
                read = {id(x) for x in _contributors(reachable([*leaf.item._handles(), *leaf.decision.operands, *written]))}
            except ValueError:  # a family that cannot be walked, whose state is not known
                continue
            by = {id(one): one for one in (kept, *self._found, *(k for x in read for k in self.if_kept.get(x, ()))) if one}
            for x in written if by else ():
                self.if_kept[id(x)] = [*by.values()]
                self.pinned.append(x)

    def _went_by(self, objects) -> None:
        """A read goes by how `objects` stand: what that goes by is to hold even where something waits (`late_cues`)."""
        from .order import take_up

        for one in [one for x in objects for one in self.if_kept.get(id(x), ())] if self.if_kept else ():
            if self.cut is not None:
                self._found.append(one)
                continue
            take_up(self.assumed, one)
            one.clear()

    @staticmethod
    def _go_by_the_moment(unit, leaves, uses, order) -> set:
        """Those of `unit` that read an object while an accent or an entrance has it elsewhere for the moment, which is not
        followed here, and those that share an object with them."""
        out = {i for i in unit for j in unit if leaves[i].decision.kind != _NOOP == leaves[j].decision.kind and
               uses[i].reads & uses[j].writes and not order.no_sooner(leaves[i].place, leaves[j].place)}
        written = set().union(*(uses[i].writes for i in out))
        while more := {j for j in unit if j not in out and written & (uses[j].writes | uses[j].reads | uses[j].above)}:
            out |= more
            written.update(*(uses[j].writes for j in more))
        return out

    def _times(self, leaves, uses, order) -> bool:
        """Whether it is known when edits that overlap start: notes the frames that each runs over, one pair for each way
        that they may fall. What leaves its object as it found it can play at any time. A path that moves while another
        walks along it is not followed. A change of shape is known beside what changes the same object from its start on."""
        from palladion.animation.movement import MoveAlongPath
        from palladion.core import timing as T

        edits = [(leaf, u) for leaf, u in zip(leaves, uses) if leaf.decision.kind != _NOOP]
        if not all(leaf.decision.kind in (_EDIT, _REPLACE) and leaf.written is leaf.place and leaf.place._until is None
                   and order.lasts(leaf.place) for leaf, _ in edits):
            return False
        if any(type(leaf.item) is MoveAlongPath and u.reads & v.writes for leaf, u in edits for v in uses):
            return False
        if not edits:
            return True
        if (reshaped := any(leaf.decision.kind == _REPLACE for leaf, _ in edits)) and not self._go_along([leaf for leaf, _ in edits]):
            return False
        places = [leaf.place for leaf, _ in edits]
        starts = order.starts(places)
        if not (exact := all(least == most and least is not None for least, most in starts)):
            starts = (order.kept() or order).starts(places)
            if any(None in x or x[1] - x[0] > order.core.frame for x in starts):
                return False
            for place, (least, most) in zip(places[1:], starts[1:]):
                order.assume(places[0], "start", place, "start", least)
                order.assume(place, "start", places[0], "start", -most)
        ways = [[least for least, _ in starts]]  # and each a frame later, where the rounding may have it so
        ways += [[most if x is y else least for y, (least, most) in enumerate(starts)] for x, (a, b) in enumerate(starts) if a < b]
        if reshaped and any(len({*way}) > 1 for way in ways):
            return False
        lengths = [x.length for x in places]
        if all(kind == "fixed" for kind, *_ in lengths):
            lengths = [T.nearest_frame(T.to_flicks(lo), order.core.frame) for _, lo, *_ in lengths]
            for place, n in zip(places, lengths):
                if T.to_flicks(place.length[1]) != n * order.core.frame:
                    order.assume(place, "start", place, "end", n * order.core.frame)
        elif exact and len(set(lengths)) == 1 and len({*ways[0]}) == 1:
            lengths = [1] * len(places)
        else:
            return False
        first = min(map(min, ways))
        ways = [[(at - first) // order.core.frame for at in way] for way in ways]
        for i, (leaf, u) in enumerate(edits):
            leaf.spans = [(way[i], way[i] + lengths[i]) for way in ways]
            leaf.looks = u.own or bool(u.reads) or not _paints_only(leaf.item) and any(  # a shift in what another turns or sizes
                v is not u and not u.above.isdisjoint(v.writes) for v in uses)
        return True

    def _go_along(self, leaves) -> bool:
        """Whether one of `leaves` changes the shape of an object, and the others change that object itself."""
        from palladion.morph.transform import ReplacementTransform, Transform

        first, *more = [leaf.item for leaf in leaves if leaf.decision.kind == _REPLACE]
        return not more and type(first) in (Transform, ReplacementTransform) and not (
            type(first) is ReplacementTransform and id(first.target_mobject) in self._in_sight) and all(
            leaf.item is first or _goes_along(leaf, first.mobject) for leaf in leaves)

    def _uses(self, leaf, given: dict) -> _Uses:
        """What `leaf` writes and reads. An object that takes a member's slot in this play
        (`given`) is written with what holds that member."""
        from palladion.mobject.membership import reachable
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import TransformFromCopy
        from palladion.morph.transform import ReplacementTransform

        item, d = leaf.item, leaf.decision
        touched, read = _touched(item), []
        if type(item) in (ReplacementTransform, FadeTransform, FadeTransformPieces):
            touched.append(item.target_mobject)
        elif type(item) is TransformFromCopy:
            read = [item.mobject]
        elif d.kind in (_EDIT, _REPLACE):
            read = d.operands
        elif d.kind == _UNKNOWN:
            read = item._handles()
        def with_given(handles):
            out, stack = {}, reachable(handles)
            while stack:
                h = stack.pop()
                if id(h) not in out:
                    out[id(h)] = h
                    stack.extend(reachable((*given.get(id(h), ()), *self._replacements.get(id(h), ()))))
            return out

        if self._occupants is not None:
            read = [self._occupants.view(h) for h in read]
        writes = with_given(touched)
        return _Uses(writes.keys(), {id(x) for h in touched for x in _owners_above(h)},
                     {id(x) for x in _contributors(with_given(read).values())} - writes.keys(),
                     not _paints_only(item) and not _only_shifts(item))

    def _in_order(self, leaves: list, order) -> list:
        """`leaves` with each after what it follows in time, in lists of one (edits of one object
        that overlap, and are known to start when, share a list). Says of each that shares an object with another in no
        order the script gives which one, why, and a remedy (`_Leaf.tangle`), and which it follows (`_Leaf.follows`)."""
        for leaf in leaves:  # those that are left of a play are asked of again where one of them has another length than it had
            leaf.tangle, leaf.follows, leaf.spans, leaf.looks, leaf.kept = None, [], (), True, {}
        if len(leaves) < 2:
            return [[leaf] for leaf in leaves]
        from palladion.core import timing as T
        from palladion.mobject.membership import reachable
        from palladion.morph.transform import ReplacementTransform

        self._given = given = {}  # an object -> what a replacement of this play puts in its place
        for leaf in leaves:
            if isinstance(leaf.item, ReplacementTransform):
                given.setdefault(id(leaf.item.mobject), []).append(leaf.item.target_mobject)
        try:
            uses = [self._uses(leaf, given) for leaf in leaves]
        except ValueError:  # a family that cannot be walked: what is written is not known
            for i, leaf in enumerate(leaves):
                leaf.tangle = leaves[i - 1], "the objects of one of them are not known", ""
            return [[leaf] for leaf in leaves]
        known: dict[tuple, bool] = {}

        def before(i, j):
            if (i, j) not in known:
                a, b = leaves[i].seats(leaves[j])
                known[i, j] = a is not b and (is_over(i, j, a, b) or taken_over(i, j, a, b))
            return known[i, j]

        def is_over(i, j, a, b) -> bool:
            """Whether `i` is over as `j` begins: by their frames where those are known, whatever would be so if nothing had to wait for its moment."""
            if None not in (its := frames(i), others := frames(j)) and not its[0] == its[1] == others[0]:  # else a step at that very frame
                return its[1] <= others[0]
            return order.before(a, b)

        def frames(i) -> tuple | None:
            clip, when = leaves[i].clip, order.when
            return when.frames(clip) if clip in when and not any(when.later(clip)) else None

        def on_one_frame(i, j, *, step=True):
            """Whether `i`, before `j`, can be a step at the frame where `j` starts, or is one (`step`)."""
            a, b = leaves[i].seats(leaves[j])
            if step and in_turn(i, j):
                return False
            if lasts(leaves[i]) or (step and lasts(leaves[j])):
                return False
            edge = "start" if leaves[i].clip is a else "end"  # a step inside a group can be at its end
            return not order.apart(a, b, edge)

        def in_turn(i, j):
            """Whether the two are steps in a chain: each finds what the one before it left."""
            return bool(order.listed(*leaves[i].seats(leaves[j]))
                        and self._brief(leaves[i], order) and self._brief(leaves[j], order))

        def lasts(leaf):
            if leaf.clip is leaf.place:
                return order.lasts(leaf.place)
            return leaf.clip.length[0] == "fixed" and T.to_flicks(leaf.clip.length[1]) >= 2 * order.core.frame

        def standing(h):
            return h if self._occupants is None else self._occupants.view(h)

        values: dict[int, tuple] = {}

        def of(k):
            if k not in values:
                values[k] = _values_only(leaves[k].item)
            return values[k]

        def begins(i) -> tuple | None:
            """By what a leaf has its turn: the frame at which its own part of its clip begins, a step first, then as they are written. None where only
            the build knows."""
            item, clip, when = leaves[i].item, leaves[i].clip, order.when
            if clip not in when or when.later(clip)[0]:
                return None
            first, end = when.frames(clip)
            return math.ceil(when.own(item)[0] - 1e-6) if clip is not item and item in when else first, end > first or when.later(clip)[1] > 0, i

        def taken_over(i, j, a, b):
            """Whether `j`, an act, speaks of a value that `i` changes too, and begins no sooner, or on one frame with it and is written after it: a value
            is what the later of two makes of it (`takeover`), and an act says where that is. Not where `i` is known not to be over by then: nothing
            says then which of the two has the value."""
            if not hasattr(leaves[j].item, "_spoken_of") or order.when.overlap(a, b):
                return False
            if None not in (its := begins(i), others := begins(j)):
                if its > others:
                    return False
            elif a is not leaves[i].clip or not (lasts(leaves[i]) and lasts(leaves[j])):
                return False
            elif not order._least_after(first := (id(a), "start"), then := (id(b), "start"), 0) or i > j and order._least_after(then, first, 0):
                return False
            x, y = ({id(h.node) for h in leaves[k].item._spoken_of()} if hasattr(leaves[k].item, "_spoken_of") else of(k)[0] for k in (i, j))
            return not x.isdisjoint(y)

        def apart(i, j):
            """Whether the two change nothing but values, and neither one that the other changes or starts from: two arms of one
            figure."""
            (a, reads), (b, others) = of(i), of(j)
            return bool(a and b) and a.isdisjoint(b) and reads.isdisjoint(b) and others.isdisjoint(a)

        chains = _Chains(uses, before)
        swaps: dict[int, list] = {}  # an object -> the replacements that write it
        for i, leaf in enumerate(leaves):
            if isinstance(leaf.item, ReplacementTransform):
                for k in uses[i].writes:
                    swaps.setdefault(k, []).append(i)
        after: list[set] = [set() for _ in leaves]  # the leaves each one follows, but for those they follow
        sharing: dict[int, set] = {}  # a leaf -> those it shares an object with in no order
        for i, (x, ux) in enumerate(zip(leaves, uses)):
            beside, reads_late, swapped = set(), None, None
            for k in ux.writes | ux.above | ux.reads:
                for earlier, unordered, later in chains.around(k, i):
                    beside.update(j for j in unordered if not apart(i, j))
                    if earlier is not None:
                        after[i].add(earlier)
                    if later is not None:
                        after[later].add(i)
                        if k not in ux.writes or ux.own or later < i:  # (paints on one frame are taken as written)
                            if in_turn(i, later):  # what comes after the last such step can share its frame
                                later = chains.past(k, later, in_turn)
                            if later is not None and on_one_frame(i, later):
                                reads_late = later
                for j in swaps.get(k, ()):
                    if j == i or order.listed(*leaves[j].seats(x)) is not None:
                        continue
                    if before(j, i) and on_one_frame(j, i, step=False):
                        swapped = j
                    elif before(i, j) and on_one_frame(i, j):  # an edit of the group may reach either shape
                        leaves[j].tangle = x, _WHICH_SHAPE, ""
            if swapped is not None:
                x.tangle = leaves[swapped], _WHICH_SHAPE, ""
            elif beside or reads_late is not None:
                sharing[i] = beside
                j = min(beside) if beside else reads_late
                y, uy = leaves[j], uses[j]
                if beside and ux.both_write(uy):
                    x.tangle = y, "both change one object, and nothing says that one is over before the other starts", ""
                    continue
                given_it = *x.decision.operands, *x.item._handles()
                read = next((h for h in given_it
                             if any(id(m) in uy.writes for m in _contributors(reachable([standing(h)])))), given_it[0])
                if beside:
                    why = f"it is given an object, {read!r}, whose state it reads while the other changes it"
                    x.tangle = y, why, _CONSTANT
                else:
                    x.tangle = (y, f"it reads {read!r}, and the two can fall on one frame, where nothing says which "
                                   "comes first", _ONE_FRAME)
        for i, beside in [*sharing.items()]:  # one that only reads the object is noted by itself alone
            for j in beside:
                sharing.setdefault(j, set()).add(i)
        together = []
        while sharing:
            stack, unit = [next(iter(sharing))], set()
            while stack:
                if (i := stack.pop()) not in unit:
                    unit.add(i)
                    stack.extend(sharing.pop(i, ()))
            if len(unit) > 1:
                together.append(unit)
        for leaf, earlier in zip(leaves, after):
            leaf.follows = [leaves[j] for j in earlier]
        known, noted = [], order.assumed
        for unit in _with_what_is_amid(together, after):
            order.assumed = {}
            unit = sorted(unit - self._go_by_the_moment(unit, leaves, uses, order))
            if unit and self._times([leaves[i] for i in unit], [uses[i] for i in unit], order):
                known.append(unit)
                for i in unit:
                    leaves[i].kept = order.assumed
        order.assumed = noted
        return [[leaves[i] for i in unit] for unit in _in_turn(after, known)]

    def _tangle(self, leaf, other, why: str, remedy: str) -> None:
        """A leaf that shares an object with `other` and no order: what it writes is unknown,
        but for the geometry of an object only painted."""
        from palladion.mobject.membership import reachable

        what = _written(other.item)
        d = leaf.decision
        paint = _paints_only(leaf.item) or (d.kind == _PARTIAL and d.reads == _PAINT)
        said = (f"plays beside the {what} at {_where(getattr(other.item, 'site', None))} in one play, where {why}")
        touched = _touched(leaf.item)
        for h in (*touched, *(t for x in reachable(touched) for t in self._given.get(id(x), ()))):
            self.mark_unknown(h, leaf.item, said, reads=_PAINT if paint else None, remedy=_SPLIT + remedy)

    def _leaf(self, item, end, place) -> _Leaf:
        """`item` on what now stands in its groups' slots, and what it does there."""
        now = item
        if self._occupants is not None:
            from .lens import at_script_cut

            try:
                now = at_script_cut(item, self._occupants)
            except NotImplementedError:
                if "_placements" not in vars(item):
                    raise
                return _Leaf(item, _Decision.unknown("puts back a layout one of whose items a play replaced"), place, item, end)
        if "_placements" in vars(item):
            from palladion.mobject.pose import unsettled

            if why := unsettled(item):
                return _Leaf(now, _Decision.unknown(why), place, item, end)
        return _Leaf(now, self._decide(now, end), place, item, end)

    def _leaves(self, item, out: list, *, end, place=None) -> None:
        """`item`'s leaves in Manim's order, each with its decision. `end`: the progress a
        `ChangeSpeed` holding the leaf leaves it at (its own rate function remapped).
        `place`: the group or wrapper whose clock `item` is on, where it has none of its own."""
        import palladion.animation.updaters as _updaters
        from palladion.animation.indication import (Circumscribe, Flash, ShowPassingFlashWithThinningStrokeWidth)
        from palladion.animation.specialized import Broadcast
        from palladion.animation.speedmodifier import ChangeSpeed
        from palladion.mobject.animate import AnimationBuilder
        from palladion.timeline.animation import Parallel, Sequential
        from palladion.timeline.composition import AnimationGroup, Succession
        from palladion.timeline.order import compiled

        here = item if place is None else place

        if isinstance(item, (Sequential, Parallel)):
            for it in item.items:
                self._leaves(it, out, end=None)
            return
        if isinstance(item, (Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth)):
            out.append(_Leaf(item, self._decide(item, end), here))
            return
        if isinstance(item, AnimationGroup):
            # Manim's group begins every member at its own begin (a Succession each when it
            # is reached) and finishes each at its own end, whatever the group's rate
            # function (`AnimationGroup.finish`): play_ends_manim.json["group_there_and_back"].
            own = place is None and (isinstance(item, Succession) or item.lag_ratio >= 1)
            try:
                shown = compiled(item)
            except NotImplementedError:
                shown = item  # the build refuses it
            for a in item.animations:
                first = len(out)
                self._leaves(a, out, end=None, place=None if own else here)
                self._shown_clips(item, shown, a, here, out[first:])
            return
        if isinstance(item, ChangeSpeed):
            held, first = item.anim, len(out)
            if isinstance(held, AnimationGroup):  # its members finish at their own ends ("speed_group")
                self._leaves(held, out, end=None, place=here)
                return
            # Manim's ChangeSpeed gives the held animation its own rate function remapped
            # (`set_rate_func`), which `finish` reads at 1: `numpy.piecewise(rate_func(t), ...)`
            # keeps the type of the rate's value (speedmodifier.py:197-201), so a rate whose
            # value at 1 is the int 1 (smooth, and any built on `min(..., 1)`) has its last
            # segment's 0.999... truncated to 0 and ends where it began
            # (play_ends_manim.json["speed_animate"]), and a float-valued one ends at 1. Proved
            # for an `.animate` chain with no lag, its lag the float 0.0 (Manim's default: an int
            # lag makes the rate's argument, and so its value, an int too), under linear, the held
            # rate or the one given ("speed_linear", "speed_linear_short"), and where the remap ends
            # at 0 ("speed_there_and_back").
            lag = getattr(held, "lag_ratio", 0)
            if type(held) is not AnimationBuilder or type(lag) is not float or lag:
                given = f" with lag_ratio={lag!r}" if type(held) is AnimationBuilder else ""
                out.append(_Leaf(held, _Decision.unknown(
                    f"is held by a ChangeSpeed, and the end of a {type(held).__name__} held so{given} is not proved "
                    "here"), here))
                return
            from palladion import rate as _rate

            def has(end) -> None:
                self._leaves(held, out, end=end, place=here)
                for leaf in out[first:]:
                    leaf.within = item

            if item.rate_func is _rate.linear:
                return has(1.0)
            try:
                r = _number(item._stand_in_rate(item.rate_func)(1.0))
            except Exception:  # noqa: BLE001 - a rate that cannot be read here: not known
                r = None
            if r is None:
                out.append(_Leaf(held, _Decision.unknown(_NO_NUMBER), here))
                return
            if _snap(r) != 0.0:
                out.append(_Leaf(held, _Decision.unknown(
                    "is held by a ChangeSpeed whose remapped rate ends short of 0, where the release's end is not "
                    "proved here (its remap keeps the type of the rate's value, and an int 1 there ends it at 0)"), here))
                return
            return has(0.0)
        if isinstance(item, _updaters._UpdaterItem):
            self._schedule.append((self.plays, item))
            if isinstance(item, _updaters._AddUpdater):
                from palladion.mobject.membership import reachable

                for real in reachable(list(item.mobjects)):
                    self.updated.setdefault(id(real), self.plays)
                    self.pinned.append(real)
            return
        out.append(self._leaf(item, end, here))

    @staticmethod
    def _shown_clips(group, shown, member, place, leaves) -> None:
        """`group`, compiled as `shown`, writes its members' changes on its own clip, and its hold
        covers them, but for the members the compile gives a clip each: a Succession's, and an
        instant one's."""
        from .composition import Succession

        sequence = isinstance(shown, Succession)
        step = shown is not group and not member.run_time
        part = group._part_of(member)

        def within(share):
            if share is None or part is None:
                return None
            return tuple(part[0] + (part[1] - part[0]) * x for x in share)

        for leaf in leaves:
            if leaf.place is place:  # the group's clock is its own: an edge of the group is no longer its
                leaf.shown = within(leaf.shown) if sequence or step or leaf.shown is not WHOLE else WHOLE
                leaf.span = within(leaf.span)
            if leaf.sealed:
                continue
            if leaf.clip is place or leaf.clip is member:
                leaf.clip = member if sequence or step else place
            if sequence:
                leaf.sealed = True
            else:
                leaf.groups = *leaf.groups, group
                leaf.group_holds = leaf.group_holds or bool(vars(group).get("suspend_mobject_updating"))

    @staticmethod
    def _decide(item, end) -> "_Decision":
        """The proved list, for the leaf of a play of one animation. Each entry is a class
        (exactly where its subclasses differ), the shape of its arguments and the rate ends
        its records cover, and names its cases in `timeline/tests/play_ends_manim.json` (CE
        0.20.1); each case is a parameter of `timeline/tests/test_play_ends.py`'s
        `test_a_read_after_a_proved_play_answers_the_releases_end_state` where it answers and
        of `test_a_read_after_a_play_off_the_list_is_refused_where_the_read_is_wrong` where it
        is refused. A leaf no entry takes is unknown."""
        import palladion.animation.add as _add
        import palladion.animation.do as _do
        import palladion.animation.remove as _remove
        from palladion.animation.creation import Create, DrawBorderThenFill, ShowIncreasingSubsets, Write
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.follows import Follows
        from palladion.animation.growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, SpinInFromNothing
        from palladion.animation.homotopies import ApplyWave
        from palladion.animation.indication import (Circumscribe, Flash, FocusOn, Indicate, ShowPassingFlash,
                                                    ShowPassingFlashWithThinningStrokeWidth, Wiggle)
        from palladion.animation.movement import MoveAlongPath
        from palladion.animation.rotation import Rotate, Rotating
        from palladion.animation.specialized import Broadcast
        from palladion.animation.transform import FadeToColor, ScaleInPlace
        from palladion.animation.typewriter import AddTextLetterByLetter, TypeWithCursor
        from palladion.layout.avoidance import Rechoose
        from palladion.mobject.animate import AnimationBuilder
        from palladion.mobject.world import Stand
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import TransformFromCopy
        from palladion.morph.terms import TransformMatchingTex
        from palladion.morph.transform import ReplacementTransform, Transform
        from palladion.plot.bars import GrowBars
        from palladion.tex.changing import ChangeDecimalToValue
        from palladion.three_d.motion import ModelMotion
        from palladion.timeline.animation import Hold, Wait

        kind = type(item)
        # Nothing to end: a wait, an add (on screen as it stands), a statement between plays
        # (an edit of a handle's base inside it is refused: test_play_form's base-edit test).
        # Cases "wait", "add".
        if kind in (Wait, Hold, _add.Add, _add._Say, Stand, _remove.Remove, _do.Do):
            return _NOOP_DECISION
        # A re-choice writes no authored translation: where its label stands is the
        # build's, and a read of that is refused as any read of a placed object is (`_placed`).
        if kind is Rechoose:
            return _NOOP_DECISION
        # Its own shapes, or copies of its subject; the subject is never written, at any rate.
        # Cases "flash", "circumscribe", "broadcast", "passing_flash_thinning", "focus_on".
        if kind in (Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth, FocusOn):
            return _NOOP_DECISION
        # Its clean-up draws the whole path again (`pointwise_become_partial(start, 0, 1)`), at
        # any rate. Cases "passing_flash", "passing_flash_there_and_back".
        if kind is ShowPassingFlash:
            return _NOOP_DECISION
        # Its clean-up restores the source (`restore`) and the target it morphs is a copy, at
        # any rate. Cases "fade_transform", "fade_transform_there_and_back", "fade_transform_pieces".
        if kind in (FadeTransform, FadeTransformPieces):
            return _NOOP_DECISION
        if kind is Follows:
            return _Decision(_REPLACE, item.mobject)
        if kind is ChangeDecimalToValue:  # the value it shows, which its tracker holds
            r = _ends(item, 1.0, end)
            return _Decision.edit(item.tracker, ()) if r == 1.0 else _NOOP_DECISION if r == 0.0 else _partway(r)
        if kind is AnimationBuilder and item._layout_calls:
            return _Decision.unknown("has layout key poses whose slots are placed at build")
        if kind in (AnimationBuilder, Rotate):
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            if r == 1.0:
                args = item._calls if kind is AnimationBuilder else [item.about_point]
                return _Decision.edit(item.mobjects[0], _operands_of(args))
            return _partway(r)
        if kind is Rotating:
            # Turned by `rate_func(1) · angle` from its start; its lag and
            # `reverse_rate_function` reach nothing. Cases "rotating" (1), "rotating_there_and_back"
            # (0), "rotating_reversed" (1).
            r = _ends(item, 1.0, None, rate_only=True)
            if r not in (0.0, 1.0):
                return _uncovered(r, (0, 1))
            if r == 0.0:
                return _NOOP_DECISION
            return _Decision.edit(item.mobjects[0], _operands_of([item.about_point]))
        if kind in (FadeToColor, ScaleInPlace, Indicate, GrowFromPoint, GrowFromCenter, GrowFromEdge, GrowArrow,
                    SpinInFromNothing, GrowBars):
            # A Transform to a copy edited by the subject's own methods (`_record`); an
            # introducer's edits build its start (`backwards`). At the end the shape is 1
            # (the edits) or 0 (as it was), each proved only where a record covers it:
            # FadeToColor 1 ("fade_to_color") and 0 ("fade_to_color_there_and_back"); ScaleInPlace
            # 1 ("scale_in_place"); Indicate 0 ("indicate"); the growths and SpinInFromNothing 0
            # ("grow_from_point", "grow_from_center", "grow_from_edge", "grow_arrow", "spin_in").
            # An introducer's shape 1 is its start, which `_record` does not draw whole
            # (SpinInFromNothing's turn and an arrow's tip are written beside it).
            r = _ends(item, 1.0, end)
            if r is None:
                return _Decision.unknown(_NO_NUMBER)
            shape = _snap(1.0 - r if item.backwards else r)
            covered = (0.0, 1.0) if kind is FadeToColor else (1.0,) if kind is ScaleInPlace else (0.0,)
            if shape not in covered:
                return _uncovered(shape, covered)
            if shape == 0.0:
                return _NOOP_DECISION
            return _Decision.edit(item.mobjects[0], _operands_of(item._read_handles()))
        if kind is FadeIn:
            # As it was where its rate ends at 1 (its faded start is built backwards); else
            # left at its faded start. Cases "fade_in_shift"; refused "fade_in_there_and_back",
            # "fade_in_reversed".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 1.0 else _Decision.unknown(
                "is a FadeIn whose rate function does not end at 1, which leaves its subject at its faded start"
                if r is not None else _NO_NUMBER)
        if kind is FadeOut:
            # Its clean-up interpolates back to progress 0 (`interpolate(0)`): as it was where
            # the rate gives 0 there. Cases "fade_out_shift", "fade_out_there_and_back"; refused
            # "fade_out_reversed".
            r = _ends(item, 0.0, None)
            return _NOOP_DECISION if r == 0.0 else _Decision.unknown(
                "is a FadeOut whose clean-up does not return it to its start (its rate function gives "
                f"{r:g} at 0)" if r is not None else _NO_NUMBER)
        if kind in (Create, Write, DrawBorderThenFill):
            # Drawn whole, as it was, where every member's progress ends at 1 (Write not
            # reversed). Cases "create", "write", "draw_border_then_fill"; refused
            # "create_reversed", "create_there_and_back".
            if getattr(item, "reverse", False):
                return _Decision.unknown("writes its members in the opposite order, whose end is not proved here")
            if kind is Write and end is None and not item.reverse_rate_function and "_lag_ratio" not in vars(item):
                # Write's default lag is nonnegative for every member
                # count; linear clamps all terminal progresses to 1.
                # Don't force lazy ink to count the members at play time.
                from palladion.rate import linear

                if item.rate_func is linear:
                    return _NOOP_DECISION
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 1.0 else _partway(r)
        if kind is ShowIncreasingSubsets:
            # Its members' opacity set by count (all shown at the end where its rate ends at 1),
            # its geometry as it was. Case "show_increasing_subsets".
            r = _ends(item, 1.0, end, rate_only=True)
            if r != 1.0:
                return _uncovered(r, (1,))
            return _Decision.partial(_touched(item), _PAINT, "sets its members' opacity as it shows them, which this "
                                                             "build does not follow at the script's line")
        if isinstance(item, AddTextLetterByLetter):
            # A text typed whole, or taken off, is as it was; its cursor is where the last letter left it.
            r = _ends(item, 1.0, end, rate_only=True)
            if r not in (0.0, 1.0):
                return _uncovered(r, (0, 1))
            if not item.remover and r == (1.0 if item.reverse_rate_function else 0.0):
                return _Decision.partial(_touched(item), _PAINT, "leaves letters of it hidden")
            return _Decision.edit(item.cursor, [item.mobjects[0]]) if isinstance(item, TypeWithCursor) else _NOOP_DECISION
        if kind is Wiggle:
            # Scaled by there_and_back and turned by a wiggle of its progress, both 0 at
            # progress 0 and 1. Cases "wiggle", "wiggle_there_and_back".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r in (0.0, 1.0) else _partway(r)
        if kind is ApplyWave:
            # No wave at progress 0 or 1 (Manim's wave is clamped to 0 there). Cases
            # "apply_wave", "apply_wave_there_and_back".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r in (0.0, 1.0) else _partway(r)
        if kind is TransformFromCopy:
            # Manim morphs the target from a copy of the source with its progress reversed
            # (`interpolate(1 - alpha)`): both as they were where the rate gives 0 at 0. Cases
            # "transform_from_copy", "transform_from_copy_there_and_back"; refused
            # "transform_from_copy_reversed" (the target left at the source, the source as it was).
            r = _ends(item, 0.0, None)
            if r != 0.0:
                return _partway(r)
            return _NOOP_DECISION
        if getattr(kind, "_COMES_BACK", False):
            return _NOOP_DECISION
        if getattr(kind, "_SETS_VALUES", False) or getattr(kind, "_SETS_PLACE", False):  # values, each with where it is as the play ends (`Change.destination`), and a place
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 0.0 else _partway(r) if r is None or end is not None and r != 1.0 else \
                _Decision.edit(item.mobjects[0], ())
        if hasattr(kind, "_leaves"):  # what the item says it leaves
            return _Decision(_POINTS_MOVED, item.mobjects[0])
        if hasattr(kind, "_points_at_end"):  # the subject's own points, each where the item says
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            return _Decision(_POINTS_MOVED, item.mobjects[0]) if r == 1.0 else _partway(r)
        if kind in (ReplacementTransform, Transform, TransformMatchingTex):
            # 1: the source left as the target looks; 0: as it was. Cases
            # "replacement_transform", "replacement_transform_there_and_back".
            r = _ends(item, 1.0, end)
            if r == 0.0 and kind is not ReplacementTransform:
                return _NOOP_DECISION
            if r == 0.0:
                return _Decision.partial([item.mobjects[0]], _POINTS, "leaves its points aligned to another "
                                                                      "shape's, which this build does not follow at "
                                                                      "the script's line")
            if r == 1.0:
                return _Decision(_REPLACE, item.mobjects[0], _operands_of([item.target_mobject]))
            return _partway(r)
        if kind is MoveAlongPath:
            # Moved to the path's point at `rate_func(1)`; lag and reversal reach nothing.
            # Cases "move_along_path" (1), "move_along_path_reversed" (0),
            # "move_along_path_there_and_back" (0).
            r = _ends(item, 1.0, None, rate_only=True)
            if r not in (0.0, 1.0):
                return _uncovered(r, (0, 1))

            return _Decision.edit(item.mobjects[0], [item.path])
        if kind is ModelMotion:
            # Not Manim's. Each part stands where the file has it at `rate_func(1)`, whatever that is.
            return _Decision.edit(item.mobjects[0], [])
        return _Decision.unknown("is not among the animations whose end this build knows at the script's line")

    def _settle(self, leaf: _Leaf) -> bool:
        """Whether a leaf is carried out on the shadows. A leaf
        off the list marks what it touches; a partial one marks its objects for the reads
        it leaves unknown; an edit whose subject, its family or an owner above it, or whose
        operand, holds an object not known (or one an updater moves, for an operand) marks
        its subject instead: what Manim's edit reads of it (a scale about its centre, a move
        next to it) is not known here."""
        d = leaf.decision
        if d.kind == _NOOP:
            return False
        if d.kind == _UNKNOWN:
            for h in _touched(leaf.item):
                self.mark_unknown(h, leaf.item, d.why)
            return False
        if d.kind == _PARTIAL:
            for h in d.marks:
                self.mark_unknown(h, leaf.item, d.why, reads=d.reads)
            return False
        why, remedy = None, ""
        # A replacement takes its target's whole state, so its subject's own need not be known.
        moves = d.kind == _EDIT and self.item_unknown and _only_shifts(leaf.item) and self._items_apart(d.subject) or \
            getattr(type(leaf.item), "_SETS_VALUES", False) and self.pose_unknown(d.subject) is None
        if (not moves and self._marked(d.subject, whole=False)) if d.kind in (_EDIT, _POINTS_MOVED) else \
                any(id(x) in self.unknown for x in _owners_above(d.subject)):
            earlier = self._left(d.subject)
            why = f"edits {d.subject!r}, which holds an object {earlier or 'whose state at this line is not known here'}"
            remedy = _EARLIER if earlier else ""
        for op in d.operands if why is None else ():
            if self._occupants is not None:
                op = self._occupants.view(op)
            if self._marked(op, whole=d.kind != _EDIT, operand=True):
                earlier = self._left(op)
                why = f"reads {op!r}, which {earlier or 'an updater moves, so its state at this line is not known here'}"
                remedy = _EARLIER if earlier else ""
                break
        if why is not None:
            self.mark_unknown(d.subject, leaf.item, why, remedy=remedy)
            return False
        return True

    def pose_unknown(self, h) -> _Unknown | None:
        """What left the pose of a figure not known here. Where it stands may be unknown for other reasons, and its pose goes on being known."""
        return self.poses_unknown.get(id(getattr(h, "_itself", h)))

    def _left(self, h) -> str:
        """The earlier play that left `h` (a member, or an owner above it) not known, its
        animation and line; "" where none did (an updater moves it)."""
        from palladion.mobject.membership import reachable

        try:
            family = without_along(h, reachable([h]))
        except ValueError:
            family = []
        for _, mark in self._marks(family):
            return (f"an earlier play left unknown (the {_written(mark.item)} at "
                    f"{_where(getattr(mark.item, 'site', None))}), and its end is not known here either")
        return ""

    def _marked(self, h, *, whole, operand=False) -> bool:
        """Whole-pose readers need every field. A cut checks its own inputs."""
        from palladion.mobject.membership import reachable

        try:
            family = without_along(h, reachable([h]))
        except ValueError:
            return True
        if any(whole or mark.fields is None for _, mark in self._marks(family)):
            return True
        for x in _contributors(family):
            if operand and (id(x) in self.updated or _carries_updater(x) is not None):
                return True
        return False

    def _prepare(self, leaf, writing):
        """A replacement changes structure; all other proved edits write channels."""
        from .settled import Cut

        d = leaf.decision
        if d.kind == _REPLACE and "_comes_out_as" in vars(leaf.item):
            return self._edited(leaf.item, leaf.item.target_mobject, leaf.item._comes_out_as)
        if d.kind == _REPLACE:
            worn = self._worn(leaf.item)
            if (pairs := self._pairs(leaf.item, worn)) is not None:
                self._edited(leaf.item, worn, pairs)
            else:
                self._replaced(leaf.item)
            target = d.operands[0] if d.operands else None
            placed = None if target is None else _placed(target)
            if placed is not None:
                self.mark_unknown(d.subject, leaf.item, f"reads {target!r}, and {_placed_why(target, placed)}",
                                  reads=_PLACING)
            if (x := self._goes_by_a_value(leaf.item)) is not None:
                self.mark_unknown(d.subject, leaf.item, f"leaves {d.subject!r} as it finds {leaf.item.target_mobject!r}, but for "
                                  f"what follows a value there, and {x!r} does: what is drawn then is known to the build alone",
                                  remedy="Read it with `.live`, or before that line. ")
            return
        self.touch(d.subject)
        if not leaf.begun and hasattr(leaf.item, "_starts_here"):
            self._begins(leaf)
        if d.kind == _POINTS_MOVED:
            return _Moved(self, d.subject, leaf.item)
        try:
            return Cut(self, leaf, writing)
        except Exception as e:  # noqa: BLE001 - a cut which needs the solve cannot answer here
            self.mark_unknown(d.subject, leaf.item, f"could not be followed at the script's line "
                                                    f"({type(e).__name__}: {e})")

    def _pairs(self, item, worn) -> list | None:
        """`_member_by_member`, unless an earlier change of shape gave the object other parts than the script's."""
        from palladion.mobject.membership import reachable

        if any(id(x) in self._inside or id(x) in self.worn for x in reachable([item.mobjects[0]])):
            return None
        return _member_by_member(item, worn)

    @staticmethod
    def _goes_by_a_value(item):
        """What of the two ends of a change of shape, or of what holds the first, follows a value; None where all of it stands
        still. The film takes from the second end its numbers as the change begins, and leaves the first what follows a
        value: neither is known at the script's line."""
        from palladion.core.properties import PLACING
        from palladion.mobject.membership import reachable
        from palladion.mobject.values import is_expr

        source, target = item.mobjects[0], item.target_mobject
        for x in (*reachable([source]), *_owners_above(source), *reachable([target])):
            n = x.node
            if _carries_updater(x) is not None or n is not None and any(
                    is_expr(v) for prop in (*PLACING, *_PAINTED) if hasattr(type(n), prop)
                    for base in (n.base(prop),) for v in (base if isinstance(base, tuple) else (base,))):
                return x
        return None

    def _apart_from_its_whole(self, item) -> None:
        """An edit of a part alone, of what a play gave a form of other parts: which of these it moves or paints is known to
        the build, so a read of the whole is not answered here from then on."""
        from palladion.mobject.membership import reachable

        found = [x for h in _touched(item) for x in reachable([h])]
        its = {id(x) for x in found}
        wholes = [w for k in its if (w := self._inside.get(k)) is not None]  # and of letters, which none had asked for by then
        wholes += [o for o in _contributors(found) if id(o) in self.worn]
        for whole in {id(w): w for w in wholes if id(w) not in its}.values():
            self._mark(whole, _Unknown(item, f"acts on a part of {whole!r} alone, whose parts are not those it was made with "
                                             "since a play gave it another form", _PAINT if _paints_only(item) else None,
                                       remedy=f"Read {whole!r} before that line, or act on the whole of it. "))

    def inner(self, h, node):
        """The shadow of `node`, one of the gradient of `h`'s."""
        from palladion.paint.node import alike, nodes_of

        shadow = self.touch(h).node
        alike(shadow, h.node)
        return dict(zip(map(id, nodes_of(h.node)), nodes_of(shadow), strict=True))[id(node)]

    def settle_field(self, item, h, prop, result, style, reason):
        """Publish known components and replace this channel's unknown set."""
        from palladion.layout.measure import keep_laid_out

        from .settled import TRANSFORM

        shadow = self.touch(h)
        self._played_on(item, h)
        missing = {i for i, v in enumerate(result) if v is None}
        if isinstance(prop, tuple):  # a node of its gradient's, or a value of its light's
            from palladion.paint.node import light_with, part_with

            prop_node, prop = prop
            node = self.inner(h, prop_node)
            if not missing:
                setattr(node, prop, result if len(result) > 1 else result[0])
            if (light := light_with(h.node, prop_node)) is not None:
                prop, own = light
                mark = self.unknown.get(id(h))
                missing = (mark.fields.get(prop, set()) if mark else set()) - own | (own if missing else set())
            elif not missing:
                return
            else:
                prop, missing = f"{part_with(h.node, prop_node)}_color", {0, 1, 2}
            result = ()  # written already, where it is known
        if style and not missing:
            from palladion.mobject.style import undrawn_field
            from palladion.theme.colors import _computed

            record, key = undrawn_field(shadow, prop)
            record[key] = _computed(result) if prop.endswith("color") else result[0]
        elif not style and result and len(missing) < len(result):
            if missing:
                old = shadow.node.base(prop)
                result = tuple(old[i] if v is None else v for i, v in enumerate(result))
            if prop in TRANSFORM:
                keep_laid_out(shadow.node, prop)
            setattr(shadow.node, prop, result if len(result) > 1 else result[0])
            if prop in TRANSFORM:
                shadow._cut_view = None
        mark = self.unknown.get(id(h))
        if not missing and mark is None or mark is not None and mark.fields is None:  # nothing is known of it, by what else plays with this
            return
        fields = dict(mark.fields) if mark else {}
        if missing:
            fields[prop] = missing
        else:
            fields.pop(prop, None)
        if not fields:
            self.unknown.pop(id(h), None)
            return
        reads = (_PLACING if fields.keys() & TRANSFORM else frozenset()) | (
            _PAINT if fields.keys() - TRANSFORM else frozenset())
        why = reason or f"depends on a changing or unknown {', '.join(sorted(fields))} value at a timeline cut"
        self.unknown[id(h)] = _Unknown(item, why, reads, fields=fields)

    def _played_on(self, item, *hs) -> None:
        """`item` changed what a layer may draw at another time than the script's line (`_refuse_own_time`)."""
        self.in_layers.update((id(h), (h, item)) for h in hs if any(hasattr(o, "_say_time") for o in _owners_of_all(h)))

    def _edited(self, item, target, pairs) -> None:
        """Each object of `pairs` is from here on as the one beside it, of the family of `target`: what a line drew as
        a new shape (`mobject.at_line`), the object as the line edited it; what a `Transform` changed member by
        member, the target's."""
        from palladion.mobject.copying import copy_placed, shadowing
        from palladion.mobject.plain_reads import Off

        made: dict = {}
        with Off(), shadowing():
            copy_placed(target, made)
        follows = type(item).__name__ == "Follows"
        for h, now in pairs:
            new = made[id(now)]
            self._inside.pop(id(h), None)
            if not follows:
                self.redrawn.add(id(h))
                self._played_on(item, h)
                if h.node is not None:
                    self._drew(item, h, [new], False)
            lost = self._wears(h, new, item)
            if h.node is not None:
                self.memo[id(h.node)] = new.node
            mark = self.unknown.get(id(h))
            if follows and mark is not None and (mark.reads is _POINTS or item._unplaced):
                if mark.fields:
                    mark.fields["translation"] = set(item._unplaced)
            else:
                self.unknown.pop(id(h), None)
            if lost is not None:
                self._mark(h, lost)
            self.pinned.append(h)

    def _worn(self, item):
        """The target of `item` as it stands."""
        from palladion.mobject.plain_reads import Off

        with Off():
            target = self.state(item.target_mobject)
            if numbers := _following(target):
                raise _ShadowUnavailable(numbers[0]._copy_refusal())
            if getattr(item, "_stays_there", False):  # wherever the plays before it have left the object
                target = target.copy().move_to(self.state(item.mobject).get_center())
        return target

    def _drew(self, item, h, shapes: list, whole: bool) -> None:
        """`h` is drawn as `shapes` from here on; said while its shadow is still what `item` finds."""
        from palladion.mobject.pose import Drawn, own_after, place

        by, was = item._made_seq, self.drawn.get(id(h))
        self.drawn[id(h)] = Drawn(by, list(map(place, shapes)), whole, own_after(self, item, h, whole), by if "_read_at_line" not in vars(item) else was and was.of)

    def _wears(self, h, new, item) -> _Unknown | None:
        """`new` is `h`'s shadow from here on, in its groups too, and in the slot it has in a layout. What it was given
        that is no part of how it looks stays its own. Returns why its place is not known here, if it is not."""
        from palladion.layout.containers import redraw
        from palladion.mobject import membership
        from palladion.mobject.membership import placed_by_layout

        from .regroup import above

        lost = None
        if placed_by_layout(h):
            try:
                redraw(self.touch(h), new)
            except (TypeError, ValueError, NotImplementedError) as e:
                lost = _Unknown(item, f"draws it anew in a layout, where this line cannot tell its place ({e})")
        else:
            try:
                self._into_its_layer(h, new)
            except (TypeError, ValueError, NotImplementedError) as e:
                lost = _Unknown(item, f"draws it anew in a layer, where this line cannot tell its place ({e})")
        if membership.HELD[0] and (of := vars(h).get("_lent")) is not None and of.hands:
            of.wears(h, new, vars(item).get("_held_at", {}).get(id(of.node)))
        was, views = self.state(h), () if self._occupants is None else self._occupants.views.values()
        for shadow in (self.memo.get(id(g)) for g in (*above(h)[1:], *(v.view for v in views))):
            if shadow is not None:
                shadow._submobjects = [new if m is was else m for m in shadow._submobjects]
        z, shows = own_z(was), vars(was).get("_visible", True)
        new._z_index = z
        if new.node is not None:
            new.node.z_index = z
            if shows is not vars(new).get("_visible", True):
                new._put_visible(shows)
        self.memo[id(h)] = new
        return lost

    def _into_its_layer(self, h, new) -> None:
        """`new`, as the scene shows it, stands in the coordinates of the layer that holds `h`, and is drawn by it."""
        from palladion.layout.containers import _tops
        from palladion.mobject.copying import _bake
        from palladion.mobject.layer import line_scale, widen
        from palladion.mobject.membership import held, owner_of, scene_edits, undone
        from palladion.mobject.values import fold, is_expr

        if not any(owner_of(x) is not None for x in _tops(h)) or not (old := _tops(self.touch(h))) or (o := owner_of(old[0])) is None:
            return
        edits, parent, was = undone(scene_edits(old[0])), old[0].node.parent, [x.node for x in old]
        drawn = [x for x in _tops(new) if x.node.parent is None]
        at = next((k for k, n in enumerate(parent.children) if any(n is x for x in was)), len(parent.children))
        parent.children[:] = [n for n in parent.children if not any(n is x for x in was)]
        parent.children[at:at] = [x.node for x in drawn]
        wider = line_scale(o)
        for x in drawn:
            x.node.parent = parent
            _bake(x, {id(x): x}, edits, held)
            if is_expr(wider) or wider != 1:
                for m in x.family_members_with_points() if hasattr(x, "family_members_with_points") else ():
                    widen(m, fold(1 / wider), [L for L, _ in edits])

    def _replaced(self, item) -> None:
        """Manim's source is left wearing the target's state, its points aligned to the
        target's: its shadow is a copy of the target as it stands, its box known and its
        points not; its members and owners are no longer known (Manim's are aligned to the
        target's family)."""
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import Off

        source, target = item.mobjects[0], item.target_mobject
        with Off():
            worn = copy_placed(self._worn(item), {})
        self._drew(item, source, worn._carriers(), True)
        self._played_on(item, *reachable([source, target]))
        mark = _Unknown(item, f"leaves {source!r} wearing {target!r}'s points, whose members and owners are not as "
                              f"they were: read {target!r}")
        for real in reachable([source])[1:]:
            self._mark(real, mark)
            self._inside[id(real)] = source
        self._mark_above(source, mark)
        self.unknown.pop(id(source), None)  # what an earlier play left unknown of it is overwritten
        self._mark(source, _Unknown(item, f"leaves {source!r} wearing {target!r}'s points aligned to its own, which "
                                          "this build does not follow at the script's line", _POINTS))
        if (lost := self._wears(source, worn, item)) is not None:
            self._mark(source, lost)
        self.worn.add(id(source))
        self.redrawn.update(id(x) for x in reachable([source]))
        self.pinned.append(source)

    # -- the value a number shows ------------------------------------------------------
    def shown(self, number) -> float | None:
        """The value a read of `number`'s box goes by: the one the plays left it, at the script's line, or
        (in a `cut`) where an edit starts. None where it is read as it was made: one that no play has
        taken, whose value is not known here. It was put in its place by that box, so what is placed by it
        before it is shown agrees with it; that it can change is said at the line, unless the number (or
        what holds it) is itself being put in its place. Any other read of a value not known here is
        refused."""
        from palladion.mobject import plain_reads
        from palladion.mobject.handle import is_taken
        from palladion.plot.regions import at_base

        value = number.value_tracker.node.read("value")
        try:
            return float(at_base(value, "", self._left_at, self._when))
        except _ValueUnknown as e:
            why = str(e)
        at_base(value, type(number).__name__)  # where Python cannot tell its start either, it is read at each instant
        h, name, itself = plain_reads.asked() or (number, "get_center", False)
        numbers = _following(h)
        made_here = bool(numbers) and not any(is_taken(x) for x in numbers)
        if made_here and itself:
            return None
        if self.cut is not None:
            self.cut.reason = self.cut.reason or f"reads {number!r}, and {why}"
            raise plain_reads._NotNumbers
        if not made_here:
            _refuse_value(h, name, number, why)
        _say_as_made(h, name, number, why)
        return None

    def of_node(self, node):
        """The object of `node` that a play has had to do with, or None."""
        by_node, n = self._over
        for h in self.pinned[n:]:
            if h.node is not None:
                by_node.setdefault(id(h.node), []).append(h)
        self._over = by_node, len(self.pinned)
        return next(iter(by_node.get(id(node), ())), None)

    def goes_by(self, node, prop: str):
        """What `node`'s `prop` goes by after the plays so far (`_ValueUnknown` where that is not known): as it was made
        where none has had to do with it."""
        seen = id(node) in self.memo or self.of_node(node) is not None
        return self._left_at(node, prop) if seen else node.current(prop)

    def _left_at(self, node, prop: str):
        """What the plays left `node`'s property at."""
        from palladion.animation.updaters import UPDATED
        from palladion.core import Tracker

        if node is self._scene().__dict__.get("_view"):
            return self._view_at(node, prop)
        if "_follows" in node.__dict__:  # a figure's (`rig.reads.write`): nothing but its expressions, and they read what the plays left
            rest = node.__dict__.get("_at_rest")  # what goes on by itself is read where it is still
            return node.current(prop) if rest is None else rest

        self.of_node(node)
        by_node = self._over[0]
        for h in (*by_node.get(id(node), ()), self.controls.get(id(node)), self.shows.get(id(node))):
            if h is None:
                continue
            self._went_by([h])
            mark = self.unknown.get(id(h))
            if mark is not None and mark.reads is None or mark is not None and prop in (mark.fields or ()):
                raise _ValueUnknown(f"the {_written(mark.item)} at {_where(getattr(mark.item, 'site', None))}, which its "
                                    f"value goes by, {mark.why}")
            of, *carriers = h.node.__dict__.get(UPDATED, (None,))
            event = next((e for c in (h, *(carriers if of is h.node else ())) if (e := _carries_updater(c))), None)
            if event is not None or self.plays > self.updated.get(id(h), self.plays):
                where = "" if event is None else f" at {_where(event.site)}"
                raise _ValueUnknown(f"an updater{where} changes its value at every frame")
        if self.cut is not None and id(node) in self.cut.writing:
            raise _ValueUnknown("another animation of the play changes its value")
        if node.clips(prop):
            raise _ValueUnknown("its value is changed by a clip written on its node")
        left = self.memo.get(id(node))
        if left is None and not isinstance(node, Tracker) and id(node) not in self._sources and id(node) not in by_node:
            raise _ValueUnknown("its value follows what no play here is known to have left as it was")
        return (node if left is None else left).current(prop)

    def _view_at(self, view, prop: str):
        """The same of the camera's own node, whose scale is the zoom (`view.zoom_of`)."""
        from .view import frame_height

        if self.cut is not None and self._framing:
            raise _ValueUnknown("its value follows the camera's frame, which another animation of the play moves")
        if self.frame_unknown is not None:
            item, why = self.frame_unknown
            raise _ValueUnknown(f"its value follows the camera's frame, whose animation at {_where(item.site)} {why}")
        if self.frame is None:
            return view.current(prop)
        if prop != "scale":
            raise _ValueUnknown("its value follows where the camera's frame is, which a play moved")
        return (frame_height(self._scene()) / self.frame[1],) * 3

    def _when(self, e) -> float:
        """The time (or the seconds since an action) `e` where a box is read."""
        from palladion import expr as X

        if e.op == X.Op.Time:
            if self.cut is not None and not self.cut.first:
                raise _ValueUnknown("its value follows the time, which is not known where this animation starts")
            return self._time()
        if e.op == X.SINCE:
            of = getattr(e.owner, "item", None) or getattr(e.owner, "narration", None)
            if "_play_site" not in vars(of):
                return 0.0  # as `since` begins (`expr.time`)
            raise _ValueUnknown("its value follows the seconds since an action, which only the build knows")
        if e.op == X.STOPS:
            raise _ValueUnknown("its value goes through stops at moments of the script, and only the build knows when those are")
        if e.op == X.DRAWN:
            raise _ValueUnknown("its value follows a part of a layer that keeps time of its own, which only the build knows")
        raise _ValueUnknown("its value follows what another was a moment ago, which only the build knows")

    def _time(self) -> float:
        """The scene's time at the end of the plays so far."""
        from palladion.core.timing import FLICKS_PER_SECOND

        from .order import length

        scene = self._scene()
        plays = scene._plays
        for play in plays[len(self._lengths):]:
            self._lengths.append(length(play, scene.core.frame))
        if None in self._lengths:
            item = plays[self._lengths.index(None)]
            raise _ValueUnknown(f"its value follows the time, and only the build knows how long the {_written(item)} at "
                                f"{_where(getattr(item, 'site', None))} lasts")
        return sum(self._lengths) / FLICKS_PER_SECOND

    # -- a read ------------------------------------------------------------------------
    def answer(self, h, name: str, *, inside_edit: bool = False, copy_memo=None):
        """The handle a read of `h` reads from at the script's line: its shadow, a copy made
        for this read over the shadows its family holds, or None (`h` itself). Raises
        `PLAY_READ_UNKNOWN` where the state is not known here. None where this state's scene
        is gone (a scene that played and was dropped answers no other scene's reads).
        `inside_edit` (a read the package makes): where `h`'s members cannot be walked as they
        stand, an edit of them is under way (a number's `set_value` reads its own style while
        its old parts give way to new ones), and `h` reads itself: an edit of a handle a play
        took is refused before it starts, so such a handle's state is its base."""
        if not self.plays or self._scene() is None or hasattr(h, "_ANSWERS_ITSELF"):
            return None
        if name == "_plot_data":
            if id(h) in self.replaced:
                _refuse_unknown(h, name, h, self.replaced[id(h)])
            return None  # the captured dataset itself, never a pose shadow
        if self._occupants is not None:
            view = self._occupants.view(h)
            if view is not h:
                if h.node is not None and _category(name) not in ("box", "paint"):  # a layout has more than its items
                    item = self._occupants.owners.edges[-1].item
                    _refuse_unknown(h, name, h, _Unknown(
                        item, "put a new shape in this layout, which has no slot of its own", remedy="Read its box or "
                        "paint, or the new shape itself. "))
                there = self.answer(view, name, inside_edit=inside_edit, copy_memo=copy_memo)
                if copy_memo is not None:
                    copy_memo[id(h)] = there
                return view if there is None else there
        from palladion.core.nodes import AVOIDS
        from palladion.mobject.handle import MEMBERSHIP

        # What a read of `h` answers changes only with a play (its marks and shadows), a
        # change of some family's members or an avoidance stated: kept per handle until then
        # (including nested reads from the returned shadow).
        version = (self.plays, MEMBERSHIP[0], AVOIDS[0])
        # A whole copy also reads companions and must populate the caller's memo,
        # even when a preceding geometry read could use the handle as-is.
        # While an edit is taken, each read of it is to say what it goes by (`_went_by`).
        again = copy_memo is None and (self.cut is None or not self.if_kept)
        kept = self._answers.get(id(h)) if again else None
        if kept is not None and kept[0]() is h and kept[1] == version:
            if kept[2] == "self":
                return None
            if kept[2] == "held":
                return h
            if kept[2] == "shadow":
                return self.memo[id(h)]
        from palladion.mobject.copying import _handles
        from palladion.mobject.membership import reachable

        try:
            # A source that wears its target answers from it; its own members say nothing of it.
            family = _handles(h) if copy_memo is not None else [h] if id(h) in self.worn else counted(h, reachable([h]))
        except ValueError:
            if inside_edit:
                return None
            raise
        items = self._items_apart(h) if copy_memo is None and self.item_unknown and _category(name) == "box" else None
        if items:
            return self._made_for_read(h, _handles(h), {}, base=items)
        partly = not again  # a mark that leaves this read answered: the answer is not kept for another read
        placed = taken = False
        whole = False  # a read a placement leaves answered, of an object it moves as a whole
        for x, mark in self._marks(family):
            edit, placing = self._copying
            letter = id(x) in self.worn and not any(x is y for y in family)  # `h` is a part of what looks like another now
            if (letter or mark.refuses(name, h, x)) and not (placing and (
                    mark.reads is _POINTS or x is h and self.unplaced(h) and len(mark.fields) == 1)):
                _refuse_unknown(h, name, x, mark, edit)
            partly = True
        contributors = [*_contributors(family)]
        self._went_by(contributors)
        for x in contributors:
            placed = placed or self.shadowed(x)
            taken = taken or "_taken_by" in vars(x)
            got = self.updated.get(id(x))
            if got is not None and self.plays > got:
                _refuse_updated(h, name, x, None)
            event = _carries_updater(x)
            if event is not None:
                _refuse_updated(h, name, x, event)
            if id(x) in self.in_layers and name != "copy" and not self._is_shadow(h):
                partly = True  # whose layer may come to keep time of its own at a later line
                self._refuse_own_time(h, name, x)
            grows = getattr(x, "_grows_within", None)  # a trail: its line is in the box of a group that holds it
            if grows is not None and x is not h and any(x is y for y in family):
                partly = True  # the paint and a plot's points are answered
                if name != "copy" and not self._is_shadow(h):
                    grows(h, name)
            if not _avoids(x):
                continue
            partly = True  # what a read answers depends on its name: not kept for another read
            # A shadow is read inside an answer: the read of the object it stands for is the one checked.
            if self._is_shadow(h):
                continue
            if name == "copy":  # a copy states the same avoidance, so the build places it too, if it holds it
                if id(x) not in {id(y) for y in family}:
                    _refuse_placed(h, name, x)
                continue
            if _category(name) == "paint":
                continue
            if name not in _TRANSLATION_FREE or not _moves_whole(h, x):
                _refuse_placed(h, name, x)
            whole = True
        if copy_memo is not None:
            for x in family if self.facts.unknown and not self._copying[0] else ():
                self.facts.known(x, "z_index")
                self.facts.known(x, "visible")
            return self._made_for_read(h, family, copy_memo, authored=True)
        got = self.memo.get(id(h))
        if got is not None and _is_handle(got):
            if not partly:
                self._keep(h, version, "shadow")
            return got
        if whole:  # from a copy read as a shadow, whose own reads (a length through its ends) are not checked again
            return self._temporary(h)
        if not placed:
            # Even a fresh selection reads its taken members at this cut.
            if not partly:
                self._keep(h, version, "held" if taken else "self")
            return h if taken else None
        return self._made_for_read(h, _handles(h), {})

    def _refuse_own_time(self, h, name: str, x) -> None:
        """Refuses a read of `h` where a play has changed `x`, it or what it holds, and a layer draws that at another time than
        this line's."""
        from palladion.mobject.own_time import shown

        for o in _owners_of_all(x):
            if hasattr(o, "_say_time") and shown(self.state(o)):
                _refuse_unknown(h, name, x, _Unknown(self.in_layers[id(x)][1], f"changes a part of {o!r}: that keeps time of its "
                                "own for what it holds, so the change is drawn at another time than this line's"))

    def _items_apart(self, h) -> set:
        """The ids of what `h`'s layouts hold, where all that is not known of `h` is what an item of
        a layout now draws; else none. A layout's box is the room its items were laid out in, which
        no play lays out again whatever becomes of an item, so it is known where the layout stands."""
        from palladion.mobject.membership import reachable
        from palladion.mobject.owner import LayoutOwner

        outside, items, stack = {}, set(), [h]
        while stack:
            x = stack.pop()
            if id(x) in outside:
                continue
            outside[id(x)] = x
            if isinstance(x, LayoutOwner) and id(x) in self.item_unknown:
                items.update(id(m) for m in reachable([x])[1:])
            else:
                stack.extend(x._placed_members())
        items -= outside.keys()
        slots = {id(m) for targets in self._replacements.values() for m in targets} | self._replacements.keys()
        if slots & (items | outside.keys()):  # which shape stands in a slot is not known
            return set()
        for x in _contributors(outside.values()):
            if (id(x) in self.unknown or id(x) in self.updated or _carries_updater(x) is not None or _avoids(x)
                    or getattr(x, "_grows_within", None) is not None
                    or (id(x) in self.item_unknown and id(x) in outside and not isinstance(x, LayoutOwner))):
                return set()
        return items

    def _is_shadow(self, h) -> bool:
        ref = self._temps.get(id(h))
        if ref is not None and ref() is h:
            return True
        return any(v is h for v in self.memo.values())

    def _temporary(self, h):
        """A copy of `h` as the script's line holds it, made for one read and read as a shadow,
        never kept as one: an object no play has taken is still the author's to edit, and a
        shadow kept of it would answer later reads from before those edits."""
        from palladion.mobject.copying import _handles

        memo: dict = {}
        got = self._made_for_read(h, _handles(h), memo)
        if len(self._temps) > 1024:
            self._temps = {k: r for k, r in self._temps.items() if r() is not None}
        for v in memo.values():
            if _is_handle(v):
                self._temps[id(v)] = weakref.ref(v)
        return got

    def copy_for(self, h, edit: str, *, placing: bool = False):
        """`h.copy()` for `edit` to work on. `placing`: for its place alone, which is `h`'s at this line but on the
        axes `unplaced` tells; what a `Transform` drew, whose own points are not known here, then has the points
        of the target it wears."""
        self._copying = edit, placing
        try:
            return h.copy()
        finally:
            self._copying = "", False

    def unplaced(self, h):
        """The axes on which it is not known here where `h` stands."""
        mark = self.unknown.get(id(h))
        return (mark.fields or {}).get("translation", ()) if mark is not None else ()

    def _keep(self, h, version, decision: str) -> None:
        try:
            self._answers[id(h)] = (weakref.ref(h), version, decision)
        except TypeError:  # a handle no weak reference reaches: asked again each read
            pass

    def _made_for_read(self, h, family, memo, *, base=(), authored=False):
        """A fresh graph for a whole copy (`authored`) or a read spanning several poses; `base`: the ids of
        the handles that stand in it as they do before the timeline."""
        from palladion.mobject.copying import copy_at_poses, shadowing
        from palladion.mobject.plain_reads import Off

        with Off(), contextlib.nullcontext() if authored else shadowing():
            poses = {k: v for k, v in self.memo.items() if (k[-1] if type(k) is tuple else k) not in base} if base else \
                self.memo
            return copy_at_poses(h, family if authored else _shadow_family(h), poses, memo, self.line)


def _member_by_member(item, target) -> list | None:
    """`(object, the target's)` for each of a `Transform`'s family where the two families are of one form, so that
    each member goes to its own (`morph.family`); None where they are not, or a text's letters would be counted."""
    from palladion.mobject.plain_reads import Off
    from palladion.mobject.typeset import Typeset
    from palladion.morph.transform import Transform

    if type(item) is not Transform:
        return None
    out, seen, stack = [], set(), [(item.mobject, target)]
    with Off():
        while stack:
            a, b = stack.pop()
            if any(isinstance(h, Typeset) or h.__dict__.get("_lazy") or id(h) in seen for h in (a, b)) or (
                    a.node is None) != (b.node is None) or a._has_own_points() != b._has_own_points() or len(
                    a.submobjects) != len(b.submobjects):
                return None
            seen |= {id(a), id(b)}
            out.append((a, b))
            stack += zip(a.submobjects, b.submobjects, strict=True)
    return out


class _InPlace:
    """Who stands for whom while a replacement of `source` by `target` runs, over what `slots` say."""

    def __init__(self, source, target, slots):
        self.source, self.target, self.slots = source, target, slots

    def view(self, h):
        return self.target if h is self.source else h if self.slots is None else self.slots.view(h)


class _Moved:
    """A path's own points at the places an animation leaves them, its paint as it was; or what the animation itself says it
    leaves (`_leaves`)."""

    def __init__(self, state, subject, item):
        self.state, self.subject, self.item = state, subject, item

    def publish(self) -> None:
        import numpy as np

        from palladion.layout.measure import keep_laid_out_path
        from palladion.mobject.handle import settling
        from palladion.mobject.membership import scene_affine
        from palladion.mobject.plain_reads import Off

        with settling(), Off():
            if (leaves := getattr(self.item, "_leaves", None)) is not None:
                return leaves(self.state.touch)
            shadow, points = self.state.touch(self.subject), self.item._points_at_end()
            keep_laid_out_path(shadow.node)
            if (above := scene_affine(shadow)) is not None:  # drawn in a layout: in its coordinates
                points = (points - above[1]) @ np.linalg.inv(above[0]).T
            shadow._set_points(points)


def _is_handle(v) -> bool:
    from palladion.mobject.handle import Mobject

    return isinstance(v, Mobject)


def _top(h):
    """The outermost owner whose node holds `h`'s (itself when none does)."""
    from palladion.mobject.membership import owner_of

    seen = set()
    while (o := owner_of(h)) is not None and id(o) not in seen:
        seen.add(id(h))
        h = o
    return h


def _contributors(family):
    """A collection has no owner, but each member's placement can depend on one."""
    from palladion.mobject.membership import owner_of

    seen = {id(x) for x in family}
    yield from family
    for x in family:
        while (x := owner_of(x)) is not None and id(x) not in seen:
            seen.add(id(x))
            yield x


def _reach_uncompiled(handles) -> tuple[list, bool]:
    """`membership.reachable`, but a part of an external equation that has no page yet leads to
    its equation and is not resolved, which would ask for the page; and whether there was one."""
    out, seen, cold = [], set(), False
    stack = list(handles)[::-1]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        out.append(m)
        eq = vars(m).get("_equation") if vars(m).get("_lazy") else None
        if eq is not None and vars(eq).get("_external_tex") and not _has_page(eq):
            cold = True
            stack.append(eq)
        else:
            stack.extend(m._placed_members()[::-1])
    return out, cold


def _has_page(eq) -> bool:
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.tex import external

    try:
        external.page(eq)
    except DiagnosticError as e:
        if e.code != "UNMATERIALIZED_EXTERNAL_TEX":
            raise
        return False
    return True


def _owners_above(h) -> list:
    from palladion.mobject.membership import owner_of

    out, seen = [], {id(h)}
    while (o := owner_of(h)) is not None and id(o) not in seen:
        seen.add(id(o))
        out.append(o)
        h = o
    return out


def _owners_of_all(h) -> list:
    """`_owners_above` it, or, of a group that no node stands for, above any of its members."""
    from palladion.mobject.membership import reachable

    if h.node is not None:
        return _owners_above(h)
    return [*{id(o): o for m in reachable([h]) for o in _owners_above(m)}.values()]


def _avoids(h) -> bool:
    node = h.__dict__.get("node")
    return node is not None and getattr(node, "avoid", None) is not None


def _placed(h):
    """The object placed by avoidance that moves what a read of `h` answers (`h`, one of its
    family, or an owner above one), else None."""
    from palladion.mobject.membership import reachable

    try:
        family = reachable([h])
    except ValueError:
        return None
    return next((x for x in _contributors(family) if _avoids(x)), None)


def _moves_whole(h, x) -> bool:
    """Whether `x`'s placement moves `h` as a whole: `x` is `h` or an owner above it."""
    return x is h or any(o is x for o in _owners_above(h))


def _placed_why(h, x) -> str:
    how = "at the first candidate the build proves clear of its obstacles over their sweep, when the scene is built"
    if x is h:
        return f"avoid(...) places {h!r} {how}"
    return f"{h!r} moves with {x!r} (of its family or an owner above it), which avoid(...) places {how}"


def _carries_updater(h):
    """The updater in force on `h` attached on the handle, once a play has run with `h` on
    the scene (its base taken by a play), else None."""
    log = h.__dict__.get("_updaters")
    if not log:
        return None
    from palladion.mobject.handle import is_taken

    if not is_taken(h):
        return None
    on: dict[int, object] = {}
    for event, _own in log:
        if getattr(event, "item", False):
            continue
        if event.kind == "add":
            on[id(event.fn)] = event
        elif event.kind == "remove":
            on.pop(id(event.fn), None)
        elif event.kind == "clear":
            on.clear()
    return next(iter(on.values()), None)


def _where(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}" if site and site[1] > 0 else "its line"


def _read(name: str) -> str:
    from palladion.mobject.plain_reads import PROPERTIES, PROPERTY_READS

    if name.startswith("get_background_stroke_"):
        return name.replace("get_background_", "get_") + "(background=True)"
    if name == "_plot_data":
        return "plot data"
    if name == "_plot_pose":
        return "points"
    return name if name in PROPERTIES or name in PROPERTY_READS else f"{name}(...)"


# The reads `.live` serves as the engine's state at each instant (a box or a position, read
# from the node's box): `test_play_ends.py`'s live-remedy test builds each. A read of points
# (`get_start`, `get_boundary_point`, `get_midpoint`: points along the path) is served only on
# a path no clip warps, trims or morphs, and a colour or a copy not at all: no live form offered.
LIVE_READS = ("get_center", "get_critical_point", "get_edge_center", "get_corner", "get_top", "get_bottom",
              "get_right", "get_left", "get_zenith", "get_nadir", "get_x", "get_y", "get_z", "get_coord",
              "get_width", "get_height", "get_depth", "length_over_dim", "width", "height", "depth")


def _remedy(h, name: str) -> str:
    if name == "_plot_data":
        return ("Read the target graph for its data after a Transform; a morph has no input function. "
                "For a changing formula, animate a tracker in one plot instead")
    place = (f"To place another object where {h!r} stands at this line, have the scene hold it first (`scene.add(other)`): "
             f"`other.next_to({h!r}, UP)` is then worked out by the film, when it is there")
    if name in ("emission", "emission_strength", "roughness", "metalness", "motion_blur"):
        return f"`{h!r}.live.{name}` reads it as it is at each instant, as the timeline plays"
    if name in LIVE_READS:
        return f"{place}; `{h!r}.live.{_read(name)}` reads where it is at each instant, as the timeline plays"
    return (f"{place}. A read of {_read(name)} has no live form here: `.live` reads a box or a position (get_center, "
            "width, ...), and a path's points only where no clip warps, trims or morphs it for the whole scene, which "
            "a play whose end is not known here need not keep")


def _read_site(name: str):
    if name != "copy":
        return call_site()
    import copy
    import sys
    from palladion.expr import _internal

    frame = sys._getframe(1)
    while frame is not None and (_internal(frame.f_code.co_filename) or frame.f_globals is vars(copy)):
        frame = frame.f_back
    return (frame.f_code.co_filename, frame.f_lineno) if frame is not None else ("<unknown>", 0)


def _refuse_unknown(h, name: str, x, mark: _Unknown, edit: str = "") -> None:
    item = mark.item
    what = _written(item)
    site = _where(getattr(item, "site", None))
    whose = "" if x is h else f" ({x!r}, of its family or an owner above it)"
    file, line = _read_site(name)
    if edit:
        raise DiagnosticError(
            CODE, f"{edit}(...) works from {h!r} as it stands at this line, and that is not known here: the {what} at "
                  f"{site}{whose} {mark.why}. Write it before that one, or say it of each member that stands where "
                  "the script puts it", file, line)
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after the {what} at {site}{whose}, which {mark.why}, so this line cannot "
              f"read where Manim's script would. {mark.remedy}{_remedy(h, name)}.", file, line)


def _refuse_value(h, name: str, number, why: str) -> None:
    whose = "" if number is h else f" goes by {number!r} and"
    file, line = _read_site(name)
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)}{whose} is read after a play, and {why}, so what the number shows at this line, and how "
              f"wide that is, is not known here. {_remedy(h, name)}.", file, line)


def _say_as_made(h, name: str, number, why: str) -> None:
    import warnings

    from palladion.mobject.plain_reads import CODE as SAID, PlainReadWarning

    whose = "" if number is h else f" goes by {number!r}, and"
    warnings.warn_explicit(PlainReadWarning(
        SAID, f"{h!r}.{_read(name)}{whose} is read here at the value the number starts with: {why}, so what it shows at "
              f"this line is not known here. What is placed by it stays where that value puts it, and the number may "
              f"grow over it. To follow it, read `{h!r}.live.{_read(name)}`; to keep room for its widest value, write "
              f"it in a P.Readout"), PlainReadWarning, *_read_site(name))


def _refuse_placed(h, name: str, x) -> None:
    file, line = _read_site(name)
    left = (f" A copy of {h!r} leaves {x!r}, and with it the placement; a copy of {x!r} states the same avoidance, "
            "and the build places it too." if name == "copy" else "")
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after a play, and {_placed_why(h, x)}, so no line of the script knows "
              f"where it stands.{left} {_remedy(h, name)}.", file, line)


def _refuse_updated(h, name: str, x, event) -> None:
    whose = "" if x is h else f" ({x!r}, of its family or an owner above it)"
    where = f" at {_where(event.site)}" if event is not None else ""
    file, line = _read_site(name)
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after a play during which an updater{where} moves it{whose}: it moves "
              f"every frame, so this line cannot read where Manim's script would without running it. "
              f"{_remedy(h, name)}; inside the updater itself, read it from the updater's argument.", file, line)


__all__ = ["ScriptState", "current", "CODE"]
