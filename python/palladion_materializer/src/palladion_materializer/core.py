"""The materializer: drives attempts through the ledger's state machine (C6-D9, C6-D10).

``Materializer`` is the library the CLI and the orchestrator call. Every invocation
first walks open rows forward without any call that can charge; then it reserves
and drives what the manifest needs. Lock entries are written only from an attempt
in ``DELIVERED`` with an approval naming its blob (or, for adoption, an attempt in
``LOCKED``), and ``accept`` re-pins an entry with no attempt; every one of those
writes is journaled in the ledger first and goes through ``lockwrite.write_entry``.
"""

from __future__ import annotations

import os
import re
import tempfile
import time
from dataclasses import dataclass, field, replace
from decimal import Decimal
from pathlib import Path
from typing import Any, Callable, Iterable, Mapping

from . import faults
from .adapters.base import (
    Adapter,
    Ambiguous,
    CONTESTED,
    COST,
    Call,
    Failed,
    Found,
    Input,
    LISTED,
    NotCreated,
    Running,
    UNUSABLE,
    Unusable,
    View,
)
from .adapters.registry import default_adapters
from .blobstore.local import BlobStore
from .blobstore.resolve import source_key
from .blobstore.remote import RemoteError, hydrate, open_remote, push, receipt_key
from .codes import (
    APPROVAL_HASH_MISMATCH,
    ATTEMPT_CAP_EXCEEDED,
    CONDITIONING_CYCLE,
    LOCK_BLOB_MISSING,
    LOCK_WRITE_PENDING,
    PROJECT_MISMATCH,
    STALE_CONDITIONING,
    UNKNOWN_PENDING_RECONCILE,
    MaterializerError,
)
from . import signs
from .conditioning import ON_DELIVERY, Conditioner, ConditioningUnavailable, FrameSource
from .config import ConfigError, load_config
from .durable import fsync_dir, write_atomic
from .lockwrite import DONE as WRITE_DONE
from .lockwrite import write_entry
from .formats import capabilities as caps
from .formats import files, made
from .formats.jsonio import dump_bytes
from .formats.lockfile import LockDirectory, honour_entry, lock_dir_for, named_blobs, pins_of, read_blobs, validate_entry
from .formats.manifest import DEFAULT_CAP, request_hash, request_identity, sha256_id, submission_hash, under, validate_manifest
from .formats.project import PROJECT_FILE, assets_script, project_of_directory, refuse_shadowed
from .formats.recipes import DEFAULT as RECIPES
from .formats.status import LOCKED as S_LOCKED
from .formats.status import PLACEHOLDER as S_PLACEHOLDER
from .formats.status import REJECTED as S_REJECTED
from .formats.status import STALE as S_STALE
from .formats.status import BindingStatus, binding_status, same_asking
from . import ledger as L
from .plates import Plate, plate

UNCAPPED = 1 << 40  # of a recipe that costs nothing: it may be made again as often as anybody likes
# Proven non-creations do not count against the cap (C6-D9 rule 4); what bounds them is
# the invocation: after this many for one (asset, tier), it reserves that one no more.
NOT_CREATED_PER_INVOCATION = 1
SPEECH_APPROVER = "policy:speech-auto"
_DECIMAL = re.compile(r"^(0|[1-9][0-9]*)(\.[0-9]+)?$")


class _Note(str):
    """A step's note that carries a diagnostic code for the outcome."""

    def __new__(cls, text: str, code: str | None):
        obj = super().__new__(cls, text)
        obj.code = code
        return obj


class UsageError(Exception):
    """A request the materializer refuses as asked (exit status 2 at the CLI)."""


# Outcomes of a step that failed and is retried by the next run (a fetch that failed, a
# push that did not land); distinct from "running", an asynchronous job still at work.
RETRYABLE = frozenset({"error", "pending-remote"})


@dataclass
class Outcome:
    asset: str
    outcome: str  # locked, adopted, candidate, refused, stale, waiting, unknown, failed, running, pending-remote, lock-pending, skipped, error, rejected, busy; unfit within ``_fitted`` alone
    code: str | None = None
    message: str = ""
    tier: str | None = None
    attempt: str | None = None
    blob: str | None = None
    called: bool | None = None  # True when this invocation made the provider call for it
    of: str = ""  # of one that the walk resumed: "<project>/<scene>", since that may be any

    def as_json(self) -> dict:
        # `called` is the run's own reading, not serialized: outcomes carry what they did before it
        return {k: v for k, v in self.__dict__.items() if v not in (None, "") and k != "called"}


@dataclass
class Report:
    outcomes: list[Outcome] = field(default_factory=list)
    walked: list[Outcome] = field(default_factory=list)

    def add(self, o: Outcome) -> Outcome:
        self.outcomes.append(o)
        return o

    @property
    def codes(self) -> list[str]:
        return [o.code for o in self.outcomes if o.code]

    def as_json(self) -> dict:
        return {"outcomes": [o.as_json() for o in self.outcomes], "walked": [o.as_json() for o in self.walked]}


# The remedy for a ring, as the registry's CONDITIONING_CYCLE fix line words it (C1's c6.toml).
RING_FIX = ("Break the ring: each request on it drops every first=, last=, references= or reference_video= input "
            "that is a frame or output of a request on the ring, itself included; a video that drops first= drops "
            "its last= too. Conditioning forward inside the ring is then yours to re-add.")


def depends_on(manifest: Mapping[str, Any], shows: Mapping[str, Iterable[str]] = {}) -> dict[str, list[str]]:
    """Each request's dependencies: its ``asset`` sources, and the clips its conditioning frames
    show (``shows``, from the frame rows' ``within``; an id no request carries is no edge)."""
    ids = {r["id"] for r in manifest["requests"]}
    out = {}
    for r in manifest["requests"]:
        deps = [c["source"]["id"] for c in made.sources(r) if c["source"]["kind"] == "asset" and "scope" not in c["source"]]
        deps += [b for b in shows.get(r["id"], ()) if b in ids]
        out[r["id"]] = list(dict.fromkeys(deps))
    return out


def find_cycle(deps: Mapping[str, list[str]]) -> list[str] | None:
    """A ring of requests each depending on the next (the first repeated at the end), or None."""
    state: dict[str, int] = {}  # 1 on the path, 2 done
    path: list[str] = []

    def visit(r: str) -> list[str] | None:
        state[r] = 1
        path.append(r)
        for d in deps.get(r, ()):
            if state.get(d) == 1:
                return path[path.index(d):] + [d]
            if d not in state:
                ring = visit(d)
                if ring:
                    return ring
        path.pop()
        state[r] = 2
        return None

    for r in deps:
        if r not in state:
            ring = visit(r)
            if ring:
                return ring
    return None


def topo_order(manifest: Mapping[str, Any], shows: Mapping[str, Iterable[str]] = {}) -> list[dict]:
    """Requests with each one's dependencies (``depends_on``) before it."""
    by_id = {r["id"]: r for r in manifest["requests"]}
    deps = depends_on(manifest, shows)
    done: dict[str, bool] = {}
    out: list[dict] = []

    def visit(r: dict) -> None:
        if r["id"] in done:
            return
        done[r["id"]] = True
        for d in deps[r["id"]]:
            visit(by_id[d])
        out.append(r)

    for r in manifest["requests"]:
        visit(r)
    return out


def bindings(lock_dir: str | os.PathLike[str]) -> dict[str, str]:
    """The lock directory's asset bindings, id -> blob (an entry that does not read is left out)."""
    lock = LockDirectory(lock_dir)
    if not lock.header_path.is_file():
        return {}
    out = {}
    for rid in lock.asset_ids():
        try:
            entry = lock.read_asset(rid)
        except (MaterializerError, OSError):  # left to the invocation that needs that entry
            continue
        if entry is not None:
            out[rid] = entry["blob"]
    return out


def cap_for(request: Mapping[str, Any], tier: str) -> int:
    cap = request.get("attempt_cap")
    if request["kind"] == made.KIND:
        return UNCAPPED
    if request["kind"] not in caps.TIERED:
        return cap if isinstance(cap, int) else DEFAULT_CAP["one"]
    return (cap or {}).get(tier, DEFAULT_CAP[tier])


def _policy(row: L.Row) -> str | None:
    """Who approves an attempt's result as it comes: speech, and a step of a thing that says so; ``None``: a person."""
    if row.kind in caps.ON_DELIVERY:
        return SPEECH_APPROVER
    return ON_DELIVERY if (row.extra or {}).get("approve") == "on-delivery" else None


def _called(row: L.Row) -> str:
    return row.asset + (f", take {row.ordinal}" if row.kind in ("image", "sound") or row.ordinal > 1 else "")


def long(seconds: float) -> str:
    s = max(1, round(seconds))
    return f"{s} s" if s < 100 else f"{round(s / 60)} min" if s < 5970 else f"{s // 3600} h {s % 3600 // 60} min"


def _pin(i: Input) -> dict:
    """An input as a lock entry records it."""
    out = {k: v for k, v in i.as_json().items() if k not in ("sent", "id", "whole")}
    return {**out, "container": files.CONTAINER} if i.whole is not None else out


def _begins(at: Path) -> bytes:
    with open(at, "rb") as f:
        return f.read(16)


def _failure(row: L.Row, failed: Failed) -> dict:
    """What a row keeps of why it failed, beside the reason."""
    return {**({"cost_amount": failed.cost.amount, "cost_unit": failed.cost.unit} if failed.cost is not None else {}),
            **({"extra": {**(row.extra or {}), "unfit": failed.unfit}} if failed.unfit is not None else {})}


def _step_of(manifest: Mapping[str, Any], rid: str) -> str | None:
    return next((r.get("for") for r in manifest["requests"] if r["id"] == rid), None)


