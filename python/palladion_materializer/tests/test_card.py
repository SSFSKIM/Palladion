"""The models that we run ourselves: jobs on a machine (here, this one) with models that are stood in for."""

from __future__ import annotations

import json
import time
from decimal import Decimal
from pathlib import Path

import numpy as np
import pytest
from helpers import Env, manifest, outcomes

from palladion_materializer.adapters.open_models import Machine
from palladion_materializer.card import bundle
from palladion_materializer.card.weights import FILES, MODELS, PROGRAMS
from palladion_materializer.codes import MaterializerError
from palladion_materializer.config import ConfigError, load_config
from palladion_materializer.formats import capabilities as caps
from palladion_materializer.formats import read_lock, validate_manifest

HERE = Path(__file__).resolve().parent
PRICE = {"per_hour": "3600", "unit": "USD"}  # a second costs a dollar


class Card(Env):
    def __init__(self, root, **card):
        super().__init__(root, extra_env={"PALLADION_CARD_MODELS": str(HERE / "fake_card.py")})
        self.folder = root / "card"
        self.home.mkdir(parents=True, exist_ok=True)
        self.told = {"reach": None, "folder": str(self.folder), "idle_s": 2, "poll_s": "0.1", **PRICE, **card}
        (self.home / "config.json").write_text(json.dumps({"card": self.told}))

    def ran(self):
        return [json.loads(r) for r in (self.folder / "ran").read_text().splitlines()] if (self.folder / "ran").exists() else []

    def workers(self):
        return (self.folder / "loaded").read_text().splitlines()

    def approve(self, lock, rid, blob):
        p = self.cli("approve", "--lock-dir", lock, rid, blob, "--by", "owner")
        assert outcomes(p)[rid]["outcome"] == "locked", p.stdout + p.stderr


@pytest.fixture
def card(tmp_path):
    return Card(tmp_path)


def picture(rid="a/picture", prompt="a kettle", **more):
    spec = {"provider": "open", "model": "flux-2-klein-4b", "prompt": prompt, "aspect": [5, 4], **more.pop("spec", {})}
    return {"id": rid, "kind": "image", "tier": "draft", "spec": spec, "conditioning": [], **more}


def solid(rid, model, role, source, **spec):
    return {"id": rid, "kind": MODELS[model].kind, "tier": "draft", "spec": {"provider": "open", "model": model, **spec},
            "conditioning": [{"role": role, "source": {"kind": "asset", "id": source}}]}


def test_words_become_a_picture_a_mesh_and_bones(card):
    mesh, bones = solid("a/mesh", "pixal3d", "view_front", "a/picture", fov=34), solid("a/bones", "skintokens", "mesh", "a/mesh", body="animal")
    m, lock = card.checkout("a", manifest(picture(takes=2), mesh, bones))
    first = outcomes(card.materialize(m, lock))
    assert first["a/picture"]["outcome"] == "candidate", first
    assert first["a/mesh"]["outcome"] == "waiting"
    card.approve(lock, "a/picture", first["a/picture"]["blob"])
    card.approve(lock, "a/mesh", outcomes(card.materialize(m, lock))["a/mesh"]["blob"])
    card.approve(lock, "a/bones", outcomes(card.materialize(m, lock))["a/bones"]["blob"])
    ran = card.ran()
    assert len(ran) == 4 and ran[0]["seed"] != ran[1]["seed"] and ran[0]["size"] == [1312, 1056]
    entry = read_lock(lock).assets["a/mesh"]
    said = entry["provenance"]
    assert said["provider_ids"]["pixal3d"] == "sha256:" + FILES["pixal3d"].sha256
    assert said["provider_ids"]["comfyui"] == PROGRAMS["comfyui"].commit
    assert said["account"] == "open:card" and said["machine"]["per_hour"] == "3600"
    assert Decimal(said["cost"]["amount"]) == Decimal(said["machine"]["seconds"])  # at a dollar a second
    assert entry["media"]["gives"] == "solid" and entry["media"]["triangles"] == 12
    assert not list((card.folder / "jobs").glob("pldn-*"))  # what is in the store and the remote no longer lies there


@pytest.mark.parametrize("point", ["card:before-send", "card:sent", "journal:after-write", "SUBMITTED:after-commit", "fetch:after-put",
                                   "push:after", "FETCHED:after-commit"])
def test_a_job_whose_asker_was_killed_is_made_once(card, point):
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults=f"{point}=kill").returncode == -9
    got = outcomes(card.materialize(m, lock))["a/picture"]
    assert got["outcome"] == "candidate", got
    assert len(card.ran()) == 1
    made = [r for r in card.rows() if r["state"] == "DELIVERED"]
    assert len(made) == 1 and Decimal(made[0]["cost_amount"]) > 0


