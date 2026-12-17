"""The value events between calls of the release loop, for fixed families.

calls._Loop already executes begin, the frame loop, finish and recursive resume.
Record the writes at the slots *between* its updater calls. In particular a
scene updater writing a play's subject runs after interpolation, whereas a
closure on a copy can write that very same original before interpolation.
Neither an item's interval nor priority between clips expresses this order.
"""

from __future__ import annotations

from dataclasses import dataclass, replace

import numpy as np

from palladion.mobject.animate import AnimationBuilder
from palladion.timeline.animation import Parallel, Sequential, Wait
from palladion.timeline.composition import AnimationGroup

from . import bake, calls
from .bake_copies import Endpoints, Transform, refused
from .creation import Create
from .fading import FadeIn, FadeOut
from .indication import Indicate
from .updaters import UpdaterRefused, _UpdaterItem, _events


@dataclass(frozen=True)
class _Event:
    phase: str
    item: object
    side: str | None
    progress: float = 0.0


class _Events(calls._Loop):
    """Calls and value events share one order, including zero calls at boundaries."""

    def __init__(self, compiler, schedule, kids):
        super().__init__(compiler, schedule, kids)
        self.order = {}

    def mark(self, phase, leaf, side, progress=0.0):
        if leaf.item in self.moves:
            self.order.setdefault(self.frame, []).append(_Event(phase, leaf.item, side, progress))

    def call(self, *args):
        super().call(*args)
        self.order.setdefault(self.frame, []).append(self.records[-1])

    def begin(self, a):
        self.mark("begin", a, "after")
        super().begin(a)

    def interpolate(self, a, alpha, j):
        self.mark("interpolate", a, self.side, alpha)
        super().interpolate(a, alpha, j)

    def finish(self, a):
        self.mark("finish", a, "before", 1.0)
        super().finish(a)
        if isinstance(a.item, FadeOut):
            self.mark("cleanup", a, "before")


class _Exact:
    """Only the fixed-family value events, never a second source of calls.

    Advance to k before taking the schedule's positive step. Starts at k
    follow that step and precede the schedule's new runs (dt zero).
    Keep only active spans, not a release trace of the scene.
    """

    def __init__(self, compiler, moves):
        self.starts = {}
        self.active = []
        for item in moves:
            a, b = bake._frames(compiler, item, "the animated subject")
            if b <= a:
                raise refused(item, "the motion has no advancing step")
            self.starts.setdefault(a, []).append((item, a, b))

    def at(self, k):
        advancing = [_Event("finish" if k == b else "interpolate", item, "before", (k - a) / (b - a))
                     for item, a, b in self.active]
        self.active = [span for span in self.active if k < span[2]]
        starting = self.starts.get(k, ())
        self.active.extend(starting)
        return advancing, [_Event("begin", item, "after") for item, _, _ in starting]


def _endpoints(item):
    """A translation is affine in the points, so blending the two *translations*
    is exact, including when an updater on a copy adds its own translation."""
    if item.lag_ratio:
        return None
    if type(item) is AnimationBuilder:
        shift = np.zeros(3)
        for method, args, kwargs in item._calls:
            if method != "shift" or kwargs:
                return None
            for v in args:
                if any(type(x) not in (float, int, np.float64, np.int64) for x in v):
                    return None
                shift += v
        return Endpoints(tuple(shift))
    if type(item) in (FadeIn, FadeOut) and not item.point_target and not item.reverse_rate_function \
            and type(item.scale_factor) in (int, float) and item.scale_factor > 0:
        vector = item.shift_vector
        if vector is None:
            vector = (0., 0., 0.)
        if len(vector) == 3 and all(type(x) in (float, int, np.float64, np.int64) for x in vector):
            entering = type(item) is FadeIn
            return Endpoints(tuple(-x if entering else x for x in vector), item.scale_factor, entering)
    return None


def _whole_play(compiler, item):
    """CE runs the copies until the longest sibling ends. A shorter exact
    leaf's list and clips end earlier, so it cannot own those calls."""
    root = compiler.root_child(item)
    if root is item:
        return True
    return (type(root) is Parallel and
            bake._frames(compiler, item, "the animated subject") == bake._frames(compiler, root, "the play"))


