"""The spend ledger and attempt state machine (C6-D9): one SQLite database per host.

Every transition is its own ``BEGIN IMMEDIATE`` transaction, with WAL, synchronous
FULL and ``fullfsync`` (macOS ignores FULL for real durability without it), so a
committed transition survives power loss. Reservation is the linearization point of
"at most one provider call": its rules run in one transaction (``reserve``).

A row is worked on by one process at a time: its ``owner`` is the token of a live
invocation, which holds an ``flock`` on ``run/<token>`` for its whole life. The
kernel drops the lock when the process dies, however it dies, so another
invocation can tell an orphaned row (take it over, with restart semantics) from one
a live process in another worktree is driving (leave it, or wait on it).
"""

from __future__ import annotations

import fcntl
import json
import os
import secrets
import sqlite3
import time
from contextlib import contextmanager
from dataclasses import dataclass
from datetime import datetime, timezone
from decimal import Decimal
from pathlib import Path
from typing import Any, Callable, Iterator, Mapping

from . import faults
from .adapters.base import COST
from .codes import (
    ATTEMPT_CAP_EXCEEDED,
    ATTEMPT_IN_FLIGHT,
    GO_AHEAD_REQUIRED,
    UNKNOWN_PENDING_RECONCILE,
)
from .formats.capabilities import SERVICES
from .formats.jsonio import canonical_bytes
from .formats.status import ON_DELIVERY, same_asking

RESERVED = "RESERVED"
SUBMITTING = "SUBMITTING"
SUBMITTED = "SUBMITTED"
UNKNOWN = UNKNOWN_PENDING_RECONCILE
FETCHED = "FETCHED"
DELIVERED = "DELIVERED"
LOCKED = "LOCKED"
REJECTED = "REJECTED"
SUPERSEDED = "SUPERSEDED"
FAILED = "FAILED"
LOST = "LOST"
ABANDONED = "ABANDONED"  # RESERVED when its process died: no call was made; does not count

IN_FLIGHT = (RESERVED, SUBMITTING, SUBMITTED, FETCHED)
TERMINAL = (LOCKED, REJECTED, SUPERSEDED, FAILED, LOST, ABANDONED)
OPEN = (RESERVED, SUBMITTING, SUBMITTED, UNKNOWN, FETCHED, DELIVERED)
# So many takes of a step that nobody chooses are tried for one thing, all made from the same: where a recipe can use none of them,
# the fault is likelier in what they were made from, and the cap still has some for what comes in its place.
REFUSED_PER_INPUT = 4

# A job that was paid for at a service is one attempt's, however it is bound: read from the reply, found again, or named by a person. An index for each,
# so that an older ledger gains that of a service that came later. (A library's piece is no such job: several attempts may fetch one.)
_ONE_JOB = "".join(f"""
CREATE UNIQUE INDEX IF NOT EXISTS attempts_job_{p} ON attempts (json_extract(provider_ids, '$.job'))
  WHERE provider = '{p}' AND json_extract(provider_ids, '$.job') IS NOT NULL;""" for p in sorted({p for p, _ in SERVICES}))
