"""The bake's ledger against the execution (the boundary-execution page,
`docs/doperpowers/plans/2026-12-17-p1-c3-boundary-execution.md`, section 3.5).

**Its stop rule.** An auditor built from the same process's records can always meet one more
constructed fault, so the ledger is not what guards against a wrong frame: that guard is end to
end, M3's finished-package verification and the section 5 differential against CE, both gates
before anything serves. The ledger stops the faults catalogued below, each pinned by its test
in `animation/tests/test_boundary_stream.py`, and a review of M1 stops at this list.

**What it matches.** The stream the producer executed (`calls._Trace.events`), in order, to the
receipts the bake's loop writes at each call's actual dispatch and return, through to what each
write became. Under `Scene(frame_clock="manim")` every call the producer records gets one
receipt: **dispatched** when the loop hands it to the builder (one builder call per visit,
`calls.VISIT`; a direct invocation is a visit of its own), then, as the builder runs each step
(`bake.Builder.step_hook`), what the step actually invoked; or **at the line**, when the
script's line made it before the timeline (`updaters._call_now`), each consuming one call the
line recorded making. Each field is the record of the operation that made it, compared with the
stream and never taken from it: the invocation as the builder made it, the reads as the serving
path served them (its own log, by the builder's own ordinal of the step, `bake._Working.served_by`),
the writes as the journal's operations wrote them (`bake.Builder.step_changes`, `step_final`), the
store as the loop committed it. Each write is then **emitted** (the frame's last write of its key, equal bit for
bit to the frame's value) or **superseded** by the later receipt of that frame that writes it
again. Each served read carries its bindings (`Bindings`): the version of each input the
execution holds where the call runs, beside the one the served frame shows (the last executed
write before that frame's picture, `Bindings.cut`), each producer the compile's own record of
the clip's writer; where no record names one, the version is unmapped. The playback compile
checks that it executes what the recording executed (`calls._Trace.digest` against
`bake.Samples.stream`, in `bake._begin`).

**When it runs.** The stream and its digest run in every build; the per-step capture only under
`self_check()` (a consumer of the bindings, none in M1, or PALLADION_SELF_CHECK=1; the test suite
turns it on), so the faults below stop publication only there
(`test_a_fault_stops_publication_only_under_the_switch`).

**The faults it stops** (each one line: the fault, then the test that pins it):

- an event of the stream dropped, duplicated or reordered: `test_a_faulty_stream_publishes_nothing`
- a stream cut at its tail, unsealed: `test_a_stream_cut_at_its_tail_publishes_nothing`
- a receipt dropped, duplicated or reordered: `test_a_faulty_receipt_publishes_nothing`
- a receipt whose place (here its `dt`) is not its call's: `test_a_faulty_receipt_publishes_nothing[dt]`
- a receipt of no kind the ledger knows: `test_a_receipt_of_an_unknown_kind_publishes_nothing`
- receipts at the line out of the stream's order: `test_the_receipts_of_calls_at_the_line_take_the_streams_order`
- a step that ran another updater than its call's: `test_a_call_run_with_another_updater_than_its_event_publishes_nothing`
- a step invoked with another `dt` than its event's: `test_a_step_invoked_with_another_dt_than_its_event_publishes_nothing`
- a dispatched call whose step never ran: `test_a_step_the_builder_skips_publishes_nothing`
- one visit run as two builder calls: `test_a_visit_split_over_two_builder_calls_publishes_nothing`
- a frame's call receipted at the line, which the line never made: `test_a_frame_call_receipted_at_the_line_publishes_nothing`
- a call the line made, made again by the loop: `test_a_call_the_line_completed_made_again_by_the_loop_publishes_nothing`
- a return that is not the journal's record (a key dropped, a value changed): `test_a_return_that_is_not_the_journals_record_publishes_nothing`
- a write taken as another step's than the one whose journal made it: `test_each_write_is_the_step_whose_journal_made_it`
- a store that does not hold the write recorded, which a later read is bound to: `test_a_store_that_does_not_hold_the_recorded_write_publishes_nothing`
- a write changed on its way to the store and the samples: `test_a_changed_write_publishes_nothing`
- a sample no receipt settled: `test_a_sample_no_receipt_settled_publishes_nothing`
- a served read and its binding kept off their receipt: `test_a_served_read_and_its_binding_left_off_a_receipt_publish_nothing`
- a served read in a step whose receipt was never installed: `test_a_served_read_in_a_step_whose_receipt_was_never_installed_publishes_nothing`
- a binding kept off its receipt, unmapped or not: `test_an_unmapped_binding_left_off_its_receipt_is_recorded_and_the_receipt_refused`
- a binding or substitution inferred where a record is missing: `test_a_group_members_clip_with_no_writer_record_is_unmapped_not_its_sole_member`
- a wrong producer binding of equal value (the differential): `test_an_equal_valued_wrong_version_is_caught_by_the_releases_producer`
- a stream digest that drifts before playback: `test_a_stream_that_drifts_before_playback_publishes_nothing`
- an updater moved to another object before playback: `test_an_updater_moved_to_another_object_before_playback_publishes_nothing`
- two lambdas swapped before playback: `test_two_lambdas_swapped_before_playback_publish_nothing`
- two instances of one factory swapped before playback: `test_two_instances_of_one_factory_swapped_before_playback_publish_nothing`
- samples without a digest played on Manim's clock: `test_samples_without_a_stream_digest_publish_nothing_on_manims_clock`
- samples recorded on one clock played on the other: `test_a_recording_on_one_clock_given_to_the_other_publishes_nothing`

Every mismatch is a defect of the producer or the loop, never an author's: it names the event and
what is missing.

**Unmapped bindings.** A served read through a version no executed event is known to write is
recorded with its cause and counted (`Receipts.unmapped`), never refused: M1 serves nothing
through a binding, and the differential asserts which known cases map
(`test_an_unmapped_binding_on_a_served_read_is_recorded_with_its_cause_and_publishes`). **M3's
gate:** a consumer that serves through a binding refuses an unmapped one, so M3 needs the bindings
to cover everything it serves; the rows known open are a presence on a generated tracker (`visible`
an expression of a tracker's value) and an edit of `foreground_mobjects` alone, which the scene
list's edit log does not record.

**A limit.** `COPY` events are recorded for classes with a `live_copies` row; other classes' copies
are P2's, by CE rows."""

from __future__ import annotations

import bisect
import math
import os
import struct
from dataclasses import dataclass, field

# -- the switch: whether the per-step capture runs ------------------------------------------------------------