def test_a_sending_that_was_given_up_begins_nothing_when_it_arrives(card):
    machine = Machine(load_config(card.home).card)
    assert machine.job("find", "pldn-late")["state"] == "absent"
    assert machine.job("put", "pldn-late", data=b"")["state"] == "absent"
    assert not (card.folder / "jobs/pldn-late/job.json").exists()


def test_a_dead_workers_job_is_made_once_more_and_its_seconds_count(card):
    m, lock = card.checkout("a", manifest(picture(prompt="it dies once")))
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate"
    assert len(card.ran()) == 2 and len(card.workers()) == 2
    assert Decimal(card.rows()[0]["cost_amount"]) >= 1


def test_a_job_that_kills_every_worker_fails_and_costs_what_it_took(card):
    m, lock = card.checkout("a", manifest(picture(prompt="it dies always")))
    got = outcomes(card.materialize(m, lock))["a/picture"]
    assert got["outcome"] == "failed" and "died 2 times" in got["message"]
    assert Decimal(card.rows()[0]["cost_amount"]) >= 2 and len(card.ran()) == 2


def test_a_failure_is_said_and_costs_its_seconds(card):
    m, lock = card.checkout("a", manifest(picture(prompt="it breaks"), picture("b/picture")))
    got = outcomes(card.materialize(m, lock))
    assert got["a/picture"]["outcome"] == "failed" and "out of memory" in got["a/picture"]["message"]
    assert got["b/picture"]["outcome"] == "candidate"
    assert Decimal(card.rows()[0]["cost_amount"]) >= Decimal("0.6")


def test_jobs_of_two_askers_share_one_worker_which_then_goes(card):
    m, lock = card.checkout("a", manifest(picture(prompt="slowly")))
    m2, lock2 = card.checkout("b", {**manifest(picture("b/picture")), "scene": "other"})
    lock2 = lock2.with_name("other.lock")
    first = card.spawn("materialize", "--manifest", m, "--lock-dir", lock)
    assert outcomes(card.materialize(m2, lock2))["b/picture"]["outcome"] == "candidate"
    first.communicate(timeout=60)
    assert first.returncode == 0 and len(card.workers()) == 1 and len({r["worker"] for r in card.ran()}) == 1
    until = time.monotonic() + 10
    while (said := json.loads(card.cli("card", "status").stdout))["lanes"] != {"all": "ended"} and time.monotonic() < until:
        time.sleep(0.3)
    assert said["lanes"] == {"all": "ended"} and [r["ok"] for r in said["last"]] == [True, True]


def test_each_lane_has_its_worker_and_its_command(tmp_path):
    queue = tmp_path / "queue"
    queue.write_text(f'#!/bin/sh\necho "$1" >> {tmp_path}/asked\nshift\nexec "$@"\n')
    queue.chmod(0o755)
    card = Card(tmp_path, lanes=[{"kinds": ["image", "skeleton"], "run": f"{queue} {{minutes}}", "minutes": 7, "card_gb": "6.5"},
                                 {"kinds": ["mesh"], "run": f"{queue} {{minutes}}", "minutes": 11}])
    m, lock = card.checkout("a", manifest(picture(), solid("a/mesh", "pixal3d", "view_front", "a/picture")))
    card.approve(lock, "a/picture", outcomes(card.materialize(m, lock))["a/picture"]["blob"])
    assert outcomes(card.materialize(m, lock))["a/mesh"]["outcome"] == "candidate"
    assert (tmp_path / "asked").read_text().split() == ["7", "11"]
    assert [w.split()[1] for w in card.workers()] == ["6.5", "0.0"]


def test_a_queue_that_never_starts_the_worker_is_a_failure_and_no_endless_wait(tmp_path):
    card = Card(tmp_path, run="echo the queue is shut; false")
    m, lock = card.checkout("a", manifest(picture()))
    got = outcomes(card.materialize(m, lock))["a/picture"]
    assert got["outcome"] == "failed" and "the queue is shut" in got["message"]


def test_a_job_that_waits_follows_the_configuration(tmp_path):
    card = Card(tmp_path, run="sleep 60; false")
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults="SUBMITTED:after-commit=kill").returncode == -9
    lanes = [{"kinds": ["image"]}, {"kinds": ["mesh", "skeleton"]}]
    (card.home / "config.json").write_text(json.dumps({"card": {**{k: v for k, v in card.told.items() if k != "run"}, "lanes": lanes}}))
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate"


def test_a_machine_that_cant_be_reached_loses_nothing(card):
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults="card:sent=kill").returncode == -9
    (card.home / "config.json").write_text(json.dumps({"card": {**card.told, "reach": "no-such-host.invalid"}}))
    got = card.materialize(m, lock)
    assert got.returncode == 1 and [r["state"] for r in card.rows()][0] in ("UNKNOWN", "UNKNOWN_PENDING_RECONCILE"), got.stdout
    (card.home / "config.json").write_text(json.dumps({"card": card.told}))
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate" and len(card.ran()) == 1


