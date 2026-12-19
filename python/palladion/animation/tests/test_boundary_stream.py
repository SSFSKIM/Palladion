"""The executed stream against the pinned release (C3 boundary execution, M1: the plan page
`docs/doperpowers/plans/2026-12-17-p1-c3-boundary-execution.md`, sections 1, 3.3, 3.5 and 5).

Over the 47 cases of the updater-calls golden and the 12 reads of the frame-clock-reads golden
(the reads' `proxy` pinned with `ValueTracker(t.base)`, as section 5.1 says: the release snapshots
the number):

- the producer's stream (`calls._Trace.events`) is the release's lifecycle between its calls
  (`tests/parity/goldens/boundary_stream.json`, recorded by `_lifecycle`), event for event: the add
  passes, set-ups, suspends and resumes, leaf begins, interpolations (each alpha bit for bit),
  finishes, clean-ups, the scene's passes (each `dt` bit for bit) and frame writes, each among the
  calls where the release makes it;
- the reads' calls are the release's: frame, item, place, updater, role and `dt` bit for bit (the
  47 are `test_schedule_golden.py`'s);
- the stepped bake (`bake.forced`) executes that stream: every call receipted once against it
  (`ledger.Receipts`), each step by what the builder invoked (the updater object, the receiver,
  the frame, the `dt` bit for bit, the builder call), the same stream as the traced compile's, the
  private value each step leaves equal to the release's (within the parity tests' tolerance) where
  nothing it follows was served, and each read the bake serves bound to an executed version
  (`ledger.Bindings`) that is the release's own last write of that animation before the call and,
  for the served witnesses (their calls, reads and bindings pinned, `SERVED_CALLS`), is the
  release's producer there (kind, path and occurrence, a base and a set at once included) and
  names the value the release read. A read whose bindings are not what the served frame shows is a finding,
  recorded here (`FINDINGS`) and reported to C3, not served differently: M1 serves nothing new; a read
  through an unmapped version is recorded with its cause and counted (`UNMAPPED_CASES`, none), not refused;
- a dropped, duplicated or reordered event or receipt, a stream cut at its tail, a step run with
  another updater, receiver or `dt`, or skipped, a visit split over builder calls, a write no
  step's journal made, a changed write, a frame call receipted at the line, a sample no receipt
  settled, and a stream that drifts between the recording and playback (another receiver or
  callback included, or no digest) stop publication.

The faults the ledger stops are catalogued in `ledger`'s module docstring, each with the test here
that pins it. The M1 reviews' findings are pinned at the end, each by its own scene, rounds 1 to 3;
the ledger's capture runs under its switch (`ledger.self_check`), which the suite's conftest turns
on.
"""

from __future__ import annotations

import base64
import dataclasses
import hashlib
import json
import math
import re
import struct
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation import bake, calls as CL, ledger, schedule, updaters
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline import compile as CM

from .test_bake_frame_clock import REFUSED
from .test_bake_parity import BAKED
from .test_manim_clock_updaters import FPS, ROWS, _by
from .test_schedule_golden import BUILDS, PLACE

GOLDENS = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
STREAM = {c["name"]: c for c in json.loads((GOLDENS / "boundary_stream.json").read_text())["cases"]}
CALLS = {c["name"]: c for name in ("updater_calls", "manim_clock_reads")
         for c in json.loads((GOLDENS / f"{name}.json").read_text())["cases"]}
TOL = 1e-6  # the bake-parity tests' (`test_bake_parity.TOL`)


def _proxy(**clock):
    """Section 5.1's pin of the reads' `proxy`: the release's `ValueTracker(t.get_value())` is a
    number at the line, the SDK's `t.base`."""
    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)
    proxy = P.ValueTracker(t.base)
    _by(proxy.get_value, x)
    s = Scene(fps=FPS, **clock)
    s.add(x, t, proxy)
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2, rate_func=lambda p: 1 - p).set_value(2.0), Wait(0.2))
    return s


def _group_rate(**clock):
    """The release's scene as written: the play's `run_time` is the group's, its member keeps its own
    second, so the group's clock maps through `max_end_time` 1 (`composition.py:162-195`); a member
    timed 0.2 s itself would hand it progress an ulp apart."""
    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)
    _by(t.get_value, x)
    s = Scene(fps=FPS, **clock)
    s.add(x, t)
    s.timeline = Sequential(Wait(0.2), P.AnimationGroup(t.animate.set_value(2.0), rate_func=lambda p: 1 - p,
                                                        run_time=0.2))
    return s


READS = {**ROWS, "proxy": _proxy, "group rate": _group_rate}
READ_NAMES = {n.split(":")[0]: n for n in CALLS if n.split(":")[0] in READS}
GOLDEN_XFAIL = {n: w for n, _, w in BUILDS if w}
# every case: (golden name, a builder of its Manim-clock scene, a builder whose updaters write as the
# release's generator writes, for the private values; None where the bake does not build it)
BAKED_BUILD = dict(BAKED)
CASES = ([(n, b, BAKED_BUILD.get(n)) for n, b, _ in BUILDS] +
         [(READ_NAMES[k], (lambda f=f: f(frame_clock="manim")), (lambda f=f: f(frame_clock="manim")))
          for k, f in READS.items()])


def _decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def _bits(x) -> bytes:
    return struct.pack("<d", float(x))


def _param(name):
    w = GOLDEN_XFAIL.get(name)
    return pytest.param(name, marks=[pytest.mark.xfail(strict=True, reason=w)] if w else [], id=name[:70])


def _make(name):
    return next(b for n, b, _ in CASES if n == name)


# -- the traced compile's stream -------------------------------------------------------------------

@pytest.fixture
def traced(monkeypatch):
    """The producer's trace of the scene the test compiles, as the plan phase builds it, without
    the admission (`test_schedule_golden.produced`'s patches)."""
    got: dict = {}

    def plan(compiler, handles):
        items = [it for it in compiler.items if isinstance(it, updaters._UpdaterItem)]
        sched = schedule.Schedule(compiler, items, handles)
        list(sched.produce(handles))
        got["trace"] = CL._trace(sched)

    monkeypatch.setattr(updaters, "plan", plan)
    monkeypatch.setattr(updaters, "emit", lambda compiler, handles: None)
    monkeypatch.setattr(CM.Compiler, "_f1_cowrites", lambda self: None)
    monkeypatch.setattr(CM.Compiler, "_guard", lambda self: None)
    return got


def _trace_of(traced, name, build=None):
    s = (build or _make(name))()
    try:
        s.to_wire()
    except Exception:  # noqa: BLE001, S110  the trace is read in the plan phase; what the compile refuses later is not its
        pass
    assert "trace" in traced, "the compile did not reach the plan phase"
    return traced["trace"]


COMPARED = ("add_pass", "setup", "suspend", "resume", "begin", "interpolate", "finish", "cleanup", "pass", "draw")


def _ours(trace) -> list:
    """The stream as the release's lifecycle record has it (`_lifecycle`'s kinds): each event with
    its frame, item, path, alpha or dt bits, frame count, and the calls before it. A body item's
    resume is the calls' (its place), not a lifecycle event."""
    out, n = [], 0
    for e in trace.events:
        if e.kind == CL.CALL:
            n += 1
            continue
        if e.kind not in COMPARED or (e.kind == CL.RESUME and not e.path):
            continue
        anim = e.kind in ("setup", "suspend", "resume", "begin", "interpolate", "finish", "cleanup")
        out.append((e.kind, e.frame, e.item, tuple(e.path) if anim else None,
                    _bits(e.alpha).hex() if e.kind == "interpolate" else None,
                    _bits(e.dt).hex() if e.kind == "pass" else None,
                    e.count if e.kind == "draw" else None, n))
    return out


def _release(name) -> list:
    ev = STREAM[name]["events"]
    frame, item, alpha, dt, count, ncalls = (_decode(ev[k]) for k in ("frame", "item", "alpha", "dt", "count", "calls"))
    out = []
    for i, kind in enumerate(ev["kind"]):
        path = ev["path"][i]
        if kind in ("suspend", "resume") and path is None:  # the body's: the calls' places
            continue
        out.append((kind, int(frame[i]), float(item[i]), None if path is None else tuple(path),
                    _bits(alpha[i]).hex() if kind == "interpolate" else None,
                    _bits(dt[i]).hex() if kind == "pass" else None,
                    int(count[i]) if kind == "draw" else None, int(ncalls[i])))
    return out


def _diff(got: list, want: list) -> str:
    k = next((i for i, (g, w) in enumerate(zip(got, want)) if g != w), min(len(got), len(want)))
    show = lambda xs: "\n".join(f"  {i}: {x}" for i, x in list(enumerate(xs))[max(0, k - 3):k + 4])  # noqa: E731
    return f"first difference at {k} (of {len(got)} built, {len(want)} recorded)\nbuilt:\n{show(got)}\nrecorded:\n{show(want)}"


def test_every_case_has_a_lifecycle_record():
    assert {n for n, _, _ in CASES} <= set(STREAM) and len(CASES) == 59


@pytest.mark.parametrize("name", [_param(n) for n, _, _ in CASES])
def test_the_stream_is_the_releases_lifecycle_among_its_calls(traced, name):
    trace = _trace_of(traced, name)
    got, want = _ours(trace), _release(name)
    assert got == want, _diff(got, want)


@pytest.mark.parametrize("name", [_param(n) for n, _, _ in CASES])
def test_the_streams_structure(traced, name):
    """Serials are the order; the calls are the records; a visit's calls follow it at once; each
    leaf begins before it interpolates and finishes after; each top-level animation finishes, then
    is cleaned up, before the next finishes."""
    trace = _trace_of(traced, name)
    ev = trace.events
    assert [e.serial for e in ev] == list(range(len(ev)))
    calls = [e for e in ev if e.kind == CL.CALL]
    assert [e.record for e in calls] == trace.records and all(r.serial == e.serial for e, r in zip(calls, trace.records))
    for e in calls:
        assert e.visit is not None and 0 <= e.visit <= e.serial, e
        if e.visit != e.serial:  # else a direct invocation: a visit of its own
            v = ev[e.visit]
            assert v.kind == CL.VISIT and v.subject is e.subject or v.subject == e.subject, (e, v)
            assert all(x.kind == CL.CALL and x.visit == e.visit for x in ev[e.visit + 1:e.serial]), (e, v)
    leaf: dict = {}
    for e in ev:
        if e.kind in (CL.BEGIN, CL.INTERPOLATE, CL.FINISH):
            leaf.setdefault((e.item, e.path), []).append(e)
    for evs in leaf.values():
        kinds = [e.kind for e in evs]
        assert kinds[0] == CL.BEGIN and kinds.count(CL.BEGIN) == 1 and kinds.count(CL.FINISH) <= 1
        if CL.FINISH in kinds:  # after its finish only a fade-out's restore inside its clean-up, at 0
            after = evs[kinds.index(CL.FINISH) + 1:]
            assert all(e.kind == CL.INTERPOLATE and e.j is None and e.alpha == 0.0 for e in after), after
            if after:
                assert any(x.kind == CL.CLEANUP and x.item == after[0].item and x.path == after[0].path[:1]
                           and evs[kinds.index(CL.FINISH)].serial < x.serial < after[0].serial for x in ev), after
    last_finish: dict = {}  # (play, top-level index) -> the serial of the last finish beneath it
    for e in ev:
        if e.kind == CL.FINISH:
            last_finish[(e.item, e.path[0])] = e.serial
        elif e.kind == CL.CLEANUP:
            mine = last_finish.get((e.item, e.path[0]))
            assert mine is not None and mine < e.serial, e  # its own finishes first
            later = [s for (item, k), s in last_finish.items() if item == e.item and k > e.path[0]]
            assert not later, e  # and before the next top-level animation finishes


@pytest.mark.parametrize("key", list(READS))
def test_the_reads_calls_are_the_releases(traced, key):
    name = READ_NAMES[key]
    trace = _trace_of(traced, name)
    c = CALLS[name]["calls"]
    want = list(zip(_decode(c["frame"]).astype(int).tolist(), _decode(c["item"]).tolist(), c["place"], c["handle"],
                    c["role"], _decode(c["dt"]).tolist(), strict=True))
    got = [(r.frame, r.item, PLACE[r.phase], getattr(r.fn, "__name__", "?"), r.role, r.dt) for r in trace.records]
    assert len(got) == len(want)
    for g, w in zip(got, want, strict=True):
        assert g[:3] == w[:3] and g[4] == w[4], (g, w)
        assert g[3] == w[3] or g[3] == "<lambda>", (g, w)  # `_by`'s updater is a lambda in the SDK's scene
        assert (g[5] is None) == np.isnan(w[5]) and (g[5] is None or _bits(g[5]) == _bits(w[5])), (g, w)


# -- the stepped bake executes the same stream -------------------------------------------------------

@pytest.fixture
def executed(monkeypatch):
    """What the forced bake executes: its receipts and the trace they were checked against, each
    call's private value after its step (`_value`: `(serial, value, how, key)`), each step's private
    reads (`private`: serial -> the keys it read from the working values), and the stream's digest."""
    got: dict = {"values": [], "receipts": None, "private": {}}
    real_check, real_init, real_read = ledger.Receipts.check, bake.Builder.__init__, bake._Working.read

    def read(self, node, prop):
        if self.serial is not None:
            got["private"].setdefault(self.serial, set()).add((id(node), prop))
        return real_read(self, node, prop)

    def check(self, trace, history, *logs):
        got["receipts"], got["trace"] = self, trace
        return real_check(self, trace, history, *logs)

    def init(self, source, *a, **k):
        real_init(self, source, *a, **k)
        if isinstance(source, bake._Working):
            got["working"] = source

        def after(fn, handle):  # the receipt of the step running (`ledger.Receipts.step`)
            receipts = got.get("open")
            r = receipts._open[receipts._ran - 1] if receipts is not None and 0 < receipts._ran <= len(
                receipts._open) else None
            if r is not None and isinstance(source, bake._Working):
                got["values"].append((r.serial, *_value(source, fn, handle)))

        self.after_step = after

    real_receipts_init = ledger.Receipts.__init__

    def wrapped_receipts_init(self, *a, **k):
        real_receipts_init(self, *a, **k)
        got["open"] = self

    monkeypatch.setattr(ledger.Receipts, "check", check)
    monkeypatch.setattr(ledger.Receipts, "__init__", wrapped_receipts_init)
    monkeypatch.setattr(bake._Working, "read", read)
    monkeypatch.setattr(bake.Builder, "__init__", init)
    return got