_SELF_CHECK: bool | None = None  # a test's setting (`set_self_check`); None: the environment's


def self_check() -> bool:
    """Whether a bake on Manim's clock captures each step for the ledger (the step hook, the
    receipts, each step's fresh read memo, the journal's operation log, the bindings, the serving
    path's log, `Receipts.check`, `reconcile`, `committed`): where a consumer of the bindings is
    active (none in M1), or under `PALLADION_SELF_CHECK=1`, read as the engine reads it
    (`palladion/ir/self_check.h`), or as a test set it (`set_self_check`). The stream and its
    digest, which guard a wrong frame, run in every build."""
    if _SELF_CHECK is not None:
        return _SELF_CHECK
    return os.environ.get("PALLADION_SELF_CHECK") == "1"


def set_self_check(on: bool | None) -> None:
    """The switch as a test sets it, either way (None: the environment's again), for this
    process only: the engine's own self-check (`PALLADION_SELF_CHECK` in a child) is not changed."""
    global _SELF_CHECK
    _SELF_CHECK = on

DISPATCHED = "dispatched"
LINE = "line"


@dataclass
class Receipt:
    """One call's receipt (the module's docstring): `serial`, its event in the stream; `kind`,
    `DISPATCHED` or `LINE`; `frame`, `phase`, `side`, `bound` (the handle or `CopyRef`), `key`
    (its run's entry), `dt`, `visit` (its visit's serial); `entries`, its run's (`Run.entries`);
    `ran`, the updater object the builder's step for it invoked (None: no step ran for it),
    `ran_on`, `ran_frame` and `ran_dt` the handle, frame and `dt` (None: none passed) it invoked
    it with, `ran_in` the builder call (one visit's) the step ran in, `ran_step` the builder's
    ordinal of the step (`bake.Builder.steps_made`, which the serving path logs by);
    `returned`, whether that step returned (a call at the line: made there); `reads`, the
    values served to its step (`bake.Served`), `bindings`, each served read's (`Bound`), and
    `writes`, what its step changed (`(id(node), prop) -> (node, components)`: the value the
    visit wrote where its step changed the key last, else what its step gave, which a later
    step's write supersedes); `disposition`, each write's."""

    serial: int
    kind: str
    frame: int
    phase: str | None
    side: str | None
    bound: object
    key: object
    dt: float | None
    visit: int | None
    returned: bool = False
    entries: tuple = ()
    ran: object = None
    ran_on: object = None
    ran_frame: int | None = None
    ran_dt: float | None = None
    ran_in: int | None = None
    ran_step: int | None = None
    reads: list = field(default_factory=list)
    bindings: list = field(default_factory=list)  # its step's served reads' bindings (`Bound`)
    writes: dict = field(default_factory=dict)
    disposition: dict = field(default_factory=dict)  # (id(node), prop) -> "emitted" or ("superseded", serial)


def _bits(x) -> bytes:
    return struct.pack("<d", float(x))


class LedgerMismatch(RuntimeError):
    """The stream and the receipts disagree: a defect of the producer or the loop (internal); or
    a served read through a version no executed event is known to write, which is not served."""