def _fixed_centers(moves, blocked):
    """Leave families needing a second, moving center to ordinary playback.

    The authoring box used by a scaled fade is valid only before the
    family's first motion. Do not try to capture a different center just
    because a completely unrelated updater made the scene bake. A call
    actually reaching such a play still meets the ordinary read/write or
    hold check. Exclude the whole connected family, not unrelated plays.
    """
    families = {it: {id(h.node) for h in it.mobject.get_family() if h.node is not None} for it in moves}
    moved = set()
    for it, endpoints in moves.items():
        if endpoints.scale != 1 and moved.intersection(families[it]):
            blocked.update(families[it])
        moved.update(families[it])
    if not blocked:
        return moves
    while True:
        n = len(blocked)
        for nodes in families.values():
            if blocked.intersection(nodes):
                blocked.update(nodes)
        if n == len(blocked):
            break
    return {it: spec for it, spec in moves.items() if not blocked.intersection(families[it])}


def record(compiler, plan):
    """Use the existing loop unchanged outside the closed set of supported plays."""
    kids = calls.root_children(compiler)
    moves, blocked = {}, set()
    special = any(r.handle.node is None for r in plan.runs)
    for h in plan.handles:
        last = next((e.kind for e in reversed(_events(h)) if e.kind in ("suspend", "resume")), None)
        special |= last == "suspend"
    for it in kids:
        if isinstance(it, _UpdaterItem) and it.kind in ("suspend", "resume", "remove"):
            special |= it.kind == "suspend"
            continue
        if type(it) is AnimationGroup and all(type(a) is Wait for a in it.animations):
            return bake._Loop(compiler, plan).run()
        if type(it) is Wait:
            continue
        leaves = it.items if type(it) is Parallel else (it,)
        for a in leaves:
            if type(a) not in (AnimationBuilder, FadeIn, FadeOut, Create, Indicate) or \
                    a.length[0] != "fixed" or a.run_time <= 0 or a._at is not None or a._until is not None:
                return _External(compiler, plan).run()
            # Do not invent an interpolation rule for a separate receiver.
            # Its compiled clips and the ordinary bake's checks still apply.
            offset = None if type(a) in (Create, Indicate) else _endpoints(a)
            if offset is not None and _whole_play(compiler, a):
                moves[a] = offset
            else:
                blocked.update(id(h.node) for h in a.mobject.get_family() if h.node is not None)
    if moves:
        moves = _fixed_centers(moves, blocked)
        if not moves:
            return _External(compiler, plan).run()
    elif blocked:
        return _External(compiler, plan).run()
    elif not special:
        return bake._Loop(compiler, plan).run()
    if compiler.frame_clock != "manim" and type(compiler.root_item) is not Sequential:
        return bake._Loop(compiler, plan).run()
    return _Loop(compiler, plan, moves).run()


