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
(`_refuse_uncovered`) or whose write the plan cut away (`_refuse_dropped`), a frame whose calls
the clips would not make as recorded (calls that change partway through a child), a write that
reads another property its updaters write where Manim calls them more than once at a frame, and
a call at an instant whose reads are not proved untouched by that instant's writes
(`_refuse_at_instants`). Not clock-only: a call of some of a handle's updaters only
(`call_updater=True` beside others)."""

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
            if c.phase == "body_resume":  # a resume's call, made before another attachment at its instant
                raise clock_only(UpdaterRefused(
                    f"Manim calls {_updater_name(fn)}, attached to {run.handle!r} at {where_(site)}, alone at frame "
                    f"{frame}: the ResumeUpdating of {run.handle!r} there calls the updaters in force at that moment, "
                    f"before {others} is attached at the same instant, and on Manim's frame clock "
                    f"(frame_clock='manim') this build calls a handle's updaters together. {remedy}"))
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
    producer records is one the clips make, at its frame, in its order), the reads at each
    instant checked (`_refuse_at_instants`), and only then the clips written."""
    from palladion.core import Updater

    from . import calls
    from .updaters import _site_of, exact_remedy

    if not planned and not schedule.timed:
        return  # no updater anywhere: Manim calls none
    t = calls._trace(schedule)
    remedy = exact_remedy(compiler, schedule)
    _refuse_uncovered(compiler, t, remedy)  # whether or not any run writes: a lost call is one
    made = _made_at_line()
    _refuse_dropped(compiler, t, made, remedy)
    if not planned:
        return
    by_run: dict = {}
    for pw in planned:
        by_run.setdefault(id(pw.run), []).append(pw)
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
    _refuse_at_instants(compiler, t, seqs, ops, by_run, remedy)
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


def _refuse_dropped(compiler, t, made, remedy: str) -> None:
    """A call the producer records of a run whose write the plan cut away whole (`Run.dropped`:
    its object on no scene list over the run): Manim makes it there (at a body item), and no clip
    of this build would draw what it writes."""
    from .updaters import UpdaterRefused, _updater_name, clock_only

    for frame in sorted(t.frames):
        for run, c in t.frames[frame]:
            if not getattr(run, "dropped", None) or made(run, c):
                continue
            fn = next(f for k, f, _ in run.entries if k == c.key)
            raise clock_only(UpdaterRefused(
                f"this build cannot reproduce Manim's updater calls at {_when(compiler, frame)}: Manim calls "
                f"{_updater_name(fn)} on {run.handle!r} there while {run.handle!r} is not on the scene, and what that "
                f"call changes stays with {run.handle!r} when it comes on, where this build, on Manim's frame clock "
                f"(frame_clock='manim'), draws {run.handle!r} as if the call had not been made. {remedy}"))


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


# -- reads at an instant -------------------------------------------------------------------------

def _at_progress_0(compiler, it, node, prop):
    """`(start, end, alpha)` of a play Manim interpolates at progress 0 where it starts, for
    `node.prop`, where each is known exactly, else None. Manim CE begins a play with
    `interpolate(0)` (animation.py:214) and on its first frame interpolates each animation before
    it calls the scene's updaters (`Scene.update_to_time`, scene.py:1691-1695), each family
    member at `rate_func` of its sub-progress (`get_sub_alpha`, animation.py:384-392). A `.animate`
    change is `_MethodAnimation(MoveToTarget)`: `Transform.interpolate_submobject` calls
    `Mobject.interpolate` (transform.py:248) along `straight_path`, which is `interpolate`
    (paths.py:76), `(1 - alpha) * start + alpha * end` (bezier.py:1064) on the points
    (mobject.py:3075; a tracker's, value_tracker.py:203). Proved only for a lag-free `.animate`
    change (`AnimationBuilder`, a tween of each node from its value when the play starts) whose
    rate function is exactly 0 at 0 and 1 at 1 (so the clip's recorded end is the target), with
    `start` the value the tree proves `node.prop` holds when it starts (`Compiler.held`) and
    `end` its one clip's end on it, each numbers."""
    from palladion.mobject.animate import AnimationBuilder
    from palladion.timeline.compile import _numbers

    if type(it) is not AnimationBuilder or getattr(it, "lag_ratio", 0) != 0:
        return None
    try:
        r0, r1 = it.rate_func(0.0), it.rate_func(1.0)
    except Exception:  # noqa: BLE001  a rate function that takes no number: not proved
        return None
    if any(isinstance(r, bool) or not isinstance(r, (int, float)) for r in (r0, r1)) or r0 != 0 or r1 != 1:
        return None
    start = compiler.held(node, prop, at=it)
    recs = [end for leaf, by, end, _ in compiler.written.get((id(node), prop), ()) if leaf is it or by == (it,)]
    if start is None or len(recs) != 1 or recs[0] is None:
        return None
    try:
        end = _numbers(recs[0](start), len(start))
    except (TypeError, ValueError, AttributeError, ArithmeticError):
        return None
    return None if end is None else (start, end, float(r0))


