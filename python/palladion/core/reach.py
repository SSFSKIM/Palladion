"""What one frame of a scene needs of it: a walk over the core's nodes and clips, for a wire of no
more than that: `Scene.to_wire(at=...)` of a core scene (`of_frame`), and the timeline's compile
(`timeline/oneframe.py`).

It follows the evaluator's own rule for what gives a value at an instant (`ClipIndex`,
cpp/eval/include/palladion/eval/captures.h), backwards from what shows at the frame: of a
property's clips, the one that runs there, else the last that ended and holds, and what that one
starts from; every read of an expression at the instant it is taken (a captured one at its
clip's start); a morph's source and target at its two ends. What depends on every frame before
it (a step, a spring, a trail, a layout with its poses) is taken whole. A clip that has ended is
written as its end (`DeferredClip.ended`). Some things the engine decides once for the whole scene,
by what a node ever does or holds (whether a curve is ever filled, whether anything in a group ever
blends): of those the frame takes as much as decides them the same way (`_whole`, `_mixing`)."""

from __future__ import annotations

from bisect import bisect_right
from collections.abc import Callable

from palladion import expr as X
from palladion.expr import Expr, Graph, Op

from . import nodes as N
from . import timing as T
from .bounds import Bounds
from .fields import SampledField
from .shaders import Shader
from .tables import Table

ALL = -1  # as an instant: every one of the timeline
_LAID = (N.fb.BlendMode.Normal, N.fb.BlendMode.Plus)  # what blends so shows the same in a group that isolates and out of it
_CUTS = (N.fb.Part.Clip, N.fb.Part.Mask)  # these act on their group where they have faded too, and no fade above reaches them


def interval_frames(core, solved: Callable, known: Callable = lambda: None) -> tuple[dict, int]:
    """`id(interval) -> (start, end)` in frames, and the scene's length, as the build's solve places them.
    The solve is asked (`solved()`) only for what follows from nothing simpler: where every length of the
    timeline is a fixed number of frames the sums say it, and `known()`, given, is an earlier solve as
    `(id(interval) -> frames, the length, how many of the constraints it had)` of the same table but for what was
    appended since. Either has to leave over intervals pinned to one of its points alone (`_pinned`)."""
    f = core.frame

    def sums() -> tuple | None:
        got: dict = {}

        def walk(iv, start: int) -> int:
            end = start
            for c in iv.children:
                end = walk(c, end) if iv.group == T.SEQUENTIAL else max(end, walk(c, start))
            if iv.group == T.LEAF:
                if iv.min != iv.max or iv.min % f:
                    raise ValueError
                end = start + iv.min // f
            got[id(iv)] = (start, end)
            return end

        try:
            return None if core.timeline is None else (got, walk(core.timeline, 0), 0)
        except ValueError:
            return None

    for way in (sums, known):
        if (found := way()) is not None and (got := _pinned(core, *found)) is not None:
            return got, found[1]
    got = solved()
    return {id(iv): x for iv, x in zip(core._intervals, got.intervals, strict=True)}, got.frames


