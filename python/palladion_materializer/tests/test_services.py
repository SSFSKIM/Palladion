"""Meshes that are bought of a service: what one call costs, and that it is paid for once whatever fails on the way."""

from __future__ import annotations

import json
import shutil
from importlib.util import module_from_spec, spec_from_file_location
from pathlib import Path

import pytest
from fake_services import FakeServices
from helpers import Env, manifest, outcomes
from test_assets_3d import thing
from test_card import Card

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import dump_bytes, read_lock, validate_manifest
from palladion_materializer.formats.capabilities import SERVICES
from palladion_materializer.ledger import UNKNOWN
from palladion_materializer.pngio import pattern
from palladion_materializer.standins import Box, boxes_glb

MESH = boxes_glb([Box("body", (-.4, -.2, 0), (.4, .2, 1)), Box("head", (-.1, -.1, 1), (.3, .1, 1.3))])
SPEC = {"hi3d": {"model": "hi3dv3.0", "resolution": "2048quality"}, "tripo": {"model": "v3.5-20261108", "texture_model": "v3.5-20260815", "texture_quality": "detailed"}}
COSTS = {"hi3d": "0.9", "tripo": "0.5"}
both = pytest.mark.parametrize("who", ["hi3d", "tripo"])


@pytest.fixture
def shop():
    s = FakeServices(MESH)
    yield s
    s.close()


@pytest.fixture
def env(tmp_path, shop):
    return Env(tmp_path, extra_env=shop.env())


def solid(env, who, rid="a/mesh", picture=pattern(64, 64, bytes([1, 90, 30, 160, 60, 1])), **spec):
    blob = BlobStore(env.home / "blobs").put_bytes(picture)
    return {"id": rid, "kind": "mesh", "tier": "draft", "spec": {"provider": who, **SPEC[who], **spec}, "approve": "on-delivery", "for": rid.split("/")[0],
            "asked": {"way": "creature", "version": 1, "words": "sha256:" + 64 * "0"}, "conditioning": [{"role": "view_front", "source": {"kind": "blob", "blob": blob}}]}


def chain(*meshes):
    """Each with the thing that is made of it."""
    return manifest(*(r for x in meshes for r in (x, thing(x["for"], mesh=x["id"], asked=x["asked"]))))


def bought(env, m, lock, rid="a/mesh"):
    return outcomes(env.materialize(m, lock, rid))[rid]


@both
def test_a_mesh_is_bought_once_and_booked_at_what_the_service_took(env, shop, who):
    m, lock = env.checkout("a", chain(solid(env, who)))
    p = env.materialize(m, lock, "a/mesh")
    assert outcomes(p)["a/mesh"]["outcome"] == "locked", p.stdout + p.stderr
    entry, its = read_lock(lock).assets["a/mesh"], entry_said(lock)
    assert its["cost"] == {"amount": COSTS[who], "unit": "USD"} and its["provider_ids"]["job"] == shop.jobs[0]["id"]
    assert BlobStore(env.home / "blobs").get(entry["blob"]).read_bytes() == MESH
    said = shop.jobs[0]["what"]
    if who == "hi3d":
        assert (said["model"], said["resolution"], said["face"], said["format"], said["images"]) == ("hi3dv3.0", "2048quality", "2000000", "2", pattern(64, 64, bytes([1, 90, 30, 160, 60, 1])))
    else:
        assert its["provider_ids"]["model"] == said["model"] == "v3.5-20261108" and said["texture_version"] == "v3.5-20260815"
        assert said["external_task_id"] == env.rows()[0]["client_request_id"] and shop.asked == [pattern(64, 64, bytes([1, 90, 30, 160, 60, 1]))]
    assert bought(env, m, lock)["outcome"] == "locked" and len(shop.jobs) == 1
    kept = b"".join(f.read_bytes() for d in (env.home, lock) for f in d.rglob("*") if f.is_file())
    assert not any(v.encode() in kept for k, v in shop.env().items() if "_KEY" in k) and b"signed=" not in kept


def entry_said(lock, rid="a/mesh"):
    return read_lock(lock).assets[rid]["provenance"]


