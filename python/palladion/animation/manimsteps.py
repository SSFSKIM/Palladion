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

Each record is consumed once, keyed to its own attachment (`calls.Record.occ`), and the ledger
(`_check_ledger`, binding) holds the planned clips to the producer's calls, frame for frame,
before any clip is written. Refused here by name, each `clock_only` with `updaters.exact_remedy`:
a call on a copy of the handle (an updater Manim runs on a play's copies), a call no run holds
(`_refuse_uncovered`), a frame whose calls the clips would not make as recorded (calls that
change partway through a child), a write that reads another property its updaters write where
Manim calls them more than once at a frame, and a read between two runs' calls of one frame
that the engine's order does not give as Manim's (`_refuse_reads_between`). Not clock-only: a
call of some of a handle's updaters only (`call_updater=True` beside others)."""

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


def _passes(records: list, made_at_line, frame: int, remedy: str) -> list:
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
                f"draw a play's copies on Manim's frame clock (frame_clock='manim'). {remedy}"))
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
    """Writes the step clips of every planned write (`schedule._Planned`, each with its run),
    from the producer's calls one to one: each frame's calls (`_passes`), each property's clips
    planned from them (`_Writer.plan`), the ledger checked (`_check_ledger`: every call the
    producer records is one the clips make, at its frame, in its order), the reads between
    objects at one frame checked (`_refuse_reads_between`), and only then the clips written."""
    from palladion.core import Updater

    from . import calls
    from .updaters import _site_of, exact_remedy

    if not planned and not schedule.timed:
        return  # no updater anywhere: Manim calls none
    t = calls._trace(schedule)
    remedy = exact_remedy(compiler)
    _refuse_uncovered(compiler, t, remedy)  # whether or not any run writes: a lost call is one
    if not planned:
        return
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
    seqs: dict = {}  # frame -> [(run, dt)], every run's calls in Manim's order
    for frame in sorted(t.frames):
        seqs[frame] = _passes(t.frames[frame], made, frame, remedy)
        for run, dt in seqs[frame]:
            for pw in by_run.get(id(run), ()):
                ops[(id(pw.write.node), pw.write.prop)].setdefault(frame, []).append(_Op(pw, dt))
    starts = sorted((f, i) for i, f in t.child_frames.items())
    windows = [(i, f, starts[n + 1][0] if n + 1 < len(starts) else t.total) for n, (f, i) in enumerate(starts)]
    T = 1.0 / float(compiler.s.frame_rate)
    # One step order per run (`Updater`): Manim's order of the objects, each object's runs in
    # time, so a run's calls at a frame read an earlier run's of the same object as Manim's do.
    order: dict = {}
    count: dict = {}
    for run in schedule.runs():
        n = count.get(id(run.handle), 0)
        count[id(run.handle)] = n + 1
        order[id(run)] = (float(run.place), float(n))
    made_up: dict = {}

    def updater_of(run):
        key = order[id(run)]
        return made_up.setdefault(key, Updater(key=key))

    writers: dict = {}
    for k, by_frame in ops.items():
        node, prop = keys[k]
        pws = [pw for pw in planned if (id(pw.write.node), pw.write.prop) == k]
        first = min(pws, key=lambda p: p.rank)
        _refuse_reads_among(by_frame, pws, by_run, remedy)
        w = _Writer(compiler, schedule, t, node, prop, by_frame, windows, T, order, updater_of,
                    _site_of(first.fns[0]), first)
        w.plan()
        writers[k] = w
    _check_ledger(compiler, ops, writers, remedy)
    _refuse_reads_between(seqs, ops, writers, by_run, remedy)
    for w in writers.values():
        w.write()


def _made_at_line():
    """Whether a record is a call the script's line already made (`updaters._call_now`): one the
    producer makes before the timeline (`calls._Loop.start`: an `add_updater(...,
    call_updater=True)` or a `resume_updating()` at the line, no body item its maker), never a
    play's or a body's call of the same function."""
    from .updaters import made_at_the_line

    def made(run, c) -> bool:
        return c.phase in ("call_updater", "body_resume") and c.maker is None and c.side == "before" and any(
            f == next(fn for key, fn, _ in run.entries if key == c.key) for _, f in made_at_the_line(run.handle))

    return made



