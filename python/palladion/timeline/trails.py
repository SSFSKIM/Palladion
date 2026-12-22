"""How a `TracedPath` (`plot/trail.py`) is compiled: when it traces, what each frame's sample is,
and the box a group that holds one reads.

The line is drawn by the engine's `StepTrail`: the build steps a hidden tracker once a frame,
keeps its samples, and joins them into one polyline that a frame draws up to its own time. A
trail's own node (`TraceNode`) is an empty path. It holds the paint, the transform and the point's
expressions; the compile adds the drawing under it, inside the transaction that `wire` rolls back.

**When.** Tracing starts where presence first shows the trail (`Compiler._presence_edges`) and ends
at its `until` point, or with the timeline. It goes on while the trail is off screen, so a trail
faded out and back in has the whole path.

**Where.** A sample is the point in the trail's own coordinates, taken through the trail's world
transform at that frame. So a group that moves carries the line drawn so far, and the next piece
lands under the point.

**The first sample.** A step clip's samples begin one frame after it starts. The first one drawn
is therefore the point at the start (the tracker's own value there), in place of the point one
frame later. A closed orbit then closes, and one vertex is lost.

**Cuts.** An instant change (`run_time=0`) of what the point reads lifts the pen. The trail is
split there: a clip's last sample is taken before the changes at its end, and the next one starts
after them, so neither piece holds the jump.

**Boxes.** The engine joins the samples after every step is baked, so a step cannot wait for a
trail's box. A group scaled about its centre needs just that: the trail's transform comes from the
group's box, and the next sample from the transform. Two trackers step the box beside the
samples, and every box read over a trail is written from them (`bind_boxes`): the upright box, in
the trail's own axes, of all it has traced."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp, PropertyId

_FAR = 1e30  # the box of a trail with no samples: beyond any point, so a group's min and max pass it by
_FLAT = 1e-30  # a determinant below this has no inverse: the trail is scaled to nothing
_TRANSFORM = ("translation", "rotation", "angle", "scale")
_SHAPE = ("geometry", "trim_start", "trim_end", "morph_progress")
_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")
_BOXES = ("anchor_box", "points_box")


class TraceNode(N.Path):
    """A trail's node: an empty path, and `components`, the traced point's x and y in the
    scene's coordinates."""

    components: tuple = ()

    # what the compile puts under it, None outside a compile
    samples = low = high = None


class TraceRefused(DiagnosticError, NotImplementedError):
    """What a trail cannot do here (MANIM_FORM_UNSUPPORTED), at the author's line."""


def refuse(site, message: str):
    raise TraceRefused("MANIM_FORM_UNSUPPORTED", message, *site[:2])


def _world(node, elements, frame=None, captured=False) -> list:
    return [node.read_world(i, captured=captured, frame=frame) for i in elements]


def _det(e):
    return e[0] * e[3] - e[2] * e[1]


def _local(node, x, y) -> tuple:
    """`(whether there is one, x, y)`: the scene point in `node`'s own coordinates."""
    a, b, c, d, tx, ty = _world(node, (0, 1, 4, 5, 12, 13))
    det = _det((a, b, c, d))
    there = X.logical_not(abs(det) < _FLAT)
    k, dx, dy = X.where(there, det, 1.0), x - tx, y - ty
    return there, (d * dx - c * dy) / k, (a * dy - b * dx) / k


def emit(compiler) -> None:
    """Writes the tracing of every trail on the scene, once presence is written."""
    from palladion.plot.trail import TracedPath

    trails = [h for h in compiler.__dict__.get("_reached", ()) if isinstance(h, TracedPath)]
    trails = [h for h in trails if _on_scene(compiler, h.node)]
    if not trails:
        return
    for h in trails:
        _check(compiler, h)
    ups = [c.updater for n in _tree(compiler.core.root) for c in n.clips() if c.kind == "step"]
    keyed = any(u.key is not None for u in ups)
    # After every other step of the frame, so a point is read where this frame shows it; and the
    # boxes before the samples, since a group's change reads the box where it starts.
    box = N.Updater(key=(_FAR, 0) if keyed else None)
    for k, h in enumerate(trails, 1):
        _Tracing(compiler, h, box, N.Updater(key=(_FAR, k) if keyed else None)).write()


def _tree(n) -> list:
    from .presence import _subtree

    return _subtree(n)


def _on_scene(compiler, node) -> bool:
    while node.parent is not None:
        node = node.parent
    return node is compiler.core.root