class Receipts:
    """The receipts of one recording loop (`bake._Loop`), in the order they were written."""

    def __init__(self, trace=None):
        self.out: list = []
        # (`Bound`, its unmapped layers' causes) of each served read through a version no executed event is known to
        # write, recorded by `check`: counted, never refused in M1 (the module's "M3's gate")
        self.unmapped: list = []
        # the stream's calls by serial (`calls._Trace.records`): what each step's invocation is compared with
        self._records = {rec.serial: rec for rec in trace.records} if trace is not None else {}
        self._open: list = []  # the receipts of the visit dispatched and not returned yet
        self._ran = 0  # how many of them a step has started for
        self._returned: list = []  # the receipts of the visit returned last, until its writes are committed
        self._extra: list = []  # (frame, updater) of each step no dispatched call held
        # the receipts of calls made at the script's line, written as the loop comes to them (those no
        # run holds before it starts): each joins `out` in the stream's order, before the first dispatch
        # of a later call (`_flush`), the rest at `check`
        self._pending: list = []
        self._completed: list = []  # (event, receiver, updater) of each call the script's line made

    def completed_at_line(self, made) -> None:
        """The calls the script's line made, as the line recorded them when it made each
        (`updaters.made_at_the_line`: its event, the handle, the updater object): each receipt at
        the line consumes one (`check`)."""
        self._completed = list(made)

    @staticmethod
    def _receipt(kind: str, call, frame: int) -> Receipt:
        return Receipt(call.serial if call.serial is not None else -1, kind, frame, call.phase, call.side, call.bound,
                       call.key, call.dt, call.visit)

    def line(self, call, frame: int) -> None:
        """A call the script's line made (the loop passes over it, `bake._Loop._due`)."""
        r = self._receipt(LINE, call, frame)
        r.returned = True
        self._pending.append(r)

    def line_record(self, rec) -> None:
        """A call no run holds that the script's line made (`calls._Trace.uncovered`, passed over
        by `bake._refuse_unkeyed`)."""
        self._pending.append(Receipt(rec.serial, LINE, rec.frame, rec.phase, rec.side, rec.bound, None, rec.dt,
                                     rec.visit, True))

    def _flush(self, before=None) -> None:
        """The pending receipts of calls at the line with a serial below `before` (all where None)
        into `out`, in the stream's order."""
        due = sorted((r for r in self._pending if before is None or r.serial < before), key=lambda r: r.serial)
        if due:
            self._pending = [r for r in self._pending if not (before is None or r.serial < before)]
            self.out.extend(due)

    def dispatch(self, group, frame: int, entries=()) -> None:
        """A visit's calls handed to the builder, in order (`entries`: their run's)."""
        if self._open:
            raise LedgerMismatch(f"internal: the bake dispatched the call of event {group[0].serial} at frame {frame} "
                                 f"before the visit of event {self._open[0].serial} returned")
        self._open = [self._receipt(DISPATCHED, c, frame) for c in group]
        self._flush(self._open[0].serial)
        self.out.extend(self._open)
        for r in self._open:
            r.entries = tuple(entries)
        self._ran = 0

    def step(self, fn, handle=None, frame=None, dt=None, within=None, ordinal=None):
        """The builder starts its next step, which invokes `fn` (the updater object itself) on
        `handle` at `frame` with `dt` (None: no `dt` passed) inside its call `within` (the
        builder's count of its calls), its `ordinal`-th step: the visit's next dispatched call's
        receipt, which records the invocation; None past the visit's last (a step no dispatched
        call holds: `check`'s mismatch)."""
        if self._ran >= len(self._open):
            self._extra.append((self._open[0].frame if self._open else None, fn))
            return None
        r = self._open[self._ran]
        self._ran += 1
        r.ran, r.ran_on, r.ran_frame, r.ran_dt, r.ran_in, r.ran_step = fn, handle, frame, dt, within, ordinal
        return r

    def step_returned(self) -> None:
        """The step started last returned."""
        if 0 < self._ran <= len(self._open):
            self._open[self._ran - 1].returned = True

    def returned(self, writes: dict, changes=None, final=None) -> None:
        """The builder's return from the visit dispatched last, with what it wrote (`(id(node), prop)
        -> (node, components)`), what each step run wrote (`changes`: per step, `(id(node), prop)
        -> what it then gave`, from its journal's operations, `bake.Builder.step_changes`) and the
        journal's own record of the call's result (`final`: `(id(node), prop) -> (node, what it
        gave)`, `bake.Builder.step_final`, every change the lowering makes: none is elided). The
        return must be that record, both ways: its keys, each key's node, each component bit for
        bit. A written value is then the receipt's of the last step whose journal wrote it,
        settled against the frame's value; each earlier step that wrote the key carries what it
        gave, superseded by the next step's write (`_settle`); a value no step's journal wrote is
        refused. Each step's reads and their bindings are already on its receipt
        (`bake._Loop._in_step`)."""
        if not self._open:
            raise LedgerMismatch("internal: the bake's builder returned from a visit it was not dispatched")
        ran = self._open[:self._ran]
        self._open = []
        self._returned = ran
        for r in ran:  # before its effects are taken: each step's invocation is its stream call's
            rec = self._records.get(r.serial)
            if rec is not None:
                _invocation(r, rec)
        if not ran:  # no step ran for the visit (`check`: never ran)
            return
        if changes is None or len(changes) != len(ran):
            n = 0 if changes is None else len(changes)
            raise LedgerMismatch(f"internal: the builder returned the writes of {n} steps for the visit of event "
                                 f"{ran[0].serial} at frame {ran[0].frame}, which ran {len(ran)}")
        _returned_is_journal(ran[0], writes, final)
        for key, (node, value) in writes.items():
            who = [i for i, ch in enumerate(changes) if key in ch]
            if not who:
                raise LedgerMismatch(f"internal: the visit of event {ran[0].serial} at frame {ran[0].frame} wrote "
                                     f"{key[1]} of {node!r}, which no step's journal wrote")
            for i in who[:-1]:
                ran[i].writes[key] = (node, changes[i][key])
            ran[who[-1]].writes[key] = (node, value)

    def committed(self, store: dict) -> None:
        """The loop committed the visit returned last to its working values (`store`: `(id(node),
        prop) -> components`, `bake._Working.values`), before any later visit reads them: each key
        the visit wrote holds, bit for bit, the write its last writing step recorded, the value a
        later read is bound to."""
        last: dict = {}
        for r in self._returned:
            for key, (node, value) in r.writes.items():
                last[key] = (r, node, value)
        self._returned = []
        for key, (r, node, value) in last.items():
            got = store.get(key)
            if got is None or len(got) != len(value) or any(_bits(a) != _bits(b)
                                                            for a, b in zip(got, value, strict=False)):
                raise LedgerMismatch(f"internal: after the visit of event {r.serial} at frame {r.frame}, the working "
                                     f"values hold {key[1]} of {node!r} as {got!r}, and the write the call of event "
                                     f"{r.serial} recorded is {tuple(value)!r}: a later read would not read the write "
                                     "it is bound to")

    def check(self, trace, history: dict, served=None, bound=None) -> None:
        """Matches the receipts to the stream (the module's docstring), and to the serving path's own
        log of what it served (`served`: the builder's step ordinal -> [`bake.Served`],
        `bake._Working.served_by`) and bound (`bound`: step ordinal -> [`Bound`], `bake._Working.bound`),
        each step's receipt by its `ran_step`; raises `LedgerMismatch`."""
        self._flush()
        events, records = trace.events, trace.records
        for r in self.out:
            if r.kind not in (DISPATCHED, LINE):
                raise LedgerMismatch(f"internal: the receipt of event {r.serial} at frame {r.frame} is of no kind the "
                                     f"ledger knows ({r.kind!r})")
        for i, e in enumerate(events):
            if e.serial != i:
                raise LedgerMismatch(f"internal: the stream's event {i} ({e.kind} at frame {e.frame}) carries serial "
                                     f"{e.serial}: an event is missing, repeated or out of order")
        ends = sum(e.kind == "end" for e in events)
        if not events or events[-1].kind != "end" or ends != 1:
            last = f"{events[-1].kind} at frame {events[-1].frame}" if events else "none"
            raise LedgerMismatch(f"internal: the stream is not sealed: its last event is {last}, and it holds {ends} "
                                 "end events (one, last): events are missing at its tail or follow its end")
        calls = [e for e in events if e.kind == "call"]
        if len(calls) != len(records) or any(e.record is not r or r.serial != e.serial
                                             for e, r in zip(calls, records, strict=False)):
            raise LedgerMismatch("internal: the producer's calls are not the stream's call events, in its order")
        by_serial: dict = {}
        for r in self.out:
            if r.serial in by_serial:
                raise LedgerMismatch(f"internal: the call of event {r.serial} at frame {r.frame} has two receipts "
                                     f"({by_serial[r.serial].kind} and {r.kind})")
            by_serial[r.serial] = r
        known = {rec.serial for rec in records}
        for s, r in by_serial.items():
            if s not in known:
                raise LedgerMismatch(f"internal: the bake wrote a receipt for event {s} at frame {r.frame}, which is "
                                     "no call of the stream")
        for rec in records:
            r = by_serial.get(rec.serial)
            if r is None:
                raise LedgerMismatch(f"internal: the call of event {rec.serial} ({_name(rec.fn)} at frame "
                                     f"{rec.frame}, {rec.phase}) has no receipt: the bake neither made it nor found it "
                                     "made at the script's line")
            if r.frame != rec.frame:
                raise LedgerMismatch(f"internal: the call of event {rec.serial} falls at frame {rec.frame}, and its "
                                     f"receipt at frame {r.frame}")
            if (r.phase, r.side) != (rec.phase, rec.side) or not _same_receiver(r.bound, rec.bound) or \
                    (r.dt is None) != (rec.dt is None) or (r.dt is not None and _bits(r.dt) != _bits(rec.dt)) or \
                    r.visit != rec.visit:
                raise LedgerMismatch(f"internal: the call of event {rec.serial} at frame {rec.frame} is "
                                     f"{_place(rec.phase, rec.side, rec.bound, rec.dt, rec.visit)} in the stream, and "
                                     f"its receipt's is {_place(r.phase, r.side, r.bound, r.dt, r.visit)}")
            if r.kind == DISPATCHED:
                if r.ran is None:
                    raise LedgerMismatch(f"internal: the call of event {rec.serial} at frame {rec.frame} was dispatched "
                                         "and never ran: the builder ran no step for it")
                if not r.returned:
                    raise LedgerMismatch(f"internal: the call of event {rec.serial} at frame {rec.frame} ran and never "
                                         "returned")
                _invocation(r, rec)
                keys = [k for k, f, _ in r.entries if f is rec.fn]
                if rec.occ >= len(keys) or keys[rec.occ] != r.key:
                    raise LedgerMismatch(f"internal: the call of event {rec.serial} at frame {rec.frame} is attachment "
                                         f"{rec.occ} of {_name(rec.fn)} among its run's entries, and its receipt names "
                                         f"its run's entry {r.key!r}")
        visits, calls = {}, {}  # the stream's visit -> the builder call its steps ran in, and back
        for r in self.out:
            if r.kind != DISPATCHED or r.ran_in is None:
                continue
            rec = self._records.get(r.serial)
            v = rec.visit if rec is not None else r.visit
            if visits.setdefault(v, r.ran_in) != r.ran_in or calls.setdefault(r.ran_in, v) != v:
                raise LedgerMismatch(f"internal: the step for the call of event {r.serial} at frame {r.frame} ran in "
                                     f"the builder's call {r.ran_in}, and the stream's visit {v} is one "
                                     "`Mobject.update`: its calls run in one builder call, and no other visit's do")
        completed = list(self._completed)
        for r in self.out:
            if r.kind != LINE:
                continue
            rec = next(x for x in records if x.serial == r.serial)
            j = next((j for j, (n, h, f) in enumerate(completed) if n == rec.event and h is rec.bound and f is rec.fn),
                     None)
            if j is None:
                raise LedgerMismatch(f"internal: the call of event {rec.serial} at frame {rec.frame} ({_name(rec.fn)} "
                                     f"on {rec.bound!r}, script event {rec.event}) has a receipt at the script's line, "
                                     "and no call made at the script's line completed it")
            del completed[j]
        if completed:  # each call the line made, consumed by one receipt at the line
            n, h, f = completed[0]
            raise LedgerMismatch(f"internal: the script's line made {_name(f)} on {h!r} (script event {n}), and no "
                                 "receipt at the line consumed it: the loop made the call again, or never receipted it")
        logged = [b for bs in bound.values() for b in bs] if bound is not None else \
            [b for r in self.out for b in r.bindings]
        # a read through a version no executed event names: recorded and counted, with its cause (M1 serves nothing
        # through a binding; M3's consumer refuses one, the module's "M3's gate")
        self.unmapped = [(b, b.causes) for b in logged if b.unmapped]
        if served is not None:
            _reads_receipted(self.out, served, bound or {})
        if self._extra:
            frame, fn = self._extra[0]
            raise LedgerMismatch(f"internal: the builder ran a step of {_name(fn)} at frame {frame} that no dispatched "
                                 "call holds")
        last = None
        for r in self.out:  # every receipt, a call's at the line among them
            if last is not None and r.serial < last.serial:
                raise LedgerMismatch(f"internal: the bake receipted the call of event {r.serial} at frame {r.frame} "
                                     f"({r.kind}) after the call of event {last.serial} ({last.kind}), out of the "
                                     "stream's order")
            last = r
        self._settle(history)

    def reconcile(self, tracks, index: dict, fills=None) -> None:
        """The samples against the writes `check` settled: each write emitted at a frame is in its
        key's track at that frame, and each track's value at each frame is the latest write emitted
        at or before it, bit for bit (signed zeros as the samples hold them, `bake._canon`); before
        the key's first write, the value it holds there (`fills`: `(id(node), prop) -> {frame:
        value}`, `bake._Loop._first_write`'s, read where the window opens before the first call),
        which no call writes; raises `LedgerMismatch`, so nothing is published. `index`: `id(node)`
        -> the node's index among the scene's nodes (`bake.Track.node`). The finished package's
        values are `verify`'s and M3's."""
        emitted: dict = {}  # (node index, prop) -> [(frame, value, serial)] of the emitted writes, in frame order
        for r in self.out:
            for key, how in r.disposition.items():
                if how == "emitted":
                    emitted.setdefault((index.get(key[0]), key[1]), []).append((r.frame, r.writes[key][1], r.serial))
        for ws in emitted.values():
            ws.sort(key=lambda w: w[0])
        before = {(index.get(key[0]), key[1]): got for key, got in (fills or {}).items()}
        sampled = set()
        for t in tracks:
            ws = emitted.get((t.node, t.prop), [])
            frames = [w[0] for w in ws]
            f0, f1 = t.frames
            for k in range(f0, f1 + 1):
                i = bisect.bisect_right(frames, k) - 1
                v = t.values[k - f0]
                held = before.get((t.node, t.prop), {}).get(k) if i < 0 else None
                if i >= 0 and _same(v, ws[i][1]) or held is not None and _same(v, held):
                    if i >= 0 and frames[i] == k:
                        sampled.add((t.node, t.prop, k))
                    continue
                latest = (f"event {ws[i][2]}'s {tuple(ws[i][1])!r} at frame {ws[i][0]}" if i >= 0 else
                          f"none, and the value before its first write is {held!r}")
                raise LedgerMismatch(f"internal: the samples hold {t.prop} of node {t.node} at frame {k} as "
                                     f"{tuple(v)!r}, a value no receipt settled (the latest write emitted at or "
                                     f"before it: {latest}): nothing is published")
        for (n, prop), ws in emitted.items():
            for f, _, serial in ws:
                if (n, prop, f) not in sampled:
                    raise LedgerMismatch(f"internal: the call of event {serial} wrote {prop} of node {n} at frame {f}, "
                                         "the frame's emitted value, which no sample holds there: nothing is published")

    def _settle(self, history: dict) -> None:
        """Each write's disposition (the module's docstring)."""
        later: dict = {}  # (frame, key) -> the serial of the receipt that writes it next, as the walk goes back
        for r in reversed(self.out):
            for key, (_, value) in r.writes.items():
                nxt = later.get((r.frame, key))
                if nxt is not None:
                    r.disposition[key] = ("superseded", nxt)
                else:
                    got = history.get(key, {}).get(r.frame)
                    if got is None or len(got) != len(value) or any(_bits(a) != _bits(b)
                                                                    for a, b in zip(got, value, strict=True)):
                        raise LedgerMismatch(f"internal: the call of event {r.serial} wrote {key[1]} at frame "
                                             f"{r.frame} as {tuple(value)!r}, the last write of that frame, and the "
                                             f"frame's value is {got!r}: a write no sample accounts for")
                    r.disposition[key] = "emitted"
                later[(r.frame, key)] = r.serial


