"""The materializer: drives attempts through the ledger's state machine (C6-D9, C6-D10).

``Materializer`` is the library the CLI and the orchestrator call. Every invocation
first walks open rows forward without any call that can charge; then it reserves
and drives what the manifest needs. Lock entries are written only from an attempt
in ``DELIVERED`` with an approval naming its blob (or, for adoption, an attempt in
``LOCKED``), through a journaled intent; ``accept`` re-pins an entry with no attempt.
"""

from __future__ import annotations

import os
import shutil
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Iterable, Mapping

from . import faults
from .adapters.base import (
    Adapter,
    Call,
    Failed,
    Found,
    Input,
    NotCreated,
    Running,
    View,
)
from .adapters.mock import MockAdapter
from .blobstore.local import BlobStore
from .blobstore.remote import RemoteError, hydrate, open_remote, push, receipt_key
from .codes import (
    APPROVAL_HASH_MISMATCH,
    LOCK_WRITE_PENDING,
    STALE_CONDITIONING,
    UNKNOWN_PENDING_RECONCILE,
    MaterializerError,
)
from .conditioning import Conditioner, ConditioningUnavailable, FrameSource
from .config import ConfigError, load_config
from .durable import fsync_dir, write_atomic
from .formats import capabilities as caps
from .formats.jsonio import dump_bytes, loads
from .formats.lockfile import LockDirectory, validate_entry
from .formats.manifest import request_hash, request_identity, sha256_id, submission_hash, validate_manifest
from .formats.status import LOCKED as S_LOCKED
from .formats.status import REJECTED as S_REJECTED
from .formats.status import STALE as S_STALE
from .formats.status import BindingStatus, binding_status
from . import ledger as L
from .plates import Plate, plate

DEFAULT_CAP = {"speech": 10, "draft": 10, "final": 3}
SPEECH_APPROVER = "policy:speech-auto"


class UsageError(Exception):
    """A request the materializer refuses as asked (exit status 2 at the CLI)."""


@dataclass
class Outcome:
    asset: str
    outcome: str  # locked, adopted, candidate, refused, stale, waiting, unknown, failed, running, pending-remote, lock-pending, skipped, error, rejected, busy
    code: str | None = None
    message: str = ""
    tier: str | None = None
    attempt: str | None = None
    blob: str | None = None

    def as_json(self) -> dict:
        return {k: v for k, v in self.__dict__.items() if v not in (None, "")}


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


def file_digest(path: Path) -> str | None:
    try:
        return sha256_id(path.read_bytes())
    except FileNotFoundError:
        return None


def topo_order(manifest: Mapping[str, Any]) -> list[dict]:
    """Requests with every ``asset`` conditioning source before the request that reads it."""
    by_id = {r["id"]: r for r in manifest["requests"]}
    done: dict[str, bool] = {}
    out: list[dict] = []

    def visit(r: dict) -> None:
        if r["id"] in done:
            return
        done[r["id"]] = True
        for c in r.get("conditioning", []):
            if c["source"]["kind"] == "asset":
                visit(by_id[c["source"]["id"]])
        out.append(r)

    for r in manifest["requests"]:
        visit(r)
    return out


def cap_for(request: Mapping[str, Any], tier: str) -> int:
    cap = request.get("attempt_cap")
    if request["kind"] == "speech":
        return cap if isinstance(cap, int) else DEFAULT_CAP["speech"]
    return (cap or {}).get(tier, DEFAULT_CAP[tier])