def _pinned(core, placed: dict, end: int, constraints: int) -> dict | None:
    """`placed` with the frames of the intervals it lacks: each a leaf of a fixed number of frames, in no group, whose
    start one constraint pins to a point of a placed interval (a step of presence at an animation's end). They follow
    the points and move nothing. None where anything else is left over, a constraint past the first `constraints` among it."""
    late = {id(iv): iv for iv in core._intervals if id(iv) not in placed}
    pins: dict = {}
    for c in core._constraints[constraints:]:
        iv = c.b.target
        if c.lo != 0 or c.hi != 0 or c.b.kind != 1 or c.a.kind not in (1, 2) or id(iv) not in late or id(iv) in pins:
            return None
        pins[id(iv)] = c.a
    if len(pins) != len(late):
        return None
    got, f = dict(placed), core.frame
    for key, iv in late.items():
        at = placed.get(id(pins[key].target))
        if at is None or iv.group != T.LEAF or iv.min != iv.max or iv.min % f:
            return None
        start = at[pins[key].kind - 1]
        got[key] = (start, start + iv.min // f)
    return got


def of_frame(core, at) -> Reached | None:
    """What the frame on screen at `at` seconds (a `Fraction`) needs of a scene as it stands; None
    for all of it, where nearly nothing can be left out: following what each node needs would
    then take longer than writing it."""
    from palladion.timeline.solve import solved_frames  # the build's own: only where the sums do not say

    frames, end = interval_frames(core, lambda: solved_frames(core.timing_wire()))
    reached = Reached(core, frames, max(min(int(at * core.frame_rate), end - 1), 0))  # one of no length has its first frame
    shown, spare = reached.shown()
    if spare * 4 < shown:
        return None
    if core._view_group is not None:  # the camera's group: whether it moves is read from its clips
        reached.need(core._view_group, ALL)
    reached.run()
    return reached


def _exprs(*values) -> list:
    out, stack = [], [v for v in values if type(v) is not tuple or not all([type(x) is float for x in v])]
    while stack:
        v = stack.pop()
        if isinstance(v, Expr):
            out.append(v)
        elif isinstance(v, (tuple, list)):
            stack.extend(v)
        elif isinstance(v, dict):
            stack.extend(v.values())
    return out


class Reached:
    """What frame `at` of `core`'s scene needs: `nodes`, and `clips`, each whole or as its end.
    `traced`: the node types drawn from every frame before (a trail). `drawings`: of a read of a
    box, the nodes whose boxes may be read for it instead."""

    def __init__(self, core, frames: dict, at: int, *, traced: tuple = (), drawings: Callable = lambda read: ()):
        self.core, self.frames, self.at, self.traced, self.drawings = core, frames, at, traced, drawings
        self.nodes: dict[int, N.Node] = {}
        self.clips: dict[int, list] = {}  # id(clip) -> [the clip, whether it is needed whole]
        self.targets: list = []  # the reads met
        self._as_end: dict[int, N.Clip] = {}  # id(clip) -> the clip as its end
        self._by_end: dict[int, tuple] = {}  # id(a property's clips) -> those that hold, by (end, start)
        self._tracks: dict[int, dict] = {}  # id(node) -> property id -> its clips as (start, end, clip)
        self._done: set = set()
        self._still: set[int] = set()  # id(expression) of those without a time that were followed
        self._bounds = Bounds(at, core.frame, self._track, self._end)
        self._walked: dict[tuple, Graph] = {}  # (an instant, a capture's) -> the expressions followed there
        self._todo: list = []
        self._starts: list = []  # clips that start from what their property was, still to follow
        self._poses: dict[int, list] = {}
        self._eye = self._camera()
        for p in core._layout_poses:
            for n in (p.container, *(s[0] for s in p.sets)):
                self._poses.setdefault(id(n), []).append(p)

    def shown(self) -> tuple[int, int]:
        """Needs every node that may show at the frame, and the camera of its 3D content: the
        first, shown or not (cpp/eval/src/scene.cpp). How many show, and how many nodes and clips
        there are beside them, any of which may be left out."""
        if self._eye is not None:
            self.need(self._eye, self.at)
        stack, left, off, shown, spare, blends = [self.core.root], [], set(), 0, 0, []
        visible, opacity = N.Node.visible.pid, N.Node.opacity.pid
        while stack or left:
            if stack:
                n = stack.pop()
                if n._clips or visible in n._props or opacity in n._props:  # else it shows, as nearly all do
                    if n is not self.core.root and self._hidden(n):
                        left.append(n)
                        continue
                    spare += len(n._clips)
                shown += 1
                self._todo.append((n, self.at, False))
                stack.extend(n.children)
                continue
            n = left.pop()
            lit = id(n) not in off and not self._bounds.zero(n, N.Node.visible)  # opacity dims no light
            if lit and (isinstance(n, N.Light) or n.group_part in _CUTS):
                shown += 1
                self._todo.append((n, self.at, False))
            else:
                spare += 1 + len(n._clips)
            if n.blend not in _LAID:
                blends.append(n)
            if not lit:
                off.update(map(id, n.children))
            for c in n.children:
                (stack if lit and c.group_part in _CUTS else left).append(c)
        if blends:
            self._mixing(blends)
        return shown, spare

    def _mixing(self, off: list) -> None:
        """Needs, of what blends and is `off`, one for each group that isolates for it alone: a group does so only where
        something in it may ever blend, on or off (`mixes`, cpp/eval/src/scene.cpp `Preparer::groups`, followed here)."""
        shown, mixed, fade = {id(n): n for n, *_ in self._todo}, set(), N.Node.layer_opacity.pid
        on = [n for n in shown.values() if n.blend not in _LAID]
        for k, n in enumerate((*on, *off)):
            into, alone = [n], False
            while into:
                x = into.pop()
                beside = [o for o, _ in x.order_by]
                for o in beside:
                    beside.extend(h for h, _ in o.order_by if h not in beside)
                for up in (x.parent, *(o.parent for o in beside)):
                    if up is None or id(up) in mixed:
                        continue
                    mixed.add(id(up))
                    faded = up._props.get(fade, (1.,))[0]
                    isolates = self.isolated(up) or isinstance(faded, Expr) or faded != 1
                    alone = alone or id(up) in shown and (isolates or bool(up.order_by))  # or leaves one that does
                    if not isolates:
                        into.append(up)
            if alone and k >= len(on):
                self.need(n, self.at)

    def _camera(self) -> N.Camera | None:
        stack = [self.core.root]
        while stack:
            n = stack.pop()
            if isinstance(n, N.Camera):
                return n
            stack.extend(n.children[::-1])
        return None

    def _seen(self, t: int) -> None:
        """What layers are seen by at frame `t`: the camera and the view group."""
        for n in (self._eye, self.core._view_group):
            if n is not None:
                self.need(n, t)

    def _moment(self, at: T.TimePoint) -> int:
        """The frame of a point of the timing; of a cue, whose nearest one the build finds, every one."""
        if at.target is None:
            return 0
        span = self.frames.get(id(at.target))  # none of a cue, and of another scene's, which the wire refuses
        return ALL if span is None else span[at.kind - 1]

    def need(self, n: N.Node, t: int, inside: bool = False) -> None:
        """`n` at frame `t`; with `inside`, everything under it too (what a box covers)."""
        self._todo.append((n, t, inside))

    def run(self) -> None:
        while self._todo or self._starts:
            if self._starts:
                n, clips, x = self._starts.pop()
                self._ended(n, clips, x[0], x)
                self._read(_exprs(n._props.get(x[2].prop.pid)), x[0], x[0])  # the base, where nothing ended
                continue
            n, t, inside = self._todo.pop()
            key = id(n), t, inside
            if key in self._done:
                continue
            self._done.add(key)
            self._node(n, t)
            if inside:
                self._todo.extend((c, t, True) for c in n.children)

    def leave_the_rest(self, *roots) -> None:
        """Takes out of the trees of `roots` what is not needed; `Scene.compiling` puts it back."""
        self.core.settle_light()  # by the whole scene, so that the frame is lit as the film is
        stack = list(roots)
        while stack:
            n = stack.pop()
            n.isolate = self.isolated(n)
            n.children, n._clips = self.children(n), self.written(n)
            stack.extend(n.children)
        self.core._layout_poses = self.poses()
        self.core.effects = [e for e in self.core.effects if id(e) in self.nodes]

    def children(self, n: N.Node) -> list:
        """The children of `n` that are needed."""
        return [c for c in n.children if id(c) in self.nodes]

    def written(self, n: N.Node) -> list:
        """The clips of `n` that are needed, as the wire writes them."""
        return [self._written(c) for c in n._clips if id(c) in self.clips]

    @staticmethod
    def isolated(n: N.Node) -> bool:
        """What the wire writes of `n`'s `isolate`: a node whose layer opacity changes at any time, or that has a mask,
        blends among itself alone all through (package.fbs Node.isolate), in a frame that needs none of its clips, or not
        the mask, too."""
        return (n.isolate or any(c.prop is N.Node.layer_opacity for c in n._clips)
                or any(c.group_part == N.fb.Part.Mask for c in n.children))

    def poses(self) -> list:
        """The layout poses of the containers that are needed."""
        return [p for p in self.core._layout_poses if id(p.container) in self.nodes]

    def _written(self, clip: N.Clip) -> N.Clip:
        """What the wire writes of a needed clip."""
        return clip if self.clips[id(clip)][1] else self._end(clip)

    # -- a node ----------------------------------------------------------------------------
    def _node(self, n: N.Node, t: int) -> None:
        first = id(n) not in self.nodes
        self.nodes[id(n)] = n
        if n.parent is not None:
            self.need(n.parent, t)
        self._read([x for v in n._props.values() for x in _exprs(v)], t, t)
        self._read(_exprs(*(v for v in (getattr(n, "points", None), getattr(n, "components", None))
                            if isinstance(v, tuple))), t, t)
        if isinstance(n, (N.Text, N.Equation, Shader)):  # a glyph node takes its ink from the text it is in
            for c in (*n.children, *(n.makers() if isinstance(n, Shader) else ())):
                self.need(c, t)
        if isinstance(n, Table):
            self._read(_exprs(n.expressions()), t, t)
            for c in n.makers() if isinstance(n, SampledField) else ():
                self.need(c, t)
        if n.NAMES:  # what paints it; of a picture, all that its source draws
            for c in n.named():
                self.need(c, t, inside=isinstance(n, N.SoftPicture))
        tracks = self._track(n)
        if first:
            self._whole(n)
            if t != self.at:  # a node read at another instant still shows, or not, at the frame
                for prop in (N.Node.visible.pid, N.Node.opacity.pid):
                    self._read(_exprs(n._props.get(prop)), self.at, self.at)
                    if prop in tracks:
                        self._holding(n, tracks[prop], self.at)
        for prop, clips in tracks.items():
            if t == ALL or any(c.kind in ("step", "spring") for *_, c in clips):
                for start, _, c in clips:
                    if t == ALL or start <= max(t, self.at):
                        self._clip(c, True, ALL, ALL)
                self._read(_exprs(n._props.get(prop)), ALL, ALL)  # what the first of them starts from
            else:
                self._holding(n, clips, t)

    def _whole(self, n: N.Node) -> None:
        """What `n` takes over the whole timeline, or at instants of its own."""
        if isinstance(n, N.Morph):
            start, end = self.frames[id(n.during)]
            self.need(n.source, start)
            self.need(n.target, end)
            if n.parent is not None:  # the build takes both in its coordinates, each at its instant
                self.need(n.parent, start)
                self.need(n.parent, end)
        for e in n.world:  # each is laid out for the camera of its moment, and may begin as the frame before showed it
            t = self._moment(e.moment)
            self._seen(t)
            self.need(n, t)
            if t > 0:
                self.need(n, t - 1)
        if isinstance(n, N.StepTrail):
            self.need(n.holder, ALL)
        if isinstance(n, N.Surface):
            if n.color_by is not None and n.color_by.range is None:
                self.need(n, ALL)  # the build finds the range over every frame that shows it
            up = n
            while up is not None:  # one that is never opaque is glass (`never_opaque`, cpp/eval/src/captures.cpp)
                base = up._props.get(N.Node.opacity.pid, (1.,))[0]
                if not isinstance(base, Expr) and base < 1:
                    self._ever(up, N.Node.opacity, every=True)
                up = up.parent
        if isinstance(n, (N.ParametricCurve, N.SampledCurve, N.PathSwitch)):  # in lines or in arcs, cut to the view or not
            self._ever(n, N._Shape.geometry, N._Shape.fill_opacity)
        if n.blend != N.fb.BlendMode.Normal and isinstance(n, (N._Path2D, N.Glyph)):  # its one draw blends, or a group
            self._ever(n, N._Shape.fill_opacity, N._Shape.stroke_opacity, N._Shape.stroke_width)
            for c in [c for c in n.children if isinstance(c, (N.Group, N._Shape, N._Container))][:1]:
                self.need(c, self.at)
        if isinstance(n, (N._Container, *self.traced)):
            for c in n.children:
                self.need(c, ALL, inside=True)
        if isinstance(n, N._Container):
            self._read(_exprs(*(getattr(n, m) for m in N.LAYOUT_TABLES[n.TABLE])), ALL, ALL)
        if n.layout_item:
            self._read(_exprs(n.layout_item), ALL, ALL)
        for o, _ in n.order_by:  # its place, and whether what holds it shows
            self.need(o, self.at)
        if n.avoid is not None:
            self.need(n, ALL)
            for o in n.avoid.obstacles:
                self.need(o, ALL, inside=True)
        for p in self._poses.get(id(n), ()):
            self.need(p.container, ALL, inside=True)
            self._read(_exprs(p.rate, [members for _, _, members in p.sets]), ALL, ALL)

    def _ever(self, n: N.Node, *props: N.Prop, every: bool = False) -> None:
        """One clip of each property that has any, or `every` one: the engine asks whether it ever changes, or what it
        ever is, and what follows from that holds in every frame."""
        for prop in props:
            clips = self._track(n).get(prop.pid, ())
            for *_, c in clips if every else clips[:1]:
                self._clip(c, True, ALL, ALL)

    def _read(self, exprs, t: int, captured: int) -> None:
        """What `exprs` read at frame `t`, and at `captured` what they capture."""
        varying = [e for e in exprs if e.has_time]  # as a read does
        for e in () if len(varying) == len(exprs) else exprs:
            if not e.has_time:
                self._still_tables(e, t)
        if not varying:
            return
        if t != ALL and X.moments_made and (past := [e for e in varying if X.holds(e, X.AT)]):
            self._read(past, ALL, ALL)  # what an `ago` reads is of an earlier instant, which may itself vary
        walked = self._walked.get((t, captured))
        if walked is None:
            walked = self._walked[t, captured] = Graph()
        met, tables = len(walked.reads), len(walked.columns)
        for e in varying:
            walked.index(e)
        for c in walked.columns[tables:]:
            self.need(c.table, t)
        for r in walked.reads[met:]:
            at = captured if r.captured else t
            self.targets.append(r)
            if r.channel == "seen":
                self._seen(at)
            box = r.channel.endswith("_box")
            self.need(r.node, at, inside=box)
            if r.frame is not None:
                self.need(r.frame, at)
            if box:
                for n in self.drawings(r):
                    self.need(n, at, inside=True)

    def _still_tables(self, e: Expr, t: int) -> None:
        """The tables that an expression without a time reads, by a point of its own: a surface over a field of heights."""
        if e.op == Op.Const or id(e) in self._still:
            return
        self._still.add(id(e))
        for c in Graph([e]).columns:
            self.need(c.table, t)

    # -- a property's clips ----------------------------------------------------------------
    def _track(self, n: N.Node) -> dict:
        got = self._tracks.get(id(n))
        if got is None:
            got = self._tracks[id(n)] = {}
            for c in n._clips:
                got.setdefault(c.prop.pid, []).append((*self.frames[id(c.interval)], c))
        return got

    def _holding(self, n: N.Node, clips: list, t: int) -> None:
        """The clips of one property of `n` that can give its value at instant `t`: those that run
        there, and unless one ran before it, the last to have ended."""
        runs = False
        for x in clips:
            start, end, c = x
            if start <= t and (t < end or (c.additive and not c.release)):
                self._use(n, clips, x, t)
                runs = runs or (start < t and not c.additive)
        if not runs:
            self._ended(n, clips, t)

    def _ended(self, n: N.Node, clips: list, t: int, but: tuple | None = None) -> None:
        """The last clips to have ended at instant `t`, by (end, start) (`ClipIndex`), with those that
        start there and without them (the evaluator's states of an instant); none of them is `but`."""
        got = self._by_end.get(id(clips))
        if got is None:
            held = sorted((x for x in clips if not x[2].release and not x[2].additive), key=lambda x: (x[1], x[0]))
            got = self._by_end[id(clips)] = held, [(x[1], x[0]) for x in held]
        held, keys = got
        last = before = None  # the keys of the two
        for k in range(bisect_right(keys, (t, t)) - 1, -1, -1):
            if held[k] is but:
                continue
            last = keys[k] if last is None else last
            if before is None and keys[k][1] < t:
                before = keys[k]
            if keys[k] in (last, before):  # equal steps are one write
                self._use(n, clips, held[k], t)
            elif before is not None:
                break

    def _use(self, n: N.Node, clips: list, x: tuple, t: int) -> None:
        start, end, c = x
        whole = t < end or self._end(c) is c
        if self._clip(c, whole, t if t < end else end, start) and not c.additive:
            if c.kind != "tween" or isinstance(c.start, N.FromCurrent):
                self._starts.append((n, clips, x))
        if c.kind == "warp" or (isinstance(n, N.Morph) and start < t):
            self.need(n, start)  # its outline and place then; a morph's base paint is its progress's

    def _clip(self, c: N.Clip, whole: bool, t: int, captured: int) -> bool:
        """Needs `c`, and what it reads at frame `t`; False where that was asked before."""
        key = id(c), whole, t, captured
        if key in self._done:
            return False
        self._done.add(key)
        kept = self.clips.setdefault(id(c), [c, whole])
        kept[1] = kept[1] or whole
        src = c if whole else self._end(c)
        self._read(_exprs(src.start, src.end, src.rate, src.expr), t, captured)
        return True

    def _end(self, c: N.Clip) -> N.Clip:
        got = self._as_end.get(id(c))
        if got is None:
            got = self._as_end[id(c)] = c.ended() if isinstance(c, N.DeferredClip) else c
        return got

    def _hidden(self, n: N.Node) -> bool:
        """Whether `n` is certainly off all through the frame, or drawn with no opacity, and all under
        it with it (but for a light, which has none, and what cuts a group)."""
        return self._bounds.zero(n, N.Node.visible) or self._bounds.zero(n, N.Node.opacity)
