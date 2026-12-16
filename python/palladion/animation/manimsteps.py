"""Traced updaters under `Scene(frame_clock="manim")`: their step clips written from the calls
Manim makes (C3 AD13; V5's emitter head 2, cuts C2 to C4, on the producer `calls`).

The plan traces a handle's updaters together with `dt` as a parameter (`dt_param`), so each
write's step is a function of the value and of `dt`. The producer (`calls`) executes the
release's loop and records every call: its frame, its `dt` (Manim's double) and what it is
bound to. Here those records become step clips, per written property:

- **One clip per root child of positive length** whose frames hold a call, over the child
  (`[c, e]`, e the next child's first frame). Its samples 1 .. N - 1 are the child's frames
  after its first; each applies that frame's calls with Manim's `dt`, written from the clip's
  elapsed time as the release computes it (`manim_dt`: `j·T − (j − 1)·T`, the `np.arange`
  difference, bit for bit). Its last sample is the next child's first frame, where every call
  Manim makes falls at `dt` 0 (a finish's, the call after the loop, the body's, a non-static
  wait's entry call and the next child's first call), applied in order: several calls compose
  into one sample. A child where only its last frame holds calls (a static wait before a
  play) gets a clip over that frame alone, so the node stays static over the rest.
- **Calls at a frame that no clip ends on** (an attachment at the scene's start, a clip over
  the frame before taken by another writer) are the first-call forms: at frame 0 the base takes
  them where they give numbers (form 2); elsewhere a one-frame clip ending on the frame (form
  1, above); and at frame 0 where they give no numbers, or where another clip writes the property
  over the frame before (an ending play), a clip of no length at the instant (form 3), which
  the engine applies after the clips ending there and before the frame is shown, as Manim does.

Refused here by name: a call on a copy of the handle (an updater Manim runs on a play's copies),
a call of some of a handle's updaters only (`call_updater=True` beside others), calls that differ
from frame to frame within a child, a write that reads another property its updaters
write where Manim calls them more than once at a frame, and a read between two objects'
updaters called at one frame that the engine's order does not give as Manim's
(`_refuse_reads_between`)."""

from __future__ import annotations

from palladion.expr import Expr, eq, floor, lift, param, substitute, where

# The parameter a traced updater's `dt` is, until a step gives it Manim's value: far above
# the step state's own parameters (`Node.step`: the value's components, progress, elapsed,
# the frame period), which a property of any size leaves below it.
DT_SLOT = 1 << 30


HELD = 1 << 29  # the stand-ins for a call's value in `apply`, HELD + k for component k


def dt_param() -> Expr:
    """What a traced updater is given as `dt` under Manim's frame clock."""
    return param(DT_SLOT)


def manim_dt(s):
    """Manim's `dt` at the sample being stepped, from the clip's elapsed time: `t_j − t_{j−1}`
    with `t_j = j·T` over the child's frames (`scene.py:1088`, `np.arange`), j the sample."""
    j = floor(s.elapsed / s.dt + 0.5)
    return j * s.dt - (j - 1) * s.dt


def _at(values: tuple, dt) -> tuple:
    """`values` with the traced `dt` given (`dt`: an expression or a number)."""
    return tuple(substitute([v], {DT_SLOT: dt})[0] if isinstance(v, Expr) else v for v in values)


class _State:
    """What a write's step reads of a step state: its value (`Write.step`)."""

    def __init__(self, value):
        self.value = tuple(value)


GEOMETRY = ("translation", "rotation", "angle", "scale", "geometry", "trim_start", "trim_end", "morph_progress",
            "choice")  # the properties that move where a node is or what its box covers