HOLDER = ("halve_a", "place_a")  # the release's value is the holder's first member's x


def _target(fn, handle):
    """What the release's write returns after a call of `fn` on `handle`: `(node, prop, offset)` (a
    dot's x, its translation plus its points' centre; a tracker's value; the first member's x for the
    holder's updaters)."""
    target = handle.submobjects[0] if getattr(fn, "__name__", "") in HOLDER else handle
    tracker = isinstance(target, P.ValueTracker)
    return target.node, "value" if tracker else "translation", 0.0 if tracker else _OFFSETS.get(id(target.node), 0.0)


def _value(working, fn, handle):
    """`(value, how, key)`: the number the release's write returns after the step (`_target`), from the
    private state the step left: `written` by the call so far, `carried` from an earlier call, or the
    `base` no clip writes; None and `engine` where an animation writes it; `key`, its property's."""
    call = bake._CALL.family  # the running call's context
    node, prop, offset = _target(fn, handle)
    key = (id(node), prop)
    sig = bake._signatures(call).get(key)
    if sig is not None and all(isinstance(x, float) for x in sig):
        return sig[0] + offset, "written", key
    got = working._read(node, prop)
    if got is not None:
        return got[0] + offset, "carried" if key in working.values else "base", key
    return None, "engine", key


def _base_value(fn, handle):
    """The number the release's write returns after a call at the script's line, from the base it left
    (`_target`); None where the base is not a number."""
    node, prop, offset = _target(fn, handle)
    try:
        return float(np.ravel(np.asarray(node.base(prop), dtype=float))[0]) + offset
    except (TypeError, ValueError):
        return None


def _tainted(dispatched, private, values) -> set:
    """The serials of the steps whose value follows a served read: a step that was served, or that read
    privately (`private`) a key a tainted step wrote last, or whose visit's earlier step wrote such a key
    (what a step reads of its own call's writes is not read from the working values), and a step whose
    value (`values`: serial -> its key and how it was found) is carried from such a key. An untainted
    step's writes are untainted again."""
    keys, out, visits = set(), set(), {}
    how = {serial: (key, h) for serial, _, h, key in values}
    for r in dispatched:
        earlier = visits.setdefault(r.visit, set())
        if r.reads or (private.get(r.serial, set()) | earlier) & keys:
            out.add(r.serial)
            keys |= set(r.writes)
        else:
            keys -= set(r.writes)
        earlier |= set(r.writes)
        key, h = how.get(r.serial, (None, None))
        if h in ("carried", "base") and key in keys:
            out.add(r.serial)
    return out


_OFFSETS: dict = {}  # id(node) -> the x of its points' centre: what a dot's x is beyond its translation


def _run_bake(name, build):
    """The case's scene recorded by the forced bake; each added object's x beyond its translation
    (`_OFFSETS`) read from the authored state first."""
    added = []
    with pytest.MonkeyPatch.context() as mp:
        real = Scene.add
        mp.setattr(Scene, "add", lambda self, *ms: (added.extend(ms), real(self, *ms))[1])
        s = build()
    _OFFSETS.clear()
    for h in added:
        for m in h.get_family():
            try:
                _OFFSETS[id(m.node)] = float(m.get_x()) - float(np.ravel(m.node.base("translation"))[0])
            except Exception:  # noqa: BLE001, S112  an object whose x is not a number here: not one a probe reads
                continue
    with bake.forced(s):
        return s, bake.record(s)


# The forced bake's outcome on each of the 12 reads, as the integrated baseline builds them (M1 serves
# nothing new, so none may change): built, or refused by the named stop.
READ_REFUSED: dict = {
    "shift_right": r"Manim calls the updater shift_right once there, at frame 6, and it runs no frame of its own after "
                   r"that call .* so a bake has no samples to hold what the call writes",
    "step64": r"BAKE_ANIMATED_READ: the updater step64 reads value of Tracker at frame \d+, a value an animation "
              r"changes, which an updater's step writes",
}


def _baked_names():
    return [n for n, _, v in CASES if n not in REFUSED and n not in GOLDEN_XFAIL and
            READ_REFUSED.get(n.split(":")[0]) is None]


@pytest.mark.parametrize("key", list(READS))
def test_a_reads_forced_bake_keeps_its_outcome(pld_ir, key):
    name = READ_NAMES[key]
    s = READS[key](frame_clock="manim")
    with bake.forced(s):
        if READ_REFUSED.get(key) is not None:
            with pytest.raises((UpdaterRefused, DiagnosticError, NotImplementedError)) as err:
                bake.record(s)
            assert re.search(READ_REFUSED[key], str(err.value)), str(err.value)
            return
        samples = bake.record(s)
    bake.provide(s, samples)
    with bake.forced(s):
        s.to_wire()
    assert name in STREAM


def _plain_trace(name, build=None):
    """The traced compile's trace of the case (`traced`'s patches, applied only around it), its scene
    from `build` (by default the calls golden's builder)."""
    got: dict = {}
    with pytest.MonkeyPatch.context() as mp:
        def plan(compiler, handles):
            items = [it for it in compiler.items if isinstance(it, updaters._UpdaterItem)]
            sched = schedule.Schedule(compiler, items, handles)
            list(sched.produce(handles))
            got["trace"] = CL._trace(sched)

        mp.setattr(updaters, "plan", plan)
        mp.setattr(updaters, "emit", lambda compiler, handles: None)
        mp.setattr(CM.Compiler, "_f1_cowrites", lambda self: None)
        mp.setattr(CM.Compiler, "_guard", lambda self: None)
        return _trace_of(got, name, build)


@pytest.mark.parametrize("name", [pytest.param(n, id=n[:70]) for n in _baked_names()])
def test_the_bake_executes_the_stream_with_the_releases_private_values(pld_ir, executed, name):
    """Every call receipted once against the stream (the bake publishes only past `Receipts.check`),
    which is the traced compile's stream; every step the builder ran left a value; each value a
    step leaves equal to the release's where nothing it follows was served (`_tainted`: an engine
    value read is M3's to give); each call at the script's line compared through the base it left,
    where it is its handle's only one there. Every call is compared or left out, by why; the calls
    left out are the served witness's (`SERVED_CALLS`) and no others."""
    build = next(v for n, _, v in CASES if n == name) or _make(name)
    _run_bake(name, build)
    receipts, trace = executed["receipts"], executed["trace"]
    assert receipts is not None, "the bake checked no receipts"
    assert {r.serial for r in receipts.out} == {rec.serial for rec in trace.records}
    plain = _plain_trace(name, build)  # one builder on both sides: the digest names each updater by its definition
    assert plain.digest() == trace.digest(), "the bake executed another stream than the traced compile's"
    want = _decode(CALLS[name]["calls"]["value"])
    index = {rec.serial: i for i, rec in enumerate(trace.records)}
    fn = {rec.serial: rec.fn for rec in trace.records}
    dispatched = [r for r in receipts.out if r.kind == ledger.DISPATCHED]
    values = executed["values"]
    assert sorted(v[0] for v in values) == sorted(r.serial for r in dispatched), "a step left no value, or two"
    tainted = _tainted(dispatched, executed["private"], values)
    counts = {"compared": 0}
    out: dict = {}  # why -> the indices of the calls left out for it
    bad = []

    def leave(why, serial):
        out.setdefault(why, []).append(index[serial])

    def compare(serial, value, how):
        i = index[serial]
        counts["compared"] += 1
        if not np.isclose(value, want[i], atol=TOL, rtol=0):
            bad.append(f"call {i} (event {serial}, frame {trace.records[i].frame}): built {value!r} ({how}), "
                       f"release {want[i]!r}")

    for serial, value, how, _ in values:
        if how == "engine":
            leave("engine", serial)
        elif serial in tainted:
            leave("served", serial)
        else:
            compare(serial, value, how)
    line: dict = {}
    for r in receipts.out:
        if r.kind == ledger.LINE:
            line.setdefault(id(r.bound), []).append(r)
    for rs in line.values():
        if len(rs) > 1:  # its base holds the last one's
            for r in rs:
                leave("line, not its handle's only one", r.serial)
            continue
        got = _base_value(fn[rs[0].serial], rs[0].bound)
        if got is None:
            leave("line, no number", rs[0].serial)
        else:
            compare(rs[0].serial, got, "base after its line")
    assert not bad, "\n".join(bad)
    assert counts["compared"] + sum(map(len, out.values())) == len(trace.records), (counts, out)
    served = SERVED_CALLS.get(name.split(":")[0])
    assert {why: sorted(v) for why, v in out.items()} == ({"served": list(served)} if served else {}), out


# Reads the bake serves whose bindings are not what the served frame shows, by case: reported to C3 as
# findings (M1 serves nothing new; never fixed silently).
FINDINGS: dict = {}
# Reads the bake serves through a version no executed event is known to write (`Receipts.unmapped`), by case, each
# with its cause: recorded and counted in M1, refused by M3's consumer. Every known case maps: none listed.
UNMAPPED_CASES: dict = {}
# The cases whose bake serves engine reads (a tracker an animation moves: a leaf's samples and finish; one set
# at once: a body item; a group's rate mapped onto its member), by the calls (their indices among the stream's
# calls) that read t: each is served t's value once, bound once, and its private value is left out as served; no
# other call reads, binds or is left out.
SERVED_CALLS = {"rate_inc": range(0, 15), "zero edit": range(7, 16), "group rate": range(7, 15),
                "negative zero": range(7, 15)}
# Each served witness's tracker t as the scene writes it (x adds what it reads of t each call, from 0): its
# base, its edit of no length, and its leaf's start, end and rate (the SDK's, the release's own); the
# negative zero's read is the sign of t (`math.copysign(1.0, t)`), its value from the release's
# `(1 - a) * start + a * end`.
WITNESS = {"rate_inc": {"base": 1.0, "start": 1.0, "end": 2.0, "rate": R.linear, "writer": (0.0, (0,))},
           "zero edit": {"base": 1.0, "edit": 2.0, "edit_before": 1.0},
           "group rate": {"base": 1.0, "start": 1.0, "end": 2.0, "rate": R.smooth, "writer": (1.0, (0, 0))},
           "negative zero": {"base": -0.0, "start": -0.0, "end": 1.0, "rate": R.smooth, "sign": True,
                             "writer": (1.0, (0,))}}
# (each witness's writer of t in the release: `writer`, the leaf at (play, path) whose begin, interpolations and
# finish write it; `edit_before`, the script's set at once just before that play's add pass)


def _release_producer(name, call_index: int):
    """What the release's last write of the witness's t before call `call_index` is, from the witness's writer and
    the release's lifecycle record alone: `("base",)` before any; `("leaf", kind, play, path, calls before it, alpha
    bits)` for a begin or an interpolation; `("end", "finish", play, path, calls before it)`; `("zero", calls before
    it)` for the set at once."""
    w = WITNESS[name.split(":")[0]]
    ev = STREAM[name]["events"]
    item, alpha, ncalls = _decode(ev["item"]), _decode(ev["alpha"]), _decode(ev["calls"])
    if "edit_before" in w:
        cut = next(int(ncalls[i]) for i, k in enumerate(ev["kind"]) if k == "add_pass" and
                   float(item[i]) == w["edit_before"])
        return ("zero", cut) if call_index >= cut else ("base",)
    play, path = w["writer"]
    last = ("base",)
    for i, kind in enumerate(ev["kind"]):
        if ncalls[i] > call_index:
            break
        if kind in ("begin", "interpolate", "finish") and float(item[i]) == play and \
                ev["path"][i] is not None and tuple(ev["path"][i]) == path:
            n = int(ncalls[i])
            last = ("end", kind, play, path, n) if kind == "finish" else \
                ("leaf", kind, play, path, n, _bits(alpha[i]).hex() if kind == "interpolate" else None)
    return last


def _bound_producer(layer, calls_before: dict):
    """A binding's layer in `_release_producer`'s terms (`calls_before`: an event's serial -> the calls before it)."""
    if layer.kind == ledger.BASE:
        return ("base",)
    n = calls_before.get(layer.serial)
    if layer.kind == ledger.ZERO:
        return ("zero", n)
    if layer.kind == ledger.END:
        return ("end", layer.event, layer.play, tuple(layer.path), n)
    if layer.kind == ledger.LEAF:
        return ("leaf", layer.event, layer.play, tuple(layer.path), n,
                _bits(layer.alpha).hex() if layer.event == "interpolate" else None)
    return (layer.kind,)


def _producer_mismatches(name, receipts, trace) -> list:
    """Each served read's binding at its call against the release's producer of t there (`_release_producer`):
    kind, path and occurrence (the calls before the producing event), base and set at once included."""
    index = {rec.serial: i for i, rec in enumerate(trace.records)}
    calls_before, n = {}, 0
    for e in trace.events:
        calls_before[e.serial] = n
        n += e.kind == CL.CALL
    bad = []
    for r in receipts.out:
        for b in r.bindings:
            want = _release_producer(name, index[b.serial])
            got = _bound_producer(b.bound.absolute, calls_before)
            if got != want:
                bad.append(f"{b.text()}: binds {got}, and the release's producer there is {want}")
    return bad


def _bound_value(w: dict, layer):
    """The value of t a binding names (`WITNESS`), None where it names none."""
    if layer.kind == ledger.BASE:
        return w["base"]
    if layer.kind == ledger.ZERO:
        return w.get("edit")
    if layer.kind == ledger.END:
        return w.get("end")
    if layer.kind == ledger.LEAF and "rate" in w:
        a = w["rate"](layer.alpha)
        if w.get("sign"):
            return (1 - a) * w["start"] + a * w["end"]
        return w["start"] + a * (w["end"] - w["start"])
    return None


@pytest.mark.parametrize("name", [pytest.param(n, id=n[:70]) for n in _baked_names()])
def test_each_served_read_is_bound_to_the_releases_last_write(pld_ir, executed, name):
    build = next(v for n, _, v in CASES if n == name) or _make(name)
    _run_bake(name, build)
    receipts, trace = executed["receipts"], executed["trace"]
    index = {rec.serial: i for i, rec in enumerate(trace.records)}
    found = [b.text() for r in receipts.out for b in r.bindings if not b.agrees]
    bad = _producer_mismatches(name, receipts, trace) if name.split(":")[0] in WITNESS else \
        [b.text() for r in receipts.out for b in r.bindings]  # no other case binds (`SERVED_CALLS`)
    witness = WITNESS.get(name.split(":")[0])
    if witness is not None:  # what the binding names is what the release read (`x`'s change at the call)
        want = _decode(CALLS[name]["calls"]["value"])
        for r in receipts.out:
            for b in r.bindings:
                if b.prop != "value":
                    continue
                i = index[r.serial]
                read = want[i] - (want[i - 1] if i else 0.0)
                v = _bound_value(witness, b.bound.absolute)
                ok = v is not None and (math.copysign(1.0, v) == read if witness.get("sign") else
                                        abs(v - read) <= TOL)
                if not ok:
                    bad.append(f"{b.text()}: names {v!r}, and the release read {read!r} (call {i})")
    assert not bad, "\n".join(bad)
    assert found == FINDINGS.get(name, []), "\n".join(found)
    unmapped = [(b.text(), causes) for b, causes in receipts.unmapped]
    assert unmapped == UNMAPPED_CASES.get(name, []), unmapped
    _served_coverage(name, receipts, trace)