class _Tracing:
    """One trail's intervals and clips."""

    def __init__(self, compiler, handle, box, updater):
        self.c, self.handle, self.box, self.updater = compiler, handle, box, updater
        self.node, self.site = handle.node, handle.node.site
        self.solved = compiler._frames(need=False)  # None: no solver, and a build has been refused

    def write(self) -> None:
        span = self._span()
        if span is None:
            return
        (start, first), (end, last) = span
        reads = _reads(self.node.components)
        for r in reads:
            self.c._enroll(r.node)
        points = [start, *self._cuts(reads, first, last), end]
        low, high = self._tracker("TracedLow"), self._tracker("TracedHigh")
        low.value, high.value = (_FAR, _FAR), (-_FAR, -_FAR)
        self.node.add(low, high)
        self.node.low, self.node.high, self.node.samples = low, high, None
        for k in range(len(points) - 1):
            self._piece(points[k], points[k + 1], None if k == len(points) - 2 else end)

    # -- when ---------------------------------------------------------------------------
    def _span(self):
        """`((point, offset), frame)` of the start and of the end; None where nothing is traced."""
        core = self.c.core
        start = self._entrance()
        if start is None:
            return None
        end = ((core.timeline.end, 0), self._frame(core.timeline, "end"))
        until = self.handle._until
        if until is not None:
            point, site = until
            anchor, offset = self.c.point(point, site)
            at = self._frame_of(point)
            if at is None or at < end[1]:
                end = ((anchor, offset), at)
            if at is not None and at <= start[1]:
                refuse(site, f"{self.handle!r} traces until {point!r}, frame {at}, and it enters the scene at frame "
                             f"{start[1]}, so it would draw nothing: end it later, or bring it on earlier")
        if end[1] is not None and start[1] >= end[1]:
            return None  # it enters on the last frame
        return start, end

    def _frame(self, interval, which: str):
        if self.solved is None:
            return None
        got = self.c._interval_frames(interval, self.solved)
        return got[0 if which == "start" else 1]

    def _frame_of(self, point):
        from .animation import TimePoint

        if self.solved is None:
            return None
        if isinstance(point, TimePoint):
            return self.c.solved_frame(point.item, point.which)
        if isinstance(point, (int, float)) or not hasattr(point, "narration"):
            return int(self.c.core.frame_offset(T.to_flicks(point))) // self.c.core.frame
        return self.c.solved_frame(point.narration, "start") + int(
            self.c.core.frame_offset(point.offset)) // self.c.core.frame

    def _entrance(self):
        """Where the trail and every owner that draws it are first shown together."""
        edges, core = self.c.__dict__.get("_presence_edges", {}), self.c.core
        shown, events = {}, []
        n = self.node
        while n is not core.root:
            mine = edges.get(id(n), ())
            shown[id(n)] = id(n) in self.c.present if mine or id(n) in self.c.present else n.base("visible") != 0.0
            events += [(id(n), ev) for ev in mine]
            n = n.parent
        if all(shown.values()):
            return (core.timeline.start, 0), 0 if self.solved is not None else None
        if self.solved is None and len({self.c.canonical(ev) for _, ev in events}) > 1:
            self.c.require_solve()  # says that there is no solver
        events.sort(key=lambda e: (self._frame(e[1].interval, e[1].which) or 0, e[1].order))
        for k, (nid, ev) in enumerate(events):
            shown[nid] = bool(ev.value)
            at = self._frame(ev.interval, ev.which)
            if all(shown.values()) and (k + 1 == len(events) or at is None
                                        or self._frame(events[k + 1][1].interval, events[k + 1][1].which) != at):
                return (ev.interval.start if ev.which == "start" else ev.interval.end, 0), at
        return None

    def _cuts(self, reads, first, last) -> list:
        """The instants strictly inside the trace at which something the point reads is changed at once."""
        if self.solved is None:
            return []
        found = {}
        for clip in _reached(self.c, reads)[0]:
            if clip.interval.max != 0:
                continue
            frames = self.c._interval_frames(clip.interval, self.solved)
            if frames is not None and first < frames[0] < last:
                found.setdefault(frames[0], (clip.interval.start, 0))
        return [found[f] for f in sorted(found)]

    def _during(self, a, b):
        core = self.c.core
        iv = core.beat(0, min=0, max=T.Flicks(T.INT64_MAX), weight=0, label="trail", site=self.site)
        core.constrain(a[0], iv.start, lo=a[1], hi=a[1], label="trail", site=self.site)
        core.constrain(b[0], iv.end, lo=b[1], hi=b[1], label="trail", site=self.site)
        return iv

    # -- what ---------------------------------------------------------------------------
    def _tracker(self, name: str) -> N.Tracker:
        t = N.Tracker(type_name=name)
        t.site = self.site  # its provenance is the trail's, whichever line asked for the wire
        return t

    def _piece(self, a, b, rest) -> None:
        """The stretch from `a` to `b`. `rest`: where the trace ends, for a stretch before a
        cut, so that a trail that dissolves goes on dissolving it."""
        node, during = self.node, self._during(a, b)
        holder = self._tracker("TracedPoint")
        there, x, y = _local(node, *node.components)
        holder.value = (x, y)
        sound = X.logical_not(abs(_det(_world(node, (0, 1, 4, 5), captured=True))) < _FLAT)

        def sample(s, before):
            at_start = X.logical_and(s.elapsed < 1.5 * s.dt, sound)
            keep = X.logical_or(at_start, X.logical_not(there))
            return tuple(X.where(keep, p, q) for p, q in zip(before, (x, y)))

        def step(tracker, fn, updater):
            self.c._exprs(tracker.step("value", fn, during=during, updater=updater, site=self.site))

        step(holder, lambda s: sample(s, s.value), self.updater)
        # The box takes the last sample, which stands later in the order and so is read a frame
        # back, and this frame's point. Where a change that reads this box starts, that point is
        # read a frame back too, and the next frame's last sample makes it good.
        last = (holder.read("value", 0), holder.read("value", 1))
        for tracker, pick in ((node.low, X.minimum), (node.high, X.maximum)):
            step(tracker, lambda s, pick=pick: tuple(
                pick(pick(p, q), r) for p, q, r in zip(s.value, sample(s, last), last)), self.box)
        keep = self._keep()
        if keep and rest is not None:
            holder.step("value", lambda s: tuple(s.value), during=self._during(b, rest), updater=self.updater,
                        site=self.site)
        line = N.StepTrail(holder, holder, keep=keep, join="round", type_name="TracedLine")
        line.cap = node.cap
        line.site = self.site
        for prop in _PAINT:  # the trail's own paint, as it changes
            n = getattr(type(node), prop).components
            v = tuple(node.read(prop, i) for i in range(n)) if node.clips(prop) else node.base(prop)
            setattr(line, prop, v[0] if isinstance(v, tuple) and n == 1 else v)
        node.add(line)
        node.samples = node.samples or holder

    def _keep(self) -> int:
        from palladion.plot.trail import dissipation_keep

        try:
            return dissipation_keep(self.handle.dissipating_time, self.c.core.frame_rate)
        except ValueError as e:
            refuse(self.site, f"{self.handle!r}: {e}")