def apply(w, value: tuple, dt, start: tuple | None = None) -> tuple:
    """One call's write `w` from `value`, with `dt` (None: the updaters take none). In a step
    clip a read reads the frame before, which is what a frame's first call reads; each later call
    of the frame reads what the call before it wrote. So a read of the written property itself
    (`m.get_value()`) reads `value`; and for a translation write, from `start` (the frame's
    value before its first call), a read of where the node is (its world transform's translation
    column, or its box) is moved by what the calls so far moved it: the change of translation
    taken through the parent's transform. `_refuse_reads_among` refuses what this does not
    cover (the node turned, scaled or reshaped by the run, or a node above or inside it written)."""
    from palladion.expr import replace_leaves
    from palladion.ir.schema_fb import ExprOp as Op

    pid = w.node._prop(w.prop).pid
    moves = w.prop == "translation" and start is not None and value is not start
    shifts: dict = {}  # id(frame) -> the move in that frame's coordinates
    # The step is taken from stand-ins for `value`, its own reads replaced, and only then given
    # `value`: the reads inside `value` (the calls before, which read the frame before) stay.
    held = tuple(param(HELD + k) for k in range(len(value)))

    def moved(frame) -> tuple:
        if id(frame) not in shifts:
            delta = tuple(h - lift(b) for h, b in zip(held, start, strict=True))
            parent = w.node.parent
            if parent is None or frame is parent:
                shifts[id(frame)] = delta
            else:  # column-major: element 4·j + i is row i of column j
                shifts[id(frame)] = tuple(sum((parent.read_world(4 * j + i, frame=frame) * delta[j] for j in range(3)),
                                              lift(0.0)) for i in range(3))
        return shifts[id(frame)]

    def own(e):
        t = e.owner if e.op == Op.Read else None
        if t is None or t.node is not w.node or t.captured:
            return None
        if t.channel == "property":
            return held[t.component] if t.property == pid else None
        if not moves or t.frame is w.node:  # in its own coordinates a node's translation moves nothing
            return None
        if t.channel == "world" and 12 <= t.component < 15:
            return e + moved(t.frame)[t.component - 12]
        if t.channel in ("anchor_box", "points_box"):
            return e + moved(t.frame)[t.component % 3]  # a moved set's box moves by the same vector
        return None

    out = tuple(w.step(_State(held)))
    exprs = [i for i, x in enumerate(out) if isinstance(x, Expr)]
    if exprs:
        got = replace_leaves([out[i] for i in exprs], own)
        got = substitute(got, {HELD + k: v for k, v in enumerate(value)})
        out = tuple(got[exprs.index(i)] if i in exprs else x for i, x in enumerate(out))
    return _at(out, 0.0 if dt is None else dt)


def _where(cond, a: tuple, b: tuple) -> tuple:
    return tuple(where(cond, lift(x), lift(y)) for x, y in zip(a, b, strict=True))


# -- the calls, by frame and property ----------------------------------------------------------

class _Op:
    """One call of a run's updaters at a frame: `pw` the run's planned write of the property,
    `dt` Manim's (None where no updater of the call takes one)."""

    __slots__ = ("pw", "dt")

    def __init__(self, pw, dt):
        self.pw, self.dt = pw, dt


