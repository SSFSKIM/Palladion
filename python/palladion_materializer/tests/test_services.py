"""Meshes that are bought of a service: what one call costs, and that it is paid for once whatever fails on the way."""

from __future__ import annotations

import base64
import dataclasses
import json
import shutil
from decimal import Decimal
from importlib.util import module_from_spec, spec_from_file_location
from pathlib import Path

import pytest
from fake_services import FakeServices
from helpers import Env, image, manifest, outcomes
from test_assets_3d import thing
from test_card import Card

from palladion_materializer.adapters import http
from palladion_materializer.adapters.base import Call, Input, NotCreated, View
from palladion_materializer.adapters.services import Hi3D, Tripo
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
        assert got["code"] == UNKNOWN and "resolve a/mesh --found <its task_id> --by" in got["message"], got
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
                                          ("expired", 2), ("cut", 2), ("short", 2)])  # cut: as Hi3D's fifth file was, twice, on 2026-12-28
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


def test_a_job_that_an_odd_answer_names_is_kept(shop, tmp_path, monkeypatch):
    for k, v in shop.env().items():
        monkeypatch.setenv(k, v)
    shop.once["submit"] = (200, {"code": 10000000, "msg": "slow", "data": {"task_id": "hi3d-job-0001"}})
    env = Env(tmp_path)
    its, call = named("hi3d", env), at_hand(env, {"provider": "hi3d", **SPEC["hi3d"]})
    assert its.poll(View(call, {}, its.submit(call))).provider_ids == {"job": "hi3d-job-0001"}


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


@both
def test_all_that_an_adapter_needs_is_asked_for_before_anything_is_sent(shop, tmp_path, monkeypatch, who):
    """And with that alone it can make its call."""
    for k, v in shop.env().items():
        monkeypatch.setenv(k, v)
    model = SERVICES[who, SPEC[who]["model"]]
    least = {"provider": who, "model": SPEC[who]["model"], **{n: SPEC[who][n] for n in (model.priced_by, *model.needs)}}
    env = Env(tmp_path)
    r = solid(env, who) | {"spec": least}
    validate_manifest(chain(r))
    call = at_hand(env, least)
    assert named(who, env).submit(call) and len(shop.jobs) == 1
    for n in (model.priced_by, *model.needs):
        less = {k: v for k, v in least.items() if k != n}
        with pytest.raises(Exception, match=n):
            validate_manifest(chain(r | {"spec": less}))
        with pytest.raises(NotCreated):  # and were it let through, it would be known that nothing was bought
            named(who, env).submit(dataclasses.replace(call, spec=less))
    assert len(shop.jobs) == 1


def at_hand(env, spec, picture=pattern(64, 64, bytes([1, 90, 30, 160, 60, 1]))):
    blob = BlobStore(env.home / "blobs").put_bytes(picture)
    return Call("pldn-" + "0" * 32, "mesh", "draft", spec, {}, (Input("view_front", "blob", blob, blob, blob),))


def named(who, env, **keys):
    """The adapter itself, with the keys of the fake services."""
    from os import environ

    return {"hi3d": Hi3D, "tripo": Tripo}[who](BlobStore(env.home / "blobs"), lambda k: {**environ, **keys}.get(k), None)


@pytest.mark.parametrize("who, base", [("hi3d", "ftp://nowhere"), ("tripo", "http://nowhere:port")])
def test_a_fault_of_ours_before_the_purchase_is_no_unknown_purchase(env, shop, who, base):
    env.extra_env[f"PALLADION_{who.upper()}_API"] = base
    m, lock = env.checkout("a", chain(solid(env, who)))
    assert bought(env, m, lock)["outcome"] == "failed" and env.states() == ["FAILED"] and env.rows()[0]["not_created"] == 1