# -- what the point reads ---------------------------------------------------------------------
def _reads(exprs) -> list:
    from .presence import _read_targets

    return _read_targets([e for e in exprs if isinstance(e, X.Expr)])


def _reached(compiler, reads, captured: bool = False) -> tuple:
    """`(clips, morphs)`: the clips the values of `reads` come from, each once, through every value
    they read live (those a change captures at its start too, with `captured`), and the morphs
    whose box they take."""
    out, morphs, seen, stack = {}, {}, set(), list(reads)
    lens = compiler.__dict__.get("lens")

    def take(node, props) -> None:
        names = node.property_names().values()
        for prop in props:
            if prop not in names or (id(node), prop) in seen:
                continue
            seen.add((id(node), prop))
            clips = node.clips(prop)
            out.update((id(c), c) for c in clips)
            base = node.base(prop) if prop != "geometry" else ()
            held = [*(base if isinstance(base, tuple) else (base,))]
            for c in clips:
                for v in (c.start, c.end, c.rate, c.expr):
                    held += v if isinstance(v, tuple) else (v,)
            stack.extend(_reads(held))

    while stack:
        r = stack.pop()
        if r.captured and not captured:
            continue
        if r.channel == "property":
            take(r.node, (r.node.property_names().get(r.property),))
            continue
        n = r.node
        while n is not None and n is not r.frame:
            take(n, _TRANSFORM)
            n = n.parent
        if r.channel in _BOXES:
            for d in lens.box_drawings(r) if lens is not None else [r.node]:
                for m in _tree(d):
                    if isinstance(m, N.Morph):
                        morphs[id(m)] = m
                    take(m, _TRANSFORM + _SHAPE)
                    stack.extend(_reads([*_exprs_of(m, "points"), *_exprs_of(m, "components")]))
    return list(out.values()), list(morphs.values())


def _exprs_of(node, name) -> tuple:
    v = getattr(node, name, ())
    return v if isinstance(v, tuple) else ()