class _Reads:
    """Remember which animated original positions a call actually observed.

    The bake owns a value inside a replaced clip. Elsewhere it is the ordinary
    animation that must draw the exact value given to the call. We cannot
    distinguish the two at read time: the same call can read, then write.
    """

    def __init__(self, loop):
        self.loop = loop
        self.working = loop.working
        self.observed = {}
        # Use the evaluator's interpolation, not a second computation in
        # Python: the two rate functions round differently even for a shift.
        w = self.working
        self.plain = bake._Working(w.compiler, w.compiled)
        self.plain.evaluation, self.plain.positions = w.evaluation, w.positions
        self.plain.written = w.written

    def __getattr__(self, name):
        return getattr(self.working, name)

    def read(self, node, prop):
        w = self.working
        value = w.read(node, prop)
        key = id(node), prop
        if value is not None and prop == "translation" and id(node) in self.loop.animated and key in w.values:
            moves = self.loop.animated[id(node)]
            if key not in w.written and all(type(it) is AnimationBuilder and it not in self.loop.copied
                                            for it in moves):
                p = self.plain
                p.frame, p.phase, p.side, p.reader = w.frame, w.phase, w.side, w.reader
                # An ordinary shift is still the compiler's clip. A local
                # interpolation does not prove what it shows between writes.
                p.why.pop(key, None)
                got = p.serve(node, prop)
                if got is None:
                    why = p.why.get(key)
                    head = f"{w.reader} reads {prop} of {bake._node_text(node)}"
                    if getattr(why, "cause", None) == "merged-wait":
                        message = (f"{head}, but {why}. Insert Wait(1 / fps) between the two plays. "
                                   "This delays the second play and everything after it by one frame; "
                                   "the scene runs one frame longer than the original in Manim.")
                    else:
                        if why is not None:
                            w.why[key] = why
                        message = bake._animated_read(head, node=node, prop=prop)
                    raise bake._diagnostic("BAKE_ANIMATED_READ", message, bake._author_site())
                return got
            self.observed[key, w.frame, w.phase, value] = node
        return value

    def checks(self, tracks):
        covered = {}
        for t in tracks:
            key = id(self.loop.p.by_index[t.node]), t.prop
            covered.setdefault(key, []).append(t.frames)
        for sample in self.plain.log.values():
            key = id(self.plain.evaluation.order[sample.node]), sample.prop
            if not any(a <= sample.frame <= b for a, b in covered.get(key, ())):
                yield sample
        for (key, frame, phase, value), node in self.observed.items():
            if any(a <= frame <= b for a, b in covered.get(key, ())):
                continue
            _, position = self.working.positions[id(node)]
            yield bake.Served(position, bake._node_text(node), key[1], frame,
                              phase, "right", frame, bake._canon(value))


class _Builder(bake.Builder):
    """Writes on a play's copies stay private. Only interpolation publishes them."""

    def __init__(self, loop):
        super().__init__(loop.working, loop._targets, loop.p.handles)
        self.loop = loop
        self.per_frame = True

    def call(self, handle, steps, frame, *rest):
        writes = super().call(handle, steps, frame, *rest)
        original = {}
        for key, (node, value) in writes.items():
            target = self.loop.private.get(key[0])
            if target is None and key[0] in self.source.scratch:
                self.source.write(node, key[1], value, frame)
                continue
            if target is None:
                original[key] = (node, value)
                continue
            self.source.write(node, key[1], value, frame)
            real, role = target
            if real is not None and role != "target":
                self.loop.claim(real, key[1], self.origin(key), frame)
        return original


def _published(loop, track, spans):
    """Verify the actual draw, after the scene's last call at each instant.

    A private copy can have several different values within a single frame.
    The package only publishes the channel on the original node, and at the
    end boundary the following play can already have replaced that value.
    """
    node = loop.p.by_index[track.node]
    lo, hi = track.frames
    for start, end in spans:
        for k in range(max(start, lo), min(end, hi + 1)):
            _, position = loop.working.positions[id(node)]
            yield bake.Served(position, bake._node_text(node), track.prop,
                              k, bake.FRAME, "right", k, track.values[k - lo])


