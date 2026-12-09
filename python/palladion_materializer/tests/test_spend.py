"""Spend (C6 M2; the A5 bullet against the mock): operating-system processes, real kills."""

from __future__ import annotations

import json
import shutil
import time

import pytest

from palladion_materializer.formats import dump_bytes, read_lock

from helpers import Env, image, manifest, outcomes, speech, tree, video


@pytest.fixture
def env(tmp_path):
    return Env(tmp_path)


def _candidate_blob(env, asset):
    rows = [r for r in env.rows() if r["asset"] == asset and r["state"] == "DELIVERED"]
    assert len(rows) == 1, rows
    return rows[0]["blob"]


def _approve(env, lock, asset, blob=None, **kw):
    return env.cli("approve", "--lock-dir", lock, asset, blob or _candidate_blob(env, asset), "--by", "owner", **kw)


def test_two_processes_racing_for_one_remaining_attempt_make_one_call(env):
    m, lock = env.checkout("a", manifest(image(cap={"draft": 1})))
    gates = [env.root / f"go-{i}" for i in range(2)]
    procs = [
        env.spawn("materialize", "--manifest", m, "--lock-dir", lock, faults=f"reserve:before=wait:{gate}")
        for gate in gates
    ]
    try:
        deadline = time.monotonic() + 30
        while not all(gate.with_name(gate.name + ".reached").exists() for gate in gates):
            for p in procs:  # one that exits before the reservation has refused or crashed: say why, at once
                assert p.poll() is None, f"a process ended before the reservation: {p.communicate()}"
            assert time.monotonic() < deadline, "both processes should reach the reservation"
            time.sleep(0.005)
        for gate in gates:  # both processes are at the reservation: release them together
            gate.touch()
        results = [p.communicate(timeout=60) for p in procs]
    finally:
        for p in procs:
            if p.poll() is None:
                p.kill()
                p.communicate()
    assert [p.returncode for p in procs] == [0, 0], results
    assert len(env.calls()) == 1
    for out, _err in results:
        assert json.loads(out)["outcomes"][0]["outcome"] == "candidate"


def test_beyond_the_cap_is_refused_with_no_call(env):
    m, lock = env.checkout("a", manifest(image(cap={"draft": 1})))
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["outcome"] == "candidate"
    env.cli("reject", "--lock-dir", lock, "gen/sketch", _candidate_blob(env, "gen/sketch"), "--by", "owner")
    for extra in ((), ("--regenerate",)):
        p = env.materialize(m, lock, "gen/sketch", extra=extra)
        assert p.returncode == 1
        assert outcomes(p)["gen/sketch"]["code"] == "ATTEMPT_CAP_EXCEEDED"
    assert len(env.calls()) == 1


def test_final_without_a_go_ahead_or_with_one_for_another_request_is_refused(env):
    m, lock = env.checkout("a", manifest(image(tier="final")))
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["code"] == "GO_AHEAD_REQUIRED"
    assert env.cli("go-ahead", "--manifest", m, "--lock-dir", lock, "gen/sketch", "--by", "owner").returncode == 0
    m.write_bytes(dump_bytes(manifest(image(tier="final", prompt="an edited prompt"))))
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["code"] == "GO_AHEAD_REQUIRED"
    assert env.calls() == [] and env.rows() == []


def test_approval_is_by_hash_and_nothing_else_writes_the_entry(env):
    m, lock = env.checkout("a", manifest(image()))
    env.materialize(m, lock)
    before = tree(lock)
    assert list(before) == ["lock.json"]
    wrong = "sha256:" + "0" * 64
    p = _approve(env, lock, "gen/sketch", wrong)
    assert p.returncode == 1 and "APPROVAL_HASH_MISMATCH" in p.stderr
    assert tree(lock) == before
    blob = _candidate_blob(env, "gen/sketch")
    assert outcomes(_approve(env, lock, "gen/sketch", blob))["gen/sketch"]["outcome"] == "locked"
    entry = read_lock(lock).assets["gen/sketch"]
    assert entry["blob"] == entry["approval"]["blob"] == blob and entry["approval"]["by"] == "owner"
    prov = entry["provenance"]
    assert prov["account"] == "mock:local" and prov["client_request_id"].startswith("pldn-") and prov["cost"] == {"amount": "0.01", "unit": "USD"}