@both
@pytest.mark.parametrize("point", ["{}:sent", "{}:replied", "journal:after-write", "SUBMITTED:after-commit", "{}:fetch", "fetch:after-put", "FETCHED:after-commit"])
def test_whoever_is_killed_on_the_way_pays_once(env, shop, who, point):
    m, lock = env.checkout("a", chain(solid(env, who)))
    assert env.materialize(m, lock, "a/mesh", faults=point.format(who) + "=kill").returncode == -9
    shop.created()
    p = env.materialize(m, lock, "a/mesh")
    got = outcomes(p)["a/mesh"]
    if who == "hi3d" and point in ("{}:sent", "{}:replied"):  # nobody but a person can tell which job it was
        assert got["code"] == UNKNOWN and "task records" in p.stdout and "--found" in p.stdout, p.stdout
        assert bought(env, m, lock)["outcome"] != "locked"
        p = env.cli("resolve", "a/mesh", "--found", shop.jobs[0]["id"], "--by", "owner", "--note", "in the console")
        assert outcomes(p)["a/mesh"]["outcome"] == "locked", p.stdout + p.stderr
        got = bought(env, m, lock)
    for _ in range(5):  # Tripo lists what has succeeded, a while after
        if got["outcome"] == "locked":
            break
        got = bought(env, m, lock)
    assert got["outcome"] == "locked" and len(shop.jobs) == 1 and entry_said(lock)["cost"]["amount"] == COSTS[who], got


@both
def test_an_answer_that_is_lost_is_no_reason_to_ask_again(env, shop, who):
    shop.once["lose_reply"] = 1
    m, lock = env.checkout("a", chain(solid(env, who)))
    got = bought(env, m, lock)
    if who == "tripo":  # it is found by our own id
        assert got["outcome"] == "locked", got
    else:
        assert got["code"] == UNKNOWN, got
        other = env.cli("resolve", "a/mesh", "--found", "no-such-job", "--by", "owner", "--note", "a slip")
        assert other.returncode != 0 and env.states() == [UNKNOWN]
        env.cli("resolve", "a/mesh", "--not-created", "--by", "owner", "--note", "not in its records")
        assert bought(env, m, lock)["outcome"] == "locked"  # and now it may be bought
    assert len(shop.jobs) == (1 if who == "tripo" else 2)


def test_what_is_lost_at_tripo_and_not_done_yet_is_waited_for(env, shop):
    shop.once["lose_reply"] = 1
    shop.running = True
    m, lock = env.checkout("a", chain(solid(env, "tripo")))
    got = bought(env, m, lock)
    assert got["code"] == UNKNOWN and "Task History" in got["message"] and env.rows()[0]["client_request_id"] in got["message"]
    shop.running = False
    assert bought(env, m, lock)["outcome"] == "locked" and len(shop.jobs) == 1


@both
@pytest.mark.parametrize("fault, value", [("poll", (429, {"code": 1007, "message": "slow down"}, [("Retry-After", "1")])), ("poll", (502, b"<html>bad gateway</html>")),
                                          ("expired", 2), ("cut", 1), ("short", 2)])
def test_a_hiccup_after_the_purchase_costs_nothing(env, shop, who, fault, value):
    shop.once[fault] = value
    m, lock = env.checkout("a", chain(solid(env, who)))
    p = env.materialize(m, lock, "a/mesh")
    assert outcomes(p)["a/mesh"]["outcome"] == "locked", p.stdout + p.stderr
    assert len(shop.jobs) == 1 and not shop.once


@both
def test_a_file_that_can_t_be_had_now_is_fetched_by_the_next_run(env, shop, who):
    shop.once["expired"] = 3
    m, lock = env.checkout("a", chain(solid(env, who)))
    assert bought(env, m, lock)["outcome"] != "locked"
    assert bought(env, m, lock)["outcome"] == "locked" and len(shop.jobs) == 1


@both
def test_a_refusal_and_a_failed_job_cost_nothing_and_are_no_mystery(env, shop, who):
    shop.once["submit"] = (200, {"code": 30010000, "msg": "balance is not enough"}) if who == "hi3d" else (403, {"code": 2010, "message": "You need more credits"})
    m, lock = env.checkout("a", chain(solid(env, who)))
    got = bought(env, m, lock)
    assert got["outcome"] == "failed" and ("balance" in got["message"] or "credits" in got["message"]) and not shop.jobs, got
    shop.once["submit"] = (200, {"code": 10030106, "msg": "quota"}) if who == "hi3d" else (429, {"code": 2000, "message": "too many"}, [("Retry-After", "20")])
    assert bought(env, m, lock)["outcome"] == "failed" and env.states() == ["FAILED"] * 2
    shop.faults["fails"] = True
    assert bought(env, m, lock)["outcome"] == "failed" and len(shop.jobs) == 1
    assert not any(r["cost_amount"] not in (None, "0") for r in env.rows()), env.rows()