class Materializer:
    def __init__(
        self,
        *,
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
        if adapters is None:
            adapters = [MockAdapter(self.store, account_label=self.config.account_label("mock") or "mock:local")]
        self.adapters = {a.provider: a for a in adapters}
        self.models = {}
        for a in self.adapters.values():
            self.models.update(a.capabilities())
        self.capabilities = dict(caps.DEFAULT)
        self.capabilities.update({k: m.capabilities for k, m in self.models.items()})
        self.conditioner = Conditioner(self.store, frame_source, self.ledger)
        self.journal_dir = self.home / "journal"
        self.wait_s = wait_s
        self.poll_interval = poll_interval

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
        return View(Call.from_json(row.call), row.provider_ids, self._read_journal(row.id))

    # --- driving one attempt ------------------------------------------------------

    def _outcome(self, row: L.Row, note: str = "") -> Outcome:
        base = dict(asset=row.asset, tier=row.tier, attempt=row.client_request_id, blob=row.blob)
        s = row.state
        if s == L.LOCKED:
            return Outcome(outcome="locked", **base)
        if s == L.DELIVERED:
            if row.lock_pending:
                return Outcome(outcome="lock-pending", code=LOCK_WRITE_PENDING, message=note or f"lock write to {row.intent['lock_dir']} is pending; rerun approve against a checkout", **base)
            return Outcome(outcome="candidate", message=note or "delivered; awaiting approval", **base)
        if s == L.UNKNOWN:
            return Outcome(outcome="unknown", code=UNKNOWN_PENDING_RECONCILE, message=note or "outcome unknown; reconcile or resolve", **base)
        if s in (L.FAILED, L.ABANDONED, L.REJECTED, L.SUPERSEDED, L.LOST):
            return Outcome(outcome=s.lower(), message=note, **base)
        if s == L.FETCHED:
            return Outcome(outcome="pending-remote", message=note or "fetched; not yet durable in the remote", **base)
        return Outcome(outcome="running", message=note or f"{s}", **base)

    def _drive(self, attempt_id: int, *, wait: bool) -> Outcome:
        deadline = time.monotonic() + (self.wait_s if wait else 0)
        note = ""
        while True:
            row = self.ledger.claim(attempt_id, self._journal_complete)
            if row is None:  # a live process drives it; wait on it (rule 2) or leave it
                if time.monotonic() >= deadline:
                    return self._outcome(self.ledger.get(attempt_id), "in flight in another process")
                time.sleep(self.poll_interval)
                continue
            try:
                more, note = self._step(row, deadline)
            except BaseException:
                self.ledger.release(attempt_id)
                raise
            if not more:
                self.ledger.release(attempt_id)
                return self._outcome(self.ledger.get(attempt_id), note)

    def _step(self, row: L.Row, deadline: float) -> tuple[bool, str]:
        """One forward step of a row this process holds; ``(continue?, note)``."""
        s = row.state
        if s in L.TERMINAL:
            return False, ""
        adapter = self.adapters.get(row.provider)
        if adapter is None and s in (L.RESERVED, L.SUBMITTING, L.SUBMITTED, L.UNKNOWN):
            return False, f"no adapter for provider {row.provider} here"
        if s == L.RESERVED:
            return self._submit(row, adapter), ""
        if s == L.SUBMITTING:
            return self._interpret(row, adapter)
        if s == L.SUBMITTED:
            res = adapter.poll(self._view(row))
            if isinstance(res, Failed):
                self.ledger.transition(row.id, L.SUBMITTED, L.FAILED, note=res.reason)
                return False, res.reason
            if isinstance(res, Running):
                if time.monotonic() >= deadline:
                    return False, "the provider's job is still running; rerun to continue"
                time.sleep(self.poll_interval)
                return True, ""
            return self._fetch(row, adapter, res.provider_ids)
        if s == L.FETCHED:
            return self._deliver(row)
        if s == L.DELIVERED:
            return self._delivered(row)
        if s == L.UNKNOWN:
            rec = adapter.recover(self._view(row))
            if isinstance(rec, Found):
                self.ledger.transition(row.id, L.UNKNOWN, L.SUBMITTED, provider_ids={**row.provider_ids, **rec.provider_ids}, note="recovered by client request id")
                return True, ""
            if isinstance(rec, NotCreated):
                self.ledger.transition(row.id, L.UNKNOWN, L.FAILED, note=f"recovery proved nothing was created: {rec}")
                return False, ""
            return False, ""
        raise AssertionError(s)

    def _submit(self, row: L.Row, adapter: Adapter) -> bool:
        row = self.ledger.transition(row.id, L.RESERVED, L.SUBMITTING, submitted_at=L.now())
        call = Call.from_json(row.call)
        try:
            reply = adapter.submit(call)
        except NotCreated as e:
            self.ledger.transition(row.id, L.SUBMITTING, L.FAILED, note=str(e))
            return False
        except Exception as e:  # noqa: BLE001 - anything else is an unknown outcome; never resubmitted
            self.ledger.transition(row.id, L.SUBMITTING, L.UNKNOWN, note=f"{type(e).__name__}: {e}")
            return True  # try recovery by client request id at once
        # The reply is journaled before anything interprets it.
        write_atomic(self._journal(row.id), reply, 0o600, durable_from=self.home)
        faults.point("journal:after-write")
        return True

    def _interpret(self, row: L.Row, adapter: Adapter) -> tuple[bool, str]:
        view = self._view(row)
        if view.journal is None:  # held by us with no reply: cannot happen after _submit
            self.ledger.transition(row.id, L.SUBMITTING, L.UNKNOWN, note="no journaled reply")
            return False, ""
        res = adapter.poll(view)
        if isinstance(res, Failed):
            self.ledger.transition(row.id, L.SUBMITTING, L.FAILED, note=res.reason)
            return False, res.reason
        if self.models[(row.provider, row.model)].asynchronous:
            self.ledger.transition(row.id, L.SUBMITTING, L.SUBMITTED, provider_ids={**row.provider_ids, **res.provider_ids})
            return True, ""
        return self._fetch(row, adapter, res.provider_ids)

    def _fetch(self, row: L.Row, adapter: Adapter, provider_ids: Mapping[str, str]) -> tuple[bool, str]:
        ids = {**row.provider_ids, **provider_ids}
        view = View(Call.from_json(row.call), ids, self._read_journal(row.id))
        try:
            d = adapter.fetch(view)
        except Exception as e:  # noqa: BLE001 - fetching never charges; the next run retries
            return False, f"fetch failed ({type(e).__name__}: {e}); rerun to retry"
        blob = self.store.put_bytes(d.data) if d.data is not None else self.store.put_file(d.path)
        speech = None
        if d.alignment is not None:
            speech = dict(d.speech, alignment_blob=self.store.put_bytes(d.alignment))
        faults.point("fetch:after-put")
        self.ledger.transition(
            row.id, (L.SUBMITTING, L.SUBMITTED), L.FETCHED,
            blob=blob, size=self.store.get(blob).stat().st_size, media=dict(d.media), speech=speech,
            cost_amount=d.cost.amount, cost_unit=d.cost.unit, provider_ids={**ids, **d.provider_ids},
            delivered_at=L.now(),
        )
        return True, ""

    def _deliver(self, row: L.Row) -> tuple[bool, str]:
        if self.remote is None:
            return False, "no blob remote is configured; the result stays FETCHED until one is"
        call = Call.from_json(row.call)
        ids = [row.blob] + ([row.speech["alignment_blob"]] if row.speech else []) + [i.blob for i in call.inputs]
        receipt = {
            "format": "palladion.receipt/1", "project": row.project, "scene": row.scene, "asset": row.asset,
            "tier": row.tier, "client_request_id": row.client_request_id, "request_hash": row.request_hash,
            "submission_hash": row.submission_hash, "blob": row.blob, "size": row.size, "media": row.media,
            "provider": row.provider, "account": row.account_label, "provider_ids": row.provider_ids,
            "cost": {"amount": row.cost_amount, "unit": row.cost_unit}, "delivered_at": row.delivered_at,
            "speech": row.speech, "inputs": [i.as_json() for i in call.inputs],
        }
        try:
            push(self.store, self.remote, dict.fromkeys(ids))
            faults.point("push:after")
            self.remote.put_object(receipt_key(row.project, row.scene, row.asset, row.client_request_id), dump_bytes(receipt))
            faults.point("receipt:after")
        except RemoteError as e:
            return False, f"remote not durable yet ({e}); the result stays FETCHED"
        self.ledger.transition(row.id, L.FETCHED, L.DELIVERED)
        try:
            self._journal(row.id).unlink()
        except FileNotFoundError:
            pass
        return True, ""

    def _delivered(self, row: L.Row) -> tuple[bool, str]:
        if row.intent is not None and not row.lock_pending:
            return False, self._apply_intent(row)
        if row.kind == "speech" and row.intent is None:
            # C6-D1: speech is locked on delivery, approved by policy.
            if row.approval is None:
                row = self.ledger.update(row.id, approval={"by": SPEECH_APPROVER, "at": L.now(), "blob": row.blob})
                faults.point("approval:after-commit")
            return False, self._lock_write(row, Path(row.lock_dir), row.lock_base, create=False)
        return False, ""

    # --- lock writes (the one writer) ---------------------------------------------

    def _entry(self, row: L.Row) -> dict:
        call = Call.from_json(row.call)
        entry: dict[str, Any] = {
            "kind": row.kind, "tier": row.tier, "rendition": dict(call.rendition),
            "request_hash": row.request_hash, "request": row.identity,
            "blob": row.blob, "size": row.size, "media": row.media,
            "approval": row.approval, "go_ahead": row.go_ahead,
            "provenance": {
                "provider": row.provider, "account": row.account_label, "attempt": row.ordinal,
                "client_request_id": row.client_request_id, "provider_ids": row.provider_ids,
                "cost": {"amount": row.cost_amount, "unit": row.cost_unit},
                "delivered_at": row.delivered_at, "generated_request_hash": row.request_hash,
                "generated_rendition": dict(call.rendition),
            },
        }
        if row.kind == "speech":
            entry["speech"] = row.speech
        else:
            entry["conditioning"] = [
                {k: v for k, v in i.as_json().items() if k != "sent"} for i in call.inputs
            ]
        return validate_entry(entry)

    def _lock_write(self, row: L.Row, lock_dir: Path, expect: str | None, *, create: bool = True) -> str:
        """Journal the intent to write this attempt's entry into ``lock_dir``, then apply it.

        ``create`` (an approval naming its checkout) makes a missing lock directory;
        otherwise a missing one leaves the write pending.
        """
        if row.approval is None or row.approval["blob"] != row.blob:
            raise MaterializerError(APPROVAL_HASH_MISMATCH, f"{row.asset}: no approval names {row.blob}")
        if create:
            LockDirectory.create(lock_dir, row.project, row.scene)
        data = dump_bytes(self._entry(row))
        row = self.ledger.update(
            row.id, lock_pending=0, intent_entry=data,
            intent={"lock_dir": str(lock_dir.resolve()), "entry_digest": sha256_id(data), "expect": expect},
        )
        faults.point("intent:after-commit")
        return self._apply_intent(row)

    def _apply_intent(self, row: L.Row) -> str:
        """Replay a journaled lock write: recognise it done, replace only the expected predecessor, else pend."""
        intent = row.intent
        lock = LockDirectory(intent["lock_dir"])
        path = lock.asset_path(row.asset)
        if lock.header_path.is_file():
            current = file_digest(path)
            if current == intent["entry_digest"]:
                self.ledger.commit_locked(row.id, row.intent_entry)
                return ""
            if current == intent["expect"]:
                lock.write_asset(row.asset, loads(row.intent_entry, "LOCK_INVALID"))
                faults.point("lockfile:after-write")
                self.ledger.commit_locked(row.id, row.intent_entry)
                return ""
        self.ledger.update(row.id, lock_pending=1)
        return f"{path} is missing or holds another binding; rerun approve against a named checkout"

    # --- the walk -------------------------------------------------------------------

    def walk(self, report: Report | None = None) -> Report:
        """Walk open rows forward (poll, fetch, push, receipt, lock entries of approved rows); never charges."""
        report = report or Report()
        rows = self.ledger.find(f"state IN ({','.join('?' * len(L.OPEN))})", L.OPEN)
        for row in rows:
            if row.state == L.RESERVED and row.owner is None:
                continue  # cannot happen: a reservation is born owned
            if row.state == L.DELIVERED and row.owner is None and (
                row.lock_pending or (row.kind != "speech" and row.intent is None)
            ):
                continue  # a candidate awaiting a person, or a lock write awaiting a named checkout
            before = row.state
            o = self._drive(row.id, wait=False)
            if self.ledger.get(row.id).state != before or o.code:
                report.walked.append(o)
        return report

    # --- materialize --------------------------------------------------------------

    def _validate(self, manifest: Mapping[str, Any]) -> dict:
        return validate_manifest(dict(manifest), self.capabilities)

    def status(self, request: Mapping[str, Any], lock: LockDirectory, *, hydrate_missing: bool = True, remember: bool = True) -> BindingStatus:
        entry = lock.read_asset(request["id"])
        if entry is not None and hydrate_missing and self.remote is not None and not self.store.has(entry["blob"]):
            try:
                hydrate(self.store, self.remote, [entry["blob"]])
            except (KeyError, RemoteError):
                pass
        fresh = None
        if request.get("conditioning") and request["kind"] != "speech":
            needs_frames = any(c["source"]["kind"] == "render" for c in request["conditioning"])
            if not needs_frames or self.conditioner.frame_source is not None:
                fresh = self.conditioner.input_fresh(request, lock, remember=remember)
        try:
            return binding_status(request, entry, self.store, self.capabilities, input_fresh=fresh)
        except ConditioningUnavailable as e:
            st = binding_status(request, entry, self.store, self.capabilities)
            return BindingStatus(st.asset, st.status, st.entry, str(e), st.draft_bound, True)

    def _prepare(self, request: dict, lock: LockDirectory, project: str, scene: str, *, regenerate: bool, persist: bool) -> Outcome | tuple[L.Reservation, Adapter]:
        rid, kind = request["id"], request["kind"]
        st = self.status(request, lock, hydrate_missing=persist, remember=persist)
        if st.status in S_REJECTED:
            return Outcome(rid, "rejected", st.status, st.reason)
        if kind == "speech":
            if st.status == S_LOCKED and not regenerate:
                return Outcome(rid, "locked", blob=st.entry["blob"], tier="final")
            tier = "final"
        else:
            if st.status == S_STALE and not regenerate:
                return Outcome(rid, "stale", STALE_CONDITIONING, st.reason + "; regenerate or accept")
            if st.status == S_LOCKED and not regenerate and not st.draft_bound:
                return Outcome(rid, "locked", blob=st.entry["blob"], tier=st.entry["tier"])
            tier = request["tier"]
        spec = request["spec"]
        model = self.models.get((spec["provider"], spec["model"]))
        adapter = self.adapters.get(spec["provider"])
        if model is None or adapter is None:
            return Outcome(rid, "skipped", message=f"no adapter for {spec['provider']} {spec['model']} here", tier=tier)
        if adapter.account_label is None:
            raise ConfigError(f'no account label for {spec["provider"]}: set "accounts" in {self.home / "config.json"}')
        model_caps = model.capabilities
        rendition = caps.effective_rendition(model_caps, request, tier)
        try:
            pins = self.conditioner.freeze(request, model_caps, lock, persist=persist)
        except ConditioningUnavailable as e:
            return Outcome(rid, "waiting", message=str(e), tier=tier)
        if persist and pins and self.remote is not None:
            try:  # frozen inputs are pushed when they are made
                push(self.store, self.remote, dict.fromkeys(p["blob"] for p in pins))
            except RemoteError as e:
                return Outcome(rid, "error", message=f"frozen conditioning not durable in the remote: {e}", tier=tier)
        if persist:
            inputs = self.conditioner.sent(pins, request, model_caps, tier)
        else:
            inputs = [Input(p["role"], p["kind"], p["key"], p["blob"], p["blob"], p.get("width"), p.get("height")) for p in pins]
        rhash = request_hash(request)
        entry = st.entry
        call = Call("", kind, tier, spec, rendition, tuple(inputs))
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
            floor=entry["provenance"]["attempt"] if entry is not None and entry["tier"] == tier else 0,
            estimate=(est.amount, est.unit), lock_dir=str(lock.path.resolve()),
            lock_base=file_digest(lock.asset_path(rid)),
            needs_go_ahead=kind != "speech" and tier == "final",
            max_in_flight=model.max_in_flight, regenerate=regenerate,
        ), adapter

    def materialize(
        self,
        manifest: Mapping[str, Any],
        lock_dir: str | os.PathLike[str],
        *,
        ids: Iterable[str] | None = None,
        kinds: Iterable[str] | None = None,
        regenerate: bool = False,
    ) -> Report:
        """Make what the manifest needs. ``regenerate`` asks for a new take of each of ``ids``."""
        manifest = self._validate(manifest)
        ids = set(ids) if ids is not None else None
        kinds = set(kinds) if kinds is not None else None
        if regenerate and not ids:
            raise UsageError("--regenerate names the assets to take again")
        known = {r["id"] for r in manifest["requests"]}
        if ids and ids - known:
            raise UsageError(f"not in the manifest: {', '.join(sorted(ids - known))}")
        report = self.walk()
        project, scene = manifest["project"], manifest["scene"]
        lock = LockDirectory.create(lock_dir, project, scene)
        for request in topo_order(manifest):
            if (ids is not None and request["id"] not in ids) or (kinds is not None and request["kind"] not in kinds):
                continue
            report.add(self._materialize_one(request, lock, project, scene, regenerate=regenerate))
        return report

    def _materialize_one(self, request: dict, lock: LockDirectory, project: str, scene: str, *, regenerate: bool) -> Outcome:
        prepared = self._prepare(request, lock, project, scene, regenerate=regenerate, persist=True)
        if isinstance(prepared, Outcome):
            return prepared
        r, _adapter = prepared
        deadline = time.monotonic() + self.wait_s
        while True:
            faults.point("reserve:before")
            res = self.ledger.reserve(r)
            if not isinstance(res, L.Busy) or time.monotonic() >= deadline:
                break
            time.sleep(self.poll_interval)
        if isinstance(res, L.Refused):
            return Outcome(r.asset, "refused", res.code, res.message, tier=r.tier)
        if isinstance(res, L.Busy):
            return Outcome(r.asset, "busy", message=f"{res.in_flight} requests in flight on {r.account}", tier=r.tier)
        if isinstance(res, L.Adopt):
            lock.write_asset(r.asset, loads(res.row.entry, "LOCK_INVALID"))
            return Outcome(r.asset, "adopted", tier=r.tier, attempt=res.row.client_request_id, blob=res.row.blob, message="adopted the recorded entry; no call")
        if isinstance(res, L.Candidate) and r.kind != "speech":
            return self._outcome(res.row, "a candidate awaits approval; no call (--regenerate for a new take)")
        return self._drive(res.row.id, wait=True)

    def plan(self, manifest: Mapping[str, Any], lock_dir: str | os.PathLike[str]) -> list[dict]:
        """Status of each request and what a run would do, with no side effect."""
        manifest = self._validate(manifest)
        lock = LockDirectory(lock_dir)
        exists = lock.header_path.is_file()
        out = []
        for request in topo_order(manifest):
            rid = request["id"]
            st = self.status(request, lock, hydrate_missing=False, remember=False) if exists else binding_status(request, None, self.store, self.capabilities)
            item: dict[str, Any] = {"id": rid, "kind": request["kind"], "status": st.status}
            if st.draft_bound:
                item["diagnostic"] = "DRAFT_ASSET_BOUND"
            if st.inputs_unchecked:
                item["inputs_unchecked"] = True
            prepared = self._prepare(request, lock, manifest["project"], manifest["scene"], regenerate=False, persist=False)
            if isinstance(prepared, Outcome):
                item["would"] = prepared.outcome
                if prepared.code:
                    item["code"] = prepared.code
            else:
                r, _ = prepared
                res = self.ledger.reserve(r, dry_run=True)
                if isinstance(res, L.Would):
                    item.update(would="call", tier=r.tier, attempt=res.ordinal, estimate={"amount": r.estimate[0], "unit": r.estimate[1]})
                elif isinstance(res, L.Refused):
                    item.update(would="refused", code=res.code, tier=r.tier)
                else:
                    item.update(would=type(res).__name__.lower(), tier=r.tier)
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
        if request["kind"] == "speech":
            raise UsageError("speech needs no go-ahead (C6-D1)")
        model_caps = self.capabilities[(request["spec"]["provider"], request["spec"]["model"])]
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
        match = [r for r in rows if r.blob == blob]
        if not match:
            named = ", ".join(sorted({r.blob for r in rows if r.blob})) or "none"
            raise MaterializerError(APPROVAL_HASH_MISMATCH, f"{asset}: no candidate has blob {blob} (candidates: {named})")
        return match[-1]

    def approve(self, asset: str, blob: str, by: str, lock_dir: str | os.PathLike[str]) -> Outcome:
        """Approve a delivered candidate by its hash and write its entry into the named checkout."""
        self.walk()
        lock = LockDirectory(lock_dir)
        row = self._attempt_with_blob(asset, blob, lock, (L.DELIVERED, L.LOCKED))
        if row.state == L.LOCKED:  # adoption into this checkout, unless it already binds this blob
            current = lock.read_asset(asset) if lock.header_path.is_file() else None
            if current is not None and current["blob"] == blob:
                return Outcome(asset, "locked", tier=current["tier"], attempt=row.client_request_id, blob=blob)
            LockDirectory.create(lock_dir, row.project, row.scene).write_asset(asset, loads(row.entry, "LOCK_INVALID"))
            return Outcome(asset, "adopted", tier=row.tier, attempt=row.client_request_id, blob=row.blob)
        claimed = self.ledger.claim(row.id, self._journal_complete)
        if claimed is None:
            return self._outcome(row, "another process holds this attempt; try again")
        try:
            if claimed.approval is None:
                claimed = self.ledger.update(row.id, approval={"by": by, "at": L.now(), "blob": blob})
                faults.point("approval:after-commit")
            target = Path(lock_dir)
            note = self._lock_write(claimed, target, file_digest(LockDirectory(target).asset_path(asset)))
        finally:
            self.ledger.release(row.id)
        return self._outcome(self.ledger.get(row.id), note)

    def reject(self, asset: str, blob: str, by: str, lock_dir: str | os.PathLike[str], note: str = "") -> Outcome:
        row = self._attempt_with_blob(asset, blob, LockDirectory(lock_dir), (L.DELIVERED,))
        claimed = self.ledger.claim(row.id, self._journal_complete)
        if claimed is None:
            return self._outcome(row, "another process holds this attempt; try again")
        row = self.ledger.transition(row.id, L.DELIVERED, L.REJECTED, release=True, by=by, note=note,
                                     rejection={"by": by, "at": L.now(), "note": note})
        return self._outcome(row)

    def resolve(self, asset: str, outcome: str, by: str, note: str, *, client_request_id: str | None = None) -> Outcome:
        """A person's ruling on an unknown outcome: ``not-created`` (FAILED) or ``charged-lost`` (LOST)."""
        rows = [r for r in self.ledger.find("asset = ? AND state = ?", (asset, L.UNKNOWN))
                if client_request_id in (None, r.client_request_id)]
        if len(rows) != 1:
            raise UsageError(f"{asset}: {len(rows)} attempts with an unknown outcome match; name one with --attempt")
        row = rows[0]
        if self.ledger.claim(row.id, self._journal_complete) is None:
            return self._outcome(row, "another process holds this attempt; try again")
        rec = {"by": by, "at": L.now(), "outcome": outcome, "note": note}
        if outcome == "not-created":
            row = self.ledger.transition(row.id, L.UNKNOWN, L.FAILED, release=True, by=by, note=note, resolution=rec)
        elif outcome == "charged-lost":
            row = self.ledger.transition(row.id, L.UNKNOWN, L.LOST, release=True, by=by, note=note, resolution=rec,
                                         cost_amount=row.estimate_amount, cost_unit=row.estimate_unit)
        else:
            self.ledger.release(row.id)
            raise UsageError(f"unknown resolution {outcome!r}")
        return self._outcome(row)

    def accept(self, manifest: Mapping[str, Any], asset: str, by: str, lock_dir: str | os.PathLike[str]) -> Outcome:
        """Re-pin a stale image or video entry to the current conditioning; no attempt, no spend."""
        request = self._request(manifest, asset)
        if request["kind"] == "speech":
            raise UsageError("accept refuses speech: an edited utterance is UNBOUND and is synthesized again under the cap")
        lock = LockDirectory(lock_dir)
        st = self.status(request, lock)
        if st.status != S_STALE:
            return Outcome(asset, st.status.lower(), message="not stale; nothing to accept")
        if self.remote is None:
            raise UsageError("accept freezes frames durably in the remote first; no remote is configured")
        model_caps = self.capabilities[(request["spec"]["provider"], request["spec"]["model"])]
        pins = self.conditioner.freeze(request, model_caps, lock)
        push(self.store, self.remote, dict.fromkeys(p["blob"] for p in pins))
        entry = dict(st.entry)
        entry.update(
            request=request_identity(request), request_hash=request_hash(request),
            rendition=caps.effective_rendition(model_caps, request, entry["tier"]), conditioning=pins,
            accepted=list(entry.get("accepted", [])) + [{"by": by, "at": L.now(), "from_request_hash": st.entry["request_hash"]}],
        )
        lock.write_asset(asset, entry)
        return Outcome(asset, "accepted", tier=entry["tier"], blob=entry["blob"])

    def plate(self, request: Mapping[str, Any], lock: LockDirectory) -> Plate:
        """The plate of an unmaterialized generation request (its frozen first frame when one exists)."""
        frozen = None
        model_caps = self.capabilities[(request["spec"]["provider"], request["spec"]["model"])]
        for c in request.get("conditioning", []):
            if c["role"] == "first_frame":
                try:
                    from .conditioning import final_size

                    size = final_size(model_caps, request)
                    key = self.conditioner.current_key(c, size if c["source"]["kind"] == "render" else None, lock)
                    frozen = self.ledger.frozen_blob(key, *size) if c["source"]["kind"] == "render" else None
                except ConditioningUnavailable:
                    pass
        return plate(request, self.store, self.capabilities, frozen_first_frame=frozen)

    # --- closure, imports, lock maintenance ------------------------------------------

    def closure_ids(self, lock_dir: str | os.PathLike[str]) -> list[str]:
        """Before a package exists: each lock entry's blob and every import (C6-D8)."""
        lock = LockDirectory(lock_dir).load()
        return sorted({e["blob"] for e in lock.assets.values()} | {e["blob"] for e in lock.imports.values()})

    def closure_export(self, lock_dir: str | os.PathLike[str], out: str | os.PathLike[str]) -> list[str]:
        """Write the closure in the local layout plus ``MANIFEST.sha256`` (``shasum -a 256 -c`` format)."""
        ids = self.closure_ids(lock_dir)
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
        shutil.rmtree(out / "tmp", ignore_errors=True)
        write_atomic(out / "MANIFEST.sha256", "".join(lines).encode())
        return ids

    def closure_push(self, lock_dir: str | os.PathLike[str]) -> list[str]:
        if self.remote is None:
            raise UsageError("no blob remote is configured")
        return push(self.store, self.remote, self.closure_ids(lock_dir))

    def import_file(self, path: str | os.PathLike[str], lock_dir: str | os.PathLike[str], by: str, name: str | None = None) -> tuple[str, dict, bool]:
        import mimetypes

        path = Path(path)
        name = name or path.name.lower()
        lock = LockDirectory(lock_dir)
        blob = self.store.put_file(path)
        pushed = False
        if self.remote is not None:
            push(self.store, self.remote, [blob])
            pushed = True
        entry = {
            "blob": blob, "size": path.stat().st_size,
            "media_type": mimetypes.guess_type(path.name)[0] or "application/octet-stream",
            "by": by, "at": L.now(), "source_name": path.name,
        }
        lock.write_import(name, entry)
        return name, entry, pushed

    def lock_verify(self, lock_dir: str | os.PathLike[str]) -> list[dict]:
        """Honour every entry with its digest checked; hydrates missing blobs first when a remote is configured."""
        from .formats.lockfile import honour_entry

        lock = LockDirectory(lock_dir).load()
        results = []
        items = [("assets", k, e) for k, e in lock.assets.items()] + [("imports", k, e) for k, e in lock.imports.items()]
        for section, name, e in items:
            if self.remote is not None and not self.store.has(e["blob"]):
                try:
                    hydrate(self.store, self.remote, [e["blob"]])
                except (KeyError, RemoteError):
                    pass
            try:
                if section == "assets":
                    honour_entry(e, self.store, digest=True)
                else:
                    self.store.check(e["blob"], size=e["size"], digest=True)
                results.append({"section": section, "id": name, "status": "ok", "blob": e["blob"]})
            except MaterializerError as err:
                results.append({"section": section, "id": name, "status": err.code, "blob": e["blob"], "message": err.message})
        return results

    def lock_prune(self, lock_dir: str | os.PathLike[str], asset: str) -> Path:
        lock = LockDirectory(lock_dir)
        p = lock.asset_path(asset)
        p.unlink()
        fsync_dir(p.parent)
        return p
