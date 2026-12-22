"""What Python can tell of a scene at one frame, once the compile has written its clips.

`Instants(...).number(expression, frame)` is the value the engine will give the
expression there: reads of properties (a tracker's value, a shift), of world transforms and
of boxes of plain paths, under tweens and progress clips. Anything else raises `Unknown`:
text whose outline the build makes, springs, steps, additive clips, a place a layout
container or `avoid` chooses. A caller that gets `Unknown` has no answer, never a guess.

It serves checks made at the compile, on a few frames. The engine evaluates the film.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp as Op

_TRANSFORM = "translation", "rotation", "angle", "scale"


class Unknown(Exception):
    """Python cannot tell this value."""


class Instants:
    def __init__(self, frames_of, fps: float, replaced=lambda read: False):
        """`frames_of(interval)` gives an interval's first and last frame, or None;
        `replaced(read)` says whether a morph draws something else in place of what a box reads."""
        self._frames_of, self._fps, self._replaced = frames_of, fps, replaced
        self._values: dict = {}
        self._spans: dict = {}
        self._at: dict = {}
        self.cuts: set[int] = set()  # the ends of every clip met so far
        self.timed = False  # whether a value met so far reads the time itself

    def number(self, value, frame) -> float:
        if not isinstance(value, Expr):
            return float(value)
        with np.errstate(all="ignore"):
            v = float(self._values_at(frame).value(value, None))
        if not math.isfinite(v):
            raise Unknown
        return v

    def _values_at(self, frame) -> _Values:
        if frame not in self._at:
            self._at[frame] = _Values(self, frame)
        return self._at[frame]

    # -- properties and their clips ----------------------------------------------------
    def _entries(self, node, prop: str) -> list:
        """(first frame, last frame, index, clip) of each clip on the property."""
        key = id(node), prop
        if key not in self._spans:
            out = []
            for i, c in enumerate(node.clips(prop)):
                span = self._frames_of(c.interval)
                if span is None or c.additive or c.kind not in ("tween", "expr", "progress"):
                    raise Unknown
                out.append((*span, i, c))
                self.cuts.update(span)
            self._spans[key] = out
        return self._spans[key]

    def prop(self, node, prop: str, frame, before=None) -> tuple:
        """The property's components at `frame`; with `before`, a clip's entry, what that
        clip starts from."""
        key = id(node), prop, frame, None if before is None else before[2]
        if key in self._values:
            if self._values[key] is None:  # it reads itself
                raise Unknown
            return self._values[key]
        self._values[key] = None
        clips = self._entries(node, prop)
        if before is not None:
            clips = [c for c in clips if (c[0], c[2]) < (before[0], before[2])]
        running = [c for c in clips if c[0] <= frame < c[1]]
        ended = [c for c in clips if c[1] <= frame and not c[3].release]
        if running:
            got = self._clip(node, prop, max(running, key=lambda c: (c[0], c[2])), frame)
        elif ended:
            got = self._clip(node, prop, max(ended, key=lambda c: (c[1], c[0], c[2])), frame)
        else:
            base = node.base(prop)
            got = tuple(self.number(v, frame) for v in (base if isinstance(base, tuple) else (base,)))
        self._values[key] = got
        return got

    def _clip(self, node, prop: str, entry, frame) -> tuple:
        first, last, _, clip = entry
        p = 1. if frame >= last else (frame - first) / (last - first)
        seconds = (min(frame, last) - first) / self._fps
        # Only a clip that uses the value it starts from asks for it.
        params = _Params(p, lambda: self.prop(node, prop, first, before=entry), seconds)
        at = _Values(self, frame, params, first, node, prop, entry)
        if clip.kind != "tween":
            return tuple(float(at.value(e, None)) for e in clip.expr)
        a, b = (params.current() if isinstance(v, N.FromCurrent) else
                tuple(float(at.value(X.lift(c), None)) for c in v) for v in (clip.start, clip.end))
        if prop == "rotation" and a != b:  # the engine takes the shorter arc
            raise Unknown
        u = p if clip.rate is None else float(at.value(clip.rate, None))
        return tuple(x + (y - x) * u for x, y in zip(a, b, strict=True))

    # -- places ------------------------------------------------------------------------
    def world(self, node, frame, within=None) -> tuple:
        from palladion.animation.running import IDENTITY, local_transform, multiply, unit_quaternion

        m = IDENTITY
        while node is not None and node is not within:
            if node.avoid is not None or isinstance(node.parent, (N.Flex, N.Grid)):
                raise Unknown
            t, q, a, s = (self.prop(node, p, frame) for p in _TRANSFORM)
            m = multiply(local_transform(t, unit_quaternion(q), a[0], s), m)
            node = node.parent
        return m

    def box(self, node, anchors: bool, frame, within=None) -> tuple:
        from palladion.animation.running import _anchor_indices

        found, stack = [], [node]
        while stack:
            n = stack.pop()
            stack.extend(n.children)
            if not isinstance(n, (N._Shape, N.Surface)):
                continue
            if not isinstance(n, (N.Path, N.ExprPath)) or \
                    any(c.prop.name in ("geometry", "trim_start", "trim_end", "dash_offset") for c in n.clips()):
                raise Unknown
            m = self.world(n, frame, within)
            for k in _anchor_indices(n.verbs) if anchors else range(len(n.points) // 2):
                x, y = (self.number(v, frame) for v in n.points[2 * k:2 * k + 2])
                found.append([m[i] * x + m[4 + i] * y + m[12 + i] for i in range(3)])
        if not found:
            raise Unknown
        return (*map(min, zip(*found)), *map(max, zip(*found)))


class _Params:
    """A clip's own variables: its progress, the value it starts from, the seconds since."""

    def __init__(self, p, current, seconds):
        self.p, self._current, self._seconds = p, current, seconds

    def current(self) -> tuple:
        return self._current()

    def __getitem__(self, i):
        if i == 0:
            return self.p
        current = self.current()
        return current[i - 1] if i <= len(current) else self._seconds


class _Values(X._Eval):
    def __init__(self, book: Instants, frame, params=None, start=None, node=None, prop=None, entry=None):
        super().__init__()
        self._book, self._frame, self._params, self._start = book, frame, params, start
        self._own = node, prop, entry
        self._held = []  # the memo goes by id

    def value(self, e: Expr, loop) -> np.float64:
        if e.op not in (Op.Read, Op.Time, Op.Param):
            if id(e) not in self.memo:
                self._held.append(e)
            return super().value(e, loop)
        if e.op == Op.Time:
            self._book.timed = True
            return np.float64(self._frame / self._book._fps)
        if e.op == Op.Param:
            if self._params is None:
                raise Unknown
            return np.float64(self._params[e.index])
        return np.float64(self._read(e.owner))

    def _read(self, t) -> float:
        frame, before = self._frame, None
        node, prop, entry = self._own
        if t.captured:
            if entry is None:
                raise Unknown
            frame = self._start
        if t.channel == "property":
            name = t.node.property_names()[t.property]
            if t.captured and t.node is node and name == prop:
                before = entry
            return self._book.prop(t.node, name, frame, before)[t.component]
        if t.channel == "world":
            return self._book.world(t.node, frame, t.frame)[t.component]
        if t.channel in ("anchor_box", "points_box") and not self._book._replaced(t):
            return self._book.box(t.node, t.channel == "anchor_box", frame, t.frame)[t.component]
        raise Unknown


__all__ = ["Instants", "Unknown"]
