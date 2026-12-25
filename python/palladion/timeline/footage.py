"""Which second of its file a video shows when (C7; `paint/videos.py` Playing, `mobject/video.py`): written once every clip and every
presence is, as an expression of the scene's time on the video's Footage (package.fbs SampleTime).

A video begins where presence first shows it together with all that draws it, and goes on from there whatever becomes of it. Its place
is the sum of its speed over time. The speed changes by clips, so the scene is taken apart at their ends: where the speed holds still
the place is a line, and where it eases the sum is taken at eight instants between (Gauss and Legendre's), exact far beyond a frame
for any easing in use. A video told to go to a second goes there from where it is, by the animation's own rate, and plays on from it.
One that is given the second as a value shows that from then on. A video that doesn't go round stops at either end of what it plays,
and one that turns round there leaves it at once: the places where it would run past an end, and where its speed changes sign, are
found here in numbers."""

from __future__ import annotations

import math

from palladion import expr as X
from palladion.core import Footage
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.ir.diagnostics import DiagnosticError

from .moments import _Moments, _When

# Gauss-Legendre on 0 to 1: places and weights.
_NODES = [(0.5 * (1 + s * x), 0.5 * w) for x, w in ((0.1834346424956498, 0.362683783378362), (0.5255324099163290, 0.3137066458778873),
                                                    (0.7966664774136267, 0.2223810344533745), (0.9602898564975363, 0.1012285362903763))
          for s in (-1, 1)]


# -- where one ends ------------------------------------------------------------------------------------------------
def _family(item) -> set:
    return {id(h) for m in item.introduces() for h in m.get_family()}


def find(compiler, point) -> None:
    """Gives a video's end (`mobject/video.py` VideoEnd) the item it counts from: the first that brings the video on screen."""
    from palladion.mobject.video import VideoEnd

    from .animation import held

    if not isinstance(point, VideoEnd) or point.item is not None:
        return
    items = compiler.s._timeline_items()
    got = next((it for it in items if not held(it) and hasattr(it, "introduces") and id(point.video) in _family(it)), None)
    if got is None and any(point.video is h for m in compiler.s.mobjects for h in m.get_family()):
        got = compiler.root_item  # there from the scene's start
    if got is None:
        raise ValueError(f"{point!r}: nothing brings the video on screen in this scene, so it has no end")
    point.__dict__["item"] = got


def anchor(compiler) -> None:
    """Finds every end that an item of the timeline is held to, before the first is asked for."""
    for it in compiler.s._timeline_items():
        for point in (it.__dict__.get("_at"), it.__dict__.get("_until")):
            if point is not None:
                find(compiler, point)


# -- which second is shown -------------------------------------------------------------------------------------------
def emit(compiler) -> None:
    """Writes the time of every video that the scene holds."""
    from .trails import _tree

    videos = [n for n in _tree(compiler.core.root) if isinstance(n, Footage) and "playing" in vars(n)]
    if not videos:
        return
    from palladion.mobject.video import VideoMobject

    handles = {id(h.node.fill_paint.node.footage): h for h in compiler.__dict__.get("_reached", ())
               if isinstance(h, VideoMobject) and h.node.fill_paint is not None}
    solved, moments = compiler.require_solve(), _Moments(compiler)
    for n in videos:
        wearer = n.parent.parent  # the paint's
        _Clock(compiler, moments, solved, n, wearer, handles.get(id(n))).write()


def _seconds(flicks: int) -> float:
    return flicks / FLICKS_PER_SECOND


