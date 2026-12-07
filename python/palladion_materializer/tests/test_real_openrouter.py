"""Opt-in checks against OpenRouter, the deployed relay and R2 (``uv run pytest -m real``); they spend.

Each test runs the production path (the CLI in subprocesses) against a fresh
``$PALLADION_HOME``, the ``palladion-blobs`` bucket and the relay. Keys, the R2
endpoint and the relay URL are read from ``~/.config/claude-secrets`` by the process
that uses them and never printed. Every object a test creates in either bucket is
deleted at the end: no committed lock entry names them. What each call cost goes to
``~/.local/share/palladion-c6/real-evidence.jsonl`` for the evidence ledger.
"""

from __future__ import annotations

import hashlib
import json
import subprocess
import time
from datetime import datetime, timezone
from decimal import Decimal
from pathlib import Path

import pytest
from conftest import PACKAGE
from helpers import Env, manifest, outcomes
from r2 import delete_run_keys, salted_png, salted_video

from palladion_materializer.adapters.http import request
from palladion_materializer.blobstore.remote import blob_key, open_remote, receipt_key
from palladion_materializer.formats import read_lock
from palladion_materializer.relay import Relay

pytestmark = pytest.mark.real

SECRETS = Path("~/.config/claude-secrets").expanduser()
S4 = Path("~/.local/share/palladion-spikes/s4-work").expanduser()
EVIDENCE = Path("~/.local/share/palladion-c6/real-evidence.jsonl").expanduser()
API = "https://openrouter.ai/api/v1"
WAN, FLARE = "alibaba/wan-3.0", "openai/gpt-image-2.6-flare"
PROMPT = ("Kurzgesagt-style flat vector illustration animation: the camera slowly pushes in toward the teal ringed "
          "planet while it drifts down and to the left, the orange sun rises higher in the upper right, the stars "
          "twinkle gently and the small red bird flaps in place. Flat colors, clean shapes, no text, no new objects.")


def secret(name: str) -> Path:
    p = SECRETS / name
    assert p.is_file(), f"{name} missing"  # waiting, never silently skipped
    return p


def evidence(**record) -> None:
    EVIDENCE.parent.mkdir(parents=True, exist_ok=True)
    record["at"] = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    with open(EVIDENCE, "a") as f:
        f.write(json.dumps(record, sort_keys=True) + "\n")


def openrouter(path: str, key: str = "OPENROUTER_API_KEY", timeout: float = 120):
    return request("GET", API + path, headers={"Authorization": "Bearer " + secret(key).read_text().strip()}, timeout=timeout)


def generation(job: str, key: str = "OPENROUTER_API_KEY", patience_s: float = 120):
    """``/generation?id=``: it answers 404 for a while after a job completes (measured), so ask again."""
    deadline = time.monotonic() + patience_s
    while True:
        r = openrouter(f"/generation?id={job}", key)
        if r.status != 404 or time.monotonic() > deadline:
            return r
        time.sleep(5)


def key_usage(key: str = "OPENROUTER_API_KEY") -> Decimal:
    r = openrouter("/key", key)
    assert r.status == 200
    return Decimal(str(json.loads(r.body)["data"]["usage"]))


def relay() -> Relay:
    return Relay(secret("PALLADION_RELAY_URL").read_text().strip(), secret("PALLADION_RELAY_TOKEN"))


def wrangler_delete(bucket: str, key: str) -> None:
    subprocess.run(["npx", "wrangler", "r2", "object", "delete", f"{bucket}/{key}", "--remote"],
                   cwd=PACKAGE / "relay", check=True, capture_output=True, timeout=120)


def forget_relay(cid: str) -> None:
    """Delete what the relay holds for a client id (it is no lock entry's)."""
    rec = relay().deliveries(cid)
    keys = [d["key"] for d in rec["deliveries"]] + [f"expect/{cid}.json", f"pending/{cid}.json"]
    if rec.get("archive"):
        keys += [f"content/{cid}", f"archive/{cid}.json"]
    for k in keys:
        wrangler_delete("palladion-relay", k)


