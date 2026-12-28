"""A node's clips by the frames they lie on, for a compile that asks many times what a property holds at one of them."""

from __future__ import annotations

_WIDTH, _FEW, _LONG = 32, 24, 16  # the frames of a row; a node with fewer clips is read whole; a clip over more rows is in all


class _Rows:
    def __init__(self, clips: list):
        self.clips, self.n, self.last = clips, 0, None
        self.of: dict = {}  # property -> (row -> the places of its clips, the places of those that every row has)

    def holds(self, clips: list) -> bool:
        """Whether what was read of `clips` is there as it was: they are added to in place, and otherwise made anew."""
        return self.clips is clips and len(clips) >= self.n and (not self.n or clips[self.n - 1] is self.last)

    def read(self, frames) -> None:
        for k in range(self.n, len(self.clips)):
            self.last = clip = self.clips[k]
            rows, every = self.of.setdefault(clip.prop, ({}, []))
            its = frames(clip.interval)
            if its is None or its[1] // _WIDTH - its[0] // _WIDTH > _LONG:
                every.append(k)
            else:
                for row in range(its[0] // _WIDTH, its[1] // _WIDTH + 1):
                    rows.setdefault(row, []).append(k)
        self.n = len(self.clips)


class ClipsByFrame:
    def __init__(self, frames):
        """`frames(interval)`: its first and last frame, which stay as they are, or None where they are not known."""
        self.frames = frames
        self._of: dict[int, _Rows] = {}  # node id -> its clips

    def about(self, node, prop: str, first: int, last: int):
        """The clips on `node.prop` in the order they were written, without most of those that are known to touch no frame from
        `first` to `last`."""
        clips = node._clips
        if len(clips) < _FEW:
            return node.clips(prop)
        rows = self._of.get(id(node))
        if rows is None or not rows.holds(clips):
            rows = self._of[id(node)] = _Rows(clips)
        if rows.n < len(clips):
            rows.read(self.frames)
        if (its := rows.of.get(node._prop(prop))) is None:
            return ()
        lo, hi = first // _WIDTH, last // _WIDTH
        got = {k for row in (its[0] if hi - lo > len(its[0]) else range(lo, hi + 1)) for k in its[0].get(row, ())}
        return tuple(clips[k] for k in sorted(got.union(its[1])))
