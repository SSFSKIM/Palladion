"""Ledger details: per-account concurrency, owner liveness, the spend report."""

from __future__ import annotations

import subprocess
import sys

from palladion_materializer import ledger as L
from palladion_materializer.adapters.mock import MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.core import Materializer

from helpers import image, manifest, speech


def _reservation(**kw):
    base = dict(
        project="demo", scene="riemann", asset="narr/a", tier="final", kind="speech", provider="mock",
        model="unrecoverable/speech", account="mock:local", account_label="mock:local",
        request_hash="sha256:" + "1" * 64, submission_hash="sha256:" + "2" * 64, rendition={}, identity={},
        call={"kind": "speech", "tier": "final", "spec": {}, "rendition": {}, "inputs": []}, cap=10, floor=0,
        estimate=("1", "credits"), lock_dir="/x", lock_base=None, needs_go_ahead=False, max_in_flight=2,
    )
    base.update(kw)
    return L.Reservation(**base)


def test_the_account_concurrency_limit_is_enforced_at_reservation(tmp_path):
    led = L.Ledger(tmp_path)
    try:
        assert isinstance(led.reserve(_reservation(asset="narr/a", submission_hash="sha256:" + "a" * 64)), L.New)
        assert isinstance(led.reserve(_reservation(asset="narr/b", submission_hash="sha256:" + "b" * 64)), L.New)
        assert isinstance(led.reserve(_reservation(asset="narr/c", submission_hash="sha256:" + "c" * 64)), L.Busy)
        assert isinstance(led.reserve(_reservation(asset="narr/c", account="mock:other")), L.New)
    finally:
        led.close()


def test_liveness_follows_the_process(tmp_path):
    led = L.Ledger(tmp_path)
    try:
        with subprocess.Popen(
            [sys.executable, "-c", "import sys, time; from palladion_materializer.ledger import Owner; from pathlib import Path;"
             "o = Owner(Path(sys.argv[1])); print(o.token, flush=True); time.sleep(60)", str(tmp_path / "run")],
            stdout=subprocess.PIPE, text=True,
        ) as child:
            token = child.stdout.readline().strip()
            assert led.owner.alive(token)
            child.kill()
            child.wait()
        assert not led.owner.alive(token)
        assert not (tmp_path / "run" / token).exists()
    finally:
        led.close()


def test_the_report_settles_cost_per_account_and_period(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    with Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                      adapters=[MockAdapter(store, tmp_path / "mock")]) as m:
        m.materialize(manifest(speech(), image()), tmp_path / "riemann.lock")
        (row,) = m.ledger.report()
    assert row["provider"] == "mock" and row["account"] == "mock:local" and len(row["period"]) == 7
    assert row["settled"] == {"credits": "19", "USD": "0.01"} and row["states"] == {"LOCKED": 1, "DELIVERED": 1}


def test_processes_opening_a_fresh_ledger_together_all_start(tmp_path):
    code = "import sys; from palladion_materializer.ledger import Ledger; Ledger(sys.argv[1]).close()"
    for trial in range(20):
        home = tmp_path / str(trial)
        procs = [subprocess.Popen([sys.executable, "-c", code, str(home)], stderr=subprocess.PIPE, text=True) for _ in range(4)]
        errors = [p.communicate()[1] for p in procs]
        assert [p.returncode for p in procs] == [0, 0, 0, 0], errors


def test_an_unknown_outcome_keeps_its_slot_for_the_processing_window_only(tmp_path):
    led = L.Ledger(tmp_path)
    try:
        res = led.reserve(_reservation(asset="narr/a", submission_hash="sha256:" + "a" * 64, max_in_flight=1, max_processing_s=60))
        row = res.row
        led.transition(row.id, L.RESERVED, L.SUBMITTING, submitted_at=L.now())
        led.transition(row.id, L.SUBMITTING, L.UNKNOWN)
        other = _reservation(asset="narr/b", submission_hash="sha256:" + "b" * 64, max_in_flight=1, max_processing_s=60)
        assert isinstance(led.reserve(other, dry_run=True), L.Busy)
        with led.tx() as db:
            db.execute("UPDATE attempts SET submitted_at = ? WHERE id = ?", ("2026-01-01T00:00:00Z", row.id))
        assert isinstance(led.reserve(other, dry_run=True), L.Would)
    finally:
        led.close()


def test_a_reservation_released_by_its_invocation_is_abandoned_by_the_next_claim(tmp_path):
    first, second = L.Ledger(tmp_path), L.Ledger(tmp_path)
    try:
        res = first.reserve(_reservation())
        assert isinstance(res, L.New)
        first.release(res.row.id)  # its invocation failed before sending and let go of it
        row = second.claim(res.row.id, lambda _id: False)
        assert row.state == L.ABANDONED and row.submitted_at is None and row.owner is None
    finally:
        first.close()
        second.close()


def test_a_ledger_of_an_earlier_development_build_is_refused_at_open(tmp_path):
    import sqlite3

    from helpers import Env

    env = Env(tmp_path)
    env.home.mkdir()
    db = sqlite3.connect(env.home / "ledger.sqlite3")
    db.execute("CREATE TABLE attempts (id INTEGER PRIMARY KEY, state TEXT)")
    db.commit()
    db.close()
    m, lock = env.checkout("a", manifest(speech()))
    for p in (env.cli("ledger", "report"), env.cli("plan", "--manifest", m, "--lock-dir", lock)):  # plan opens read-only
        assert p.returncode == 2 and "earlier development build" in p.stderr and "Traceback" not in p.stderr
    L.Ledger(tmp_path / "new").close()  # a fresh ledger opens, and opens again
    L.Ledger(tmp_path / "new").close()