def _refuse_reads_among(by_frame: dict, pws: list, by_run: dict, remedy: str) -> None:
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
                    "more than once at one frame there (at a play's end and the next play's first frame), each call "
                    "reading what the call before wrote: on Manim's frame clock (frame_clock='manim') this build "
                    f"steps each property on its own. {remedy}"))


# -- the ledger: the producer's calls, one to one ----------------------------------------------

def _when(compiler, frame: int) -> str:
    fps = float(compiler.s.frame_rate)
    return f"frame {frame} ({frame / fps:.4g} s)"


def _refuse_uncovered(compiler, t, remedy: str) -> None:
    """A call the producer records that no run of its updater holds (`calls._Trace.uncovered`):
    Manim makes it, and no clip of this build would. One the script's line already made is not
    one (`updaters._call_now`)."""
    from .updaters import UpdaterRefused, _updater_name, clock_only, made_at_the_line

    for rec in t.uncovered:
        if rec.phase in ("call_updater", "body_resume") and rec.maker is None and rec.side == "before" and any(
                f == rec.fn for _, f in made_at_the_line(rec.handle)):
            continue
        why = {"call_updater": "the call add_updater(..., call_updater=True) makes when it attaches it",
               "body_resume": "the call resume_updating makes"}.get(rec.phase, "a call of Manim's frame loop")
        raise clock_only(UpdaterRefused(
            f"this build cannot reproduce Manim's updater calls at {_when(compiler, rec.frame)}: Manim calls "
            f"{_updater_name(rec.fn)} on {rec.handle!r} there ({why}), where no span of time over which "
            f"{_updater_name(rec.fn)} stays attached to {rec.handle!r} begins or runs (it is removed, cleared or "
            "suspended at the same instant), and on Manim's frame clock (frame_clock='manim') this build draws an "
            f"updater's calls only over such a span. {remedy}"))


def _check_ledger(compiler, ops: dict, writers: dict, remedy: str) -> None:
    """Binding: at every frame, each property's calls the clips make (`_Writer.applied`) are the
    producer's (`ops`: its records, keyed to runs, in its order), call for call; any other frame
    is refused by name there, before any clip is written."""
    from .updaters import UpdaterRefused, _and, _updater_name, clock_only

    for k, by_frame in ops.items():
        w = writers[k]
        for f in sorted(set(by_frame) | set(w.applied)):
            want = [id(o.pw.run) for o in by_frame.get(f, ())]
            got = w.applied.get(f, [])
            if want == got:
                continue
            o = (by_frame.get(f) or [None])[0]
            pw = o.pw if o is not None else w.first
            names = _and([_updater_name(fn) for fn in pw.fns])
            raise clock_only(UpdaterRefused(
                f"this build cannot reproduce Manim's updater calls at {_when(compiler, f)}: Manim calls {names}, "
                f"attached to {pw.h!r}, {_times(len(want))} there, and the steps this build writes on Manim's frame "
                f"clock (frame_clock='manim') call {'it' if len(pw.fns) == 1 else 'them'} {_times(len(got))}"
                f"{w.why.get(f, '')}. {remedy}"))


def _times(n: int) -> str:
    return {0: "not at all", 1: "once", 2: "twice"}.get(n, f"{n} times")


# -- reads between objects at one frame --------------------------------------------------------

