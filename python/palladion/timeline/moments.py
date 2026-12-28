"""A value a moment ago (`expr.ago`), the time since a point of the timeline
(`expr.time(since=...)`), the time at which a layer is drawn that keeps its own
(`expr.DRAWN`) and a value through stops at moments of the script (`through_stops`), written out in the engine's own operations.

An engine expression reads the state of its own instant alone. What a property was at
another instant is known all the same once the timeline is solved: each of its clips says
its value over solved frames. So a read "at the time `T`" becomes that property's whole
history as one expression of `T`: its base, then each clip from its solved start, its
progress a function of `T`, its end held; every read in them taken at `T` in its turn, or
at the instant a clip captures or holds. `settle` does this last, on the tree the wire is
written from, and the wire's own solve is checked against the one read here
(`Compiler.check_solve`).

A place (a world transform or a box) is answered where only moves make it: the shape, the
turn and the size of the thing and of all that holds it stand still. It is then where it is
now, less its moves now, plus its moves then.

What a layer with time of its own holds (`Node.own_time`, `Node.shown_frame`) has its history
in that time, and its clips run in it. A reader outside sees at an instant what was drawn then:
the instant is carried into the layer's time before the history is asked (`_Moments.drawn_at`).

Not known in closed form, and refused by name: a stepped updater, a spring, a warp, a place
that turns or changes size or shape, one the layout gives, and a value that is given by its
own past.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from palladion import expr as X
from palladion.core import LINEAR, PLACING
from palladion.core import nodes as N
from palladion.core.tables import Table
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr.containers import expressions, mapped
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import stepping as _stepping

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
Op = X.Op
_SOON = 1e-7  # seconds: far under a frame, over the rounding of `time - seconds`
# A property whose tween the engine does not mix component by component.
_MIXED = frozenset({"rotation", "fill_color", "stroke_color", "visible", "choice", "z_index", "paint_rank"})


def point_of(since):
    """The point of the timeline `time(since=...)` counts from: an item's start, a point as it
    is, or seconds from the scene's start as a float."""
    from palladion.narration.narration import NarrationCue

    from .animation import Item, TimePoint, _seconds, told

    if isinstance(since, Item):
        since = since.start
    if isinstance(since, (TimePoint, NarrationCue)):
        told(since)
        return since
    if isinstance(since, (int, float)) and not isinstance(since, bool):
        return float(_seconds(since, "time(since=...)"))
    raise TypeError(f"time(since=...): an item of the timeline, a point of it (`action.start`, `action.end`, a cue), or "
                    f"seconds from the scene's start, not {type(since).__name__}")


def guard(value) -> None:
    """Refuses what has no value a moment ago."""
    from palladion.mobject.handle import Mobject

    if isinstance(value, Mobject):
        read = "value" if hasattr(value, "get_value") else "live.get_center()"
        raise TypeError(f"ago({type(value).__name__}, ...): a value a moment ago is of an expression or a point: write "
                        f"`ago(x.{read}, seconds)`")
    if _IN_CALL and _stepping.CALL.get() is not None:
        raise NotImplementedError("ago(...) inside a function that is run at every frame: what it reads there are the "
                                  "frame's numbers, which have no past; write the value as an expression outside it")


@dataclass(frozen=True)
class _When:
    """An instant: `time`, in seconds, an expression or a number; `flicks` where it is known.
    `side`: what counts of the clips that start at it: "now", all; "left", none; "capture",
    those of no length (`package.fbs`, `Read.captured`)."""

    time: object
    flicks: int | None = None
    side: str = "now"