def _passes(records: list, made_at_line, frame: int) -> list:
    """`(run, dt)` for each call of a run's updaters at one frame, in Manim's order: the run's
    consecutive calls, one of each of its updaters in its list order, at one `dt`."""
    from .updaters import UpdaterRefused, _and, _updater_name, _where as where_, clock_only

    out: list = []
    i = 0
    calls = [(r, c) for r, c in records if not made_at_line(r, c)]
    while i < len(calls):
        run, c = calls[i]
        keys = [k for k, _, _ in run.entries]
        if c.bound is not run.handle:
            fn = next(f for k, f, _ in run.entries if k == c.key)
            site = next(s for k, _, s in run.entries if k == c.key)
            raise clock_only(UpdaterRefused(
                f"{_updater_name(fn)}, attached to {run.handle!r} at {where_(site)}, runs on a copy of "
                f"{run.handle!r} that a play makes while it plays, as Manim calls it there, and this build does not "
                "draw a play's copies on Manim's frame clock (frame_clock='manim'). Build the scene with "
                "Scene(frame_clock=\"exact\")."))
        got = calls[i:i + len(keys)]
        if [x.key for r, x in got if r is run] != keys or any(r is not run for r, _ in got):
            fn = next(f for k, f, _ in run.entries if k == c.key)
            site = next(s for k, _, s in run.entries if k == c.key)
            others = _and([_updater_name(f) for k, f, _ in run.entries if k != c.key])
            raise UpdaterRefused(
                f"Manim calls {_updater_name(fn)}, attached to {run.handle!r} at {where_(site)}, alone at frame "
                f"{frame}, without {others} in force with it on {run.handle!r}, and on Manim's frame clock "
                "(frame_clock='manim') this build calls a handle's updaters together. Drop call_updater=True from "
                f"the AddUpdater of {_updater_name(fn)}.")
        dts = {x.dt for _, x in got if x.dt is not None}
        if len(dts) > 1:
            raise AssertionError(f"internal: one call of {run.handle!r}'s updaters at two dts {sorted(dts)}")
        out.append((run, next(iter(dts)) if dts else None))
        i += len(keys)
    return out


def emit(compiler, schedule, planned: list) -> None:
    """Writes the step clips of every planned write (`schedule._Planned`, each with its run)."""
    from palladion.core import Updater

    from . import calls
    from .updaters import _site_of

    if not planned:
        return
    t = calls._trace(schedule)
    by_run: dict = {}
    for pw in planned:
        by_run.setdefault(id(pw.run), []).append(pw)
    made = _made_at_line()
    ops: dict = {}  # (id(node), prop) -> {frame: [_Op]}
    keys: dict = {}  # (id(node), prop) -> (node, prop)
    for pw in planned:
        k = (id(pw.write.node), pw.write.prop)
        keys[k] = (pw.write.node, pw.write.prop)
        ops.setdefault(k, {})
    for frame in sorted(t.frames):
        for run, dt in _passes(t.frames[frame], made, frame):
            for pw in by_run.get(id(run), ()):
                ops[(id(pw.write.node), pw.write.prop)].setdefault(frame, []).append(_Op(pw, dt))
    starts = sorted((f, i) for i, f in t.child_frames.items())
    windows = [(i, f, starts[n + 1][0] if n + 1 < len(starts) else t.total) for n, (f, i) in enumerate(starts)]
    T = 1.0 / float(compiler.s.frame_rate)
    updaters: dict = {}
    entries: set = set()  # ((id(node), prop), frame): the calls a clip of no length makes (form 3)
    for k, by_frame in ops.items():
        node, prop = keys[k]
        pws = [pw for pw in planned if (id(pw.write.node), pw.write.prop) == k]
        first = min(pws, key=lambda p: p.rank)
        u = updaters.setdefault(first.rank, Updater(key=(float(first.rank),)))
        _refuse_reads_among(by_frame, pws, by_run)
        w = _Writer(compiler, schedule, t, node, prop, by_frame, windows, T, u, _site_of(first.fns[0]), first)
        w.write()
        entries.update((k, f) for f in w.entries)
    _refuse_reads_between(ops, entries, by_run)


def _made_at_line():
    """Whether a record is a call the script's line already made (`updaters._call_now`)."""
    from .updaters import made_at_the_line

    def made(run, c) -> bool:
        return c.side == "before" and c.maker is None and any(
            f == next(fn for key, fn, _ in run.entries if key == c.key) for _, f in made_at_the_line(run.handle))

    return made