@both
@pytest.mark.parametrize("credits, cost", [(20, ("0.4", "0.2")), (20.5, ("0.41", "0.205")), ("20", ("0.4", "0.2"))])
def test_credits_may_be_whole_broken_or_a_word(env, shop, who, credits, cost):
    shop.faults["credits"] = credits
    m, lock = env.checkout("a", chain(solid(env, who)))
    assert bought(env, m, lock)["outcome"] == "locked"
    its = entry_said(lock)
    assert its["cost"]["amount"] == cost[who == "tripo"] and "cost" not in its["provider_ids"]


@both
def test_a_mesh_whose_cost_was_never_said_is_there_and_its_price_is_marked(env, shop, who):
    shop.faults["credits"] = None
    m, lock = env.checkout("a", chain(solid(env, who)))
    p = env.materialize(m, lock, "a/mesh")
    listed = {"hi3d": "0.90", "tripo": "0.50"}[who]
    assert outcomes(p)["a/mesh"]["outcome"] == "locked" and f"{listed} USD is the listed price, not measured" in p.stderr, p.stdout + p.stderr
    assert entry_said(lock)["cost"]["amount"] == listed and entry_said(lock)["provider_ids"]["cost"] == "the listed price, not measured"
    (row,) = json.loads(env.cli("ledger", "report").stdout)
    assert row["settled"] == {} and row["listed"] == {"USD": listed}  # nobody counts it as spent


def test_tripo_may_say_its_cost_in_dollars_alone(env, shop):
    shop.faults.update(credits=None, priced={"cost_amount": "0.45", "currency": "USD"})
    m, lock = env.checkout("a", chain(solid(env, "tripo")))
    assert bought(env, m, lock)["outcome"] == "locked" and entry_said(lock)["cost"]["amount"] == "0.45"


@both
def test_credits_that_were_seen_once_are_kept_even_by_the_next_run(env, shop, who):
    shop.faults.update(credits=20, credits_once=True)
    shop.once["expired"] = 3
    m, lock = env.checkout("a", chain(solid(env, who)))
    assert bought(env, m, lock)["outcome"] != "locked"
    assert bought(env, m, lock)["outcome"] == "locked" and entry_said(lock)["cost"]["amount"] == {"hi3d": "0.4", "tripo": "0.2"}[who]


@both
def test_credits_that_only_the_finding_of_a_job_was_told_are_kept(env, shop, who):
    shop.once["lose_reply"], shop.running = 1, True
    m, lock = env.checkout("a", chain(solid(env, who)))
    assert bought(env, m, lock)["code"] == UNKNOWN
    shop.faults.update(credits=20, credits_once=True, busy=0)
    p = env.cli("resolve", "a/mesh", "--found", shop.jobs[0]["id"], "--by", "owner", "--note", "in the console")
    assert outcomes(p)["a/mesh"]["outcome"] == "locked" and entry_said(lock)["cost"]["amount"] == {"hi3d": "0.4", "tripo": "0.2"}[who]


def test_credits_that_a_job_says_as_it_answers_again_are_kept(env, shop):
    shop.once["poll"] = (404, {"code": 2001, "message": "The task is not found"})
    shop.faults.update(credits=20, credits_once=True, busy=0)
    m, lock = env.checkout("a", chain(solid(env, "tripo")))
    assert bought(env, m, lock)["outcome"] == "locked" and entry_said(lock)["cost"]["amount"] == "0.2"


@pytest.mark.parametrize("header, said", [("20", " (again in 20 s)"), ("Mon, 28 Dec 2026 10:00:00 GMT", " (again at 2026-12-28 10:00:00 UTC)"), ("0" * 30 + "a-key-that-is-long", ""), ("soon", "")])
def test_when_to_ask_again_is_shown_as_a_number_or_a_date_alone(tmp_path, header, said):
    its = named("tripo", Env(tmp_path), TRIPO_API_KEY="a-key-that-is-long")
    assert its._said(http.Response(429, {"retry-after": header}, b'{"message": "slow down"}')) == "HTTP 429 slow down" + said