@pytest.fixture
def real(tmp_path):
    files = {k: secret(n) for k, n in (("PALLADION_S3_ENDPOINT_FILE", "R2_ENDPOINT"),
                                        ("PALLADION_S3_ACCESS_KEY_ID_FILE", "R2_ACCESS_KEY_ID"),
                                        ("PALLADION_S3_SECRET_ACCESS_KEY_FILE", "R2_SECRET_ACCESS_KEY"))}
    extra = {k: str(v) for k, v in files.items()}
    extra.update(PALLADION_S3_REGION="auto", PALLADION_OPENROUTER_KEY_FILE=str(secret("OPENROUTER_API_KEY")),
                 PALLADION_RELAY_URL=secret("PALLADION_RELAY_URL").read_text().strip(),
                 PALLADION_RELAY_TOKEN_FILE=str(secret("PALLADION_RELAY_TOKEN")))
    env = Env(tmp_path / "host", remote="s3://palladion-blobs", extra_env=extra)
    env.home.mkdir(parents=True)
    (env.home / "config.json").write_text(json.dumps({"accounts": {"openrouter": "main"}}))
    env.extra_blobs = []  # blobs whose content is unique to this run (tests/r2.py), beside what providers delivered
    env.inputs_salted = False  # True once every conditioning source the test used is salted
    remote = open_remote({"kind": "s3", "bucket": "palladion-blobs", "region": "auto",
                          "endpoint_file": str(files["PALLADION_S3_ENDPOINT_FILE"]),
                          "access_key_id_file": str(files["PALLADION_S3_ACCESS_KEY_ID_FILE"]),
                          "secret_access_key_file": str(files["PALLADION_S3_SECRET_ACCESS_KEY_FILE"])})
    try:
        yield env
        keys = [blob_key(b) for b in env.extra_blobs]
        for r in env.rows():
            if r["blob"]:  # what a provider delivered to this run
                keys.append(blob_key(r["blob"]))
            if env.inputs_salted:  # frozen inputs of salted sources: pushed by this run, unique to it
                keys += [blob_key(i["blob"]) for i in json.loads(r["call"])["inputs"]]
            keys.append(receipt_key(r["project"], r["scene"], r["asset"], r["client_request_id"]))
            if r["provider"] == "openrouter" and r["kind"] == "video":
                forget_relay(r["client_request_id"])
        evidence(test="cleanup", deleted=delete_run_keys(remote, keys))
        keep_ledger(env, tmp_path)
    finally:
        remote.close()


LEDGERS = Path("~/.local/share/palladion-c6/ledgers").expanduser()


def keep_ledger(env: Env, tmp_path: Path) -> None:
    """Keep the test's ledger beside the evidence: its rows are what the spend agreement is checked
    against, and a lost attempt's charge may be settled on it later (``ledger settle``)."""
    src = env.home / "ledger.sqlite3"
    if src.exists():
        import sqlite3

        LEDGERS.mkdir(parents=True, exist_ok=True)
        dst = LEDGERS / f"{datetime.now(timezone.utc):%Y%m%dT%H%M%SZ}-{tmp_path.name}.sqlite3"
        a, b = sqlite3.connect(src), sqlite3.connect(dst)
        try:
            a.backup(b)
        finally:
            a.close()
            b.close()
        evidence(test="ledger-kept", path=str(dst))


def put(env: Env, path: Path) -> str:
    p = env.cli("blob", "put", path)
    assert p.returncode == 0, p.stderr
    return json.loads(p.stdout)["blob"]


def row_of(env: Env, asset: str, state: str | None = None) -> dict:
    rows = [r for r in env.rows() if r["asset"] == asset and (state is None or r["state"] == state)]
    assert len(rows) == 1, [(r["asset"], r["state"]) for r in env.rows()]
    return rows[0]


