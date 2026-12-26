"""Which items of a play the script itself puts one after the other, before any solve.

`Order(play).before(a, b)` is true where `a` cannot end after `b` starts: a `Sequential` lists
them so, or the anchors and fixed lengths between them leave no other way (`b.at(a.end)`, two
cues separated by at least `a`’s length and its allowance). It gives no times. Every step it takes
is a requirement the compile writes for the solve, so the solve can only agree; where it finds
none, the order is not known here. A script can also use the order requested by the words
(`on_words`, given the ordinary proof); the compile then adds that requirement if they slip.
"""

from __future__ import annotations

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.narration.narration import Narration, NarrationCue

from .animation import Animation, Item, Parallel, Sequential, TimePoint, played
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
    in whole frames, and nothing starts or ends anything by another."""
    if item._at is not None or item._until is not None or item._stands_for() is not None:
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


class Order:
    def __init__(self, play: Item, core, *, on_words: Order | None = None):
        self.core = core
        self.on_words = on_words
        self.has_words = False
        self._play, self._by_words = play, None
        self.places: dict[int, tuple] = {}  # id(item) -> (its group, its index there)
        self.edges: dict[tuple, list] = {}  # point -> [(a later point, by at least this many flicks)]
        self._reach: dict[tuple, tuple] = {}  # point -> (how far each point comes after it, the steps to take)
        self._long: dict[tuple, list] = {}  # an item's start -> [(its end, by the length it is given, on whole frames or not)]
        self._since: dict[tuple, int] = {}  # point -> how far it comes after the play (`since`)
        self._walk(play, timed=True)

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
        for point, mine in ((item._at, start), (item._until, end)):
            if point is not None:
                anchor, flicks = self._anchor(point)
                late = T.to_flicks(point.late) if isinstance(point, NarrationCue) and not self.on_words else 0
                if late:
                    self.has_words = True
                self._least(anchor, mine, flicks)
                self._least(mine, anchor, -flicks - late)
        if isinstance(item, Narration):
            if item.entry is not None:
                f = self.core.frame
                self._same(start, end, -(-item.duration_flicks // f) * f)
            return
        chain = _chain(item)
        if timed and isinstance(item, Animation):
            self._length(item, start, end, chain is None)
        # The members of a lagged group share its one clock: they have no times of their own.
        members = chain if chain is not None else item.items if isinstance(item, Parallel) else ()
        joined = isinstance(item, (Sequential, Parallel, Succession))  # a lag above 1 leaves gaps
        last = start
        for i, member in enumerate(members):
            self.places[id(member)] = item, i
            self._walk(member, timed and isinstance(item, (Sequential, Parallel)))
            a, b = (id(member), "start"), (id(member), "end")
            # Preserve the original proof for fitting cues. When asking what
            # order the words requested, omit a predecessor proved to overrun
            # its word: keeping that contradiction would prove both orders.
            overrun = False
            if self.on_words and isinstance(member._at, NarrationCue):
                anchor, offset = self._anchor(member._at)
                overrun = self.on_words._least_after(anchor, last, offset + 1)
            if not overrun:
                (self._same if joined and member._at is None else self._least)(last, a, 0)
            self._least(b, end, 0)
            if chain is not None:
                last = b

    def _length(self, item, start: tuple, end: tuple, one: bool) -> None:
        try:
            kind, lo, *hi = item.length
        except DiagnosticError as e:
            if e.code != "UNMATERIALIZED_EXTERNAL_TEX":
                raise
            return  # as long as its glyphs are many, which the page says at the build
        self._long[start] = [(end, T.to_flicks(lo))]
        if not one:  # its members make it as long as they are
            return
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

    def by_words(self) -> Order:
        """The order that the words ask for, where each is said on time."""
        if self._by_words is None:
            self._by_words = Order(self._play, self.core, on_words=self)
        return self._by_words

    # -- the question ----------------------------------------------------------------------
    def before(self, a, b) -> bool:
        """Whether `a` ends no later than `b` starts. Two instants that must fall together are
        in no order unless a chain lists them."""
        listed = self.listed(a, b)
        if listed is not None:
            return listed
        if not self._no_later(a, b):
            return False
        # Each before the other: the same instant, which one that takes a frame cannot be.
        return self.lasts(a) or self.lasts(b) or not self._no_later(b, a)

    def apart(self, a, b, edge: str = "start") -> bool:
        """Whether `a`'s start (or its `edge`) is at least one frame before `b` starts."""
        return self._least_after((id(a), edge), (id(b), "start"), self.core.frame)

    def at_least(self, item) -> tuple[int, int]:
        """How many flicks after the whole `item` starts, and how many it lasts, at the least."""
        def least(a: tuple, b: tuple) -> int:
            self._least_after(a, b, T.INT64_MAX)
            return max(0, self._reach[a][0].get(b, 0))

        return least((id(self._play), "start"), (id(item), "start")), least((id(item), "start"), (id(item), "end"))

    def lasts(self, item) -> bool:
        """Whether `item` is on for a frame or more, however its length is rounded."""
        if not isinstance(item, Animation):
            return False
        kind, lo, *_ = item.length
        frame = self.core.frame
        flicks = T.make_interval(lo, frame=frame).min if kind == "fixed" else T.to_flicks(lo)
        group, k = self.places.get(id(item), (None, 0))
        if not isinstance(group, AnimationGroup):
            return flicks >= frame
        margin = 2  # a member's bounds are rounded on the group's own clock
        while isinstance(group, AnimationGroup):
            if group._linear():
                if group.run_time != group.max_end_time:
                    flicks, margin = float(flicks * group.run_time / group.max_end_time) if group.max_end_time else 0, 3
            else:  # what its rate makes of the member
                try:
                    _, bounds = group.clock(frame)
                except (AttributeError, NotImplementedError, TypeError, ValueError):  # one with no such clock, or that the build refuses
                    return False
                flicks, margin = min(flicks * group.run_time / group.max_end_time, (bounds[k + 1] - bounds[k]) * frame), 3
            group, k = self.places.get(id(group), (None, 0))
        return flicks >= margin * frame

    def since(self, item, edge: str = "start") -> int:
        """How many flicks after the play `item` begins, or ends, at the least and with each animation as long as it is given, a group too: when it
        comes, to the frame, and no proof of what is before what (`before`)."""
        if not self._since:
            start = id(self._play), "start"
            self._since[start] = 0
            for _ in self._steps(self._since, {start}, self._long):
                pass
        return max(self._since.get((id(item), edge), 0), 0)

    def no_sooner(self, a, b) -> bool:
        """Whether `b` starts with `a` or after it does."""
        return a is b or self._least_after((id(a), "start"), (id(b), "start"), 0)

    def ends_by(self, a, b) -> bool:
        """Whether `a` is over by the time `b` ends."""
        return self._least_after((id(a), "end"), (id(b), "end"), 0)

    def together(self, a, b) -> bool:
        """Whether `a` and `b` start on one frame."""
        a, b = (id(a), "start"), (id(b), "start")
        return self._least_after(a, b, 0) and self._least_after(b, a, 0)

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

    def _steps(self, got: dict, now: set, more: dict = {}):
        """Follows the requirements, and `more`, one further at a time, until none puts a point later."""
        for _ in range(2 * len(self.edges) + 2):  # requirements that contradict each other never settle
            later = set()
            for a in now:
                for b, flicks in (*self.edges.get(a, ()), *more.get(a, ())):
                    if got[a] + flicks > got.get(b, -T.INT64_MAX):
                        got[b] = got[a] + flicks
                        later.add(b)
            if not later:
                return
            now = later
            yield True


__all__ = ["Order", "compiled", "length"]