def _reads_receipted(out: list, served: dict, bound: dict) -> None:
    """Refuses a receipt whose reads or bindings are not what the serving path logged serving its
    step (`Receipts.check`: both logs keyed by the builder's ordinal of the step, which the receipt
    records as `ran_step`, apart from what the loop installed for the step), and a step served
    that no receipt holds."""
    by = {r.ran_step: r for r in out if r.ran_step is not None}
    for s in sorted(set(served) | set(bound)):
        r = by.get(s)
        reads, binds = served.get(s, []), bound.get(s, [])
        if r is None:
            raise LedgerMismatch(f"internal: the serving path served the builder's step {s} {len(reads)} reads and "
                                 f"{len(binds)} bindings, and no receipt holds that step: nothing is published")
        if sorted(map(id, r.reads)) != sorted(map(id, reads)) or sorted(map(id, r.bindings)) != sorted(map(id, binds)):
            raise LedgerMismatch(f"internal: the serving path served the call of event {r.serial} at frame {r.frame} "
                                 f"{len(reads)} reads and {len(binds)} bindings, and its receipt holds {len(r.reads)} "
                                 f"and {len(r.bindings)}, not the same: nothing is published")
    for r in out:
        if (r.reads or r.bindings) and r.ran_step not in served and r.ran_step not in bound:
            raise LedgerMismatch(f"internal: the receipt of the call of event {r.serial} at frame {r.frame} holds "
                                 f"reads the serving path never served it: nothing is published")


