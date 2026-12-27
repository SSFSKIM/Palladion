"""The models that we run ourselves: jobs on a machine (here, this one) with models that are stood in for."""

from __future__ import annotations

import fcntl
import json
import time
from decimal import Decimal
from pathlib import Path

import numpy as np
import pytest
from helpers import Env, manifest, outcomes

from palladion_materializer.adapters.open_models import Machine
from palladion_materializer.card import bundle
from palladion_materializer.card.jobs import Jobs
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
    assert said["provider_ids"]["stood in for"] == "pixal3d" and said["provider_ids"]["code"] == bundle()[0]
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
    while set((said := json.loads(card.cli("card", "status").stdout))["lanes"].values()) != {"ended"} and time.monotonic() < until:
        time.sleep(0.3)
    assert set(said["lanes"].values()) == {"ended"} and [r["ok"] for r in said["last"]] == [True, True]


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


def test_who_waits_reads_what_the_queue_says(tmp_path):
    queue = tmp_path / "queue"
    queue.write_text('#!/bin/sh\nprintf "asking\\r\\033[1m3rd in line\\033[0m\\n"\nsleep 2\nexec "$@"\n')
    queue.chmod(0o755)
    card = Card(tmp_path, run=str(queue))
    m, lock = card.checkout("a", manifest(picture(prompt="slowly")))
    said = [line.partition(" after ")[0] for line in card.materialize(m, lock).stderr.splitlines()]
    assert [line for line in said if line != "a/picture, take 1 waits for the card"] == [
        "a/picture, take 1 is asked for", "a/picture, take 1 waits for the card: 3rd in line", "a/picture, take 1 is being made", "a/picture, take 1 is there"]


def test_a_place_in_the_line_of_a_lane_that_is_at_work(tmp_path):
    jobs = Jobs(str(tmp_path))
    for k, name in enumerate(("one", "two", "three")):
        (at := jobs.dir / name).mkdir()
        (at / "at").write_text(str(k))
        (at / "job.json").write_text(json.dumps({"lane": {"name": "all" if name != "one" else "other"}}))
    with open(jobs.locks("all")[1], "a") as working:
        fcntl.flock(working, fcntl.LOCK_EX)
        assert [jobs.waits(jobs.dir / name).get("before") for name in ("two", "three")] == [0, 1]


def test_a_job_that_waits_follows_the_configuration(tmp_path):
    card = Card(tmp_path, run="sleep 60; false")
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults="SUBMITTED:after-commit=kill").returncode == -9
    lanes = [{"kinds": ["image"]}, {"kinds": ["mesh", "skeleton"]}]
    (card.home / "config.json").write_text(json.dumps({"card": {**{k: v for k, v in card.told.items() if k != "run"}, "lanes": lanes}}))
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate"


def test_a_job_costs_what_the_machine_cost_when_it_was_sent(card):
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults="card:sent=kill").returncode == -9
    (card.home / "config.json").write_text(json.dumps({"card": {**card.told, "per_hour": "0"}}))
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate"
    assert Decimal(card.rows()[0]["cost_amount"]) > 0


def test_another_folder_is_not_asked_after_what_the_first_was_sent(card):
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults="SUBMITTED:after-commit=kill").returncode == -9
    (card.home / "config.json").write_text(json.dumps({"card": {**card.told, "folder": str(card.folder) + "-2"}}))
    card.materialize(m, lock)
    assert card.rows()[0]["state"] == "SUBMITTED" and not card.rows()[0]["not_created"]


def test_a_job_ends_with_its_lanes_time(tmp_path):
    card = Card(tmp_path, minutes=1)
    m, lock = card.checkout("a", manifest(picture(prompt="until it is over")))
    got = outcomes(card.materialize(m, lock))["a/picture"]
    assert got["outcome"] == "failed" and "its lane has 1 minutes" in got["message"]
    assert Decimal(card.rows()[0]["cost_amount"]) < 60


def test_an_old_failure_still_says_what_it_cost(tmp_path):
    import os

    from palladion_materializer.card.jobs import Jobs, write

    folder = tmp_path / "jobs/pldn-old"
    (folder / "in").mkdir(parents=True)
    write(folder / "done.json", {"ok": False, "seconds": 9})
    os.utime(folder, (0, 0))
    Jobs(str(tmp_path)).sweep()
    assert Jobs(str(tmp_path)).state("pldn-old")["seconds"] == 9 and not (folder / "in").exists()


def test_yesterdays_inputs_go_and_a_folder_beside_them_stays(tmp_path, monkeypatch):
    """ComfyUI makes a folder of its own where it looks for inputs: a day later every mesh failed on it."""
    import importlib
    import os

    from palladion_materializer import card as there

    monkeypatch.syspath_prepend(str(Path(there.__file__).parent))
    old = (tmp_path / "in/3d", tmp_path / "in/pldn-old-0.png", tmp_path / "job/in/0")
    for at in old:
        at.parent.mkdir(parents=True, exist_ok=True)
        at.mkdir() if at.name == "3d" else at.write_bytes(b"x")
        os.utime(at, (0, 0))
    assert importlib.import_module("models").Models(tmp_path, 6)._input(tmp_path / "job", 0, ".png") == "job-0.png"
    assert sorted(p.name for p in (tmp_path / "in").iterdir()) == ["3d", "job-0.png"]


def test_a_machine_that_cant_be_reached_loses_nothing(card):
    m, lock = card.checkout("a", manifest(picture()))
    assert card.materialize(m, lock, faults="card:sent=kill").returncode == -9
    (card.home / "config.json").write_text(json.dumps({"card": {**card.told, "reach": "no-such-host.invalid"}}))
    got = card.materialize(m, lock)
    assert got.returncode == 1 and [r["state"] for r in card.rows()][0] in ("UNKNOWN", "UNKNOWN_PENDING_RECONCILE"), got.stdout
    (card.home / "config.json").write_text(json.dumps({"card": card.told}))
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate" and len(card.ran()) == 1