def _refuse_reads_among(by_frame: dict, pws: list, by_run: dict) -> None:
    """A write that reads what its run writes, where Manim calls the run more than once at a
    frame: the second call reads what the first wrote, which one step cannot give. A read of the
    written property itself is the step's own value, and a translation write's read of where its
    own node is is moved by the calls before it (`apply`); any other is refused: another property
    the run writes, or where a node is or what it covers (a world or box read) when the run writes
    that node, a node above it or one inside it."""
    from .updaters import UpdaterRefused, _node_name, _reads, _updater_name, _where as where_, clock_only

    def up(n) -> set:
        out = set()
        while n is not None:
            out.add(id(n))
            n = getattr(n, "parent", None)
        return out

    many = {id(o.pw.run) for frame_ops in by_frame.values() for o in frame_ops
            if sum(1 for x in frame_ops if x.pw.run is o.pw.run) > 1}
    for pw in pws:
        if id(pw.run) not in many:
            continue
        written = by_run.get(id(pw.run), ())
        mine = {(id(x.write.node), x.write.prop) for x in written}
        for node, channel, prop in _reads(pw.write):
            if channel == "property":
                stale = (id(node), prop) in mine and (id(node), prop) != (id(pw.write.node), pw.write.prop)
                what = f"{_node_name(node)}'s {prop}, which it writes too"
            elif node is pw.write.node and pw.write.prop == "translation":  # `apply` moves it, unless turned or
                inside = channel != "world"  # reshaped, or a node above it (or, for a box, inside it) is written
                stale = any((x.write.node is node and x.write.prop in GEOMETRY and x.write.prop != "translation")
                            or (x.write.node is not node and id(x.write.node) in up(node))
                            or (inside and x.write.node is not node and id(node) in up(x.write.node))
                            for x in written)
                what = f"where {_node_name(node)} is ({channel.replace('_', ' ')}), which its writes move"
            else:
                above = up(node)
                stale = any(x.write.prop in GEOMETRY and (id(x.write.node) in above or id(node) in up(x.write.node))
                            for x in written)
                what = f"where {_node_name(node)} is ({channel.replace('_', ' ')}), which its writes move"
            if stale:
                fn = pw.write.origin or pw.fns[0]
                raise clock_only(UpdaterRefused(
                    f"{_updater_name(fn)}, attached to {pw.h!r} at {where_(pw.site)}, reads {what}, and Manim calls it "
                    "more than once at one frame there (at a play's end and the next play's first frame), each call reading what the call before wrote: on Manim's frame clock "
                    "(frame_clock='manim') this build steps each property on its own. Build the scene with "
                    "Scene(frame_clock=\"exact\"), which steps the updater once a frame on its own schedule, not "
                    "with Manim's repeated calls at a play's boundaries, so frames at those boundaries differ from "
                    "Manim's."))


