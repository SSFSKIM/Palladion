"""The provider adapter interface (C6-D5): six operations, and the recovery class of C6-D9.

An adapter is a class with ``capabilities``, ``reserve_estimate``, ``submit``,
``poll``, ``fetch`` and ``recover``. The core owns every ledger transition; an
adapter only talks to its provider and says what a reply means:

- ``submit(call) -> bytes`` sends the one call that can charge and returns the
  reply *unparsed*: the core journals it durably before anything interprets it.
  It raises ``NotCreated`` only on proof that the provider created nothing (a
  ``4xx`` at submit, a connection that never opened, ``429`` concurrency) and
  ``OutcomeUnknown`` for everything else (lost reply, timeout, ``5xx``).
- ``poll(view)`` interprets the journaled reply and the provider's job state:
  ``Running`` (job ids known, not finished), ``Ready``, ``Failed``, or
  ``Ambiguous`` when the journaled reply does not say whether a job exists (the
  core then keeps the journal and treats the outcome as unknown; never resubmits).
  A synchronous provider is ``Ready`` from its reply alone. Any exception from
  ``poll`` or ``fetch`` is taken as transient: the row is parked and retried.
- ``fetch(view) -> Delivery``: the result bytes (exactly as delivered), what ingest
  measured, the settled cost. Never charges; may be repeated.
- ``recover(view)``: find a call whose reply was lost by its client request id:
  ``Found`` (job ids), ``NotCreated`` (proof), or ``None`` (nothing known). An
  adapter whose provider has no such path returns ``None`` (class ``"none"``).
- ``reserve_estimate(call) -> Cost``: what to reserve, at the catalogue rate.
- ``lacks(model) -> str | None``, which an adapter needn't have: why this model can't be had there now, in the words of
  whoever has to change that. Asked when a call is about to be made, before anything is reserved.
- ``capabilities() -> {(provider, model): ModelSpec}``: what each model accepts
  (registered into ``formats``' table for validation) and how it behaves.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Mapping, Protocol

from ..formats.capabilities import ModelCapabilities

RECOVERY_CLIENT_ID = "client_id"
RECOVERY_NONE = "none"


@dataclass(frozen=True)
class Cost:
    amount: str  # a decimal string
    unit: str
    listed: bool = False  # by the provider's list: the finished call never said what it took, and what it gave isn't kept back for that

    def as_json(self) -> dict:
        return {"amount": self.amount, "unit": self.unit}


@dataclass(frozen=True)
class ModelSpec:
    capabilities: ModelCapabilities
    recovery: str  # RECOVERY_CLIENT_ID or RECOVERY_NONE
    asynchronous: bool  # a job id first, the result later (SUBMITTED in between)
    max_in_flight: int | None = None  # per account, enforced at reservation
    # The longest the provider takes to finish a call: an unknown outcome keeps its
    # concurrency slot this long after it was sent, and a run waits this long on a job.
    max_processing_s: int | None = None
    poll_interval_s: float | None = None  # how often a running job is polled (the provider's pace)
    # Whether a call waits until the job's id of the one before it is written down: where a lost job can be told from others only by when it began.
    one_by_one: bool = False


@dataclass(frozen=True)
class Input:
    """One conditioning input of a call: the frozen blob, and the blob actually sent."""

    role: str
    kind: str
    key: str
    blob: str  # frozen (final rendition's size)
    sent: str  # what goes to the provider (scaled for a draft)
    width: int | None = None
    height: int | None = None
    frame: Mapping[str, Any] | None = None  # a render source's descriptor, as the request gave it
    index: int | None = None  # the frame index the daemon resolved it to, when it said
    id: str | None = None  # an asset source's id
    whole: str | None = None  # the list of files the asset is, when it is several and ``sent`` is its main one

    def as_json(self) -> dict:
        out = {"role": self.role, "kind": self.kind, "key": self.key, "blob": self.blob, "sent": self.sent}
        if self.width is not None:
            out.update(width=self.width, height=self.height)
        if self.frame is not None:
            out["frame"] = dict(self.frame)
        if self.index is not None:
            out["index"] = self.index
        if self.id is not None:
            out["id"] = self.id
        if self.whole is not None:
            out["whole"] = self.whole
        return out

    @classmethod
    def from_json(cls, d: Mapping[str, Any]) -> "Input":
        return cls(d["role"], d["kind"], d["key"], d["blob"], d["sent"], d.get("width"), d.get("height"),
                   d.get("frame"), d.get("index"), d.get("id"), d.get("whole"))


@dataclass(frozen=True)
class Call:
    """Everything one provider call needs, fixed when the attempt is reserved."""

    client_request_id: str
    kind: str
    tier: str
    spec: Mapping[str, Any]
    rendition: Mapping[str, Any]
    inputs: tuple[Input, ...] = ()
    signs: tuple[dict, ...] = ()  # local provenance; not part of what a service is sent

    @property
    def provider(self) -> str:
        return self.spec["provider"]

    @property
    def model(self) -> str:
        return self.spec["model"]

    def as_json(self) -> dict:
        return {
            "client_request_id": self.client_request_id, "kind": self.kind, "tier": self.tier,
            "spec": dict(self.spec), "rendition": dict(self.rendition),
            "inputs": [i.as_json() for i in self.inputs], **({"signs": list(self.signs)} if self.signs else {}),
        }

    @classmethod
    def from_json(cls, d: Mapping[str, Any]) -> "Call":
        return cls(
            d["client_request_id"], d["kind"], d["tier"], d["spec"], d["rendition"],
            tuple(Input.from_json(i) for i in d["inputs"]), tuple(d.get("signs", ())),
        )


@dataclass(frozen=True)
class View:
    """What the core knows of an attempt when it asks the adapter about it."""

    call: Call
    provider_ids: Mapping[str, str]
    journal: bytes | None  # the submit reply as received, if one was
    submitted_at: str | None = None  # when SUBMITTING was committed (UTC ISO-8601): recovery by time window
    # For ``recover`` only: the other attempts on this provider account that may have made a
    # call (reached SUBMITTING, not proven uncreated), so a provider-side match already bound
    # to, or possibly made by, another attempt is not taken for this one's.
    others: tuple["View", ...] = ()


@dataclass(frozen=True)
class Running:
    provider_ids: Mapping[str, str]
    said: str = ""  # where it is, for whoever waits: "waits for the card, 2 before it"


@dataclass(frozen=True)
class Ready:
    provider_ids: Mapping[str, str]


@dataclass(frozen=True)
class Failed:
    reason: str
    provider_ids: Mapping[str, str] = field(default_factory=dict)
    cost: Cost | None = None  # what the failure cost all the same (a machine's seconds)
    unfit: str | None = None  # of a recipe: the role of the input that it can't use, where another take of it may do


@dataclass(frozen=True)
class Ambiguous:
    reason: str


@dataclass(frozen=True)
class Found:
    provider_ids: Mapping[str, str]
    # A match found by search, not anchored to this attempt's own reply: what makes another
    # attempt a rival claimant of the same result (its call and send time could have made it).
    # The core re-checks the ledger's current attempts against it inside the transaction that
    # binds the ids, and refuses the binding if one is a rival. ``None``: anchored (no check).
    rival: Callable[["View"], bool] | None = field(default=None, compare=False)


@dataclass(frozen=True)
class Delivery:
    """A delivered result: the blob's bytes exactly as delivered (``data`` or ``path``)."""

    media: Mapping[str, Any]
    cost: Cost
    provider_ids: Mapping[str, str]
    data: bytes | None = None
    path: Path | None = None
    # Speech: the alignment as delivered, and the entry's ``speech`` block without
    # ``alignment_blob`` (the core adds it after storing the alignment).
    alignment: bytes | None = None
    speech: Mapping[str, Any] | None = None
    # A result of several files: each its row of the list (``formats.files``, without blob and size) and its bytes or
    # path, and the path of the main one. One file alone is the blob itself.
    files: tuple[tuple[Mapping[str, Any], bytes | Path], ...] = ()
    main: str | None = None
    sheet: Path | None = None  # what shows the result to whoever approves it; outside its identity
    tools: Mapping[str, str] | None = None  # a recipe's tools and their versions
    machine: Mapping[str, str] | None = None  # {"seconds", "per_hour", "unit"} of a machine that was rented for it