class _External(bake._Loop):
    """No live copy on a plain fade: only its changed poses need a snapshot.

    Keep the default clock's call order intact. The ordinary SDK clip
    draws opacity. Manim replaces geometry from its starting copy before
    each scene pass, even though neither copy changes that geometry.
    Capture a channel before its first write and restore it on each
    following frame, including the cleanup instant. Nothing on another
    receiver needs a capture.
    """

    def __init__(self, compiler, plan):
        super().__init__(compiler, plan)
        self.snapshots = {}
        self.spans = {}
        self.working.scratch = {}
        self.private = {}
        self.builder = _Builder(self)

    def _frame_calls(self, k, windows):
        for key, (node, value, end) in tuple(self.snapshots.items()):
            if k > end:
                del self.snapshots[key]
            else:
                self.working.write(node, key[1], value, k)
        return super()._frame_calls(k, windows)

    def _targets(self, targets, origin):
        run, k = self.current
        remaining = {}
        for key, node in targets.items():
            if key[0] in self.working.scratch:
                continue
            if key in self.snapshots:
                continue
            plays = [(a, b, it) for a, b, it, ids in self.plays if a <= k <= b and key[0] in ids]
            if len(plays) == 1 and key[1] in ("translation", "rotation", "angle", "scale"):
                a, b, item = plays[0]
                if type(item) in (FadeIn, FadeOut) and _whole_play(self.compiler, item) and \
                        item.shift_vector is None and not item.point_target and \
                        type(item.scale_factor) in (float, int) and item.scale_factor == 1 and not node.clips(key[1]):
                    current = self.working._read(node, key[1])
                    if current is not None:
                        self.snapshots[key] = node, current, b
                        self.spans.setdefault(key, []).append((a, b))
                        continue
            remaining[key] = node
        super()._targets(remaining, origin)
        # Restoring a snapshot does not execute the play's boundary.
        if self.snapshots:
            self._refuse_merged_write({key: n for key, n in targets.items() if key in self.snapshots}, origin, k)

    def _samples(self):
        samples = super()._samples()
        served = list(samples.served)
        for t in samples.tracks:
            key = id(self.p.by_index[t.node]), t.prop
            served.extend(_published(self, t, self.spans.get(key, ())))
        return replace(samples, served=tuple(served))


