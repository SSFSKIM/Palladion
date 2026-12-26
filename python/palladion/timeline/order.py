"""Which items of a play the script itself puts one after the other, before any solve.

`Order(play).before(a, b)` is true where `a` cannot end after `b` starts: a `Sequential` lists
them so, or the anchors and fixed lengths between them leave no other way (`b.at(a.end)`, two
cues separated by at least `a`’s length and its allowance). It gives no times (`when` has those that the tree tells).
Every step it takes is a requirement the compile writes for the solve, so the solve can only agree; where it finds
none, the order is not known here.

What is held to a moment may wait (`late_cues`), so two such moments prove little. Given `assumed`, a
question they leave open is answered as if every moment were kept, and noted there: the compile then
has the two keep that order if one of them waits.
"""

from __future__ import annotations

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.narration.narration import Narration, NarrationCue

from .animation import Animation, Item, Parallel, Sequential, TimePoint, held, played
from .clocks import When
from .composition import AnimationGroup, Succession


def _chain(item) -> list | None:
    """The members `item` plays one after another, or None."""
    if isinstance(item, Sequential):
        return item.items
    if isinstance(item, AnimationGroup) and (isinstance(item, Succession) or item.lag_ratio >= 1):
        return item.animations
    return None


def compiled(item):
    """`item` as the compile plays it: a wrapper's stand-in, and a group whose members need
    intervals of their own as the sequence that gives them."""
    item = played(item)
    return item._native_intervals() if isinstance(item, AnimationGroup) else item


def _one_interval(item) -> bool:
    """Whether the compile gives `item` one interval of its own length. A group with members on
    intervals of their own only lasts at least as long as they do: what waits for its end can
    hold it open."""
    try:
        shown = compiled(item)
        if getattr(shown, "_native_beat", False):
            return True
        return not isinstance(shown, AnimationGroup) or not (isinstance(shown, Succession) or shown._branches())
    except NotImplementedError:  # the build refuses it
        return False


def _parts(item) -> int:
    """How many animations a group holds, at any depth; 0 for one that is no group."""
    held = item._stands_for()
    if held is not None:
        return _parts(held)
    return sum(1 + _parts(a) for a in item.animations) if isinstance(item, AnimationGroup) else 0