_SCHEMA = """
CREATE TABLE IF NOT EXISTS attempts (
  id INTEGER PRIMARY KEY,
  client_request_id TEXT NOT NULL UNIQUE,
  project TEXT NOT NULL, scene TEXT NOT NULL, asset TEXT NOT NULL,
  tier TEXT NOT NULL, kind TEXT NOT NULL, provider TEXT NOT NULL, model TEXT NOT NULL,
  account TEXT NOT NULL, account_label TEXT NOT NULL, period TEXT NOT NULL,
  request_hash TEXT NOT NULL, submission_hash TEXT NOT NULL,
  identity TEXT NOT NULL,          -- the request identity object (the entry's "request")
  call TEXT NOT NULL,              -- adapters.Call as JSON
  ordinal INTEGER NOT NULL,        -- provenance.attempt
  state TEXT NOT NULL,
  owner TEXT,
  lock_dir TEXT NOT NULL,          -- the checkout the reserving invocation ran against
  lock_base TEXT,                  -- digest of that checkout's entry at reservation (NULL: absent)
  go_ahead TEXT,                   -- the go-ahead record a final was reserved under
  estimate_amount TEXT NOT NULL, estimate_unit TEXT NOT NULL,
  cost_amount TEXT, cost_unit TEXT,
  provider_ids TEXT NOT NULL DEFAULT '{}',
  blob TEXT, size INTEGER, media TEXT, speech TEXT,
  delivered_at TEXT,
  approval TEXT, rejection TEXT, resolution TEXT,
  max_processing_s INTEGER,        -- how long an unknown outcome keeps its concurrency slot
  not_created INTEGER NOT NULL DEFAULT 0,  -- FAILED on proof nothing was created: no take (rule 4)
  entry BLOB,                      -- the entry bytes recorded when LOCKED (adoption reads them)
  created_at TEXT NOT NULL, submitted_at TEXT, updated_at TEXT NOT NULL,
  extra TEXT                       -- a chain's words on it, tools, machine, sheet (an older ledger gains the column on open)
);
CREATE INDEX IF NOT EXISTS attempts_asset ON attempts (project, scene, asset, tier, state);
CREATE INDEX IF NOT EXISTS attempts_state ON attempts (state);
-- One provider-side result settles one attempt: a speech history item is bound to at most one
-- attempt of its account (recovery binds by matching history, so the ledger is the arbiter).
CREATE UNIQUE INDEX IF NOT EXISTS attempts_history_item ON attempts
  (account, json_extract(provider_ids, '$."history-item-id"'))
  WHERE json_extract(provider_ids, '$."history-item-id"') IS NOT NULL;
CREATE TABLE IF NOT EXISTS lock_writes (
  -- every lock-entry write, journaled before the file is touched (C6-D9)
  id INTEGER PRIMARY KEY,
  kind TEXT NOT NULL,              -- lock (an attempt's acknowledgement), adopt, accept
  attempt INTEGER,
  project TEXT NOT NULL, scene TEXT NOT NULL, asset TEXT NOT NULL,
  lock_dir TEXT NOT NULL,          -- absolute path of the target checkout's lock directory
  entry BLOB NOT NULL, entry_digest TEXT NOT NULL,
  expect TEXT,                     -- digest of the entry file it may replace (NULL: absent)
  status TEXT NOT NULL,            -- pending, done, blocked (LOCK_WRITE_PENDING), replaced
  note TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS lock_writes_status ON lock_writes (status);
CREATE TABLE IF NOT EXISTS go_aheads (
  id INTEGER PRIMARY KEY,
  project TEXT NOT NULL, scene TEXT NOT NULL, asset TEXT NOT NULL,
  request_hash TEXT NOT NULL, rendition TEXT NOT NULL,
  by TEXT NOT NULL, at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS events (
  id INTEGER PRIMARY KEY, attempt INTEGER NOT NULL, at TEXT NOT NULL,
  from_state TEXT, to_state TEXT NOT NULL, by TEXT, note TEXT
);
CREATE TABLE IF NOT EXISTS equivalences (
  frozen_blob TEXT NOT NULL, key TEXT NOT NULL, at TEXT NOT NULL, PRIMARY KEY (frozen_blob, key)
);
CREATE TABLE IF NOT EXISTS frozen (
  key TEXT NOT NULL, width INTEGER NOT NULL, height INTEGER NOT NULL, blob TEXT NOT NULL,
  PRIMARY KEY (key, width, height)
);
CREATE TABLE IF NOT EXISTS scene_locks (
  -- each scene's lock directory, relative to its project root (C6-D6: one per project and scene),
  -- added to schema 3 without a version change: a ledger without it gains it on open
  project TEXT NOT NULL, scene TEXT NOT NULL, lock_dir TEXT NOT NULL, at TEXT NOT NULL,
  PRIMARY KEY (project, scene)
);
CREATE TABLE IF NOT EXISTS declared (
  -- what each asset of a project was declared as, by the bytes of the declaring script and the scene that read it:
  -- one script that says two things to two scenes would buy one asset twice
  project TEXT NOT NULL, scene TEXT NOT NULL, script TEXT NOT NULL, asset TEXT NOT NULL,
  said TEXT NOT NULL, by TEXT NOT NULL, PRIMARY KEY (project, scene, script, asset)
);
""" + _ONE_JOB

_JSON_COLUMNS = ("identity", "call", "go_ahead", "provider_ids", "media", "speech", "approval", "rejection", "resolution", "extra")
PENDING, DONE, BLOCKED, REPLACED = "pending", "done", "blocked", "replaced"


def now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def epoch(at: str) -> float:
    return datetime.strptime(at, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc).timestamp()


def period_of(at: str) -> str:
    return at[:7]


def new_client_id() -> str:
    return "pldn-" + secrets.token_hex(16)


def jdump(value: Any) -> str:
    return canonical_bytes(value).decode()


SCHEMA_VERSION = 3  # unreleased: an older ledger is refused at open, never migrated


class LedgerSchemaError(Exception):
    """The ledger on disk has another schema (exit status 2 at the CLI)."""


class StateConflict(Exception):
    """A row was not in the state (or not held by the owner) a transition expected."""


class ProviderIdBound(StateConflict):
    """The provider-side result a transition would record is already another attempt's."""


class Owner:
    """This process's token, held by an ``flock`` for the life of the process."""

    def __init__(self, run_dir: Path):
        run_dir.mkdir(parents=True, exist_ok=True)
        self.run_dir = run_dir
        self.token = secrets.token_hex(8)
        self._f = open(run_dir / self.token, "w")
        fcntl.flock(self._f, fcntl.LOCK_EX | fcntl.LOCK_NB)

    def alive(self, token: str) -> bool:
        if token == self.token:
            return True
        path = self.run_dir / token
        try:
            f = open(path, "r")
        except FileNotFoundError:
            return False
        with f:
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                return True
            try:
                path.unlink()
            except FileNotFoundError:
                pass
            return False

    def close(self) -> None:
        try:
            (self.run_dir / self.token).unlink()
        except FileNotFoundError:
            pass
        self._f.close()