def _served_coverage(name, receipts, trace):
    """The calls that read t, each with its one read and its one binding of t (`SERVED_CALLS`); no
    other call reads or binds."""
    index = {rec.serial: i for i, rec in enumerate(trace.records)}
    case = name.split(":")[0]
    want = list(SERVED_CALLS.get(case, ()))
    got = {index[r.serial]: r for r in receipts.out if r.reads or r.bindings}
    assert sorted(got) == want, (sorted(got), want)
    for i, r in got.items():
        assert [(s.key, s.prop) for s in r.reads] == [("Tracker", "value")], (i, r.reads)
        assert [(type(b.node).__name__, b.prop) for b in r.bindings] == [("Tracker", "value")], (i, r.bindings)
        base = float(np.ravel(np.asarray(r.bindings[0].node.base("value"), dtype=float))[0])
        assert _bits(base) == _bits(WITNESS[case]["base"]), (i, base)  # t, not the counter x


def test_a_served_read_and_its_binding_left_off_a_receipt_publish_nothing(pld_ir, monkeypatch):
    """One step of a served witness whose read and binding the bake does not put on its receipt: the serving path's
    own log of what it served that call is reconciled with the receipt before samples leave, so the recording is
    refused; the pinned coverage (`SERVED_CALLS`) is the differential's own check of the same."""
    name = next(n for n in _baked_names() if n.startswith("rate_inc"))
    real = bake._Loop._in_step
    seen = [0]

    def in_step(self, r):
        real(self, r)
        if r is not None:
            seen[0] += 1
            if seen[0] == 3:  # its reads and bindings go nowhere
                self.working.call_reads, self.working.call_bound = [], []

    monkeypatch.setattr(bake._Loop, "_in_step", in_step)
    s = (next(v for n, _, v in CASES if n == name) or _make(name))()
    _refused_and_unpublished(s, r"the serving path served the call of event \d+ at frame \d+ 1 reads and 1 "
                                r"bindings, and its receipt holds 0 and 0")


def test_a_served_read_in_a_step_whose_receipt_was_never_installed_publishes_nothing(pld_ir, monkeypatch):
    """The same witness with its third step's receipt never installed at all (no running event, no lists): the
    serving path logs what it served by the builder's own ordinal of the step, not by what the loop installed, so the
    read served with no receipt context is refused (round 4)."""
    name = next(n for n in _baked_names() if n.startswith("rate_inc"))
    real = bake._Loop._in_step
    seen = [0]

    def in_step(self, r):
        if r is not None:
            seen[0] += 1
            if seen[0] == 3:
                return
        real(self, r)

    monkeypatch.setattr(bake._Loop, "_in_step", in_step)
    s = (next(v for n, _, v in CASES if n == name) or _make(name))()
    _refused_and_unpublished(s, r"the serving path served the call of event \d+ at frame \d+ 1 reads and 0 "
                                r"bindings, and its receipt holds 0 and 0")


def test_an_unmapped_binding_left_off_its_receipt_is_recorded_and_the_receipt_refused(pld_ir, executed, monkeypatch):
    """`test_an_unmapped_binding_on_a_served_read_is_recorded_with_its_cause_and_publishes`' doubled writer record,
    with every step's bindings kept off its receipt: the unmapped read is recorded from the serving path's own log, with
    its cause, and the receipt that does not hold the binding the serving path logged is refused by name (round 5: an
    unmapped binding is counted, never refused, in M1)."""
    real = CM.Compiler._clip_written

    def written(self, node, prop, by, end, *a, **k):
        real(self, node, prop, by, end, *a, **k)
        if prop == "value" and isinstance(self.current, P.AnimationGroup):
            real(self, node, prop, by, end, *a, **k)

    real_in_step = bake._Loop._in_step

    def in_step(self, r):
        real_in_step(self, r)
        if r is not None:
            self.working.call_bound = []

    monkeypatch.setattr(CM.Compiler, "_clip_written", written)
    monkeypatch.setattr(bake._Loop, "_in_step", in_step)
    s, _, _ = _stretched_group()
    _refused_and_unpublished(s, r"the serving path served the call of event \d+ at frame \d+ \d+ reads and [1-9]\d* "
                                r"bindings, and its receipt holds \d+ and 0")
    causes = [c for _, cs in executed["receipts"].unmapped for c in cs]
    assert causes and all("names no one leaf writing it" in c for c in causes if c is not None), causes


# -- faults stop publication ------------------------------------------------------------------------

FAULT_CASE = "control: the dt updater on the scene's object; a 0.52 s wait"


def _refused_and_unpublished(s, match: str):
    with bake.forced(s):
        with pytest.raises((ledger.LedgerMismatch, RuntimeError)) as err:
            bake.record(s)
    assert re.search(match, str(err.value)), str(err.value)
    with bake.forced(s), pytest.raises((DiagnosticError, NotImplementedError, UpdaterRefused)) as again:
        s.to_wire()
    assert "BAKE_NEEDS_RUNNER" in str(again.value), str(again.value)


def _mutate_stream(monkeypatch, mutate):
    real = CL._Trace.__init__

    def init(self, schedule):
        real(self, schedule)
        mutate(self.events)

    monkeypatch.setattr(CL._Trace, "__init__", init)


