"""The OpenRouter adapters and the relay client against local stand-ins (no network).

The production path throughout: the CLI in subprocesses, configured by the
environment, killed at named fault points. What the real services do is checked by
the opt-in ``test_real_openrouter.py``.
"""

from __future__ import annotations

import base64
import json
import time

import pytest
from fake_openrouter import KEY, RELAY_TOKEN, FakeOpenRouter, FakeRelay
from helpers import Env, manifest, outcomes

from palladion_materializer.formats import read_lock
from palladion_materializer.pngio import pattern, png_size

WAN, FLARE = "alibaba/wan-3.0", "openai/gpt-image-2.6-flare"


@pytest.fixture
def fakes():
    o = FakeOpenRouter()
    r = FakeRelay(o)
    yield o, r
    r.close()
    o.close()


@pytest.fixture
def env(tmp_path, fakes):
    o, r = fakes
    secrets = tmp_path / "secrets"
    secrets.mkdir()
    (secrets / "key").write_text(KEY + "\n")
    (secrets / "token").write_text(RELAY_TOKEN + "\n")
    e = Env(tmp_path, extra_env={
        "PALLADION_OPENROUTER_API": o.url, "PALLADION_OPENROUTER_KEY_FILE": str(secrets / "key"),
        "PALLADION_RELAY_URL": r.url, "PALLADION_RELAY_TOKEN_FILE": str(secrets / "token"),
    })
    e.home.mkdir(parents=True)
    (e.home / "config.json").write_text(json.dumps({"accounts": {"openrouter": "test"}}))
    return e


def _frames(env, tmp_path):
    ids = []
    for name in ("first", "last"):
        p = tmp_path / f"{name}.png"
        p.write_bytes(pattern(1920, 1080, name.encode() * 4))
        ids.append(json.loads(env.cli("blob", "put", p).stdout)["blob"])
    return ids


def wan(env, tmp_path, rid="gen/clip", cap=None, frames=True):
    r = {"id": rid, "kind": "video", "tier": "draft",
         "spec": {"provider": "openrouter", "model": WAN, "prompt": "push in", "duration_s": 2, "aspect": [16, 9], "seed": 7},
         "conditioning": []}
    if frames:
        first, last = _frames(env, tmp_path)
        r["conditioning"] = [{"role": "first_frame", "source": {"kind": "blob", "blob": first}},
                             {"role": "last_frame", "source": {"kind": "blob", "blob": last}}]
    if cap:
        r["attempt_cap"] = cap
    return r


def flare(rid="gen/plate", tier="draft"):
    return {"id": rid, "kind": "image", "tier": tier,
            "spec": {"provider": "openrouter", "model": FLARE, "prompt": "a nebula", "aspect": [16, 9]},
            "conditioning": []}


def _candidate(env, asset):
    (row,) = [r for r in env.rows() if r["asset"] == asset and r["state"] == "DELIVERED"]
    return row


def test_a_draft_video_is_registered_sent_with_its_frames_and_locked(env, fakes, tmp_path):
    o, r = fakes
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    p = env.materialize(m, lock)
    assert outcomes(p)["gen/clip"]["outcome"] == "candidate", p.stdout + p.stderr
    (body,) = o.charged()
    cid = _candidate(env, "gen/clip")["client_request_id"]
    assert cid in r.expected  # registered before it was sent
    assert body["session_id"] == cid and body["callback_url"] == f"{r.url}/v1/hook/{cid}"
    assert (body["resolution"], body["duration"], body["aspect_ratio"], body["seed"]) == ("480p", 2, "16:9", 7)
    assert [f["frame_type"] for f in body["frame_images"]] == ["first_frame", "last_frame"]
    sent = base64.b64decode(body["frame_images"][0]["image_url"]["url"].split(",", 1)[1])
    assert png_size(sent) == (854, 480)  # the draft's frames, scaled from the frozen 1920x1080
    row = _candidate(env, "gen/clip")
    assert (row["cost_amount"], row["cost_unit"], row["estimate_amount"]) == ("0.06", "USD", "0.10")
    p = env.cli("approve", "--lock-dir", lock, "gen/clip", row["blob"], "--by", "owner")
    assert outcomes(p)["gen/clip"]["outcome"] == "locked"
    entry = read_lock(lock).assets["gen/clip"]
    assert entry["media"]["frames"] == 60 and entry["provenance"]["provider_ids"]["job"] == "gen-vid-1-fake"
    assert [(c["width"], c["height"]) for c in entry["conditioning"]] == [(1920, 1080)] * 2
    assert "signed" not in json.dumps(env.rows(), default=str)  # signed result urls are never stored


def test_an_unreachable_relay_refuses_the_video_before_anything_is_sent(env, fakes, tmp_path):
    o, r = fakes
    r.down = True
    m, lock = env.checkout("a", manifest(wan(env, tmp_path, cap={"draft": 1})))
    o_ = outcomes(env.materialize(m, lock))["gen/clip"]
    assert (o_["outcome"], o_["code"]) == ("failed", "RELAY_UNAVAILABLE")
    assert o.charged() == [] and o.refused == []
    r.down = False  # nothing was created: the one take is still there
    assert outcomes(env.materialize(m, lock))["gen/clip"]["outcome"] == "candidate"