class _Clock:
    def __init__(self, compiler, moments, solved, footage, wearer, handle):
        self.c, self.moments, self.solved = compiler, moments, solved
        self.footage, self.wearer, self.handle, self.playing = footage, wearer, handle, footage.playing
        self.speed, self.second = (t.node for t in handle.trackers[:2]) if handle is not None else (None, None)

    def write(self) -> None:
        from .trails import entrance

        p = self.playing
        self.pieces: list[tuple[int, int, float | None]] = []  # (start, end or None, seconds into the stretch at the start where its speed is 1)
        got = entrance(self.c, self.wearer, self.solved)
        if got is None:  # never on screen
            self.footage.value = p.first
            return
        self.begins = got[1] * self.c.core.frame + round(p.delay * FLICKS_PER_SECOND)
        base = p.time if self.second is None else self.second.base("value")[0]
        if not self._is_number(base):
            self.footage.value = self._held(X.lift(base) - p.first) + p.first
            self._no_clips("speed", self.speed)
            return
        self.footage.value = p.first + self._place(None if p.time is None else float(base) - p.first)

    # What its speed is made of.
    def _clips(self, node) -> list:
        if node is None:
            return []
        out = []
        for c in node.clips("value"):
            start, end = self.moments._span(c)
            out.append((start, end, c))
        return sorted(out, key=lambda c: c[:2])

    def _refuse(self, clip, why: str):
        raise DiagnosticError("MANIM_FORM_UNSUPPORTED", f"{self.playing.file.name!r}: {why}", *clip.site[:2])

    def _no_clips(self, what: str, node, since: int = -1) -> None:
        for start, _, c in self._clips(node):
            if start >= since:
                self._refuse(c, f"it shows the second that a value says, so it has no {what} of its own: change the value")

    def _speed(self, when: _When):
        """At an instant: a number where the instant is one."""
        pace = self.playing.pace
        if self.speed is None:
            return self.playing.speed * pace
        got = self.moments.property(self.speed, "value", 0, when)
        if when.flicks is None:
            return got * pace
        if self._is_number(got):
            return float(got) * pace
        self._refuse(self._clips(self.speed)[0][2], "its speed follows a value; what follows a value is time=, the second it shows")

    def _held(self, place):
        """A place as one that is shown: round and round, or inside the stretch."""
        p = self.playing
        if p.loop:  # a round begins on its frame however the time was rounded
            place = X.mod(place + 1e-9, p.length)
        return X.minimum(X.maximum(place, 0.0), p.last)

    def _kept(self, place: float) -> float:
        return place if self.playing.loop else min(max(place, 0.0), self.playing.length)

    def _place(self, at: float | None):
        """The seconds into the stretch as an expression of the scene's time, from `at` on, or from the end that its speed leaves."""
        p, now = self.playing, X.time()
        fast, goes = self._clips(self.speed), self._clips(self.second)
        if self.handle is not None and "_end_asked" in vars(self.handle) and (fast or goes):
            c = (fast or goes)[0][2]
            file, line = self.handle._end_asked[:2]
            self._refuse(c, f"it is played at another speed or from another second here, and its .end is asked for at {file}:{line}, which "
                         "counts at the speed it was made with: say the moment by the animation that should end it")
        ends = sorted({t for start, end, _ in (*fast, *goes) for t in (start, end) if t > self.begins} | {self.begins})
        place = at
        if place is None:
            place = p.length if self._speed(self._when(self.begins)) < 0 else 0.0
        pieces, k = [], 0
        while k < len(ends):
            a, b = ends[k], ends[k + 1] if k + 1 < len(ends) else None
            going = next((c for start, end, c in goes if start <= a and (end > a or start == end == a)), None)
            s = _seconds(a)
            if going is not None:
                start, end = self.moments._span(going)
                target = self._target(going)
                if isinstance(target, X.Expr):  # by a value from here on
                    self._no_clips("speed", self.speed, start)
                    then = self._held(target - p.first)
                    if end > start:
                        q = X.minimum(X.maximum((now - s) / _seconds(end - start), 0.0), 1.0)
                        r = self._rate(going, q)
                        then = self._held(place) + (then - self._held(place)) * r
                    pieces.append((a, then))
                    if any(c is not going and first >= end for first, _, c in goes):
                        self._refuse(next(c for first, _, c in goes if c is not going and first >= end),
                                     "it shows the second that a value says since an earlier line: change the value")
                    break
                to = min(max(target - p.first, 0.0), p.length)
                if end == start:
                    place = to
                    goes = [g for g in goes if g[2] is not going]
                    continue  # and plays on from there
                pieces.append((a, self._held(self._kept(place) + (to - place) * self._rate(going, (now - s) / _seconds(end - start)))))
                place, k = to, k + 1
                continue
            v0, v1 = self._speed(self._when(a)), None if b is None else self._speed(self._when(b, "left"))
            moving = any(start < (b or a + 1) and end > a and end > start for start, end, _ in fast)
            if not moving:
                line = place + v0 * (now - s)
                pieces.append((a, self._held(line)))
                if v0 == p.pace == 1.0:
                    self.pieces.append((a, b, place))
                if b is None:
                    break
                place, k = self._kept(place + v0 * _seconds(b - a)), k + 1
                continue
            turn = None if p.loop or v0 * v1 >= 0 else self._turns(a, b, v0)
            if turn is not None and a < turn < b:
                ends.insert(k + 1, turn)
                b = turn
            length = _seconds(b - a)
            run = length * sum(w * self._speed(self._when(a + round((b - a) * x))) for x, w in _NODES)
            t = X.minimum(now, _seconds(b)) - s
            pieces.append((a, self._held(place + t * sum(w * self._speed(_When(s + t * x)) for x, w in _NODES))))
            place, k = self._kept(place + run), k + 1
        out = pieces[0][1]
        for a, e in pieces[1:]:
            out = X.where(now >= _seconds(a) - 1e-9, e, out)
        return out

    def _when(self, flicks: int, side: str = "now") -> _When:
        return _When(_seconds(flicks), flicks, side)

    def _target(self, clip):
        start, end = self.moments._span(clip)
        value = X.lift(clip.expr[0] if clip.kind != "tween" else clip.end[0])
        if clip.kind == "progress":
            value = self.moments.at(value, self._when(end), {0: 1.0}, clip)
        elif clip.kind == "tween":
            got = self.moments.at(value, self._when(end), None, clip)
            value = got if not isinstance(got, X.Expr) or self._is_number(got) else value
        return float(value) if self._is_number(value) else value

    @staticmethod
    def _is_number(e) -> bool:
        return not isinstance(e, X.Expr) or all(leaf.op == X.Op.Const for leaf in X.leaves(e))

    def _rate(self, clip, p):
        if clip.kind != "tween":
            self._refuse(clip, "an animation of this kind does not take it to a second: use video.animate.set(time=...)")
        return p if clip.rate is None else self.moments.at(X.lift(clip.rate), _When(X.time()), {0: p}, clip)

    def _turns(self, a: int, b: int, before: float) -> int:
        """Where the speed changes its sign."""
        low, high = a, b
        while high - low > FLICKS_PER_SECOND // 100_000:
            mid = (low + high) // 2
            if self._speed(self._when(mid)) * before > 0:
                low = mid
            else:
                high = mid
        return high