def settle(compiler) -> None:
    """Writes out every `ago`, `time(since=...)`, time of a layer's own and list of stops that the scene's nodes and clips hold."""
    if not X.moments_made:
        return
    moments = _Moments(compiler)
    for node in _tree(compiler.core.root):
        moments.reader = node
        props = node.stated_properties()
        new = {name: moments.settled(v) for name, v in props.items()}
        if any(new[k] is not props[k] for k in props):
            node.replace_stated_properties(new)
        for name, v in list(vars(node).items()):  # its geometry and layout members
            if name.startswith("_") or name in ("parent", "children"):
                continue
            moments.reader = node.parent if name in _TIMES else node  # its time is worked out around it
            if (w := moments.settled(v)) is not v:
                setattr(node, name, w)
        moments.reader = node
        if isinstance(node, Table):  # an `ago` of what a row has stays, and the writer refuses it: what a row was is not known here
            node.columns = tuple(c if not c.formula else replace(c, formula=tuple(
                e if X.holds(e, X.DRAWN) or _was_a_rows(e) else moments.settled(e) for e in c.formula)) for c in node.columns)
        for clip in node.clips():
            fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
            new = moments.settled(fields, clip)
            if new is not fields:
                clip.start, clip.end, clip.rate, clip.expr, clip.spring = new


def history(compiler, value, reader):
    """`value`, as the node `reader` sees it, as an expression of the time alone, whatever it follows written out."""
    moments = _Moments(compiler)
    moments.reader = reader
    return moments.at(X.lift(value), _When(X.time()))


def _was_a_rows(e) -> bool:
    """Whether an `ago` in `e` is of a value that another column gives; how long ago it was may be one."""
    if not X.holds(e, X.AT):
        return False
    seen, stack = set(), [e]
    while stack:
        x = stack.pop()
        if id(x) not in seen:
            seen.add(id(x))
            if x.op == X.AT and X.holds(x.args[0], Op.Column):
                return True
            stack.extend(x.args)
    return False


_TIMES = "shown_frame", "own_time"


def written(compiler):
    """What writes one value of a node out as `settle` does, once every clip is written: for what is decided of a whole scene
    before the rest of it is left out (`core.lighting.WRITTEN`)."""
    moments = _Moments(compiler)

    def write(e, node):
        moments.reader = node
        return moments.at(e, None)

    return write


def _tree(root) -> list:
    out, stack = [], [root]
    while stack:
        out.append(stack.pop())
        stack.extend(out[-1].children)
    return out