def record_row(env: Env, test: str, asset: str, **extra) -> dict:
    r = row_of(env, asset)
    evidence(test=test, asset=asset, kind=r["kind"], model=r["model"], tier=r["tier"], state=r["state"],
             client_request_id=r["client_request_id"], provider_ids=json.loads(r["provider_ids"]),
             cost=r["cost_amount"], estimate=r["estimate_amount"], media=json.loads(r["media"] or "null"),
             submitted_at=r["submitted_at"], delivered_at=r["delivered_at"], **extra)
    return r


def wan_request(env: Env, rid: str = "gen/clip", conditioning: list | None = None) -> dict:
    return {"id": rid, "kind": "video", "tier": "draft",
            "spec": {"provider": "openrouter", "model": WAN, "prompt": PROMPT, "duration_s": 2, "aspect": [16, 9], "seed": 7},
            "conditioning": conditioning or []}


def test_video_draft_with_first_and_last_frames_and_the_relay_key(real):
    """Video acceptance, and the empirical unknown: can the relay's key read the main key's job?"""
    # Salted copies of S4's frames: the frozen inputs this run pushes are its own to delete.
    first = put(real, salted_png(S4 / "frames/IllusFirst.png", real.root / "first.png"))
    last = put(real, salted_png(S4 / "frames/IllusLast.png", real.root / "last.png"))
    real.inputs_salted = True
    req = wan_request(real, conditioning=[{"role": "first_frame", "source": {"kind": "blob", "blob": first}},
                                          {"role": "last_frame", "source": {"kind": "blob", "blob": last}}])
    m, lock = real.checkout("a", manifest(req))
    t0 = time.monotonic()
    p = real.cli("materialize", "--manifest", m, "--lock-dir", lock)
    assert outcomes(p)["gen/clip"]["outcome"] == "candidate", p.stdout + p.stderr
    row = record_row(real, "video-draft", "gen/clip", wall_s=round(time.monotonic() - t0))
    media = json.loads(row["media"])
    assert media["frames"] == 30 * 2 and media["frame_rate"] == [30, 1]
    p = real.cli("approve", "--lock-dir", lock, "gen/clip", row["blob"], "--by", "owner")
    assert outcomes(p)["gen/clip"]["outcome"] == "locked"
    entry = read_lock(lock).assets["gen/clip"]
    assert [(c["role"], c["width"], c["height"]) for c in entry["conditioning"]] == [("first_frame", 1920, 1080), ("last_frame", 1920, 1080)]
    # The second key of the account, on the job the main key created.
    job = json.loads(row["provider_ids"])["job"]
    video = openrouter(f"/videos/{job}", "OPENROUTER_RELAY_KEY")
    content = openrouter(f"/videos/{job}/content?index=0", "OPENROUTER_RELAY_KEY", timeout=600)
    gen = generation(job, "OPENROUTER_RELAY_KEY")
    blob_sha = row["blob"].split(":")[1]
    answer = {
        "videos": video.status, "content": content.status, "generation": gen.status,
        "content_sha_matches_blob": content.status == 200 and hashlib.sha256(content.body).hexdigest() == blob_sha,
        "generation_session_id_matches": gen.status == 200 and json.loads(gen.body)["data"].get("session_id") == row["client_request_id"],
    }
    evidence(test="relay-key-reads-main-key-job", job=job, **answer)
    assert answer == {"videos": 200, "content": 200, "generation": 200,
                      "content_sha_matches_blob": True, "generation_session_id_matches": True}, answer


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def test_a_discarded_video_reply_is_recovered_through_the_relay_and_locked_from_the_archive(real):
    """Recovery through the relay, and the archive: one job, its reply never read."""
    before = key_usage()
    m, lock = real.checkout("a", manifest(wan_request(real)))
    p = real.cli("materialize", "--manifest", m, "--lock-dir", lock, faults="openrouter:replied")
    assert p.returncode == -9  # killed with the reply received and never read
    (row,) = real.rows()
    assert row["state"] == "SUBMITTING" and row["provider_ids"] == "{}"
    cid, t0 = row["client_request_id"], time.monotonic()
    while True:  # restarts, each with OpenRouter's content download failing by fault injection
        p = real.cli("reconcile", faults="openrouter:content=raise")
        o = outcomes(p).get("gen/clip") if p.stdout else None
        if o and o["outcome"] == "candidate":
            break
        assert time.monotonic() - t0 < 900, p.stdout + p.stderr
        time.sleep(15)
    row = record_row(real, "video-recovered", "gen/clip", restart_to_candidate_s=round(time.monotonic() - t0))
    ids = json.loads(row["provider_ids"])
    assert ids["source"] == "relay"
    p = real.cli("approve", "--lock-dir", lock, "gen/clip", row["blob"], "--by", "owner")
    assert outcomes(p)["gen/clip"]["outcome"] == "locked"
    # The archive holds what OpenRouter serves; one job and one charge for the client id.
    archived = relay().content(cid)
    served = openrouter(f"/videos/{ids['job']}/content?index=0", timeout=600)
    rec = relay().deliveries(cid)
    gen = json.loads(generation(ids["job"]).body)["data"]
    jobs = {d["body"]["data"]["id"] for d in rec["deliveries"]}
    evidence(test="archive", job=ids["job"], archive=rec["archive"], deliveries=len(rec["deliveries"]),
             delivery_times=[d["received_at"] for d in rec["deliveries"]], generation_cost=str(gen["total_cost"]),
             main_key_usage_delta=str(key_usage() - before))
    assert _sha(archived) == _sha(served.body) == row["blob"].split(":")[1]
    assert jobs == {ids["job"]} and gen["session_id"] == cid and str(gen["total_cost"]) == row["cost_amount"]