def _returned_is_journal(r: Receipt, writes: dict, final) -> None:
    """Refuses a visit's return (`writes`) that is not its journal's record of the call (`final`,
    `Receipts.returned`): another key set, another node for a key, or a component whose bits
    differ."""
    where = f"the visit of event {r.serial} at frame {r.frame}"
    if final is None:
        raise LedgerMismatch(f"internal: {where} returned with no record of its journal's result")
    for key in sorted(set(writes) ^ set(final), key=lambda k: (k[1], k[0])):
        node = (writes.get(key) or final.get(key))[0]
        said = "returned" if key in writes else "did not return"
        raise LedgerMismatch(f"internal: {where} {said} {key[1]} of {node!r}, which its journal's operations "
                             f"{'did not write' if key in writes else 'wrote'}: nothing is published")
    for key, (node, value) in writes.items():
        jn, sig = final[key]
        same = len(sig) == len(value) and all(isinstance(x, float) and _bits(x) == _bits(y)
                                              for x, y in zip(sig, value, strict=False))
        if jn is not node or not same:
            raise LedgerMismatch(f"internal: {where} returned {key[1]} of {node!r} as {tuple(value)!r}, and its "
                                 f"journal's operations gave {tuple(sig)!r} of {jn!r}: nothing is published")


def _invocation(r: Receipt, rec) -> None:
    """Refuses a step whose invocation (`Receipt.ran`, `ran_on`, `ran_frame`, `ran_dt`, as the
    builder made it) is not the stream's call `rec`: its updater object, its receiver, its frame,
    its `dt` or its absence, bit for bit."""
    same_dt = (r.ran_dt is None) == (rec.dt is None) and (rec.dt is None or _bits(r.ran_dt) == _bits(rec.dt))
    if r.ran is rec.fn and r.ran_on is rec.bound and r.ran_frame == rec.frame and same_dt:
        return

    def what(fn, on, frame, dt):
        return f"{_name(fn)} on {on!r} at frame {frame} with {'no dt' if dt is None else 'dt ' + _bits(dt).hex()}"

    raise LedgerMismatch(f"internal: the step for the call of event {rec.serial} invoked "
                         f"{what(r.ran, r.ran_on, r.ran_frame, r.ran_dt)}, and the stream's call runs "
                         f"{what(rec.fn, rec.bound, rec.frame, rec.dt)}: its effects are not taken")


def _same(a, b) -> bool:
    """Two values equal bit for bit, a signed zero as either zero (the samples hold +0.0)."""
    return len(a) == len(b) and all(_bits(0.0 if x == 0 else x) == _bits(0.0 if y == 0 else y)
                                    for x, y in zip(a, b, strict=True))


def _same_receiver(a, b) -> bool:
    """The same receiver: one handle, or equal copy references (`schedule.CopyRef`)."""
    return a is b or (type(a) is type(b) and type(a).__name__ == "CopyRef" and a == b)


def _place(phase, side, bound, dt, visit) -> str:
    return (f"{phase}, side {side}, on {bound!r}, dt {'none' if dt is None else _bits(dt).hex()}, visit {visit}")


def _name(fn) -> str:
    return getattr(fn, "__qualname__", None) or getattr(fn, "__name__", None) or type(fn).__name__



# -- the bindings: the producer's version each input holds where a read runs (section 3.3) -------------------
#
# The executor installs each input's binding at its birth (its base) and replaces it only when it
# executes a write: a leaf's begin, each interpolate, its finish, a clean-up, a body item, a set-up.
# A read takes the binding current where it runs, from the executed stream, never from phase, rate,
# presumed order or agreement of numbers. Until the query of section 3.3 serves reads (M3), the bake
# records each served read's bindings beside what it served (`bake._Working.bound`); a read whose
# bindings are not what the served frame shows is a finding for C3, never served differently here.

BASE = "base"  # no executed write of the layer: the base (the absolute layer) or nothing (an additive clip)
LEAF = "leaf"  # a leaf's begin or interpolate executed: its state at the progress it last executed
END = "end"  # a leaf's finish executed
ZERO = "zero"  # a write of no length executed (a body item, a clean-up, a set-up's add)
UNMAPPED = "unmapped"  # a clip no event of the stream is known to execute (a merged write, one not placed)


