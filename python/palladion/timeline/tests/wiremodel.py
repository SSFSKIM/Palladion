"""A reading of an emitted wire for the timeline's tests: its nodes, intervals and tracks,
and the value of a clip's expression (ExprIR's value rules on numbers), so a test checks
what the compile wrote, not what it meant to write.

`Model.value(node, prop, frame)` evaluates one property's absolute layer at a frame the
way AD7 states it, from solved spans the test gives (whole frames): a clip covers
[start, end); before every clip the base holds; after a clip its end value holds; a clip's
current value is the latest writer that ends at or before its start, else the base; a
captured read is taken at the clip's start, a live one at the frame (in a held end value,
at the clip's end), from a callback the test gives: `reads(frame, node, channel,
property, component, captured, left=)`, `left` asking for the left limit there. It models the
engine for these tests only and is checked against `pld-ir` where the engine evaluates
the clip (`test_timeline_engine`).
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

from palladion.ir import container
from palladion.ir import schema_fb as fb

FLICKS = 705_600_000
Op = fb.ExprOp
NONE = 0xFFFFFFFF


@dataclass
class Clip:
    interval: int
    kind: str  # "tween" | "progress" | "spring" | "warp" | "expr"
    outputs: tuple = ()  # progress, warp, expr: the value's outputs (a warp's of (p, x, y))
    start: tuple | None = None  # tween: outputs or constants, None for FromCurrent
    end: tuple | None = None
    rate: int = NONE
    release: bool = False  # a released clip holds nothing from its end, and is no predecessor


class Model:
    def __init__(self, wire: bytes):
        pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
        comp = pkg.Composition()
        self.pkg, self.comp = pkg, comp
        self.keys = [_s(comp.Nodes(i).Key()) for i in range(comp.NodesLength())]
        self.types = [_s(comp.Nodes(i).TypeName()) for i in range(comp.NodesLength())]
        self.parents = [comp.Nodes(i).Parent() for i in range(comp.NodesLength())]
        self.base: dict[tuple[int, int], tuple] = {}
        for i in range(comp.NodesLength()):
            n = comp.Nodes(i)
            for j in range(n.PropertiesLength()):
                p = n.Properties(j)
                self.base[(i, p.Id())] = self._value(p.ValueType(), p.Value())
        t = comp.Timing()
        self.labels = [_s(t.Intervals(i).Label()) for i in range(t.IntervalsLength())]
        self.tracks: dict[tuple[int, int], list[Clip]] = {}
        for i in range(comp.TracksLength()):
            tr = comp.Tracks(i)
            clips = []
            for j in range(tr.ClipsLength()):
                clips.append(self._clip(tr.Clips(j)))
            self.tracks[(tr.Node(), tr.Property())] = clips
        g = comp.Expr()
        self.expr = [g.Nodes(i) for i in range(g.NodesLength())]
        self.reads = [comp.Reads(i) for i in range(comp.ReadsLength())]

    def node(self, key: str) -> int:
        return self.keys.index(key)

    def _value(self, vt, table):
        if vt == fb.Value.Constant:
            c = fb.Constant()
            c.Init(table.Bytes, table.Pos)
            return tuple(float(c.Values(k)) for k in range(c.ValuesLength()))
        if vt == fb.Value.ExprRef:
            r = fb.ExprRef()
            r.Init(table.Bytes, table.Pos)
            return tuple(("expr", int(r.Outputs(k))) for k in range(r.OutputsLength()))
        return None  # FromCurrent

    def _clip(self, c) -> Clip:
        clip = self._content(c)
        clip.release = bool(getattr(c, "Release", lambda: False)())  # V1's Clip.release, where the schema has it
        return clip

    def _content(self, c) -> Clip:
        ct, content = c.ContentType(), c.Content()
        if ct == fb.ClipContent.Tween:
            tw = fb.Tween()
            tw.Init(content.Bytes, content.Pos)
            return Clip(c.Interval(), "tween", start=self._value(tw.FromType(), tw.From()),
                        end=self._value(tw.ToType(), tw.To()), rate=tw.Rate())
        if ct == fb.ClipContent.ProgressClip:
            pc = fb.ProgressClip()
            pc.Init(content.Bytes, content.Pos)
            v = pc.Value()
            return Clip(c.Interval(), "progress", outputs=tuple(int(v.Outputs(k)) for k in range(v.OutputsLength())))
        if ct == fb.ClipContent.WarpClip:  # its map's outputs, of (p, x, y)
            wc = fb.WarpClip()
            wc.Init(content.Bytes, content.Pos)
            m = wc.Map()
            return Clip(c.Interval(), "warp", outputs=tuple(int(m.Outputs(k)) for k in range(m.OutputsLength())))
        if ct == fb.ClipContent.Spring:
            return Clip(c.Interval(), "spring")
        return Clip(c.Interval(), "expr")

    def clips(self, node: int, prop: int) -> list[Clip]:
        return self.tracks.get((node, prop), [])

    # -- ExprIR on numbers ---------------------------------------------------------------
    def eval(self, out: int, params=(), reads=None) -> float:
        memo: dict[int, float] = {}

        def v(i: int) -> float:
            if i in memo:
                return memo[i]
            n = self.expr[i]
            op = n.Op()
            if op == Op.Const:
                r = n.Value()
            elif op == Op.Param:
                r = params[n.Index()]
            elif op == Op.Read:
                if reads is None:
                    raise ValueError("this expression reads a node: give `reads`")
                rd = self.reads[n.Index()]
                r = reads(rd.Node(), rd.Channel(), rd.Property(), rd.Component(), rd.Captured())
            elif op == Op.Select:
                r = v(n.B()) if v(n.A()) != 0 else v(n.C())
            else:
                a = v(n.A()) if n.A() != NONE else None
                b = v(n.B()) if n.B() != NONE else None
                r = _OPS[op](a, b)
            memo[i] = float(r)
            return memo[i]

        return v(out)

    # -- the absolute layer, frame by frame (AD7, as these tests need it) ----------------
    def value(self, node: int, prop: int, frame: int, spans, unset=None, reads=None, left: bool = False) -> tuple:
        """`prop` of `node` at `frame`, `spans[i]` the solved (start, end) of interval i;
        `left`, its left limit there (what a clip starting at `frame` captures: nothing
        that starts there applied)."""
        clips = sorted(self.clips(node, prop), key=lambda c: spans[c.interval])
        base = self.base.get((node, prop), unset)
        if base is not None and any(isinstance(x, tuple) for x in base):  # live reads, at this instant
            base = tuple(self._num(x, (lambda *a: reads(frame, *a, left=left)) if reads else None) for x in base)
        cur = base
        for c in clips:
            s, e = spans[c.interval]
            if frame < s or (left and frame == s and e > s):
                break
            if e == s:
                p = 1.0
            else:
                p = min((frame - s) / (e - s), 1.0)
            if c.release and frame >= e:
                continue  # gone at its end: the property takes what it would without it
            if frame > s and base is not None and base != self.base.get((node, prop), unset):
                # a value that follows live reads: what the clip starts from is its value at
                # the clip's start (its left limit), not at this frame
                cur = self.value(node, prop, s, spans, unset=unset, reads=reads, left=True)
            cur = self.clip_value(c, p, cur, _reads_of(reads, s, frame if frame < e else e, frame >= e))
            if frame < e:
                return cur
        return cur

    def clip_value(self, c: Clip, p: float, cur: tuple, reads=None) -> tuple:
        if c.kind == "progress":
            return tuple(self.eval(o, (p, *cur), reads) for o in c.outputs)
        if c.kind == "tween":
            start = cur if c.start is None else tuple(self._num(x, reads) for x in c.start)
            end = tuple(self._num(x, reads) for x in c.end)
            r = p if c.rate == NONE else self.eval(c.rate, (p,), reads)
            return tuple(a + (b - a) * r for a, b in zip(start, end, strict=True))
        raise ValueError(f"a {c.kind} clip is not modelled here")

    def _num(self, x, reads):
        return self.eval(x[1], (), reads) if isinstance(x, tuple) else x


def _reads_of(reads, start, at, ended: bool):
    """The reads of a clip's expression: a captured one at the clip's start (its left
    limit), a live one at `at` (the frame, or the clip's end for its held end value,
    taken in the end instant's left limit)."""
    if reads is None:
        return None

    def read(node, channel, prop, comp, captured):
        if captured:
            return reads(start, node, channel, prop, comp, captured, left=True)
        return reads(at, node, channel, prop, comp, captured, left=ended)

    return read


def _s(b) -> str | None:
    return None if b is None else b.decode()


def _min(a, b):
    if math.isnan(a) or math.isnan(b):
        return a if math.isnan(a) else b
    return a if a < b or (a == b and math.copysign(1, a) < 0) else b


def _max(a, b):
    if math.isnan(a) or math.isnan(b):
        return a if math.isnan(a) else b
    return a if a > b or (a == b and math.copysign(1, a) > 0) else b


_OPS = {
    Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b,
    Op.Div: lambda a, b: np.true_divide(a, b), Op.Neg: lambda a, b: -a, Op.Pow: lambda a, b: math.pow(a, b),
    Op.Sin: lambda a, b: math.sin(a), Op.Cos: lambda a, b: math.cos(a), Op.Tan: lambda a, b: math.tan(a),
    Op.Atan2: lambda a, b: math.atan2(a, b), Op.Exp: lambda a, b: math.exp(a), Op.Log: lambda a, b: math.log(a),
    Op.Sqrt: lambda a, b: math.sqrt(a), Op.Abs: lambda a, b: abs(a), Op.Floor: lambda a, b: math.floor(a),
    Op.Ceil: lambda a, b: math.ceil(a), Op.Min: _min, Op.Max: _max,
    Op.Lt: lambda a, b: float(a < b), Op.Le: lambda a, b: float(a <= b), Op.Eq: lambda a, b: float(a == b),
    Op.Not: lambda a, b: float(a == 0), Op.And: lambda a, b: float(a != 0 and b != 0),
    Op.Or: lambda a, b: float(a != 0 or b != 0),
}


# -- laid out without the engine ----------------------------------------------------------
class Unsolved(Exception):
    """The wire's timing holds what `solve` does not lay out (a constraint on an interval of
    the tree that its layout does not already meet)."""


def solve(model: Model, fps: int) -> dict[int, tuple[int, int]]:
    """Each interval's (start, end) in whole frames: the root from 0, a Sequential group's
    children back to back, a Parallel group's together, a group ending at its named child's
    end (a Sequential's last; a Parallel's child with the latest preferred end, the first
    such); a leaf's length the frame multiple in [min, max] nearest its preferred (the
    shorter on a tie); an interval outside the tree placed by its constraints at the
    earliest they allow. A constraint the tree's layout does not already meet is `Unsolved`."""
    t = model.comp.Timing()
    frame = FLICKS / fps
    ivs = [t.Intervals(i) for i in range(t.IntervalsLength())]

    def length(i: int) -> int:
        iv = ivs[i]
        if iv.Group() == fb.IntervalGroup.Leaf:
            lo, hi = math.ceil(iv.Min() / frame - 1e-9), math.floor(iv.Max() / frame + 1e-9)
            pref = iv.Preferred() / frame
            k = math.floor(pref + 1e-9)
            cands = [c for c in (k, k + 1) if lo <= c <= hi] or [min(max(round(pref), lo), hi)]
            return min(cands, key=lambda c: (abs(c - pref), c))
        kids = [iv.Children(j) for j in range(iv.ChildrenLength())]
        if iv.Group() == fb.IntervalGroup.Sequential:
            return sum(length(c) for c in kids)
        return length(named(i)) if kids else 0

    def preferred_end(i: int) -> float:
        iv = ivs[i]
        kids = [iv.Children(j) for j in range(iv.ChildrenLength())]
        if iv.Group() == fb.IntervalGroup.Leaf or not kids:
            return iv.Preferred()
        if iv.Group() == fb.IntervalGroup.Sequential:
            return sum(preferred_end(c) for c in kids)
        return max(preferred_end(c) for c in kids)

    def named(i: int) -> int:
        kids = [ivs[i].Children(j) for j in range(ivs[i].ChildrenLength())]
        best = max(preferred_end(c) for c in kids)
        return next(c for c in kids if preferred_end(c) == best)

    spans: dict[int, tuple[int, int]] = {}

    def lay(i: int, start: int) -> None:
        n = length(i)
        spans[i] = (start, start + n)
        iv = ivs[i]
        at = start
        for j in range(iv.ChildrenLength()):
            c = iv.Children(j)
            lay(c, at)
            if iv.Group() == fb.IntervalGroup.Sequential:
                at = spans[c][1]

    lay(t.Root(), 0)
    cons = [t.Constraints(i) for i in range(t.ConstraintsLength())]
    pending = list(cons)
    while pending:
        rest = []
        for c in pending:
            a, b = c.A(), c.B()
            if {a.Kind(), b.Kind()} - {fb.TimeAnchorKind.IntervalStart, fb.TimeAnchorKind.IntervalEnd}:
                raise Unsolved("a constraint on a cue or the scene's start")
            if a.Index() not in spans:
                rest.append(c)
                continue
            ta = spans[a.Index()][0 if a.Kind() == fb.TimeAnchorKind.IntervalStart else 1]
            lo, hi = c.Lo() / frame, c.Hi() / frame
            if b.Index() in spans:
                tb = spans[b.Index()][0 if b.Kind() == fb.TimeAnchorKind.IntervalStart else 1]
                if not (lo - 1e-6 <= tb - ta <= hi + 1e-6):
                    raise Unsolved(f"constraint {c.Label()!r} not met by the tree's layout")
                continue
            n = length(b.Index())
            tb = ta + math.ceil(lo - 1e-9)
            spans[b.Index()] = (tb, tb + n) if b.Kind() == fb.TimeAnchorKind.IntervalStart else (tb - n, tb)
        if len(rest) == len(pending):
            raise Unsolved("constraints between intervals outside the tree only")
        pending = rest
    return spans


@dataclass
class Read:
    """A wire laid out (`solve`) and read at frames."""

    model: Model
    spans: dict
    _memo: dict = field(default_factory=dict)

    def prop(self, node: int, prop: int, frame: int, left: bool = False) -> tuple:
        key = (node, prop, frame, left)
        if key not in self._memo:
            from palladion.core.nodes import UNSET

            self._memo[key] = self.model.value(node, prop, frame, self.spans, unset=UNSET.get(prop),
                                               reads=self._reads, left=left)
        return self._memo[key]

    def _reads(self, frame, node, channel, prop, comp, captured, left=False):
        if channel != fb.ReadChannel.Property:
            raise Unsolved("a read of a channel other than a property")
        return self.prop(node, prop, frame, left=left)[comp]

    def drawn(self, frame: int) -> list:
        """The keys of the root's children drawn at `frame`, in paint order."""
        m = self.model
        top = [i for i in range(m.comp.NodesLength()) if m.parents[i] == 0]
        on = [i for i in top if self.prop(i, fb.PropertyId.Visible, frame)[0] > 0.5]
        # the engine's order: z_index, then paint_rank, stably over the root's order
        on.sort(key=lambda i: (self.prop(i, fb.PropertyId.ZIndex, frame)[0], self.prop(i, fb.PropertyId.PaintRank, frame)[0]))
        return [m.keys[i] for i in on]

    def end(self) -> int:
        return self.spans[self.model.comp.Timing().Root()][1]

    def starts(self) -> list:
        """The start frame of each child of the root interval, in order."""
        t = self.model.comp.Timing()
        r = t.Intervals(t.Root())
        return [self.spans[r.Children(j)][0] for j in range(r.ChildrenLength())]
