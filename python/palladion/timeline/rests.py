"""What goes on after its animation has ended: a hand that still comes to rest, a back that has gone past its pose.

An act is as long as its last pose says, and what still moves then goes on under whatever comes next (`Change.goes_on`). It belongs to the one
value it moves and **lasts until the next thing that writes that value**. What is set at once, a chain, an act that begins with a pose of it end it
there, from where it has come to by then. An act that goes from wherever the value is (`Change.takes`) takes it over, place and speed, and lets it
die away by its own first pose.

So it is clips of the value itself after the animation's, as long as it needs or until the next writer. Nothing is added to what another writes, and
such a value is read, late too, as any other. It goes at the pace of what the animation was played in, half as fast in a group that takes twice as long.

**What another animation takes once, as it starts, is where it will rest**: something sent to a hand goes to where the hand comes, and not to where it was
passing. The value taken at a frame is the end of the clip before it, whatever begins there (package.fbs `Read.captured`), so a new clip begins wherever an
animation does, and each ends at the rest, on a frame that it doesn't show.

Who writes a value next is known when every other clip is written, so these changes wait for the end of `Compiler.emit_leaves`. One that begins
while the animation still plays takes the value over there (`takeover`), and nothing is left of it."""

from __future__ import annotations

import math
from bisect import bisect_left, bisect_right
from dataclasses import replace
from typing import Callable, NamedTuple

from palladion.core import timing as T


class GoesOn(NamedTuple):
    """How a change goes on past its animation's end: its value at a progress from 0 to `until`, which is 1 at the end, and at `until` it rests. After
    the end nothing is left of where it began, and `value` is asked with None for the current value. Where it rests is the change's `finish`."""

    value: Callable
    until: float

    def on(self, progress: Callable, until: float) -> GoesOn:
        """The same on another clock, whose progress `progress` takes to its own; on that it rests from `until` on."""
        return GoesOn(lambda p, cur: self.value(progress(p), cur), max(until, 1.0))


class _Left(NamedTuple):
    """What an animation left on its way: how it goes on, on what it rests, its last frame, how many frames a whole progress of it is, and for how many
    it goes on."""

    on: GoesOn
    rests: tuple
    end: int
    long: float
    goes: int


def write(compiler, waiting: list) -> None:
    """The clips of the changes that go on or take over what does, `(animation, change, interval)`, and after each the rest of its way."""
    values: dict[tuple, list] = {}
    for w in waiting:
        values.setdefault((id(w[1].node), w[1].prop), []).append(w)
    stands = begins = None
    for key, them in values.items():
        if all(c.goes_on is None or c.goes_on.until <= 1 for _, c, _ in them):  # each has come to rest at its end
            for item, c, interval in them:
                _clip(compiler, item, c, interval)
            continue
        if stands is None:
            stands, begins = _stands(compiler), _begins(compiler)
        node, prop = them[0][1].node, them[0][1].prop
        others = {_frames(compiler, clip.interval)[0] for clip in node.clips(prop) if not clip.additive}
        stood, left = stands.get(key, {}), None
        writes = sorted({*others, *stood})
        them = sorted(((*_frames(compiler, interval), item, c, interval) for item, c, interval in them), key=lambda w: w[:2])
        for (start, end, item, c, interval), then in zip(them, [*them[1:], None], strict=True):
            if left is not None:
                c = _taking(c, left, start, end)
            left = None
            if c.goes_on is None or c.goes_on.until <= 1:
                _clip(compiler, item, c, interval)
                continue
            long = float(end - start) or T.to_flicks(item.run_time) / int(compiler.core.frame) or 1.0  # of one shorter than a frame, its own length
            now = _Left(c.goes_on, tuple(c.finish(None)), end, long, max(math.ceil((c.goes_on.until - 1.0) * long - 1e-6), 1))
            until = min((*writes[(k := bisect_left(writes, end)):k + 1], *(then[:1] if then is not None and then[0] >= end else ())), default=math.inf)
            n = min(now.goes, until - end)
            taken = n < now.goes and then is not None and then[0] == until and until not in others and then[3].takes
            moving = n < now.goes and not taken  # what ends it begins where it has come to
            clip = _clip(compiler, item, replace(c, finish=None) if moving and not n else c, interval)
            if clip is None or clip.release:  # the value follows something, and goes back to it
                continue
            cuts = [0, *(at - end for at in begins[bisect_right(begins, end):bisect_left(begins, end + n)]), n] if n else []
            for a, b in zip(cuts, cuts[1:]):
                _rest(compiler, item, c, interval, now, a, b, moving and b == n)
            if n < now.goes and until in stood and until not in others and not taken:
                _after(compiler, item, c, interval, n, 1, lambda p, *cur, at=stood[until]: at, stood[until])
            left = now if taken else None