@pytest.mark.parametrize("status,state,counts", [(402, "FAILED", False), (400, "FAILED", False), (500, "UNKNOWN_PENDING_RECONCILE", True)])
def test_submit_statuses(env, fakes, tmp_path, status, state, counts):
    o, _ = fakes
    o.faults["submit_status"] = status
    m, lock = env.checkout("a", manifest(flare()))
    env.materialize(m, lock)
    assert env.states() == [state]
    assert env.rows()[0]["not_created"] == (0 if counts else 1)


def test_a_lost_video_reply_is_recovered_through_the_relay_with_one_charge(env, fakes, tmp_path):
    o, _ = fakes
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    assert env.materialize(m, lock, faults="openrouter:replied").returncode == -9  # the reply is never read
    assert env.states() == ["SUBMITTING"] and len(o.charged()) == 1
    p = env.cli("reconcile")
    assert outcomes(p)["gen/clip"]["outcome"] == "candidate", p.stdout
    row = _candidate(env, "gen/clip")
    assert row["provider_ids"] == json.dumps({"job": "gen-vid-1-fake", "source": "openrouter"}, separators=(",", ":"), sort_keys=True)
    assert len(o.charged()) == 1


def test_with_the_provider_fetch_failing_the_result_comes_from_the_archive(env, fakes, tmp_path):
    o, _ = fakes
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    assert env.materialize(m, lock, faults="openrouter:sent").returncode == -9
    o.settle(1, relay=fakes[1])  # the killed client's request is in the socket: let the fake take it
    p = env.cli("reconcile", faults="openrouter:content=raise")
    assert outcomes(p)["gen/clip"]["outcome"] == "candidate", p.stdout
    row = _candidate(env, "gen/clip")
    assert json.loads(row["provider_ids"])["source"] == "relay"
    p = env.cli("approve", "--lock-dir", lock, "gen/clip", row["blob"], "--by", "owner")
    assert outcomes(p)["gen/clip"]["outcome"] == "locked" and len(o.charged()) == 1