def _refuse_reads_between(seqs: dict, ops: dict, writers: dict, by_run: dict, remedy: str) -> None:
    """A run's write that reads what another run writes (another object's, or the same object's
    before or after it), both called at one frame, where the engine's order is not Manim's.

    Manim calls the objects in its order once in each pass of a frame (two or three passes where
    a play ends and the next begins, and at the scene's start), each object's runs in time, so a
    reader's call reads what the writer's calls before it in the frame left. The engine gives a
    step what it reads at a frame either after all of the writer's calls there or before any:
    after, where the writer's step stands earlier in the step order (step_bake.h), where the
    reader is a clip of no length (captures.h, state 2), or where the writer's calls went into
    the base (frame 0); before, where the writer's step does not stand earlier. It is Manim's
    frame where that is so of each of the reader's calls whose result shows (its last, where its
    write reads nothing its own run writes; else each). Refused by name otherwise, and where a
    step's end reads a clip of no length at its own instant, which is not verified here."""
    from .updaters import UpdaterRefused, _node_name, _reads, _updater_name, _where as where_, clock_only

    def up(n) -> set:
        out = set()
        while n is not None:
            out.add(id(n))
            n = getattr(n, "parent", None)
        return out

    reads: dict = {}

    def reaches(reader, k) -> bool:
        if id(reader) not in reads:
            reads[id(reader)] = _reads(reader.write)
        wn, wp = writers[k].node, writers[k].prop
        for node, channel, prop in reads[id(reader)]:
            if channel == "property":
                if node is wn and prop == wp:
                    return True
            elif wp in GEOMETRY and (id(wn) in up(node) or (channel != "world" and id(node) in up(wn))):
                return True
        return False

    runs_of = {k: {id(o.pw.run) for f in by_frame.values() for o in f} for k, by_frame in ops.items()}

    def alone(r) -> bool:  # the run's last call of a frame decides what it leaves
        return not any(reaches(r, (id(x.write.node), x.write.prop)) for x in by_run.get(id(r.run), ()))

    for kr in ops:
        readers = {id(o.pw): o.pw for by in ops[kr].values() for o in by}.values()
        for r in readers:
            for k in ops:
                # its own property, the fold composes every run's calls in Manim's order (`apply`)
                if k == kr or not (runs_of[k] - {id(r.run)}) or not reaches(r, k):
                    continue
                wr, wk = writers[kr], writers[k]
                for f in sorted(set(ops[kr]) & set(ops[k])):
                    seq = seqs.get(f, ())
                    mine = [i for i, (run, _) in enumerate(seq) if run is r.run]
                    theirs = [i for i, (run, _) in enumerate(seq)
                              if run is not r.run and id(run) in runs_of[k] and any(
                                  (id(x.write.node), x.write.prop) == k for x in by_run.get(id(run), ()))]
                    if not mine or not theirs:
                        continue
                    if id(r.run) in runs_of[k] and any(o.pw.run is r.run for o in ops[k].get(f, ())):
                        engine = None  # the reader's own run writes it there too
                    elif f in wr.entries:
                        engine = None if f in wk.entries and any(
                            reaches(o.pw, kr) for o in ops[k].get(f, ())) else "all"
                    elif f in wk.entries:
                        engine = None
                    elif f in wk.based:
                        engine = "all"
                    elif f in wr.order_at and f in wk.order_at:
                        engine = "all" if wk.order_at[f] < wr.order_at[f] else "none"
                    else:
                        engine = None
                    matter = mine[-1:] if alone(r) else mine
                    want = len(theirs) if engine == "all" else 0
                    if engine is not None and all(sum(1 for q in theirs if q < p) == want for p in matter):
                        continue
                    w = next(o.pw for o in ops[k][f] if o.pw.run is not r.run)
                    fn = r.write.origin or r.fns[0]
                    many = len(mine) > 1 or len(theirs) > 1
                    raise clock_only(UpdaterRefused(
                        f"{_updater_name(fn)}, attached to {r.h!r} at {where_(r.site)}, reads "
                        f"{_node_name(wk.node)}'s {wk.prop}, which {_updater_name(w.write.origin or w.fns[0])}, "
                        f"attached to {w.h!r} at {where_(w.site)}, writes, and Manim calls both at "
                        f"{_when(wr.c, f)}{' more than once' if many else ''}, each in its turn: on Manim's frame "
                        f"clock (frame_clock='manim') this build cannot give the read what {wk.prop} is between "
                        f"those calls as Manim does. {remedy}"))


