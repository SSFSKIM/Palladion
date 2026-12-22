"""The wire of one frame (`compile.wire`'s `at`), for a picture while a scene is being changed.

The compile decides everything over the whole timeline, as always: the order of events, who is
on the scene, what is held. Then, instead of every node and clip, it writes those that the frame
at `at` reaches. The rest of the compile, the wire, the build and the frame then handle only
those, and a clip's functions are traced only where one is read (`core.nodes.deferring`).

**What a frame reaches.** `Reached` follows the evaluator's own rule (`ClipGraph::in_force`,
cpp/eval/src/captures.cpp), backwards from what shows at the frame: of a property's clips, the
one that runs there, else the last that ended and holds, and what that one starts from; every
read of an expression at the instant it is taken (a captured one at its clip's start); a morph's
source and target at its two ends. What depends on every frame before it (a step, a spring, a
trail, a layout with its poses) is taken whole. A clip that has ended is written as its end
(`DeferredClip.ended`).

**What is left to the whole compile.** The passes that only refuse or warn (`CHECKS`), and any
error in what the frame does not reach. So a caller compiles the whole scene after it, and that
one's answer stands: the runner asks for the same frame again, whose render key (a hash of the
values drawn) finds the picture made here, or replaces it."""

from __future__ import annotations

from palladion.core import nodes as N
from palladion.core import timing as T
from palladion.expr import Expr, Op

from . import solve

CHECKS = ("_f1_cowrites", "_f1_counts", "_guard", "_check_stretches", "_check_tilts", "_check_clocked",
          "_check_member_turns", "_check_conditioning", "_refuse_following_functions", "never_on_screen", "check_solve")

ALL = -1  # as an instant: every one of the timeline


def _left(*_args) -> None:
    """A check left to the whole compile."""


class OneFrame:
    """The compile's one frame, at `at` seconds."""

    def __init__(self, compiler, at):
        self.compiler, self.at = compiler, at  # a Fraction
        for name in CHECKS:
            setattr(compiler, name, _left)

    def reads(self) -> list:
        """The read targets of what the frame reaches (`PresenceMixin.trackers`)."""
        c = self.compiler
        frames, end = _frames(c.core)
        lens = c.__dict__.get("lens")
        self.reached = Reached(c.core, frames, min(int(self.at * c.core.frame_rate), end - 1),
                               () if lens is None else lens._versions)
        self.reached.shown()
        view = c.s.__dict__.get("_view")  # the camera's group: whether it moves at all is read from its clips
        if view is not None:
            self.reached.need(view, ALL)
        self.reached.run()
        return self.reached.targets

    def leave_the_rest(self) -> None:
        """Takes out of the scene's tree what the frame does not reach; the compile's
        transaction puts it back."""
        r, core = self.reached, self.compiler.core
        for root in (core.root, self.compiler.s.__dict__.get("_view")):
            stack = [] if root is None else [root]
            while stack:
                n = stack.pop()
                n.children = [c for c in n.children if id(c) in r.nodes]
                n._clips = [r.written(c) for c in n._clips if id(c) in r.clips]
                stack.extend(n.children)
        core._layout_poses = [p for p in core._layout_poses if id(p.container) in r.nodes]


def _frames(core) -> tuple[dict, int]:
    """`id(interval) -> (start, end)` in frames, and the scene's length: the sums where every
    length is a fixed number of frames and nothing pins one, else the build's solve."""
    got, f = {}, core.frame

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

    if core.timeline is not None and not core._constraints:
        try:
            end = walk(core.timeline, 0)
            if len(got) == len(core._intervals):
                return got, end
        except ValueError:
            pass
    solved = solve.solved_frames(core.timing_wire())
    return {id(iv): x for iv, x in zip(core._intervals, solved.intervals, strict=True)}, solved.frames