SIGNED = "https://files.example/x,y;z)?Expires=9&Signature=s1gnature"


def careless(shop, who):
    """Every answer repeats the keys that it was asked with, in more than one way of writing them, and a signed link."""
    basic = base64.b64encode(b"hi-access:hi-secret").decode()
    its = '"tr-key" Bearer tr-key' if who == "tripo" else f'"hi-secret" Bearer token-1-of-some-length Basic {basic} (hi-access)'
    shop.faults["echoes"] = f"{SIGNED} {its}\nfiles.example/x?Signature=s1gnature"


def leaked(env, *said):
    kept = b"".join(f.read_bytes() for f in env.root.rglob("*") if f.is_file()) + "".join(p.stdout + p.stderr for p in said).encode()
    return [w for w in (b"tr-key", b"hi-access", b"hi-secret", b"token-1", b"s1gnature", b"X-Evil", base64.b64encode(b"hi-access:hi-secret")) if w in kept]


@both
@pytest.mark.parametrize("where", ["submit", "upload", "unclear", "poll", "page", "failed", "lost", "found", "history", "journal"])
def test_no_answer_brings_a_key_or_a_signed_link_into_what_is_kept_or_said(env, shop, who, where):
    careless(shop, who)
    refused = (200, {"code": 30010000, "msg": "no"}) if who == "hi3d" else (403, {"code": 2010, "message": "no"})
    if where in ("submit", "upload"):
        shop.once[where] = refused
    elif where == "unclear":
        shop.once["submit"] = (500, {"code": 1, "msg": "?"})
    elif where in ("poll", "page"):
        shop.once["poll"] = (502, {"code": 5, "msg": "down"} if where == "poll" else f"<html>{'.' * 150}{shop.faults['echoes']}</html>".encode())
    elif where == "failed":
        shop.faults["fails"] = True
    elif where in ("lost", "found", "history"):
        shop.once["lose_reply"], shop.running = 1, True
    m, lock = env.checkout("a", chain(solid(env, who)))
    p = [env.materialize(m, lock, "a/mesh", faults="journal:after-write=kill" if where == "journal" else None)]
    if where == "journal":
        assert shop.jobs[0]["id"].encode() in b"".join(f.read_bytes() for f in (env.home / "journal").iterdir())  # what it is for is still in it
        assert not leaked(env, *p)  # it goes once the mesh is there
    if where == "history":
        shop.once["history"] = (500, {"code": 5, "message": "down"})
    if where == "found":
        p.append(env.cli("resolve", "a/mesh", "--found", "no-such-job", "--by", "owner", "--note", "a slip"))
        assert p[-1].returncode != 0
    p.append(env.materialize(m, lock, "a/mesh"))
    assert env.rows() and not leaked(env, *p), (leaked(env, *p), [x.stdout + x.stderr for x in p])


@both
@pytest.mark.parametrize("labelled", [False, True])
def test_a_key_that_can_t_be_one_is_said_by_its_name_alone(env, shop, who, labelled):
    name = {"hi3d": "HI3D_SECRET_KEY", "tripo": "TRIPO_API_KEY"}[who]
    env.extra_env[name] = "hi-secret tr-key\r\nX-Evil: 1"
    if labelled:
        env.home.mkdir(parents=True, exist_ok=True)
        (env.home / "config.json").write_text(json.dumps({"accounts": {who: "studio"}}))
    m, lock = env.checkout("a", chain(solid(env, who)))
    p = env.materialize(m, lock, "a/mesh")
    got = outcomes(p)["a/mesh"]
    assert got["outcome"] == "refused" and f"{name} can't be a key" in got["message"] and not env.rows() and not shop.jobs and not leaked(env, p)