def test_an_answer_that_says_nothing_of_a_job_is_unknown(env, shop):
    shop.once["submit"] = (200, {"code": 10000000, "msg": "system error"})
    m, lock = env.checkout("a", chain(solid(env, "hi3d")))
    assert bought(env, m, lock)["code"] == UNKNOWN and len(shop.refused) == 1


def test_a_token_that_ran_out_is_bought_anew(env, shop):
    shop.once["token_ran_out"] = 1
    m, lock = env.checkout("a", chain(solid(env, "hi3d")))
    assert bought(env, m, lock)["outcome"] == "locked" and shop.tokens == 2


def test_two_of_hi3d_go_out_one_after_the_other(env, shop):
    """So that a lost one is the one job that no attempt names."""
    m, lock = env.checkout("a", chain(solid(env, "hi3d"), solid(env, "hi3d", "b/mesh", pattern(64, 64, bytes([2, 90, 30, 160, 60, 2])))))
    env.materialize(m, lock, "a/mesh", faults="hi3d:replied=kill")
    with_other = outcomes(env.materialize(m, lock, "b/mesh"))
    assert with_other["b/mesh"]["outcome"] == "locked" and env.states()[0] == UNKNOWN  # the first is a person's case, and holds nobody up
    p = env.cli("resolve", "a/mesh", "--found", shop.jobs[1]["id"], "--by", "owner", "--note", "the wrong one")
    assert p.returncode != 0 and "already" in p.stdout + p.stderr
    p = env.cli("resolve", "a/mesh", "--found", shop.jobs[0]["id"], "--by", "owner", "--note", "began at that time")
    assert outcomes(p)["a/mesh"]["outcome"] == "locked"


@both
def test_a_missing_key_is_named_before_an_attempt_is_used(env, shop, who):
    m, lock = env.checkout("a", chain(solid(env, who)))
    name = {"hi3d": "HI3D_SECRET_KEY", "tripo": "TRIPO_API_KEY"}[who]
    value = env.extra_env.pop(name)
    got = bought(env, m, lock)
    assert got["outcome"] == "refused" and name in got["message"] and "HI3D_ACCESS_KEY" not in got["message"] and not env.rows() and not shop.jobs
    folder = env.root / "secrets"
    folder.mkdir()
    (folder / name).write_text(value + "\n")
    env.extra_env["PALLADION_SECRETS"] = str(folder)
    assert bought(env, m, lock)["outcome"] == "locked"


@pytest.mark.parametrize("who, picture, why", [("tripo", b"RIFF\0\0\0\0WEBPVP8 ", "PNG or JPEG"), ("hi3d", b"\x89PNG\r\n\x1a\n" + bytes(20_000_001), "20 MB at most")])
def test_a_picture_that_would_be_refused_is_never_sent(env, shop, who, picture, why):
    m, lock = env.checkout("a", chain(solid(env, who, picture=picture)))
    got = bought(env, m, lock)
    assert got["outcome"] == "refused" and why in got["message"] and not env.rows() and not shop.asked


@pytest.mark.parametrize("who, more, why", [("tripo", {"model": "latest"}, "latest"), ("tripo", {"faces": 5_000_000}, "faces"), ("hi3d", {"resolution": "4096"}, "resolution"),
                                            ("hi3d", {"seed": 3}, "seed")])
def test_what_a_service_doesn_t_take_is_refused_by_name(env, who, more, why):
    with pytest.raises(Exception, match=why):
        validate_manifest(chain(solid(env, who, **more)))
    r = solid(env, who)
    del r["spec"][SERVICES[who, r["spec"]["model"]].priced_by]  # what decides the price is said
    with pytest.raises(Exception, match="resolution|texture_quality"):
        validate_manifest(chain(r))