# -- what a trail refuses ---------------------------------------------------------------------
def _check(compiler, h) -> None:
    node, site = h.node, h.node.site
    if compiler._manim_clock():
        refuse(site, f'{h!r}: a trail is not available under Scene(frame_clock="manim"): leave frame_clock out')
    if any(isinstance(n, N.Camera) for n in _tree(compiler.core.root)):
        refuse(site, f"{h!r} is drawn flat, in the plane of the screen, and this scene has a 3D camera: a trail in "
                     "3D is not available yet. Draw the path itself, `ParametricFunction(f, t_range=(0, t.value))` "
                     "with a tracker t that also drives the point")
    n = node.parent
    while n is not None:
        if isinstance(n, N._Container):
            refuse(site, f"{h!r} is an item of a {n.type_name}, which lays its items out by their size before the "
                         "scene plays, and a trail grows as it plays: put it beside the container, not in it")
        if n.embedding != N.Node.EMBEDDINGS["inherit"]:
            refuse(site, f"{h!r} lies on an in-world card, where a trail is not available yet: put it on the scene")
        n = n.parent
    for r in _reads(node.components):
        if r.channel in _BOXES and any(m is node for m in _tree(r.node)):
            refuse(site, f"{h!r} traces the centre of a group that holds it, which moves as the trail grows: trace the "
                         "member that moves, `TracedPath(dot)`")
    reads = _reads(node.components)
    for morphs, why, write in (
            (_reached(compiler, reads)[1], "its point comes from the box of a shape that {} changes",
             "Move the shape with `.animate` in place of the morph, or trace another point that moves the same way"),
            (_reached(compiler, [*reads, *_reads(_world(node, (0, 12)))], captured=True)[1],
             "a change of its place starts from a box that holds a shape {} changes",
             "Give that change a fixed point (`group.animate.scale(.5, about_point=ORIGIN)`), or morph with "
             "`ReplacementTransform(a, b)` and put `b` in the group")):
        if morphs:
            play = _play_of(compiler, morphs[0])
            refuse(play.site if play is not None else site,
                   f"{h!r}: {why.format(type(play).__name__ if play is not None else 'a morph')}, and a trail is "
                   f"sampled before morphs are made. {write}")
    for prop in ("trim_start", "trim_end", "dash_offset", "geometry"):
        if node.clips(prop):
            by = compiler.leaf_writers.get((id(node), prop), [None])[0]
            what = type(by).__name__ if by is not None else f"a change of {prop}"
            refuse(getattr(by, "site", site), f"{what} of {h!r}: a trail is drawn whole, up to where its point is, so "
                                              "a part of it cannot be shown or bent. Write `FadeIn`, `FadeOut` or a "
                                              "change of its stroke or place")
    for item in compiler.items:
        if type(item).__name__ in ("Uncreate", "Unwrite") and any(m is h for x in item._handles()
                                                                  for m in x.get_family()):
            refuse(item.site, f"{type(item).__name__} of {h!r}: a trail cannot be undrawn from its end. Write "
                              f"`FadeOut(...)` of it in place of `{type(item).__name__}(...)`")
    for m in _tree(compiler.core.root):
        if isinstance(m, N.Morph) and any(x is node for end in (m.source, m.target) for x in _tree(end)):
            refuse(getattr(_play_of(compiler, m), "site", site), f"a morph from or to {h!r}: its line is sampled as the scene plays, so it has no points to "
                           "match with another shape's. Write `FadeOut` of the trail and `FadeIn` of the other shape")


def _play_of(compiler, morph):
    lens = compiler.__dict__.get("lens")
    for versions in lens._versions.values() if lens is not None else ():
        for v in versions:
            if any(d.node is morph for d in v.drawings):
                return v.play
    return None


# -- the box ------------------------------------------------------------------------------------
def bind_boxes(root) -> None:
    """Writes every box read over a trail from the trackers its tracing steps. Last of all the
    writers: a read's frame (the camera's) and its node (a transform's) are settled by then."""
    from .view import _replace_reads

    trails = [n for n in _tree(root) if isinstance(n, TraceNode)]
    if not trails:
        return
    for t in trails:
        for tracker in _tree(t):
            if isinstance(tracker, N.Tracker):
                _replace_reads(tracker, _whole)
    over = {}
    for t in trails:
        n = t
        while n is not None:
            over[id(n)] = n
            n = n.parent

    def leaf(e):
        r = e.owner
        if e.op != ExprOp.Read or r.channel not in _BOXES or id(r.node) not in over:
            return None
        return _edge(r, r.node, over)

    _replace_reads(root, leaf)