class Materializer:
    def __init__(
        self,
        *,
        say: Callable[[str], None] = lambda line: None,
        home: str | os.PathLike[str] | None = None,
        store: BlobStore | None = None,
        remote: Any = "config",
        adapters: Iterable[Adapter] | None = None,
        frame_source: FrameSource | None = None,
        wait_s: float = 120.0,
        poll_interval: float = 0.02,
        readonly: bool = False,
    ):
        self.config = load_config(home)
        self.home = self.config.home
        self.store = store or BlobStore.default()
        self._own_remote = remote == "config"
        self.remote = open_remote(self.config.remote) if self._own_remote else remote
        self.readonly = readonly
        self._tmp_home = None
        if readonly:
            if (self.home / "ledger.sqlite3").exists():
                self.ledger = L.Ledger(self.home, readonly=True)
            else:  # an empty ledger that leaves nothing behind
                self._tmp_home = tempfile.TemporaryDirectory(prefix="palladion-plan-")
                self.ledger = L.Ledger(self._tmp_home.name)
        else:
            self.ledger = L.Ledger(self.home)
        if adapters is None:  # with the recipes, as the configuration gives them
            adapters = default_adapters(self.config, self.store, self.remote)
        self.adapters: dict[tuple[str, str], Adapter] = {}
        self.models = {}
        for a in adapters:  # registered by (provider, model): two adapters may share a provider
            for key, spec in a.capabilities().items():
                self.adapters[key] = a
                self.models[key] = spec
        self.capabilities = dict(caps.DEFAULT)
        self.capabilities.update({k: m.capabilities for k, m in self.models.items()})
        self.conditioner = Conditioner(self.store, frame_source, self.ledger, fetch=None if readonly else self._hydrate_one)
        self.journal_dir = self.home / "journal"
        self.wait_s = wait_s
        self.poll_interval = poll_interval
        self._not_created: dict[tuple[str, str, str, str], int] = {}
        self.say = say  # what happens as it happens, a line each: a purchase or a queue may take an hour
        self.say_aside: Callable[[str], None] | None = None  # what is of no scene at work, where ``say`` names that; none: ``say``
        self.where_to_look: Callable[[str], str] = lambda project: ""  # the command that shows what waits for a choice in a project
        self.show_unfit: Callable[[LockDirectory, str, str | None, str | None], None] | None = None
        self.show_taken: Callable[[LockDirectory, str], None] | None = None  # a picture that a program judged in a person's place
        self.command = "palladion-materializer"  # as it is typed again, with the state and the stores that it was told
        self.typed: Callable[[Path], str] = lambda lock_dir: f"{self.command} materialize"  # as it is typed for that lock directory
        self.chain: list[dict] = []  # the requests at hand, in order: what a step waits for is there
        self._waits: dict[int, tuple[str, float, float]] = {}  # an attempt that is waited for: what was said last, when, since when
        self._to_choose: set[tuple[str, str, str]] = set()
        self.chain_of: tuple[str, str] | None = None  # whose they are: project and scene
        self.once_chosen: dict[tuple[str, str, str], str] = {}  # of a picture (project, scene, asset) that waits to be picked: what is bought then, and for how much

    def close(self) -> None:
        self.ledger.close()
        if self._own_remote and self.remote is not None:
            self.remote.close()
        if self._tmp_home is not None:
            self._tmp_home.cleanup()

    def __enter__(self) -> "Materializer":
        return self

    def __exit__(self, *exc: Any) -> None:
        self.close()

    def _hydrate_one(self, blob_id: str) -> None:
        """Fetch one blob from the remote if it is missing locally; quietly nothing otherwise."""
        if self.remote is not None and not self.store.has(blob_id):
            try:
                hydrate(self.store, self.remote, [blob_id])
            except (KeyError, RemoteError):
                pass

    # --- journal ------------------------------------------------------------------

    def _journal(self, attempt_id: int) -> Path:
        return self.journal_dir / str(attempt_id)

    def _journal_complete(self, attempt_id: int) -> bool:
        return self._journal(attempt_id).is_file()

    def _read_journal(self, attempt_id: int) -> bytes | None:
        try:
            return self._journal(attempt_id).read_bytes()
        except FileNotFoundError:
            return None

    def _view(self, row: L.Row) -> View:
        return View(Call.from_json(row.call), row.provider_ids, self._read_journal(row.id), row.submitted_at)

    def _others(self, row: L.Row) -> tuple[View, ...]:
        """Other attempts on the row's provider account that may have made a call (for recovery)."""
        rows = self.ledger.find("provider = ? AND account = ? AND id != ? AND submitted_at IS NOT NULL",
                                (row.provider, row.account, row.id))
        return tuple(View(Call.from_json(r.call), r.provider_ids, None, r.submitted_at) for r in rows
                     if not (r.state == L.FAILED and r.not_created))

    # --- driving one attempt ------------------------------------------------------

    def _outcome(self, row: L.Row, note: str = "") -> Outcome:
        base = dict(asset=row.asset, tier=row.tier, attempt=row.client_request_id, blob=row.blob)
        s = row.state
        if s == L.LOCKED:
            return Outcome(outcome="locked", **base)
        if s == L.DELIVERED:
            w = self.ledger.live_write(row.id)
            if w is not None and w.status == L.BLOCKED:
                return Outcome(outcome="lock-pending", code=LOCK_WRITE_PENDING, message=note or f"lock write to {w.lock_dir} is pending ({w.note}); rerun approve against a checkout", **base)
            return Outcome(outcome="candidate", message=note or "delivered; awaiting approval", **base)
        if s == L.UNKNOWN:
            return Outcome(outcome="unknown", code=UNKNOWN_PENDING_RECONCILE, message=note or "outcome unknown; reconcile or resolve", **base)
        if s in (L.FAILED, L.ABANDONED, L.REJECTED, L.SUPERSEDED, L.LOST):
            return Outcome(outcome=s.lower(), message=note, **base)
        if s == L.FETCHED:
            return Outcome(outcome="pending-remote", message=note or "fetched; not yet durable in the remote", **base)
        return Outcome(outcome="running", message=note or f"{s}", **base)

    def _drive(self, attempt_id: int, *, wait: bool, submit: bool = False) -> Outcome:
        """Drive a row forward. ``submit``: this invocation just reserved it, and only it may send it."""
        deadline = time.monotonic() + (self.wait_s if wait else 0)
        # A provider's job still at work is waited on up to its longest processing time.
        model = self.models.get(tuple(self.ledger.get(attempt_id).data[k] for k in ("provider", "model")))
        job_deadline = max(deadline, time.monotonic() + (model.max_processing_s or 0)) if wait and model else deadline
        note, first, began = "", None, time.monotonic()
        waited = False
        while True:
            row = self.ledger.claim(attempt_id, self._journal_complete)
            first = first or row and row.state
            if row is None:  # a live process drives it; wait on it (rule 2) or leave it
                if not waited and wait:
                    waited = True
                    faults.point("drive:waiting")
                    self.say(f"{_called(self.ledger.get(attempt_id))} is at work in another run, which this one waits for")
                if time.monotonic() >= deadline:
                    return self._outcome(self.ledger.get(attempt_id), "in flight in another process")
                time.sleep(self.poll_interval)
                continue
            try:
                more, note = self._step(row, deadline, submit, job_deadline)
            except Exception as e:  # noqa: BLE001 - transient: park the row, report it, go on
                self._park(attempt_id, f"{type(e).__name__}: {e}")
                o = self._outcome(self.ledger.get(attempt_id))
                after = "nothing was sent; rerun to try again" if o.outcome == "abandoned" else f"parked at {o.outcome}; rerun to retry"
                o.outcome, o.message = "error", f"{type(e).__name__}: {e}; {after}"
                self._ended(attempt_id, o, began if wait else None)
                return o
            except BaseException:
                self.ledger.release(attempt_id)
                raise
            if not more:
                self.ledger.release(attempt_id)
                o = self._outcome(self.ledger.get(attempt_id), note)
                if getattr(note, "code", None):
                    o.code = note.code
                if wait or self.ledger.get(attempt_id).state != first:
                    self._ended(attempt_id, o, began if wait else None)
                return o

    # --- what is said meanwhile ---------------------------------------------------

    def _still(self, row: L.Row, what: str) -> None:
        """Where a step is that is waited for: at once when it goes from the queue to work, every other minute while its place in
        the line changes, and every five minutes that it is where it was, so that a queue isn't taken for a hang."""
        now = time.monotonic()
        was, at, since = self._waits.get(row.id, ("", now, now))
        (state, place, _), (before, placed, _) = what.partition(":"), was.partition(":")
        if state != before:
            since = now
        elif (known := bool(placed) or not place) and now - at < (300 if what == was else 120):
            return
        self._waits[row.id] = what, now, since
        self.say(f"{_called(row)} {what}" + (f" ({long(now - since)} so far)" if state == before and known else ""))

    def _ended(self, attempt_id: int, o: Outcome, began: float | None) -> None:
        row = self.ledger.get(attempt_id)
        if o.outcome == "failed" and "unfit" in (row.extra or {}):
            return  # ``_fitted`` says it, with what comes of it
        say, its = self.say, _called(row)
        if began is None:  # the walk resumes what any scene of any project left open
            say, its = self.say_aside or say, f"{row.project}/{row.scene}: {its}"
        if o.outcome not in ("candidate", "locked"):
            return say(f"{its}: {o.outcome}" + (f", {' '.join(o.message.split())[:300]}" if o.message else ""))
        say(f"{its} is there" + (f" after {long(time.monotonic() - began)}" if began is not None else "")
            + (self._chosen_by(row) if o.outcome == "candidate" else ""))

    def _chosen_by(self, row: L.Row) -> str:
        """How it is chosen, once for all takes of one thing: nobody need wait for the rest to be made."""
        which = row.project, row.scene, row.asset
        self._priced(row)
        first = which not in self._to_choose
        self._to_choose.add(which)
        return f"; to choose while the rest goes on: {look}" if first and (look := self.where_to_look(row.project)) else ""

    def _priced(self, row: L.Row) -> None:
        """Notes what choosing it buys, by the requests of its own scene: another may have a thing of the same name, made by somebody else."""
        if self.chain_of == (row.project, row.scene) and (costs := self.then_bought(row.asset)):
            self.once_chosen[row.project, row.scene, row.asset] = costs

    def _awaits(self, row: L.Row, note: str) -> Outcome:
        """The outcome of a candidate that was there before: nothing is made for it."""
        self._priced(row)
        if (row.project, row.scene, row.asset) not in self._to_choose:
            self.say(f"{row.asset} waits to be chosen{self._chosen_by(row)}")
        return self._outcome(row, note)

    def _park(self, attempt_id: int, why: str) -> None:
        """Release a row after a failed step. A row still ``RESERVED`` was never sent and never
        will be (only its reserving invocation may send it): it is abandoned, not parked."""
        if self.ledger.get(attempt_id).state == L.RESERVED:
            try:
                self.ledger.transition(attempt_id, L.RESERVED, L.ABANDONED, release=True, note=f"not sent: {why}")
                return
            except Exception:  # noqa: BLE001 - the next claim abandons it all the same
                pass
        self.ledger.release(attempt_id)

    def _step(self, row: L.Row, deadline: float, submit: bool = False, job_deadline: float | None = None) -> tuple[bool, str]:
        """One forward step of a row this process holds; ``(continue?, note)``."""
        s = row.state
        if s in L.TERMINAL:
            return False, ""
        if s == L.FETCHED:
            return self._deliver(row)
        if s == L.DELIVERED:
            return self._delivered(row)
        # Every remaining step may contact the provider: only through the account the row was reserved under.
        adapter = self.adapters.get((row.provider, row.model))
        if adapter is None:
            return False, f"no adapter for {row.provider} {row.model} here"
        if adapter.account != row.account:  # such as one that was brought here from elsewhere: it stays as it is
            return False, hasattr(adapter, "lacks") and adapter.lacks(row.model) or "the configured account for this provider is not the one this attempt was reserved under; nothing was sent"
        if s == L.RESERVED:
            if not submit:  # never sent by a walk or a waiter: only the reserving invocation sends
                self.ledger.transition(row.id, L.RESERVED, L.ABANDONED, note="left unsent by its reserving invocation")
                return False, ""
            return self._submit(row, adapter)
        if s == L.SUBMITTING:
            return self._interpret(row, adapter)
        if s == L.SUBMITTED:
            res = adapter.poll(self._view(row))
            if isinstance(res, Failed):
                self.ledger.transition(row.id, L.SUBMITTED, L.FAILED, note=res.reason, **_failure(row, res))
                return False, res.reason
            if isinstance(res, Running):
                if time.monotonic() >= (job_deadline or deadline):
                    return False, "the provider's job is still running; rerun to continue"
                self._still(row, res.said or "is being made")
                time.sleep(max(self.poll_interval, self.models[(row.provider, row.model)].poll_interval_s or 0))
                return True, ""
            if isinstance(res, Ambiguous):  # a stored job no longer answers as one: leave it for recovery
                self.ledger.transition(row.id, L.SUBMITTED, L.UNKNOWN, note=res.reason)
                return True, ""
            if row.kind == "mesh" and row.id in self._waits:  # tens of MB are read through, stored and pushed: minutes on a busy machine
                self._still(row, "is done; its files are fetched, checked and stored")
            return self._fetch(row, adapter, res.provider_ids)
        if s == L.UNKNOWN:
            if UNUSABLE in row.provider_ids:  # a charged delivery ruled unusable: only a person closes it
                return False, "the delivery cannot be used; resolve --charged-lost --cost with what was charged"
            if CONTESTED in row.provider_ids:  # which of the two is whose, no provider can say again
                return False, self._contested(row)
            view = replace(self._view(row), others=self._others(row))
            rec = adapter.recover(view)
            if isinstance(rec, Found):
                ids = {**row.provider_ids, **rec.provider_ids}
                if ids != row.provider_ids:
                    check = None
                    if rec.rival is not None:  # a searched match: no rival may have appeared since the search began
                        def check(fresh: L.Row, rival=rec.rival) -> None:
                            if any(rival(o) for o in self._others(fresh)):
                                raise L.StateConflict("another attempt sent since could have made the found result")
                    try:
                        self.ledger.transition(row.id, L.UNKNOWN, L.SUBMITTED, provider_ids=ids,
                                               note="recovered by client request id", check=check)
                    except L.ProviderIdBound as e:
                        if "job" not in rec.provider_ids:
                            return False, f"recovery found a result another attempt holds or may have made ({e}); left to a person"
                        return False, self._contested(self._contest(row, rec.provider_ids["job"], str(e)))
                    except L.StateConflict as e:  # the binding transaction says it is, or may be, another attempt's
                        return False, f"recovery found a result another attempt holds or may have made ({e}); left to a person"
                    return True, ""
                # Recovery names the job already stored, the one that stopped answering: that is
                # progress only if it answers now. The row keeps its job id (in M3 the relay
                # archive is the fetch source for this case); it is never resubmitted.
                if not isinstance(now := adapter.poll(self._view(row)), Ambiguous):
                    self.ledger.transition(row.id, L.UNKNOWN, L.SUBMITTED, provider_ids={**row.provider_ids, **now.provider_ids}, note="the stored job answers again")
                    return True, ""
                if time.monotonic() >= deadline:
                    return False, f"the provider's job {ids} no longer answers polls; left UNKNOWN with its id (rerun, or resolve)"
                time.sleep(self.poll_interval)
                return True, ""
            if isinstance(rec, NotCreated):
                self.ledger.transition(row.id, L.UNKNOWN, L.FAILED, note=f"recovery proved nothing was created: {rec}", not_created=1)
                return False, ""
            typed = f". As it is typed: {self.command} resolve {row.asset} --found <its task_id> --by <who found it> --note <where>" if hasattr(adapter, "named") else ""
            return False, adapter.lost(view) + typed if hasattr(adapter, "lost") else ""
        raise AssertionError(s)

    def _contest(self, row: L.Row, job: str, why: str) -> L.Row:
        """Keeps with an attempt the job that is its own and that another one holds: a job exists for it, whatever else is found or not."""
        return self.ledger.transition(row.id, (L.SUBMITTING, L.UNKNOWN), L.UNKNOWN, provider_ids={**row.provider_ids, CONTESTED: job}, note=f"its own job is taken: {why}")

    def _contested(self, row: L.Row) -> str:
        job = row.provider_ids[CONTESTED]
        other = next((o for o in self.ledger.find("provider = ? AND id != ?", (row.provider, row.id)) if o.provider_ids.get("job") == job), None)
        by = f"attempt {other.client_request_id} of {other.project}/{other.scene} {other.asset} ({other.state})" if other is not None else "another attempt"
        return (f"{row.provider}'s job {job} is that of attempt {row.client_request_id} of {row.asset}, and {by} holds it. One of the two was given the wrong job, and both were paid for: "
                f"`resolve --found <its task_id>` for the job that is this one's all the same, or `resolve --charged-lost --cost`. Nothing is sent again")

    def _submit(self, row: L.Row, adapter: Adapter) -> tuple[bool, str]:
        call = Call.from_json(row.call)
        costs = self._price(call.spec) if row.kind != made.KIND else None
        self.say(f"{_called(row)} is {'being made here' if row.kind == made.KIND else 'asked for'}" + (f" of {row.provider}, for {costs} USD" if costs else ""))
        row = self.ledger.transition(row.id, L.RESERVED, L.SUBMITTING, submitted_at=L.now())  # the last before it: an error of ours from here on is an unknown purchase
        try:
            reply = adapter.submit(call)
        except NotCreated as e:
            note = f"{e.code}: {e}" if e.code else str(e)
            self.ledger.transition(row.id, L.SUBMITTING, L.FAILED, note=note, not_created=1)
            key = (row.project, row.scene, row.asset, row.tier)
            self._not_created[key] = self._not_created.get(key, 0) + 1
            return False, _Note(note, e.code)
        except Exception as e:  # noqa: BLE001 - anything else is an unknown outcome; never resubmitted
            self.ledger.transition(row.id, L.SUBMITTING, L.UNKNOWN, note=f"{type(e).__name__}: {e}")
            return True, ""  # try recovery by client request id at once
        # The reply is journaled before anything interprets it.
        write_atomic(self._journal(row.id), reply, 0o600, durable_from=self.home)
        faults.point("journal:after-write")
        return True, ""

    def _interpret(self, row: L.Row, adapter: Adapter) -> tuple[bool, str]:
        view = self._view(row)
        if view.journal is None:  # held by us with no reply: cannot happen after _submit
            self.ledger.transition(row.id, L.SUBMITTING, L.UNKNOWN, note="no journaled reply")
            return False, ""
        res = adapter.poll(view)
        if isinstance(res, Ambiguous):  # the journal stays; recovery or a person decides, never a resubmission
            self.ledger.transition(row.id, L.SUBMITTING, L.UNKNOWN, note=f"ambiguous reply: {res.reason}")
            return True, ""
        if isinstance(res, Failed):
            self.ledger.transition(row.id, L.SUBMITTING, L.FAILED, note=res.reason, **_failure(row, res))
            return False, res.reason
        if self.models[(row.provider, row.model)].asynchronous:
            try:
                self.ledger.transition(row.id, L.SUBMITTING, L.SUBMITTED, provider_ids={**row.provider_ids, **res.provider_ids})
            except L.ProviderIdBound as e:  # one of the two was bound wrongly: a person decides, and nothing is sent again
                return False, self._contested(self._contest(row, res.provider_ids["job"], str(e)))
            return True, ""
        return self._fetch(row, adapter, res.provider_ids)

    def _fetch(self, row: L.Row, adapter: Adapter, provider_ids: Mapping[str, str]) -> tuple[bool, str]:
        ids = {**row.provider_ids, **provider_ids}
        if row.state == L.SUBMITTED and ids != row.provider_ids:  # what the finished job said of itself is kept: the next to ask may be told less
            self.ledger.update(row.id, provider_ids=ids)
        view = View(Call.from_json(row.call), ids, self._read_journal(row.id), row.submitted_at)
        try:
            d = adapter.fetch(view)  # a failure parks the row as a retryable error: fetching never charges
        except Unusable as e:  # permanent: never retried; a person rules on the charge
            self.ledger.transition(row.id, (L.SUBMITTING, L.SUBMITTED), L.UNKNOWN,
                                   provider_ids={**ids, UNUSABLE: "permanent"}, note=f"unusable delivery: {e}")
            return False, _Note(f"the delivery cannot be used ({e}); resolve --charged-lost --cost with what was charged",
                                UNKNOWN_PENDING_RECONCILE)
        blob, media = self._put(d)
        if view.call.signs:
            media["signs"] = signs.merge(media.get("signs", []), view.call.signs)
        extra = {k: v for k, v in (("tools", d.tools), ("machine", d.machine)) if v}
        if d.sheet is not None:
            extra["sheet"] = self.store.put_file(d.sheet)
        speech = None
        if d.alignment is not None:
            speech = dict(d.speech, alignment_blob=self.store.put_bytes(d.alignment))
        faults.point("fetch:after-put")
        more = {}
        if d.cost.listed:
            more = {COST: LISTED}
            self.say(f"{_called(row)}: {row.provider} didn't say what it took. {d.cost.amount} {d.cost.unit} is {LISTED}")
        self.ledger.transition(
            row.id, (L.SUBMITTING, L.SUBMITTED), L.FETCHED,
            blob=blob, size=self.store.get(blob).stat().st_size, media=media, speech=speech,
            cost_amount=d.cost.amount, cost_unit=d.cost.unit, provider_ids={**ids, **d.provider_ids, **more},
            note=f"cost: {LISTED}" if more else None, delivered_at=L.now(), **({"extra": {**(row.extra or {}), **extra}} if extra else {}),
        )
        return True, ""

    def _put(self, d: Any) -> tuple[str, dict]:
        """A delivery's bytes in the store as they came, and its blob: the file, or the list of its several files."""
        def put(what: bytes | Path) -> str:
            return self.store.put_bytes(what) if isinstance(what, bytes) else self.store.put_file(what)

        if not d.files:
            return put(d.data if d.data is not None else d.path), dict(d.media)
        if len(d.files) == 1 and set(d.files[0][0]) <= {"path", "role", "media_type"}:
            return put(d.files[0][1]), dict(d.media)
        rows = []
        for row, what in d.files:
            blob = put(what)
            rows.append({**row, "blob": blob, "size": self.store.get(blob).stat().st_size})
        return self.store.put_bytes(files.dump_files(rows, d.main)), {**d.media, "container": files.CONTAINER}

    def _deliver(self, row: L.Row) -> tuple[bool, str]:
        if self.remote is None:
            return False, "no blob remote is configured; the result stays FETCHED until one is"
        call = Call.from_json(row.call)
        ids = [row.blob] + ([row.speech["alignment_blob"]] if row.speech else []) + [i.blob for i in call.inputs]
        ids += files.whole(row.blob, row.media, self.store)[1:]
        ids += [b for i in call.inputs if i.whole for b in files.whole(i.whole, {"container": files.CONTAINER}, self.store)]
        if sheet := (row.extra or {}).get("sheet"):
            ids.append(sheet)
        receipt = {
            "format": "palladion.receipt/1", "project": row.project, "scene": row.scene, "asset": row.asset,
            "tier": row.tier, "client_request_id": row.client_request_id, "request_hash": row.request_hash,
            "submission_hash": row.submission_hash, "blob": row.blob, "size": row.size, "media": row.media,
            "provider": row.provider, "account": row.account_label, "provider_ids": row.provider_ids,
            "cost": {"amount": row.cost_amount, "unit": row.cost_unit}, "delivered_at": row.delivered_at,
            "speech": row.speech, "inputs": [i.as_json() for i in call.inputs], **({"extra": row.extra} if row.extra else {}),
        }
        try:
            # The blobs this push created, as opposed to found present: the remote is shared, so
            # only these could ever be called this delivery's own.
            receipt["uploaded"] = [i for i in dict.fromkeys(ids) if self.remote.push_blob(i, self.store.get(i))]
            faults.point("push:after")
            self.remote.put_object(receipt_key(row.project, row.scene, row.asset, row.client_request_id), dump_bytes(receipt))
            faults.point("receipt:after")
        except RemoteError as e:
            return False, f"remote not durable yet ({e}); the result stays FETCHED"
        # What a recipe worked in goes while the row is still open: a kill in between leaves it to the next walk.
        if (forget := getattr(self.adapters.get((row.provider, row.model)), "forget", None)) is not None:
            forget(self._view(row))
        self.ledger.transition(row.id, L.FETCHED, L.DELIVERED)
        try:
            self._journal(row.id).unlink()
        except FileNotFoundError:
            pass
        return True, ""

    def _delivered(self, row: L.Row) -> tuple[bool, str]:
        w = self.ledger.live_write(row.id)
        if w is not None:
            return False, self._apply_write(w) if w.status == L.PENDING else ""
        if (policy := _policy(row)) is not None:  # C6-D1: speech is locked on delivery, approved by policy; so is a step
            approval = row.approval or {"by": policy, "at": L.now(), "blob": row.blob}
            return False, self._intend_lock(row, Path(row.lock_dir), row.lock_base, approval)
        return False, ""

    # --- lock writes: journaled, then one compare-and-write path ------------------

    def _entry(self, row: L.Row, approval: Mapping[str, Any]) -> dict:
        call = Call.from_json(row.call)
        extra = row.extra or {}
        asked = {"asked": extra["asked"]} if "asked" in extra else {}
        if row.kind == made.KIND:
            inputs = [{**_pin(i), "id": i.id} for i in call.inputs]
            recipe, form = call.spec["recipe"], call.spec["form"]
            return validate_entry({
                "kind": row.kind, "recipe": recipe, "form": form, "inputs": inputs, "key": made.made_key(recipe, form, inputs),
                "blob": row.blob, "size": row.size, "media": row.media, "sheet": extra.get("sheet"), "approval": dict(approval),
                "provenance": {
                    "attempt": row.ordinal, "client_request_id": row.client_request_id, "made_at": row.delivered_at,
                    "tools": extra.get("tools", {}), "machine": extra.get("machine"),
                    "cost": {"amount": row.cost_amount, "unit": row.cost_unit},
                }, **asked})
        entry: dict[str, Any] = {
            "kind": row.kind, "tier": row.tier, "rendition": dict(call.rendition),
            "request_hash": row.request_hash, "request": row.identity,
            "blob": row.blob, "size": row.size, "media": row.media,
            "approval": dict(approval), "go_ahead": row.go_ahead,
            "provenance": {
                "provider": row.provider, "account": row.account_label, "attempt": row.ordinal,
                "client_request_id": row.client_request_id, "provider_ids": row.provider_ids,
                "cost": {"amount": row.cost_amount, "unit": row.cost_unit},
                "delivered_at": row.delivered_at, "generated_request_hash": row.request_hash,
                "generated_rendition": dict(call.rendition),
                **({"machine": extra["machine"]} if "machine" in extra else {}),
            }, **asked,
        }
        if (highest := self.ledger.highest(row)) > row.ordinal:  # the first of four takes was picked: the cap has had four
            entry["provenance"]["attempts"] = highest
        if row.kind == "speech":
            entry["speech"] = row.speech
        else:
            entry["conditioning"] = [_pin(i) for i in call.inputs]
        return validate_entry(entry)

    def _intend_lock(self, row: L.Row, lock_dir: Path, expect: str | None, approval: Mapping[str, Any], *, create: bool = False) -> str:
        """Record the approval and the intent to write the entry into ``lock_dir`` in one transaction, then apply it.

        ``create`` (an explicit approve naming the checkout) may make a missing lock
        directory once the intent is journaled; otherwise a missing target leaves the
        write blocked (``LOCK_WRITE_PENDING``) until an approve names a checkout.
        """
        if approval["blob"] != row.blob:
            raise MaterializerError(APPROVAL_HASH_MISMATCH, f"{row.asset}: the approval names {approval['blob']}, not {row.blob}")
        data = dump_bytes(self._entry(row, approval))
        wid = self.ledger.intend(
            "lock", row.project, row.scene, row.asset, str(lock_dir.resolve()), data, sha256_id(data), expect,
            attempt=row.id, approval=approval,
        )
        if create:
            LockDirectory.create(lock_dir, row.project, row.scene)
        return self._apply_write(self.ledger.writes("id = ?", (wid,))[0])

    def _apply_write(self, w: L.Row) -> str:
        """Apply a journaled lock write (C6-D9): done, or blocked (``LOCK_WRITE_PENDING``) with a note.

        A ``lock`` write is applied only by the holder of its attempt, and completing it
        commits ``LOCKED``.
        """
        res = write_entry(w.lock_dir, w.project, w.scene, w.asset, w.entry, w.expect)
        if res.status == WRITE_DONE:
            if w.kind == "lock":
                self.ledger.commit_locked(w.attempt, w.id)
            else:
                self.ledger.finish_write(w.id, L.DONE)
            return ""
        self.ledger.finish_write(w.id, L.BLOCKED, res.message)
        return f"{res.message}; rerun approve against a named checkout" if w.kind == "lock" else res.message

    def _adopt(self, row: L.Row, lock: LockDirectory, expect: str | None) -> Outcome:
        """Write a ``LOCKED`` attempt's recorded entry into this checkout (journaled; no call).

        ``expect`` is the digest of the checkout's entry the decision to adopt was made
        on; the journaling transaction checks the attempt is still ``LOCKED`` with
        exactly this entry.
        """
        data = row.entry
        base = dict(tier=row.tier, attempt=row.client_request_id, blob=row.blob)
        try:
            wid = self.ledger.intend(
                "adopt", row.project, row.scene, row.asset, str(lock.path.resolve()), data, sha256_id(data), expect,
                source=row.id,
            )
        except L.StateConflict as e:
            return Outcome(row.asset, "error", message=f"not adopted: {e}", **base)
        note = self._apply_write(self.ledger.writes("id = ?", (wid,))[0])
        if note:
            return Outcome(row.asset, "error", message=f"adoption blocked: {note}", **base)
        return Outcome(row.asset, "adopted", message="adopted the recorded entry; no call", **base)

    # --- the walk -------------------------------------------------------------------

    def walk(self, report: Report | None = None) -> Report:
        """Walk open rows forward (poll, fetch, push, receipt, journaled lock writes); never charges."""
        report = report or Report()
        rows = self.ledger.find(f"state IN ({','.join('?' * len(L.OPEN))})", L.OPEN)
        for row in rows:
            if row.state == L.DELIVERED and row.owner is None:
                w = self.ledger.live_write(row.id)
                if (w is None and _policy(row) is None) or (w is not None and w.status == L.BLOCKED):
                    continue  # a candidate awaiting a person, or a write awaiting a named checkout
            before = row.state
            o = self._drive(row.id, wait=False)
            o.of = f"{row.project}/{row.scene}"
            if self.ledger.get(row.id).state != before or o.code or o.outcome in RETRYABLE:
                report.walked.append(o)
        for w in self.ledger.writes("status = ? AND kind != ?", (L.PENDING, "lock")):
            note = self._apply_write(w)
            report.walked.append(Outcome(w.asset, "blocked" if note else w.kind + "ed", message=note, of=f"{w.project}/{w.scene}"))
        return report

    # --- the project rule ------------------------------------------------------------

    def scope(self, project: str, scene: str, lock_dir: str | os.PathLike[str], *, record: bool = True) -> None:
        """C6-D6's project rule for a lock directory this invocation would write, before any
        reservation or lock write: the ``palladion.json`` above it names ``project``
        (``PROJECT_NOT_FOUND`` otherwise), it is named ``<scene>.lock``, its ``lock.json``, when
        present, names ``project`` and ``scene``, and it is the one lock directory the ledger knows for ``(project,
        scene)``, compared relative to the project root, so that checkouts of one project
        share it and a second place inside one is refused (``PROJECT_MISMATCH``). With
        ``record``, the first lock directory of a scene is remembered."""
        LockDirectory(lock_dir).refuse_headerless()  # as given: the path a write will create at, before anything is recorded
        path = Path(os.path.realpath(lock_dir))
        if path.name != scene + ".lock":  # its build would not read what is bound there
            raise MaterializerError(PROJECT_MISMATCH, f"{path.name} is scene {path.name.removesuffix('.lock')}'s lock "
                                    f"directory; scene {scene}'s is {scene}.lock, beside its script", str(path))
        found = project_of_directory(path.parent)
        if found.id != project:
            raise MaterializerError(
                PROJECT_MISMATCH,
                f"the manifest is for project {project}, but {found.root / PROJECT_FILE} names {found.id}; the "
                "project file is the truth: build the scene again to write its manifest", str(path))
        lock = LockDirectory(path)
        lock.refuse_headerless()  # entries with no project of their own; an empty directory is adopted at the first write
        if lock.header_path.is_file():
            header = lock.header()
            if (header["project"], header["scene"]) != (project, scene):
                raise MaterializerError(
                    PROJECT_MISMATCH,
                    f"lock directory is for {header['project']}/{header['scene']}, not {project}/{scene}",
                    str(lock.header_path))
        self.project = found
        own = assets_script(found.root)
        # Set by the lock directory this invocation reads, so that a source of the project is bound where it is.
        self.conditioner.project_lock = LockDirectory(lock_dir_for(own)) if own is not None else None
        if own is not None and self.conditioner.project_lock.header_path.is_file():
            header = self.conditioner.project_lock.header()
            if (header["project"], header["scene"]) != (project, own.stem):
                raise MaterializerError(PROJECT_MISMATCH, f"the lock of the project's assets is for {header['project']}/{header['scene']}, "
                                        f"not {project}/{own.stem}", str(self.conditioner.project_lock.header_path))
        rel = path.relative_to(found.root).as_posix()
        known = self.ledger.scene_lock(project, scene, rel, record=record)
        if known != rel:
            raise MaterializerError(
                PROJECT_MISMATCH,
                f"scene {scene} of project {project} already has its lock directory at {known} under the project "
                f"root {found.root}; {rel} would be a second one, and the two would pay for one asset twice. Scene "
                "script stems are unique within a project", str(path))

    # --- frames that show clips (C6-D10) ---------------------------------------------

    def shows(self, manifest: Mapping[str, Any]) -> dict[str, list[str]]:
        """For each image or video request with render sources, the clips its conditioning frames
        show (the frame rows' ``within``), read from the frame source; none without one, since a
        render source then waits anyway. Only ids the manifest carries. Computes keys only: nothing
        is rendered or frozen."""
        out: dict[str, list[str]] = {}
        if self.conditioner.frame_source is None:
            return out
        from .conditioning import final_size

        ids = {r["id"] for r in manifest["requests"]}  # an id no request carries is no edge
        for r in manifest["requests"]:
            renders = [c for c in made.sources(r) if c["source"]["kind"] == "render"]
            if r["kind"] == "speech" or not renders:
                continue
            size = final_size(self._caps(r), r)
            within = [b for c in renders for b in (self.conditioner.frame_row(c, size).get("within") or ()) if b in ids]
            if within:
                out[r["id"]] = list(dict.fromkeys(within))
        return out

    def check_cycles(self, manifest: Mapping[str, Any], shows: Mapping[str, Iterable[str]]) -> None:
        """``CONDITIONING_CYCLE`` when a request reaches itself over both kinds of edge."""
        ring = find_cycle(depends_on(manifest, shows))
        if ring:
            raise MaterializerError(
                CONDITIONING_CYCLE,
                f"{' -> '.join(ring)}: a conditioning frame shows the clip it conditions, directly or through the "
                f"others, so its input would be its own output. {RING_FIX}", ids=tuple(sorted(set(ring))))

    def _unbound_shown(self, shows: Iterable[tuple[str, str]], lock: LockDirectory,
                       bound_before: Mapping[str, str]) -> str | None:
        """The first clip a request's frames show that is not bound in this checkout to the take it
        was bound to when the frames' package was built (``bound_before``, id -> blob): otherwise
        the frame shows the plate, or another take."""
        for b, kind in shows:  # (clip id, its request's kind)
            try:
                if self.conditioner._bound_blob(b, lock, kind) != bound_before.get(b):
                    return b
            except (ConditioningUnavailable, MaterializerError):
                return b
        return None

    def _scope_existing(self, lock: LockDirectory) -> None:
        """``scope`` for a command that names only a lock directory (import, prune): it exists with a
        header (``LOCK_INVALID``)."""
        header = lock.header()
        self.scope(header["project"], header["scene"], lock.path)

    # --- materialize --------------------------------------------------------------

    def _caps(self, request: Mapping[str, Any]) -> caps.ModelCapabilities:
        spec = made.call_spec(request)
        return self.capabilities[(spec["provider"], spec["model"])]

    def _hydrate_entry(self, entry: Mapping[str, Any]) -> None:
        """Fetch what a build reads of an entry, its list's files too, as far as the remote has it; quietly nothing otherwise."""
        for blob in read_blobs(entry):
            self._hydrate_one(blob)
        if files.is_list(entry["media"]) and self.store.has(entry["blob"]):
            for blob in files.whole(entry["blob"], entry["media"], self.store):
                self._hydrate_one(blob)

    def _validate(self, manifest: Mapping[str, Any]) -> dict:
        return validate_manifest(dict(manifest), self.capabilities)

    def status(self, request: Mapping[str, Any], lock: LockDirectory, *, hydrate_missing: bool = True, remember: bool = True, here: bool = True) -> BindingStatus:
        """The binding status, computed from one read of the entry; ``base`` is that read's digest.

        A write that follows from this status names ``base`` as its expected
        predecessor, so it lands only over the bytes the decision was made on.
        """
        entry, base = lock.snapshot_asset(request["id"])
        if entry is not None and hydrate_missing:
            self._hydrate_entry(entry)
        fresh = None
        if (items := made.sources(request)) and request["kind"] != "speech":
            needs_frames = any(c["source"]["kind"] == "render" for c in items)
            if not needs_frames or self.conditioner.frame_source is not None:
                fresh = self.conditioner.input_fresh(request, lock, remember=remember)
        try:
            return replace(binding_status(request, entry, self.store, self.capabilities, input_fresh=fresh, here=here), base=base)
        except ConditioningUnavailable as e:
            st = binding_status(request, entry, self.store, self.capabilities, here=here)
            return replace(st, reason=str(e), inputs_unchecked=True, base=base)

    def _unready(self, request: Mapping[str, Any], lock: LockDirectory, *, fetch: bool) -> str | None:
        """Why a thing or a step of it has to wait though its own inputs are bound. Nothing is made of what is stale: the steps under it may be of
        another picture than the one that is picked now, and their parts of one person would be two people's. And nothing is bought from an input
        that a recipe of the same thing takes as well before that recipe was done with it as it is now: it costs nothing, and says what can't be
        used. ``fetch``: what isn't here is fetched, since only what is here is known to be stale."""
        own, sources = request.get("for", request["id"]), [i["source"] for i in made.sources(request)]
        steps, here = {r["id"]: r for r in self.chain if r.get("for") == own and r["id"] != request["id"]}, lock.header_path.is_file()
        now = lambda i: self.status(steps[i], lock, hydrate_missing=fetch, remember=fetch)  # noqa: E731
        for i in sorted(under(request["id"], depends_on({"requests": self.chain}))) if steps and here else ():
            if i in steps and (st := now(i)).status == S_STALE:
                return f"nothing is made of what is of before a change ({st.reason}): take it again or accept it. {i} is stale: {self.typed(lock.path)} --renew {own}"
        above = depends_on({"requests": self.chain})
        for i, s in steps.items() if request["kind"] != made.KIND else ():
            if request["id"] in under(i, above):
                continue  # it is made of what is bought here
            if s["kind"] == made.KIND and any(x["source"] in sources for x in made.sources(s)) and not (here and lock.read_asset(i) and now(i).status != S_STALE):
                return f"{i} is made of the same input and comes first: it costs nothing, and says whether that can be used"
        return None

    def _prepare(self, request: dict, lock: LockDirectory, project: str, scene: str, *, regenerate: bool, persist: bool, renew: bool = False,
                 shows: Iterable[tuple[str, str]] = (), bound_before: Mapping[str, str] = {},
                 refused: frozenset[str] = frozenset()) -> Outcome | tuple[L.Reservation, Adapter]:
        rid, kind = request["id"], request["kind"]
        st = self.status(request, lock, hydrate_missing=persist, remember=persist)
        anew = regenerate  # nothing that is paid for already answers
        if refused:  # another take in place of these: only while one of them is what is bound, by the very read that the write will name
            regenerate = self._replaceable(st) and st.entry["blob"] in refused
        if st.status == LOCK_BLOB_MISSING and (regenerate or renew):  # what is replaced needn't be here
            st = self.status(request, lock, hydrate_missing=False, remember=persist, here=False)
            anew = regenerate = regenerate or (st.status == S_LOCKED and kind == made.KIND)  # its recipe makes it once more, which costs nothing
            if st.status == S_LOCKED and not regenerate:  # nothing about it has changed: only its file is lost, and another costs
                return Outcome(rid, "rejected", LOCK_BLOB_MISSING, f"{st.entry['blob']} is neither here nor in the remote, and it is what was asked for: --regenerate {rid} has another made")
        if st.status in S_REJECTED:
            return Outcome(rid, "rejected", st.status, st.reason)
        if st.entry is not None and st.status == S_PLACEHOLDER and not regenerate:  # bound as a step; it is here, and paid for
            return Outcome(rid, "candidate", blob=st.entry["blob"], tier=st.entry.get("tier"), message=st.reason + "; no call")
        if kind == "speech":
            if st.status == S_LOCKED and not regenerate:
                return Outcome(rid, "locked", blob=st.entry["blob"], tier="final")
            tier = "final"
        else:
            if st.status == S_STALE and not (regenerate or renew):
                return Outcome(rid, "stale", STALE_CONDITIONING, st.reason + "; regenerate or accept")
            again = regenerate or (renew and st.newer and kind == made.KIND)  # a purchase isn't made again for new wording
            if st.status == S_LOCKED and not again and not st.draft_bound:
                return Outcome(rid, "locked", blob=st.entry["blob"], tier=st.entry.get("tier"),
                               message="a newer recipe or wording is there; it stands until it is renewed" if st.newer else "")
            tier = request.get("tier", "final")
        spec = made.call_spec(request)
        model = self.models.get((spec["provider"], spec["model"]))
        adapter = self.adapters.get((spec["provider"], spec["model"]))
        if model is None or adapter is None:
            return Outcome(rid, "skipped", message=f"no adapter for {spec['provider']} {spec['model']} here", tier=tier)
        if adapter.account_label is None:
            raise ConfigError(f'no account label for {spec["provider"]}: set "accounts" in {self.home / "config.json"}')
        if kind == "speech" and (spec.get("timestamps") == "forced_alignment" or not model.capabilities.provider_timestamps):
            from .align.lexicon import unspeakable  # standard library only

            bad = unspeakable(spec["text"])
            if bad:  # forced alignment would have to invent their timing: refused before anything is reserved
                return Outcome(rid, "refused", message=f"forced alignment cannot time {', '.join(map(repr, bad[:5]))}; "
                               "nothing reserved", tier=tier)
        model_caps = model.capabilities
        rendition = caps.effective_rendition(model_caps, request, tier)
        waiting = self._unbound_shown(shows, lock, bound_before)
        if waiting is not None:  # frozen now, the frame would be the clip's plate (C6-D10)
            return Outcome(rid, "waiting", message=f"its conditioning frame shows {waiting}, which was not bound when "
                           "the frames were built; build again once it is", tier=tier)
        if (why := self._unready(request, lock, fetch=persist)) is not None:
            return Outcome(rid, "waiting", message=why, tier=tier)
        try:
            marks = []
            pins = self.conditioner.freeze(request, model_caps, lock, persist=persist, collect=marks if persist else None)
        except ConditioningUnavailable as e:
            return Outcome(rid, "waiting", message=str(e), tier=tier)
        if persist and pins and self.remote is not None:
            try:  # frozen inputs are pushed when they are made
                push(self.store, self.remote, dict.fromkeys(p["blob"] for p in pins))
            except RemoteError as e:
                return Outcome(rid, "error", message=f"frozen conditioning not durable in the remote: {e}", tier=tier)
        if persist:
            inputs = self.conditioner.sent(pins, request, model_caps, tier, lock)
        else:
            inputs = [Input(p["role"], p["kind"], p["key"], p["blob"], p["blob"], p.get("width"), p.get("height"),
                            p.get("frame"), p.get("index")) for p in pins]
        for i in inputs if kind != made.KIND and (model_caps.takes or model_caps.most_bytes) else ():
            if self.store.has(i.sent) and (why := caps.unfit(model_caps, _begins(at := self.store.get(i.sent)), at.stat().st_size)):
                return Outcome(rid, "refused", message=f"{spec['provider']} would not take its {i.role}: {why}. Nothing was sent", tier=tier)
        rhash = request_hash(request)
        entry = st.entry if kind != made.KIND else None
        extra = {k: request[k] for k in ("asked", "approve") if k in request}
        call = Call("", kind, tier, spec, rendition, tuple(inputs), tuple(marks))
        est = adapter.reserve_estimate(call)
        call_json = call.as_json()
        del call_json["client_request_id"]
        return L.Reservation(
            project=project, scene=scene, asset=rid, tier=tier, kind=kind,
            provider=spec["provider"], model=spec["model"], account=adapter.account,
            account_label=adapter.account_label, request_hash=rhash,
            submission_hash=submission_hash(rhash, tier, rendition, [p["blob"] for p in pins]),
            rendition=rendition, identity=request_identity(request), call=call_json,
            cap=cap_for(request, tier),
            floor=entry["provenance"].get("attempts", entry["provenance"]["attempt"]) if entry is not None and entry["tier"] == tier else 0,
            estimate=(est.amount, est.unit), lock_dir=str(lock.path.resolve()),
            lock_base=st.base,
            needs_go_ahead=kind in caps.TIERED and tier == "final",
            takes=request.get("takes", 1), extra=extra or None,
            max_in_flight=model.max_in_flight, one_by_one=model.one_by_one, regenerate=anew, max_processing_s=model.max_processing_s,
            refused=refused,
        ), adapter

    def materialize(
        self,
        manifest: Mapping[str, Any],
        lock_dir: str | os.PathLike[str],
        *,
        ids: Iterable[str] | None = None,
        kinds: Iterable[str] | None = None,
        regenerate: bool = False,
        renew: bool = False,
        bound_before: Mapping[str, str] | None = None,
    ) -> Report:
        """Make what the manifest needs. ``regenerate`` asks for a new take of each of ``ids``.

        A step (``for``) is needed only while its thing isn't bound, so a thing that stands costs nothing when its chain
        gets another step; or while another thing that isn't there yet is made from it (``_lent``). ``renew`` goes down each
        thing of ``ids``: what is stale or missing among its steps is bought
        or made again, and recipes that are newer; a step waits until those before it are bound anew.

        ``bound_before``: the lock directory's bindings (asset id -> blob, ``bindings``) when the
        frame source's package was built (default: as this call starts). A request whose
        conditioning frame shows a clip bound, or bound to another take, since then waits: the
        package shows that clip's plate or the other take."""
        manifest = self._validate(manifest)
        ids = set(ids) if ids is not None else None
        kinds = set(kinds) if kinds is not None else None
        if (regenerate or renew) and not ids:
            raise UsageError(f"--{'regenerate' if regenerate else 'renew'} names the assets to take again")
        if renew and kinds is not None:
            raise UsageError("--renew goes down a thing's steps in their order, whatever their kind: without --kind")
        if regenerate and renew:
            raise UsageError("--regenerate takes again exactly what is named, --renew what is stale under it: one of them")
        known = {r["id"] for r in manifest["requests"]}
        if ids and ids - known:
            raise UsageError(f"not in the manifest: {', '.join(sorted(ids - known))}")
        project, scene = manifest["project"], manifest["scene"]
        self.scope(project, scene, lock_dir)
        self._own_names(manifest, lock_dir)
        before = dict(bound_before) if bound_before is not None else bindings(lock_dir)
        kind_of = {r["id"]: r["kind"] for r in manifest["requests"]}
        shows: dict[str, list[str]] = {}
        if kinds is None or kinds - {"speech"}:
            shows = self.shows(manifest)
            self.check_cycles(manifest, shows)  # before any frame is frozen and any reservation
        report = self.walk()
        self.conditioner.declared = kind_of
        lock = LockDirectory.create(lock_dir, project, scene)
        if regenerate:
            manifest = self._unjudged(manifest, lock, ids)
        order = self.chain = topo_order(manifest, shows)
        self.chain_of = project, scene
        deps = depends_on(manifest, shows)
        renewed = self._renewed(manifest, ids or (), deps) if renew else set()
        standing = {} if renew else self._standing(order, lock, project, scene, report, ids, kinds, regenerate)
        open_: set[str] = set()  # of what is renewed: not bound anew yet

        def asked(r: Mapping[str, Any]) -> bool:
            if ids is not None and r["id"] not in ids and r["id"] not in renewed and (regenerate or r.get("for") not in ids):
                return False  # a thing that is named is named with its steps
            return not (r["id"] in standing or (r.get("for") in standing and (ids is None or r["id"] not in ids)))

        lent = set() if regenerate else self._lent(order, lock, asked)
        for request in order:
            rid, left_out = request["id"], []
            if kinds is not None and request["kind"] not in kinds or not (asked(request) or rid in lent):
                continue
            before_it = open_ & set(deps[rid])
            if before_it:
                open_.add(rid)
                report.add(Outcome(rid, "waiting", message=f"{', '.join(sorted(before_it))} is to be bound anew first"))
                continue
            if regenerate:
                request, left_out = self._on_what_is_there(request, lock, ids)
            o = self._materialize_one(request, lock, project, scene, regenerate=regenerate, renew=rid in renewed,
                                      shows=[(b, kind_of[b]) for b in shows.get(rid, ())], bound_before=before)
            if request["kind"] == made.KIND:
                o = self._fitted(o, request, order, lock, project, scene, report, regenerate=regenerate, renew=rid in renewed,
                                 may=lambda s: (kinds is None or s["kind"] in kinds) and (asked(s) or s["id"] in lent))
                if o.called and o.outcome == "locked" and RECIPES[request["recipe"]["name"]].yields and self.show_taken:
                    self.show_taken(lock, rid)
            if left_out:
                o.message = f"{o.message + '; ' if o.message else ''}without {' and '.join(left_out)}, which it can do without: --renew {rid} gets it"
            report.add(o)
            if rid in renewed and o.outcome not in ("locked", "adopted"):
                open_.add(rid)
        return report

    @staticmethod
    def _unjudged(manifest: Mapping[str, Any], lock: LockDirectory, ids: Iterable[str] = ()) -> dict:
        """What is asked for, past every judge (``RecipeSpec.yields``) that a chain got after something was made of it: what would have been judged is
        the source of all that goes by the judge's word. It is one chain for all who walk it: a step in its middle that looked for the judge would wait
        for ever, and what is of another picture than now would not be known as that."""
        if not lock.header_path.is_file():
            return dict(manifest)
        requests, deps = manifest["requests"], depends_on(manifest)
        there = {r["id"] for r in requests if lock.read_asset(r["id"]) is not None}
        made_of = {x for i in there for x in under(i, deps)}
        judges = {r["id"]: next(i["source"] for i in r["inputs"] if i["role"] == "picture") for r in requests
                  if r["kind"] == made.KIND and RECIPES[r["recipe"]["name"]].yields and r["id"] in made_of - there - set(ids)}

        def past(source: dict) -> dict:
            while "scope" not in source and source.get("id") in judges:
                source = judges[source["id"]]
            return source

        return {**manifest, "requests": [{**r, **{k: [{**i, "source": past(i["source"])} for i in r[k]] for k in ("inputs", "conditioning") if r.get(k)}}
                                         for r in requests if r["id"] not in judges]}

    def _on_what_is_there(self, request: dict, lock: LockDirectory, ids: Iterable[str] = ()) -> tuple[dict, list[str]]:
        """A thing that stands, as its recipe can be asked for it without a purchase: its chain may have got a step since, whose result the recipe
        can do without, and that nobody has asked for here. Such an input is left out; which were, is told. Nothing is left out of a thing that isn't
        there yet, or that had such an input the last time, or whose author named its inputs himself (no ``asked``): that waits."""
        entry = lock.read_asset(request["id"]) if request["kind"] == made.KIND and "asked" in request and lock.header_path.is_file() else None
        if entry is None or entry["kind"] != made.KIND:
            return request, []
        takes, had = RECIPES[request["recipe"]["name"]].inputs, {i["role"] for i in entry["inputs"]}
        off = [i for i in request["inputs"] if takes[i["role"]][1] == 0 and i["role"] not in had and "id" in (s := i["source"]) and "scope" not in s
               and s["id"] not in ids and lock.read_asset(s["id"]) is None]
        return ({**request, "inputs": [i for i in request["inputs"] if i not in off]} if off else request), [i["source"]["id"] for i in off]

    def _own_names(self, manifest: Mapping[str, Any], lock_dir: str | os.PathLike[str]) -> None:
        """An id is a scene's or the project's, never both (``ASSET_SCOPE_CONFLICT``), and an asset of the project takes
        no frame of a scene, which another scene doesn't have."""
        script = Path(os.path.realpath(lock_dir)).with_suffix(".py")
        own = assets_script(self.project.root)
        if own is not None and os.path.realpath(own) == str(script):
            for r in manifest["requests"]:
                if any(c["source"]["kind"] == "render" for c in made.sources(r)):
                    raise UsageError(f"{r['id']} is an asset of the project and is made from a frame of a scene: put the "
                                     "picture into the store and give its blob")
            return
        held = LockDirectory(lock_dir)
        ids = {r["id"] for r in manifest["requests"]} | set(held.asset_ids() if held.header_path.is_file() else ())
        refuse_shadowed(ids, script, self.project.root)

    def _standing(self, order: list[dict], lock: LockDirectory, project: str, scene: str, report: Report,
                  ids: set[str] | None, kinds: set[str] | None, regenerate: bool) -> dict[str, Outcome]:
        """The things whose steps are not to be touched, each with its outcome in the report: bound here (as it stands, or
        stale), or made by another worktree for the same words, whose entry is adopted or whose candidate awaits approval.
        Asked before any step, so that a chain which was written anew buys nothing for a thing that is there."""
        out: dict[str, Outcome] = {}
        manifest = {"requests": order}
        for r in order:
            rid = r["id"]
            steps = [s for s in order if s.get("for") == rid]
            if r["kind"] != made.KIND or not steps:
                continue
            if ids is not None and not ({rid} | {s["id"] for s in steps}) & ids:
                continue
            if regenerate:
                continue
            st = self.thing_status(manifest, r, lock, hydrate_missing=not self.readonly)
            if st.status in S_REJECTED:
                o = Outcome(rid, "rejected", st.status, st.reason)
            elif st.status == S_STALE:
                bought = [c for s in steps if (c := self._price(s.get("spec", {}))) and self.status(s, lock, hydrate_missing=False).status != S_LOCKED]
                costs = f", for {format(sum(map(Decimal, bought)), 'f')} USD" if bought else ""
                o = Outcome(rid, "stale", STALE_CONDITIONING, f"{st.reason}; what was made before stands until you say otherwise. Renew it{costs}: {self.typed(lock.path)} --renew {rid}. Or accept it as it is")
            elif st.status == S_PLACEHOLDER and st.entry is not None:  # it was bound as a step, and needs a name now
                o = Outcome(rid, "candidate", blob=st.entry["blob"], message=st.reason + "; no call")
            elif st.status == S_LOCKED:
                o = Outcome(rid, "locked", blob=st.entry["blob"],
                            message="a newer recipe or wording is there; it stands until it is renewed" if st.newer else "")
            else:
                row = self._made_elsewhere(r, project, scene, lock)
                if row is None:
                    continue
                if kinds is not None and made.KIND not in kinds:  # asked for other kinds alone: it stands all the same
                    out[rid] = self._outcome(row)
                    continue
                found = {"blob": row.blob, "size": row.size, "media": row.media, "approval": {"blob": row.blob}}
                self._hydrate_entry(found)
                try:
                    honour_entry(found, self.store)
                except MaterializerError as e:
                    out[rid] = report.add(Outcome(rid, "rejected", e.code, f"made elsewhere, and its files can't be had now: {e.message}",
                                                  attempt=row.client_request_id, blob=row.blob))
                    continue
                o = (self._adopt(row, lock, st.base) if row.state == L.LOCKED else
                     self._awaits(row, "a candidate awaits approval; no call (--renew for another)"))
            out[rid] = o
            if (ids is None or rid in ids) and (kinds is None or made.KIND in kinds):
                report.add(o)
        return out

    def _lent(self, order: list[dict], lock: LockDirectory, asked: Callable[[Mapping[str, Any]], bool]) -> set[str]:
        """The steps of another thing that what is still to be made is made from, and that aren't bound here: a person in another
        coat is drawn from her own picture, though she herself stands already or nobody asked for her."""
        here = set(lock.asset_ids()) if lock.header_path.is_file() else set()
        deps, whose = depends_on({"requests": order}), {r["id"]: r.get("for") for r in order}
        out: set[str] = set()
        for r in reversed(order):
            rid = r["id"]
            if rid not in here and (rid in out or asked(r)):
                out |= {d for d in deps[rid] if d not in here and whose[d] is not None and (rid in out or whose[d] != (whose[rid] or rid))}
        return out

    def _standing_ids(self, order: list[dict], lock: LockDirectory, project: str, scene: str) -> set[str]:
        """The things that ``_standing`` would find, found without a write or a fetch (for ``plan``)."""
        out = set()
        for r in order:
            if r["kind"] != made.KIND or not any(s.get("for") == r["id"] for s in order):
                continue
            entry = lock.read_asset(r["id"]) if lock.header_path.is_file() else None
            if entry is not None or self._made_elsewhere(r, project, scene, lock) is not None:
                out.add(r["id"])
        return out

    def _made_elsewhere(self, request: Mapping[str, Any], project: str, scene: str, lock: LockDirectory) -> L.Row | None:
        """The latest attempt of a thing, bound in another checkout or awaiting approval, that was made for the same words
        and isn't stale for this one. A thing that says no words, or other words than that attempt, is found by its exact
        inputs, once its steps are here."""
        if "asked" not in request:
            return None
        rows = self.ledger.find("project = ? AND scene = ? AND asset = ? AND kind = ? AND state IN (?, ?)",
                                (project, scene, request["id"], made.KIND, L.LOCKED, L.DELIVERED))
        inner = self.conditioner.input_fresh(request, lock, remember=False)

        for row in sorted(rows, key=lambda r: (r.state == L.LOCKED, r.id), reverse=True):
            if row.approval is not None and row.approval["by"] == ON_DELIVERY:
                continue
            entry = self._entry(row, row.approval or {"by": "nobody yet", "at": row.delivered_at, "blob": row.blob})
            same = same_asking(request, entry)

            def fresh(i: int, pin: Mapping[str, Any]) -> bool:
                try:
                    return inner(i, pin)
                except (ConditioningUnavailable, MaterializerError):  # not here yet: the words alone say whether it will be
                    return same

            # Whether its files can be had now is another question: one that can't is no reason to buy its steps again.
            if binding_status(request, entry, self.store, self.capabilities, input_fresh=fresh, here=False).status == S_LOCKED:
                return row
        return None

    def thing_status(self, manifest: Mapping[str, Any], request: Mapping[str, Any], lock: LockDirectory, *,
                     hydrate_missing: bool = True) -> BindingStatus:
        """A thing's status with its steps': it is stale when one of its steps that is bound here is."""
        st = self.status(request, lock, hydrate_missing=hydrate_missing)
        if st.status != S_LOCKED:
            return st
        for s in manifest["requests"]:
            if s.get("for") != request["id"]:
                continue
            its = self.status(s, lock, hydrate_missing=False)
            if its.status == S_STALE:
                return replace(st, status=S_STALE, reason=f"its step {s['id']}: {its.reason}")
            if its.newer:
                st = replace(st, newer=True)
        return st

    @staticmethod
    def _renewed(manifest: Mapping[str, Any], ids: Iterable[str], deps: Mapping[str, list[str]]) -> set[str]:
        """The things that are named and the steps of each."""
        return {x for i in ids for x in (i, *(s for s in under(i, deps) if _step_of(manifest, s) == i))}

    def _materialize_one(self, request: dict, lock: LockDirectory, project: str, scene: str, *, regenerate: bool, renew: bool = False,
                         shows: Iterable[tuple[str, str]] = (), bound_before: Mapping[str, str] = {}) -> Outcome:
        o = self._take_one(request, lock, project, scene, regenerate=regenerate, renew=renew, shows=shows, bound_before=bound_before)
        # Several takes to choose from are one call after another; the reservation says when there are enough, those that an earlier run asked for too.
        for _ in range(request.get("takes", 1) - 1):
            if regenerate or o.outcome != "candidate":
                break
            more = self._take_one(request, lock, project, scene, regenerate=False, renew=renew, shows=shows, bound_before=bound_before)
            if more.outcome == "candidate" and not more.called:
                break
            o = more
        return o

    def _fitted(self, o: Outcome, request: dict, order: list[dict], lock: LockDirectory, project: str, scene: str, report: Report, *,
                regenerate: bool, renew: bool, may: Callable[[Mapping[str, Any]], bool]) -> Outcome:
        """What came of a thing whose recipe named an input that it can't use (``Failed.unfit``). Where that is a take of a bought step of its own that
        nobody chose, the step is asked for again as if that take weren't bound, and the recipe runs again: until it can, or the ledger permits no more.
        Everything that keeps a paid take or a person's word is the ordinary path's (``_prepare``, ``Ledger.reserve``), told which blobs are refused.
        The ledger has which were, so a run that was cut short goes on where it was; a clone with a ledger of its own counts anew, up to the step's cap.
        A recipe that ``yields`` takes what there is in the end, and what is wrong with that is said."""
        from .looks import where  # it imports this module

        rid, steps, deps = request["id"], {r["id"]: r for r in order}, depends_on({"requests": order})
        whose, yields = request.get("for", rid), RECIPES[request["recipe"]["name"]].yields

        def all_the_same(its: str, why: str) -> Outcome:
            self.say(f"{its} is used all the same: {why}. For another: {self.typed(lock.path)} --regenerate {its}, and then --renew {whose}")
            recipe = request["recipe"]
            return self._materialize_one({**request, "recipe": {**recipe, "parameters": {**recipe["parameters"], yields: True}}}, lock, project, scene,
                                         regenerate=regenerate, renew=renew)

        while o.outcome == "failed" and (row := self.ledger.find("client_request_id = ?", (o.attempt,))[0]).extra and "unfit" in row.extra:
            why, role = o.message, row.extra["unfit"]
            source = next(i["source"] for i in request["inputs"] if i["role"] == role)
            step = steps.get(source.get("id")) if "scope" not in source else None
            if (step is None or step.get("for") != whose or step["kind"] == made.KIND or "seed" in step["spec"] or step.get("approve") != "on-delivery"
                    or (st := self.status(step, lock)).entry is None):
                self.say(f"{rid}: failed, {why}")  # the author's own
                return o
            its = step["id"]
            old = next((r for r in order if r["id"] in {its, *under(its, deps)} and self.status(r, lock).status == S_STALE), None)
            if yields and old is None and (not self._replaceable(st) or not may(step)):
                return all_the_same(its, why)
            if old is not None or not self._replaceable(st) or not may(step):
                self.say(f"{rid}: failed, {why}")
                if old is not None:  # what is stale waits for the author, and so does whatever would be bought from it
                    again = dict.fromkeys((old.get("for", old["id"]), whose))
                    return replace(o, message=f"{why}. {old['id']} is stale: {self.typed(lock.path)} --renew {' '.join(again)}")
                return replace(o, message=f"{why}. Another {its} may do: {self.typed(lock.path)} --regenerate {its} {rid}")
            refused = frozenset(i["blob"] for r in self.ledger.find("project = ? AND scene = ? AND asset = ? AND state = ? AND request_hash = ?",
                                                                    (project, scene, rid, L.FAILED, row.request_hash))
                                if (r.extra or {}).get("unfit") == role for i in r.call["inputs"] if i["role"] == role)
            if st.entry["blob"] in refused:  # else another was bound since, and is tried
                take = st.entry["provenance"]["attempt"]
                self.say(its + (f", take {take}," if take > 1 else "") + f" can't be used: {why}")
            got = self._take_one(step, lock, project, scene, regenerate=regenerate, renew=False, shows=(), bound_before={}, refused=refused)
            if got.outcome == "unfit" and yields:
                return all_the_same(its, f"{why}. {got.message}")
            if got.outcome == "unfit":
                return self._none_fits(o, rid, step, deps, steps, lock, got.message)
            report.outcomes[:] = [x for x in report.outcomes if x.asset != its] + [got]
            # Whatever came of it, the recipe is run on what is bound now, if that is another: somebody may have chosen one meanwhile.
            if got.outcome not in ("locked", "adopted") and lock.snapshot_asset(its)[1] == st.base:
                then = (f"another take of it is paid for: {self.command} approve {its} {got.blob} {where(lock.path)}" if got.code == LOCK_WRITE_PENDING
                        else "another take of it isn't there yet")
                return Outcome(rid, "waiting", message=f"{its} can't be used ({why}), and {then}", tier=o.tier)
            o = self._materialize_one(request, lock, project, scene, regenerate=regenerate, renew=renew)
        return o

    @staticmethod
    def _replaceable(st: BindingStatus) -> bool:
        """Whether a bound step may be taken again unasked: it is what a call would be made for now, and no person approved or accepted it."""
        return (st.status == S_LOCKED and not st.newer and st.entry["approval"]["by"] == ON_DELIVERY and not st.entry.get("accepted"))

    def _none_fits(self, o: Outcome, rid: str, step: Mapping[str, Any], deps: Mapping[str, list[str]], steps: Mapping[str, dict],
                   lock: LockDirectory, spent: str) -> Outcome:
        """The failure of a thing for which no more takes of ``step`` are asked for, with where to look and what to type."""
        its, typed = step["id"], self.typed(lock.path)
        self.say(f"{rid}: failed, as no take of {its} can be used")
        beneath = [i for i in steps if i in under(its, deps) and steps[i].get("for") == rid]
        again = [i for i in beneath if steps[i].get("approve") == "on-delivery"]
        if step["kind"] == "skeleton":
            picture = next((i for i in beneath if steps[i]["kind"] == "image" and i not in again), None)
            mesh = next((i for i in beneath if steps[i]["kind"] == "mesh"), None)
            body = (steps[rid].get("form") or {}).get("card")
            pose = {"four-legged": "four legs long enough to see a gap between every pair, down to the feet",
                    "bird": "two legs with a gap down to the feet and the beak clear of the breast",
                    "songbird": "two legs with a gap down to the feet and the beak clear of the breast",
                    "fish": "fins spread clear of the body and the tail extended",
                    "snake": "the whole body uncoiled, head to tail"}.get(body, "arms away from the sides and a gap between the legs")
            if not (steps[rid].get("form") or {}).get("lands", True):
                pose = "both wings spread clear of the body, from shoulder to tip"
            self.say(f"{rid}: parts may be hidden or grown together. Look for {pose}; head and any tail clear of the body.")
            if self.show_unfit:
                self.show_unfit(lock, rid, picture, mesh)
            if picture:
                self.say(f'If none will do, change the description to ask for "{pose}" and run the script through {self.command} run again.')
            else:
                self.say("Separate those parts in the source file and run again.")
            self.say(f"Then renew from the new input:\n  {typed} --renew {rid}")
        said = [f"{o.message}. {spent}",
                "The fault may be in what they are made from" + (f", {' and '.join(beneath)}: look there for what is hidden, missing or grown together" if beneath else ""),
                f"For another {again[0] if again else its}: {typed} --regenerate {' '.join([*again, its, rid])}"]
        if chosen := [i for i in beneath if steps[i]["kind"] == "image" and i not in again]:
            said.append(f"For another {chosen[0]}: approve one, then {typed} --renew {rid}")
        return replace(o, message=". ".join(said))

    def _take_one(self, request: dict, lock: LockDirectory, project: str, scene: str, *, regenerate: bool, renew: bool,
                  shows: Iterable[tuple[str, str]], bound_before: Mapping[str, str], refused: frozenset[str] = frozenset()) -> Outcome:
        """One request up to its outcome. ``refused``: another take is asked for in place of these blobs, which what is made from them can't use."""
        prepared = self._prepare(request, lock, project, scene, regenerate=regenerate, renew=renew, persist=True, shows=shows,
                                 bound_before=bound_before, refused=refused)
        if isinstance(prepared, Outcome):
            return prepared
        r, adapter = prepared
        failed = self._not_created.get((project, scene, r.asset, r.tier), 0)
        if failed >= NOT_CREATED_PER_INVOCATION:
            return Outcome(r.asset, "refused", ATTEMPT_CAP_EXCEEDED,
                           f"{r.asset} ({r.tier}): {failed} proven non-creation(s) in this invocation; rerun to try again",
                           tier=r.tier)
        deadline = time.monotonic() + self.wait_s
        while True:
            if (lacks := getattr(adapter, "lacks", None)) and isinstance(self.ledger.reserve(r, dry_run=True), L.Would):
                try:
                    how, why = "refused", lacks(r.model)
                except Exception as e:  # noqa: BLE001 - it can't be asked now
                    how, why = "error", f"{type(e).__name__}: {e}"
                if why is not None:
                    self.say(f"{r.asset}: {how}, {' '.join(why.split())[:300]}")
                    return Outcome(r.asset, how, message=f"{why}; nothing was sent, and no attempt is used up: run again", tier=r.tier)
            faults.point("reserve:before")
            res = self.ledger.reserve(r)
            if not isinstance(res, L.Busy) or time.monotonic() >= deadline:
                break
            time.sleep(self.poll_interval)
        if isinstance(res, L.Refused):
            return Outcome(r.asset, "refused", res.code, res.message, tier=r.tier)
        if isinstance(res, L.Unfit):
            return Outcome(r.asset, "unfit", tier=r.tier, message=f"{res.takes} take{'s' if res.takes > 1 else ''} of {r.asset} {'were' if res.takes > 1 else 'was'} refused"
                           + (f", and attempt_cap= allows {res.cap}: raise it for more" if res.cap is not None else ""))
        if isinstance(res, L.Busy):
            return Outcome(r.asset, "busy", message=f"{res.in_flight} requests in flight on {r.account}", tier=r.tier)
        if isinstance(res, L.Adopt):
            if res.row.approval["by"] == ON_DELIVERY and request.get("approve") != "on-delivery":
                return Outcome(r.asset, "candidate", message="was bound as a step, approved by nobody by name; no call",
                               tier=r.tier, attempt=res.row.client_request_id, blob=res.row.blob)
            return self._adopt(res.row, lock, r.lock_base)
        if isinstance(res, L.Candidate) and _policy(res.row) is None:
            return self._awaits(res.row, "a candidate awaits approval; no call (--regenerate for a new take)")
        outcome = self._drive(res.row.id, wait=True, submit=isinstance(res, L.New))
        row = self.ledger.get(res.row.id)
        if isinstance(res, L.New) and row.submitted_at is not None and not row.not_created:
            outcome.called = True  # this invocation sent it, whatever came of it (C6-D11's paid_this_run)
        if row.state == L.LOCKED and not isinstance(res, L.New):
            # Locked by the invocation we waited on: if its entry went to another checkout,
            # adopt it here, over the entry this run's decision was made on (r.lock_base) only.
            # After its own lock write an invocation never adopts: that write was the decision.
            here = str(lock.path.resolve())
            if not self.ledger.writes("attempt = ? AND kind = 'lock' AND status = ? AND lock_dir = ?", (row.id, L.DONE, here)):
                return self._adopt(row, lock, r.lock_base)
        return outcome

    def _price(self, spec: Mapping[str, Any]) -> str | None:
        """What a call costs by its provider's list, in dollars, where that is known before."""
        known = self.capabilities.get((spec.get("provider"), spec.get("model")))
        return caps.price(known, spec) if known is not None else None

    def then_bought(self, asset: str) -> str:
        """What is bought once a picture of a thing is picked, and for how much: whoever picks says yes to it."""
        whose = next((r.get("for") for r in self.chain if r["id"] == asset), None)
        steps = [(r, c) for r in self.chain if whose is not None and r.get("for") == whose and (c := self._price(r.get("spec", {})))]
        if not steps:
            return ""
        lacks = dict.fromkeys(filter(None, (a.lacks(r["spec"]["model"]) for r, _ in steps if hasattr(a := self.adapters.get((r["spec"]["provider"], r["spec"]["model"])), "lacks"))))
        total = format(sum(Decimal(c) for _, c in steps), "f")
        return f"from the one you take {' and '.join(dict.fromkeys(r['spec']['provider'] for r, _ in steps))} makes {' and '.join(r['id'] for r, _ in steps)}, for {total} USD in all" + "".join(f"; but {why}" for why in lacks)

    def plan(self, manifest: Mapping[str, Any], lock_dir: str | os.PathLike[str], renew: Iterable[str] = ()) -> list[dict]:
        """Status of each request and what a run would do, with no side effect. ``renew``: the things that a renewal is asked for; what waits
        for a step that is taken again first says what it will cost then."""
        manifest = self._validate(manifest)
        self.scope(manifest["project"], manifest["scene"], lock_dir, record=False)
        lock = LockDirectory(lock_dir)
        exists = lock.header_path.is_file()
        shows = self.shows(manifest)
        ring = set(find_cycle(depends_on(manifest, shows)) or ())
        bound_now = bindings(lock_dir) if exists else {}
        kinds = {r["id"]: r["kind"] for r in manifest["requests"]}
        out = []
        self.conditioner.declared = kinds
        order = self.chain = topo_order(manifest, {} if ring else shows)
        self.chain_of = manifest["project"], manifest["scene"]
        standing = self._standing_ids(order, lock, manifest["project"], manifest["scene"]) if exists or self.ledger.find() else set()
        deps = depends_on(manifest, shows)
        if unknown := sorted(set(renew) - set(kinds)):
            raise UsageError(f"no such asset(s) in the manifest: {', '.join(unknown)}")
        renewed, open_ = self._renewed(manifest, renew, deps), set()
        lent = self._lent(order, lock, lambda r: r["id"] not in standing and r.get("for") not in standing)
        for request in order:
            rid = request["id"]
            if request.get("for") in standing and rid not in lent and rid not in renewed:
                out.append({"id": rid, "kind": request["kind"], "status": "STEP", "would": "nothing"})  # its thing stands
                continue
            st = self.status(request, lock, hydrate_missing=False, remember=False) if exists else binding_status(request, None, self.store, self.capabilities)
            item: dict[str, Any] = {"id": rid, "kind": request["kind"], "status": st.status}
            if st.draft_bound:
                item["diagnostic"] = "DRAFT_ASSET_BOUND"
            if st.inputs_unchecked:
                item["inputs_unchecked"] = True
            if rid in ring:  # what materialize refuses before anything is frozen or reserved
                out.append(dict(item, would="refused", code=CONDITIONING_CYCLE))
                continue
            try:
                prepared = Outcome(rid, "waiting") if rid in renewed and open_ & set(deps[rid]) else self._prepare(
                    request, lock, manifest["project"], manifest["scene"], regenerate=False, persist=False, renew=rid in renewed,
                    shows=[(b, kinds[b]) for b in shows.get(rid, ())], bound_before=bound_now)
            except MaterializerError as e:  # a fresh clone: what it is made from is in the remote, which a plan doesn't fetch from
                if e.code != LOCK_BLOB_MISSING:
                    raise
                prepared = Outcome(rid, "waiting", e.code, e.message)
            if isinstance(prepared, Outcome):
                item["would"] = prepared.outcome
                if prepared.outcome in ("waiting", "refused") and (costs := self._price(request.get("spec", {}))):
                    item["estimate"] = {"amount": costs, "unit": "USD"}  # what it will cost once what it waits for is there
                if prepared.code:
                    item["code"] = prepared.code
            else:
                r, _ = prepared
                res = self.ledger.reserve(r, dry_run=True)
                if isinstance(res, L.Would):
                    there = len(self.ledger.answers(r, L.DELIVERED))
                    calls = min(r.takes - there, r.cap - res.ordinal + 1)
                    item.update(would="call", tier=r.tier, attempt=res.ordinal,
                                estimate={"amount": str(Decimal(r.estimate[0]) * calls), "unit": r.estimate[1]})
                    if calls > 1:
                        item["calls"] = calls
                elif isinstance(res, L.Refused):
                    item.update(would="refused", code=res.code, tier=r.tier)
                else:
                    item.update(would=type(res).__name__.lower(), tier=r.tier)
            if rid in renewed and item["would"] not in ("locked", "adopted"):
                open_.add(rid)
            out.append(item)
        return out

    # --- records and exits ----------------------------------------------------------

    def _request(self, manifest: Mapping[str, Any], asset: str) -> dict:
        for r in self._validate(manifest)["requests"]:
            if r["id"] == asset:
                return r
        raise UsageError(f"{asset} is not in the manifest")

    def go_ahead(self, manifest: Mapping[str, Any], asset: str, by: str) -> dict:
        """Record a go-ahead for the request's final tier, bound to its request hash and final rendition."""
        request = self._request(manifest, asset)
        if request["kind"] == made.KIND:
            raise UsageError("a made step buys nothing and needs no go-ahead; its steps that are bought do")
        if request["kind"] not in caps.TIERED:
            raise UsageError(f"{request['kind']} needs no go-ahead (C6-D1)")
        model_caps = self._caps(request)
        rendition = caps.effective_rendition(model_caps, request, "final")
        rec = self.ledger.add_go_ahead(manifest["project"], manifest["scene"], asset, request_hash(request), rendition, by)
        return dict(rec, rendition=rendition)

    def candidates(self, project: str | None = None, scene: str | None = None) -> list[L.Row]:
        rows = self.ledger.find("state = ?", (L.DELIVERED,))
        return [r for r in rows if (project is None or r.project == project) and (scene is None or r.scene == scene)]

    def _attempt_with_blob(self, asset: str, blob: str, lock: LockDirectory, states: tuple[str, ...]) -> L.Row:
        header = lock.header() if lock.header_path.is_file() else None
        rows = [
            r for r in self.ledger.find(f"asset = ? AND state IN ({','.join('?' * len(states))})", (asset, *states))
            if header is None or (r.project, r.scene) == (header["project"], header["scene"])
        ]
        match = sorted((r for r in rows if r.blob == blob), key=lambda r: (states.index(r.state), r.id))
        if not match:
            named = ", ".join(sorted({r.blob for r in rows if r.blob})) or "none"
            raise MaterializerError(APPROVAL_HASH_MISMATCH, f"{asset}: no candidate has blob {blob} (candidates: {named})")
        return match[-1]

    def approve(self, asset: str, blob: str, by: str, lock_dir: str | os.PathLike[str]) -> Outcome:
        """Approve a delivered candidate by its hash and write its entry into the named checkout."""
        self.walk()
        lock = LockDirectory(lock_dir)
        held, digest = lock.snapshot_asset(asset) if lock.header_path.is_file() else (None, None)
        if held is not None and held["blob"] == blob and held["approval"]["by"] == ON_DELIVERY:
            return self._name(asset, held, digest, by, lock)
        row = self._attempt_with_blob(asset, blob, lock, (L.SUPERSEDED, L.LOCKED, L.DELIVERED))
        self.scope(row.project, row.scene, lock_dir)
        current, base = lock.snapshot_asset(asset) if lock.header_path.is_file() else (None, None)
        if row.state == L.LOCKED:  # adoption into this checkout, unless it already binds this blob
            if current is not None and current["blob"] == blob:
                return Outcome(asset, "locked", tier=row.tier, attempt=row.client_request_id, blob=blob)
            return self._adopt_named(row, by, lock, base)
        claimed = self.ledger.claim(row.id, self._journal_complete)
        if claimed is None:
            return self._outcome(row, "another process holds this attempt; try again")
        conflict = False
        if claimed.state == L.SUPERSEDED:  # a take that wasn't picked is picked after all: it was paid for
            claimed = self.ledger.transition(row.id, L.SUPERSEDED, L.DELIVERED, by=by, note="picked after another take was")
        try:
            # The journaling transaction checks the attempt is still DELIVERED and held here
            # (a rejection or another approval may have landed since the lookup); nothing is
            # written before it.
            approval = claimed.approval
            if approval is None or approval["by"] == ON_DELIVERY:  # a policy's whose write was blocked
                approval = {"by": by, "at": L.now(), "blob": blob}
            note = self._intend_lock(claimed, Path(lock_dir), base, approval, create=True)
        except L.StateConflict as e:
            conflict, note = True, f"not approved: {e}"
        finally:
            self.ledger.release(row.id)
        now = self.ledger.get(row.id)
        if conflict and now.state == L.LOCKED:  # somebody bound it meanwhile, here or elsewhere
            held, digest = lock.snapshot_asset(asset) if lock.header_path.is_file() else (None, None)
            if held is not None and held["blob"] == blob:
                return (self._name(asset, held, digest, by, lock) if held["approval"]["by"] == ON_DELIVERY else
                        Outcome(asset, "locked", tier=now.tier, attempt=now.client_request_id, blob=blob))
            return self._adopt_named(now, by, lock, base)
        return self._outcome(now, note)

    def _adopt_named(self, row: L.Row, by: str, lock: LockDirectory, base: str | None) -> Outcome:
        """A bound attempt taken into this checkout by a person, whose name replaces a policy's."""
        o = self._adopt(row, LockDirectory.create(lock.path, row.project, row.scene), base)
        if o.outcome == "adopted" and row.approval["by"] == ON_DELIVERY:
            held, digest = lock.snapshot_asset(row.asset)
            if held is not None and held["blob"] == row.blob and held["approval"]["by"] == ON_DELIVERY:
                return self._name(row.asset, held, digest, by, lock)
        return o

    def _name(self, asset: str, entry: dict, base: str | None, by: str, lock: LockDirectory) -> Outcome:
        """A person's approval of what a policy had bound as a step's result: ``entry``, as it was read with ``base``,
        stays, and its approval is theirs."""
        blob = entry["blob"]
        header = lock.header()
        self.scope(header["project"], header["scene"], lock.path)
        data = dump_bytes(validate_entry(dict(entry, approval={"by": by, "at": L.now(), "blob": blob})))
        wid = self.ledger.intend("accept", header["project"], header["scene"], asset, str(lock.path.resolve()), data, sha256_id(data), base)
        note = self._apply_write(self.ledger.writes("id = ?", (wid,))[0])
        return Outcome(asset, "error" if note else "locked", message=note, tier=entry.get("tier"), blob=blob)

    def reject(self, asset: str, blob: str, by: str, lock_dir: str | os.PathLike[str], note: str = "") -> Outcome:
        row = self._attempt_with_blob(asset, blob, LockDirectory(lock_dir), (L.DELIVERED,))
        claimed = self.ledger.claim(row.id, self._journal_complete)
        if claimed is None:
            return self._outcome(row, "another process holds this attempt; try again")
        try:
            w = self.ledger.live_write(row.id)
            if w is not None and w.status == L.PENDING:
                # An approval was journaled: finish it first, since its entry may already be on disk.
                self._apply_write(w)
                if self.ledger.get(row.id).state == L.LOCKED:
                    return self._outcome(self.ledger.get(row.id), "already approved and bound; not rejected")
            if w is not None:
                self.ledger.finish_write(w.id, L.REPLACED, f"rejected by {by}")
            row = self.ledger.transition(row.id, L.DELIVERED, L.REJECTED, by=by, note=note,
                                         rejection={"by": by, "at": L.now(), "note": note})
        finally:
            self.ledger.release(row.id)
        return self._outcome(self.ledger.get(row.id))

    def resolve(self, asset: str, outcome: str, by: str, note: str, *, client_request_id: str | None = None,
                cost: str | None = None, job: str | None = None) -> Outcome:
        """A person's ruling on an unknown outcome: ``not-created`` (FAILED), ``charged-lost`` (LOST), or ``found``: ``job`` is the
        provider's name for the job, which it was seen under there, and the result is fetched as if the reply had never been lost.

        ``charged-lost`` needs ``cost``, what the provider charged in the attempt's unit (read
        off the account): an estimate is never booked as spend.
        """
        if outcome == "charged-lost" and cost is None:
            raise UsageError("--charged-lost needs --cost: the amount the provider charged, in the attempt's unit")
        if cost is not None and (outcome != "charged-lost" or not _DECIMAL.match(cost)):
            raise UsageError("--cost is a non-negative decimal (\"0.015245\") and goes with --charged-lost")
        rows = [r for r in self.ledger.find("asset = ? AND state = ?", (asset, L.UNKNOWN))
                if client_request_id in (None, r.client_request_id)]
        if len(rows) != 1:
            raise UsageError(f"{asset}: {len(rows)} attempts with an unknown outcome match; name one with --attempt")
        row = self.ledger.claim(rows[0].id, self._journal_complete)  # decide on the row as claimed, not the lookup
        if row is None:
            return self._outcome(rows[0], "another process holds this attempt; try again")
        if row.state != L.UNKNOWN:
            self.ledger.release(row.id)
            return self._outcome(row, "no longer unknown; nothing resolved")
        rec = {"by": by, "at": L.now(), "outcome": outcome, "note": note}

        def created_nothing(fresh: L.Row) -> None:  # checked again inside the transition's transaction
            if UNUSABLE in fresh.provider_ids:
                raise UsageError(f"{asset}: the provider delivered this attempt's result (unusable); it was charged: "
                                 "--charged-lost --cost")
            if CONTESTED in fresh.provider_ids:
                raise UsageError(f"not --not-created: {self._contested(fresh)}")

        if outcome == "not-created":
            try:
                row = self.ledger.transition(row.id, L.UNKNOWN, L.FAILED, release=True, by=by, note=note, resolution=rec,
                                             not_created=1, check=created_nothing)
            except UsageError:
                self.ledger.release(row.id)
                raise
        elif outcome == "found":
            return self._found(row, job, by, note)
        elif outcome == "charged-lost":
            row = self.ledger.transition(row.id, L.UNKNOWN, L.LOST, release=True, by=by, note=note, resolution=rec,
                                         cost_amount=cost, cost_unit=row.estimate_unit)
        else:
            self.ledger.release(row.id)
            raise UsageError(f"unknown resolution {outcome!r}")
        return self._outcome(row)

    def _found(self, row: L.Row, job: str | None, by: str, note: str) -> Outcome:
        """Binds the job that a person names to an attempt whose reply was lost, once the provider knows it and no other attempt has it."""
        adapter = self.adapters.get((row.provider, row.model))
        try:
            if hasattr(adapter, "named") and (lacks := adapter.lacks(row.model)):
                raise UsageError(lacks)
            if not hasattr(adapter, "named") or adapter.account != row.account or UNUSABLE in row.provider_ids:
                raise UsageError(f"{row.asset}: a job of {row.provider} can't be bound by its name here")
            ids = adapter.named(job or "", self._view(row))
            self.ledger.transition(row.id, L.UNKNOWN, L.SUBMITTED, provider_ids={**{k: v for k, v in row.provider_ids.items() if k != CONTESTED}, **ids}, by=by, note=note)
        except Exception as e:  # noqa: BLE001 - it stays as it is, for the next word of whoever rules on it
            self.ledger.release(row.id)
            raise UsageError(str(e)) from None
        return self._drive(row.id, wait=True)

    def settle_lost(self, client_request_id: str, cost: str, by: str, note: str) -> L.Row:
        """Set the measured charge of a ``LOST`` attempt (one booked at an estimate, or corrected later).

        The row stays ``LOST``; the change is an event naming who made it, the amount it
        replaced and why.
        """
        if not _DECIMAL.match(cost):
            raise UsageError("--cost is a non-negative decimal (\"0.015245\")")
        rows = self.ledger.find("client_request_id = ?", (client_request_id,))
        if not rows:
            raise UsageError(f"no attempt {client_request_id} in this ledger")
        try:
            return self.ledger.settle_lost(rows[0].id, cost, by, note)
        except L.StateConflict as e:
            raise UsageError(str(e)) from None

    def accept(self, manifest: Mapping[str, Any], asset: str, by: str, lock_dir: str | os.PathLike[str]) -> Outcome:
        """Re-pin a stale entry (an image, a video, a sound) to what is asked now; no attempt, no spend."""
        request = self._request(manifest, asset)
        if request["kind"] == "speech":
            raise UsageError("accept refuses speech: an edited utterance is UNBOUND and is synthesized again under the cap")
        self.scope(manifest["project"], manifest["scene"], lock_dir)
        lock = LockDirectory(lock_dir)
        manifest = self._unjudged(manifest, lock, (asset,))
        request = self._request(manifest, asset)
        st = self.status(request, lock)
        if st.status in S_REJECTED:
            return Outcome(asset, "rejected", st.status, st.reason)
        stale_steps = [r["id"] for r in topo_order(manifest) if r.get("for") == asset and self.status(r, lock).status == S_STALE]
        if stale_steps and self.remote is not None:  # a thing is kept with the steps that make it stale
            for step in stale_steps:
                if (o := self.accept(manifest, step, by, lock_dir)).outcome != "accepted":
                    return o
            if (st := self.status(request, lock)).status != S_STALE:
                return Outcome(asset, "accepted", blob=st.entry["blob"] if st.entry else None)
        if st.status != S_STALE:
            return Outcome(asset, st.status.lower(), message="not stale; nothing to accept")
        if self.remote is None:
            raise UsageError("accept freezes frames durably in the remote first; no remote is configured")
        if request["kind"] == made.KIND:
            return self._accept_made(request, st, by, lock)
        model_caps = self._caps(request)
        pins = self.conditioner.freeze(request, model_caps, lock)
        push(self.store, self.remote, dict.fromkeys(p["blob"] for p in pins))
        entry = dict(st.entry)
        entry.update(
            request=request_identity(request), request_hash=request_hash(request),
            rendition=caps.effective_rendition(model_caps, request, entry["tier"]), conditioning=pins,
            **({"asked": request["asked"]} if "asked" in request else {}),
            accepted=list(entry.get("accepted", [])) + [{"by": by, "at": L.now(), "from_request_hash": st.entry["request_hash"]}],
        )
        return self._accepted(asset, entry, lock, st)

    def _accept_made(self, request: Mapping[str, Any], st: BindingStatus, by: str, lock: LockDirectory) -> Outcome:
        """Keeps a made entry for what is asked now. What it was made of stays as it is written: what is
        asked now is recorded beside it, and later requests are compared with that."""
        request, _ = self._on_what_is_there(request, lock)
        pins = self.conditioner.freeze(request, self._caps(request), lock)
        inputs = [{**p, "id": i["source"].get("id")} for p, i in zip(pins, request["inputs"], strict=True)]
        push(self.store, self.remote, dict.fromkeys(p["blob"] for p in pins))
        entry = dict(st.entry, accepted=[*st.entry.get("accepted", []), {
            "by": by, "at": L.now(), "recipe": request["recipe"], "form": request.get("form"), "inputs": inputs,
            **({"asked": request["asked"]} if "asked" in request else {})}])
        return self._accepted(request["id"], entry, lock, st)

    def _accepted(self, asset: str, entry: dict, lock: LockDirectory, st: BindingStatus) -> Outcome:
        data = dump_bytes(validate_entry(entry))
        header = lock.header()
        wid = self.ledger.intend(
            "accept", header["project"], header["scene"], asset, str(lock.path.resolve()), data, sha256_id(data),
            st.base,  # the entry this accept was prepared from: a write since then blocks it
        )
        note = self._apply_write(self.ledger.writes("id = ?", (wid,))[0])
        if note:
            return Outcome(asset, "error", message=f"accept blocked: {note}")
        return Outcome(asset, "accepted", tier=entry.get("tier"), blob=entry["blob"])

    def plate(self, request: Mapping[str, Any], lock: LockDirectory) -> Plate:
        """The plate of an unmaterialized generation request (its frozen first frame when one exists)."""
        frozen = None
        model_caps = self._caps(request)
        for c in request.get("conditioning", []):
            if c["role"] == "first_frame":
                try:
                    from .conditioning import final_size

                    size = final_size(model_caps, request)
                    key = self.conditioner.current_key(c, size if c["source"]["kind"] == "render" else None, lock)
                    frozen = self.ledger.frozen_blob(key, *size)
                except (ConditioningUnavailable, MaterializerError):
                    pass
        return plate(request, self.store, self.capabilities, frozen_first_frame=frozen)

    # --- closure, imports, lock maintenance ------------------------------------------

    def closure_ids(self, lock_dir: str | os.PathLike[str]) -> list[str]:
        """Before a package exists: each lock entry's blob and every import (C6-D8). From a
        package, the closure is the blobs it names (``engine.package_blobs``)."""
        lock = LockDirectory(lock_dir).load()
        return sorted({b for e in lock.assets.values() for b in self._whole(e)} | {e["blob"] for e in lock.imports.values()})

    def _whole(self, entry: Mapping[str, Any]) -> list[str]:
        """An entry's blob and, of a list, its files; the list is fetched where it isn't here."""
        self._hydrate_one(entry["blob"]) if files.is_list(entry["media"]) else None
        return files.whole(entry["blob"], entry["media"], self.store)

    def closure_export(self, ids: Iterable[str], out: str | os.PathLike[str]) -> list[str]:
        """Write the blobs ``ids`` in the local layout plus ``MANIFEST.sha256`` (``shasum -a 256 -c``
        format), each hashed in full on the way."""
        ids = sorted(set(ids))
        if self.remote is not None:
            hydrate(self.store, self.remote, ids)
        out = Path(out)
        target = BlobStore(out)
        lines = []
        for blob_id in ids:
            self.store.check(blob_id, digest=True)
            target.put_file(self.store.get(blob_id), expect=blob_id)
            hx = blob_id.split(":", 1)[1]
            lines.append(f"{hx}  sha256/{hx[:2]}/{hx}\n")
        try:  # the store's staging directory, when its puts left it empty; never another writer's files
            (out / "tmp").rmdir()
        except OSError:
            pass
        write_atomic(out / "MANIFEST.sha256", "".join(lines).encode())
        return ids

    def closure_push(self, ids: Iterable[str]) -> list[str]:
        if self.remote is None:
            raise UsageError("no blob remote is configured")
        return push(self.store, self.remote, sorted(set(ids)))

    def import_file(self, path: str | os.PathLike[str], lock_dir: str | os.PathLike[str], by: str, name: str | None = None) -> tuple[str, dict]:
        """Put a file from outside the project, push it, then write ``imports/<name>.json`` (C6-D8).

        The entry records the file's path relative to the scene's directory (``source_name``,
        ``resolve.source_key``): a scene that names the same file on a host where it is absent
        resolves through it. Refused without a remote, since every external byte a package
        reads lives in the blob store.
        """
        import mimetypes

        if self.remote is None:
            raise UsageError("import pushes the file to the blob remote before recording it; no remote is configured")
        given = os.fspath(path)
        path = Path(os.path.expanduser(given))
        name = name or path.name.lower()
        lock = LockDirectory(os.path.realpath(lock_dir))  # the directory checked is the one written
        self._scope_existing(lock)  # before anything is pushed
        blob = self.store.put_file(path)
        push(self.store, self.remote, [blob])
        entry = {
            "blob": blob, "size": path.stat().st_size,
            "media_type": mimetypes.guess_type(path.name)[0] or "application/octet-stream",
            "by": by, "at": L.now(), "source_name": source_key(given, lock.path),
        }
        lock.write_import(name, entry)
        return name, entry

    def restore(self, lock_dir: str | os.PathLike[str], ids: Iterable[str] | None = None) -> list[str]:
        """Fetch from the remote what a lock names and this store lacks: the assets ``ids``, or all that it names.
        The names of those that are whole now and were not."""
        lock = LockDirectory(lock_dir)
        if self.remote is None or not lock.header_path.is_file():
            return []
        lock = lock.load()
        its = [(k, e) for k, e in lock.assets.items() if ids is None or k in set(ids)]
        if ids is None:
            its += [*lock.imports.items(), *lock.tex.items()]

        def whole(e: Mapping[str, Any]) -> bool:
            return self.store.has(e["blob"]) and not (files.is_list(e.get("media") or {}) and not all(
                self.store.has(b) for b in files.whole(e["blob"], e["media"], self.store)))

        lacking = [(k, e) for k, e in its if not whole(e)]
        for _, e in lacking:
            self._hydrate_entry(e) if "media" in e else self._hydrate_one(e["blob"])
        return sorted(k for k, e in lacking if whole(e))

    def restore_letters(self, lock_dir: str | os.PathLike[str]) -> None:
        """Fetch when each letter of a lock's narrations is said, where this store lacks it: a build without it doesn't fail, and moves lips
        by the times of the words alone. Nothing for a lock that can't be read: the build says why."""
        if self.remote is None or not LockDirectory(lock_dir).header_path.is_file():
            return
        try:
            entries = LockDirectory(lock_dir).load().assets.values()
        except MaterializerError:
            return
        for e in entries:
            for blob in read_blobs(e)[1:]:
                self._hydrate_one(blob)

    def lock_verify(self, lock_dir: str | os.PathLike[str]) -> list[dict]:
        """Honour every entry with its digest checked; hydrates missing blobs first when a remote is configured."""
        lock = LockDirectory(lock_dir).load()
        results = []
        items = (
            [("assets", k, e) for k, e in lock.assets.items()]
            + [("imports", k, e) for k, e in lock.imports.items()]
            + [("tex", k, e) for k, e in lock.tex.items()]
        )
        for section, name, e in items:
            try:
                if section == "assets":
                    self._hydrate_entry(e)  # what stays missing is reported by the check below
                    honour_entry(e, self.store, digest=True)
                else:
                    self._hydrate_one(e["blob"])
                    self.store.check(e["blob"], size=e["size"], digest=True)
                results.append({"section": section, "id": name, "status": "ok", "blob": e["blob"]})
            except MaterializerError as err:
                results.append({"section": section, "id": name, "status": err.code, "blob": e["blob"], "message": err.message})
        return results

    def lock_push(self, lock_dir: str | os.PathLike[str]) -> list[str]:
        """Make the remote hold every blob the lock's entries name: assets with their alignments and
        frozen conditioning inputs, imports, and the ``tex`` entries' SVGs, which no package names
        and so no closure carries (C6-D7). Returns the ids, each in the remote."""
        if self.remote is None:
            raise UsageError("no blob remote is configured")
        lock = LockDirectory(lock_dir).load()
        ids = {e["blob"] for section in (lock.imports, lock.tex) for e in section.values()}
        ids.update(e["licence"]["text"] for e in lock.imports.values() if "licence" in e)
        for e in lock.assets.values():
            ids.update(named_blobs(e), self._whole(e))
            for pin in pins_of(e):  # an input that is several files is a list, too
                ids.update([pin["blob"]], self._whole({"blob": pin["blob"], "media": pin}))
        here = sorted(i for i in ids if self.store.has(i))
        push(self.store, self.remote, here)
        # A blob this checkout never fetched (a clone that builds from the lock) is fine where the remote has it.
        absent = [i for i in sorted(ids - set(here)) if self.remote.has_blob(i) is None]
        if absent:
            raise MaterializerError(
                LOCK_BLOB_MISSING, "in neither the local store nor the remote: " + ", ".join(absent), str(lock.path)
            )
        return sorted(ids)

    def lock_prune(self, lock_dir: str | os.PathLike[str], asset: str) -> Path:
        lock = LockDirectory(os.path.realpath(lock_dir))  # the directory checked is the one written
        self._scope_existing(lock)
        p = lock.asset_path(asset)
        p.unlink()
        fsync_dir(p.parent)
        return p