def test_what_it_costs_is_said_before_it_is_bought(env, shop):
    m, lock = env.checkout("a", chain(solid(env, "hi3d")))
    told = json.loads(env.cli("plan", "--manifest", m, "--lock-dir", lock).stdout)
    assert "0.90" in json.dumps(told) and not env.rows()
    assert "is asked for of hi3d, for 0.90 USD" in env.materialize(m, lock, "a/mesh").stderr


def test_the_chain_that_the_sdk_writes_buys_nothing_before_the_picture_is_picked(tmp_path, shop):
    at = Path(__file__).resolve().parents[2] / "palladion/assets/chains.py"
    chains = module_from_spec(spec_from_file_location("chains", at))
    chains.__spec__.loader.exec_module(chains)
    card = Card(tmp_path)
    card.extra_env |= shop.env()
    said = {"way": "creature", "version": 1, "words": "sha256:" + 64 * "0"}
    form = {"extent": ["0.3", "0.8", "0.4"], "exact": "z", "origin": "ground", "front": "-y", "parts": [{"name": "fox"}], "limits": {"triangles": 60000, "picture": 1024}, "card": "four-legged"}
    m, lock = card.checkout("a", manifest(*chains.steps(
        "creature", "fox", words="a fox", body="four-legged", wings=0, style=None, front=None, references=[], base=None, picture=None, mesh=None, form=form, tier="draft", takes=1,
        seed=None, attempt_cap=None, stands={}, library=None, asked=lambda step, **its: said, by={"made_by": "hi3d", "unlit": True})))
    p = card.materialize(m, lock)
    first = outcomes(p)
    assert first["fox/picture"]["outcome"] == "candidate" and first["fox/mesh"]["outcome"] == "waiting" and not shop.jobs, p.stdout
    plan = json.loads(card.cli("plan", "--manifest", m, "--lock-dir", lock).stdout)
    assert [i["estimate"]["amount"] for i in plan if i["id"] == "fox/mesh"] == ["0.90"]
    card.approve(lock, "fox/picture", first["fox/picture"]["blob"])
    p = card.materialize(m, lock)
    got = {k: o["outcome"] for k, o in outcomes(p).items()}
    assert [got[f"fox/{n}"] for n in ("shorn", "unlit", "mesh", "posed", "skeleton")] == ["locked"] * 5 and len(shop.jobs) == 1, p.stdout + p.stderr
    sent = BlobStore(card.home / "blobs").get(read_lock(lock).assets["fox/unlit"]["blob"]).read_bytes()
    assert shop.jobs[0]["what"]["images"] == sent  # and either picture may be the one that goes there


def test_a_paid_mesh_goes_on_elsewhere_without_a_key_or_a_call(env, shop, tmp_path):
    """Bought on one machine; the checkout and the blobs are carried to another, where what is free is made of it."""
    doc = chain(solid(env, "hi3d"))
    m, lock = env.checkout("a", doc)
    assert bought(env, m, lock)["outcome"] == "locked"
    there = Env(tmp_path / "there")
    m2, lock2 = there.checkout("a", doc)
    shutil.copytree(lock, lock2)
    shutil.copytree(env.home / "blobs", there.home / "blobs")
    got = outcomes(there.materialize(m2, lock2))
    assert got["a/mesh"]["outcome"] == "locked" and got["a"]["outcome"] == "candidate", got
    assert len(shop.jobs) == 1 and [r["kind"] for r in there.rows()] == ["made"]


def test_one_that_is_still_being_made_is_fetched_where_the_ledger_goes(env, shop, tmp_path):
    m, lock = env.checkout("a", chain(solid(env, "tripo")))
    env.materialize(m, lock, "a/mesh", faults="SUBMITTED:after-commit=kill")
    there = Env(tmp_path / "there", extra_env=shop.env())
    m2, lock2 = there.checkout("a", json.loads(m.read_text()))
    shutil.copytree(env.home, there.home)
    key = there.extra_env.pop("TRIPO_API_KEY")
    got = bought(there, m2, lock2)
    assert got["outcome"] != "locked" and "TRIPO_API_KEY" in got["message"] and there.states() == ["SUBMITTED"], got  # it stays as it is
    there.extra_env["TRIPO_API_KEY"] = key
    assert bought(there, m2, lock2)["outcome"] in ("locked", "adopted") and len(shop.jobs) == 1