class _Moments:
    KINDS = "tween", "progress", "expr"  # the clips that say their value at any instant
    MIXED = _MIXED

    def __init__(self, compiler):
        self.compiler, self.solved = compiler, None
        self.plain: dict[int, X.Expr] = {}  # expressions with no moment in them, kept so their ids stay theirs
        self.done: dict[tuple, object] = {}  # (node, property, component, instant) -> its value then
        self.asking: list = []  # the (node's id, property) being written out, one inside another
        self.clips: dict[tuple, int] = {}  # how many clips each of those has
        self.site = None  # the author's line of the `ago` being written out
        self.reader = None  # the node whose expression is being written out: its reads are at instants of its time
        self.carried: dict[tuple, tuple] = {}  # (layers with time of their own, instant) -> the instant in them, and what the key holds

    # -- the walk -------------------------------------------------------------------------
    def settled(self, v, clip=None):
        """A value a node or a clip holds, its moments written out."""
        new = {}
        for e in expressions(v, []):
            if id(e) not in self.plain and id(e) not in new:
                if X.holds(e, *X.MOMENTS):
                    new[id(e)] = self.at(e, None, clip=clip)
                else:
                    self.plain[id(e)] = e
        return mapped(v, new) if new else v

    def at(self, e, when: _When | None, params: dict | None = None, clip=None):
        """`e` as it is at `when` (None: as it stands, its moments alone written out), its
        parameters replaced by `params`; `clip`, the clip whose expression it is, at whose
        start it captures."""
        done: dict[int, X.Expr] = {}
        stack = [(e, False)]
        while stack:
            x, ready = stack.pop()
            if id(x) in done:
                continue
            if x.op == X.AT:
                site, reader = self.site, self.reader
                self.site = x.owner
                if len(x.args) == 3:  # as a layer with time of its own sees it, or what it holds, at an instant of that time
                    then = self._instant(self.at(x.args[1], when, params, clip), "now")
                    self.reader = _keeps(x.args[2])
                else:
                    then = self._then(x.args[1], when, params, clip)
                done[id(x)] = X.lift(self.at(x.args[0], then, params, clip))
                self.site, self.reader = site, reader
            elif x.op == X.DRAWN:
                done[id(x)] = X.lift(self._drawn(x, self.at(x.args[0], when, params, clip)))
            elif x.op == X.SINCE:
                done[id(x)] = X.lift(self.at(x.args[0], when, params, clip) - self._seconds_of(x.owner))
            elif x.op == X.STOPS:
                clock, *values = (self.at(a, when, params, clip) for a in x.args)
                done[id(x)] = X.lift(x.owner.written(clock, values, self._seconds_of))
            elif not x.args:
                done[id(x)] = X.lift(self._leaf(x, when, params, clip))
            elif not ready:
                stack.append((x, True))
                stack.extend((a, False) for a in x.args if id(a) not in done)
            else:
                args = tuple(done[id(a)] for a in x.args)
                same = all(a is b for a, b in zip(args, x.args, strict=True))
                done[id(x)] = x if same else X.Expr(x.op, x.type, args, x.value, x.index, x.owner)
        return done[id(e)]

    def _then(self, e, when, params, clip) -> _When:
        """The instant an `ago` names, its own time read at `when`: the scene's start where it lies before it."""
        t = self.at(e, when, params, clip)
        if not (t.has_time or t.has_param or t.has_loop):
            t = max(float(t), 0.0)
            return _When(t, round(t * FLICKS_PER_SECOND))
        return _When(X.maximum(t, 0.0))

    def _leaf(self, x, when, params, clip):
        if x.op == Op.Param and params is not None and x.index in params:
            return params[x.index]
        if when is None:
            return x
        if x.op == Op.Time:
            return when.time
        if x.op != Op.Read:
            return x
        o = x.owner
        if o.captured:
            start = self._span(clip)[0]
            when = _When(start / FLICKS_PER_SECOND, start, "capture")
        if o.channel == "property":
            return self.property(o.node, o.node.property_names()[o.property], o.component, when, clip)
        return self.place(replace(o, captured=False), when, clip)

    # -- when things play ---------------------------------------------------------------------
    def _solve(self):
        c = self.compiler
        if self.solved is None:
            if c.root_item is None:
                raise ValueError("time(since=...): this scene has no timeline, so nothing starts in it")
            self.solved = c.require_solve()
        return self.solved

    def _frames_of(self, interval) -> tuple[int, int] | None:
        return self.compiler._interval_frames(interval, self._solve())

    def _span(self, clip) -> tuple[int, int]:
        """The clip's solved start and end, in Flicks."""
        c = self.compiler
        frames = self._frames_of(clip.interval)
        if frames is None:
            raise RuntimeError(f"internal error: no solved frames for the clip of {clip.prop.name} written at "
                               f"{clip.site[0]}:{clip.site[1]}")
        return frames[0] * c.core.frame, frames[1] * c.core.frame

    def _seconds_of(self, point) -> float:
        """A point of the timeline, in seconds from the scene's start."""
        c = self.compiler
        anchor, offset = c.point(point)
        start, end = self._frames_of(anchor.target)
        return ((start if anchor.kind == 1 else end) * c.core.frame + int(offset)) / FLICKS_PER_SECOND

    # -- time of its own ------------------------------------------------------------------------
    def drawn_at(self, node, when: _When) -> _When:
        """The instant of its own time that `node` shows to the reader at `when` of the reader's (`package.fbs`,
        `Node.own_time`: the time of the innermost layer around both, carried by those further in)."""
        own = _own_times(node)
        around = _own_times(self.reader) if own else []
        while own and around and own[0] is around[0]:
            del own[0], around[0]
        if not own:
            return when
        key = (*map(id, own), when.side, when.flicks if when.flicks is not None else id(when.time))
        if key not in self.carried:
            reader, self.reader = self.reader, None
            self.carried[key] = self._carry(own, when), own, when
            self.reader = reader
        return self.carried[key][0]

    def _drawn(self, x, t):
        """The time that the `DRAWN` `x` is at `t`, a time around its layer: `t` itself where the reader is in that, whose time
        it is."""
        node = _keeps(x)
        if any(n is node for n in _own_times(self.reader)):
            return t
        e = node.own_time if x.index else node.shown_frame
        if id(x.owner.node) not in self.compiler.__dict__.get("_keepers", ()):  # the film doesn't hold it
            e = x.owner.time(x.index)
        if e is None:
            return t
        reader, when = self.reader, self._instant(t, "now")
        when = self._through(e, node.parent, when) if x.index else self._hold([], e, node.parent, when)
        self.reader = reader
        return when.time

    def _carry(self, own: list, when: _When) -> _When:
        held = max((i for i, n in enumerate(own) if n.shown_frame is not None), default=None)
        if held is not None:  # the innermost counts, at the start of the frame
            when = self._hold(own[:held], own[held].shown_frame, own[held].parent, when)
        for n in own:
            when = self._through(n.own_time, n.parent, when)
        return when

    def _hold(self, around: list, shown, by, when: _When) -> _When:
        """`when` at the start of the drawing that is shown then, as `shown`, read by the node `by`, says of a frame."""
        frame = self.compiler.core.frame
        second = frame / FLICKS_PER_SECOND  # of a frame
        k = when.flicks // frame if when.flicks is not None else X.floor(when.time / second + _SOON)
        start = _When(k * second, None if when.flicks is None else k * frame, when.side)
        for n in around:
            start = self._through(n.own_time, n.parent, start)
        self.reader = by
        k = X.floor(self.at(shown, start, {0: k}) + .5)
        return self._instant(k * second, when.side)

    def _through(self, own, by, when: _When) -> _When:
        if own is None:
            return when
        self.reader = by
        return self._instant(self.at(own, when), when.side)

    def _instant(self, t, side: str) -> _When:
        t = X.lift(t)
        if t.has_time or t.has_param or t.has_loop:
            return _When(t)
        return _When(float(t), round(float(t) * FLICKS_PER_SECOND), "left" if side == "left" else "now")

    # -- a property at an instant -----------------------------------------------------------------
    def property(self, node, name: str, k: int, when: _When, asking=None):
        """Component `k` of the property `name` of `node` as the reader sees it at `when`, `asking` (a clip) not counted."""
        when = self.drawn_at(node, when)
        key = (id(node), name, k, id(asking) if when.side == "capture" else None,
               when.side, when.flicks if when.flicks is not None else id(when.time))
        if key in self.done:
            return self.done[key][0]
        # A clip asks for what was before it, so a history met again is an earlier one's: as often as
        # the histories under way have clips, and no more.
        here = (id(node), name)
        if self.asking.count(here) > 1 + sum(self.clips[a] for a in {*self.asking}):
            self._refuse(f"{name} of {_label(node)} is given by its own past")
        self.clips.setdefault(here, len(node.clips(name)))
        self.asking.append(here)
        reader, self.reader = self.reader, node
        value = X.lift(self._history(node, name, k, when, asking))
        self.reader = reader
        if when.flicks is not None and not (value.has_time or value.has_param or value.has_loop):
            value = X.const(float(value))  # one instant of a known history: a number
        out = self.done[key] = value, when.time  # the time is kept, so its id is
        self.asking.pop()
        return out[0]

    def _history(self, node, name, k, when, asking):
        clips = []
        for c in node.clips(name):
            if c is asking and when.side == "capture":
                continue
            if c.additive or c.kind not in self.KINDS:
                self._refuse(f"{name} of {_label(node)} is moved by {_KINDS.get(c.kind, 'a change added to another')} "
                             f"(at {c.site[0]}:{c.site[1]})")
            if c.kind == "tween" and name in self.MIXED:
                self._refuse(f"{name} of {_label(node)} is not a number that changes")
            start, end = self._span(c)
            clips.append((start, end > start, end, c))
        clips.sort(key=lambda c: c[:2])
        if when.flicks is not None:  # one instant: the clip in force there
            t, inside = when.flicks, None
            for start, lasts, end, c in clips:
                if (start < t or start == t and (when.side == "now" or when.side == "capture" and not lasts)) \
                        and not (c.release and (t > end or t == end and when.side != "left")):
                    inside = c
            return self._base(node, name, k, when) if inside is None else self._value(node, inside, k, when)
        out = self._base(node, name, k, when)
        for start, _, end, c in clips:
            begun = when.time >= start / FLICKS_PER_SECOND - _SOON
            if c.release:
                begun = X.logical_and(begun, when.time < end / FLICKS_PER_SECOND - _SOON)
            out = X.where(begun, self._value(node, c, k, when), out)
        return out

    def _base(self, node, name, k, when):
        """What the property is at `when` without its clips."""
        base = node.base(name)
        return self.at(X.lift(base[k] if isinstance(base, (tuple, list)) or hasattr(base, "__getitem__") else base), when)

    def _moves(self, leaf) -> bool:
        """Whether a leaf of a clip's expression is one thing at one instant and may be another at the next."""
        return leaf.op == Op.Time or leaf.op == Op.Read and not leaf.owner.captured

    def _since(self, when, start: int, end: int) -> tuple:
        """The time from `start` to `when`, in seconds and as a share of what lies between `start` and `end` (Flicks)."""
        since = when.time - start / FLICKS_PER_SECOND
        return since, since / ((end - start) / FLICKS_PER_SECOND)

    def _value(self, node, clip, k: int, when: _When):
        """What `clip` gives component `k` at `when`, at or after its start: as it runs, and from
        its end what it held there."""
        start, end = self._span(clip)
        exprs = (clip.expr[k],) if clip.kind != "tween" else (
            clip.end[k], *(() if isinstance(clip.start, N.FromCurrent) else (clip.start[k],)))
        live = any(self._moves(leaf) for e in exprs if isinstance(e, X.Expr) for leaf in X.leaves(e))
        if when.flicks is not None:
            t = min(when.flicks, end)
            p = 1.0 if end == start else (t - start) / (end - start)
            if live and when.flicks >= end:  # held from its end; a cut reads its own instant
                when = _When(end / FLICKS_PER_SECOND, end, "left" if end > start else "now")
            return self._shape(node, clip, k, p, (t - start) / FLICKS_PER_SECOND, when)
        length = (end - start) / FLICKS_PER_SECOND
        if end == start:
            return self._shape(node, clip, k, 1.0, 0.0, _When(end / FLICKS_PER_SECOND, end) if live else when)
        since, share = self._since(when, start, end)
        if not live:
            p = X.minimum(X.maximum(share, 0.0), 1.0)
            return self._shape(node, clip, k, p, p * length, when)
        ended = _When(end / FLICKS_PER_SECOND, end, "left")
        p = X.maximum(share, 0.0)
        return X.where(since < length - _SOON, self._shape(node, clip, k, X.minimum(p, 1.0), X.maximum(since, 0.0), when),
                       self._shape(node, clip, k, 1.0, length, ended))

    def _shape(self, node, clip, k, p, elapsed, when):
        """`clip`'s value at progress `p`, its live reads at `when`."""
        def begins(i):
            start = self._span(clip)[0]
            return self.property(node, clip.prop.name, i,
                                 _When(start / FLICKS_PER_SECOND, start, "capture"), clip)

        if clip.kind == "expr":
            return self.at(clip.expr[k], when, {0: elapsed}, clip)
        if clip.kind == "progress":
            n = clip.prop.components
            read = {leaf.index for leaf in X.leaves(clip.expr[k]) if leaf.op == Op.Param}
            params = {i: begins(i - 1) for i in read if 1 <= i <= n}
            return self.at(clip.expr[k], when, {**params, 0: p, n + 1: elapsed}, clip)
        a = begins(k) if isinstance(clip.start, N.FromCurrent) else self.at(X.lift(clip.start[k]), when, None, clip)
        b = self.at(X.lift(clip.end[k]), when, None, clip)
        if a is b:
            return a
        r = p if clip.rate is None else self.at(clip.rate, when, {0: p}, clip)
        return a + (b - a) * r

    # -- a place at an instant ---------------------------------------------------------------------
    def place(self, o, when: _When, asking=None):
        """A world transform's or a box's component at `when`, where moves alone change it, `asking` (a clip
        that captures it) not counted."""
        axis = o.component % (4 if o.channel == "world" else 3)
        now = X.read(o)
        chain, n = [], o.node
        while n is not None and n is not o.frame and n.parent is not None:
            chain.append(n)
            n = n.parent
        for m in chain:
            self._still(m, LINEAR, "turns or changes size")
            if isinstance(m.parent, N._Container):
                self._refuse(f"{_label(o.node)} is placed by a layout")
        if o.channel != "world":
            for m in _tree(o.node):
                self._still(m, [p for p in m.property_names().values() if p in _SHAPING
                                or m is not o.node and p in PLACING], "changes shape")
                if any(e.has_time for v in (v for a, v in vars(m).items() if not a.startswith("_")
                                            and a not in ("parent", "children", *_TIMES)) for e in expressions(v, [])):
                    self._refuse(f"{_label(m)} changes shape")
        if o.channel == "world" and (o.component < 12 or axis == 3):
            return now
        out = now
        for m in chain:
            if not m.clips("translation") and not any(e.has_time for e in expressions(tuple(m.base("translation")), [])):
                continue
            upright = all(_plain(a) for a in chain[chain.index(m) + 1:])
            for j in range(3) if not upright else (axis,):
                step = self.property(m, "translation", j, when, asking) - m.read("translation", j)
                out = out + (step if upright else step * X.read(replace(
                    o, node=m.parent, channel="world", component=4 * j + axis)))
        return out

    def _still(self, node, props, how: str) -> None:
        for p in props:
            v = node.base(p)
            if node.clips(p) or any(e.has_time for e in expressions(tuple(v) if hasattr(v, "__len__") else (v,), [])):
                self._refuse(f"{_label(node)} {how}")

    def _refuse(self, why: str):
        file, line = self.site or ("<unknown>", 0)
        raise DiagnosticError(
            "MANIM_FORM_UNSUPPORTED",
            f"ago(...): {why}, so where it was a moment ago is not known in closed form. Move it by a ValueTracker, "
            "on the timeline or by an expression, and give ago(...) the expression of that tracker", file, line)


_KINDS = {"step": "a function run at every frame (an updater)", "spring": "a spring", "warp": "a warp"}
_SHAPING = frozenset({"trim_start", "trim_end", "dash_offset", "choice", "geometry"})


def _own_times(node) -> list:
    """The nodes with time of their own that `node` is in, itself among them, the outermost first."""
    out = []
    while node is not None:
        if node.keeps_time():
            out.append(node)
        node = node.parent
    return out[::-1]


def _keeps(drawn):
    """The node whose time a `DRAWN` is: a layer, or where its words say another time for what it holds, the group of that
    (`mobject.own_time.lower`)."""
    layer = drawn.owner.node
    return next((c for c in layer.children if c.type_name == "OwnTime" and c.own_time is not None), layer) if drawn.index else layer


def _plain(node) -> bool:
    """Whether `node` neither turns, leans nor scales what it holds."""
    return node.is_unturned()


def _label(node) -> str:
    from palladion.mobject.membership import _label as label

    return label(node)