def _refuse_reads_between(ops: dict, entries: set, by_run: dict) -> None:
    """A run's write that reads what another run writes, both called at one frame, where the
    engine's order is not Manim's. Manim calls the objects in its order, once in each pass of
    the frame (two or three passes at a play's end and the next one's first frame, and at the
    scene's start), so a reader's k-th call reads the other after the other's k-th call, or
    before it where the other comes later. The engine takes each run's calls of a frame
    together: a reader reads the writer after all of the writer's calls of the frame where the
    writer stands earlier (its step's end, captures.h state 1, or its clip of no length, state
    2, read by a clip of no length), else as the frame before shows it. So it gives Manim's frame
    where the writer comes first and the reader's last call alone decides what the reader leaves
    (one call each, or a write that reads nothing its own run writes); and, at one call each with
    no clip of no length, as the order of the step clips gives it. A step's end reading a clip of
    no length, or any other, is refused by name."""
    from .updaters import UpdaterRefused, _node_name, _reads, _updater_name, _where as where_, clock_only

    def up(n) -> set:
        out = set()
        while n is not None:
            out.add(id(n))
            n = getattr(n, "parent", None)
        return out

    reads: dict = {}

    def reaches(reader, writer) -> bool:
        if id(reader) not in reads:
            reads[id(reader)] = _reads(reader.write)
        wn, wp = writer.write.node, writer.write.prop
        for node, channel, prop in reads[id(reader)]:
            if channel == "property":
                if node is wn and prop == wp:
                    return True
            elif wp in GEOMETRY and (id(wn) in up(node) or (channel != "world" and id(node) in up(wn))):
                return True
        return False

    def alone(r) -> bool:  # the run's last call of a frame decides what it leaves
        return not any(reaches(r, x) for x in by_run.get(id(r.run), ()))

    frames = sorted({f for by in ops.values() for f in by})
    for f in frames:
        at: dict = {}  # id(pw) -> (key, pw, calls)
        for k, by in ops.items():
            for o in by.get(f, ()):
                at.setdefault(id(o.pw), [k, o.pw, 0])[2] += 1
        if len({id(pw.run) for _, pw, _ in at.values()}) < 2:
            continue
        for kr, r, nr in at.values():
            for kw, w, nw in at.values():
                if r is w or not reaches(r, w):
                    continue
                entry_r, entry_w = (kr, f) in entries, (kw, f) in entries
                if r.run is w.run and not (entry_r or entry_w):
                    continue  # `_refuse_reads_among`
                if r.h is w.h and r.run is not w.run:
                    continue  # one object's runs, called in turn within its own call
                if not entry_r and not entry_w and nr == 1 and nw == 1:
                    continue  # the step clips' order (step_bake.h)
                if r.run is not w.run and w.rank < r.rank and not (entry_w and not entry_r) and (
                        nr == 1 and nw == 1 or alone(r)):
                    continue
                fn = r.write.origin or r.fns[0]
                where_f = "the scene's start" if f == 0 else "where a play or wait ends and the next begins"
                if r.run is w.run:
                    raise clock_only(UpdaterRefused(
                        f"{_updater_name(fn)}, attached to {r.h!r} at {where_(r.site)}, reads "
                        f"{_node_name(w.write.node)}'s {w.write.prop}, which its updaters also write, and Manim makes "
                        f"their first call at frame {f} ({where_f}) on top of what another clip leaves there: on "
                        "Manim's frame clock (frame_clock='manim') this build makes that call for each property on "
                        "its own, so one could read what the other wrote. Build the scene with "
                        "Scene(frame_clock=\"exact\"), which steps each updater once a frame on its own schedule, "
                        "not with Manim's calls at a play's boundaries, so frames at those boundaries differ from "
                        "Manim's."))
                raise clock_only(UpdaterRefused(
                    f"{_updater_name(fn)}, attached to {r.h!r} at {where_(r.site)}, reads "
                    f"{_node_name(w.write.node)}'s {w.write.prop}, which an updater of {w.h!r} writes, and Manim calls "
                    f"both at frame {f} ({where_f}){' more than once' if max(nr, nw) > 1 else ''}, each object in "
                    "turn: on Manim's frame clock (frame_clock='manim') this build takes each object's calls of a "
                    "frame together, so it cannot read the other between them as Manim does. Build the scene with "
                    "Scene(frame_clock=\"exact\"), which steps each updater once a frame on its own schedule, not "
                    "with Manim's repeated calls at a play's boundaries, so frames at those boundaries differ from "
                    "Manim's."))