@dataclass
class Row:
    data: dict

    def __getattr__(self, name: str) -> Any:
        try:
            return self.data[name]
        except KeyError:
            raise AttributeError(name) from None


# Reservation outcomes ---------------------------------------------------------------


@dataclass
class New:
    row: Row


@dataclass
class InFlight:  # rule 2, same submission: wait on it, no new call
    row: Row


@dataclass
class Adopt:  # rule 3, LOCKED
    row: Row


@dataclass
class Candidate:  # rule 3, DELIVERED
    row: Row


@dataclass
class Refused:
    code: str
    message: str


@dataclass
class Unfit:  # of a take in place of refused ones (``Reservation.refused``): there is no other, and no call may be made for one
    takes: int  # of this submission that were refused
    cap: int | None  # the attempt cap, where that is what forbids it; else ``REFUSED_PER_INPUT``


@dataclass
class Busy:  # the account's concurrency limit is reached
    in_flight: int


@dataclass
class Would:  # a dry run's answer: a new reservation would be made
    ordinal: int


@dataclass(frozen=True)
class Reservation:
    """What one reservation asks for; the rules of C6-D9 decide what it gets."""

    project: str
    scene: str
    asset: str
    tier: str
    kind: str
    provider: str
    model: str
    account: str
    account_label: str
    request_hash: str
    submission_hash: str
    rendition: Mapping[str, Any]
    identity: Mapping[str, Any]
    call: Mapping[str, Any]  # without client_request_id, which the ledger assigns
    cap: int
    floor: int  # provenance.attempt of this checkout's entry when it is of this tier
    estimate: tuple[str, str]
    lock_dir: str
    lock_base: str | None
    needs_go_ahead: bool
    max_in_flight: int | None
    regenerate: bool = False
    max_processing_s: int | None = None
    one_by_one: bool = False  # no call goes out while another of the account is on its way without its job's id
    takes: int = 1  # how many candidates there are to be to choose from
    extra: Mapping[str, Any] | None = None
    refused: frozenset[str] = frozenset()  # blobs that what is made from them can't use: they answer nothing, and another take is asked for


def same_take(r: Reservation | Row, row: Row) -> bool:
    """Of one asset: an exact submission, or a picture whose chain alone reworded its prompt. The latter
    still counts towards the page the author asked for, even before a picture has been chosen."""
    if row.submission_hash == r.submission_hash:
        return True
    if (r.kind != "image" or row.kind != "image" or row.tier != r.tier
            or not same_asking(r.extra or {}, row.extra or {}) or r.extra["asked"]["version"] == row.extra["asked"]["version"]
            or r.extra.get("approve") or row.extra.get("approve")):
        return False

    def picture(call):
        return ({**call["spec"], "prompt": ""}, call["rendition"], [(i["role"], i["kind"], i["blob"]) for i in call["inputs"]])
    return picture(r.call) == picture(row.call)


