"""What a timeline has after one frame, told without solving it, and a timeline without that: for the picture of the
frame alone (`runner/early.py`)."""

from __future__ import annotations

import sys
from fractions import Fraction

from palladion.core.timing import FLICKS_PER_SECOND
from palladion.narration.narration import Narration, NarrationCue

from . import delays
from .animation import Parallel, Sequential, TimePoint, Wait, _walk, held


class Ends:
    """The earliest a scene's items can end, up to the frame at `at` seconds."""

    def __init__(self, scene, at: Fraction):
        self.scene = scene
        self.after = (scene.frame_rate * at // 1 + 1) / scene.frame_rate  # where the next frame starts
        self.ends = {}  # id of an item -> the earliest it can start and end
        self.later: dict[int, tuple] = {}  # id of a group -> it, and the places in it of what starts after the frame
        self.stretch = False  # whether what was last reached can take longer, until the next item held to a moment

    def end(self, item, start: Fraction) -> Fraction:
        """The earliest `item` can end, where it is reached at `start`."""
        first = start = max(start, self.time(item._at))
        if item._at is not None:
            self.stretch = False
        if first >= self.after:
            for x in _walk(item):
                self.ends[id(x)] = first, first
            return first
        if isinstance(item, (Sequential, Parallel)):
            in_turn, before, any_stretch = isinstance(item, Sequential), self.stretch, self.stretch
            for k, x in enumerate(item.items):
                if not in_turn:
                    self.stretch = before
                needed = in_turn and self.stretch  # to say how long what stretches takes
                last = self.end(x, start if in_turn else first)
                any_stretch |= self.stretch
                if self.ends[id(x)][0] >= self.after and type(item) in (Sequential, Parallel) and not needed:
                    self.later.setdefault(id(item), (item, set()))[1].add(k)
                start = max(start, last)
            if not in_turn:
                self.stretch = any_stretch
                if any_stretch and id(item) in self.later:
                    raise Unknown
        elif isinstance(item, Narration):
            if item.entry is None:
                raise Unknown
            start += self._frames(Fraction(item.entry["media"]["duration_flicks"], FLICKS_PER_SECOND))
        else:
            kind, seconds = self._length(item)
            if kind != "fixed" and item._until is None:
                self.stretch = True
            start += self._frames(Fraction(seconds))
        self.ends[id(item)] = first, start
        return start

    @staticmethod
    def _length(item) -> tuple:
        """What `item` was given as its length. One that would be counted when it is first read (a `Write`'s) is not
        read here, where the script has not asked for it: it is a second at the least."""
        given = vars(item).get("length") or vars(item).get("_length")
        if given is None and not isinstance(getattr(type(item), "length", None), property):
            raise Unknown
        return given[:2] if given is not None else ("fixed", 1)

    def _frames(self, seconds: Fraction) -> Fraction:
        """The whole frames in `seconds`: a length between two may be given either."""
        return seconds * self.scene.frame_rate // 1 / self.scene.frame_rate

    def time(self, point) -> Fraction:
        """The earliest a point of the timeline can be."""
        if point is None:
            return Fraction(0)
        if isinstance(point, NarrationCue):  # on the frame before the word or after it, or some frames late
            word = Fraction(point.offset or 0, FLICKS_PER_SECOND) - 1 / self.scene.frame_rate
            return self.ends.get(id(point.narration), (0, 0))[0] + word + self._after(point)
        if isinstance(point, TimePoint):
            first, last = self.ends.get(id(point.item), (0, 0))
            return Fraction(first if point.which == "start" else last) + self._after(point)
        return Fraction(point) if isinstance(point, (int, float, Fraction)) else Fraction(0)

    def _after(self, point) -> Fraction:
        """The least that a point is later than the edge or the word it names."""
        return point.later if not point._shares else Fraction(point._reach(int(FLICKS_PER_SECOND / self.scene.frame_rate))[0], FLICKS_PER_SECOND)


class _Lengths(Ends):
    """In seconds as they were given."""

    def __init__(self, scene):
        super().__init__(scene, Fraction(0))

    def _frames(self, seconds: Fraction) -> Fraction:
        return seconds

    def _after(self, point) -> Fraction:
        return point.later


def lasts(scene) -> bool:
    """Whether `scene`'s plays take any time, or can."""
    ends, last = _Lengths(scene), Fraction(0)
    try:
        for item in scene._plays:
            last = ends.end(item, last)
            if last > 0 or ends.stretch:
                return True
    except Unknown:
        return True
    return False


class Unknown(Exception):
    """Where the plays are cannot be said before the whole timeline is solved."""


def leave_out_later(scene, at: Fraction) -> int:
    """Takes out of `scene`'s timeline what starts after the frame at `at`, and says how many items that is: none
    where it can't be told without the rest: a length that follows from what comes later, something held to an item
    taken out, or to the end of a group that loses one."""
    root, ends = scene.timeline, Ends(scene, at)
    delays.settle(root, scene.core.frame)
    bake = sys.modules.get("palladion.animation.bake")
    if type(root) not in (Sequential, Parallel) or bake is not None and scene in bake._SAMPLES:  # taken of the whole
        return 0
    try:
        ends.end(root, Fraction(0))
        if ends.stretch:
            return 0
    except Unknown:
        return 0
    gone = {id(i) for group, places in ends.later.values() for k in places for i in _walk(group.items[k])}
    kept = [i for i in _walk(root) if id(i) not in gone]
    if not gone:
        return 0
    short = set()  # what loses an item, itself or further in
    for i in reversed(kept):
        if id(i) in ends.later or any(id(x) in short for x in held(i)):
            short.add(id(i))
    points = [p for i in kept for p in (i._at, i._until)]
    points += [TimePoint(i, "end") for i in _walk(root) if "_told" in vars(i)]
    for p in points:
        item = getattr(p, "item", None) or getattr(p, "narration", None)
        if id(item) in gone or id(item) in short and p.which == "end":
            return 0
    scene.__dict__["_left_out"] = scene._timeline_handles()  # they are in the film all the same (three_d/finish.py)
    for group, places in ends.later.values():
        sites = group._sites
        if len(sites) == len(group.items):
            group.__dict__["_sites"] = [s for k, s in enumerate(sites) if k not in places]
        _put(group, [x for k, x in enumerate(group.items) if k not in places])
    rest = Wait(ends.after)  # the frame may lie in a gap between two items: the scene still lasts till then
    if "_play_site" in root.__dict__:
        rest._mark_played(root._play_site)
    root._sites.append(root.site)
    _put(root, [*root.items, rest])
    if scene._plays:
        scene.__dict__["_plays"] = list(root.items)
    return len(gone)


def _put(group, items: list) -> None:
    group.__dict__["items"] = type(group.items)(items)


__all__ = ["Ends", "Unknown", "lasts", "leave_out_later"]