@both
def test_an_exception_of_any_kind_leaves_an_adapter_without_a_key(shop, tmp_path, monkeypatch, who):
    for k, v in shop.env().items():
        monkeypatch.setenv(k, v)
    its = named(who, Env(tmp_path))
    call = at_hand(Env(tmp_path), {"provider": who, **SPEC[who]})
    view = View(call, {"job": "a-job-0001"}, None, "2027-01-01T00:00:00Z")

    def broken(*a, **more):
        raise RuntimeError(f"Invalid header value b'Bearer {'tr-key' if who == 'tripo' else 'hi-secret'}' for {SIGNED}")

    monkeypatch.setattr("palladion_materializer.adapters.services.request", broken)
    for ask in (lambda: its.submit(call), lambda: its.poll(view), lambda: its.fetch(view), lambda: its.recover(dataclasses.replace(view, provider_ids={})), lambda: its.named("a-job-0001", view)):
        try:
            said = str(ask())
        except Exception as e:  # noqa: BLE001
            said = f"{e!r} {e}"
            assert e.__cause__ is None and e.__suppress_context__
        assert not any(w in said for w in ("tr-key", "hi-secret", "s1gnature")), said


def test_a_header_that_can_t_be_one_is_refused_before_the_line_is_opened_and_isn_t_quoted():
    with pytest.raises(http.NeverOpened, match="Authorization") as e:
        http.request("POST", "http://127.0.0.1:9/x", headers={"Authorization": "Bearer tr-key\nX: 1"}, body=b"")
    assert "tr-key" not in str(e.value)


def test_a_mesh_whose_files_are_gone_goes_to_a_person_who_books_what_it_cost(env, shop):
    shop.faults["gone"] = True
    m, lock = env.checkout("a", chain(solid(env, "tripo")))
    got = bought(env, m, lock)
    assert got["code"] == UNKNOWN and "--charged-lost" in got["message"] and env.states() == [UNKNOWN], got
    assert bought(env, m, lock)["outcome"] != "locked" and len(shop.jobs) == 1  # and isn't bought again
    ruled = ("--by", "owner", "--note", "gone after seven days")
    assert env.cli("resolve", "a/mesh", "--not-created", *ruled).returncode != 0
    env.cli("resolve", "a/mesh", "--charged-lost", "--cost", "0.50", *ruled)
    assert env.states() == ["LOST"] and env.rows()[0]["cost_amount"] == "0.50"


def test_a_lost_job_that_is_found_with_its_files_gone_is_a_person_s_case_too(env, shop):
    shop.once["lose_reply"], shop.running = 1, True
    m, lock = env.checkout("a", chain(solid(env, "tripo")))
    assert bought(env, m, lock)["code"] == UNKNOWN
    shop.faults["gone"] = True
    ruled = ("resolve", "a/mesh", "--found", shop.jobs[0]["id"], "--by", "owner", "--note", "in the console")
    still = env.cli(*ruled)
    assert still.returncode != 0 and "still being made" in still.stderr and env.states() == [UNKNOWN]
    assert "--charged-lost" in outcomes(env.cli(*ruled))["a/mesh"]["message"] and env.states() == [UNKNOWN]