def test_a_relay_hint_for_another_request_is_not_bound(env, fakes, tmp_path):
    o, r = fakes
    o.faults["no_callback"] = True
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    assert env.materialize(m, lock, faults="openrouter:sent").returncode == -9
    o.settle(1)  # the killed client's request is in the socket: let the fake take it
    (cid,) = r.expected
    other = next(iter(o.jobs.values()))
    other["session_id"] = "pldn-" + "0" * 32  # the job OpenRouter has belongs to another request
    r.deliveries[cid] = [{"body": {"data": {"id": other["id"], "status": "completed"}}}]
    for _ in range(2):
        p = env.cli("reconcile")
        assert outcomes(p)["gen/clip"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert env.states() == ["UNKNOWN_PENDING_RECONCILE"]


def test_a_missing_registration_is_no_proof_that_nothing_was_sent(env, fakes, tmp_path):
    """A lost reply whose registration the relay no longer has (replaced, misconfigured, lost) stays unknown."""
    o, r = fakes
    o.faults["no_callback"] = True
    m, lock = env.checkout("a", manifest(wan(env, tmp_path, cap={"draft": 1})))
    assert env.materialize(m, lock, faults="openrouter:replied").returncode == -9
    r.expected.clear()  # the relay has lost the registration of a job that was created
    for _ in range(2):
        assert outcomes(env.cli("reconcile"))["gen/clip"]["code"] == "UNKNOWN_PENDING_RECONCILE"
        assert outcomes(env.materialize(m, lock))["gen/clip"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert env.states() == ["UNKNOWN_PENDING_RECONCILE"] and len(o.charged()) == 1  # never sent again


def test_a_kill_before_registration_stays_unknown_and_sends_nothing(env, fakes, tmp_path):
    o, r = fakes
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    assert env.materialize(m, lock, faults="SUBMITTING:after-commit").returncode == -9
    assert outcomes(env.cli("reconcile"))["gen/clip"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert o.charged() == [] and not r.expected  # a person resolves it (resolve --not-created)


def test_an_unreadable_relay_token_is_relay_unavailable_and_uses_no_take(env, fakes, tmp_path):
    o, _ = fakes
    token = tmp_path / "secrets" / "token"
    token.unlink()
    m, lock = env.checkout("a", manifest(wan(env, tmp_path, frames=False, cap={"draft": 1})))
    res = outcomes(env.materialize(m, lock))["gen/clip"]
    assert (res["outcome"], res["code"]) == ("failed", "RELAY_UNAVAILABLE")
    assert env.rows()[0]["not_created"] == 1 and o.charged() == []
    token.write_text(RELAY_TOKEN)
    assert outcomes(env.materialize(m, lock))["gen/clip"]["outcome"] == "candidate"


def test_with_openrouter_unreadable_a_restart_recovers_from_the_archive(env, fakes, tmp_path):
    """Recovery, polling, cost and content with every OpenRouter read failing: the relay's confirmed archive."""
    o, r = fakes
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    assert env.materialize(m, lock, faults="openrouter:replied").returncode == -9
    (cid,) = r.expected
    deadline = time.monotonic() + 10
    while cid not in r.archive:  # the callback arrives and the relay archives it
        assert time.monotonic() < deadline
        time.sleep(0.05)
    o.faults["get_down"] = True
    p = env.cli("reconcile")
    assert outcomes(p)["gen/clip"]["outcome"] == "candidate", p.stdout
    row = _candidate(env, "gen/clip")
    assert json.loads(row["provider_ids"])["source"] == "relay" and row["cost_amount"] == "0.06"
    assert len(o.charged()) == 1


def test_the_archive_never_overrides_the_providers_session_mismatch(env, fakes, tmp_path):
    o, r = fakes
    o.faults["no_callback"] = True
    m, lock = env.checkout("a", manifest(wan(env, tmp_path)))
    assert env.materialize(m, lock, faults="openrouter:replied").returncode == -9
    (cid,) = r.expected
    job = next(iter(o.jobs.values()))
    job["session_id"] = "pldn-" + "0" * 32  # OpenRouter says the job is another request's
    r.archive[cid] = {"job": job["id"], "session_id": cid, "size": 1, "cost": "0.06"}  # a relay that says otherwise
    r.content[cid] = o.video
    for _ in range(2):
        assert outcomes(env.cli("reconcile"))["gen/clip"]["code"] == "UNKNOWN_PENDING_RECONCILE"



def test_a_failed_video_job_counts_and_its_reason_is_kept(env, fakes, tmp_path):
    o, _ = fakes
    o.faults["job_fails"] = True
    m, lock = env.checkout("a", manifest(wan(env, tmp_path, frames=False)))
    p = env.materialize(m, lock)
    assert outcomes(p)["gen/clip"]["outcome"] == "failed" and "job failed" in outcomes(p)["gen/clip"]["message"]
    assert env.rows()[0]["not_created"] == 0


def test_an_image_draft_is_delivered_and_a_lost_image_reply_stays_unknown(env, fakes):
    o, _ = fakes
    m, lock = env.checkout("a", manifest(flare(), flare("gen/lost")))
    p = env.materialize(m, lock, "gen/plate")
    assert outcomes(p)["gen/plate"]["outcome"] == "candidate"
    row = _candidate(env, "gen/plate")
    assert json.loads(row["media"])["width"] == 1536 and row["cost_amount"] == "0.015465"
    assert json.loads(row["provider_ids"]) == {"generation": "gen-img-1-fake"}
    assert o.charged()[0]["quality"] == "low" and o.charged()[0]["output_format"] == "png"
    assert env.materialize(m, lock, "gen/lost", faults="openrouter:sent").returncode == -9
    o.settle(2)  # the killed client's request is in the socket: let the fake take it
    for _ in range(3):
        p = env.materialize(m, lock, "gen/lost")
        assert outcomes(p)["gen/lost"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert len(o.charged()) == 2
    p = env.cli("resolve", "gen/lost", "--charged-lost", "--cost", "0.015465", "--by", "owner", "--note", "image reply lost")
    assert outcomes(p)["gen/lost"]["outcome"] == "lost"


@pytest.mark.parametrize("edit", [
    lambda r: r["spec"].update(style="vivid"),  # a field the adapter does not send
    lambda r: r["spec"].update(background="none"),  # a value the provider does not take
    lambda r: r.update(renditions={"draft": {"quality": "low", "size": "1024x1024"}}),  # a dropped rendition key
])
def test_a_request_the_adapter_cannot_send_as_written_is_refused_before_reserving(env, fakes, edit):
    o, _ = fakes
    req = flare()
    edit(req)
    m, lock = env.checkout("a", manifest(req))
    p = env.materialize(m, lock)
    assert p.returncode == 1 and "MANIFEST_INVALID" in p.stderr
    assert o.charged() == [] and env.rows() == []


def test_audio_must_be_a_boolean(env, fakes, tmp_path):
    req = wan(env, tmp_path, frames=False)
    req["spec"]["audio"] = "false"  # would have switched audio on through bool()
    m, lock = env.checkout("a", manifest(req))
    p = env.materialize(m, lock)
    assert "MANIFEST_INVALID" in p.stderr and "audio" in p.stderr and env.rows() == []



def test_a_provider_error_quoting_a_url_is_recorded_without_it():
    from palladion_materializer.adapters.openrouter import _scrub

    msg = "Failed to download media (media[1], url: https://acct.r2.example/b/sha256/00?X-Amz-Signature=abc)"
    assert _scrub(msg) == "Failed to download media (media[1], url: <url>)"