class _Loop(bake._Loop):
    def __init__(self, compiler, plan, moves):
        super().__init__(compiler, plan)
        self.private = {}
        self.working.scratch = {}
        self.builder = _Builder(self)
        self.builder.source = self.reads = _Reads(self)
        self.moves = moves
        self.transforms = {}
        self.left = {}
        self.animated = {}
        for it in moves:
            for m in it.mobject.get_family():
                if m.node is not None:
                    self.animated.setdefault(id(m.node), []).append(it)
        self.indices = {x: i for i, x in enumerate(compiler.items)}
        if compiler.frame_clock != "manim":
            self.exact = _Exact(compiler, moves)
            self.copied = set()
            return
        self.exact = None

        def producer(c, schedule, kids):
            loop = _Events(c, schedule, kids)
            loop.moves = moves
            self.events = loop
            return loop

        self.trace = calls._Trace(plan.sched, loop_type=producer)
        self.copied = {r.bound.play for r in self.trace.records if r.bound is not r.handle}
        if self.events.lists_stopped:
            raise UpdaterRefused("The scene list is unknown during a baked play. Keep the family on the scene "
                                 "from before the play until it ends; this can change what is drawn.")

    def _frame_calls(self, k, windows):
        if self.exact is not None:
            scheduled = super()._frame_calls(k, windows)
            cut = next((i for i, (_, c) in enumerate(scheduled) if c.phase == bake.FIRST_FRAME), len(scheduled))
            advances, starts = self.exact.at(k)
            self.order = advances + starts
            return ([(None, e) for e in advances] + scheduled[:cut] +
                    [(None, e) for e in starts] + scheduled[cut:])
        ans = []
        scheduled = iter(self.trace.frames.get(k, ()))
        self.order = self.events.order.get(k, ())
        for e in self.order:
            if isinstance(e, _Event):
                ans.append((None, e))
            else:
                rc = next(scheduled, None)
                if rc is None or rc[1].bound is not e.bound:
                    raise UpdaterRefused("An updater runs outside its attachment. Attach it before the first play "
                                         "and keep it until the last one; this changes when it runs.")
                if self._due(rc[1]):
                    ans.append(rc)
        return ans

    def _calls(self, events, index, k, side):
        start = 0
        for j, (run, e) in enumerate(events):
            if run is not None:
                continue
            super()._calls(events[start:j], index, k, side)
            self.working.side = side
            if e.phase == "begin":
                t = self.transforms[e.item] = Transform(self, e.item, self.moves[e.item])
                # The ending track's endpoint feeds the next play. It must
                # not contain progress(0) of the *new* play (possibly nonzero).
                for node, value in t.original.items():
                    self.left[id(node), "translation", k] = value
                if e.item in self.copied:
                    for _, role, _ in self._roles(e.item):
                        t.make(role)
            self.transforms[e.item].interpolate(e.progress)
            start = j + 1
        super()._calls(events[start:], index, k, side)

    def _roles(self, item):
        from . import live_copies
        return live_copies.TABLE[live_copies.manim_name(item)].copies

    def _bound(self, run, c, steps, frame):
        if self.exact is not None:
            # There is no copy pass on exact. Keep its hold stop before
            # even asking a held updater for values on a moving subject.
            self._refuse_held(run, frame)
        if c.bound is run.handle:
            return run.handle, steps
        if c.bound.play not in self.moves:
            return super()._bound(run, c, steps, frame)
        return self.transforms[c.bound.play].bind(c.bound, run, steps)

    def _held(self, run):
        from .schedule import suspenders

        if self.exact is not None:
            return super()._held(run)
        for node in run.handle.family_nodes():
            if any(it not in self.moves for it, _ in suspenders(self.compiler, node)):
                return super()._held(run)
        return None

    def _targets(self, targets, origin):
        run, k = self.current
        lo, hi = self.frames[self.index[id(run)]]
        remaining = {}
        for (nid, prop), node in targets.items():
            orig, _ = self.private.get(nid, (node, None))
            if orig is None or nid in self.working.scratch:
                continue
            # A window ending at begin only supplies the initial value; it
            # doesn't need the play to carry that channel on a copy.
            for it in self.animated.get(id(orig), ()):
                a, b = bake._frames(self.compiler, it, "the animated subject")
                if b <= lo or hi <= a:
                    continue
                if prop != "translation":
                    raise refused(it, f"the play's copies do not yet carry {prop}")
            if nid not in self.private and any(a <= k <= b and nid in ids and it not in self.moves
                                               for a, b, it, ids in self.plays):
                remaining[nid, prop] = node
        self._refuse_live_object(remaining, run, origin, k)
        # At a join, exempt only subjects whose touching plays are in
        # this frame's value-event stream. Another, identical shift can
        # be left to ordinary playback by a later play on its family.
        if targets and len(edges := self._edges().get(k, ())) > 1:
            executed = {id(e.item) for e in self.order
                        if isinstance(e, _Event) and e.phase in ("begin", "finish")}
            unchecked = {key: n for key, n in targets.items()
                         if any(key[0] in ids and id(it) not in executed for it, ids, _, _ in edges)}
            self._refuse_merged_write(unchecked, origin, k)

    def claim(self, node, prop, fn, frame):
        run, _ = self.current
        i = self.index[id(run)]
        key = id(node), prop
        self.writers.setdefault(key, set()).add(i)
        self.sites[key] = bake._site(fn)
        if key not in self.window_of:
            self._first_write(node, key, frame, fn, self.frames[i])
            self.window_of[key] = self.frames[i]

    def _first_write(self, node, key, k, fn, window):
        if key[0] not in self.animated or key[1] != "translation":
            return super()._first_write(node, key, k, fn, window)
        hist = self.history.setdefault(key, {})
        for j in range(window[0], k):
            if j not in hist:
                hist[j] = tuple(node.base(key[1]))

    def _samples(self):
        samples = super()._samples()
        tracks = []
        served = list(samples.served)
        for t in samples.tracks:
            node = self.p.by_index[t.node]
            live = []
            for it in self.animated.get(id(node), ()):
                a, b = bake._frames(self.compiler, it, "the animated subject")
                if b <= t.frames[0] or a >= t.frames[1]:
                    continue
                if not (t.frames[0] <= a and b <= t.frames[1]):
                    raise refused(it, "the updater covers only part of the play")
                live.append((self.indices[it], a, b))
            endpoint = self.left.get((id(node), t.prop, t.frames[1]))
            values = t.values if endpoint is None else (*t.values[:-1], endpoint)
            tracks.append(replace(t, live=tuple(live), values=values))
            served.extend(_published(self, tracks[-1], ((a, b) for _, a, b in live)))
        served.extend(self.reads.checks(tracks))
        return replace(samples, tracks=tuple(tracks), served=tuple(served))