class _Writer:
    """The clips of one property (`emit`)."""

    def __init__(self, compiler, schedule, trace, node, prop, by_frame, windows, T, updater, site, first):
        self.c, self.schedule, self.t = compiler, schedule, trace
        self.node, self.prop, self.ops, self.windows, self.T = node, prop, by_frame, windows, T
        self.updater, self.site, self.first = updater, site, first
        self.entries: list = []  # the frames whose calls a clip of no length makes (`_entry`)

    def write(self) -> None:
        frames = self.ops
        if 0 in frames:
            self._at_start(frames[0])
        for i, c, e in self.windows:
            reg = [frames.get(f, []) for f in range(c + 1, e)]
            last = frames.get(e, [])
            if not any(reg) and not last:
                continue  # no call over the child: the value in force holds
            sig = [self._sig(ops, f - c) for f, ops in zip(range(c + 1, e), reg, strict=True)]
            if any(s != sig[0] for s in sig[1:]):
                # Invariant: calls inside a child are even (one step serves its regular frames).
                # What would break it is refused earlier: an updater item inside a nested
                # Sequential (the frame clock's own refusal), a play suspending the object in the
                # window (`updaters._refuse_copies`, clause 5), an object listed or unlisted inside a
                # child (the producer's copy record, the scene list's nesting refusal).
                bad = next(k for k, s in enumerate(sig) if s != sig[0])
                raise AssertionError(f"internal: calls inside a child are even, and {self.first.fns[0]!r} is called "
                                     f"differently at frame {c + 1 + bad} than at frame {c + 1}")
            for o in last:
                if o.dt not in (None, 0.0):
                    raise AssertionError(f"internal: a call at a child's first frame at dt {o.dt!r}")
            if not any(reg) and e - c > 1:
                if self._taken(i):
                    self.entries.append(e)
                    self._entry(self.t.kids[i], "end", last)  # form 3: at the instant itself
                else:  # form 1, and a static wait's last frame: a clip over that frame alone
                    self._clip(self.t.kids[i], [], last, one_frame=True)
                continue
            self._clip(self.t.kids[i], reg[0] if reg else [], last)

    # -- the forms --------------------------------------------------------------------------
    def _at_start(self, ops: list) -> None:
        """Calls at frame 0, before any clip: form 2 where the base is numbers and the calls give
        numbers from it; form 3 (`_entry`) otherwise."""
        n = self.node._prop(self.prop).components
        comps = _numbers(self.node.base(self.prop), n)
        if comps is not None:
            v = tuple(comps)
            for o in ops:
                v = apply(o.pw.write, v, o.dt if o.dt is None else 0.0)
            got = _numbers(v, n)
            if got is not None:
                _set_base(self.node, self.prop, got)
                return
        i = next((k for k, c, _ in self.windows if c == 0), None)
        if i is None:
            raise AssertionError("internal: calls at frame 0 and no root child starting there")
        self.entries.append(0)
        self._entry(self.t.kids[i], "start", ops)

    def _entry(self, kid, which: str, ops: list) -> None:
        """Calls at root child `kid`'s start or end that no step clip ends on (form 3): a clip of no length
        there, which the engine applies with the instant's other steps of no length (captures.h,
        state 2): from the value in force there (an ending play's end, or the base), with the
        reading clip left out of its reads, as Manim's first call of the frame reads; and the
        frame shows it, as the next clip starts from it. Its reads of its own node are captured
        (taken there with the reading clip left out: a live read of its own node at its own
        instant is a cycle to the engine), which is what the first call reads; the calls after
        it read them moved (`apply`)."""
        from .schedule import _Pt

        iv = _instant(self.c, self.schedule.clock, _Pt(kid, which), self.first.fns[0])

        def fn(p, *cur):
            v = tuple(cur)
            return _captured_own(self.node, _fold(ops, v, 0.0, v))

        self.node.progress(self.prop, fn, during=iv, site=self.site)

    def _taken(self, i: int) -> bool:
        """Whether another clip writes the property over root child `i`'s last frame: an
        animation of child `i`, or of a child of no length between it and the next."""
        from palladion.timeline.animation import played

        kids = self.t.kids
        later = [k for k, _, _ in self.windows if k > i]
        near = {id(kids[k]) for k in range(i, later[0] if later else len(kids))}
        for it in self.c.writers(self.node, self.prop):
            try:
                child = self.c.root_child(it)
            except ValueError:
                return True
            if id(played(child)) in near:
                return True
        return False

    def _sig(self, ops: list, j: int) -> tuple:
        out = []
        for o in ops:
            if o.dt is not None and o.dt != j * self.T - (j - 1) * self.T:
                raise AssertionError(f"internal: Manim's dt {o.dt!r} at frame {j} of a child is not j·T − (j − 1)·T")
            out.append((id(o.pw), o.dt is None))
        return tuple(out)

    def _clip(self, kid, reg: list, last: list, *, one_frame: bool = False) -> None:
        """A step clip over root child `kid`, or over its last frame alone (`one_frame`)."""
        from .schedule import _Pt, _span

        clock = self.schedule.clock
        if one_frame:
            iv = _one_frame(self.c, clock, _Pt(kid, "end"), self.first.fns[0])
        else:
            iv = _span(self.c, clock, _Pt(kid, "start"), _Pt(kid, "end"), self.first.fns[0])
        reg_ops, last_ops = list(reg), list(last)

        def core(s, v, v0):  # v0: the frame's value before its first call
            if one_frame:
                return _fold(last_ops, v, 0.0, v0)
            stepped = _fold(reg_ops, v, manim_dt(s), v0)  # the value itself where no call falls (a static wait)
            if not last_ops:
                return stepped
            return _where(eq(s.progress, 1), _fold(last_ops, v, 0.0, v0), stepped)

        def step(s):
            v = tuple(s.value)
            return core(s, v, v)

        self.node.step(self.prop, step, during=iv, updater=self.updater, site=self.site)


