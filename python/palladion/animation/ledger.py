"""The bake's ledger against the execution (the boundary-execution page,
`docs/doperpowers/plans/2026-12-17-p1-c3-boundary-execution.md`, section 3.5): the stream the
producer executed (`calls._Trace.events`) matched, in order, to the receipts the bake's loop
writes at each call's actual dispatch and return, through to what each write became.

Under `Scene(frame_clock="manim")` every call the producer records gets exactly one receipt:

- **dispatched**, when the loop hands it to the builder (one builder call per visit,
  `calls.VISIT`: the receipts of a visit's calls share its dispatch and its return), with its
  place (frame, serial, phase, side, the receiver or copy, its run's entry, `dt` or none);
- **at the line**, when the script's line made it before the timeline (`updaters._call_now`), so
  the loop does not.

A visit's return carries its reads (what the working values served it, `bake._Working.log`)
and its effects (each written key and value). Each write's disposition is then settled against
the frame's emitted value (`bake._Loop.history`, what the samples are cut from): **emitted**,
the frame's last write of its key, equal bit for bit to the frame's value; or **superseded**, by
the later receipt of that frame that writes the key again.

`Receipts.check` stops the recording (an internal error: no samples, so nothing is published)
on a stream whose serials are not its order, a call with no receipt or two, a receipt for no
event of the stream, receipts out of the stream's order, a dispatch with no return, or a write
that is neither emitted nor superseded. A mismatch is a defect of the producer or the loop,
never an author's: it names the event and what is missing.

The playback compile checks that it executes what the recording executed (`calls._Trace.digest`
against `bake.Samples.stream`, in `bake._begin`)."""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

DISPATCHED = "dispatched"
LINE = "line"


@dataclass
class Receipt:
    """One call's receipt (the module's docstring): `serial`, its event in the stream; `kind`,
    `DISPATCHED` or `LINE`; `frame`, `phase`, `side`, `bound` (the handle or `CopyRef`), `key`
    (its run's entry), `dt`, `visit` (its visit's serial); `returned`, whether the builder returned
    from its visit; `reads` and `writes`, the visit's, on the visit's last receipt only
    (`(id(node), prop) -> (node, components)` for writes); `disposition`, each write's."""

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
    reads: list = field(default_factory=list)
    writes: dict = field(default_factory=dict)
    disposition: dict = field(default_factory=dict)  # (id(node), prop) -> "emitted" or ("superseded", serial)


def _bits(x) -> bytes:
    return struct.pack("<d", float(x))


class LedgerMismatch(RuntimeError):
    """The stream and the receipts disagree: a defect of the producer or the loop (internal)."""


class Receipts:
    """The receipts of one recording loop (`bake._Loop`), in the order they were written."""

    def __init__(self):
        self.out: list = []
        self._open: list = []  # the receipts of the visit dispatched and not returned yet

    def _receipt(self, kind: str, call, frame: int) -> Receipt:
        r = Receipt(call.serial if call.serial is not None else -1, kind, frame, call.phase, call.side, call.bound,
                    call.key, call.dt, call.visit)
        self.out.append(r)
        return r

    def line(self, call, frame: int) -> None:
        """A call the script's line made (the loop passes over it, `bake._Loop._due`)."""
        self._receipt(LINE, call, frame).returned = True

    def line_record(self, rec) -> None:
        """A call no run holds that the script's line made (`calls._Trace.uncovered`, passed over
        by `bake._refuse_unkeyed`)."""
        self.out.append(Receipt(rec.serial, LINE, rec.frame, rec.phase, rec.side, rec.bound, None, rec.dt, rec.visit,
                                True))

    def dispatch(self, group, frame: int) -> None:
        """A visit's calls handed to the builder, in order."""
        if self._open:
            raise LedgerMismatch(f"internal: the bake dispatched the call of event {group[0].serial} at frame {frame} "
                                 f"before the visit of event {self._open[0].serial} returned")
        self._open = [self._receipt(DISPATCHED, c, frame) for c in group]

    def returned(self, writes: dict, reads: list) -> None:
        """The builder's return from the visit dispatched last, with what it read and wrote."""
        if not self._open:
            raise LedgerMismatch("internal: the bake's builder returned from a visit it was not dispatched")
        for r in self._open:
            r.returned = True
        self._open[-1].writes = dict(writes)
        self._open[-1].reads = list(reads)
        self._open = []

    def check(self, trace, history: dict) -> None:
        """Matches the receipts to the stream (the module's docstring); raises `LedgerMismatch`."""
        events, records = trace.events, trace.records
        for i, e in enumerate(events):
            if e.serial != i:
                raise LedgerMismatch(f"internal: the stream's event {i} ({e.kind} at frame {e.frame}) carries serial "
                                     f"{e.serial}: an event is missing, repeated or out of order")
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
            if r.kind == DISPATCHED and not r.returned:
                raise LedgerMismatch(f"internal: the call of event {rec.serial} at frame {rec.frame} was dispatched "
                                     "and never returned")
        last = -1
        for r in self.out:
            if r.kind != DISPATCHED:
                continue
            if r.serial < last:
                raise LedgerMismatch(f"internal: the bake made the call of event {r.serial} at frame {r.frame} after "
                                     f"the call of event {last}, out of the stream's order")
            last = r.serial
        self._settle(history)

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


def _name(fn) -> str:
    return getattr(fn, "__qualname__", None) or getattr(fn, "__name__", None) or type(fn).__name__