@dataclass(frozen=True)
class Binding:
    """One layer's executed version: `kind`; `clip`, the clip whose write it is (None for `BASE`);
    for an executed write, `item` (the SDK item, the stream's `Event.anim`), `play` and `path` (its
    play's release item number and its place there), `alpha` (a leaf's progress: 0 at its begin,
    each interpolate's, 1 at its finish), `frame`, `serial` and `event` (the producing event's); for
    an unmapped one, `cause`, why no executed event is known to write it."""

    kind: str
    clip: object = None
    item: object = None
    play: float | None = None
    path: tuple = ()
    alpha: float | None = None
    frame: int | None = None
    serial: int = -1
    event: str | None = None
    cause: str | None = None

    def value(self):
        """What names the value it holds: once begun a leaf's state is a function of the progress it
        executes (its copies are fixed at its begin), so a begin and an interpolate at one progress
        hold one value; a finish holds its own (a play's finish can reapply what it animates,
        `_MethodAnimation.finish`); None (agreeing with nothing) where unmapped."""
        if self.kind == BASE:
            return (BASE,)
        if self.kind == LEAF:
            return (LEAF, id(self.item), _bits(self.alpha))
        if self.kind == END:
            return (END, id(self.item))
        if self.kind == ZERO:
            return (ZERO, id(getattr(self.clip, "_clip", self.clip)))
        return None

    def text(self) -> str:
        if self.kind == BASE:
            return "its base"
        if self.kind == UNMAPPED:
            return f"{_clip_name(self.clip)}, which no executed event is known to write ({self.cause})"
        at = f" (event {self.serial}, frame {self.frame})" if self.serial >= 0 else ""
        if self.kind == LEAF:
            return f"{_clip_name(self.clip)} at progress {self.alpha!r}{at}"
        return f"{'the finish of' if self.kind == END else 'the write of'} {_clip_name(self.clip)}{at}"


@dataclass(frozen=True)
class TrackBinding:
    """One track's bindings: `absolute`, its absolute layer's, and `added`, `(clip, Binding)` for each
    additive clip that writes it (each composes onto the absolute value)."""

    absolute: Binding
    added: tuple = ()

    def value(self):
        parts = (self.absolute.value(), *(b.value() for _, b in self.added))
        return None if any(p is None for p in parts) else parts

    def text(self) -> str:
        return self.absolute.text() + "".join(f" plus {b.text()}" for _, b in self.added)


def _clip_name(c) -> str:
    prop = getattr(getattr(c, "prop", None), "name", None)
    return f"the {getattr(c, 'kind', 'clip')} clip of {prop}" if prop else "a clip"