def _edge(r, node, over):
    if isinstance(node, TraceNode):
        return _trail_edge(r, node)
    if id(node) not in over:
        return node.read_box(r.channel.removesuffix("_box"), r.component, captured=r.captured, frame=r.frame)
    parts = [_edge(r, c, over) for c in node.children if _drawn(c)]
    out = parts[0]
    for p in parts[1:]:
        out = X.minimum(out, p) if r.component < 3 else X.maximum(out, p)
    return out


def _whole(e):
    """A read of a box, as a trail takes it: of the whole shapes, where one of them is partly
    drawn (`Create`), whose own box grows and would drag the point about."""
    r = e.owner
    if e.op != ExprOp.Read or r.channel not in _BOXES or not any(_part(m) for m in _tree(r.node)):
        return None
    return _whole_edge(r, r.node)


def _part(node) -> bool:
    """Whether `node` is a path shown in part, whose whole can be written here."""
    if not isinstance(node, (N.Path, N.ExprPath)) or not (node.clips("trim_start") or node.clips("trim_end")):
        return False
    return 0 < len(_corners(node, False)) <= _MOST


def _whole_edge(r, node):
    pick = X.minimum if r.component < 3 else X.maximum
    if not _part(node) and not any(_part(m) for m in _tree(node)):
        return node.read_box(r.channel.removesuffix("_box"), r.component, captured=r.captured, frame=r.frame)
    parts = [_whole_edge(r, c) for c in node.children if _drawn(c)]
    if len(getattr(node, "points", ())):
        i = r.component % 3
        p, q, t = _world(node, (i, 4 + i, 12 + i), r.frame, r.captured)
        parts += [p * x + q * y + t for x, y in _corners(node, r.channel == "anchor_box")]
    out = parts[0]
    for e in parts[1:]:
        out = pick(out, e)
    return out


_MOST = 64  # a path whose outline has more corners keeps the box of what it shows


def _corners(node, anchors: bool) -> list:
    """The points a path's box comes from, in its own coordinates: all of them (its `anchors`
    alone: where its curves end), less those inside their convex hull where they are numbers."""
    points = [(node.points[i], node.points[i + 1]) for i in range(0, len(node.points), 2)]
    if anchors:
        ends = np.cumsum([N.ExprPath._CONSUMES[int(v)] for v in node.verbs]) - 1
        points = [points[i] for i in dict.fromkeys(ends.tolist())]
    if isinstance(node, N.ExprPath):
        return points

    def side(pts) -> list:
        out = []
        for p in pts:
            while len(out) > 1 and (out[-1][0] - out[-2][0]) * (p[1] - out[-2][1]) >= \
                    (out[-1][1] - out[-2][1]) * (p[0] - out[-2][0]):
                out.pop()
            out.append(p)
        return out[:-1]

    points = sorted({(float(x), float(y)) for x, y in points})
    return side(points) + side(points[::-1]) if len(points) > 1 else points


def _drawn(node) -> bool:
    """Whether anything under `node` has a box."""
    if isinstance(node, TraceNode):
        return True
    if isinstance(node, N.Path) and len(node.verbs):
        return True
    if not isinstance(node, (N.Path, N.Group, N.Tracker)):
        return True
    return any(_drawn(c) for c in node.children)


def _trail_edge(r, node):
    """One edge of a trail's box: of what it has traced, or, before that, for a live read
    the point itself and for a captured one nothing (a group's own members decide)."""
    low, axis = r.component < 3, r.component % 3
    if node.low is None:  # never traced
        return X.const(_FAR if low else -_FAR)

    def value(tracker, i):
        return X.read(N.ReadTarget(tracker, "property", PropertyId.Value, i, r.captured))

    traced = value(node.low, 0) < _FAR / 2
    empty = X.const(_FAR if low else -_FAR)
    if axis == 2:
        z, = _world(node, (14,), r.frame, r.captured)
        return X.where(traced, z, empty) if r.captured else z
    p, q, t = _world(node, (axis, 4 + axis, 12 + axis), r.frame, r.captured)
    if r.captured:
        los, his = ([value(k, i) for i in (0, 1)] for k in (node.low, node.high))
    else:
        los, his = ([X.where(traced, value(k, i), value(node.samples, i)) for i in (0, 1)]
                    for k in (node.low, node.high))
    pick = X.minimum if low else X.maximum
    edge = pick(p * los[0], p * his[0]) + pick(q * los[1], q * his[1]) + t
    return X.where(traced, edge, empty) if r.captured else edge


__all__ = ["TraceNode", "TraceRefused", "bind_boxes", "emit", "refuse"]