def _clip(compiler, item, c, interval):
    compiler.current = item
    return compiler.change(c, interval, known=True)


def _taking(c, left: _Left, start: int, end: int):
    """A change that goes from where the value is going: what it takes for the current value moves on as what was before it would have."""
    def with_it(value):
        def at(p, cur):
            if cur is None:
                return value(p, None)
            goes = left.on.value(1.0 + (start - left.end) / left.long + p * ((end - start) / left.long), None)
            return value(p, tuple(x + (g - r) for x, g, r in zip(cur, goes, left.rests, strict=True)))

        return at

    return replace(c, value=with_it(c.value), goes_on=c.goes_on and GoesOn(with_it(c.goes_on.value), c.goes_on.until))


def _rest(compiler, item, c, interval, left: _Left, a: int, b: int, moving: bool) -> None:
    """The clip of what is left from the frame `a` after `interval` to `b`, `moving` still where it ends."""
    from .compile import _select_end

    def fn(p, *cur):
        out = left.on.value(1.0 + (a + p * (b - a)) / left.long, None)
        return out if moving else tuple(_select_end(p, end, v) for end, v in zip(left.rests, out, strict=True))

    _after(compiler, item, c, interval, a, b - a, fn, left.rests)


def _after(compiler, item, c, interval, since: int, n: int, fn, ends: tuple) -> None:
    """A clip of the change's value over `n` frames, `since` frames after `interval`."""
    core, start = compiler.core, _frames(compiler, interval)[1] + since
    beat = core.beat(T.Flicks(n * int(core.frame)), label="comes to rest", site=item.site)
    wait = T.Flicks(since * int(core.frame))
    core.constrain(interval.end, beat.start, lo=wait, hi=wait, label="comes to rest", site=item.site)
    compiler.__dict__.setdefault("_span_frames", {})[id(beat)] = start, start + n
    clip = compiler._exprs(c.node.progress(c.prop, fn, during=beat, site=item.site))
    compiler.properties.goes_on_with(c.node, c.prop, clip, compiler._clip_written(c.node, c.prop, c.by, lambda cur: ends))


def _begins(compiler) -> list[int]:
    """The frames at which an animation begins, and may take what it finds, the first one first."""
    if compiler._frames(need=False) is None:
        return []
    intervals = [iv for _, iv in (*compiler.leaves, *compiler.member_clips)] + [w[-1] for w in compiler.remapped]
    return sorted({_frames(compiler, iv)[0] for iv in intervals})


def _stands(compiler) -> dict:
    """The values that acts have stand as they are from their first frame, `{(the node's id, property): {frame: value}}`."""
    out: dict = {}
    for item in compiler.items:
        said = getattr(item, "_stands_at_once", None)
        interval = said and compiler._timed(item)
        for node, prop, value in said() if interval is not None else ():
            out.setdefault((id(node), prop), {})[_frames(compiler, interval)[0]] = value
    return out


def _frames(compiler, interval) -> tuple[int, int]:
    got = compiler._frames(need=False)
    if got is None:  # no solver: what the tree says of the animation
        of = compiler.item_of.get(id(interval), interval)
        return compiler.solved_frame(of, "start"), compiler.solved_frame(of, "end")
    if (span := compiler._interval_frames(interval, got)) is None:  # made since that was read
        made = compiler.core.intervals()
        kept = compiler.__dict__.get("_made_since", (0, {}))
        if kept[0] != len(made):
            kept = compiler.__dict__["_made_since"] = len(made), {id(v): i for i, v in enumerate(made)}
        span = compiler.table_frames().intervals[kept[1][id(interval)]]
    return span[0], span[1]


__all__ = ["GoesOn", "write"]