class NotCreated(Exception):
    """Proof that the provider created nothing for this call.

    ``code`` names a diagnostic for the outcome (``RELAY_UNAVAILABLE`` when the relay
    could not register the call, so nothing was sent).
    """

    def __init__(self, message: str = "", code: str | None = None):
        super().__init__(message)
        self.code = code


class Unusable(Exception):
    """A result the provider made and charged that can never be used (raised by ``fetch``).

    Unlike a transient failure it is not retried: the core moves the attempt to
    ``UNKNOWN_PENDING_RECONCILE`` with ``provider_ids[UNUSABLE]`` set, recovery is not
    tried again, and only a person's ``resolve --charged-lost --cost`` closes it.
    """


UNUSABLE = "unusable"  # provider_ids marker of an attempt whose delivery was ruled unusable
CONTESTED = "contested"  # provider_ids marker, on an unknown outcome: its own job, by its reply or by what the provider keeps, which another attempt holds
COST = "cost"  # provider_ids marker of an attempt whose cost is ``LISTED``; it goes into the lock entry and the receipt with them
LISTED = "the listed price, not measured"


class OutcomeUnknown(Exception):
    """The call may or may not have been accepted (lost reply, timeout, 5xx)."""


class Adapter(Protocol):
    """An adapter may have two more for a call that ``recover`` can't find: ``lost(view) -> str``, what a person does about it; and ``named(job, view) -> ids``,
    those of a job that a person found at the provider (``ValueError`` where it knows none, or knows it for another call's)."""

    provider: str
    account: str  # the ledger's spend account: the configured label, else a key fingerprint
    account_label: str | None  # the configured "<provider>:<label>", the only form a lock entry carries

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]: ...
    def reserve_estimate(self, call: Call) -> Cost: ...
    def submit(self, call: Call) -> bytes: ...
    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous: ...
    def fetch(self, view: View) -> Delivery: ...
    def recover(self, view: View) -> Found | NotCreated | None: ...
