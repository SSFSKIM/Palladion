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

**The first sample.** A step clip's samples begin one frame after it starts, so the clip starts one
frame before the trail does: its first sample is the point as the trail's first frame shows it. A
trail there from frame 0 has no frame before. Its first sample is still the point at frame 0, taken
at frame 1 in place of the point there, so a closed orbit closes and the line is seen from frame 2.

**Cuts.** The pen is lifted where the point, or the trail's own place, may be put elsewhere at once:
at an instant change (`run_time=0`), at the start of an animation that does not begin at the value
it finds (`MoveAlongPath`), and at the end of one that gives the value back. The trail is split
there: a clip's last sample is taken before the changes at its end, and the next one's first after
them. Whether an animation begins where it finds the value is asked of its expression, for any
values of what it reads (`_carries_on`); one that may not is split, and the two lines have round
ends there, which draw the join the two would have had.

**Boxes.** The engine joins the samples after every step is baked, so a step cannot wait for a
line's box. A group scaled about its centre needs just that: the trail's transform comes from the
group's box, and the next sample from the transform. So two trackers step a box beside the samples,
and each box read that a step waits for is written from them (`bind_boxes`): the upright box, in the
trail's own axes, of all it has traced, or of the point alone for a line that dissolves. Every other
read has the engine's own box of the line drawn. Before there is a line, both are the point."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import PLACING
from palladion.core import nodes as N
from palladion.paint.node import carry
from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp, PathVerb, PropertyId

_FAR = 1e30  # the box of a trail with no samples: beyond any point, so a group's min and max pass it by
_FLAT = 1e-30  # a determinant below this has no inverse: the trail is scaled to nothing
_SHAPE = ("geometry", "trim_start", "trim_end", "morph_progress")
_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")
_BOXES = ("anchor_box", "points_box")


class TraceNode(N.Path):
    """A trail's node: an empty path, and `components`, the traced point's x and y in the
    scene's coordinates."""

    components: tuple = ()

    # what the compile puts under it, None outside a compile: the trackers of its box, and of its point
    low = high = place = None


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
    def updater(k):
        return N.Updater(key=(_FAR, k) if keyed else None)

    box, updaters, last = updater(0), [updater(k) for k in range(1, len(trails) + 1)], updater(len(trails) + 1)
    for h, own in zip(trails, updaters):
        _Tracing(compiler, h, box, own, last).write()


def _tree(n) -> list:
    from .presence import _subtree

    return _subtree(n)


def _on_scene(compiler, node) -> bool:
    while node.parent is not None:
        node = node.parent
    return node is compiler.core.root


def _frame(compiler, solved, interval, which: str):
    return None if solved is None else compiler._interval_frames(interval, solved)[0 if which == "start" else 1]


def entrance(compiler, node, solved):
    """`((point, offset), frame)` of where `node` and every owner that draws it are first shown together; None where they never are.
    The frame is None without a solve."""
    return next(((at, frame) for at, frame, shown in showings(compiler, node, solved) if shown), None)


def showings(compiler, node, solved):
    """Whether `node` and every owner that draws it are shown together, from the scene's start and from each later moment at which
    presence changes one of them: `((point, offset), frame, shown)`."""
    edges, core = compiler.__dict__.get("_presence_edges", {}), compiler.core
    shown, events = {}, []
    n = node
    while n is not core.root:
        mine = edges.get(id(n), ())
        shown[id(n)] = id(n) in compiler.present if mine or id(n) in compiler.present else n.base("visible") != 0.0
        events += [(id(n), ev) for ev in mine]
        n = n.parent
    yield (core.timeline.start, 0), 0 if solved is not None else None, all(shown.values())
    if solved is None and len({compiler.canonical(ev) for _, ev in events}) > 1:
        compiler.require_solve()  # says that there is no solver
    frame = lambda ev: _frame(compiler, solved, ev.interval, ev.which)  # noqa: E731
    events.sort(key=lambda e: (frame(e[1]) or 0, e[1].order))
    for k, (nid, ev) in enumerate(events):
        shown[nid] = bool(ev.value)
        at = frame(ev)
        if k + 1 == len(events) or at is None or frame(events[k + 1][1]) != at:
            yield (ev.interval.start if ev.which == "start" else ev.interval.end, 0), at, all(shown.values())