def test_a_reply_that_names_a_job_which_another_attempt_has_is_a_person_s_case(env, shop):
    """The first one's answer was lost, and a person took the second one's job for it, before the second had read its own answer."""
    m, lock = env.checkout("a", chain(solid(env, "hi3d"), solid(env, "hi3d", "b/mesh", pattern(64, 64, bytes([2, 90, 30, 160, 60, 2])))))
    env.materialize(m, lock, "a/mesh", faults="hi3d:replied=kill")
    env.materialize(m, lock, "b/mesh", faults="journal:after-write=kill")
    assert len(shop.jobs) == 2
    p = env.cli("resolve", "a/mesh", "--found", shop.jobs[1]["id"], "--by", "owner", "--note", "the wrong one")
    assert outcomes(p)["a/mesh"]["outcome"] == "locked", p.stdout + p.stderr
    for _ in range(2):
        p = env.materialize(m, lock, "b/mesh")
        assert outcomes(p)["b/mesh"]["code"] == UNKNOWN and env.states() == ["LOCKED", UNKNOWN] and len(shop.jobs) == 2, p.stdout
        assert all(x in p.stdout for x in (*(r["client_request_id"] for r in env.rows()), shop.jobs[1]["id"])), p.stdout  # both, however often it is asked
    ruled = ("--by", "owner", "--note", "looked it up")
    p = env.cli("resolve", "b/mesh", "--not-created", *ruled)  # there is a job, and it was paid for
    assert p.returncode != 0 and shop.jobs[1]["id"] in p.stderr and env.states()[1] == UNKNOWN
    assert outcomes(env.cli("resolve", "b/mesh", "--found", shop.jobs[0]["id"], *ruled))["b/mesh"]["outcome"] == "locked"
    assert "contested" not in entry_said(lock, "b/mesh")["provider_ids"] and len(shop.jobs) == 2


def test_a_job_that_is_found_by_itself_after_a_person_gave_it_to_another_stays_with_a_person(env, shop):
    m, lock = env.checkout("a", chain(solid(env, "tripo"), solid(env, "tripo", "b/mesh", pattern(64, 64, bytes([2, 90, 30, 160, 60, 2])))))
    shop.running = True  # its history lists nothing yet
    for rid in ("a/mesh", "b/mesh"):
        shop.once["lose_reply"] = 1
        env.materialize(m, lock, rid)
    assert env.states() == [UNKNOWN] * 2 and len(shop.jobs) == 2
    wrong = ("resolve", "a/mesh", "--found", shop.jobs[1]["id"], "--by", "owner", "--note", "the wrong one")
    env.cli(*wrong)
    assert outcomes(env.cli(*wrong))["a/mesh"]["outcome"] == "locked"  # nothing says yet that it is another's
    shop.running = False
    for _ in range(2):
        p = env.materialize(m, lock, "b/mesh")
        assert outcomes(p)["b/mesh"]["code"] == UNKNOWN and len(shop.jobs) == 2, p.stdout
        assert all(x in p.stdout for x in (*(r["client_request_id"] for r in env.rows()), shop.jobs[1]["id"])) and "--not-created" not in p.stdout, p.stdout
    ruled = ("--by", "owner", "--note", "looked it up")
    assert env.cli("resolve", "b/mesh", "--not-created", *ruled).returncode != 0 and env.states()[1] == UNKNOWN
    env.cli("resolve", "b/mesh", "--charged-lost", "--cost", "0.50", *ruled)
    assert env.states() == ["LOCKED", "LOST"]


def test_a_job_that_tripo_has_under_another_attempt_s_id_isn_t_taken(env, shop):
    m, lock = env.checkout("a", chain(solid(env, "tripo"), solid(env, "tripo", "b/mesh", pattern(64, 64, bytes([2, 90, 30, 160, 60, 2])))))
    shop.running = True
    for rid in ("a/mesh", "b/mesh"):
        shop.once["lose_reply"] = 1
        env.materialize(m, lock, rid)
    shop.running = False
    for _ in range(2):
        p = env.cli("resolve", "a/mesh", "--found", shop.jobs[1]["id"], "--by", "owner", "--note", "the wrong one")
    assert p.returncode != 0 and env.rows()[1]["client_request_id"] in p.stderr and env.states()[0] == UNKNOWN, p.stdout + p.stderr