def test_a_dropped_reply_stays_unknown_and_no_run_calls_again(env):
    m, lock = env.checkout("a", manifest(image()))
    p = env.materialize(m, lock, mock_faults="drop_reply")
    assert outcomes(p)["gen/sketch"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    for extra in ((), ("--regenerate",), ("--regenerate",)):
        p = env.materialize(m, lock, "gen/sketch", extra=extra)
        assert outcomes(p)["gen/sketch"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    p = env.cli("reconcile")  # exit 1: an outcome still needs a person
    assert p.returncode == 1 and outcomes(p)["gen/sketch"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert len(env.calls()) == 1 and env.states() == ["UNKNOWN_PENDING_RECONCILE"]
    p = env.cli("resolve", "gen/sketch", "--charged-lost", "--cost", "0.01", "--by", "owner", "--note", "provider shows a charge")
    assert outcomes(p)["gen/sketch"]["outcome"] == "lost"
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["outcome"] == "candidate"
    assert len(env.calls()) == 2


# Kill points after the provider accepted the call, in order, for the recoverable mock.
AFTER_ACCEPT = [
    "mock:accepted",  # before the job id is stored or the reply journaled
    "journal:after-write",
    "SUBMITTED:before-commit",
    "SUBMITTED:after-commit",
    "fetch:after-put",
    "FETCHED:before-commit",
    "FETCHED:after-commit",
    "push:after",
    "receipt:after",
    "DELIVERED:before-commit",
    "DELIVERED:after-commit",
]
APPROVE_POINTS = [
    "approval:after-commit",  # approval and lock-write intent, one transaction
    "lockfile:after-rename",  # the entry renamed into place, its directories not yet flushed
    "lockfile:after-write",  # immediately before the commit of LOCKED
    "LOCKED:before-commit",
    "LOCKED:after-commit",
]


def _finish(env, m, lock, asset):
    """Rerun until the asset is LOCKED: a plain run (the walk), then an approval if one is still needed."""
    env.materialize(m, lock)
    if not any(r["state"] == "LOCKED" for r in env.rows()):
        assert outcomes(_approve(env, lock, asset))[asset]["outcome"] == "locked"


@pytest.mark.parametrize("point", AFTER_ACCEPT)
def test_recoverable_kill_after_acceptance_loses_nothing(env, point):
    m, lock = env.checkout("a", manifest(image(model="recoverable/image")))
    p = env.materialize(m, lock, faults=point)
    assert p.returncode == -9, (p.returncode, p.stderr)
    _finish(env, m, lock, "gen/sketch")
    assert len(env.calls()) == 1
    assert env.states() == ["LOCKED"]
    entry = read_lock(lock).assets["gen/sketch"]
    assert entry["provenance"]["client_request_id"] == env.calls()[0]["client_request_id"]


@pytest.mark.parametrize("point", APPROVE_POINTS)
def test_kill_around_the_lock_acknowledgement_loses_nothing(env, point):
    m, lock = env.checkout("a", manifest(image(model="recoverable/image")))
    env.materialize(m, lock)
    p = _approve(env, lock, "gen/sketch", faults=point)
    assert p.returncode == -9, (p.returncode, p.stderr)
    assert env.cli("reconcile").returncode == 0  # reconciliation alone closes a durably approved row
    assert len(env.calls()) == 1 and env.states() == ["LOCKED"]
    assert [w["status"] for w in env.writes()] == ["done"]
    entry = read_lock(lock).assets["gen/sketch"]
    assert entry["approval"]["blob"] == entry["blob"]


def test_recoverable_video_kill_before_the_job_id_is_stored(env):
    m, lock = env.checkout("a", manifest(video()))
    assert env.materialize(m, lock, faults="mock:accepted").returncode == -9
    assert env.states() == ["SUBMITTING"]
    assert outcomes(env.materialize(m, lock))["gen/clip"]["outcome"] == "candidate"
    assert len(env.calls()) == 1 and env.states() == ["DELIVERED"]
    assert outcomes(_approve(env, lock, "gen/clip"))["gen/clip"]["outcome"] == "locked"
    assert read_lock(lock).assets["gen/clip"]["media"]["frames"] == 60


@pytest.mark.parametrize("model", ["recoverable/image", "unrecoverable/image"])
def test_kill_after_submitting_commits_before_the_call_is_sent(env, model):
    m, lock = env.checkout("a", manifest(image(model=model)))
    assert env.materialize(m, lock, faults="SUBMITTING:after-commit").returncode == -9
    for _ in range(3):
        p = env.materialize(m, lock)
        assert outcomes(p)["gen/sketch"]["code"] == "UNKNOWN_PENDING_RECONCILE"
        assert env.calls() == [] and env.states() == ["UNKNOWN_PENDING_RECONCILE"]
    p = env.cli("resolve", "gen/sketch", "--not-created", "--by", "owner", "--note", "the mock's log shows no call")
    assert outcomes(p)["gen/sketch"]["outcome"] == "failed"
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["outcome"] == "candidate"
    assert len(env.calls()) == 1


def test_non_recoverable_kill_after_the_reply_is_journaled_loses_nothing(env):
    m, lock = env.checkout("a", manifest(speech()))
    assert env.materialize(m, lock, faults="journal:after-write").returncode == -9
    assert env.states() == ["SUBMITTING"]
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"
    assert len(env.calls()) == 1 and env.states() == ["LOCKED"]
    entry = read_lock(lock).assets["narr/intro"]
    assert entry["approval"]["by"] == "policy:speech-auto" and entry["speech"]["words"][0]["w"] == "Here"


def test_a_kill_before_submitting_abandons_the_reservation_without_counting(env):
    m, lock = env.checkout("a", manifest(image(cap={"draft": 1})))
    assert env.materialize(m, lock, faults="RESERVED:after-commit").returncode == -9
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["outcome"] == "candidate"
    assert env.states() == ["ABANDONED", "DELIVERED"] and len(env.calls()) == 1


@pytest.mark.parametrize("faults,after", [
    ("SUBMITTING:before-commit=raise", "ABANDONED"),  # the failed step abandons its own reservation
    ("SUBMITTING:before-commit=raise,ABANDONED:before-commit=raise", "RESERVED"),  # left ownerless instead
])
def test_a_reservation_whose_send_failed_is_never_sent_by_another_invocation(env, faults, after):
    m, lock = env.checkout("a", manifest(image(cap={"draft": 1})))
    p = env.materialize(m, lock, faults=faults)
    assert p.returncode == 1 and outcomes(p)["gen/sketch"]["outcome"] == "error"
    assert env.states() == [after] and env.rows()[0]["owner"] is None
    assert env.cli("reconcile").returncode == 0
    assert env.states() == ["ABANDONED"] and env.calls() == []
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["outcome"] == "candidate"  # it never counted
    assert len(env.calls()) == 1


def test_a_failed_fetch_is_a_retryable_failure_and_a_running_job_is_not(env):
    m, lock = env.checkout("a", manifest(video()))
    p = env.materialize(m, lock, mock_faults="fetch_error")
    assert p.returncode == 1 and outcomes(p)["gen/clip"]["outcome"] == "error"
    assert env.states() == ["SUBMITTED"]
    p = env.cli("reconcile", mock_faults="fetch_error")
    assert p.returncode == 1 and outcomes(p)["gen/clip"]["outcome"] == "error"
    p = env.cli("reconcile")
    assert p.returncode == 0 and outcomes(p)["gen/clip"]["outcome"] == "candidate"
    assert len(env.calls()) == 1
    # A job still at work is no failure: the walk leaves it, and the run succeeds.
    m2, lock2 = env.checkout("b", manifest(video("gen/slow", prompt="slow")))
    assert env.materialize(m2, lock2, faults="SUBMITTED:after-commit", mock_faults="pending=1000").returncode == -9
    p = env.cli("reconcile")
    assert p.returncode == 0 and json.loads(p.stdout)["outcomes"] == []
    assert env.states() == ["DELIVERED", "SUBMITTED"]


def test_speech_whose_checkout_was_moved_away_waits_for_an_approve_naming_one(env):
    m, lock = env.checkout("a", manifest(speech()))
    assert env.materialize(m, lock, faults="DELIVERED:after-commit").returncode == -9
    shutil.rmtree(lock.parent)  # the reserving checkout is gone
    p = env.cli("reconcile")
    assert p.returncode == 1 and outcomes(p)["narr/intro"]["code"] == "LOCK_WRITE_PENDING"
    assert not lock.parent.exists() and env.states() == ["DELIVERED"]
    _, elsewhere = env.checkout("b")
    p = _approve(env, elsewhere, "narr/intro")
    assert outcomes(p)["narr/intro"]["outcome"] == "locked" and env.states() == ["LOCKED"]
    assert read_lock(elsewhere).assets["narr/intro"]["approval"]["by"] == "policy:speech-auto"
    assert len(env.calls()) == 1


def test_a_plain_rerun_reports_the_candidate_and_regenerate_makes_one_more(env):
    m, lock = env.checkout("a", manifest(image(cap={"draft": 2})))
    env.materialize(m, lock)
    first = _candidate_blob(env, "gen/sketch")
    o = outcomes(env.materialize(m, lock))["gen/sketch"]
    assert o["outcome"] == "candidate" and o["blob"] == first
    assert len(env.calls()) == 1
    o = outcomes(env.materialize(m, lock, "gen/sketch", extra=("--regenerate",)))["gen/sketch"]
    assert o["outcome"] == "candidate" and o["blob"] != first
    assert len(env.calls()) == 2
    o = outcomes(env.materialize(m, lock, "gen/sketch", extra=("--regenerate",)))["gen/sketch"]
    assert o["code"] == "ATTEMPT_CAP_EXCEEDED" and len(env.calls()) == 2


@pytest.mark.parametrize("make", [image, speech])
def test_a_second_checkout_adopts_the_locked_entry_with_no_call(env, make):
    doc = manifest(make())
    asset = doc["requests"][0]["id"]
    m_a, lock_a = env.checkout("a", doc)
    m_b, lock_b = env.checkout("b", doc)
    env.materialize(m_a, lock_a)
    if make is image:
        _approve(env, lock_a, asset)
    o = outcomes(env.materialize(m_b, lock_b))[asset]
    assert o["outcome"] == "adopted"
    assert len(env.calls()) == 1
    path = f"assets/{asset}.json"
    assert tree(lock_b)[path] == tree(lock_a)[path]


def test_kill_before_locked_then_a_run_elsewhere_commits_from_the_first_checkout(env):
    doc = manifest(image(), speech())
    m_a, lock_a = env.checkout("a", doc)
    m_b, lock_b = env.checkout("b", doc)
    env.materialize(m_a, lock_a, "gen/sketch")
    assert _approve(env, lock_a, "gen/sketch", faults="lockfile:after-write").returncode == -9
    written = tree(lock_a)["assets/gen/sketch.json"]
    env.materialize(m_b, lock_b, "narr/intro")  # a run from the other checkout
    assert "assets/gen/sketch.json" not in tree(lock_b)
    assert [r["state"] for r in env.rows() if r["asset"] == "gen/sketch"] == ["LOCKED"]
    assert tree(lock_a)["assets/gen/sketch.json"] == written


def test_kill_before_locked_with_the_entry_replaced_stays_pending(env):
    doc = manifest(image(), speech())
    m_a, lock_a = env.checkout("a", doc)
    m_b, lock_b = env.checkout("b", doc)
    env.materialize(m_a, lock_a, "gen/sketch")
    assert _approve(env, lock_a, "gen/sketch", faults="lockfile:after-write").returncode == -9
    # Another binding replaces the first checkout's entry (here: the same take, approved by someone else).
    path = lock_a / "assets/gen/sketch.json"
    other = json.loads(path.read_text())
    other["approval"]["by"] = "someone-else"
    path.chmod(0o644)
    path.write_bytes(dump_bytes(other))
    replaced = path.read_bytes()
    p = env.materialize(m_b, lock_b, "narr/intro")
    walked = {o["asset"]: o for o in json.loads(p.stdout)["walked"]}
    assert walked["gen/sketch"]["code"] == "LOCK_WRITE_PENDING"
    assert path.read_bytes() == replaced and "assets/gen/sketch.json" not in tree(lock_b)
    row = [r for r in env.rows() if r["asset"] == "gen/sketch"][0]
    assert row["state"] == "DELIVERED" and [w["status"] for w in env.writes() if w["asset"] == "gen/sketch"] == ["blocked"]
    env.materialize(m_a, lock_a, "narr/intro")  # further runs leave it pending
    assert path.read_bytes() == replaced
    # Rerunning approve against a named checkout completes it there.
    assert outcomes(_approve(env, lock_b, "gen/sketch", row["blob"]))["gen/sketch"]["outcome"] == "locked"
    assert json.loads(tree(lock_b)["assets/gen/sketch.json"])["approval"]["by"] == "owner"
    assert len([c for c in env.calls() if c["kind"] == "image"]) == 1


def _entry_with_attempts(env, lock, m, n):
    """Lock the n-th draft take of gen/sketch in ``lock``."""
    env.materialize(m, lock)
    for _ in range(n - 1):
        env.materialize(m, lock, "gen/sketch", extra=("--regenerate",))
    rows = [r for r in env.rows() if r["state"] == "DELIVERED"]
    last = max(rows, key=lambda r: r["ordinal"])
    _approve(env, lock, "gen/sketch", last["blob"])
    entry = read_lock(lock).assets["gen/sketch"]
    assert entry["provenance"]["attempt"] == n
    return entry


def test_the_entry_of_the_same_tier_is_a_floor_on_the_cap(tmp_path):
    first = Env(tmp_path / "host1")
    m, lock = first.checkout("a", manifest(image(cap={"draft": 3})))
    _entry_with_attempts(first, lock, m, 3)
    fresh = Env(tmp_path / "host2")  # an empty ledger, the same remote
    fresh.remote = first.remote
    p = fresh.materialize(m, lock, "gen/sketch", extra=("--regenerate",))
    assert outcomes(p)["gen/sketch"]["code"] == "ATTEMPT_CAP_EXCEEDED"
    assert fresh.calls() == []


def test_a_draft_entry_is_no_floor_on_the_final_cap(tmp_path):
    first = Env(tmp_path / "host1")
    m, lock = first.checkout("a", manifest(image(cap={"draft": 3, "final": 3})))
    _entry_with_attempts(first, lock, m, 3)
    fresh = Env(tmp_path / "host2")
    fresh.remote = first.remote
    m.write_bytes(dump_bytes(manifest(image(tier="final", cap={"draft": 3, "final": 3}))))
    assert fresh.cli("go-ahead", "--manifest", m, "--lock-dir", lock, "gen/sketch", "--by", "owner").returncode == 0
    o = outcomes(fresh.materialize(m, lock))["gen/sketch"]
    assert o["outcome"] == "candidate" and o["tier"] == "final"
    assert len(fresh.calls()) == 1 and fresh.rows()[0]["ordinal"] == 1


def test_with_the_remote_failing_nothing_passes_fetched(env, tmp_path):
    m, lock = env.checkout("a", manifest(speech()))
    broken = tmp_path / "not-a-directory"
    broken.write_text("")
    for _ in range(2):
        p = env.materialize(m, lock, remote=f"file://{broken}")
        assert p.returncode == 1 and outcomes(p)["narr/intro"]["outcome"] == "pending-remote"
        assert env.states() == ["FETCHED"] and list(tree(lock)) == ["lock.json"]
    p = env.cli("reconcile", remote=f"file://{broken}")  # the walk reports it too, as unfinished
    assert p.returncode == 1 and outcomes(p)["narr/intro"]["outcome"] == "pending-remote"
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"
    assert len(env.calls()) == 1 and env.states() == ["LOCKED"]


def test_two_project_directories_share_attempt_counts_through_one_ledger(env):
    doc = manifest(image(cap={"draft": 1}))
    m_a, lock_a = env.checkout("project-a", doc)
    m_b, lock_b = env.checkout("project-b", doc)
    env.materialize(m_a, lock_a)
    env.cli("reject", "--lock-dir", lock_a, "gen/sketch", _candidate_blob(env, "gen/sketch"), "--by", "owner")
    assert outcomes(env.materialize(m_b, lock_b))["gen/sketch"]["code"] == "ATTEMPT_CAP_EXCEEDED"
    assert len(env.calls()) == 1
    ledger = env.home / "ledger.sqlite3"
    assert ledger.exists() and not ledger.is_relative_to(m_a.parent) and not ledger.is_relative_to(m_b.parent)


def test_the_floor_and_local_attempts_add_up_for_the_last_remaining_attempt(tmp_path):
    """An entry of attempt 1 under cap 2, in a fresh ledger: one more take, then no more,
    from that checkout or from another checkout of the ledger that lacks the entry."""
    first = Env(tmp_path / "host1")
    doc = manifest(image(cap={"draft": 2}))
    m, lock = first.checkout("a", doc)
    _entry_with_attempts(first, lock, m, 1)
    fresh = Env(tmp_path / "host2")
    fresh.remote = first.remote
    o = outcomes(fresh.materialize(m, lock, "gen/sketch", extra=("--regenerate",)))["gen/sketch"]
    assert o["outcome"] == "candidate" and fresh.rows()[0]["ordinal"] == 2
    m_b, lock_b = fresh.checkout("b", doc)  # shares host2's ledger; has no entry, so no floor
    o = outcomes(fresh.materialize(m_b, lock_b, "gen/sketch", extra=("--regenerate",)))["gen/sketch"]
    assert o["code"] == "ATTEMPT_CAP_EXCEEDED"
    o = outcomes(fresh.materialize(m, lock, "gen/sketch", extra=("--regenerate",)))["gen/sketch"]
    assert o["code"] == "ATTEMPT_CAP_EXCEEDED"
    assert len(fresh.calls()) == 1 and [r["ordinal"] for r in fresh.rows()] == [2]


def test_reject_after_a_kill_past_the_entry_write_finds_it_bound(env):
    m, lock = env.checkout("a", manifest(image()))
    env.materialize(m, lock)
    blob = _candidate_blob(env, "gen/sketch")
    assert _approve(env, lock, "gen/sketch", blob, faults="lockfile:after-write").returncode == -9
    p = env.cli("reject", "--lock-dir", lock, "gen/sketch", blob, "--by", "owner")
    assert outcomes(p)["gen/sketch"]["outcome"] == "locked"
    assert env.states() == ["LOCKED"] and read_lock(lock).assets["gen/sketch"]["blob"] == blob


def test_adoption_is_journaled(env):
    doc = manifest(image())
    m_a, lock_a = env.checkout("a", doc)
    m_b, lock_b = env.checkout("b", doc)
    env.materialize(m_a, lock_a)
    _approve(env, lock_a, "gen/sketch")
    assert env.materialize(m_b, lock_b, faults="intent:after-commit").returncode == -9
    assert [w["kind"] for w in env.writes()] == ["lock", "adopt"] and env.writes()[1]["status"] == "pending"
    env.cli("reconcile")
    assert [w["status"] for w in env.writes()] == ["done", "done"]
    assert tree(lock_b)["assets/gen/sketch.json"] == tree(lock_a)["assets/gen/sketch.json"]


@pytest.mark.parametrize("bound_meanwhile", [False, True])
def test_a_process_waiting_on_another_adopts_its_locked_speech(env, bound_meanwhile):
    """With ``bound_meanwhile``, another host binds b's checkout while b waits: b's adoption
    is conditioned on the checkout as b found it, so it is blocked and the binding stands."""
    doc = manifest(speech())
    m_a, lock_a = env.checkout("a", doc)
    m_b, lock_b = env.checkout("b", doc)
    if bound_meanwhile:
        other = Env(env.root / "other-host")
        other.remote = env.remote
        m_o, lock_o = other.checkout("c", doc)
        assert outcomes(other.materialize(m_o, lock_o))["narr/intro"]["outcome"] == "locked"
    gate_a, gate_b = env.root / "gate-a", env.root / "gate-b"
    a = env.spawn("materialize", "--manifest", m_a, "--lock-dir", lock_a, faults=f"journal:after-write=wait:{gate_a}")
    b = None
    try:
        deadline = time.monotonic() + 30
        while not gate_a.with_name("gate-a.reached").exists():
            assert time.monotonic() < deadline
            time.sleep(0.005)
        b = env.spawn("materialize", "--manifest", m_b, "--lock-dir", lock_b, faults=f"drive:waiting=wait:{gate_b}")
        while not gate_b.with_name("gate-b.reached").exists():  # b waits on a's attempt
            assert time.monotonic() < deadline
            time.sleep(0.005)
        if bound_meanwhile:
            (lock_b / "assets/narr").mkdir(parents=True)
            shutil.copyfile(lock_o / "assets/narr/intro.json", lock_b / "assets/narr/intro.json")
        gate_a.touch()
        gate_b.touch()
        out_a, out_b = a.communicate(timeout=60)[0], b.communicate(timeout=60)[0]
    finally:
        for p in (a, b):
            if p is not None and p.poll() is None:
                p.kill()
                p.communicate()
    assert json.loads(out_a)["outcomes"][0]["outcome"] == "locked"
    assert len(env.calls()) == 1
    if bound_meanwhile:
        o = json.loads(out_b)["outcomes"][0]
        assert o["outcome"] == "error" and "adoption blocked" in o["message"]
        assert tree(lock_b)["assets/narr/intro.json"] == tree(lock_o)["assets/narr/intro.json"]
    else:
        assert json.loads(out_b)["outcomes"][0]["outcome"] == "adopted"
        assert tree(lock_b)["assets/narr/intro.json"] == tree(lock_a)["assets/narr/intro.json"]


@pytest.mark.parametrize("model,outcome,calls", [("unrecoverable/image", "unknown", 1), ("recoverable/image", "candidate", 1)])
def test_an_unreadable_reply_is_an_unknown_outcome_never_resubmitted(env, model, outcome, calls):
    m, lock = env.checkout("a", manifest(image(model=model)))
    o = outcomes(env.materialize(m, lock, mock_faults="garbled_reply"))["gen/sketch"]
    assert o["outcome"] == outcome
    for _ in range(2):
        env.materialize(m, lock)
    assert len(env.calls()) == calls
    if outcome == "unknown":
        assert env.states() == ["UNKNOWN_PENDING_RECONCILE"]
        assert (env.home / "journal" / str(env.rows()[0]["id"])).read_bytes().startswith(b"<html>")


def test_a_transient_poll_failure_parks_the_row_and_the_run_goes_on(env):
    m, lock = env.checkout("a", manifest(image("gen/a", model="recoverable/image"), image("gen/b", prompt="other")))
    p = env.materialize(m, lock, mock_faults="poll_error")
    res = outcomes(p)
    assert p.returncode == 1 and res["gen/a"]["outcome"] == "error" and res["gen/b"]["outcome"] == "candidate"
    assert [r["state"] for r in env.rows()] == ["SUBMITTING", "DELIVERED"]  # parked with its reply journaled
    assert outcomes(env.materialize(m, lock))["gen/a"]["outcome"] == "candidate"
    assert len(env.calls()) == 2


def test_a_proven_non_creation_does_not_count_against_the_cap(env):
    """C6-D9 rule 4: a refusal at submit (nothing created) uses no take; a job created and then failed does."""
    m, lock = env.checkout("a", manifest(image(cap={"draft": 1}), video(cap={"draft": 1})))
    for _ in range(2):  # refused before anything was created, twice: the one take is still there
        p = env.materialize(m, lock, "gen/sketch", mock_faults="reject")
        assert outcomes(p)["gen/sketch"]["outcome"] == "failed"
    o = outcomes(env.materialize(m, lock, "gen/sketch"))["gen/sketch"]
    assert o["outcome"] == "candidate"
    assert [r["ordinal"] for r in env.rows()] == [1, 1, 1]  # the take that counted is the first
    p = env.materialize(m, lock, "gen/clip", mock_faults="job_fails")  # created, then failed: counts
    assert outcomes(p)["gen/clip"]["outcome"] == "failed"
    p = env.materialize(m, lock, "gen/clip")
    assert outcomes(p)["gen/clip"]["code"] == "ATTEMPT_CAP_EXCEEDED"
    assert len(env.calls()) == 2


def test_a_person_ruling_nothing_was_created_uses_no_take(env):
    m, lock = env.checkout("a", manifest(image(cap={"draft": 1})))
    assert env.materialize(m, lock, faults="SUBMITTING:after-commit").returncode == -9
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    env.cli("resolve", "gen/sketch", "--not-created", "--by", "owner", "--note", "the mock's log shows no call")
    assert outcomes(env.materialize(m, lock))["gen/sketch"]["outcome"] == "candidate"
    assert len(env.calls()) == 1


def test_retries_of_proven_non_creations_are_bounded_inside_one_invocation(env, monkeypatch):
    from palladion_materializer.core import Materializer

    m, lock = env.checkout("a", manifest(image(cap={"draft": 1})))
    for k, v in env.env(mock_faults="reject").items():
        monkeypatch.setenv(k, v)
    with Materializer() as mat:
        doc = json.loads(m.read_text())
        assert mat.materialize(doc, lock).outcomes[0].outcome == "failed"
        again = mat.materialize(doc, lock).outcomes[0]
    assert again.code == "ATTEMPT_CAP_EXCEEDED" and "invocation" in again.message
    assert len((env.mock_dir / "rejected.jsonl").read_text().splitlines()) == 1


def test_a_charged_lost_ruling_records_the_amount_the_provider_charged(env):
    """Spend is booked at what the account was charged: --charged-lost needs the amount, never the estimate."""
    m, lock = env.checkout("a", manifest(image()))
    env.materialize(m, lock, mock_faults="drop_reply")
    resolve = ("resolve", "gen/sketch", "--by", "owner", "--note", "charged per the provider's activity log")
    for bad in (("--charged-lost",), ("--not-created", "--cost", "0.008"), ("--charged-lost", "--cost", "-1"),
                ("--charged-lost", "--cost", "1e3"), ("--charged-lost", "--cost", "0.0.1")):
        p = env.cli(*resolve, *bad)
        assert p.returncode == 2, (bad, p.stdout, p.stderr)
    assert env.states() == ["UNKNOWN_PENDING_RECONCILE"]
    p = env.cli(*resolve, "--charged-lost", "--cost", "0.008")
    assert outcomes(p)["gen/sketch"]["outcome"] == "lost"
    (row,) = env.rows()
    assert (row["cost_amount"], row["cost_unit"], row["estimate_amount"]) == ("0.008", "USD", "0.01")
    (report,) = json.loads(env.cli("ledger", "report").stdout)
    assert report["settled"] == {"USD": "0.008"} and report["states"] == {"LOST": 1}


def test_a_lost_attempts_charge_is_settled_by_a_named_audited_act(env):
    m, lock = env.checkout("a", manifest(image()))
    env.materialize(m, lock, mock_faults="drop_reply")
    (row,) = env.rows()
    cid = row["client_request_id"]
    settle = ("ledger", "settle", "--attempt", cid, "--by", "owner", "--note", "the account's activity shows 0.0075")
    assert env.cli(*settle, "--cost", "0.0075").returncode == 2  # only a LOST attempt is settled this way
    env.cli("resolve", "gen/sketch", "--charged-lost", "--cost", "0.01", "--by", "owner", "--note", "first reading")
    assert env.cli(*settle, "--cost", "x").returncode == 2
    assert env.cli("ledger", "settle", "--attempt", "pldn-" + "0" * 32, "--cost", "1", "--by", "o", "--note", "n").returncode == 2
    p = env.cli(*settle, "--cost", "0.0075")
    assert p.returncode == 0 and json.loads(p.stdout)["cost"] == {"amount": "0.0075", "unit": "USD"}
    (report,) = json.loads(env.cli("ledger", "report").stdout)
    assert report["settled"] == {"USD": "0.0075"} and report["states"] == {"LOST": 1}
    import sqlite3

    db = sqlite3.connect(env.home / "ledger.sqlite3")
    by, note = db.execute("SELECT by, note FROM events WHERE from_state = 'LOST' AND to_state = 'LOST'").fetchone()
    db.close()
    assert by == "owner" and "0.0075 USD (was 0.01)" in note and "activity shows" in note


def test_resolve_decides_on_the_claimed_row_not_the_lookup(env, monkeypatch):
    """A reconcile marking the delivery unusable between lookup and claim keeps --not-created out."""
    from palladion_materializer.adapters import UNUSABLE
    from palladion_materializer.core import Materializer, UsageError

    m, lock = env.checkout("a", manifest(image()))
    env.materialize(m, lock, mock_faults="drop_reply")
    monkeypatch.setenv("PALLADION_HOME", str(env.home))
    monkeypatch.setenv("PALLADION_MOCK_DIR", str(env.mock_dir))
    monkeypatch.setenv("PALLADION_REMOTE", "none")
    with Materializer() as mat:
        claim = mat.ledger.claim

        def claim_after_a_concurrent_ruling(attempt_id, journal_complete):
            with mat.ledger.tx() as db:  # what a concurrent reconcile commits in between
                db.execute("UPDATE attempts SET provider_ids = ? WHERE id = ?", (json.dumps({UNUSABLE: "permanent"}), attempt_id))
            return claim(attempt_id, journal_complete)

        monkeypatch.setattr(mat.ledger, "claim", claim_after_a_concurrent_ruling)
        with pytest.raises(UsageError, match="charged"):
            mat.resolve("gen/sketch", "not-created", "owner", "no charge seen")
    (row,) = env.rows()
    assert row["state"] == "UNKNOWN_PENDING_RECONCILE" and row["not_created"] == 0 and row["owner"] is None