def _fold(ops: list, v: tuple, dt, start: tuple | None = None) -> tuple:
    for o in ops:
        v = apply(o.pw.write, v, dt if o.dt is not None else None, start)
    return v


def _one_frame(compiler, clock, end, fn):
    """An interval of one frame ending at `end`."""
    from palladion.core import timing as T

    from .updaters import _site_of

    core = compiler.core
    site = _site_of(fn)
    frame = int(core.frame)
    iv = core.beat(T.Flicks(frame), label="updater", site=site)
    core.constrain(clock.anchor(end), iv.end, lo=0, hi=0, label="updater", site=site)
    core.constrain(clock.anchor(end), iv.start, lo=T.Flicks(-frame), hi=T.Flicks(-frame), label="updater", site=site)
    return iv


def _captured_own(node, out: tuple) -> tuple:
    """`out` with each live read of `node` captured."""
    from dataclasses import replace

    from palladion.expr import read, replace_leaves
    from palladion.ir.schema_fb import ExprOp as Op

    def own(e):
        t = e.owner if e.op == Op.Read else None
        if t is None or t.node is not node or t.captured:
            return None
        return read(replace(t, captured=True))

    exprs = [i for i, x in enumerate(out) if isinstance(x, Expr)]
    if not exprs:
        return out
    got = replace_leaves([out[i] for i in exprs], own)
    return tuple(got[exprs.index(i)] if i in exprs else x for i, x in enumerate(out))


def _instant(compiler, clock, at, fn):
    """An interval of no length at `at`."""
    from palladion.core import timing as T

    from .updaters import _site_of

    core = compiler.core
    site = _site_of(fn)
    iv = core.beat(T.Flicks(0), label="updater", site=site)
    core.constrain(clock.anchor(at), iv.start, lo=0, hi=0, label="updater", site=site)
    core.constrain(clock.anchor(at), iv.end, lo=0, hi=0, label="updater", site=site)
    return iv


def _numbers(v, n: int) -> tuple | None:
    """`v`'s `n` components as floats, or None where one is not a number known now."""
    vals = tuple(v) if isinstance(v, (tuple, list)) else (v,)
    if len(vals) != n:
        return None
    out = []
    for x in vals:
        if isinstance(x, Expr):
            if x.has_time or x.has_param or x.has_runtime_input or x.has_loop:
                return None
            try:
                x = float(x)
            except (TypeError, ValueError):
                return None
        elif isinstance(x, (int, float)) and not isinstance(x, bool):
            x = float(x)
        else:
            return None
        out.append(x)
    return tuple(out)


def _set_base(node, prop: str, comps: tuple) -> None:
    setattr(node, prop, comps if len(comps) > 1 else comps[0])


__all__ = ["DT_SLOT", "apply", "dt_param", "emit", "manim_dt"]