def _refuse_at_instants(compiler, t, seqs: dict, ops: dict, by_run: dict, remedy: str) -> None:
    """Binding: a call at an instant is admitted only where what it reads is proved untouched by
    every write at that instant, its own property's aside (the fold composes every call of a
    property in Manim's order, a translation's read of where its own node is moved with it:
    `apply`). An instant is the scene's first frame, a frame where one child ends and the next
    begins, and a frame where any object is called more than once. There Manim's calls run in
    turn, each reading what the calls before it left (another object's, or another property of
    the same call), and a play starting there is interpolated at progress 0 before them
    (`Scene.update_to_time`: `animation.interpolate(alpha)` for each animation, then
    `update_mobjects(dt)`; scene.py, `play_internal`); the engine takes an instant's steps
    together, so the state a call reads there is Manim's only where the read is invariant across
    that instant's writes (`invariance.check`, which the stepped bake shares): over the whole
    closure of what it reads (where a node is follows its holders' geometry and its members'),
    each play starting there, the calls before it, its call's other writes, and the frame's state
    after them all hold it at one value. An updater write's value is not known here, nor a play's
    but a `.animate` change's at progress 0 (`_at_progress_0`), so that is a read no write at the
    instant reaches but such a play that leaves it where it stands. Refused by name otherwise. Between instants each object is
    called once a frame, and the step order gives the read Manim's (`Updater`, step_bake.h)."""
    from palladion.timeline.animation import played

    from .invariance import Group, Served, Write as IWrite, check
    from .updaters import UpdaterRefused, _and, _node_name, _play, _reads, _updater_name, _where as where_, \
        clock_only

    def up(n) -> list:
        out = []
        while n is not None:
            out.append(n)
            n = getattr(n, "parent", None)
        return out

    def below(n) -> list:
        out, stack = [], [n]
        while stack:
            x = stack.pop()
            out.append(x)
            stack.extend(getattr(x, "children", ()) or ())
        return out

    starts = {i: f for i, f in t.child_frames.items()}
    bounds = set(starts.values()) | {t.total}
    first_of = {id(played(k)): starts[i] for i, k in enumerate(t.kids) if i in starts}

    def starting(node, prop, f):
        """A play that writes `node.prop` and starts at frame `f`, or None."""
        for it in compiler.writers(node, prop):
            try:
                child = compiler.root_child(it)
            except ValueError:
                return it
            if first_of.get(id(played(child))) == f:
                return it
        return None

    reads: dict = {}

    def targets(pw) -> list:
        """What `pw`'s write reads, each as `(what, [(node, prop)], own)`: the properties a read
        reaches, and whether it is the write's own (served by the fold)."""
        if id(pw) not in reads:
            w = pw.write
            out = []
            for node, channel, prop in _reads(w):
                if channel == "property":
                    out.append((f"{_node_name(node)}'s {prop}", [(node, prop)], node is w.node and prop == w.prop))
                    continue
                near = up(node) + ([] if channel == "world" else below(node)[1:])
                keys = [(n, g) for n in near for g in GEOMETRY]
                own = node is w.node and w.prop == "translation"
                out.append((f"where {_node_name(node)} is ({channel.replace('_', ' ')})", keys, own))
            reads[id(pw)] = out
        return reads[id(pw)]

    def who(x) -> str:
        return f"{_updater_name(x.write.origin or x.fns[0])} on {x.h!r}"

    for f in sorted(seqs):
        seq = seqs[f]
        many = {id(r) for r, _ in seq if sum(1 for x, _ in seq if x is r) > 1}
        if f != 0 and f not in bounds and not many:
            continue
        written: dict = {}  # (id(node), prop) -> the planned writes that write it at f
        for run, _ in seq:
            for x in by_run.get(id(run), ()):
                written.setdefault((id(x.write.node), x.write.prop), []).append(x)
        runs = list(dict.fromkeys(r for r, _ in seq))
        for i, run in enumerate(runs):
            for r in by_run.get(id(run), ()):
                deps, said = [], {}
                for what, keys, own in targets(r):
                    for node, prop in keys:
                        k = (id(node), prop)
                        if own and k == (id(r.write.node), r.write.prop):
                            continue  # the fold's own property, or its own translation moved
                        if k not in said:
                            deps.append(k)
                            said[k] = (what, node, prop)
                if not deps:
                    continue
                # Manim's writers before this call, in its order (`Scene.update_to_time`): each play
                # starting at the frame, interpolated at progress 0 before the scene's updaters are
                # called (scene.py, `play_internal`: `animation.interpolate(alpha)`, then
                # `update_mobjects(dt)`); then the calls before this one, in update order; then the
                # other properties of this call, in an order this build does not know. An updater
                # write's value is not known here (`apply` None), nor is a play's but a `.animate`
                # change's at progress 0 (`_at_progress_0`), computed as Manim computes it; so a
                # read is served where no other write before the call reaches it, and nothing after
                # it does (`after`).
                plays, known = {}, {}
                for k in deps:
                    it = starting(said[k][1], said[k][2], f)
                    if it is not None:
                        plays.setdefault(id(it), (it, set()))[1].add(k)
                        known[k] = _at_progress_0(compiler, it, said[k][1], said[k][2])

                def interpolated(ks):
                    """Manim's write of a play at progress 0 on `ks` (`_at_progress_0`), each
                    component `(1 - alpha) * start + alpha * end` as bezier.py:1064 computes it."""
                    if any(known[k] is None for k in ks):
                        return None
                    return lambda state: {k: tuple((1.0 - known[k][2]) * s0 + known[k][2] * e
                                                   for s0, e in zip(state[k], known[k][1])) for k in ks}

                clips = [IWrite(frozenset(ks), interpolated(ks),
                                f"{_play(it)} at {where_(it.site)} starts there, and Manim interpolates it at "
                                "progress 0 before it calls the updaters of that frame") for it, ks in plays.values()]
                earlier = [IWrite(frozenset({(id(x.write.node), x.write.prop)}), None,
                                  f"Manim calls {who(x)} before it at that frame, which changes it")
                           for q in runs[:i] for x in by_run.get(id(q), ())]
                mine = [IWrite(frozenset({(id(x.write.node), x.write.prop)}), None,
                               "the same call of its updaters writes it too, and this build does not order that "
                               "write against the read") for x in by_run.get(id(run), ()) if x is not r]
                before = {k: known[k][0] if known.get(k) is not None else ("before", *k) for k in deps}
                after = {k: ("after", *k) if any(x is not r for x in written.get(k, ())) else before[k]
                         for k in deps}
                got = check([Group(tuple(clips)), Group(tuple(earlier)), Group(tuple(mine), ordered=False)],
                            deps, before, after, lambda state: None)
                if isinstance(got, Served):
                    continue
                if got.reason == "too-many":
                    what, hit = _and(sorted({said[k][0] for k in deps})), (
                        f"{got.count} writes at that frame change what it reads, more than this build orders")
                else:
                    what, k = said[got.key][0], got.key
                    first = [x for q in runs[:i] for x in by_run.get(id(q), ()) if (id(x.write.node), x.write.prop) == k]
                    same = [x for x in by_run.get(id(run), ()) if x is not r and (id(x.write.node), x.write.prop) == k]
                    if got.write is not None:
                        hit = got.write.label
                    elif first:
                        hit = "Manim calls " + _and(sorted({who(x) for x in first})) + " before it at that frame, which changes it"
                    elif same:
                        hit = ("the same call of its updaters writes it too, and this build does not order that "
                               "write against the read")
                    else:
                        hit = ("Manim calls " + _and(sorted({who(x) for x in written.get(k, ()) if x is not r}))
                               + " after it at that frame, which changes it")
                fn = r.write.origin or r.fns[0]
                raise clock_only(UpdaterRefused(
                    f"{_updater_name(fn)}, attached to {r.h!r} at {where_(r.site)}, reads {what} at "
                    f"{_when(compiler, f)}, where {hit}: on Manim's frame clock (frame_clock='manim') this build "
                    f"does not prove that the read sees what Manim's does there, so {r.h!r} can be drawn otherwise "
                    f"than in Manim at that frame. {remedy}"))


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