class Bindings:
    """The executed versions of one stream (`calls._Trace`: its events and the places of what its
    plays built). `item_of(clip)` names the timeline item whose write a clip is (`bake`'s: for a
    clip over a group's interval, the member the compile recorded writing it), None where none is
    known or the build merged several writes into it. `puts_on(clip)` says whether a presence write
    puts its node on, as the compile recorded the write (`bake._Compiled.puts_on`), None where it
    is not known: never read off the clip's value, which holds 0 both ways for a node authored
    invisible. `presence(clip)` says whether a clip is a presence write (`bake._is_presence`): one
    is bound only by the record of the edit that makes it (`_zero_event`), never by its place."""

    def __init__(self, trace, item_of, puts_on=None, presence=None):
        from . import calls as C

        self.item_of = item_of
        self.puts_on = puts_on if puts_on is not None else (lambda clip: None)
        self.presence = presence if presence is not None else (lambda clip: self.puts_on(clip) is not None)
        self.places = getattr(trace, "places", {})
        # (id(a play's item), "begin", "frame" or "end") -> its animations' edits of the scene's list (`calls._Loop.edits`)
        self.edits = getattr(trace, "edits", None) or {}
        self.leaf: dict = {}  # id(leaf item) -> its BEGIN, INTERPOLATE and FINISH events, in order
        self._serials: dict = {}  # id(leaf item) -> those events' serials, in order (`version`'s bisection)
        self.body: dict = {}  # id(item) -> its BODY event
        self.top: dict = {}  # (play, path) -> {kind: event} of SETUP and CLEANUP
        self.add_pass: dict = {}  # play -> its ADD_PASS event (its `anim` the play's item)
        self._draws: list = []  # (frame, serial, count) of each DRAW, in order (`cut`)
        self._end = None  # the END event's serial: the scene's last instant, past every draw
        self._producers: dict = {}
        for e in trace.events:
            if e.kind == C.DRAW:
                self._draws.append((e.frame, e.serial, e.count))
            elif e.kind == C.END:
                self._end = e.serial
            if e.anim is None:
                continue
            if e.kind in (C.BEGIN, C.INTERPOLATE, C.FINISH):
                self.leaf.setdefault(id(e.anim), []).append(e)
                self._serials.setdefault(id(e.anim), []).append(e.serial)
            elif e.kind == C.BODY:
                self.body.setdefault(id(e.anim), e)
            elif e.kind in (C.SETUP, C.CLEANUP):
                self.top.setdefault((e.item, e.path), {}).setdefault(e.kind, e)
            elif e.kind == C.ADD_PASS:
                self.add_pass.setdefault(e.item, e)

    def _place(self, item):
        from palladion.timeline.animation import played

        return self.places.get(id(item)) or (self.places.get(id(played(item))) if item is not None else None)

    def producer(self, clip, node, zero: bool = False):
        """The item whose executed events write `clip` (of `node`): for a clip of length the leaf
        the item is, as its play built it, None where the item is a group (which member's events
        write it is not recorded, and no member is chosen in its place); for a write of no length
        (`zero`) the item itself, whose own events make it (`_zero_event`); None where no item is
        known."""
        key = (id(clip), id(node), zero)
        if key in self._producers:
            return self._producers[key]
        item = self.item_of(clip)
        got = None
        if item is not None:
            place = self._place(item)
            if place is None or zero:
                got = item
            elif len(place[2]) == 1 and place[2][0] is place[3]:  # a leaf: its place holds itself alone
                got = place[2][0]
        self._producers[key] = got
        return got

    def _zero_event(self, item, origin: str, node=None, on=None, presence: bool = False) -> tuple:
        """The event that executes a write of no length of `item` (of `node`) at `origin` (`bake`'s
        `CLEANUP`, `BODY`, `BEGIN`), the item it is, and, where none is known, why: `(event, item,
        cause)`. At the body, its body item's `BODY`. A presence write (`presence`, putting its node
        on where `on`) is bound only by the producer's record of the list's edits: the one recorded
        edit of its node's own object, in its direction, at that edge (`_edit`), and the event the
        producer records executing that edit's step (`_step_event`); on a play's own item that
        stands for its branches (a `Parallel`'s edge), the item is the branch whose step it is.
        Where the record names none (an object put on only through a listed group's family, a
        direction not recorded, several edits, a group's finish), none: never another event of the
        write's place. Any other write of no length: its top-level animation's clean-up, or its
        set-up (its own, else its top-level animation's)."""
        if origin == "body":
            from palladion.timeline.animation import played

            e = self.body.get(id(item)) or self.body.get(id(played(item)))
            return e, item, None if e is not None else "its body item executes no event"
        place = self._place(item)
        if place is None:
            return None, item, "its item has no place in a play of the stream"
        play, path = place[0], place[1]
        if presence:
            if on is None:
                return None, item, "a presence write whose direction the compile did not record"
            made = self._edit(play, origin, node, on, place if path else None)
            if isinstance(made, str):
                return None, item, made
            e, why = self._step_event(play, *made)
            return e, item if path else made[0], why
        if not path:
            return None, item, "which branch of its play makes it is not recorded"
        if origin == "cleanup":
            e = self.top.get((play, path[:1]), {}).get("cleanup")
        else:
            e = self.top.get((play, path), {}).get("setup") or self.top.get((play, path[:1]), {}).get("setup")
        return e, item, None if e is not None else f"its play records no {'clean-up' if origin == 'cleanup' else 'set-up'}"

    def _edit(self, play, origin: str, node, on, place=None):
        """`(the item, the step, its occurrence)` of the one edit that put on (`on`) or took off the
        scene's list the object whose node is `node` at play `play`'s `origin` edge ("cleanup": its
        end; else its begin and its frames' hand-offs), by the producer's record of each
        animation's edits of the list there (`calls._Loop.edits`, kept under the capture: `(item,
        object, "add" or "remove", step, at)`). The record is of edits, not of presence (a
        restructure adds a dissolved group's other members, drawn all along): only an entry of
        `node`'s own object in the write's direction is one. Among those, the write's is the one
        whose recorded animation is on the line of the write's item at `place` (itself, one above
        it, whose step a member's set-up runs in, or one below it, a member a group's activation
        sets up), or, on a play's own item (no `place`), any; the relation only selects among
        recorded edits, each of which names its own producer. The cause, a string, where none or
        several are, one names an animation no play places, or the direction is not known (a
        presence tracker's write, whose node is no object's)."""
        add = self.add_pass.get(play)
        if add is None:
            return "its play records no add pass"
        if node is None:
            return "its node is no object's"
        kinds = ("end",) if origin == "cleanup" else ("begin", "frame")
        op = "add" if on else "remove"
        edits = [(by, step, at) for kind in kinds for by, mob, how, step, at in self.edits.get((id(add.anim), kind), ())
                 if how == op and getattr(mob, "node", None) is node]
        if not edits:
            return f"no edit {'adding' if on else 'removing'} its own object's entry on the scene's list is recorded there"
        if any(by is None or self._place(by) is None for by, _, _ in edits):
            return "an edit of its object there is recorded by an animation no play places"

        def in_line(p) -> bool:  # `p` is `place`, an animation above it, or one below it, in its play
            return p is place or p[0] == place[0] and (place[1][:len(p[1])] == p[1] or p[1][:len(place[1])] == place[1])

        got = [e for e in edits if place is None or in_line(self._place(e[0]))]
        if len(got) > 1:
            return f"several recorded edits of its object there ({len(got)})"
        if not got:
            return "no recorded edit of its object there is its item's or on its item's line"
        return got[0]

    def _step_event(self, play, by, step: str, at) -> tuple:
        """`(the event, None)` the producer records executing animation `by`'s `step` in play
        `play`, as the list's edit log names the step (`_edit`): the play's `ADD_PASS`; `by`'s `SETUP`
        at its place, a `Succession` member's at its occurrence (`at`: the Succession's place, then
        the member's index), which must be `by`'s; a leaf's `FINISH` at its place; a top-level
        animation's `CLEANUP`. `(None, the cause)` where the record names no such event: a group's
        finish (which of its members' finishes made the edit is not recorded)."""
        if step == "add pass":
            e = self.add_pass.get(play)
            return e, None if e is not None else "its play records no add pass"
        if at is not None:
            held = self._place(at[0])
            path = None if held is None or held[0] != play else held[1] + (at[1],)
        else:
            place = self._place(by)
            path = None if place is None or place[0] != play else place[1]
        if path is None:
            return None, f"the animation whose {step} made its edit has no place in its play"
        if step in ("set-up", "clean-up"):
            e = self.top.get((play, path), {}).get("setup" if step == "set-up" else "cleanup")
            if e is None or e.anim is not by:
                return None, f"the producer records no {step} of the animation whose {step} made its edit"
            return e, None
        if step == "finish":
            leaves = (self._place(by) or (None, None, ()))[2]
            if not (len(leaves) == 1 and leaves[0] is by):
                return None, "a group's finish made its edit, and which member's finish is not recorded"
            done = [e for e in self.leaf.get(id(by), ()) if e.kind == "finish" and e.item == play and e.path == path]
            return (done[0], None) if len(done) == 1 else (None, "the producer records no one finish of the leaf "
                                                                  "whose finish made its edit")
        return None, f"the edit log names a step it does not know ({step!r})"

    def version(self, frames, clip, origin: str, serial: int, node=None):
        """`clip`'s executed version before stream position `serial`: a `Binding`; None where the
        clip has not executed by then."""
        if isinstance(frames, Exception):
            return Binding(UNMAPPED, clip, cause="the build places it on no frame")
        folded = getattr(clip, "folded", None)
        if folded is not None:
            return self._folded(clip, folded, serial, node)
        f0, f1 = frames
        item = self.producer(clip, node, f0 == f1)
        if item is None:
            return Binding(UNMAPPED, clip, cause="the compile's record names no one leaf writing it")
        if f0 < f1:
            evs = self.leaf.get(id(item))
            if not evs:
                return Binding(UNMAPPED, clip, cause="its leaf executes no event")
            done = bisect.bisect_left(self._serials[id(item)], serial)  # its events before `serial`
            if not done:
                return None
            e = evs[done - 1]
            # a fade-out's restore inside its clean-up (an interpolate at 0 after its finish, `j` None) holds the
            # clip's end: the SDK lowers it into the clip's terminal value (`fading`'s `finish`); the event and its
            # progress stay the release's own
            end = e.kind == "finish" or (e.kind == "interpolate" and e.j is None)
            return Binding(END if end else LEAF, clip, item, e.item, e.path,
                           1.0 if e.kind == "finish" else 0.0 if e.kind == "begin" else e.alpha,
                           e.frame, e.serial, e.kind)
        e, item, why = self._zero_event(item, origin, node, self.puts_on(clip), self.presence(clip))
        if e is None:
            return Binding(UNMAPPED, clip, cause=f"no event of the stream executes its write at the {origin}: {why}")
        if e.serial >= serial:
            return None
        return Binding(ZERO, clip, item, e.item, e.path, None, e.frame, e.serial, e.kind)

    def _folded(self, clip, folded, serial: int, node=None):
        """The executed version of a presence write the compile merged at one instant
        (`bake._Merged.folded`: each write there, `(origin, item, kept, on)`) before stream position
        `serial`: None before any of them executes; once all have, the write the compile keeps,
        where it is the last to execute (a write of no length, `ZERO`); unmapped between them, where
        one's event is not known, or where the last to execute is not the one the package keeps."""
        evs = []
        for origin, item, kept, on in folded:
            e, item, why = self._zero_event(item, origin, node, on, True) if origin is not None and item is not None \
                else (None, item, "the build places it on no frame" if origin is None else "no item is known to make it")
            if e is None:
                return Binding(UNMAPPED, clip, cause=f"no event of the stream executes one of its merged writes "
                                                     f"(at the {origin}): {why}")
            evs.append((e, item, kept))
        done = sum(e.serial < serial for e, _, _ in evs)
        if not done:
            return None
        last = max(e.serial for e, _, _ in evs)
        top = [(e, item) for e, item, kept in evs if e.serial == last and kept]
        if done < len(evs):
            return Binding(UNMAPPED, clip, cause="read between its merged writes")
        if not top:
            return Binding(UNMAPPED, clip, cause="the last of its merged writes to execute is not the one kept")
        e, item = top[0]
        return Binding(ZERO, clip, item, e.item, e.path, None, e.frame, e.serial, e.kind)

    def of(self, clips, serial: int, node=None) -> TrackBinding:
        """The bindings of one track (`clips`: `(frames, clip, origin)` of each of `node`'s clips of
        it) at stream position `serial`: its absolute layer's latest executed write (its base where
        none has), and each additive clip's own version."""
        absolute, added = [], []
        for frames, clip, origin in clips:
            v = self.version(frames, clip, origin, serial, node)
            if getattr(clip, "additive", False):
                added.append((clip, v if v is not None else Binding(BASE, clip)))
            elif v is not None:
                absolute.append(v)
        unmapped = next((v for v in absolute if v.kind == UNMAPPED), None)  # no version known: none is
        best = unmapped or max(absolute, key=lambda v: v.serial, default=Binding(BASE))
        return TrackBinding(best, tuple(added))

    def cut(self, at: int):
        """The stream position frame `at`'s picture is taken at: the serial of the `DRAW` that covers
        it (a frozen wait's covers its block), or the `END` past every draw (the scene's last
        instant); None where neither is known."""
        i = bisect.bisect_right(self._draws, (at, math.inf)) - 1
        if i >= 0:
            frame, serial, count = self._draws[i]
            if at < frame + count:
                return serial
            if i + 1 < len(self._draws):
                return None
        return self._end if i >= 0 or not self._draws else None

    def _shown_clip(self, frames, clip, origin: str, at: int, node):
        """What frame `at` shows of one clip: `("active", Binding)`, `("ended", Binding)`, or None
        before it, its frames selecting it as the package's state does; each binding the clip's
        last executed write before frame `at`'s picture (`cut`: a leaf's begin, or the
        interpolation it holds, or its finish; a write of no length's event), unmapped where no
        executed write is known by then."""
        if isinstance(frames, Exception):
            return ("active", Binding(UNMAPPED, clip, cause="the build places it on no frame"))
        f0, f1 = frames
        if at < f0:
            return None
        state = "active" if at < f1 else "ended"
        cut = self.cut(at)
        b = self.version(frames, clip, origin, cut, node) if cut is not None else None
        return (state, b if b is not None else Binding(
            UNMAPPED, clip, cause=f"the frame shows it, and no executed write of it is known before frame {at}'s picture"))

    def shown(self, clips, at: int, node=None) -> TrackBinding:
        """What the state of frame `at` selects on one track (`eval/captures.h`'s `ClipIndex::select`:
        the clip of length that spans `at`, else the latest to have ended by it, by end and then
        start, a write of no length at `at` among them), named as the stream executes it; each
        additive clip by its own."""
        active, held, added = None, None, []
        for k, (frames, clip, origin) in enumerate(clips):
            got = self._shown_clip(frames, clip, origin, at, node)
            if getattr(clip, "additive", False):
                added.append((clip, got[1] if got is not None else Binding(BASE, clip)))
                continue
            if got is None:
                continue
            if got[0] == "active":
                active = got[1]
            else:
                rank = (frames[1], frames[0], k)
                if held is None or rank > held[0]:
                    held = (rank, got[1])
        absolute = active if active is not None else held[1] if held is not None else Binding(BASE)
        return TrackBinding(absolute, tuple(added))