def test_without_a_machine_a_scene_builds_and_nothing_is_asked(tmp_path):
    env = Env(tmp_path)
    m, lock = env.checkout("a", manifest(picture()))
    got = outcomes(env.materialize(m, lock))["a/picture"]
    assert got["outcome"] == "skipped" and "no adapter" in got["message"]


def test_how_the_machine_is_reached(tmp_path):
    (tmp_path / "config.json").write_text(json.dumps({"card": {"reach": "a-machine", "folder": "~/my cards", **PRICE}}))
    machine = Machine(load_config(tmp_path).card)
    assert machine.argv("true")[0] == "ssh" and machine.argv("true")[-3:] == ["--", "a-machine", "true"]
    assert machine.code_there("jobs.py", "about").startswith(f"test -e \"$HOME\"/'my cards'/code/{bundle()[0]}/jobs.py || exit 66;")


@pytest.mark.parametrize("card, why", [
    ({"folder": "x", **PRICE}, "needs reach"),
    ({"reach": "-oProxyCommand=x", "folder": "x", **PRICE}, "a name that ssh knows"),
    ({"reach": None, "folder": "x", "per_hour": "cheap", "unit": "USD"}, "per_hour can't be"),
    ({"reach": None, "folder": "x", "host": "y", **PRICE}, "has no host"),
    ({"reach": None, "folder": "x", "lanes": [{"kinds": ["image"]}], **PRICE}, "no lane is for mesh, skeleton"),
    ({"reach": None, "folder": "x", "run": "q", "lanes": [], **PRICE}, "said by each lane"),
    ({"reach": None, "folder": "x", "lanes": [{"kinds": ["film"]}], **PRICE}, "each in one lane"),
])
def test_a_card_that_is_told_wrong_is_refused(tmp_path, card, why):
    (tmp_path / "config.json").write_text(json.dumps({"card": card}))
    with pytest.raises(ConfigError, match=why):
        load_config(tmp_path)


@pytest.mark.parametrize("edit, why", [
    (lambda r: r[1]["spec"].update(fov=200), "120"),
    (lambda r: r[1]["spec"].update(prompt="a kettle"), "prompt"),
    (lambda r: r[2]["spec"].update(body="plant"), "person"),
])
def test_what_a_model_does_not_take_is_refused_before_anything_is_sent(edit, why):
    r = [picture(), solid("a/mesh", "pixal3d", "view_front", "a/picture"), solid("a/bones", "skintokens", "mesh", "a/mesh")]
    validate_manifest(manifest(*r))
    edit(r)
    with pytest.raises(MaterializerError, match=why):
        validate_manifest(manifest(*r))


def test_the_tables_agree():
    assert {m for _, m in caps.OPEN} == set(MODELS)
    assert all(caps.OPEN["open", n].kind == m.kind and set(m.files) <= set(FILES) and m.program in PROGRAMS for n, m in MODELS.items())
    assert len({f.place for f in FILES.values()}) == len(FILES)


def test_bones_are_added_and_nothing_else_moves(tmp_path):
    from palladion_materializer.card.bones import Solid, welded
    from palladion_materializer.recipes.glb import Glb
    from palladion_materializer.standins import Box, boxes_glb

    raw = boxes_glb([Box("body", (0, 0, 0), (0.4, 0.3, 1)), Box("head", (0.05, 0, 1.05), (0.35, 0.3, 1.35))])
    (tmp_path / "plain.glb").write_bytes(raw)
    solid = Solid(raw)
    points, faces, of = welded(solid.points, solid.faces)
    assert len(points) == 16 and np.allclose(points[of], solid.points, atol=1e-6) and len(faces) == 24
    high = solid.points[:, 1] > 1.02
    (tmp_path / "boned.glb").write_bytes(solid.boned(["hips", "head"], [-1, 0], [[0, 0.2, 0], [0, 1.05, 0]],
                                                    np.stack([~high, high], 1).astype(float), {"hips": 0, "head": 1}))
    before, after = Glb.read(tmp_path / "plain.glb"), Glb.read(tmp_path / "boned.glb")
    for a, b in zip(before.drawn(), after.drawn(), strict=True):  # as it stands on its bones, where they are
        assert a.part == b.part and np.allclose(a.points, b.points, atol=1e-5) and np.array_equal(a.faces, b.faces)
    assert after.doc["extensions"]["VRMC_vrm"]["humanoid"]["humanBones"]["head"] == {"node": after.doc["skins"][0]["joints"][1]}