def length(item, frame: int) -> int | None:
    """How many flicks a play lasts, or None where only the solve says: every length in it is given
    in whole frames, and nothing starts or ends anything by another, or later than it would."""
    if item._at is not None or item._until is not None or item._delay is not None or item._stands_for() is not None:
        return None
    if isinstance(item, Narration):
        return None if item.entry is None else -(-item.duration_flicks // frame) * frame
    if isinstance(item, (Sequential, Parallel)):
        lengths = [length(x, frame) for x in item.items]
        return None if None in lengths else sum(lengths) if isinstance(item, Sequential) else max(lengths, default=0)
    if isinstance(item, AnimationGroup) and not _one_interval(item):
        return None
    try:
        kind, lo, *_ = item.length
    except DiagnosticError:  # as long as an equation that is not compiled has glyphs
        return None
    flicks = T.to_flicks(lo)
    return flicks if kind == "fixed" and flicks % frame == 0 else None


def _holds_turns(item) -> bool:
    """Whether a member of a lagged group plays one after another, or holds what does: that has intervals of its own whatever clock is outside."""
    return isinstance(item, AnimationGroup) and (_chain(item) is not None or any(map(_holds_turns, item.animations)))


def take_up(assumed: dict, more: dict) -> None:
    """Has `assumed` hold what `more` does as well."""
    for key, (a, b, flicks) in more.items():
        assumed[key] = a, b, max(flicks, assumed.get(key, (flicks,))[-1])


class Order:
    def __init__(self, play: Item, core, assumed: dict | None = None, *, proved: Order | None = None, when: When | None = None):
        self.play, self.core = play, core
        self.assumed = assumed  # (id(a), its edge, id(b), its edge) -> (a, b, by how many Flicks the second is later at least)
        self.proved = proved  # this one is as if every moment were kept: the order without that
        self.waits = False  # whether something in it may come after its moment
        self._kept = None  # the order as if every moment were kept
        self.places: dict[int, tuple] = {}  # id(item) -> (its group, its index there)
        self.edges: dict[tuple, list] = {}  # point -> [(a later point, by at least this many flicks)]
        self._reach: dict[tuple, tuple] = {}  # point -> (how far each point comes after it, the steps to take)
        self._when = when
        self._walk(play, timed=True)

    @property
    def when(self) -> When:
        """The frames at which its items begin and are over (`clocks.When`)."""
        if self._when is None:
            self._when = When(self.play, self.core) if self.proved is None else self.proved.when
        return self._when

    # -- the requirements ------------------------------------------------------------------
    def _least(self, a: tuple, b: tuple, flicks: int) -> None:
        """`b` is no earlier than `a` and `flicks` more."""
        self.edges.setdefault(a, []).append((b, flicks))

    def _same(self, a: tuple, b: tuple, flicks: int = 0) -> None:
        """`b` is at `a` and `flicks` more."""
        self._least(a, b, flicks)
        self._least(b, a, -flicks)

    def _walk(self, item, timed: bool) -> None:
        start, end = (id(item), "start"), (id(item), "end")
        self._least(start, end, 0)
        for point, mine, edge in ((item._at, start, "at"), (item._until, end, "until")):
            if point is not None:
                anchor, flicks = self._anchor(point)
                late = 0 if self.proved else T.to_flicks(item._waits.get(edge, (0,))[0])
                self.waits = self.waits or late > 0
                self._least(anchor, mine, flicks)
                self._least(mine, anchor, -flicks - late)
        if isinstance(item, Narration):
            if item.entry is not None:
                f = self.core.frame
                self._same(start, end, -(-item.duration_flicks // f) * f)
            return
        chain = _chain(item)
        if timed and chain is None and isinstance(item, Animation):
            self._length(item, start, end)
        # The members of a lagged group share its one clock: they have no times of their own, but for what plays one after another in it.
        if chain is None and isinstance(item, AnimationGroup):
            for i, member in enumerate(item.animations):
                if _holds_turns(member):
                    self.places[id(member)] = item, i
                    self._walk(member, False)
                    self._least(start, (id(member), "start"), 0)
                    self._least((id(member), "end"), end, 0)
        members = chain if chain is not None else item.items if isinstance(item, Parallel) else ()
        joined = isinstance(item, (Sequential, Parallel, Succession))  # a lag above 1 leaves gaps
        last = start
        for i, member in enumerate(members):
            self.places[id(member)] = item, i
            self._walk(member, timed and isinstance(item, (Sequential, Parallel)))
            a, b = (id(member), "start"), (id(member), "end")
            # As if every moment were kept, one that a predecessor is proved to
            # overrun is no longer after it: that contradiction would prove both orders.
            overrun = False
            if self.proved and member._at is not None:
                anchor, offset = self._anchor(member._at)
                overrun = self.proved._least_after(anchor, last, offset + 1)
            if not overrun:
                (self._same if joined and member._at is None else self._least)(last, a, 0)
            self._least(b, end, 0)
            if chain is not None:
                last = b

    def _length(self, item, start: tuple, end: tuple) -> None:
        try:
            kind, lo, *hi = item.length
        except DiagnosticError as e:
            if e.code != "UNMATERIALIZED_EXTERNAL_TEX":
                raise
            return  # as long as its glyphs are many, which the page says at the build
        if kind == "fixed":  # on whole frames, either side of it
            iv = T.make_interval(lo, frame=self.core.frame, site=item.site)
            lo, hi = iv.min, iv.max
        else:
            lo, hi = T.to_flicks(lo), None if hi[0] is None else T.to_flicks(hi[0])
        parts = _parts(item)
        if not parts:
            self._least(start, end, lo)
        if hi is not None and _one_interval(item):  # a group's members are each put on whole frames
            self._least(end, start, -(hi + parts * self.core.frame))

    def _anchor(self, point) -> tuple[tuple, int]:
        if isinstance(point, TimePoint):
            return (id(point.item), point.which), int(self.core.frame_offset(T.to_flicks(point.later)))
        if isinstance(point, NarrationCue):
            at = T.to_flicks(point.later)
            if point.offset is None:  # not bound: only the same word is at the same time
                return ("cue", id(point.narration), point.phrase, point.occurrence, at), 0
            return (id(point.narration), "start"), int(self.core.frame_offset(point.offset + at))
        return ("time",), int(self.core.frame_offset(T.to_flicks(point)))

    # -- the question ----------------------------------------------------------------------
    def before(self, a, b) -> bool:
        """Whether `a` ends no later than `b` starts. Two instants that must fall together are
        in no order unless a chain lists them."""
        return self._before(a, b) or (kept := self.kept()) is not None and not self._before(b, a) and kept._before(a, b) \
            and not kept._before(b, a) and self.assume(a, "end", b, "start", 0)

    def kept(self) -> Order | None:
        """The order as if every moment were kept, where what is not proved may go by that (and is then to be noted,
        `assume`)."""
        if self.assumed is None or not self.waits:
            return None
        self._kept = self._kept or Order(self.play, self.core, proved=self)
        return self._kept

    def assume(self, a, edge: str, b, other: str, flicks: int) -> bool:
        take_up(self.assumed, {(id(a), edge, id(b), other): (a, b, flicks)})
        return True

    def _before(self, a, b) -> bool:
        listed = self.listed(a, b)
        if listed is not None:
            return listed
        if not self._no_later(a, b):
            return False
        # Each before the other: the same instant, which one that takes a frame cannot be.
        return self.lasts(a) or self.lasts(b) or not self._no_later(b, a)

    def apart(self, a, b, edge: str = "start") -> bool:
        """Whether `a`'s start (or its `edge`) is at least one frame before `b` starts."""
        return self._after(a, edge, b, 1)

    def at_least(self, item) -> tuple[int, int]:
        """How many flicks after the whole `item` starts, and how many it lasts, at the least."""
        def least(a: tuple, b: tuple) -> int:
            self._least_after(a, b, T.INT64_MAX)
            return max(0, self._reach[a][0].get(b, 0))

        return least((id(self.play), "start"), (id(item), "start")), least((id(item), "start"), (id(item), "end"))

    def lasts(self, item) -> bool:
        """Whether `item` is on for a frame or more, however its length is rounded."""
        if not isinstance(item, Animation):
            return False
        kind, lo, *_ = item.length
        frame = self.core.frame
        flicks = T.make_interval(lo, frame=frame).min if kind == "fixed" else T.to_flicks(lo)
        group = self.places.get(id(item), (None,))[0]
        if not isinstance(group, AnimationGroup):
            return flicks >= frame
        exact = True
        while isinstance(group, AnimationGroup):  # a member's bounds are rounded on the group's own clock
            exact = exact and group._linear() and group.run_time == group.max_end_time
            group = self.places.get(id(group), (None,))[0]
        if exact:
            return flicks >= 2 * frame
        begins, over = self.when.frames(item) if flicks and item in self.when else (0, 0)
        return over - begins >= 3  # one frame less where the solve gives the group one less, and one for the other edge

    def since(self, item, edge: str = "start") -> int:
        """How many flicks after the play `item` begins, or ends, at the least."""
        a, b = (id(self.play), "start"), (id(item), edge)
        self._least_after(a, b, T.INT64_MAX)
        return max(self._reach[a][0].get(b, 0), 0)

    def no_sooner(self, a, b) -> bool:
        """Whether `b` starts with `a` or after it does."""
        return a is b or self._after(a, "start", b, 0)

    def starts(self, items) -> list:
        """By how many Flicks each of `items` starts after the first, `(at least, at most)`, each None where nothing says."""
        at, back = (id(items[0]), "start"), {}
        for a, later in self.edges.items():
            for b, flicks in later:
                back.setdefault(b, []).append((a, flicks))
        least, most = {at: 0}, {at: 0}
        for got, edges in ((least, self.edges), (most, back)):
            for _ in self._steps(got, {at}, edges):  # as far as the requirements go
                pass
        points = [(id(x), "start") for x in items]
        return [(least.get(p), None if p not in most else -most[p]) for p in points]

    def ends_by(self, a, b) -> bool:
        """Whether `a` is over by the time `b` ends."""
        return self._least_after((id(a), "end"), (id(b), "end"), 0)

    def together(self, a, b) -> bool:
        """Whether `a` and `b` start on one frame."""
        return self.no_sooner(a, b) and self.no_sooner(b, a)

    def _after(self, a, edge: str, b, frames: int) -> bool:
        """Whether `b` starts at least `frames` after `a`'s `edge`."""
        points, n = ((id(a), edge), (id(b), "start")), frames * self.core.frame
        return self._least_after(*points, n) or (kept := self.kept()) is not None and kept._least_after(*points, n) \
            and self.assume(a, edge, b, "start", n)

    def listed(self, a, b) -> bool | None:
        """Whether a chain lists `a` before `b`; None where no chain holds them both."""
        def path(item):
            out = [(item, None)]
            while id(item) in self.places:
                group, i = self.places[id(item)]
                out.append((group, i))
                item = group
            return out[::-1]

        for (x, i), (y, j) in zip(path(a), path(b)):
            if x is not y:
                return None
            if i != j:
                return None if i is None or j is None or _chain(x) is None else i < j
        return None

    def _no_later(self, a, b) -> bool:
        return self._least_after((id(a), "end"), (id(b), "start"), 0)

    def _least_after(self, a: tuple, b: tuple, flicks: int) -> bool:
        """Whether `b` must come at least `flicks` after `a`. The requirements are followed only as
        far as the question needs, and the next one about `a` goes on from there."""
        if a not in self._reach:
            got = {a: 0}
            self._reach[a] = got, self._steps(got, {a})
        got, steps = self._reach[a]
        while got.get(b, -T.INT64_MAX) < flicks and next(steps, None):
            pass
        return got.get(b, -T.INT64_MAX) >= flicks

    def _steps(self, got: dict, now: set, edges: dict | None = None):
        """Follows the requirements one further at a time, until none puts a point later."""
        edges = self.edges if edges is None else edges
        for _ in range(2 * len(edges) + 2):  # requirements that contradict each other never settle
            later = set()
            for a in now:
                for b, flicks in edges.get(a, ()):
                    if got[a] + flicks > got.get(b, -T.INT64_MAX):
                        got[b] = got[a] + flicks
                        later.add(b)
            if not later:
                return
            now = later
            yield True


def may_overlap(moves, timeline) -> bool:
    """Whether two of `moves`, animations of `timeline`, may go on at once: they are in one play, and not in turn."""
    among = set(map(id, moves))

    def holds(it) -> bool:
        return id(it) in among or any(map(holds, held(it)))

    def at_once(it) -> bool:
        inner = held(it)
        return not isinstance(it, Sequential) and sum(map(holds, inner)) > 1 or any(map(at_once, inner))

    return len(moves) > 1 and timeline is not None and at_once(timeline)


def as_they_start(moves, timeline, core) -> tuple[list, Order | None]:
    """`moves` as they start, those that start together as they are written; and the order of the timeline, None where each
    is over before the next."""
    if not may_overlap(moves, timeline):
        return moves, None
    order, out = Order(timeline, core), []
    for m in moves:
        at = len(out)
        while at and order.apart(m, out[at - 1]):
            at -= 1
        out.insert(at, m)
    return out, order


__all__ = ["Order", "as_they_start", "compiled", "length", "may_overlap", "take_up"]