def test_image_draft_then_final_after_a_go_ahead(real):
    m, lock = real.checkout("a", manifest(dict(_flare(), tier="draft")))
    p = real.cli("materialize", "--manifest", m, "--lock-dir", lock)
    assert outcomes(p)["gen/plate"]["outcome"] == "candidate", p.stdout + p.stderr
    draft = record_row(real, "image-draft", "gen/plate")
    p = real.cli("approve", "--lock-dir", lock, "gen/plate", draft["blob"], "--by", "owner")
    assert outcomes(p)["gen/plate"]["outcome"] == "locked"
    m.write_text(json.dumps(manifest(dict(_flare(), tier="final"))))
    assert outcomes(real.cli("materialize", "--manifest", m, "--lock-dir", lock))["gen/plate"]["code"] == "GO_AHEAD_REQUIRED"
    assert real.cli("go-ahead", "--manifest", m, "--lock-dir", lock, "gen/plate", "--by", "owner").returncode == 0
    p = real.cli("materialize", "--manifest", m, "--lock-dir", lock)
    assert outcomes(p)["gen/plate"]["outcome"] == "candidate", p.stdout + p.stderr
    final = [r for r in real.rows() if r["tier"] == "final"][0]
    evidence(test="image-final", asset="gen/plate", tier="final", cost=final["cost_amount"], estimate=final["estimate_amount"],
             media=json.loads(final["media"]), provider_ids=json.loads(final["provider_ids"]),
             client_request_id=final["client_request_id"])
    p = real.cli("approve", "--lock-dir", lock, "gen/plate", final["blob"], "--by", "owner")
    assert outcomes(p)["gen/plate"]["outcome"] == "locked"
    entry = read_lock(lock).assets["gen/plate"]
    assert entry["tier"] == "final" and entry["go_ahead"]["by"] == "owner" and entry["rendition"] == {"quality": "high"}
    assert entry["media"]["container"] == "png" and entry["media"]["width"] > entry["media"]["height"]