def test_a_model_that_the_machine_lacks_is_told_before_anything_is_sent(card, monkeypatch):
    from palladion_materializer import card as there

    m, lock = card.checkout("a", manifest(picture(attempt_cap={"draft": 1})))
    card.folder.mkdir()
    (card.folder / "lacks flux-2-klein-4b").touch()
    got = card.materialize(m, lock)
    said = outcomes(got)["a/picture"]
    assert got.returncode == 1 and said["outcome"] == "refused" and "card setup flux-2-klein-4b" in said["message"], said
    assert not card.rows() and not card.ran()
    (card.folder / "lacks flux-2-klein-4b").unlink()
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "candidate"  # the one that its cap allows
    card.approve(lock, "a/picture", card.rows()[0]["blob"])
    (card.folder / "lacks flux-2-klein-4b").touch()
    assert outcomes(card.materialize(m, lock))["a/picture"]["outcome"] == "locked"  # what stands is asked for nowhere
    monkeypatch.delenv("PALLADION_CARD_MODELS", raising=False)
    monkeypatch.syspath_prepend(str(Path(there.__file__).parent))
    assert Jobs(str(card.folder)).has("marigold-v2-albedo")["lacks"].endswith("card setup marigold-v2-albedo")  # the real ones say which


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
    ({"reach": None, "folder": "x", "per_hour": "cheap", "unit": "USD"}, "per_hour is a decimal"),
    ({"reach": None, "folder": "x", "per_hour": ".64", "unit": "USD"}, "per_hour is a decimal"),
    ({"reach": None, "folder": "x", "per_hour": "1", "unit": ""}, "can't be empty"),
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
    (lambda r: r[3]["spec"].update(prompt="flat light"), "prompt"),
    (lambda r: r[0]["spec"].pop("prompt"), "prompt"),
])
def test_what_a_model_does_not_take_is_refused_before_anything_is_sent(edit, why):
    r = [picture(), solid("a/mesh", "pixal3d", "view_front", "a/picture"), solid("a/bones", "skintokens", "mesh", "a/mesh"),
         solid("a/unlit", "marigold-v2-albedo", "base", "a/picture")]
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


class _Tokens:
    num_discrete, token_id_branch, eos = 256, 256, 258


def _said(script, choose):
    """What comes of asking ``script`` for one token after another, ``choose`` taking one of those allowed."""
    said = []
    while (token := choose(said, script.next(said))) != _Tokens.eos:
        said.append(token)
    return said


def test_a_persons_bones_are_laid_down_and_only_their_places_are_found():
    from palladion_materializer.card.skeleton import Script, tree

    script = Script(_Tokens, person=True, fingers=True, hangs=False)
    rng = np.random.default_rng(1)
    said = _said(script, lambda said, may: int(rng.choice(may)))
    assert len(script.names) == 52 and [script.names[p] if p >= 0 else None for p in script.parents] == [up for _, up in tree(True)]
    assert said.count(_Tokens.token_id_branch) == 12  # two shoulders, two times four fingers, two legs


def test_an_animals_bones_hang_from_one_another_and_stand_apart():
    from palladion_materializer.card.skeleton import MOST_BONES, NEAR, Script

    rng = np.random.default_rng(2)
    said = _said(Script(_Tokens, person=False, fingers=False, hangs=False),
                 lambda said, may: int(rng.choice([m for m in may if m < 240 or m >= 256][:9 if len(said) % 7 else None])))
    joints, i = [], 0
    while i < len(said):
        if said[i] == _Tokens.token_id_branch:
            assert tuple(said[i + 1:i + 4]) in joints
            i += 4
        joints.append(tuple(said[i:i + 3]))
        i += 3
    apart = np.abs(np.array(joints)[:, None] - np.array(joints)[None]).max(-1) + 1000 * np.eye(len(joints), dtype=int)
    assert len(joints) <= MOST_BONES and (len(joints) == 1 or apart.min() >= NEAR)


def test_fingers_are_named_from_the_thumbs_side():
    from palladion_materializer.card.skeleton import fingers_in_order, tree

    names = [n for n, _ in tree(True)]
    at = np.zeros((len(names), 3))
    for s, side in (("left", 1), ("right", -1)):
        for k, f in enumerate(("Little", "Index", "Middle", "Ring")):  # as they were said, one before its turn
            for i, n in enumerate(("Proximal", "Intermediate", "Distal")):
                at[names.index(s + f + n)] = side * (1 + 0.1 * i), 0.1 * k, 0
        at[names.index(s + "ThumbDistal")] = side * 1.1, -0.3, 0
    order = fingers_in_order(names, at)
    assert sorted(order) == list(range(len(names)))
    assert [at[order[names.index("left" + f + "Proximal")]][1] for f in ("Index", "Middle", "Ring", "Little")] == pytest.approx([0, 0.1, 0.2, 0.3])


def test_an_animal_is_turned_so_that_its_length_lies_front_to_back():
    from palladion_materializer.card.skeleton import headings

    rng = np.random.default_rng(3)
    body = rng.normal(size=(4000, 3)) * (0.2, 1.0, 0.4)
    assert [round(np.degrees(a)) % 180 for a in headings(body)] == [0, 0]  # as it is, and the other way round
    c, s = np.cos(np.radians(40)), np.sin(np.radians(40))
    turned = headings(body @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]).T)
    assert len(turned) == 3 and all(abs((np.degrees(a) + 40 + 90) % 180 - 90) < 3 for a in turned[1:])