def test_two_scenes_with_a_fox_each_are_told_each_its_own_price(tmp_path, monkeypatch, capsys):
    from palladion_materializer import cli
    from palladion_materializer.core import Materializer
    from palladion_materializer.looks import Look

    env = Env(tmp_path)
    for k, v in env.env().items():
        monkeypatch.setenv(k, v)
    looks = []
    with Materializer(home=env.home, store=BlobStore(env.home / "blobs")) as mat:
        for scene, who in (("riemann", "hi3d"), ("euler", "tripo")):
            m, _ = env.checkout("a")
            mesh = solid(env, who, "fox/mesh")
            mesh["conditioning"] = [{"role": "view_front", "source": {"kind": "asset", "id": "fox/picture"}}]
            doc = manifest(image("fox/picture", prompt=scene) | {"for": "fox"}, mesh, thing("fox", mesh="fox/mesh", asked=mesh["asked"]), scene=scene)
            lock = m.parent / f"{scene}.lock"
            mat.materialize(doc, lock)
            looks.append(Look("fox/picture", None, ("sha256:0",), lock_dir=lock, of=("demo", scene, "fox/picture")))
        cli._say_how_to_choose(cli.build_parser().parse_args(["candidates"]), looks, mat.once_chosen)
    first, second = [line for line in capsys.readouterr().err.splitlines() if "from the one you take" in line]
    assert "hi3d" in first and "0.90" in first and "tripo" in second and "0.50" in second


def test_what_it_costs_is_said_before_it_is_bought(env, shop):
    m, lock = env.checkout("a", chain(solid(env, "hi3d")))
    told = json.loads(env.cli("plan", "--manifest", m, "--lock-dir", lock).stdout)
    assert "0.90" in json.dumps(told) and not env.rows()
    assert "is asked for of hi3d, for 0.90 USD" in env.materialize(m, lock, "a/mesh").stderr


def test_a_fresh_clone_is_told_the_price_before_it_has_the_picture(env, shop, tmp_path):
    ours = solid(env, "hi3d")
    ours["conditioning"][0]["source"] = {"kind": "asset", "id": "a/picture"}
    step = {**image("a/picture"), "for": "a", "asked": ours["asked"]}
    doc = manifest(step, *chain(ours)["requests"])
    m, lock = env.checkout("a", doc)
    blob = outcomes(env.materialize(m, lock))["a/picture"]["blob"]
    assert env.cli("approve", "a/picture", blob, "--lock-dir", lock, "--by", "owner").returncode == 0
    there = Env(tmp_path / "there")
    m2, lock2 = there.checkout("a", doc)
    shutil.copytree(lock, lock2)
    p = there.cli("plan", "--manifest", m2, "--lock-dir", lock2)
    its = {i["id"]: i for i in json.loads(p.stdout)}["a/mesh"]
    assert its["would"] == "waiting" and its["code"] == "LOCK_BLOB_MISSING" and its["estimate"]["amount"] == "0.90", p.stderr


def test_whoever_has_a_thing_remade_by_a_service_is_told_the_price_and_what_to_type(env, shop):
    own = solid(env, "hi3d")
    ours = {**own, "spec": {"provider": "mock", "model": "recoverable/mesh"}}
    m, lock = env.checkout("a", chain(ours))
    got = outcomes(env.materialize(m, lock))["a"]
    assert env.cli("approve", "a", got["blob"], "--lock-dir", lock, "--by", "owner").returncode == 0, got
    m.write_bytes(dump_bytes(chain(own)))
    got = outcomes(env.materialize(m, lock))["a"]
    assert got["outcome"] == "stale" and "for 0.90 USD" in got["message"] and "--renew a." in got["message"] and not shop.jobs, got
    plan = lambda *more: {i["id"]: i for i in json.loads(env.cli("plan", "--manifest", m, "--lock-dir", lock, *more).stdout)}  # noqa: E731
    assert "estimate" not in plan()["a/mesh"]
    its = plan("--renew", "a")
    assert its["a/mesh"]["would"] == "call" and Decimal(its["a/mesh"]["estimate"]["amount"]) == Decimal("0.90") and its["a"]["would"] == "waiting"
    assert not shop.jobs and "a/mesh" not in {r["asset"] for r in env.rows() if r["provider"] == "hi3d"}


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