def _flare(rid: str = "gen/plate") -> dict:
    return {"id": rid, "kind": "image",
            "spec": {"provider": "openrouter", "model": FLARE, "aspect": [16, 9], "background": "opaque",
                     "prompt": "Flat vector illustration of a teal ringed planet over a dark-blue starfield, no text."},
            "conditioning": []}


def test_a_lost_image_reply_stays_unknown_until_resolved(real):
    before = key_usage()
    m, lock = real.checkout("a", manifest(dict(_flare("gen/lost"), tier="draft")))
    assert real.cli("materialize", "--manifest", m, "--lock-dir", lock, faults="openrouter:replied").returncode == -9
    for _ in range(2):
        p = real.cli("materialize", "--manifest", m, "--lock-dir", lock)
        assert outcomes(p)["gen/lost"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert real.states() == ["UNKNOWN_PENDING_RECONCILE"]
    charged = settled_usage_delta(before, ceiling=Decimal("0.02"))  # what a person reads off the account
    p = real.cli("resolve", "gen/lost", "--charged-lost", "--cost", str(charged), "--by", "owner",
                 "--note", "real reply discarded unread (M3 test); charge from the key's usage")
    assert outcomes(p)["gen/lost"]["outcome"] == "lost"
    row = record_row(real, "image-lost", "gen/lost", main_key_usage_delta=str(charged))
    assert row["cost_amount"] == str(charged)
    evidence(test="ledger-report", report=json.loads(real.cli("ledger", "report").stdout))


def settled_usage_delta(before: Decimal, ceiling: Decimal, patience_s: float = 900) -> Decimal:
    """The key's usage since ``before`` once it has settled: positive, at most ``ceiling``, unchanged for a minute.

    Usage lags a charge and briefly shows provisional holds above it (measured), so a
    single read is not the charge.
    """
    deadline, last, since = time.monotonic() + patience_s, None, time.monotonic()
    while time.monotonic() < deadline:
        delta = key_usage() - before
        if delta != last:
            last, since = delta, time.monotonic()
        elif Decimal(0) < delta <= ceiling and time.monotonic() - since >= 60:
            return delta.normalize()
        time.sleep(10)
    raise AssertionError(f"the key's usage did not settle (last delta {last})")


def test_the_relay_refuses_an_unexpected_id_and_stores_nothing():
    r = relay()
    cid = "pldn-" + hashlib.sha256(str(time.time()).encode()).hexdigest()[:32]
    body = json.dumps({"type": "video.generation.completed", "data": {"id": "gen-vid-0-x", "status": "completed"}}).encode()
    reply = request("POST", r.hook_url(cid), body=body, headers={"Content-Type": "application/json"})
    assert reply.status == 404
    assert r.deliveries(cid) == {"expected": False, "deliveries": [], "archive": None}
    assert r.content(cid) is None
    assert request("GET", r.url + "/v1/health").status == 200


def test_a_reference_video_is_sent_as_a_presigned_url_of_a_pushed_blob(real):
    clip = put(real, salted_video(S4 / "videos/w30_fl_illus_480_d2.mp4", real.root / "clip.mp4"))
    real.inputs_salted = True
    req = wan_request(real, "gen/continue", [{"role": "reference_video", "source": {"kind": "blob", "blob": clip}}])
    req["spec"]["prompt"] = ("Continue this flat Kurzgesagt-style illustrated shot: the camera keeps pushing in toward "
                             "the teal ringed planet, same art style, same colours, same objects.")
    m, lock = real.checkout("a", manifest(req))
    p = real.cli("materialize", "--manifest", m, "--lock-dir", lock)
    assert outcomes(p)["gen/continue"]["outcome"] == "candidate", p.stdout + p.stderr
    row = record_row(real, "reference-video", "gen/continue")
    p = real.cli("reject", "--lock-dir", lock, "gen/continue", row["blob"], "--by", "owner", "--note", "M3 transport check")
    assert outcomes(p)["gen/continue"]["outcome"] == "rejected"