class _Tracing:
    """One trail's intervals and clips."""

    def __init__(self, compiler, handle, box, updater, last):
        self.c, self.handle, self.box, self.updater, self.last = compiler, handle, box, updater, last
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
        cuts, sharp = self._cuts([*reads, *_reads(_world(self.node, (0, 12)))], first, last)
        points = [start, *cuts, end]
        low, high, place = self._tracker("TracedLow"), self._tracker("TracedHigh"), self._tracker("TracedPlace")
        low.value, high.value, place.value = (_FAR, _FAR), (-_FAR, -_FAR), self.node.components
        self.node.add(low, high, place)
        self.node.low, self.node.high, self.node.place = low, high, place
        for k in range(len(points) - 1):
            self._piece(points[k], points[k + 1], None if k == len(points) - 2 else end, k > 0 or first != 0,
                        sharp)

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
            at = self._frame_of(point, offset)
            if at is None or at < end[1]:
                end = ((anchor, offset), at)
            if at is not None and at <= start[1]:
                refuse(site, f"{self.handle!r} traces until {point!r}, frame {at}, and it enters the scene at frame "
                             f"{start[1]}, so it would draw nothing: end it later, or bring it on earlier")
        if end[1] is not None and start[1] >= end[1]:
            return None  # it enters on the last frame
        return start, end

    def _frame(self, interval, which: str):
        return _frame(self.c, self.solved, interval, which)

    def _frame_of(self, point, offset):
        """The solved frame of `point`, `offset` after its anchor (`Compiler.point`)."""
        from .animation import TimePoint

        if self.solved is None:
            return None
        if isinstance(point, TimePoint):
            return self.c.solved_frame(point.item, point.which) + int(offset) // self.c.core.frame
        if isinstance(point, (int, float)) or not hasattr(point, "narration"):
            return int(self.c.core.frame_offset(T.to_flicks(point))) // self.c.core.frame
        return self.c.solved_frame(point.narration, "start") + int(offset) // self.c.core.frame

    def _entrance(self):
        return entrance(self.c, self.node, self.solved)

    def _cuts(self, reads, first, last) -> tuple:
        """The instants strictly inside the trace at which something `reads` answer may be put
        elsewhere at once, and whether each is an instant change (so no line goes on through it)."""
        if self.solved is None:
            return [], True
        found, sharp = {}, True
        clips, _, _, rows = _reached(self.c, reads)
        jumps = [(clip.interval, not _carries_on(clip, 0.0), clip.release and not _carries_on(clip, 1.0))
                 for clip in clips]
        for pose in self.c.core._layout_poses:  # a row laid out anew moves its items, and those of the rows around it
            if any(m is pose.container for row in rows for m in _tree(row)):
                rate = pose.rate if pose.rate is not None else X.param()
                start, end = (X._evaluate(X.replace_leaves((rate,), lambda e, p=p: X.const(p))[0]) for p in (0., 1.))
                jumps.append((pose.during, abs(start) > 1e-7, abs(end - 1.) > 1e-7))
        for iv, starts, ends in jumps:
            frames = self.c._interval_frames(iv, self.solved)
            if frames is None:
                continue
            at_once = frames[0] == frames[1]
            for anchor, frame, cut in ((iv.start, frames[0], at_once or starts), (iv.end, frames[1], ends)):
                if cut and first < frame < last:
                    found.setdefault(frame, (anchor, 0))
                    sharp = sharp and at_once
        return [found[f] for f in sorted(found)], sharp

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

    def _piece(self, a, b, rest, early: bool, sharp: bool) -> None:
        """The stretch from `a` to `b`. `rest`: where the trace ends, for a stretch before a
        cut, so that a trail that dissolves goes on dissolving it. `early`: there is a frame
        before `a`, where its clip can start. `sharp`: no line goes on through a cut."""
        node, core = self.node, self.c.core
        during = self._during((a[0], T.Flicks(int(a[1]) - int(core.frame))), b) if early else self._during(a, b)
        holder = self._tracker("TracedPoint")
        there, x, y = _local(node, *node.components)
        holder.value = (x, y)

        def step(tracker, fn, updater, during=during):
            self.c._exprs(tracker.step("value", fn, during=during, updater=updater, site=self.site))

        if early:
            step(holder, lambda s: tuple(X.where(there, p, q) for p, q in zip((x, y), s.value)), self.updater)
        else:
            # The point as frame 0 shows it. A read that waits for a step later in the order is
            # taken a frame back, as that frame shows it: `seen` names such a step, and is the point.
            wait, seen = self._tracker("TracedWait"), self._tracker("TracedSeen")
            step(wait, lambda s: tuple(s.value), self.last)
            late = wait.read("value", 0) > _FAR
            seen.value = tuple(X.where(late, 0.0, X.where(there, v, _FAR)) for v in (x, y))
            node.add(wait, seen)
            step(holder, lambda s: tuple(
                X.where(X.logical_and(s.elapsed < 1.5 * s.dt, seen.read("value", 0) < _FAR / 2),
                        seen.read("value", i), X.where(there, p, q))
                for i, (p, q) in enumerate(zip((x, y), s.value))), self.updater)
        keep = self._keep()
        # The box takes the last sample, which stands later in the order and so is read a frame
        # back, and this frame's point. Where a change that reads this box starts, that point is
        # read a frame back too, and the next frame's last sample makes it good.
        last = (holder.read("value", 0), holder.read("value", 1))
        inside = self._during(a, b)
        for tracker, pick in ((node.low, X.minimum), (node.high, X.maximum)):
            step(tracker, lambda s, pick=pick: tuple(
                X.where(there, p, q) if keep else pick(pick(v, X.where(there, p, q)), q)
                for v, p, q in zip(s.value, (x, y), last)), self.box, inside)
        if keep and rest is not None:
            step(holder, lambda s: tuple(s.value), self.updater, self._during(b, rest))
        line = N.StepTrail(holder, holder, keep=keep, join="round", cap="round", type_name="TracedLine")
        if sharp or node.cap != N.CAPS["butt"] or "cap_style" in self.handle._stroke_forms:
            # round where pieces meet, unless another was asked
            line.cap = node.cap
        if "joint_type" in self.handle._stroke_forms:
            line.join = node.join
        line.site = self.site
        for prop in _PAINT:  # the trail's own paint, as it changes
            n = getattr(type(node), prop).components
            v = tuple(node.read(prop, i) for i in range(n)) if node.clips(prop) else node.base(prop)
            setattr(line, prop, v[0] if isinstance(v, tuple) and n == 1 else v)
        carry(node, line)
        node.add(line)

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


