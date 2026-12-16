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
from palladion.timeline.animation import Sequential, Wait
from palladion.timeline.composition import AnimationGroup
from palladion.timeline.run import Unknown

from . import bake, calls
from .bake_copies import Transform, refused
from .fading import FadeIn, FadeOut
from .updaters import UpdaterRefused, _UpdaterItem, _events, _takes_dt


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
        if type(leaf.item) in (AnimationBuilder, FadeIn, FadeOut):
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


class _Clock:
    """The release producer on the default clock: use the solved child boundaries.

    The compiler's dt declarations are Manim-clock only. A wait is active
    exactly when a time-based updater is on the scene list at its entry.
    """

    def __init__(self, events, compiler):
        self.events, self.compiler = events, compiler

    def __getattr__(self, name):
        return getattr(self.compiler, name)

    def static(self, child):
        e = self.events
        on = e.sl.get_mobject_family_members()
        return not any(_takes_dt(fn) for k, fns in e.ups.items() if k in on for fn in fns)

    def frames(self, child):
        a, b = bake._frames(self.compiler, child, "a play or wait")
        if a != self.events.frame:
            raise refused(child, "the play does not start at the release boundary")
        return b - a


def _shift(item):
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
        return tuple(shift)
    if type(item) in (FadeIn, FadeOut) and item.shift_vector is None and not item.point_target \
            and type(item.scale_factor) in (int, float) and item.scale_factor == 1:
        return (0., 0., 0.)
    return None


def record(compiler, plan):
    """Use the existing loop unchanged outside the closed set of supported plays."""
    kids = calls.root_children(compiler)
    moves = {}
    special = any(r.handle.node is None for r in plan.runs)
    special |= any(e.kind == "suspend" for h in plan.handles for e in _events(h))
    for it in kids:
        if isinstance(it, _UpdaterItem) and it.kind in ("suspend", "resume", "remove"):
            special = True
            continue
        if type(it) is AnimationGroup and all(type(a) is Wait for a in it.animations):
            # No value events, just a flag. Use the release-run proof for the
            # form and the producer for every resume and dt-zero round.
            if compiler.frame_clock != "manim" and any(
                    isinstance(compiler.release_calls(r.handle).original, Unknown) for r in plan.runs):
                return bake._Loop(compiler, plan).run()
            special = True
            continue
        if type(it) is Wait:
            continue
        if type(it) not in (AnimationBuilder, FadeIn, FadeOut) or it.length[0] != "fixed" or it.run_time <= 0:
            return bake._Loop(compiler, plan).run()
        offset = _shift(it)
        if offset is None:
            return bake._Loop(compiler, plan).run()
        moves[it] = offset
    if not moves and not special:
        return bake._Loop(compiler, plan).run()
    if compiler.frame_clock != "manim" and type(compiler.root_item) is not Sequential:
        return bake._Loop(compiler, plan).run()
    return _Loop(compiler, plan, moves).run()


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


class _Loop(bake._Loop):
    def __init__(self, compiler, plan, moves):
        super().__init__(compiler, plan)
        self.private = {}
        self.working.scratch = {}
        self.builder = _Builder(self)
        self.moves = moves
        self.transforms = {}
        self.left = {}
        self.animated = {}
        for it in moves:
            for m in it.mobject.get_family():
                if m.node is not None:
                    self.animated.setdefault(id(m.node), []).append(it)
        self.indices = {x: i for i, x in enumerate(compiler.items)}

        def producer(c, schedule, kids):
            loop = _Events(c, schedule, kids)
            if c.frame_clock != "manim":
                loop.c = _Clock(loop, c)
            self.events = loop
            return loop

        self.trace = calls._Trace(plan.sched, loop_type=producer)
        self.copied = {r.bound.play for r in self.trace.records if r.bound is not r.handle}
        if self.events.lists_stopped:
            raise UpdaterRefused("The scene list is unknown during a baked play. Keep the family on the scene "
                                 "from before the play until it ends; this can change what is drawn.")

    def _frame_calls(self, k, windows):
        ans = []
        scheduled = iter(self.trace.frames.get(k, ()))
        for e in self.events.order.get(k, ()):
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
                for node, value in t.start.items():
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
        if c.bound is run.handle:
            return run.handle, steps
        return self.transforms[c.bound.play].bind(c.bound, run, steps)

    def _held(self, run):
        # The producer already suppressed calls on a suspended original. It
        # still includes recursive resume, the after-loop pass and copy calls.
        return None

    def _targets(self, targets, origin):
        for (nid, prop), node in targets.items():
            orig, _ = self.private.get(nid, (node, None))
            if orig is not None and id(orig) in self.animated and prop != "translation":
                raise refused(self.animated[id(orig)][0], f"the play's copies do not yet carry {prop}")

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
        return replace(samples, tracks=tuple(tracks))