class Ledger:
    def __init__(self, home: str | os.PathLike[str], *, readonly: bool = False):
        self.home = Path(home)
        self.path = self.home / "ledger.sqlite3"
        self.readonly = readonly
        if readonly:
            self.db = sqlite3.connect(f"{self.path.resolve().as_uri()}?mode=ro", uri=True, isolation_level=None, timeout=60)
            try:
                self._check_schema()
            except LedgerSchemaError:
                self.db.close()
                raise
            self.owner = None
        else:
            self.home.mkdir(parents=True, exist_ok=True)
            self.db = sqlite3.connect(self.path, isolation_level=None, timeout=60)
            self._enable_wal()
            self.db.execute("PRAGMA synchronous=FULL")
            self.db.execute("PRAGMA fullfsync=1")
            self.db.execute("PRAGMA checkpoint_fullfsync=1")
            try:
                with self.tx():
                    self._check_schema()
                    for stmt in filter(None, (s.strip() for s in _SCHEMA.split(";"))):
                        self.db.execute(stmt)
                    if "extra" not in {c[1] for c in self.db.execute("PRAGMA table_info(attempts)")}:
                        self.db.execute("ALTER TABLE attempts ADD COLUMN extra TEXT")
                    self.db.execute(f"PRAGMA user_version = {SCHEMA_VERSION}")
            except LedgerSchemaError:
                self.db.close()
                raise
            self.owner = Owner(self.home / "run")
        self.db.row_factory = sqlite3.Row

    def _check_schema(self) -> None:
        """Refuse a ledger of another schema (an unreleased format: never migrated)."""
        version = self.db.execute("PRAGMA user_version").fetchone()[0]
        tables = self.db.execute("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table'").fetchone()[0]
        if tables and version != SCHEMA_VERSION:
            raise LedgerSchemaError(
                f"{self.path} was written by an earlier development build (schema {version}, this build "
                f"reads {SCHEMA_VERSION}); move it aside and reconcile from the lock directories and receipts"
            )

    def _enable_wal(self) -> None:
        """Switch a new database to WAL. The switch takes an exclusive lock without waiting on
        the busy handler, so processes opening a fresh ledger together retry it."""
        deadline = time.monotonic() + 60
        while True:
            try:
                if self.db.execute("PRAGMA journal_mode").fetchone()[0] != "wal":
                    self.db.execute("PRAGMA journal_mode=WAL")
                return
            except sqlite3.OperationalError as e:
                if "locked" not in str(e) or time.monotonic() > deadline:
                    raise
                time.sleep(0.005)

    def close(self) -> None:
        self.db.close()
        if self.owner is not None:
            self.owner.close()

    @contextmanager
    def tx(self) -> Iterator[sqlite3.Connection]:
        self.db.execute("BEGIN IMMEDIATE")
        try:
            yield self.db
        except BaseException:
            self.db.execute("ROLLBACK")
            raise
        self.db.execute("COMMIT")

    @contextmanager
    def read(self) -> Iterator[sqlite3.Connection]:
        self.db.execute("BEGIN")
        try:
            yield self.db
        finally:
            self.db.execute("COMMIT")

    # --- rows ---------------------------------------------------------------------

    @staticmethod
    def _row(r: sqlite3.Row | None) -> Row | None:
        if r is None:
            return None
        d = {"extra": None, **dict(r)}  # a ledger opened to be read may lack the column
        for c in _JSON_COLUMNS:
            if d.get(c) is not None:
                d[c] = json.loads(d[c])
        return Row(d)

    def get(self, attempt_id: int) -> Row:
        row = self._row(self.db.execute("SELECT * FROM attempts WHERE id = ?", (attempt_id,)).fetchone())
        if row is None:
            raise KeyError(attempt_id)
        return row

    def find(self, where: str = "1", params: tuple = ()) -> list[Row]:
        cur = self.db.execute(f"SELECT * FROM attempts WHERE {where} ORDER BY id", params)
        return [self._row(r) for r in cur.fetchall()]

    def _event(self, db: sqlite3.Connection, attempt: int, frm: str | None, to: str, by: str | None = None, note: str | None = None) -> None:
        db.execute(
            "INSERT INTO events (attempt, at, from_state, to_state, by, note) VALUES (?, ?, ?, ?, ?, ?)",
            (attempt, now(), frm, to, by, note),
        )

    def transition(
        self,
        attempt_id: int,
        frm: str | tuple[str, ...],
        to: str,
        *,
        release: bool = False,
        by: str | None = None,
        note: str | None = None,
        check: Callable[[Row], None] | None = None,
        **fields: Any,
    ) -> Row:
        """Move a row this process holds from ``frm`` to ``to`` in one immediate transaction.

        ``fields`` are columns to set (JSON columns take Python values). With
        ``release`` the row is left with no owner (parked for any process). ``check`` runs
        inside the transaction on the row as it is there (it may read other rows) and
        refuses the transition by raising ``StateConflict``.
        """
        frm = (frm,) if isinstance(frm, str) else frm
        with self.tx() as db:
            row = self.get(attempt_id)
            if row.state not in frm or row.owner != self.owner.token:
                raise StateConflict(f"attempt {attempt_id} is {row.state} (owner {row.owner}), expected {frm}")
            if check is not None:
                check(row)
            try:
                self._set(db, attempt_id, to, release, fields)
            except sqlite3.IntegrityError as e:
                if not any(n in str(e) for n in ("attempts_history_item", "attempts_job_", "provider_ids")):
                    raise
                ids = fields.get("provider_ids") or {}
                whose = [o.client_request_id for o in self.find("provider = ? AND id != ?", (row.provider, attempt_id)) if "job" in ids and o.provider_ids.get("job") == ids["job"]]
                raise ProviderIdBound(f"{row.provider}'s job {ids['job']} is that of attempt {whose[0]} already" if whose else
                                      f"attempt {row.client_request_id}: {ids} is already bound to another attempt of this account") from None
            self._event(db, attempt_id, row.state, to, by, note)
            faults.point(f"{to}:before-commit")
        faults.point(f"{to}:after-commit")
        return self.get(attempt_id)

    def sheet(self, attempt_id: int, blob: str) -> None:
        """Names the page that shows a candidate. Nothing else reads it before the approval, so no process need hold the row."""
        with self.tx() as db:
            row = self.get(attempt_id)
            if row.state == DELIVERED:
                self._set(db, attempt_id, row.state, False, {"extra": {**(row.extra or {}), "sheet": blob}})

    def _set(self, db: sqlite3.Connection, attempt_id: int, state: str, release: bool, fields: Mapping[str, Any]) -> None:
        cols = dict(fields)
        for c in _JSON_COLUMNS:
            if c in cols and cols[c] is not None:
                cols[c] = jdump(cols[c])
        cols["state"] = state
        cols["updated_at"] = now()
        if release:
            cols["owner"] = None
        assign = ", ".join(f"{k} = ?" for k in cols)
        db.execute(f"UPDATE attempts SET {assign} WHERE id = ?", (*cols.values(), attempt_id))

    def commit_locked(self, attempt_id: int, write_id: int) -> Row:
        """``DELIVERED`` → ``LOCKED`` (the acknowledgement), recording the entry bytes for adoption.

        In the same transaction the lock write is marked done and other parked
        ``DELIVERED`` attempts of the asset are ``SUPERSEDED``.
        """
        with self.tx() as db:
            row = self.get(attempt_id)
            if row.state != DELIVERED or row.owner != self.owner.token:
                raise StateConflict(f"attempt {attempt_id} is {row.state} (owner {row.owner}), expected DELIVERED")
            entry = db.execute("SELECT entry FROM lock_writes WHERE id = ?", (write_id,)).fetchone()[0]
            self._set(db, attempt_id, LOCKED, True, {"entry": entry})
            self._finish_write(db, write_id, DONE)
            self._event(db, attempt_id, DELIVERED, LOCKED)
            for (other,) in db.execute(
                "SELECT id FROM attempts WHERE project=? AND scene=? AND asset=? AND state=? AND id != ? AND owner IS NULL",
                (row.project, row.scene, row.asset, DELIVERED, attempt_id),
            ).fetchall():
                self._set(db, other, SUPERSEDED, True, {})
                self._event(db, other, DELIVERED, SUPERSEDED, None, f"attempt {row.client_request_id} was locked")
            faults.point(f"{LOCKED}:before-commit")
        faults.point(f"{LOCKED}:after-commit")
        return self.get(attempt_id)

    # --- the lock-write journal ------------------------------------------------------

    def intend(
        self,
        kind: str,
        project: str,
        scene: str,
        asset: str,
        lock_dir: str,
        entry: bytes,
        entry_digest: str,
        expect: str | None,
        *,
        attempt: int | None = None,
        approval: Mapping[str, Any] | None = None,
        source: int | None = None,
    ) -> int:
        """Journal a lock write, checking in the same transaction that it may be made.

        ``attempt`` (a lock write): the attempt must be ``DELIVERED``, held by this
        process, and ``approval`` (recorded here if none is) must name its blob. An
        attempt has at most one live write: an earlier pending or blocked one is marked
        replaced. ``source`` (an adoption): the attempt must be ``LOCKED`` with exactly
        these entry bytes recorded.
        """
        at = now()
        with self.tx() as db:
            if source is not None:
                src = self.get(source)
                if src.state != LOCKED or src.entry != entry:
                    raise StateConflict(f"attempt {source} is {src.state}, not LOCKED with this entry")
            if attempt is not None:
                row = self.get(attempt)
                if row.state != DELIVERED or row.owner != self.owner.token:
                    raise StateConflict(f"attempt {attempt} is {row.state} (owner {row.owner}), expected DELIVERED")
                if (row.approval or approval or {}).get("blob") != row.blob:
                    raise StateConflict(f"attempt {attempt}: no approval names its blob")
                # A person's approval takes the place of a policy's whose write was blocked, never the other way round.
                if approval is not None and (row.approval is None or (
                        row.approval["by"] == ON_DELIVERY and approval["by"] != ON_DELIVERY)):
                    db.execute("UPDATE attempts SET approval = ?, updated_at = ? WHERE id = ?", (jdump(approval), at, attempt))
                db.execute(
                    "UPDATE lock_writes SET status = ?, updated_at = ? WHERE attempt = ? AND status IN (?, ?)",
                    (REPLACED, at, attempt, PENDING, BLOCKED),
                )
            cur = db.execute(
                """INSERT INTO lock_writes (kind, attempt, project, scene, asset, lock_dir, entry, entry_digest, expect,
                   status, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)""",
                (kind, attempt, project, scene, asset, lock_dir, entry, entry_digest, expect, PENDING, at, at),
            )
            faults.point("approval:before-commit" if approval is not None else "intent:before-commit")
        faults.point("approval:after-commit" if approval is not None else "intent:after-commit")
        return cur.lastrowid

    def _finish_write(self, db: sqlite3.Connection, write_id: int, status: str, note: str | None = None) -> None:
        db.execute("UPDATE lock_writes SET status = ?, note = ?, updated_at = ? WHERE id = ?", (status, note, now(), write_id))

    def finish_write(self, write_id: int, status: str, note: str | None = None) -> None:
        with self.tx() as db:
            self._finish_write(db, write_id, status, note)

    def writes(self, where: str = "1", params: tuple = ()) -> list[Row]:
        cur = self.db.execute(f"SELECT * FROM lock_writes WHERE {where} ORDER BY id", params)
        return [Row(dict(r)) for r in cur.fetchall()]

    def live_write(self, attempt_id: int) -> Row | None:
        """The attempt's pending or blocked lock write, if any."""
        rows = self.writes("attempt = ? AND status IN (?, ?)", (attempt_id, PENDING, BLOCKED))
        return rows[-1] if rows else None

    def update(self, attempt_id: int, *, release: bool = False, **fields: Any) -> Row:
        """Set columns of a row this process holds, without a state change."""
        with self.tx() as db:
            row = self.get(attempt_id)
            if row.owner != self.owner.token:
                raise StateConflict(f"attempt {attempt_id} is held by {row.owner}")
            self._set(db, attempt_id, row.state, release, fields)
        return self.get(attempt_id)

    def settle_lost(self, attempt_id: int, cost: str, by: str, note: str) -> Row:
        """Set the charged amount of a ``LOST`` row; recorded as an event (``by``, the amount replaced, ``note``)."""
        with self.tx() as db:
            row = self.get(attempt_id)
            if row.state != LOST:
                raise StateConflict(f"attempt {row.client_request_id} is {row.state}; only a LOST attempt is settled this way")
            db.execute("UPDATE attempts SET cost_amount = ?, updated_at = ? WHERE id = ?", (cost, now(), attempt_id))
            self._event(db, attempt_id, LOST, LOST, by,
                        f"charge settled at {cost} {row.cost_unit} (was {row.cost_amount}): {note}")
        return self.get(attempt_id)

    def release(self, attempt_id: int) -> None:
        with self.tx() as db:
            db.execute("UPDATE attempts SET owner = NULL WHERE id = ? AND owner = ?", (attempt_id, self.owner.token))

    def claim(self, attempt_id: int, journal_complete: Any) -> Row | None:
        """Take a row: free, or held by a dead process (with restart semantics). ``None`` if a live process holds it.

        Taking a row over from a dead process applies C6-D9's restart rules in the
        same transaction: ``RESERVED`` is abandoned (no call was made), and
        ``SUBMITTING`` with no complete journaled reply is an unknown outcome.
        ``journal_complete(attempt_id)`` says whether a reply was journaled.
        """
        with self.tx() as db:
            row = self.get(attempt_id)
            if row.owner == self.owner.token:
                return row
            if row.owner is not None and self.owner.alive(row.owner):
                return None
            orphan = row.owner is not None
            state = row.state
            if state == RESERVED:  # only the invocation that reserved it may submit it
                state = ABANDONED
            elif orphan and state == SUBMITTING and not journal_complete(attempt_id):
                state = UNKNOWN
            db.execute("UPDATE attempts SET owner = ? WHERE id = ?", (self.owner.token, attempt_id))
            if state != row.state:
                self._set(db, attempt_id, state, state in TERMINAL, {})
                self._event(db, attempt_id, row.state, state, None,
                            "restart: its process died" if orphan else "left unsent by its reserving invocation")
                faults.point(f"{state}:before-commit")
        if state != row.state:
            faults.point(f"{state}:after-commit")
        return self.get(attempt_id)

    # --- reservation (the linearization point) --------------------------------------

    def answers(self, r: Reservation, state: str) -> list[Row]:
        key = (r.project, r.scene, r.asset)
        if r.kind != "image" or "asked" not in (r.extra or {}):
            rows = self.find("project=? AND scene=? AND asset=? AND submission_hash=? AND state=?", (*key, r.submission_hash, state))
        else:
            rows = self.find("project=? AND scene=? AND asset=? AND tier=? AND state=?", (*key, r.tier, state))
        return [row for row in rows if row.blob not in r.refused and same_take(r, row)]

    def reserve(self, r: Reservation, *, dry_run: bool = False) -> New | InFlight | Adopt | Candidate | Refused | Unfit | Busy | Would:
        """Apply C6-D9's reservation rules in one transaction; the first that applies decides."""
        ctx = self.read() if dry_run else self.tx()
        with ctx as db:
            key = (r.project, r.scene, r.asset)
            unknown = db.execute(
                "SELECT client_request_id FROM attempts WHERE project=? AND scene=? AND asset=? AND state=?",
                (*key, UNKNOWN),
            ).fetchone()
            if unknown:  # rule 1
                return Refused(UNKNOWN_PENDING_RECONCILE, f"{r.asset}: attempt {unknown[0]} has an unknown outcome; reconcile or resolve it")
            inflight = self.find(
                f"project=? AND scene=? AND asset=? AND tier=? AND state IN ({','.join('?' * len(IN_FLIGHT))})",
                (*key, r.tier, *IN_FLIGHT),
            )
            for row in inflight:  # rule 2
                if row.submission_hash == r.submission_hash:
                    return InFlight(row)
            if inflight:
                return Refused(ATTEMPT_IN_FLIGHT, f"{r.asset} ({r.tier}): attempt {inflight[0].client_request_id} for another submission is in flight")
            if not r.regenerate:  # rule 3
                for state, outcome in ((LOCKED, Adopt), (DELIVERED, Candidate)):
                    rows = self.answers(r, state)
                    if rows and (state == LOCKED or len(rows) >= r.takes):
                        return outcome(rows[-1])
            spent = 0
            if r.refused:  # every other take that is paid for was reused above, so the count is of all there are
                alike = self.find("project=? AND scene=? AND asset=? AND submission_hash=?", (*key, r.submission_hash))
                refused = [row for row in alike if row.blob in r.refused]
                # A clone's first refusal may be of a take that isn't in its ledger. Its replacement remembers that one.
                spent = max([1, len(refused), *(1 + (row.extra or {}).get("refused_before", 0) for row in refused)])
                # A rigger can miss a leg once. After a second look, change the mesh, not its bones.
                if spent >= (2 if r.kind == "skeleton" else REFUSED_PER_INPUT):
                    return Unfit(spent, r.cap if r.floor >= r.cap else None)
            # Rule 4, as a high-water mark shared by every checkout of the ledger: the
            # greatest ordinal any attempt that counts carries (it reached SUBMITTING and
            # did not end FAILED on proof that nothing was created), or this checkout's
            # same-tier entry ordinal if higher. Ordinals are assigned from it, so a take
            # the provider never created leaves its ordinal to the next attempt.
            top = db.execute(
                "SELECT MAX(ordinal) FROM attempts WHERE project=? AND scene=? AND asset=? AND tier=?"
                " AND submitted_at IS NOT NULL AND NOT (state = ? AND not_created = 1)",
                (*key, r.tier, FAILED),
            ).fetchone()[0]
            count = max(top or 0, r.floor)
            if count >= r.cap:
                return Unfit(spent, r.cap) if r.refused else Refused(ATTEMPT_CAP_EXCEEDED, f"{r.asset} ({r.tier}): {count} attempts made, cap {r.cap}")
            go_ahead = None
            if r.needs_go_ahead:  # rule 5
                g = db.execute(
                    "SELECT by, at, request_hash FROM go_aheads WHERE project=? AND scene=? AND asset=? AND request_hash=? AND rendition=? ORDER BY id DESC",
                    (*key, r.request_hash, jdump(r.rendition)),
                ).fetchone()
                if g is None:
                    return Refused(GO_AHEAD_REQUIRED, f"{r.asset}: no go-ahead for request {r.request_hash} at {jdump(r.rendition)}")
                go_ahead = {"by": g[0], "at": g[1], "request_hash": g[2]}
            if r.max_in_flight is not None:  # provider concurrency, per account
                busy = db.execute(
                    "SELECT COUNT(*) FROM attempts WHERE account=? AND state IN (?, ?, ?)",
                    (r.account, RESERVED, SUBMITTING, SUBMITTED),
                ).fetchone()[0]
                # An unknown outcome may still be running at the provider: it keeps its slot
                # until the model's longest processing time after it was sent.
                t = time.time()
                for sub, hold in db.execute(
                    "SELECT submitted_at, max_processing_s FROM attempts WHERE account=? AND state=?", (r.account, UNKNOWN)
                ).fetchall():
                    if sub and hold and epoch(sub) + hold > t:
                        busy += 1
                if busy >= r.max_in_flight:
                    return Busy(busy)
            if r.one_by_one and (sending := db.execute("SELECT COUNT(*) FROM attempts WHERE account=? AND state IN (?, ?)", (r.account, RESERVED, SUBMITTING)).fetchone()[0]):
                return Busy(sending)
            if dry_run:
                return Would(count + 1)
            at = now()
            client_id = new_client_id()
            call = dict(r.call, client_request_id=client_id)
            extra = {**(r.extra or {}), "refused_before": spent} if spent else r.extra
            cur = db.execute(
                """INSERT INTO attempts (client_request_id, project, scene, asset, tier, kind, provider, model,
                   account, account_label, period, request_hash, submission_hash, identity, call, ordinal, state, owner,
                   lock_dir, lock_base, go_ahead, estimate_amount, estimate_unit, max_processing_s, created_at, updated_at, extra)
                   VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)""",
                (client_id, *key, r.tier, r.kind, r.provider, r.model, r.account, r.account_label, period_of(at),
                 r.request_hash, r.submission_hash, jdump(r.identity), jdump(call), count + 1, RESERVED,
                 self.owner.token, r.lock_dir, r.lock_base, jdump(go_ahead) if go_ahead else None,
                 r.estimate[0], r.estimate[1], r.max_processing_s, at, at, jdump(extra) if extra else None),
            )
            self._event(db, cur.lastrowid, None, RESERVED)
            faults.point(f"{RESERVED}:before-commit")
        faults.point(f"{RESERVED}:after-commit")
        return New(self.get(cur.lastrowid))

    def highest(self, row: Row) -> int:
        """The highest ordinal among the attempts of a row's asset and tier that count, its own included."""
        top = self.db.execute(
            "SELECT MAX(ordinal) FROM attempts WHERE project=? AND scene=? AND asset=? AND tier=? AND submitted_at IS NOT NULL"
            " AND NOT (state = ? AND not_created = 1)", (row.project, row.scene, row.asset, row.tier, FAILED)).fetchone()[0]
        return max(top or 0, row.ordinal)

    # --- records --------------------------------------------------------------------

    def declare(self, project: str, scene: str, script: str, by: str, said: Mapping[str, str]) -> dict[str, str]:
        """Records what the project's script, by its bytes, says of each asset (a digest) when ``by`` reads it; returns the assets that it
        declared otherwise to another scene, each with that scene."""
        with self.tx() as db:
            other = {}
            for asset, what in said.items():
                db.execute("INSERT OR IGNORE INTO declared VALUES (?,?,?,?,?,?)", (project, scene, script, asset, what, by))
                was, who = db.execute("SELECT said, by FROM declared WHERE project=? AND scene=? AND script=? AND asset=?",
                                      (project, scene, script, asset)).fetchone()
                if was != what:
                    other[asset] = who
            return other

    def add_go_ahead(self, project: str, scene: str, asset: str, request_hash: str, rendition: Mapping[str, Any], by: str) -> dict:
        at = now()
        with self.tx() as db:
            db.execute(
                "INSERT INTO go_aheads (project, scene, asset, request_hash, rendition, by, at) VALUES (?,?,?,?,?,?,?)",
                (project, scene, asset, request_hash, jdump(rendition), by, at),
            )
        return {"by": by, "at": at, "request_hash": request_hash}

    def scene_lock(self, project: str, scene: str, lock_dir: str, *, record: bool = True) -> str:
        """The lock directory the ledger knows for ``(project, scene)``, relative to the project
        root; with ``record``, ``lock_dir`` is remembered when none is known yet."""
        if not record or self.readonly:
            try:
                r = self.db.execute("SELECT lock_dir FROM scene_locks WHERE project = ? AND scene = ?", (project, scene)).fetchone()
            except sqlite3.OperationalError:  # a read-only ledger opened before the table existed knows none
                r = None
            return r[0] if r else lock_dir
        with self.tx() as db:
            db.execute("INSERT OR IGNORE INTO scene_locks (project, scene, lock_dir, at) VALUES (?, ?, ?, ?)",
                       (project, scene, lock_dir, now()))
            return db.execute("SELECT lock_dir FROM scene_locks WHERE project = ? AND scene = ?", (project, scene)).fetchone()[0]

    def remember_equivalence(self, frozen_blob: str, key: str) -> None:
        with self.tx() as db:
            db.execute("INSERT OR IGNORE INTO equivalences (frozen_blob, key, at) VALUES (?, ?, ?)", (frozen_blob, key, now()))

    def equivalent(self, frozen_blob: str, key: str) -> bool:
        return self.db.execute(
            "SELECT 1 FROM equivalences WHERE frozen_blob=? AND key=?", (frozen_blob, key)
        ).fetchone() is not None

    def record_frozen(self, key: str, width: int, height: int, blob: str) -> None:
        with self.tx() as db:
            db.execute("INSERT OR REPLACE INTO frozen (key, width, height, blob) VALUES (?,?,?,?)", (key, width, height, blob))

    def frozen_blob(self, key: str, width: int, height: int) -> str | None:
        r = self.db.execute("SELECT blob FROM frozen WHERE key=? AND width=? AND height=?", (key, width, height)).fetchone()
        return r[0] if r else None

    # --- reporting ------------------------------------------------------------------

    def report(self) -> list[dict]:
        """Per (provider, account, period): attempts by state, settled cost and open estimates per unit; and under ``listed``, where there is any,
        the cost that was booked by the provider's list since the call never said what it took."""
        groups: dict[tuple[str, str, str], dict] = {}
        for row in self.find():
            g = groups.setdefault(
                (row.provider, row.account, row.period),
                {"provider": row.provider, "account": row.account, "period": row.period, "states": {}, "settled": {}, "reserved": {}},
            )
            g["states"][row.state] = g["states"].get(row.state, 0) + 1
            if row.cost_amount is not None and row.state != ABANDONED:
                kind = g.setdefault("listed", {}) if COST in row.provider_ids else g["settled"]
                kind[row.cost_unit] = str(Decimal(kind.get(row.cost_unit, "0")) + Decimal(row.cost_amount))
            elif row.state in (SUBMITTING, SUBMITTED, UNKNOWN):
                g["reserved"][row.estimate_unit] = str(Decimal(g["reserved"].get(row.estimate_unit, "0")) + Decimal(row.estimate_amount))
        return [groups[k] for k in sorted(groups)]


def wait_until(predicate: Any, timeout: float, interval: float) -> bool:
    deadline = time.monotonic() + timeout
    while True:
        if predicate():
            return True
        if time.monotonic() >= deadline:
            return False
        time.sleep(interval)