def _carries_on(clip, p: float) -> bool:
    """Whether `clip`, at progress `p`, has the value it found, whatever that is and whatever
    else it reads: its expression tried on arbitrary numbers."""
    if clip.kind == "step":
        return True
    if clip.kind == "tween":
        return p == 0.0 and (clip.additive or clip.start is N.FROM_CURRENT)
    if clip.kind != "progress":
        return False
    rng = np.random.default_rng(7)
    for _ in range(3):
        given = {}

        def number(e):
            if e.op == ExprOp.Param and e.index == 0:
                return p
            if e.op in (ExprOp.Param, ExprOp.Read, ExprOp.Time):
                return given.setdefault(id(e), float(rng.uniform(0.5, 2.0)))
            return None

        found = [given.setdefault(id(X.param(i + 1)), float(rng.uniform(0.5, 2.0))) for i in range(len(clip.expr))]
        try:
            got = [X._evaluate(e) for e in X.replace_leaves(clip.expr, number)]
        except (TypeError, ValueError, ArithmeticError):
            return False
        if not np.allclose(got, found, rtol=0, atol=1e-7):
            return False
    return True


def _reached(compiler, reads, captured: bool = False) -> tuple:
    """`(clips, morphs, seen, rows)`: the clips the values of `reads` come from, each once, through
    every value they read live (those a change captures at its start too, with `captured`), the
    morphs whose box they take, every read met, by its key, and what a layout places of those whose
    place they take: the outermost container of each item, and each that keeps clear of others."""
    out, morphs, rows, seen, stack, met = {}, {}, {}, set(), list(reads), set()
    lens = compiler.__dict__.get("lens") if compiler is not None else None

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
        met.add(r._key())
        if r.channel == "property":
            take(r.node, (r.node.property_names().get(r.property),))
            continue
        n, row = r.node, None
        while n is not None and n is not r.frame:
            take(n, PLACING)
            if n.avoid is not None:  # placed again by a pose of its own
                rows[id(n)] = n
            if isinstance(n.parent, N._Container) and n.parent is not r.frame:
                row = n.parent
            n = n.parent
        if row is None and r.channel in _BOXES and isinstance(r.node, N._Container):
            row = r.node
        if row is not None:
            rows[id(row)] = row
        if r.channel in _BOXES:
            for d in lens.box_drawings(r) if lens is not None else [r.node]:
                for m in _tree(d):
                    if isinstance(m, N.Morph):
                        morphs[id(m)] = m
                    take(m, PLACING + _SHAPE)
                    stack.extend(_reads([*_exprs_of(m, "points"), *_exprs_of(m, "components")]))
    return list(out.values()), list(morphs.values()), met, list(rows.values())