class _Writer:
    """The clips of one property (`emit`): planned (`plan`), then written (`write`)."""

    def __init__(self, compiler, schedule, trace, node, prop, by_frame, windows, T, order, updater_of, site, first):
        self.c, self.schedule, self.t = compiler, schedule, trace
        self.node, self.prop, self.ops, self.windows, self.T = node, prop, by_frame, windows, T
        self.order, self.updater_of, self.site, self.first = order, updater_of, site, first
        self.actions: list = []  # what `write` writes, in order
        self.applied: dict = {}  # frame -> [id(run)] of the calls the clips make there, in order
        self.why: dict = {}  # frame -> why the clips' calls there are not the producer's
        self.entries: set = set()  # frames whose calls a clip of no length makes (`_entry`)
        self.based: set = set()  # frames whose calls went into the base (form 2: frame 0)
        self.order_at: dict = {}  # frame -> the step order of the clip advancing there

    def _mark(self, f: int, ops: list) -> None:
        if ops:
            self.applied[f] = [id(o.pw.run) for o in ops]

    def plan(self) -> None:
        frames = self.ops
        if 0 in frames:
            self._at_start(frames[0])
        for i, c, e in self.windows:
            reg = [frames.get(f, []) for f in range(c + 1, e)]
            last = frames.get(e, [])
            if not any(reg) and not last:
                continue  # no call over the child: the value in force holds
            for o in last:
                if o.dt not in (None, 0.0):
                    raise AssertionError(f"internal: a call at a child's first frame at dt {o.dt!r}")
            self._mark(e, last)
            if not any(reg):
                if self._taken(i):
                    self.entries.add(e)
                    self.actions.append(lambda i=i, last=last: self._entry(self.t.kids[i], "end", last))
                elif e - c > 1:  # form 1, and a static wait's last frame: a clip over that frame alone
                    self._plan_clip(i, e - 1, e, [], last, one_frame=True)
                else:
                    self._plan_clip(i, c, e, [], last)
                continue
            sig = [self._sig(ops, f - c) for f, ops in zip(range(c + 1, e), reg, strict=True)]
            for f in range(c + 1, e):
                self._mark(f, reg[0])  # one step serves the child's frames: its first's calls at each
            bad = next((j for j, s in enumerate(sig) if s != sig[0]), None)
            if bad is not None:  # the ledger refuses it at that frame
                self.why[c + 1 + bad] = (", as one step serves all of a play's frames and Manim's calls change "
                                         "partway through this one (an object on Manim's list twice, then once)")
            self._plan_clip(i, c, e, reg[0], last)

    def write(self) -> None:
        for act in self.actions:
            act()

    # -- the forms --------------------------------------------------------------------------
    def _at_start(self, ops: list) -> None:
        """Calls at frame 0, before any clip: form 2 where the base is numbers and the calls give
        numbers from it; form 3 (`_entry`) otherwise."""
        self._mark(0, ops)
        n = self.node._prop(self.prop).components
        comps = _numbers(self.node.base(self.prop), n)
        if comps is not None:
            v = tuple(comps)
            for o in ops:
                v = apply(o.pw.write, v, o.dt if o.dt is None else 0.0)
            got = _numbers(v, n)
            if got is not None:
                self.based.add(0)
                self.actions.append(lambda: _set_base(self.node, self.prop, got))
                return
        i = next((k for k, c, _ in self.windows if c == 0), None)
        if i is None:
            raise AssertionError("internal: calls at frame 0 and no root child starting there")
        self.entries.add(0)
        self.actions.append(lambda: self._entry(self.t.kids[i], "start", ops))

    def _entry(self, kid, which: str, ops: list) -> None:
        """Calls at root child `kid`'s start or end that no step clip ends on (form 3): a clip of
        no length there, which the engine applies with the instant's other steps of no length
        (captures.h, state 2): from the value in force there (an ending play's end, or the base),
        with the reading clip left out of its reads, as Manim's first call of the frame reads; and
        the frame shows it, as the next clip starts from it. Its reads of its own node are captured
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

    def _plan_clip(self, i: int, c: int, e: int, reg: list, last: list, *, one_frame: bool = False) -> None:
        run = (reg or last)[0].pw.run
        for f in range(c + 1, e + 1):
            self.order_at[f] = self.order[id(run)]
        self.actions.append(lambda: self._clip(self.t.kids[i], reg, last, self.updater_of(run), one_frame=one_frame))

    def _clip(self, kid, reg: list, last: list, updater, *, one_frame: bool = False) -> None:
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

        self.node.step(self.prop, step, during=iv, updater=updater, site=self.site)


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