@dataclass(frozen=True)
class Bound:
    """One served read's bindings beside what was served (`bake._Working.bound`): the call's
    `serial`, `frame`, `phase`; the track (`node`, `prop`); `at`, the frame whose state was served;
    `bound`, the bindings at the call; `shown`, what frame `at` selects."""

    serial: int
    frame: int
    phase: str | None
    node: object
    prop: str
    at: int
    bound: TrackBinding
    shown: TrackBinding

    @property
    def agrees(self) -> bool:
        v = self.bound.value()
        return v is not None and v == self.shown.value()

    @property
    def unmapped(self) -> bool:
        """Whether a layer of the call's bindings or of the served frame's is `UNMAPPED`."""
        return any(b.kind == UNMAPPED for t in (self.bound, self.shown) for b in (t.absolute, *(x for _, x in t.added)))

    @property
    def causes(self) -> tuple:
        """Each `UNMAPPED` layer's cause, the call's bindings' then the served frame's."""
        return tuple(b.cause for t in (self.bound, self.shown) for b in (t.absolute, *(x for _, x in t.added))
                     if b.kind == UNMAPPED)

    def text(self) -> str:
        return (f"{self.prop} at frame {self.frame} ({self.phase}, event {self.serial}): the execution holds "
                f"{self.bound.text()}, and the bake served frame {self.at}, which shows {self.shown.text()}")