def _exprs_of(node, name) -> tuple:
    v = getattr(node, name, ())
    return v if isinstance(v, tuple) else ()


# -- what a trail refuses ---------------------------------------------------------------------
def _check(compiler, h) -> None:
    node, site = h.node, h.node.site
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
    """Settles every box read over a trail (the module's docstring). Last of all the writers: a
    read's frame (the camera's) and its node (a transform's) are settled by then."""
    from .view import replace_reads

    trails = [n for n in _tree(root) if isinstance(n, TraceNode) and n.low is not None]
    if not trails:
        return
    for t in trails:
        for tracker in _tree(t):
            if isinstance(tracker, N.Tracker):
                replace_reads(tracker, _whole)
    over = {}
    for t in trails:
        n = t
        while n is not None:
            over[id(n)] = n
            n = n.parent
    steps = [e for n in _tree(root) for c in n.clips() if c.kind == "step" for e in c.expr]
    waits = _reached(None, _reads(steps), captured=True)[2]

    def leaf(e):
        r = e.owner
        if e.op != ExprOp.Read or r.channel not in _BOXES or id(r.node) not in over:
            return None
        if r._key() in waits:
            return _edge(r, r.node, over)
        if isinstance(r.node, TraceNode) and r.component % 3 < 2:  # nothing drawn yet: the point
            return X.where(_traced(r.node, r.captured), e, _at(r.node.place, r.component % 3, r.captured))
        return None

    replace_reads(root, leaf)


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


_POINTS = {PathVerb.MoveTo: 1, PathVerb.LineTo: 1, PathVerb.QuadTo: 2, PathVerb.CubicTo: 3, PathVerb.Close: 0}


def _corners(node, anchors: bool) -> list:
    """The points a path's box comes from, in its own coordinates: all of them (its `anchors`
    alone: where its curves end), less those inside their convex hull where they are numbers."""
    points = [(node.points[i], node.points[i + 1]) for i in range(0, len(node.points), 2)]
    if anchors:
        ends = np.cumsum([_POINTS[int(v)] for v in node.verbs]) - 1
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
    if isinstance(node, N._Paint):  # what paints a shape has no box
        return False
    if not isinstance(node, (N.Path, N.Group, N.Tracker)):
        return True
    return any(_drawn(c) for c in node.children)


def _at(tracker, i: int, captured: bool):
    return X.read(N.ReadTarget(tracker, "property", PropertyId.Value, i, captured))


def _traced(node, captured: bool):
    return _at(node.low, 0, captured) < _FAR / 2


def _trail_edge(r, node):
    """One edge of a trail's box from its trackers: of what it has traced, or, before that,
    of the point."""
    low, axis = r.component < 3, r.component % 3
    if node.low is None:  # never traced
        return X.const(_FAR if low else -_FAR)
    if axis == 2:
        return _world(node, (14,), r.frame, r.captured)[0]
    p, q, t = _world(node, (axis, 4 + axis, 12 + axis), r.frame, r.captured)
    lo, hi = ([_at(k, i, r.captured) for i in (0, 1)] for k in (node.low, node.high))
    pick = X.minimum if low else X.maximum
    edge = pick(p * lo[0], p * hi[0]) + pick(q * lo[1], q * hi[1]) + t
    return X.where(_traced(node, r.captured), edge, _at(node.place, axis, r.captured))


__all__ = ["TraceNode", "TraceRefused", "bind_boxes", "emit", "refuse"]