def _exprs(*values) -> list:
    out, stack = [], list(values)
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
    """What frame `at` of `core`'s scene needs: `nodes`, and `clips`, each whole or as its end."""

    def __init__(self, core, frames: dict, at: int, versions):
        self.core, self.frames, self.at, self.versions = core, frames, at, versions
        self.nodes: dict[int, N.Node] = {}
        self.clips: dict[int, list] = {}  # id(clip) -> [the clip, whether it is needed whole]
        self.targets: list = []  # the reads met
        self._ends: dict[int, N.Clip] = {}  # id(clip) -> the clip as its end
        self._tracks: dict[int, dict] = {}  # id(node) -> property id -> its clips as (start, end, clip)
        self._done: set = set()
        self._held: list = []  # expressions asked, kept alive for their ids
        self._todo: list = []
        self._poses: dict[int, list] = {}
        for p in core._layout_poses:
            for n in (p.container, *(s[0] for s in p.sets)):
                self._poses.setdefault(id(n), []).append(p)

    def shown(self) -> None:
        """Needs every node that may show at the frame."""
        stack = [self.core.root]
        while stack:
            n = stack.pop()
            if n is self.core.root or not self._hidden(n):
                self.need(n, self.at)
                stack.extend(n.children)

    def need(self, n: N.Node, t: int, inside: bool = False) -> None:
        """`n` at frame `t`; with `inside`, everything under it too (what a box covers)."""
        self._todo.append((n, t, inside))

    def run(self) -> None:
        while self._todo:
            n, t, inside = self._todo.pop()
            key = id(n), t, inside
            if key in self._done:
                continue
            self._done.add(key)
            self._node(n, t)
            if inside:
                self._todo.extend((c, t, True) for c in n.children)

    def written(self, clip: N.Clip) -> N.Clip:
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
        if isinstance(n, (N.Text, N.Equation)):  # a glyph node takes its ink from the text it is in
            for c in n.children:
                self.need(c, t)
        tracks = self._track(n)
        if first:
            self._whole(n)
            shows = tracks.get(N.Node.visible.pid)
            if shows and t != self.at:  # a node read at another instant still shows, or not, at the frame
                self._holding(shows, self.at)
        for clips in tracks.values():
            if t == ALL or any(c.kind in ("step", "spring") for *_, c in clips):
                for start, _, c in clips:
                    if t == ALL or start <= self.at:
                        self._clip(c, True, ALL, ALL)
            else:
                self._holding(clips, t)

    def _whole(self, n: N.Node) -> None:
        """What `n` takes over the whole timeline, or at instants of its own."""
        from .trails import TraceNode

        if isinstance(n, N.Morph):
            start, end = self.frames[id(n.during)]
            self.need(n.source, start)
            self.need(n.target, end)
        if isinstance(n, N.StepTrail):
            self.need(n.holder, ALL)
        if isinstance(n, (N._Container, TraceNode)):
            for c in n.children:
                self.need(c, ALL, inside=True)
        if isinstance(n, N._Container):
            self._read(_exprs(*(getattr(n, m) for m in N.LAYOUT_TABLES[n.TABLE])), ALL, ALL)
        if n.layout_item:
            self._read(_exprs(n.layout_item), ALL, ALL)
        if n.avoid is not None:
            self.need(n, ALL)
            for o in n.avoid.obstacles:
                self.need(o, ALL, inside=True)
        for p in self._poses.get(id(n), ()):
            self.need(p.container, ALL, inside=True)
            self._read(_exprs(p.rate, [members for _, _, members in p.sets]), ALL, ALL)

    def _read(self, exprs, t: int, captured: int) -> None:
        """What `exprs` read at frame `t`, and at `captured` what they capture."""
        self._held.extend(exprs)
        stack = list(exprs)
        while stack:
            e = stack.pop()
            key = id(e), t, captured, None
            if key in self._done:
                continue
            self._done.add(key)
            stack.extend(e.args)
            if e.op != Op.Read:
                continue
            r = e.owner
            at = captured if r.captured else t
            self.targets.append(r)
            box = r.channel.endswith("_box")
            self.need(r.node, at, inside=box)
            if r.frame is not None:
                self.need(r.frame, at)
            if box and self.versions and hasattr(r, "role"):  # which drawing a live box reads is chosen later
                for version in (v for vs in self.versions.values() for v in vs):
                    for n in (*(d.node for d in version.drawings), *(h.node for h in version.displayed)):
                        if n is not None:
                            self.need(n, at, inside=True)

    # -- a property's clips ----------------------------------------------------------------
    def _track(self, n: N.Node) -> dict:
        got = self._tracks.get(id(n))
        if got is None:
            got = self._tracks[id(n)] = {}
            for c in n._clips:
                got.setdefault(c.prop.pid, []).append((*self.frames[id(c.interval)], c))
        return got

    def _holding(self, clips: list, t: int, but: tuple | None = None) -> None:
        """The clips of one property, `but` excepted, that can give its value at instant `t`: all that
        run there, and the last to have ended, by (end, start) (`ClipIndex`), with those that start
        there and without them (the evaluator's three states of an instant)."""
        ended: list = [((-1, -1), []), ((-1, -1), [])]
        for x in clips:
            start, end, c = x
            if start > t or x is but:
                continue
            if t < end or (c.additive and not c.release):
                self._use(clips, x, t)
            elif not c.release:
                for k in range(2 if start < t else 1):
                    if (end, start) > ended[k][0]:
                        ended[k] = (end, start), [x]
                    elif (end, start) == ended[k][0]:  # equal steps: one write
                        ended[k][1].append(x)
        for _, held in ended:
            for x in held:
                self._use(clips, x, t)

    def _use(self, clips: list, x: tuple, t: int) -> None:
        start, end, c = x
        whole = t < end or self._end(c) is c
        if self._clip(c, whole, t if t < end else end, start) and not c.additive:
            if c.kind != "tween" or isinstance(c.start, N.FromCurrent):
                self._holding(clips, start, x)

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
        got = self._ends.get(id(c))
        if got is None:
            got = self._ends[id(c)] = c.ended() if isinstance(c, N.DeferredClip) else c
        return got

    def _hidden(self, n: N.Node) -> bool:
        """Whether `n` is certainly off at the frame, by a number."""
        last = None
        for start, end, c in self._track(n).get(N.Node.visible.pid, ()):
            if start > self.at or (c.release and end <= self.at):
                continue
            if end > self.at or c.additive:
                return False
            if last is None or (end, start) >= last[:2]:
                last = end, start, c
        if last is None:
            v = n._props.get(N.Node.visible.pid)
        else:
            c = self._end(last[2])
            if c.rate is not None:
                return False
            v = c.end if c.kind == "tween" else c.expr
        if v is None or isinstance(v, N.FromCurrent):
            return False
        x = v[0]
        return (x.value if x.op == Op.Const else None) == 0.0 if isinstance(x, Expr) else x == 0.0