@pytest.mark.parametrize("fault,mutate,match", [
    ("dropped", lambda ev: ev.pop(len(ev) // 2), r"carries serial"),
    ("duplicated", lambda ev: ev.insert(len(ev) // 2, ev[len(ev) // 2]), r"carries serial"),
    ("reordered", lambda ev: ev.insert(len(ev) // 2, ev.pop(len(ev) // 2 + 1)), r"carries serial"),
])
def test_a_faulty_stream_publishes_nothing(pld_ir, monkeypatch, fault, mutate, match):
    _mutate_stream(monkeypatch, mutate)
    _refused_and_unpublished(_make(FAULT_CASE)(), match)


def _receipt_fault(monkeypatch, fault):
    real = ledger.Receipts.check

    def check(self, trace, history, *logs):
        d = [r for r in self.out if r.kind == ledger.DISPATCHED]
        if fault == "dropped":
            self.out.remove(d[len(d) // 2])
        elif fault == "duplicated":
            self.out.append(d[len(d) // 2])
        elif fault == "reordered":
            i, j = self.out.index(d[1]), self.out.index(d[2])
            self.out[i], self.out[j] = self.out[j], self.out[i]
        elif fault == "dt":
            r = next(r for r in d[len(d) // 2:] if r.dt)
            r.dt = -r.dt
        return real(self, trace, history, *logs)

    monkeypatch.setattr(ledger.Receipts, "check", check)


@pytest.mark.parametrize("fault,match", [("dropped", r"has no receipt"), ("duplicated", r"has two receipts"),
                                         ("reordered", r"out of the stream's order"), ("dt", r"its receipt's is")])
def test_a_faulty_receipt_publishes_nothing(pld_ir, monkeypatch, fault, match):
    _receipt_fault(monkeypatch, fault)
    _refused_and_unpublished(_make(FAULT_CASE)(), match)


def test_a_changed_write_publishes_nothing(pld_ir, monkeypatch):
    """A write the receipts carry whose stored value differs (a sign flipped on the way to the
    working values, and so to the samples) is refused at the visit's commit, before a later read."""
    real = bake._Working.write
    seen = []

    def write(self, node, prop, value, frame):
        seen.append(1)
        if len(seen) == 3:
            value = (-value[0], *value[1:]) if value[0] else (1.0, *value[1:])
        return real(self, node, prop, value, frame)

    monkeypatch.setattr(bake._Working, "write", write)
    _refused_and_unpublished(_make(FAULT_CASE)(), r"the working values hold .* and the write the call of event \d+ "
                                                  r"recorded")


def test_a_stream_that_drifts_before_playback_publishes_nothing(pld_ir):
    s = _make(FAULT_CASE)()
    with bake.forced(s):
        samples = bake.record(s)
    assert samples.stream is not None and len(samples.stream) == 64
    bake.provide(s, dataclasses.replace(samples, stream="0" * 64))
    with bake.forced(s), pytest.raises(RuntimeError, match=r"another stream of events"):
        s.to_wire()

# -- the M1 review's findings, each pinned --------------------------------------------------------------

def _manim_scene(*handles, timeline, fps=FPS):
    s = Scene(fps=fps, frame_clock="manim")
    s.add(*handles)
    s.timeline = timeline
    return s


def _forced_record(s):
    with bake.forced(s):
        return bake.record(s)


def _shifting(name, v):
    def step(m, dt):
        m.shift(np.array(v, dtype=float) * dt)

    step.__name__ = step.__qualname__ = name
    return step


def _ends_in_a_body_item():
    from .test_schedule_golden import counting

    d = P.Dot()
    d.node.key = "d"
    d.add_updater(counting("tick"))
    return _manim_scene(d, timeline=Sequential(Wait(0.2), P.ClearUpdaters(d)))


def test_a_stream_cut_at_its_tail_publishes_nothing(pld_ir, monkeypatch):
    """The stream ends with one sealing event: one cut after the scene's last item (a body item, no call after it)
    lacks it."""
    _forced_record(_ends_in_a_body_item())  # it builds
    _mutate_stream(monkeypatch, lambda ev: ev.pop())
    _refused_and_unpublished(_ends_in_a_body_item(), r"is not sealed")


def test_a_leafs_copies_made_at_its_begin_are_born_before_its_starting_copy(traced):
    """`Transform.begin` makes its target and the target's copy, then `Animation.begin` the starting copy
    (`live_copies`): the stream's copy events of a fade-out's begin end with the starting copy's."""
    from .test_schedule_golden import counting

    d = P.Dot()
    d.add_updater(counting("tick"))
    s = _manim_scene(d, timeline=Sequential(Wait(0.1), P.FadeOut(d, run_time=0.2)))
    try:
        s.to_wire()
    except Exception:  # noqa: BLE001, S110  the trace is read in the plan phase
        pass
    ev = traced["trace"].events
    checked = 0
    for e in ev:
        if e.kind != CL.BEGIN:
            continue
        k, mine = e.serial - 1, []
        while k >= 0 and ev[k].kind in (CL.COPY, CL.SUSPEND) and ev[k].anim is e.anim and ev[k].path == e.path:
            mine.append(ev[k])
            k -= 1
        made = [x.phase for x in reversed(mine) if x.kind == CL.COPY]
        if "starting_mobject" in made and len(set(made)) > 1:
            checked += 1
            assert all(p == "starting_mobject" for p in made[made.index("starting_mobject"):]), made
    assert checked


def test_a_read_of_a_clip_beside_another_in_a_parallel_is_bound(pld_ir, executed):
    """A tracker animated 0.2 s beside an unrelated 0.5 s animation in one Parallel: Manim's frame clock stretches the
    tracker's clip over the Parallel's interval, and the clip's item is the branch that wrote it (`bake._clip_item`,
    never the Parallel), its bindings never unmapped, each what the served frame shows."""
    from palladion.rate import linear
    from palladion.timeline import Parallel
    from palladion.timeline.animation import played

    x, t, sq = P.ValueTracker(0.0), P.ValueTracker(1.0), P.Square()
    _by(t.get_value, x)
    par = Parallel(t.animate(run_time=0.2, rate_func=linear).set_value(2.0),
                   sq.animate(run_time=0.5).shift(np.array([1.0, 0.0, 0.0])))
    s = _manim_scene(x, t, sq, timeline=Sequential(Wait(0.2), par, Wait(0.2)))
    _forced_record(s)
    compiled = executed["working"].compiled
    clips = [c for _, c, _ in compiled._clips[(id(t.node), "value")]]
    assert clips
    branch = played(par.items[0])
    for c in clips:
        item = compiled.item(c)
        assert item is branch or item is par.items[0], (item, branch)
    bound = [b for r in executed["receipts"].out for b in r.bindings]
    assert bound
    bad = [b.text() for b in bound if b.bound.absolute.kind == ledger.UNMAPPED or not b.agrees]
    assert not bad, "\n".join(bad)


def test_an_updater_moved_to_another_object_before_playback_publishes_nothing(pld_ir):
    """The digest names a handle by its node's place in the trees the compile writes, not by its first appearance: an
    updater moved from one dot to the other between the recording and the playback (its attachment's record moved
    whole, so every event is the same but for its receiver) is another stream."""
    d1, d2 = P.Dot(), P.Dot()
    d1.node.key, d2.node.key = "d1", "d2"
    d1.add_updater(_shifting("east", (1.0, 0.0, 0.0)))
    s = _manim_scene(d1, d2, timeline=Sequential(Wait(0.2)))
    samples = _forced_record(s)
    d2.__dict__[updaters._LOG] = d1.__dict__.pop(updaters._LOG)
    bake.provide(s, samples)
    with bake.forced(s), pytest.raises(RuntimeError, match=r"another stream of events"):
        s.to_wire()


def test_samples_without_a_stream_digest_publish_nothing_on_manims_clock(pld_ir):
    s = _make(FAULT_CASE)()
    samples = _forced_record(s)
    bake.provide(s, dataclasses.replace(samples, stream=None))
    with bake.forced(s), pytest.raises(RuntimeError, match=r"carry no digest"):
        s.to_wire()


def _two_on_one():
    d = P.Dot()
    d.node.key = "d"
    d.add_updater(_shifting("east", (1.0, 0.0, 0.0)))
    d.add_updater(_shifting("north", (0.0, 1.0, 0.0)))
    return _manim_scene(d, timeline=Sequential(Wait(0.2)))


def test_a_call_run_with_another_updater_than_its_event_publishes_nothing(pld_ir, monkeypatch):
    """The keys of two calls of one visit swapped on the way to the builder: each step runs the other's updater, which
    the receipt of the step actually run names (the updater object, by identity)."""
    _forced_record(_two_on_one())  # it builds
    real = schedule.Schedule.frame_calls

    def frame_calls(self, frame, windows=None):
        out = list(real(self, frame, windows))
        for i in range(len(out) - 1):
            (r0, a), (r1, b) = out[i], out[i + 1]
            if r0 is r1 and a.visit is not None and a.visit == b.visit and a.key != b.key:
                out[i], out[i + 1] = (r0, dataclasses.replace(a, key=b.key)), (r1, dataclasses.replace(b, key=a.key))
                break
        return out

    monkeypatch.setattr(schedule.Schedule, "frame_calls", frame_calls)
    _refused_and_unpublished(_two_on_one(), r"invoked .*, and the stream's call runs|its run's entry")


def test_a_step_the_builder_skips_publishes_nothing(pld_ir, monkeypatch):
    """A builder that drops the first step of a visit's call: the receipt of that step was dispatched and never ran."""
    real = bake.Builder.call
    done = []

    def call(self, handle, steps, *a, **k):
        if len(steps) > 1 and not done and self.per_frame:
            done.append(1)
            steps = steps[1:]
        return real(self, handle, steps, *a, **k)

    monkeypatch.setattr(bake.Builder, "call", call)
    _refused_and_unpublished(_two_on_one(), r"never ran|invoked .*, and the stream's call runs")
    assert done


def test_each_step_carries_its_own_reads_bindings_and_writes(pld_ir, executed):
    """A visit of two steps, `bump` (x + 1, reading nothing served) then `add` (x + t, t animated): only `add`'s receipt
    holds the served reads and their bindings, under its own serial; `bump`'s write is superseded by `add`'s. Another
    handle reading t on the same frame gets its reads too, though the served value is logged once."""
    from palladion.rate import linear

    x, y, t = P.ValueTracker(0.0), P.ValueTracker(0.0), P.ValueTracker(1.0)

    def bump(m, dt):
        m.increment_value(1.0)

    def add(m, dt):
        m.increment_value(t.get_value())

    def also(m, dt):
        m.increment_value(t.get_value())

    x.add_updater(bump)
    x.add_updater(add)
    y.add_updater(also)
    s = _manim_scene(x, y, t, timeline=Sequential(Wait(0.2), t.animate(run_time=0.2, rate_func=linear).set_value(2.0),
                                                  Wait(0.2)))
    _forced_record(s)
    receipts, trace = executed["receipts"], executed["trace"]
    fn = {rec.serial: rec.fn for rec in trace.records}
    d = [r for r in receipts.out if r.kind == ledger.DISPATCHED]
    key = (id(x.node), "value")
    for r in d:
        if fn[r.serial] is bump:
            assert not r.reads and not r.bindings, r
            assert key in r.writes, r
            how = r.disposition[key]
            assert how[0] == "superseded" and fn[how[1]] is add and how[1] > r.serial, how
        elif r.bindings:
            assert r.reads and all(b.serial == r.serial for b in r.bindings), r
    served = {f: {r.frame for r in d if fn[r.serial] is f and r.reads} for f in (add, also)}
    assert served[add] and served[add] == served[also], served


def test_a_reads_place_is_its_run_of_calls_at_one_place_not_its_visit(pld_ir):
    """One builder call per visit (`calls.VISIT`) leaves what a read is served as it was: a wait's entry and its first
    frame are two visits of one object at one place, judged at the first one's (the entry's), so an updater that reads
    whether a dot shows on the wait's first frame alone (its 13th call), where Manim makes two writes in turn to it (the
    fade's clean-up and the add), stays refused as the integrated baseline refuses it (test_bake_served's re-added
    scene, its read moved to that call)."""
    from palladion import Add, FadeOut
    from palladion.rate import linear

    dot, m = P.Dot(), P.Dot()
    dot.node.key, m.node.key = "dot", "m"
    n = [0]

    def look(mob, dt):
        n[0] += 1
        on = bool(dot.visible) if n[0] == 13 else True
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    s = _manim_scene(dot, m, timeline=Sequential(FadeOut(dot, run_time=1.0, rate_func=linear), Add(dot), Wait(1.0)),
                     fps=10)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert "BAKE_ANIMATED_READ" in str(e.value) and "Manim makes 2 writes in turn" in str(e.value), str(e.value)


def _two_at_the_line():
    """Two updaters called at the script's line (`call_updater=True`), the second removed before the first play: a call
    no run holds (`calls._Trace.uncovered`), receipted before the loop starts, after the first's in the stream."""
    from .test_schedule_golden import counting

    d = P.Dot()
    d.node.key = "d"
    g = counting("second")
    d.add_updater(counting("first"), call_updater=True)
    d.add_updater(g, call_updater=True)
    d.remove_updater(g)
    return _manim_scene(d, timeline=Sequential(Wait(0.2)))


def test_the_receipts_of_calls_at_the_line_take_the_streams_order(pld_ir, monkeypatch):
    _forced_record(_two_at_the_line())  # it builds
    real = ledger.Receipts.check

    def check(self, trace, history, *logs):
        line = [i for i, r in enumerate(self.out) if r.kind == ledger.LINE]
        assert len(line) == 2, line
        i, j = line
        self.out[i], self.out[j] = self.out[j], self.out[i]
        return real(self, trace, history, *logs)

    monkeypatch.setattr(ledger.Receipts, "check", check)
    _refused_and_unpublished(_two_at_the_line(), r"out of the stream's order")


@pytest.mark.parametrize("group", [False, True], ids=["the square faded", "the object holding it faded"])
def test_a_read_after_a_fade_outs_restore_is_bound_to_its_end(pld_ir, executed, group):
    """A fade-out's restore inside its clean-up (an interpolate at 0 after its finish, which the SDK lowers into the
    clip's terminal value, `fading`'s `finish`) holds the fade's end: a read after it agrees with what the frame
    shows."""
    from .test_bake_served import _fade

    s, _ = _fade(group)
    _forced_record(s)
    bound = [b for r in executed["receipts"].out for b in r.bindings]
    assert bound
    bad = [b.text() for b in bound if not b.agrees]
    assert not bad, "\n".join(bad)


def test_a_sample_no_receipt_settled_publishes_nothing(pld_ir, monkeypatch):
    """A track whose value at a frame is not the latest emitted write at or before it (one changed between the
    receipts and the samples)."""
    real = bake._Loop._samples

    def samples(self):
        got = real(self)
        t = got.tracks[0]
        k = len(t.values) // 2
        v = t.values[k]
        changed = dataclasses.replace(t, values=(*t.values[:k], (v[0] + 1.0, *v[1:]), *t.values[k + 1:]))
        return dataclasses.replace(got, tracks=(changed, *got.tracks[1:]))

    monkeypatch.setattr(bake._Loop, "_samples", samples)
    _refused_and_unpublished(_make(FAULT_CASE)(), r"no receipt settled")


# -- shape A's refused later uses, on Manim's clock (pending) -----------------------------------------
#
# C3's request: shape A's four later uses of a replaced source, refused today, as Manim-clock rows of this
# differential, their outcomes fixed before they are wired in. They are V5's recorded cases
# (`test_transform_reuse.py` on c3/v5-shape-a, its `_corpus`); until shape A lands on main the module is
# absent and the rows skip. Each stays refused by name at its use, with no form that builds yet; a refusal
# the clock makes first for another reason would have to be named here as its own row (section 4).
SHAPE_A = {
    "gen0096": "the FadeTransform at <gen0096>:17 uses the VGroup made at <gen0096>:8",  # as FadeTransform source
    "own0281": "the ReplacementTransform at <own0281>:20 uses the Square 'x2' made at <own0281>:6 after that play, "
               "as its target",
    "own0453": "the FadeIn at <own0453>:15 uses the VGroup made at <own0453>:8 after that play, as what it "
               "animates",
    "own0510": "the ReplacementTransform at <own0510>:14 uses the Circle 'x2' made at <own0510>:6, a member of the "
               "VGroup made at <own0510>:9, after that play, as its source",
}


@pytest.mark.parametrize("name", list(SHAPE_A))
def test_shape_as_later_uses_stay_refused_by_name_on_manims_clock(name):
    reuse = pytest.importorskip("palladion.animation.tests.test_transform_reuse",
                                reason="shape A's rows wait for c3/v5-shape-a to land on main")
    e = reuse._refused(reuse._corpus(name, "manim"))
    assert e.file == f"<{name}>" and SHAPE_A[name] in str(e), str(e)
    assert reuse._remedy_of(e).endswith("No form of this builds yet."), str(e)


# -- the M1 review's second round, each pinned ---------------------------------------------------------


def _one_dt_zeroed(monkeypatch):
    """A builder that hands one step `dt` 0 where its event carries a positive `dt`."""
    real = bake.Builder.call
    done = []

    def call(self, handle, steps, *a, **k):
        if not done and self.per_frame and any(dt for _, dt in steps):
            done.append(1)
            steps = [(fn, 0.0 if dt else dt) for fn, dt in steps]
        return real(self, handle, steps, *a, **k)

    monkeypatch.setattr(bake.Builder, "call", call)
    return done


def test_a_step_invoked_with_another_dt_than_its_event_publishes_nothing(pld_ir, monkeypatch):
    """The receipt holds what the builder actually invoked (the handle, the frame, the `dt` or its absence, bit for
    bit), compared with the stream's call before its effects are taken."""
    done = _one_dt_zeroed(monkeypatch)
    _refused_and_unpublished(_make(FAULT_CASE)(), r"invoked .*, and the stream's call")
    assert done


def test_two_lambdas_swapped_before_playback_publish_nothing(pld_ir):
    """Two lambdas on one handle share a qualified name and each is its function's first attachment: the digest names
    a callback by its definition (file, line, column, code), so swapping them between the recording and the playback
    (their attachment records exchanged whole) is another stream."""
    d = P.Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.shift(np.array([dt, 0.0, 0.0])))
    d.add_updater(lambda m, dt: m.shift(np.array([0.0, dt, 0.0])))
    s = _manim_scene(d, timeline=Sequential(Wait(0.2)))
    samples = _forced_record(s)
    log = d.__dict__[updaters._LOG]
    (e0, own0), (e1, own1) = log
    log[:] = [(dataclasses.replace(e0, fn=e1.fn), own0), (dataclasses.replace(e1, fn=e0.fn), own1)]
    bake.provide(s, samples)
    with bake.forced(s), pytest.raises(RuntimeError, match=r"another stream of events"):
        s.to_wire()


@pytest.mark.parametrize("values", [(1.0, 2.0), (1.0, 1.0)], ids=["two values", "one value twice"])
def test_two_instances_of_one_factory_swapped_before_playback_publish_nothing(pld_ir, values):
    """`test_two_lambdas_swapped_before_playback_publish_nothing` with the two updaters one factory's instances on a
    tracker (one definition, each its first attachment): the digest names each by its closure's values as well, so
    `make(1)` and `make(2)` swapped is another stream, and two instances holding one value swapped is the same
    (round 4)."""
    def make(v):
        return lambda m, dt: m.set_value(v)

    t = P.ValueTracker(0.0, key="t")
    t.add_updater(make(values[0]))
    t.add_updater(make(values[1]))
    s = _manim_scene(t, timeline=Sequential(Wait(0.2)))
    samples = _forced_record(s)
    log = t.__dict__[updaters._LOG]
    (e0, own0), (e1, own1) = log
    log[:] = [(dataclasses.replace(e0, fn=e1.fn), own0), (dataclasses.replace(e1, fn=e0.fn), own1)]
    bake.provide(s, samples)
    with bake.forced(s):
        if values[0] == values[1]:
            s.to_wire()
        else:
            with pytest.raises(RuntimeError, match=r"another stream of events"):
                s.to_wire()


@pytest.mark.parametrize("on", [False, True], ids=["switch off", "switch on"])
def test_an_updater_that_changes_its_own_closure_plays_its_recording(pld_ir, monkeypatch, on):
    """A dt updater on a tracker counting its calls in a closure cell it changes (`nonlocal`), over a live wait: the
    recording runs it, so the cell holds another value when the playing compile traces the scene. The digest names
    each updater by its instance's state as its recording read it before any step ran, which the samples carry
    (`calls.snapshot`), so the same object plays its recording, with the switch on as off (round 4 review, finding
    1)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    made = 0

    def count(m, dt):
        nonlocal made
        made += 1
        m.set_value(float(made))

    t = P.ValueTracker(0.0, key="t")
    t.add_updater(count)
    s = _manim_scene(t, timeline=Sequential(Wait(0.3)))
    samples = _forced_record(s)
    assert made > 0
    bake.provide(s, samples)
    with bake.forced(s):
        s.to_wire()


@pytest.mark.parametrize("case", ["swapped", "fresh in its place"])
def test_an_updater_traced_before_its_closure_changed_is_named_by_what_each_recording_reads(pld_ir, case):
    """A factory's instance, traced holding 1 (an earlier recording), then set to hold 2, then recorded again beside
    a fresh instance holding 1: each recording names an updater by its state as that recording read it (`calls.
    snapshot`), never by what an earlier one read. So the two swapped before playback is another stream (round 5
    review, finding 1: a process-wide memo named both by 1, and the swap published); and a fresh instance holding
    2 in its place at playback, as the runner's second process holds it, is the same stream."""
    def make(v):
        def step(m, dt):
            m.set_value(v)

        def set_to(x):
            nonlocal v
            v = x

        step.set_to = set_to
        return step

    f = make(1.0)
    first = P.ValueTracker(0.0, key="first")
    first.add_updater(f)
    earlier = _manim_scene(first, timeline=Sequential(Wait(0.2)))
    _forced_record(earlier)  # f read holding 1
    f.set_to(2.0)
    t = P.ValueTracker(0.0, key="t")
    t.add_updater(f)
    t.add_updater(make(1.0))
    s = _manim_scene(t, timeline=Sequential(Wait(0.2)))
    samples = _forced_record(s)
    log = t.__dict__[updaters._LOG]
    (e0, own0), (e1, own1) = log
    if case == "swapped":
        log[:] = [(dataclasses.replace(e0, fn=e1.fn), own0), (dataclasses.replace(e1, fn=e0.fn), own1)]
    else:
        log[0] = (dataclasses.replace(e0, fn=make(2.0)), own0)
    bake.provide(s, samples)
    with bake.forced(s):
        if case == "swapped":
            with pytest.raises(RuntimeError, match=r"another stream of events"):
                s.to_wire()
        else:
            s.to_wire()


def test_a_frame_call_receipted_at_the_line_publishes_nothing(pld_ir, monkeypatch):
    """A call the loop passes over as made at the script's line must be one the line made (its event, receiver and
    updater, once): a frame's call passed over is no call the line completed."""
    real = bake._Loop._due
    done = []

    def due(self, c):
        if not done and c.phase == "frame":
            done.append(1)
            return False
        return real(self, c)

    monkeypatch.setattr(bake._Loop, "_due", due)
    _refused_and_unpublished(_make(FAULT_CASE)(), r"no call made at the script's line completed")
    assert done


def test_a_receipt_of_an_unknown_kind_publishes_nothing(pld_ir, monkeypatch):
    real = ledger.Receipts.check

    def check(self, trace, history, *logs):
        self._flush()
        self.out[len(self.out) // 2].kind = "elsewhere"
        return real(self, trace, history, *logs)

    monkeypatch.setattr(ledger.Receipts, "check", check)
    _refused_and_unpublished(_make(FAULT_CASE)(), r"of no kind the ledger knows")


def _two_readers():
    from palladion.rate import linear

    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)

    def first(m, dt):
        m.increment_value(t.get_value())

    def second(m, dt):
        m.increment_value(t.get_value())

    x.add_updater(first)
    x.add_updater(second)
    s = _manim_scene(x, t, timeline=Sequential(Wait(0.2), t.animate(run_time=0.2, rate_func=linear).set_value(2.0),
                                               Wait(0.2)))
    return s, first, second


def test_two_readers_of_one_tracker_on_one_handle_each_receipt_their_reads(pld_ir, executed):
    """Two updaters of x read t, which an animation moves, in one visit: the second step's read, a hit on its call's
    read memo before, is its own receipt's, with its bindings under its own serial."""
    s, first, second = _two_readers()
    _forced_record(s)
    receipts, trace = executed["receipts"], executed["trace"]
    fn = {rec.serial: rec.fn for rec in trace.records}
    d = [r for r in receipts.out if r.kind == ledger.DISPATCHED]
    served = {f: [r.frame for r in d if fn[r.serial] is f and r.reads] for f in (first, second)}
    assert served[first] and served[first] == served[second], served
    for r in d:
        if r.reads:
            assert r.bindings and all(b.serial == r.serial for b in r.bindings), r


@pytest.mark.parametrize("values", [(1.0, 1.0), (0.0, -0.0)], ids=["equal values", "signed zeros"])
def test_each_write_is_the_step_whose_journal_made_it(pld_ir, executed, values):
    """Two steps of one visit each set x: the second's write is its own though it equals the first's value (or
    differs from it only in its zero's sign); the first's is superseded by it. The second's is the frame's value
    unless a later visit of the same frame writes again."""
    x = P.ValueTracker(5.0)
    a, b = values

    def one(m, dt):
        m.set_value(a)

    def two(m, dt):
        m.set_value(b)

    x.add_updater(one)
    x.add_updater(two)
    _forced_record(_manim_scene(x, timeline=Sequential(Wait(0.2))))
    receipts, trace = executed["receipts"], executed["trace"]
    fn = {rec.serial: rec.fn for rec in trace.records}
    key = (id(x.node), "value")
    d = [r for r in receipts.out if r.kind == ledger.DISPATCHED]
    assert d
    for r in d:
        assert key in r.writes, r
        how = r.disposition[key]
        if fn[r.serial] is one:
            assert how == ("superseded", r.serial + 1) and fn[how[1]] is two, how
            assert _bits(r.writes[key][1][0]) == _bits(a), r.writes[key]
        else:
            assert how == "emitted" or (how[0] == "superseded" and how[1] > r.serial and fn[how[1]] is one), how
            assert _bits(r.writes[key][1][0]) == _bits(b), r.writes[key]
    assert any(fn[r.serial] is two and r.disposition[key] == "emitted" for r in d)


def test_a_visit_split_over_two_builder_calls_publishes_nothing(pld_ir, monkeypatch):
    """One visit (one `Mobject.update` of x: its two updaters) run as two builder calls, each step's writes
    returned and attributed as they were: the steps name the builder call they ran in, and the stream's one
    visit ran in two."""
    x = P.ValueTracker(5.0)
    x.add_updater(lambda m, dt: m.set_value(1.0))
    x.add_updater(lambda m, dt: m.set_value(2.0))
    real, done = bake.Builder.call, [False]

    def split(self, handle, steps, frame, place=None, at=None, draws=None):
        if len(steps) < 2 or done[0]:
            return real(self, handle, steps, frame, place, at, draws)
        done[0] = True
        writes, changes = {}, []
        for st in steps:
            writes.update(real(self, handle, [st], frame, place, at, draws))
            changes.extend(self.step_changes or [])
        self.step_changes = changes
        return writes

    monkeypatch.setattr(bake.Builder, "call", split)
    _refused_and_unpublished(_manim_scene(x, timeline=Sequential(Wait(0.2))),
                             r"ran in the builder's call \d+, and the stream's visit \d+ is one `Mobject.update`")


def _entropy_at_a_boundary(play: bool):
    """A lone dt updater on a dot drawing its x from a generator made with no seed (`entropy`'s served stream), on a
    live wait (its entry and its first frame's calls, both at dt 0, on one frame); with `play`, after a 0.2 s shift of
    another dot (the play's after-loop call and the wait's entry on one frame). Its lock directory is fixed beside
    this file, so its key is the same wherever the scene is built (`bake.scene_seed`)."""
    d, o = P.Dot(), P.Dot()
    d.node.key, o.node.key = "d", "o"

    def jitter(m, dt):
        m.set_x(float(np.random.default_rng().random()))

    d.add_updater(jitter)
    tl = ([o.animate(run_time=0.2).shift(np.array([1.0, 0.0, 0.0]))] if play else []) + [Wait(0.3)]
    s = Scene(fps=10, frame_clock="manim")
    s.add(d, o)
    s.timeline = Sequential(*tl)
    s.lock_dir = Path(__file__).with_name("boundary_entropy.lock")
    return s


# the dot's x at each frame as the integrated baseline 49b4afe95 draws it (each float's little-endian bits), recorded
# once there from `_entropy_at_a_boundary` built the same way, the lock directory at this file's place
BASELINE_DRAWS = {False: ("6ce9669563d4cd3f", "fba57d1daa52ed3f", "662b679e0369d63f", "a8b1550f05fab23f"),
                  True: ("fe1633139f95e13f", "fba57d1daa52ed3f", "672bfd30d460e83f", "a8b1550f05fab23f",
                         "0cc7336d84c0d33f", "d5894a5d8f14e53f")}


@pytest.mark.parametrize("on", [False, True], ids=["switch off", "switch on"])
@pytest.mark.parametrize("play", [False, True], ids=["a live wait", "a play then a live wait"])
def test_the_draws_at_a_boundary_are_the_baselines(pld_ir, monkeypatch, play, on):
    """The two visits of one run of calls at one place (a live wait's entry and first frame; a play's after-loop call
    and the next wait's entry) draw from the run's one stream in turn, as the baseline's one builder call did: every
    frame's draw, the boundary's first, is 49b4afe95's bit for bit, with the switch on as off (round 4)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    got = _forced_record(_entropy_at_a_boundary(play))
    (track,) = [t for t in got.tracks if t.prop == "translation"]
    xs = tuple(_bits(np.ravel(np.asarray(v, dtype=float))[0]).hex() for v in track.values)
    assert xs == BASELINE_DRAWS[play], xs


def _capture(monkeypatch):
    """A runner of `_two_readers()`'s scene, recorded and played, under a switch setting (`("setter", bool)`, or
    `("env", "0" or "1")` with the setter left to the environment): its samples, its package's bytes, and how often
    the capture ran (receipts made, step hooks, fresh read memos, journal log writes, calls in the serving log)."""
    from palladion.animation import callform, running

    seen = {"receipts": 0, "steps": 0, "fresh": 0, "logged": 0}
    real_init, real_step = ledger.Receipts.__init__, bake._Loop._step
    real_fresh, real_log = running.ConcreteReads.fresh, callform.Call.log_write

    def init(self, *a, **k):
        seen["receipts"] += 1
        real_init(self, *a, **k)

    def step(self, *a, **k):
        seen["steps"] += 1
        return real_step(self, *a, **k)

    def fresh(self):
        seen["fresh"] += 1
        return real_fresh(self)

    def log_write(self, h, prop):
        seen["logged"] += self.log is not None
        return real_log(self, h, prop)

    monkeypatch.setattr(ledger.Receipts, "__init__", init)
    monkeypatch.setattr(bake._Loop, "_step", step)
    monkeypatch.setattr(running.ConcreteReads, "fresh", fresh)
    monkeypatch.setattr(callform.Call, "log_write", log_write)

    def run(how, value):
        if how == "setter":
            monkeypatch.setattr(ledger, "_SELF_CHECK", value)
        else:
            monkeypatch.setattr(ledger, "_SELF_CHECK", None)
            monkeypatch.setenv("PALLADION_SELF_CHECK", value)
        for k in seen:
            seen[k] = 0
        s, w = _two_readers()[0], []
        real_working = bake._Working.__init__

        def working(self, *a, **k):
            real_working(self, *a, **k)
            w.append(self)

        with pytest.MonkeyPatch.context() as mp:
            mp.setattr(bake._Working, "__init__", working)
            with bake.forced(s):
                samples = bake.record(s)
        bake.provide(s, samples)
        with bake.forced(s):
            return samples, s.to_wire(), {**seen, "served": sum(len(x.served_by) for x in w)}

    return run


def test_the_capture_runs_only_under_its_switch_and_changes_no_value_or_package_byte(pld_ir, monkeypatch):
    """`ledger.self_check` off, as a build runs: no receipt, no step hook, no fresh read memo, no journal log, no
    serving log; on, as the suite runs: all of them. A served scene's samples (its stream digest included), served
    values and package bytes are the same either way."""
    run = _capture(monkeypatch)
    off, on = run("setter", False), run("setter", True)
    assert not any(off[2].values()), off[2]
    assert all(on[2].values()), on[2]
    assert off[0] == on[0] and off[0].stream is not None
    assert off[1] == on[1]


@pytest.mark.parametrize("env", ["0", "1"])
def test_an_explicit_self_check_in_the_environment_decides_the_capture(pld_ir, monkeypatch, env):
    """PALLADION_SELF_CHECK set explicitly, the setter left to the environment: "0", the production configuration,
    captures nothing; "1" captures every step."""
    got = _capture(monkeypatch)("env", env)[2]
    assert (any(got.values()) if env == "1" else not any(got.values())) and (env == "0" or all(got.values())), got


@pytest.mark.parametrize("on", [False, True])
def test_a_fault_stops_publication_only_under_the_switch(pld_ir, monkeypatch, on):
    """A step invoked with another `dt` than its event's: with the capture on (the suite's default) the ledger
    refuses it; off (a build) nothing captures it, and the recording publishes: what guards a wrong frame there is
    end to end (M3's finished-package verification, the section 5 differential against the release)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    done = _one_dt_zeroed(monkeypatch)
    s = _make(FAULT_CASE)()
    if on:
        _refused_and_unpublished(s, r"invoked .*, and the stream's call")
    else:
        _forced_record(s)
    assert done


def test_a_wait_entry_and_its_first_frame_far_apart_in_one_frame_build(pld_ir):
    """1e308 at a wait's entry, then -1e308 from its first frame, in one frame: no two samples differ by an overflow
    (the frame's sample is the last write), so it builds, as it did when the two were one builder call."""
    x = P.ValueTracker(0.0)
    n = [0]

    def far(m, dt):
        n[0] += 1
        m.set_value(1e308 if n[0] == 1 else -1e308)

    x.add_updater(far)
    s = _manim_scene(x, timeline=Sequential(Wait(0.3)))
    samples = _forced_record(s)
    assert any(t.prop == "value" and t.values[0][0] == -1e308 for t in samples.tracks), samples.tracks


def test_neighbouring_frames_far_apart_are_refused_by_the_later_frames_updater(pld_ir):
    """1e308 at one frame and -1e308 at the next: the two samples' difference overflows, refused at the later frame
    by the updater that made it."""
    x = P.ValueTracker(0.0)
    n = [0]

    def far(m, dt):
        n[0] += 1
        m.set_value(1e308 if n[0] <= 2 else -1e308)

    x.add_updater(far)
    s = _manim_scene(x, timeline=Sequential(Wait(0.3)))
    with pytest.raises(DiagnosticError, match=r"STEP_NOT_FINITE.*far writes -1e\+308 to component 0 of value .* at "
                                              r"frame 1 \(a value whose change from the frame before overflows; the "
                                              r"frame before: 1e\+308\)"):
        _forced_record(s)


def _births(traced, s, names=None):
    """Each COPY's phase by the class of its animation, with what it copies (`Event.source`) by `names` (an object's
    name, or a copy's kind) where given."""
    try:
        s.to_wire()
    except Exception:  # noqa: BLE001, S110  the trace is read in the plan phase
        pass
    out: dict = {}
    for e in traced["trace"].events:
        if e.kind == CL.COPY:
            src = e.source
            what = getattr(src, "kind", None) if isinstance(src, schedule.CopyRef) else \
                next((n for n, h in (names or {}).items() if h is src), repr(src))
            out.setdefault(type(e.anim).__name__, []).append(e.phase if names is None else (e.phase, what))
    return out


def test_an_animations_copies_are_born_whatever_rides_them(traced):
    """Manim makes an animation's copies whether or not an updater rides them: a tracker's `.animate` (its target
    at construction, the target's copy and the starting copy at begin) and a ReplacementTransform to a given target
    (the target's copy, then the starting copy), with no updater on either; each born from what Manim copies: the
    animated object, the target copy, or for a given target the author's target itself."""
    from .test_schedule_golden import counting

    x, rate, a, b = P.ValueTracker(0.0), P.ValueTracker(1.0), P.Square(), P.Circle()
    x.add_updater(counting("tick"))
    got = _births(traced, _manim_scene(x, rate, a, timeline=Sequential(
        rate.animate(run_time=0.2).set_value(2.0), P.ReplacementTransform(a, b, run_time=0.2))),
        {"rate": rate, "a": a, "b": b})
    assert got.get("AnimationBuilder") == [("target_mobject", "rate"), ("target_copy", "target"),
                                           ("starting_mobject", "rate")], got
    assert got.get("ReplacementTransform") == [("target_copy", "b"), ("starting_mobject", "a")], got


def _stretched_group():
    from palladion.rate import linear

    x, t, sq = P.ValueTracker(0.0), P.ValueTracker(1.0), P.Square()
    _by(t.get_value, x)
    group = P.AnimationGroup(t.animate(run_time=0.2, rate_func=linear).set_value(2.0),
                             sq.animate(run_time=0.5).shift(np.array([1.0, 0.0, 0.0])))
    return _manim_scene(x, t, sq, timeline=Sequential(Wait(0.2), group, Wait(0.2))), t, group


def test_a_stretched_groups_member_clip_is_its_writer_by_the_compiles_record(pld_ir, executed):
    """A tracker animated 0.2 s as a member of a 0.5 s AnimationGroup: its clip's item is the member the compile
    recorded writing it (the group's change, `Compiler.written`), never the group, and every binding is mapped and
    agrees with the served frame."""
    from palladion.timeline.animation import played

    s, t, group = _stretched_group()
    _forced_record(s)
    compiled = executed["working"].compiled
    member = group.items[0] if hasattr(group, "items") else group.animations[0]
    clips = [c for _, c, _ in compiled._clips[(id(t.node), "value")]]
    assert clips
    for c in clips:
        item = compiled.item(c)
        assert item is member or item is played(member), item
    bound = [b for r in executed["receipts"].out for b in r.bindings]
    assert bound
    bad = [b.text() for b in bound if not b.agrees]
    assert not bad, "\n".join(bad)


def test_an_unmapped_binding_on_a_served_read_is_recorded_with_its_cause_and_publishes(pld_ir, executed, monkeypatch):
    """Where the compile's record names two writers of the group's clip, the version is unmapped: every served read
    through it is recorded (`Receipts.unmapped`) with its cause, it never counts as agreeing, and the build publishes,
    the samples playing (round 5: in M1 an unmapped binding is counted, never refused; M3's consumer refuses it)."""
    real = CM.Compiler._clip_written

    def written(self, node, prop, by, end, *a, **k):
        real(self, node, prop, by, end, *a, **k)
        if prop == "value" and isinstance(self.current, P.AnimationGroup):  # the write recorded twice: two named
            real(self, node, prop, by, end, *a, **k)

    monkeypatch.setattr(CM.Compiler, "_clip_written", written)
    s, _, _ = _stretched_group()
    samples = _forced_record(s)
    receipts = executed["receipts"]
    reads = [b for r in receipts.out for b in r.bindings if b.unmapped]
    assert reads and [b for b, _ in receipts.unmapped] == reads
    assert not any(b.agrees for b in reads)
    causes = [c for _, cs in receipts.unmapped for c in cs]
    assert causes and all(c == "the compile's record names no one leaf writing it" for c in causes), causes
    bake.provide(s, samples)
    with bake.forced(s):
        s.to_wire()


# -- the M1 review's third round, each pinned ----------------------------------------------------------------

def test_two_call_updaters_on_two_dots_then_a_live_wait_build(pld_ir):
    """`test_bake_faithful`'s call_updater control with two dots: each `AddUpdater(..., call_updater=True)` is a
    direct invocation, a visit of its own, so each runs in its own builder call and the ledger accepts both."""
    from .test_bake_faithful import _stateful, _to_three
    from .test_bake import baked, dot

    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(_stateful())
    e.add_updater(_stateful())
    s = Scene(fps=10, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), P.AddUpdater(d, _to_three, call_updater=True),
                            P.AddUpdater(e, _to_three, call_updater=True), Wait(0.2))
    with bake.forced(s):
        baked(s)
        s.to_wire()


def _stretched_in_parallel():
    """`_stretched_group()`'s two-member group (t 0.2 s beside a 0.5 s shift) as one branch of a Parallel beside a
    longer unrelated shift: x reads t."""
    from palladion.rate import linear
    from palladion.timeline import Parallel

    x, t, sq, c = P.ValueTracker(0.0), P.ValueTracker(1.0), P.Square(), P.Circle()
    _by(t.get_value, x)
    group = P.AnimationGroup(t.animate(run_time=0.2, rate_func=linear).set_value(2.0),
                             sq.animate(run_time=0.5).shift(np.array([1.0, 0.0, 0.0])))
    body = Parallel(group, c.animate(run_time=0.8).shift(np.array([0.0, 1.0, 0.0])))
    return _manim_scene(x, t, sq, c, timeline=Sequential(Wait(0.2), body, Wait(0.2))), t, group


def test_a_stretched_group_branch_of_a_parallel_is_its_members_write(pld_ir, executed):
    """The group branch of a Parallel resolves through the compile's record of its writer, as the group alone does:
    one writer of one property, every served read mapped and agreeing, and the scene builds."""
    s, t, group = _stretched_in_parallel()
    _forced_record(s)
    bound = [b for r in executed["receipts"].out for b in r.bindings]
    assert bound
    bad = [b.text() for b in bound if not b.agrees or b.unmapped]
    assert not bad, "\n".join(bad)


def test_a_group_members_clip_with_no_writer_record_is_unmapped_not_its_sole_member(pld_ir, executed, monkeypatch):
    """`group rate` (one member) with the compile's record of the tracker's change suppressed: the clip over the
    group's interval names no writer, so every served read through it is recorded unmapped with that cause, never
    bound to the group's sole member in its place; the build publishes (round 5)."""
    real = CM.Compiler._clip_written

    def written(self, node, prop, by, end, *a, **k):
        if prop == "value" and isinstance(self.current, P.AnimationGroup):
            return  # the member's change, recorded by nothing
        real(self, node, prop, by, end, *a, **k)

    monkeypatch.setattr(CM.Compiler, "_clip_written", written)
    s = _group_rate(frame_clock="manim")
    samples = _forced_record(s)
    receipts = executed["receipts"]
    assert receipts.unmapped
    assert all(cs == ("the compile's record names no one leaf writing it",) * len(cs) and cs
               for _, cs in receipts.unmapped), receipts.unmapped
    assert all(b.bound.absolute.kind in (ledger.UNMAPPED, ledger.BASE) for r in receipts.out for b in r.bindings
               if b.prop == "value")
    bake.provide(s, samples)
    with bake.forced(s):
        s.to_wire()


# -- M3's gate: the rows left open in M1, each pinned as it records today (C3's ruling of round 5) -------------------

def _published(s):
    """`s` recorded, then its samples played: the wire."""
    samples = _forced_record(s)
    bake.provide(s, samples)
    with bake.forced(s):
        return s.to_wire()


@pytest.mark.parametrize("on", [False, True], ids=["switch off", "switch on"])
def test_m3s_gate_a_presence_on_a_generated_tracker_is_recorded_unmapped_and_publishes(pld_ir, executed, monkeypatch,
                                                                                    on):
    """A dot whose `visible` is an expression of a tracker (`dot.visible = k.get_value() > 0.5`), faded in beside an
    unrelated shift in a Parallel, read from another dot's updater: presence is written on the tracker the compile
    generates for it (`presence_target`), whose node is no object's, so no edit of the scene's list names the write on
    the Parallel's edge. Under the capture every read of it is recorded unmapped (`Receipts.unmapped`) with that
    cause; the build publishes, the switch on as off (M3's gate row: a presence on a generated tracker)."""
    from palladion.rate import linear
    from palladion.timeline import Parallel

    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    k, dot, sq = P.ValueTracker(1.0, key="k"), P.Dot(), P.Square()
    dot.node.key, sq.node.key = "dot", "sq"
    dot.visible = k.get_value() > 0.5
    body = Parallel(P.FadeIn(dot, run_time=1.0, rate_func=linear),
                    sq.animate(run_time=1.0, rate_func=linear).shift(np.array([1.0, 0.0, 0.0])))
    s, seen = _reading(dot, body, k, sq)
    assert _published(s)
    assert seen and all(seen), seen
    if not on:
        assert executed["receipts"] is None
        return
    unmapped = executed["receipts"].unmapped
    assert unmapped and all(b.prop == "value" and b.node is not dot.node for b, _ in unmapped), unmapped
    assert {c for _, cs in unmapped for c in cs} == {
        "no event of the stream executes its write at the begin: no edit adding its own object's entry on the scene's "
        "list is recorded there"}, [(b.text(), cs) for b, cs in unmapped]


@pytest.mark.parametrize("on", [False, True], ids=["switch off", "switch on"])
def test_m3s_gate_a_foreground_only_edit_makes_no_binding_and_publishes(pld_ir, executed, monkeypatch, on):
    """A dot put in the foreground and taken out of it (`add_foreground_mobject`, `remove_foreground_mobjects`: an edit
    of the foreground list alone), then a fade-in of another dot, whose add re-appends the foreground, read from a third
    dot's updater. No step of the stream edits the foreground alone (the SDK makes such an edit only on the scene, before
    its timeline), and the dot is listed throughout, so its presence has no write and its reads are no served read:
    none carries a binding, nothing is recorded unmapped, the edit log holds no entry of it, and the build publishes,
    the switch on as off (M3's gate row: a foreground-only edit, which reaches no binding)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    dot, other = P.Dot(), P.Dot()
    dot.node.key, other.node.key = "dot", "other"
    s, seen = _reading(dot, P.FadeIn(other, run_time=1.0), dot)
    s.add_foreground_mobject(dot)
    s.remove_foreground_mobjects(dot)
    assert _published(s)
    assert seen and all(seen), seen
    if not on:
        assert executed["receipts"] is None
        return
    assert executed["receipts"].unmapped == []
    assert not [b.text() for r in executed["receipts"].out for b in r.bindings if b.node is dot.node]
    logged = [m for log in (executed["trace"].edits or {}).values() for _, m, _, _, _ in log]
    assert not any(m is dot for m in logged), logged


def _readded_moving_reads():
    """`test_bake_served._readded(apart=False)` with its reader reading the dot's `visible` only where `dt` is
    positive: a dot faded out (linear, one second), so removed in the fade's clean-up, added back at that frame, then
    a one-second wait; no call reads between the removal and the re-add, which the compile merges at one instant."""
    from palladion.rate import linear

    dot, m = P.Dot(), P.Dot()
    dot.node.key, m.node.key = "dot", "m"
    seen = []

    def look(mob, dt):
        if dt > 0:
            on = bool(dot.visible)
            seen.append(on)
            mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    s = Scene(fps=10, frame_clock="manim")
    s.add(dot, m)
    s.timeline = Sequential(P.FadeOut(dot, run_time=1.0, rate_func=linear), P.Add(dot), Wait(1.0))
    return s, seen


def test_reads_after_a_merged_removal_and_re_add_are_bound_to_the_write_kept(pld_ir, executed):
    """The fade's removal and the add, folded by the compile into one presence write it keeps (the add's): every
    later read is bound to that write once both have executed, so the scene builds and shows the dot."""
    s, seen = _readded_moving_reads()
    _forced_record(s)
    bound = [b for r in executed["receipts"].out for b in r.bindings if b.prop == "visible"]
    assert bound and seen and seen[-1] is True, (len(bound), seen)
    bad = [b.text() for b in bound if not b.agrees or b.unmapped]
    assert not bad, "\n".join(bad)
    assert any(b.bound.absolute.kind == ledger.ZERO for b in bound), [b.text() for b in bound]


def _counter(clock):
    """A per-call counter over a one-second wait, on `clock`."""
    x = P.ValueTracker(0.0)
    x.add_updater(lambda m, dt: m.increment_value(1.0))
    s = Scene(fps=10, frame_clock=clock)
    s.add(x)
    s.timeline = Sequential(Wait(1.0))
    return s


@pytest.mark.parametrize("recorded,played,match", [
    ("manim", "exact", r"a scene on the exact clock, carry the digest of a stream on Manim's frame clock"),
    ("exact", "manim", r"a scene on Manim's frame clock, carry no digest of the stream"),
])
def test_a_recording_on_one_clock_given_to_the_other_publishes_nothing(pld_ir, recorded, played, match):
    """A forced bake's samples on one clock, given to the same scene built on the other: refused at playback, both
    ways."""
    s = _counter(recorded)
    with bake.forced(s):
        samples = bake.record(s)
    other = _counter(played)
    bake.provide(other, samples)
    with bake.forced(other), pytest.raises(RuntimeError, match=match):
        other.to_wire()


def test_a_call_the_line_completed_made_again_by_the_loop_publishes_nothing(pld_ir, monkeypatch):
    """The inverse of `test_a_frame_call_receipted_at_the_line_publishes_nothing`: the `count` witness's
    call_updater call, completed at the script's line, made again by the loop (its increment twice): the line's
    completion is consumed by no receipt at the line."""
    real = bake._Loop._due
    forced = []

    def due(self, c):
        got = real(self, c)
        if not got and c.phase == "call_updater":
            forced.append(c)
            return True
        return got

    monkeypatch.setattr(bake._Loop, "_due", due)
    _refused_and_unpublished(READS["count"](frame_clock="manim"), r"the script's line made .* and no receipt at the "
                                                                  r"line consumed it")
    assert forced


@pytest.mark.parametrize("fault", ["dropped", "changed"])
def test_a_return_that_is_not_the_journals_record_publishes_nothing(pld_ir, monkeypatch, fault):
    """A builder whose return drops a key its journal wrote, or changes a value's bits: the return is compared with
    the journal's own record of the call before it is taken."""
    real = bake.Builder.call
    done = []

    def call(self, *a, **k):
        got = real(self, *a, **k)
        if not done and got:
            done.append(1)
            key = next(iter(got))
            if fault == "dropped":
                del got[key]
            else:
                node, value = got[key]
                got[key] = (node, (value[0] + 1.0, *value[1:]))
        return got

    monkeypatch.setattr(bake.Builder, "call", call)
    match = r"did not return .* which its journal's operations wrote" if fault == "dropped" else \
        r"returned .* as .*, and its journal's operations gave"
    _refused_and_unpublished(_make(FAULT_CASE)(), match)
    assert done


def test_a_store_that_does_not_hold_the_recorded_write_publishes_nothing(pld_ir, monkeypatch):
    """A tracker incremented at its wait's entry and again at the first frame (two visits of one frame), the store's
    first write sign-flipped: the second increment would read the flipped value and the frame's sum would publish
    consistently wrong; the commit of the first visit finds the store does not hold the write it recorded."""
    x = P.ValueTracker(1.0)
    x.add_updater(lambda m, dt: m.increment_value(1.0))
    real = bake._Working.write
    done = []

    def write(self, node, prop, value, frame):
        if not done and prop == "value":
            done.append(1)
            value = tuple(-v for v in value)
        return real(self, node, prop, value, frame)

    monkeypatch.setattr(bake._Working, "write", write)
    _refused_and_unpublished(_manim_scene(x, timeline=Sequential(Wait(0.3))),
                             r"the working values hold value of .* and the write the call of event \d+ recorded")
    assert done


def test_an_equal_valued_wrong_version_is_caught_by_the_releases_producer(pld_ir, executed, monkeypatch):
    """rate_inc's first interpolation (progress 0: the tracker's base value) bound as its base wherever it is the
    version: the values agree, the served frame shows the same, and the witness's read is the same number; only the
    release's producer there (its kind and occurrence) tells them apart."""
    name = next(n for n in _baked_names() if n.startswith("rate_inc"))
    real = ledger.Bindings.version
    first = []

    def version(self, frames, clip, origin, serial, node=None):
        v = real(self, frames, clip, origin, serial, node)
        if v is not None and v.kind == ledger.LEAF and v.event == "interpolate":
            if not first:
                first.append(v.serial)
            if v.serial == first[0]:
                return ledger.Binding(ledger.BASE)
        return v

    monkeypatch.setattr(ledger.Bindings, "version", version)
    _run_bake(name, next(v for n, _, v in CASES if n == name) or _make(name))
    bad = _producer_mismatches(name, executed["receipts"], executed["trace"])
    assert first and bad and all("binds ('base',)" in x and "'interpolate'" in x for x in bad), bad


# -- round 4 ------------------------------------------------------------------------------------------------------

def _removal_in_parallel(readd: bool):
    """`test_bake_served._removal_scene(expr=False)` with its one-second linear fade-out beside an unrelated
    one-second shift of a square in a Parallel, so the removal sits on the Parallel's end (`listpresence._together`);
    with `readd`, the dot added back at that instant (`P.Add`), which the compile folds with the removal into one
    presence write. A reader of the dot's `visible` on another dot, at every call (with `readd`, where `dt` is
    positive: a read between the removal and the add is refused, `test_bake_served`); then a one-second wait."""
    from palladion.rate import linear
    from palladion.timeline import Parallel

    dot, m, sq = P.Dot(), P.Dot(), P.Square()
    dot.node.key, m.node.key, sq.node.key = "dot", "m", "sq"
    seen = []

    def look(mob, dt):
        if dt > 0 or not readd:
            on = bool(dot.visible)
            seen.append(on)
            mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    body = Parallel(P.FadeOut(dot, run_time=1.0, rate_func=linear),
                    sq.animate(run_time=1.0, rate_func=linear).shift(np.array([1.0, 0.0, 0.0])))
    tl = [body] + ([P.Add(dot)] if readd else []) + [Wait(1.0)]
    return _manim_scene(dot, m, sq, timeline=Sequential(*tl), fps=10), seen


@pytest.mark.parametrize("on", [False, True], ids=["switch off", "switch on"])
@pytest.mark.parametrize("readd", [False, True], ids=["removed", "removed and re-added"])
def test_a_presence_change_on_a_parallels_edge_is_its_branchs_write(pld_ir, executed, monkeypatch, readd, on):
    """A fade-out's removal on its Parallel's end (`listpresence._together`), alone or folded with an add at that
    instant: the presence write is the fade's, the branch whose clean-up made it, so every read of the dot's `visible`
    is bound to an executed version that agrees with the frame served, the scene builds with the switch on as off, and
    the reads are the release's (the removal's as `test_bake_served`'s without the Parallel, its after-loop read off;
    once re-added, on at every call of positive `dt`: the fade's frames but its first, and the wait's)."""
    from .test_bake_served import RELEASE_REMOVAL

    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    s, seen = _removal_in_parallel(readd)
    got = _forced_record(s)
    assert seen == ([True] * 18 if readd else RELEASE_REMOVAL), seen
    if not readd:
        after = next(v for v in got.served if v.phase == "after_loop" and v.frame == 10)
        assert (after.side, after.at, after.value[0]) == ("left", 10, 0.0), after
    if on:
        bound = [b for r in executed["receipts"].out for b in r.bindings if b.prop == "visible"]
        assert bound
        bad = [b.text() for b in bound if not b.agrees or b.unmapped]
        assert not bad, "\n".join(bad)
    else:
        assert executed["receipts"] is None


def _invisible_fade_in_in_parallel():
    """A dot authored invisible (`visible = False`) faded in beside an unrelated shift of a square in a Parallel, so
    its introduction sits on the Parallel's start (`listpresence._together`): the presence write there holds 0, as
    its removal would. A reader of the dot's `visible` on another dot, at every call; then a half-second wait."""
    from palladion.rate import linear
    from palladion.timeline import Parallel

    dot, m, sq = P.Dot(), P.Dot(), P.Square()
    dot.node.key, m.node.key, sq.node.key = "dot", "m", "sq"
    dot.visible = False
    seen = []

    def look(mob, dt):
        on = bool(dot.visible)
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    body = Parallel(P.FadeIn(dot, run_time=1.0, rate_func=linear),
                    sq.animate(run_time=1.0, rate_func=linear).shift(np.array([1.0, 0.0, 0.0])))
    return _manim_scene(m, sq, timeline=Sequential(body, Wait(0.5)), fps=10), seen, dot


@pytest.mark.parametrize("on", [False, True], ids=["switch off", "switch on"])
def test_a_presence_write_on_a_node_authored_invisible_is_bound_by_its_recorded_direction(pld_ir, executed,
                                                                                        monkeypatch, on):
    """The introduction of a dot authored invisible, on its Parallel's start: the write holds 0, as a removal would,
    so its direction is the compile's record of the write (`presence_written`), never its value. Every read of the dot's
    `visible` is bound to the fade-in's set-up, the producer's event that puts it on (its serial), and agrees with the
    frame served; the scene builds with the switch on as off (round 5 review, finding 2)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", on)
    s, seen, dot = _invisible_fade_in_in_parallel()
    _forced_record(s)
    assert seen and not any(seen), seen
    if not on:
        assert executed["receipts"] is None
        return
    bound = [b for r in executed["receipts"].out for b in r.bindings if b.prop == "visible" and b.node is dot.node]
    assert bound
    bad = [b.text() for b in bound if not b.agrees or b.unmapped]
    assert not bad, "\n".join(bad)
    setup = next(e for e in executed["trace"].events if e.kind == CL.SETUP and type(e.anim).__name__ == "FadeIn")
    assert {(b.bound.absolute.kind, b.bound.absolute.serial, b.bound.absolute.event) for b in bound} == \
        {(ledger.ZERO, setup.serial, "setup")}


def _reading(target, body, *listed):
    """A reader of `target`'s `visible` on a dot, at every call, over `body` then a half-second wait, `listed` on the
    scene from the start (Manim's frame clock, 10 fps); what it saw."""
    m = P.Dot()
    m.node.key = "m"
    seen = []

    def look(mob, dt):
        on = bool(target.visible)
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    return _manim_scene(m, *listed, timeline=Sequential(body, Wait(0.5)), fps=10), seen


def _bound_to(executed, node) -> set:
    """`(kind, serial, event, place path)` of the absolute binding of every read of `node`'s `visible`, each read agreeing
    and none unmapped."""
    bound = [b for r in executed["receipts"].out for b in r.bindings if b.prop == "visible" and b.node is node]
    assert bound
    bad = [b.text() for b in bound if not b.agrees or b.unmapped]
    assert not bad, "\n".join(bad)
    places = executed["trace"].places
    return {(b.bound.absolute.kind, b.bound.absolute.serial, b.bound.absolute.event,
             (places.get(id(b.bound.absolute.item)) or (None, None))[1]) for b in bound}


def test_an_object_the_add_pass_lists_is_bound_to_the_add_pass(pld_ir, executed, monkeypatch):
    """A circle no one listed, shifted in a Parallel's second branch beside a shift of a square: Manim's add pass lists
    it before either branch's set-up, so every read of its `visible` is bound to the play's `ADD_PASS` (its producer
    serial, before the first branch's set-up), attributed to the second branch (round 5 review, finding 3)."""
    from palladion.rate import linear
    from palladion.timeline import Parallel

    monkeypatch.setattr(ledger, "_SELF_CHECK", True)
    sq, circ = P.Square(), P.Circle()
    sq.node.key, circ.node.key = "sq", "circ"
    right = np.array([1.0, 0.0, 0.0])
    body = Parallel(sq.animate(run_time=1.0, rate_func=linear).shift(right),
                    circ.animate(run_time=1.0, rate_func=linear).shift(right))
    s, seen = _reading(circ, body, sq)
    _forced_record(s)
    assert seen and all(seen), seen
    events = executed["trace"].events
    add = next(e for e in events if e.kind == CL.ADD_PASS and e.item == 0.0)
    assert add.serial < min(e.serial for e in events if e.kind == CL.SETUP and e.item == 0.0)
    assert _bound_to(executed, circ.node) == {(ledger.ZERO, add.serial, "add_pass", (1,))}


def test_a_removal_in_a_clean_up_is_bound_to_that_clean_up(pld_ir, executed, monkeypatch):
    """`_removal_in_parallel`'s fade-out removes its dot in its clean-up (the log's "clean-up", not its finish's): every
    read of the dot's `visible` after it is bound to the fade-out's `CLEANUP` (round 5 review, finding 3, V3's split)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", True)
    s, _ = _removal_in_parallel(False)
    _forced_record(s)
    events = executed["trace"].events
    clean = next(e for e in events if e.kind == CL.CLEANUP and e.item == 0.0 and e.path == (0,))
    dot = next(b.node for r in executed["receipts"].out for b in r.bindings if getattr(b.node, "key", None) == "dot")
    zero = {b for b in _bound_to(executed, dot) if b[0] == ledger.ZERO}
    assert zero == {(ledger.ZERO, clean.serial, "cleanup", (0,))}, zero


def test_an_object_a_succession_sets_up_in_its_finish_is_bound_to_that_set_up(pld_ir, executed, monkeypatch):
    """A Succession of a one-second fade-in and a zero-length fade-in of a square: the second member's start is the
    play's end, so the Succession's finish activates it there (the log's "set-up" by that member, at its occurrence),
    and every read of the square's `visible` after the play is bound to that member's `SETUP`, made in the finish
    (round 5 review, finding 3, V3's split; the delta review's finding 2: read off the record, not found by subject)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", True)
    circ, late = P.Circle(), P.Square()
    circ.node.key, late.node.key = "circ", "late"
    s, seen = _reading(late, P.Succession(P.FadeIn(circ, run_time=1.0), P.FadeIn(late, run_time=0)))
    _forced_record(s)
    assert seen and seen[-1], seen
    events = executed["trace"].events
    setup = next(e for e in events if e.kind == CL.SETUP and e.item == 0.0 and e.path == (0, 1))
    assert setup.serial > max(e.serial for e in events if e.kind == CL.FINISH and e.item == 0.0 and e.path == (0, 0))
    zero = {b for b in _bound_to(executed, late.node) if b[0] == ledger.ZERO}
    assert zero == {(ledger.ZERO, setup.serial, "setup", (0,))}, zero  # the Succession's write, its member's set-up


def _setups(executed) -> dict:
    """The first play's `SETUP` events by their place."""
    return {e.path: e for e in executed["trace"].events if e.kind == CL.SETUP and e.item == 0.0}


def test_the_first_member_a_succession_activates_is_bound_to_its_own_set_up(pld_ir, executed, monkeypatch):
    """`Succession(FadeIn(a), FadeIn(b))`: the Succession's begin activates its first member, whose set-up puts the
    circle on; the log records that activation as the member's, at its occurrence, so every read of the circle's
    `visible` is bound to the member's own `SETUP`, never the Succession's (the delta review's finding 2)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", True)
    circ, sq = P.Circle(), P.Square()
    circ.node.key, sq.node.key = "circ", "sq"
    s, seen = _reading(circ, P.Succession(P.FadeIn(circ, run_time=1.0), P.FadeIn(sq, run_time=1.0)))
    _forced_record(s)
    assert seen and all(seen), seen
    setups = _setups(executed)
    assert setups[(0,)].serial < setups[(0, 0)].serial
    zero = {b[:3] for b in _bound_to(executed, circ.node) if b[0] == ledger.ZERO}
    assert zero == {(ledger.ZERO, setups[(0, 0)].serial, "setup")}, (zero, setups[(0,)].serial)


def _unmapped_reads(executed, node) -> set:
    """The causes recorded unmapped of the reads of `node`'s `visible`, each read's binding unmapped and none `ZERO`."""
    bound = [b for r in executed["receipts"].out for b in r.bindings if b.prop == "visible" and b.node is node]
    assert bound and all(b.unmapped for b in bound), [b.text() for b in bound]
    assert not any(b.bound.absolute.kind == ledger.ZERO for b in bound), [b.text() for b in bound]
    return {c for b, causes in executed["receipts"].unmapped if b.node is node and b.prop == "visible" for c in causes}


@pytest.mark.parametrize("group", ["AnimationGroup", "LaggedStart"])
def test_an_object_put_on_through_a_listed_groups_family_is_recorded_unmapped_and_publishes(pld_ir, executed,
                                                                                            monkeypatch, group):
    """A circle no one listed, shifted inside an AnimationGroup (a LaggedStart) beside a listed square's shift: the add
    pass lists the group's own generated group, whose family puts the circle on. The log records that group's entry,
    never one of the circle's own object, so no recorded edit names the circle's presence write: every read of its
    `visible` is recorded unmapped with that cause, never bound to the group's `SETUP`, and the build publishes (the
    delta review's finding 3)."""
    from palladion.rate import linear

    monkeypatch.setattr(ledger, "_SELF_CHECK", True)
    sq, circ = P.Square(), P.Circle()
    sq.node.key, circ.node.key = "sq", "circ"
    right = np.array([1.0, 0.0, 0.0])
    body = getattr(P, group)(sq.animate(run_time=1.0, rate_func=linear).shift(right),
                             circ.animate(run_time=1.0, rate_func=linear).shift(right))
    s, seen = _reading(circ, body, sq)
    assert _published(s)
    assert seen and all(seen), seen
    assert _unmapped_reads(executed, circ.node) == {
        "no event of the stream executes its write at the begin: no edit adding its own object's entry on the scene's "
        "list is recorded there"}


@pytest.mark.parametrize("record", ["missing", "several"])
def test_a_presence_write_whose_edit_is_not_one_recorded_edit_is_recorded_unmapped_and_publishes(pld_ir, executed,
                                                                                                 monkeypatch, record):
    """The log's record of a presence write's edit, made to name none (the late member's activation in the
    Succession's finish taken out of it) or two related edits (the first member's activation recorded also as the
    Succession's own set-up): the write is recorded unmapped with that cause, never bound to another event of its
    place (the Succession's clean-up or set-up), and the build publishes (the delta review's finding 3, and its check
    of the relation `_edit` selects by)."""
    monkeypatch.setattr(ledger, "_SELF_CHECK", True)
    circ, other = P.Circle(), P.Square()
    circ.node.key, other.node.key = "circ", "other"
    members = (P.FadeIn(other, run_time=1.0), P.FadeIn(circ, run_time=0)) if record == "missing" else \
        (P.FadeIn(circ, run_time=1.0), P.FadeIn(other, run_time=1.0))
    real = ledger.Bindings.__init__

    def init(self, trace, *a, **k):
        real(self, trace, *a, **k)
        edits = {}
        for key, log in self.edits.items():
            ours = [e for e in log if e[1] is circ]
            edits[key] = [e for e in log if e[1] is not circ] if record == "missing" else \
                log + [(at[0], m, how, step, None) for _, m, how, step, at in ours if at is not None]
        self.edits = edits

    monkeypatch.setattr(ledger.Bindings, "__init__", init)
    s, seen = _reading(circ, P.Succession(*members))
    assert _published(s)
    assert seen and seen[-1], seen
    edge, why = ("cleanup", "no edit adding its own object's entry on the scene's list is recorded there") \
        if record == "missing" else ("begin", "several recorded edits of its object there (2)")
    assert _unmapped_reads(executed, circ.node) == {f"no event of the stream executes its write at the {edge}: {why}"}


def _presence_written(monkeypatch, scene) -> dict:
    """`scene` compiled with a `presence_written` dict put on its compiler before presence runs, as the bake puts one
    under the capture: the dict and `presence_merged` as the wire was written, and for each written step its node's
    place in the wire, the property, the step's first frame, and the direction recorded."""
    from palladion.core import scene as core_scene

    got: dict = {}
    real = CM.Compiler.presence

    def presence(self):
        self.__dict__["presence_written"] = {}
        got["compiler"] = self
        return real(self)

    def emitted(core, wire, node_index):
        c = got.get("compiler")
        if c is None or core is not c.core:
            return
        written = c.__dict__["presence_written"]
        order = bake._preorder(core.root)
        steps = []
        for pos, n in enumerate(order):
            for clip in n.clips():
                w = written.get(id(clip.interval))
                if w is not None and w[0] is clip.interval:
                    steps.append((bake._frames(c, clip.interval, "a presence step")[0], pos, clip.prop.name,
                                  bool(w[1].value), n))
        got.update(written=dict(written), merged=dict(c.__dict__.get("presence_merged", {})), wire=wire, order=order,
                   steps=sorted(steps, key=lambda x: x[:2]))

    monkeypatch.setattr(CM.Compiler, "presence", presence)
    core_scene.WRITTEN_CHECKS.append(emitted)
    try:
        scene.to_wire()
    finally:
        core_scene.WRITTEN_CHECKS.remove(emitted)
    return got


def _drawn(got) -> list:
    """What the wire draws (`bake._Evaluation`: pld-ir's build and evaluation of it) of each written step's property
    at the step's first frame, in `got["steps"]`' order."""
    ev = bake._Evaluation(got["wire"], "presence_written", got["order"])
    try:
        return [ev.value(pos, prop, frame)[0] for frame, pos, prop, _, _ in got["steps"]]
    finally:
        ev.close()


def test_the_presence_writes_recorded_are_the_directions_the_wire_draws(pld_ir, monkeypatch):
    """V3's seam (`presence_written`, C3's leave of round 5): every presence write the compile keeps is recorded with its
    event, whose `value` is the direction the wire draws at the step's first frame, merged or not. Unmerged: a square
    faded in and out, and a circle authored invisible faded in and out, whose wire holds 0 at both writes while their
    records say on, then off. Merged: a fade-out and an add at its end, one step, which `presence_written` and
    `presence_merged` hold alike, the add's event the one written."""
    sq, ghost = P.Square(), P.Circle()
    ghost.visible = False
    s = Scene(fps=10)
    s.timeline = Sequential(P.FadeIn(sq, run_time=0.5), P.FadeIn(ghost, run_time=0.5), P.FadeOut(sq, run_time=0.5),
                            P.FadeOut(ghost, run_time=0.5), Wait(0.5))
    got = _presence_written(monkeypatch, s)
    assert not got["merged"]
    assert len(got["written"]) == len(got["steps"]) == 4
    drawn = _drawn(got)
    mine = [(on, d) for (_, _, _, on, n), d in zip(got["steps"], drawn) if n is sq.node]
    assert [on for on, _ in mine] == [True, False] and [d > 0.5 for _, d in mine] == [True, False], mine
    theirs = [(on, d) for (_, _, _, on, n), d in zip(got["steps"], drawn) if n is ghost.node]
    assert theirs == [(True, 0.0), (False, 0.0)], theirs

    dot = P.Dot()
    s = Scene(fps=10)
    s.add(dot)
    s.timeline = Sequential(P.FadeOut(dot, run_time=0.5), P.Add(dot), Wait(0.5))
    got = _presence_written(monkeypatch, s)
    (key,) = got["merged"]
    step, ev = got["written"][key]
    assert step is got["merged"][key][0] and any(e is ev for e in got["merged"][key][1])
    assert len(got["merged"][key][1]) == 2
    ((_, _, _, on, n),) = [x for x in got["steps"] if x[4] is dot.node]
    assert on and _drawn(got)[[x[4] for x in got["steps"]].index(dot.node)] > 0.5


# -- the scene-list model's edit log (`SceneList.apply_event`'s `edits`: V3's seam, C3's leave of round 4) -------

def _list_world(which):
    """A scene list and a timeline tree mapped onto plays (`SL.from_timeline`), with names: V3's `_split_world`
    ("replace", "matching": a Parallel split into two plays sharing one begin); a fade-out beside a shift in a
    Parallel ("parallel"); a Succession of a fade-in and a fade-out, whose hand-off is a frame event ("succession"); a
    shift of a square beside a shift of a circle no one listed, which the add pass lists ("add pass"); a Succession of a
    fade-in and a zero-length fade-in, whose second member's start is the play's end, so the Succession's finish sets
    it up ("late")."""
    from palladion.timeline import Parallel, scenelist as SL
    from palladion.timeline.tests.test_scenelist import _split_world

    if which in ("replace", "matching"):
        return _split_world(which)
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    scene = SL.SceneList().add(a, c)
    right = np.array([1.0, 0.0, 0.0])
    if which == "parallel":
        first, second = P.FadeOut(a, run_time=1), c.animate(run_time=1).shift(right)
        tree = SL.from_timeline(Sequential(Parallel(first, second)), scene_adds=True)
    elif which == "add pass":
        first, second = a.animate(run_time=1).shift(right), b.animate(run_time=1).shift(right)
        tree = SL.from_timeline(Sequential(Parallel(first, second)), scene_adds=True)
    elif which == "late":
        first, second = P.FadeIn(b, run_time=1), P.FadeIn(c.copy(), run_time=0)
        scene = SL.SceneList().add(a)
        tree = SL.from_timeline(Sequential(succ := P.Succession(first, second)), scene_adds=True)
    else:
        first, second = P.FadeIn(b, run_time=1), P.FadeOut(a, run_time=1)
        tree = SL.from_timeline(Sequential(succ := P.Succession(first, second)), scene_adds=True)
    names = {id(a): "a", id(b): "b", id(c): "c", id(first): "first", id(second): "second"}
    if which in ("succession", "late"):
        names[id(succ)] = "succession"
    if which == "late":
        names[id(second.mobject)] = "late"
    return scene, tree, names


def _driven(which, edits: bool):
    """`_list_world(which)` driven event by event through the seam, as the producer drives it, with or without the
    edit log: what the run leaves (V3's `_outcome`) and each event's log by name, the lists holding no log between
    events."""
    from palladion.timeline import scenelist as SL
    from palladion.timeline.tests.test_scenelist import _outcome

    scene, tree, names = _list_world(which)
    marks, logs = {}, []

    def produce():
        scene.start_run(tree, guard=True, marks=marks)
        for ev in SL._Order(tree, 60).events:
            assert scene._edits is None
            got = scene.apply_event(ev, 60, edits)
            assert scene._edits is None
            logs.append((ev.kind, None if got is None else
                         [(names.get(id(i), type(i).__name__), names.get(id(m), type(m).__name__), op, step,
                           None if at is None else (names.get(id(at[0]), type(at[0]).__name__), at[1]))
                          for i, m, op, step, at in got]))

    return _outcome(scene, names, marks, produce), logs


@pytest.mark.parametrize("which", ["replace", "matching", "parallel", "succession", "add pass", "late"])
def test_the_list_edit_log_changes_nothing_the_lists_do(which):
    """With the log as without it: the lists, every write, the marks and each write's event (or the raise) are the
    same; without it the seam returns nothing, and with it, each event's own edits, by the animation that made them and
    the step where they ran (round 5: the add pass apart from the set-ups, a play's finish apart from its clean-up; a
    Succession member's activation by the member, at its occurrence, in its group's begin and finish as at a
    hand-off)."""
    want, quiet = _driven(which, False)
    got, logs = _driven(which, True)
    assert got == want
    assert all(log is None for _, log in quiet)
    assert all(log is not None for _, log in logs)
    if which == "parallel":  # the fade-out's removal is its clean-up's, not its finish's
        assert logs == [("begin", []), ("end", [("first", "a", "remove", "clean-up", None)])], logs
    if which == "succession":  # the Succession's add pass and clean-up, its first member's activation; none at the hand-off
        assert [k for k, _ in logs] == ["begin", "frame", "end"] and logs[1][1] == [], logs
        # the add pass lists the Succession's own group (a restructure: the square it holds taken off), the fade-in's
        # activation (member 0, in the Succession's begin) its circle; the group's removal is the clean-up's
        assert logs[0][1] == [("succession", "a", "remove", "add pass", None),
                              ("succession", "Made", "add", "add pass", None),
                              ("first", "b", "add", "set-up", ("succession", 0))], logs
        assert logs[2][1] == [("succession", "Made", "remove", "clean-up", None)], logs
    if which == "add pass":  # the circle no one listed is the add pass's, before either branch's set-up
        assert logs == [("begin", [("second", "b", "add", "add pass", None)]), ("end", [])], logs
    if which == "late":  # the zero-length member's start is the play's end: the Succession's finish activates it
        assert logs[-1] == ("end", [("second", "late", "add", "set-up", ("succession", 1))]), logs


@pytest.mark.parametrize("readd", [False, True], ids=["removed", "removed and re-added"])
def test_the_list_edit_log_is_each_events_own_and_changes_no_package_byte(pld_ir, monkeypatch, readd):
    """`_removal_in_parallel` built twice with the capture on, then once off: no edit log is ever left on the lists
    between events, the producer's record holds the fade's one removal at the Parallel's end (the first build's not
    carried into the second), and the package's bytes are the same with the log as without it."""
    from palladion.timeline import scenelist as SL

    real = SL.SceneList.apply_event

    def apply_event(self, event, fps, edits=False):
        assert self._edits is None
        got = real(self, event, fps, edits)
        assert self._edits is None
        return got

    monkeypatch.setattr(SL.SceneList, "apply_event", apply_event)
    wires, records = [], []
    real_trace = CL._Trace.__init__

    def trace(self, schedule):
        real_trace(self, schedule)
        records.append(self.edits)

    monkeypatch.setattr(CL._Trace, "__init__", trace)
    for on in (True, True, False):
        monkeypatch.setattr(ledger, "_SELF_CHECK", on)
        s, _ = _removal_in_parallel(readd)
        samples = _forced_record(s)
        bake.provide(s, samples)
        with bake.forced(s):
            wires.append(s.to_wire())
    assert wires[0] == wires[1] == wires[2]
    on, off = [r for r in records if r is not None], [r for r in records if r is None]
    assert on and off
    for r in on:
        ends = [log for (_, kind), log in r.items() if kind == "end" and any(op == "remove" for _, _, op, _, _ in log)]
        assert len(ends) == 1 and [(type(i).__name__, op, step) for i, _, op, step, _ in ends[0]] == \
            [("FadeOut", "remove", "clean-up")], ends


# -- the stream's cost, cut with what it records kept (C3.BX's optimisation of M1's production cost) --------------

# per case the compile plans (a strict xfail of `GOLDEN_XFAIL` is refused before the plan phase): the stream's
# digest and its events' own fingerprint (`_stream_print`), as the stream recorded them before its cost was cut
# (277b94faa, the head the optimisation started from)
RECORDED = json.loads((Path(__file__).with_name("boundary_stream_prints.json")).read_text())


def _stream_print(trace) -> str:
    """The stream's events, field by field, in a form of the test's own (not the digest's): each object by its type
    and first appearance, each float by its bits, each call's record whole, its script event (`Record.event`, a
    count across the process's scripts) by its rank among the stream's."""
    names: dict = {}
    script = sorted({e.record.event for e in trace.events if e.record is not None and e.record.event is not None})
    rank = {n: i for i, n in enumerate(script)}

    def name(x) -> str:
        if x is None:
            return "-"
        if isinstance(x, schedule.CopyRef):
            return f"copy({name(x.play)},{name(x.member)},{x.kind},{x.path})"
        return names.setdefault(id(x), f"{type(x).__name__}#{len(names)}")

    def b(v) -> str:
        return "-" if v is None else _bits(v).hex()

    out = []
    for e in trace.events:
        r = e.record
        rec = "" if r is None else "/".join(map(str, (
            r.frame, r.at, r.phase, r.side, name(r.handle), getattr(r.fn, "__qualname__", type(r.fn).__name__),
            name(r.bound), b(r.dt), b(r.item), r.role, r.maker, r.occ, rank.get(r.event, "-"), r.serial, r.visit)))
        out.append("|".join(map(str, (e.serial, e.kind, e.frame, e.at, b(e.item), e.phase, e.side, name(e.anim), e.path,
                                       name(e.subject), e.j, b(e.alpha), b(e.dt), rec, e.visit, e.count, e.maker,
                                       name(e.source)))))
    return hashlib.sha256("\n".join(out).encode()).hexdigest()


def test_every_planned_case_has_its_recorded_stream():
    assert sorted(RECORDED) == sorted(n for n, _, _ in CASES if n not in GOLDEN_XFAIL)


@pytest.mark.parametrize("name", sorted(RECORDED), ids=[n[:70] for n in sorted(RECORDED)])
def test_the_stream_and_its_digest_are_what_they_were_before_the_cost_was_cut(traced, name):
    """Every case's stream, event by event, and its digest are byte for byte what 277b94faa recorded: the events made
    as tuples and the digest made in one pass record and hash exactly what they did."""
    trace = _trace_of(traced, name)
    assert [trace.digest(), _stream_print(trace)] == RECORDED[name]
