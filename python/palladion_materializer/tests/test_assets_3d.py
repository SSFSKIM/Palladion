"""Assets in 3D: bought and made entries, a chain from pictures to a thing, lists of files, the project's assets."""

from __future__ import annotations

import json
import shutil
import time

import pytest
from helpers import PROJECT, Env, image, manifest, outcomes, speech, tree

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.codes import MaterializerError
from palladion_materializer.formats import (
    LockDirectory, dump_bytes, dump_files, lay_out, made_key, read_files, read_lock, validate_files, validate_manifest,
)
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.measure import measure
from palladion_materializer.standins import Box, boxes_glb, standin

FORM = {"extent": ["0.5", "0.4", "1.7"], "exact": "z", "origin": "ground", "front": "-y", "parts": [{"name": "nurse"}],
        "limits": {"triangles": 60000, "picture": 2048}}


def words(text):
    from palladion_materializer.formats import sha256_id

    return sha256_id(text.encode())


def asset(rid, role, **source):
    return {"role": role, "source": {"kind": "asset", "id": rid, **source}}


def solid(rid, kind="mesh", conditioning=(), tier="draft", model="recoverable", **more):
    spec = {"provider": "mock", "model": f"{model}/{kind}", **more.pop("spec", {})}
    return {"id": rid, "kind": kind, "tier": tier, "spec": spec, "conditioning": list(conditioning), **more}


def thing(rid="people/nurse", mesh="people/nurse/mesh", form=FORM, **more):
    return {"id": rid, "kind": "made", "recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": {}}, "form": form,
            "inputs": [asset(mesh, "mesh")], **more}


def chain(prompt="a nurse", takes=1, version=1, form=FORM, said=None, **mesh):
    """A picture to be chosen, a mesh bound as it comes, and the thing."""
    asked = {"way": "person", "version": version, "words": words(said or prompt)}
    step = {"for": "people/nurse", "asked": asked}
    return [{**image("people/nurse/picture", prompt=prompt), **step, "takes": takes},
            solid("people/nurse/mesh", conditioning=[asset("people/nurse/picture", "view_front")], approve="on-delivery", **step, **mesh),
            thing(form=form, asked=asked)]


@pytest.fixture
def env(tmp_path):
    return Env(tmp_path)


def candidates(env, rid):
    return [r["blob"] for r in env.rows() if r["asset"] == rid and r["state"] == "DELIVERED"]


def approve(env, lock, rid, blob=None):
    p = env.cli("approve", "--lock-dir", lock, rid, blob or candidates(env, rid)[-1], "--by", "owner")
    assert outcomes(p)[rid]["outcome"] in ("locked", "adopted"), p.stdout + p.stderr


def finished(env, m, lock):
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock)
    approve(env, lock, "people/nurse")


# --- the chain ----------------------------------------------------------------------------


def test_a_chain_goes_from_words_to_a_thing_with_two_approvals(env):
    m, lock = env.checkout("a", manifest(*chain(takes=3)))
    got = outcomes(env.materialize(m, lock))
    assert got["people/nurse/picture"]["outcome"] == "candidate" and got["people/nurse/mesh"]["outcome"] == "waiting"
    assert got["people/nurse"]["outcome"] == "waiting"
    three = candidates(env, "people/nurse/picture")
    assert len(set(three)) == 3 == len(env.calls())
    env.materialize(m, lock)  # a second run orders no fourth
    assert len(env.calls()) == 3
    approve(env, lock, "people/nurse/picture", three[0])
    got = outcomes(env.materialize(m, lock))
    assert got["people/nurse/mesh"]["outcome"] == "locked" and got["people/nurse"]["outcome"] == "candidate"
    assert len(env.calls()) == 4
    approve(env, lock, "people/nurse")
    held = read_lock(lock).assets
    entry = held["people/nurse"]
    assert held["people/nurse/mesh"]["approval"]["by"] == "policy:on-delivery"
    assert held["people/nurse/picture"]["provenance"]["attempts"] == 3  # the first was picked, and the cap has had three
    assert entry["key"] == made_key(entry["recipe"], entry["form"], entry["inputs"])
    assert entry["inputs"][0]["blob"] == held["people/nurse/mesh"]["blob"]
    assert entry["media"]["extent"][2] == "1.7" and entry["media"]["parts"][0]["name"] == "mock"  # the file's own nodes keep their names
    before = tree(lock)
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked"
    assert tree(lock) == before and len(env.calls()) == 4


def test_a_run_that_was_cut_short_goes_on_to_all_the_takes(env):
    m, lock = env.checkout("a", manifest(*chain(takes=3)))
    assert env.materialize(m, lock, faults="journal:after-write=kill").returncode == -9 and len(env.calls()) == 1
    env.materialize(m, lock)
    assert len(set(candidates(env, "people/nurse/picture"))) == 3 == len(env.calls())


def test_a_take_that_was_not_picked_can_be_picked_later_without_a_call(env):
    m, lock = env.checkout("a", manifest(*chain(takes=2)))
    env.materialize(m, lock)
    one, two = candidates(env, "people/nurse/picture")
    approve(env, lock, "people/nurse/picture", one)
    approve(env, lock, "people/nurse/picture", two)
    assert read_lock(lock).assets["people/nurse/picture"]["blob"] == two and len(env.calls()) == 2


def test_a_thing_that_stands_buys_nothing_for_a_chain_that_was_written_anew(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    new = chain(prompt="a nurse, the light even", said="a nurse", version=2)
    extra = {**solid("people/nurse/colour", "texture", [asset("people/nurse/mesh", "mesh"), asset("people/nurse/picture", "view_front")]),
             "for": "people/nurse", "approve": "on-delivery", "asked": new[0]["asked"]}
    new[2]["inputs"] = [asset("people/nurse/colour", "mesh")]
    m.write_bytes(dump_bytes(manifest(*new[:2], extra, new[2])))
    got = outcomes(env.materialize(m, lock))
    assert got == {"people/nurse": got["people/nurse"]} and got["people/nurse"]["outcome"] == "locked"
    assert "newer" in got["people/nurse"]["message"] and len(env.calls()) == paid
    # another worktree that hasn't merged the lock finds the thing before it asks for a step
    other, lock2 = env.checkout("b", manifest(*new[:2], extra, new[2]))
    assert outcomes(env.materialize(other, lock2))["people/nurse"]["outcome"] == "adopted"
    assert len(env.calls()) == paid
    assert read_lock(lock2).assets["people/nurse"] == read_lock(lock).assets["people/nurse"]


def test_what_the_author_changed_makes_it_stale_and_renewing_goes_step_by_step(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    m.write_bytes(dump_bytes(manifest(*chain(prompt="an old nurse"))))
    got = outcomes(env.materialize(m, lock))["people/nurse"]
    assert got["outcome"] == "stale" and "people/nurse/picture" in got["message"] and len(env.calls()) == paid
    for _ in range(2):  # a second renewal finds the candidate of the first
        got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))
        assert got["people/nurse/picture"]["outcome"] == "candidate"
        assert got["people/nurse/mesh"]["outcome"] == got["people/nurse"]["outcome"] == "waiting"  # not from the old picture
        assert len(env.calls()) == paid + 1
    approve(env, lock, "people/nurse/picture")
    got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))
    assert got["people/nurse/mesh"]["outcome"] == "locked" and got["people/nurse"]["outcome"] == "candidate"
    assert len(env.calls()) == paid + 2
    old = read_lock(lock).assets["people/nurse"]["blob"]
    approve(env, lock, "people/nurse")
    assert read_lock(lock).assets["people/nurse"]["blob"] != old


def lose(env, blob):
    """As on another machine, where the remote never got it."""
    held = [f for f in env.home.parent.rglob(blob.removeprefix("sha256:")) if f.is_file()]
    assert len(held) > 1  # the store's and the remote's
    for f in held:
        f.unlink()


def test_what_is_renewed_is_replaced_though_its_file_is_lost(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid, held = len(env.calls()), {k: v["blob"] for k, v in read_lock(lock).assets.items()}
    for blob in held.values():
        lose(env, blob)
    # nothing has changed: what is made for nothing is made again, and what is bought isn't bought again unasked
    got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))
    assert got["people/nurse/picture"].get("code") == "LOCK_BLOB_MISSING", got
    assert got["people/nurse/picture"]["code"] == "LOCK_BLOB_MISSING" and "--regenerate people/nurse/picture" in got["people/nurse/picture"]["message"]
    assert len(env.calls()) == paid and {k: v["blob"] for k, v in read_lock(lock).assets.items()} == held
    m.write_bytes(dump_bytes(manifest(*chain(prompt="an old nurse"))))
    assert outcomes(env.materialize(m, lock))["people/nurse"]["code"] == "LOCK_BLOB_MISSING" and len(env.calls()) == paid
    assert outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))["people/nurse/picture"]["outcome"] == "candidate"
    approve(env, lock, "people/nurse/picture")
    got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))
    assert got["people/nurse/mesh"]["outcome"] == "locked" and got["people/nurse"]["outcome"] == "candidate" and len(env.calls()) == paid + 2
    approve(env, lock, "people/nurse")
    assert read_lock(lock).assets["people/nurse"]["blob"] != held["people/nurse"]


def test_a_lost_file_that_nothing_is_paid_for_is_made_again_by_renewing(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid, was = len(env.calls()), read_lock(lock).assets["people/nurse"]["blob"]
    lose(env, was)
    got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))["people/nurse"]
    assert got["outcome"] in ("candidate", "locked") and BlobStore(env.home / "blobs").has(got["blob"]) and len(env.calls()) == paid


def test_nothing_is_made_of_a_picture_that_another_took_the_place_of(env):
    m, lock = env.checkout("a", manifest(*chain(takes=2)))
    env.materialize(m, lock)
    one, two = candidates(env, "people/nurse/picture")
    approve(env, lock, "people/nurse/picture", one)
    env.materialize(m, lock, extra=("--kind", "mesh"))
    paid = len(env.calls())
    approve(env, lock, "people/nurse/picture", two)
    for extra in ((), ("--kind", "made")):  # its mesh is still the first one's
        got = outcomes(env.materialize(m, lock, extra=extra))["people/nurse"]
        assert got["outcome"] == "waiting" and "--renew people/nurse" in got["message"] and len(env.calls()) == paid
    env.materialize(m, lock, "people/nurse", extra=("--renew",))
    assert len(env.calls()) == paid + 1 and len(candidates(env, "people/nurse")) == 1


def test_what_costs_nothing_says_first_whether_an_input_can_be_used(env):
    picture, mesh, whole = chain()
    head = {"id": "people/nurse/head", "kind": "made", "recipe": {"name": "near", "version": DEFAULT["near"].version, "parameters": {}},
            "inputs": [asset("people/nurse/picture", "picture")], "approve": "on-delivery", **{k: mesh[k] for k in ("for", "asked")}}
    near = {**mesh, "id": "people/nurse/near", "conditioning": [asset("people/nurse/head", "view_front")]}
    whole = {**whole, "recipe": {"name": "person", "version": DEFAULT["person"].version, "parameters": {}}, "form": {**FORM, "card": "person"},
             "inputs": [*whole["inputs"], asset("people/nurse/near", "near")]}
    m, lock = env.checkout("a", manifest(picture, head, near, mesh, whole))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    paid = len(env.calls())
    got = outcomes(env.materialize(m, lock, extra=("--kind", "mesh")))["people/nurse/mesh"]
    assert got["outcome"] == "waiting" and "people/nurse/head" in got["message"] and len(env.calls()) == paid


def test_a_changed_extent_is_stale_whatever_the_words_say_and_made_again_it_buys_nothing(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    m.write_bytes(dump_bytes(manifest(*chain(form={**FORM, "extent": ["0.5", "0.4", "1.8"]}))))
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "stale"
    p = env.cli("accept", "--manifest", m, "--lock-dir", lock, "people/nurse", "--by", "owner")
    assert outcomes(p)["people/nurse"]["outcome"] == "accepted", p.stderr
    entry = read_lock(lock).assets["people/nurse"]
    assert entry["form"]["extent"][2] == "1.7" and entry["accepted"][0]["form"]["extent"][2] == "1.8"  # what it was made of stays
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked"
    assert outcomes(env.materialize(m, lock, "people/nurse", extra=("--regenerate",)))["people/nurse"]["outcome"] == "candidate"
    approve(env, lock, "people/nurse")
    assert read_lock(lock).assets["people/nurse"]["media"]["extent"][2] == "1.8" and len(env.calls()) == paid


def test_a_newer_recipe_changes_nothing_until_it_is_asked_for(env, tmp_path):
    from palladion_materializer.formats.status import binding_status

    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    entry = read_lock(lock).assets["people/nurse"]
    newer = chain()[2]
    newer["recipe"] = {**newer["recipe"], "version": DEFAULT["thing"].version + 1}
    store = BlobStore(env.home / "blobs")
    st = binding_status(newer, entry, store, input_fresh=lambda i, pin: True)
    assert st.status == "LOCKED" and st.newer
    st = binding_status(newer, entry, store, input_fresh=lambda i, pin: False)
    assert st.status == "STALE_CONDITIONING"


def test_a_thing_that_was_made_before_gets_a_picture_of_its_own_by_a_renewal_that_buys_nothing(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid, old = len(env.calls()), read_lock(lock).assets["people/nurse"]["blob"]
    *steps, last = chain()
    last["inputs"] = [*last["inputs"], asset("people/nurse/picture", "picture")]
    entry = json.loads((lock / "assets/people/nurse.json").read_text())
    entry["recipe"]["version"] -= 1  # as an older one made it
    entry["key"] = made_key(entry["recipe"], entry["form"], entry["inputs"])
    (lock / "assets/people/nurse.json").write_bytes(dump_bytes(entry))
    m.write_bytes(dump_bytes(manifest(*steps, last)))
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked"
    assert outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))["people/nurse"]["outcome"] == "candidate"
    assert len(env.calls()) == paid and read_lock(lock).assets["people/nurse"]["blob"] == old
    approve(env, lock, "people/nurse")
    assert [i["role"] for i in read_lock(lock).assets["people/nurse"]["inputs"]] == ["mesh", "picture"]


def longer(**more):
    """The chain, with a step more, whose result the recipe can do without."""
    picked, mesh, last = chain(version=2, **more)
    step = {k: picked[k] for k in ("for", "asked", "tier")}
    unlit = {**image("people/nurse/unlit"), **step, "conditioning": [asset("people/nurse/picture", "base")], "approve": "on-delivery"}
    last["inputs"] = [*last["inputs"], asset("people/nurse/picture", "picture"), asset("people/nurse/unlit", "unlit")]
    return manifest(picked, mesh, unlit, last)


def test_a_thing_that_stands_is_made_again_on_what_is_there_without_the_step_that_its_chain_got_since(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    m.write_bytes(dump_bytes(longer()))
    got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--regenerate",)))["people/nurse"]
    assert got["outcome"] == "candidate" and "without people/nurse/unlit" in got["message"] and "--renew people/nurse" in got["message"], got
    approve(env, lock, "people/nurse")
    assert [i["role"] for i in read_lock(lock).assets["people/nurse"]["inputs"]] == ["mesh", "picture"]
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked" and len(env.calls()) == paid
    m.write_bytes(dump_bytes(longer(form={**FORM, "extent": ["0.5", "0.4", "1.9"]})))  # and it is kept as it is as well
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "stale"
    p = env.cli("accept", "--lock-dir", lock, "--manifest", m, "people/nurse", "--by", "owner")
    assert outcomes(p)["people/nurse"]["outcome"] == "accepted", p.stdout + p.stderr
    outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))
    approve(env, lock, "people/nurse")
    assert [i["role"] for i in read_lock(lock).assets["people/nurse"]["inputs"]] == ["mesh", "picture", "unlit"] and len(env.calls()) == paid + 1


def test_a_thing_that_was_never_made_waits_for_every_step(env):
    m, lock = env.checkout("a", longer())
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock, "people/nurse/mesh")
    got = outcomes(env.materialize(m, lock, "people/nurse", extra=("--regenerate",)))["people/nurse"]
    assert got["outcome"] == "waiting" and "people/nurse/unlit" in got["message"], got


def test_a_step_that_a_chain_got_since_is_all_that_a_renewal_buys(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    was, paid = read_lock(lock).assets, len(env.calls())
    m.write_bytes(dump_bytes(longer()))
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked" and len(env.calls()) == paid
    assert outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))["people/nurse"]["outcome"] == "candidate"
    approve(env, lock, "people/nurse")
    now = read_lock(lock).assets
    assert len(env.calls()) == paid + 1 and [i["role"] for i in now["people/nurse"]["inputs"]] == ["mesh", "picture", "unlit"]
    assert all(now[f"people/nurse/{s}"]["blob"] == was[f"people/nurse/{s}"]["blob"] for s in ("picture", "mesh"))


def test_a_fresh_clone_shows_the_thing_and_can_make_it_again_without_spending(env):
    m, lock = env.checkout("a", manifest(*chain(spec={"several": True})))
    finished(env, m, lock)
    entry = read_lock(lock).assets["people/nurse/mesh"]
    assert entry["media"]["container"] == "files"
    clone = Env(env.root / "clone")
    clone.remote, clone.mock_dir = env.remote, env.mock_dir
    m2, lock2 = clone.checkout("a", manifest(*chain(spec={"several": True})))
    shutil.copytree(lock, lock2)
    paid = len(env.calls())
    assert outcomes(clone.materialize(m2, lock2))["people/nurse"]["outcome"] == "locked"
    p = clone.cli("lock", "verify", "--lock-dir", lock2)
    assert p.returncode == 0, p.stdout
    store = BlobStore(clone.home / "blobs")
    assert {r["path"] for r in read_files(entry["blob"], store)["files"]} == {"mock.glb", "maps/colour.png"}
    p = clone.cli("closure", "export", "--lock-dir", lock2, clone.root / "out")
    assert all(r["blob"] in p.stdout for r in read_files(entry["blob"], store)["files"])
    got = outcomes(clone.materialize(m2, lock2, "people/nurse", extra=("--regenerate",)))
    assert got["people/nurse"]["outcome"] == "candidate" and len(env.calls()) == paid
    assert env.cli("lock", "push", "--lock-dir", lock).returncode == 0


# --- killed at any point --------------------------------------------------------------------


@pytest.mark.parametrize("point", ["RESERVED:after-commit", "recipe:before-run", "recipe:after-run", "journal:after-write", "fetch:after-put",
                                   "FETCHED:after-commit", "push:after", "receipt:after", "DELIVERED:after-commit"])
def test_a_recipe_that_was_killed_is_made_once_more_and_once(env, point):
    m, lock = env.checkout("a", manifest(*chain()))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock, "people/nurse/mesh")
    paid = len(env.calls())
    assert env.materialize(m, lock, faults=f"{point}=kill").returncode == -9
    for _ in range(2):
        env.materialize(m, lock)
    assert len(candidates(env, "people/nurse")) == 1 and len(env.calls()) == paid
    approve(env, lock, "people/nurse")
    assert read_lock(lock).assets["people/nurse"]["provenance"]["cost"] == {"amount": "0", "unit": "USD"}
    left = env.home / "recipes"
    assert not left.exists() or list(left.iterdir()) == []


@pytest.mark.parametrize("kind", ["mesh", "skeleton", "texture"])
@pytest.mark.parametrize("point", ["mock:accepted", "SUBMITTED:after-commit", "FETCHED:after-commit", "receipt:after"])
def test_a_bought_solid_whose_buyer_was_killed_is_bought_once(env, kind, point):
    store = BlobStore(env.home / "blobs")
    base = store.put_bytes(boxes_glb([Box("body", (0, 0, 0), (1, 1, 1))]))
    cond = [] if kind == "mesh" else [{"role": "mesh", "source": {"kind": "blob", "blob": base}}]
    r = solid("things/pot", kind, cond, spec={"prompt": "a pot"} if kind != "skeleton" else {})
    m, lock = env.checkout("a", manifest(r))
    assert env.materialize(m, lock, faults=f"{point}=kill").returncode == -9
    env.materialize(m, lock)
    assert len(env.calls()) == 1 and len(candidates(env, "things/pot")) == 1
    if cond:
        assert env.calls()[0]["sent"] == [base]  # as it was, never written anew
    approve(env, lock, "things/pot")
    assert read_lock(lock).assets["things/pot"]["media"]["parts"][0]["closed"] is True


def test_a_solid_at_the_final_tier_needs_a_go_ahead_and_a_recipe_needs_none(env):
    m, lock = env.checkout("a", manifest(solid("things/pot", tier="final", spec={"prompt": "a pot"})))
    assert outcomes(env.materialize(m, lock))["things/pot"]["code"] == "GO_AHEAD_REQUIRED" and env.calls() == []
    assert env.cli("go-ahead", "--manifest", m, "--lock-dir", lock, "things/pot", "--by", "owner").returncode == 0
    assert outcomes(env.materialize(m, lock))["things/pot"]["outcome"] == "candidate"


def test_a_recipe_that_cannot_says_why_and_leaves_no_candidate(env):
    for change, why in (({"limits": {"triangles": 4, "picture": 2048}}, "the limit is 4"),
                        ({"parts": [{"name": "lid"}, {"name": "pot"}]}, "no part named 'lid', 'pot'")):
        m, lock = env.checkout("a", manifest(*chain(form={**FORM, **change})))
        env.materialize(m, lock)
        if candidates(env, "people/nurse/picture"):
            approve(env, lock, "people/nurse/picture")
        got = outcomes(env.materialize(m, lock))["people/nurse"]
        assert got["outcome"] == "failed" and why in got["message"], got
    assert candidates(env, "people/nurse") == []


# --- the project's assets ---------------------------------------------------------------------


def project(env, name="a", doc=None):
    m, lock = env.checkout(name, doc)
    d = m.parent
    (d / "palladion.json").write_text(f'{{"format": "palladion.project/1", "project": "{PROJECT}", "assets": "cast.py"}}\n')
    return m, lock, d / "cast.lock"


def test_a_scene_and_the_project_never_share_an_id(env):
    m, lock, cast = project(env, doc=manifest(image("people/nurse")))
    own = m.with_name("cast.json")
    own.write_bytes(dump_bytes(manifest(image("people/nurse"), scene="cast")))
    env.materialize(own, cast)
    approve(env, cast, "people/nurse")
    p = env.materialize(m, lock)
    assert p.returncode == 1 and "ASSET_SCOPE_CONFLICT" in p.stderr and len(env.calls()) == 1


def test_a_scene_takes_the_projects_asset_as_an_input_but_not_a_step_nobody_approved(env):
    m, lock, cast = project(env)
    own = m.with_name("cast.json")
    own.write_bytes(dump_bytes(manifest(*chain(), scene="cast")))
    env.materialize(own, cast)
    approve(env, cast, "people/nurse/picture")
    env.materialize(own, cast)
    for rid, outcome in (("people/nurse/picture", "candidate"), ("people/nurse/mesh", "waiting")):
        role = "view_front" if rid.endswith("picture") else "mesh"
        kind = "mesh" if role == "view_front" else "skeleton"
        m.write_bytes(dump_bytes(manifest(solid("own/" + kind, kind, [asset(rid, role, scope="project")]))))
        assert outcomes(env.materialize(m, lock))["own/" + kind]["outcome"] == outcome


def test_a_run_makes_the_projects_picture_that_a_scene_shows_nothing_of_and_draws_from(env):
    m, lock, cast = project(env)
    doc = manifest(*chain(), scene="cast") | {"declared": {"script": words("cast.py"), "by": "riemann"}}
    mine = manifest(image("own/coat", conditioning=[asset("people/nurse/picture", "reference", scope="project")]))
    _run(env, m, lock, doc, mine)
    approve(env, cast, "people/nurse/picture")
    _run(env, m, lock, doc, mine)
    assert candidates(env, "own/coat") and [r["asset"] for r in env.rows()] == ["people/nurse/picture", "own/coat"]


def test_the_projects_assets_take_no_frame_of_a_scene(env):
    m, lock, cast = project(env)
    own = m.with_name("cast.json")
    own.write_bytes(dump_bytes(manifest(image(conditioning=[{"role": "reference", "source": {"kind": "render", "frame": {}}}]), scene="cast")))
    p = env.materialize(own, cast)
    assert p.returncode == 2 and "frame of a scene" in p.stderr and env.calls() == []


def _run(env, m, lock, cast_doc, scene_doc):
    from palladion_materializer.adapters.mock import MockAdapter
    from palladion_materializer.adapters.recipes import Recipes
    from palladion_materializer.blobstore.remote import DirectoryRemote
    from palladion_materializer.core import Materializer
    from palladion_materializer.engine import Build
    from palladion_materializer.orchestrate import run

    class Builder:
        def build(self):
            bound = LockDirectory(m.parent / "cast.lock")
            need = [r["id"] for r in (cast_doc or {"requests": []})["requests"] if r["kind"] == "speech" and r["id"] in scene_doc["uses"]
                    and not (bound.header_path.is_file() and bound.read_asset(r["id"]))]
            package = env.root / "s.pldn"
            package.write_bytes(b"")
            return Build(4 if need else 0, scene_doc, {"unbound": need}, None if need else package, project_manifest=cast_doc)

    store = BlobStore(env.home / "blobs")
    with Materializer(home=env.home, store=store, remote=DirectoryRemote(env.remote_dir),
                      adapters=[MockAdapter(store, env.mock_dir), Recipes(store, env.home)]) as it:
        return run(Builder(), it, lock)


def test_a_run_makes_the_projects_assets_that_the_scene_uses_and_no_others(env, monkeypatch):
    m, lock, cast = project(env)
    declared = {"script": words("cast.py"), "by": "riemann"}
    cast_doc = manifest(speech("voices/hello"), speech("voices/unused"), image("things/lamp"), image("things/unused"), scene="cast") | {"declared": declared}
    scene_doc = manifest(image("gen/sky")) | {"uses": ["voices/hello", "things/lamp"]}
    log = _run(env, m, lock, cast_doc, scene_doc)
    assert log.ok, log.lines()
    assert {(r["scene"], r["asset"]) for r in env.rows()} == {("cast", "voices/hello"), ("cast", "things/lamp"), ("riemann", "gen/sky")}
    assert read_lock(cast).assets.keys() == {"voices/hello"}
    # another scene that uses the same finds it bound, and buys nothing
    paid = len(env.calls())
    log = _run(env, m, m.parent / "second.lock", cast_doc | {"declared": {**declared, "by": "second"}},
               manifest(scene="second") | {"uses": ["voices/hello"]})
    assert log.ok and len(env.calls()) == paid
    # one that is told something else by the same script is refused, and both are named
    other = manifest(speech("voices/hello", text="Hello, second."), scene="cast") | {"declared": {**declared, "by": "third"}}
    log = _run(env, m, m.parent / "third.lock", other, manifest(scene="third") | {"uses": ["voices/hello"]})
    assert log.code == "PROJECT_MISMATCH" and "third" in log.stopped and "riemann" in log.stopped and len(env.calls()) == paid
    # and a clash of ids is found before either is bought
    log = _run(env, m, lock, cast_doc, manifest(image("things/unused")) | {"uses": ["things/lamp"]})
    assert log.code == "ASSET_SCOPE_CONFLICT" and len(env.calls()) == paid


def test_what_the_two_scopes_hold_is_compared_before_either_buys(env):
    """An id that only the project's lock still has; a script that asks for more takes of another scene; one that says nothing of itself."""
    m, lock, cast = project(env)
    declared = {"script": words("cast.py"), "by": "riemann"}
    old = manifest(image("gen/sky"), scene="cast") | {"declared": declared}
    assert _run(env, m, lock, old, manifest() | {"uses": ["gen/sky"]}).ok
    approve(env, cast, "gen/sky")
    paid = len(env.calls())
    new = manifest(image("things/lamp"), scene="cast") | {"declared": {"script": words("newer"), "by": "riemann"}}
    log = _run(env, m, lock, new, manifest(image("gen/sky")) | {"uses": ["things/lamp"]})
    assert log.code == "ASSET_SCOPE_CONFLICT" and len(env.calls()) == paid
    more = manifest({**image("gen/sky"), "takes": 4}, scene="cast") | {"declared": {**declared, "by": "second"}}
    log = _run(env, m, m.parent / "second.lock", more, manifest(scene="second") | {"uses": ["gen/sky"]})
    assert log.code == "PROJECT_MISMATCH" and len(env.calls()) == paid
    del more["declared"]
    log = _run(env, m, m.parent / "second.lock", more, manifest(scene="second") | {"uses": ["gen/sky"]})
    assert log.code == "PROJECT_MISMATCH" and len(env.calls()) == paid


def test_a_scene_with_nothing_of_its_own_still_keeps_the_projects_assets(env):
    m, lock, cast = project(env)
    doc = manifest(speech("voices/hello"), scene="cast") | {"declared": {"script": words("cast.py"), "by": "riemann"}}
    assert _run(env, m, lock, doc, manifest() | {"uses": ["voices/hello"]}).ok
    shutil.rmtree(lock)
    env.remote_dir = env.root / "empty"
    assert _run(env, m, lock, doc, manifest() | {"uses": ["voices/hello"]}).ok
    blob = read_lock(cast).assets["voices/hello"]["blob"]
    assert (env.remote_dir / "sha256" / blob[7:]).is_file()
    log = _run(env, m, lock, None, manifest() | {"uses": ["voices/hello"]})
    assert log.code == "PROJECT_MISMATCH" and "voices/hello" in log.stopped


def test_a_scene_may_use_the_projects_chosen_picture_alone(env):
    m, lock, cast = project(env)
    doc = manifest(*chain(), scene="cast") | {"declared": {"script": words("cast.py"), "by": "riemann"}}
    assert _run(env, m, lock, doc, manifest() | {"uses": ["people/nurse/picture"]}).ok
    assert [r["asset"] for r in env.rows()] == ["people/nurse/picture"]
    log = _run(env, m, lock, doc, manifest() | {"uses": ["people/nurse/mesh"]})
    assert log.code == "PROJECT_MISMATCH" and "nobody approves" in log.stopped


def test_a_newer_chain_words_the_same_script_otherwise_and_is_no_mismatch(env):
    m, lock, cast = project(env)
    said = {"declared": {"script": words("cast.py"), "by": "riemann"}}
    uses = manifest() | {"uses": ["people/nurse/picture"]}
    assert _run(env, m, lock, manifest(*chain(), scene="cast") | said, uses).ok
    log = _run(env, m, lock, manifest(*chain(prompt="a nurse, the light even", said="a nurse", version=2), scene="cast") | said, uses)
    assert log.code is None, log.stopped


def test_a_person_in_another_coat_is_drawn_from_the_picture_of_one_whom_no_scene_shows(env):
    m, lock, cast = project(env)
    coat = json.loads(json.dumps(chain("in a winter coat")).replace("people/nurse", "people/winter"))
    coat[0]["conditioning"] = [asset("people/nurse/picture", "reference")]
    doc = manifest(*chain(), *coat, scene="cast") | {"declared": {"script": words("cast.py"), "by": "riemann"}}
    uses = manifest() | {"uses": ["people/winter"]}
    for rid in ("people/nurse/picture", "people/winter/picture", "people/winter"):
        log = _run(env, m, lock, doc, uses)
        assert candidates(env, rid), log.lines()
        approve(env, cast, rid)
    assert _run(env, m, lock, doc, uses).ok
    bought = {r["asset"] for r in env.rows()}
    assert bought == {"people/nurse/picture", "people/winter/picture", "people/winter/mesh", "people/winter"}
    # what stands asks for no picture any more, though its own came from one
    paid = len(env.calls())
    for step in ("nurse", "winter"):
        (cast / "assets/people" / step / "picture.json").unlink()
    assert _run(env, m, lock, doc, uses).ok and len(env.calls()) == paid
    assert "people/nurse/picture" not in read_lock(cast).assets


def test_the_projects_lock_must_be_the_projects(env):
    m, lock, cast = project(env, doc=manifest(image()))
    LockDirectory.create(cast, "another", "cast")
    p = env.materialize(m, lock)
    assert "PROJECT_MISMATCH" in p.stderr and env.calls() == []


def test_no_flag_gets_a_step_bought_for_a_thing_that_stands(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    new = chain()
    extra = {**solid("people/nurse/colour", "texture", [asset("people/nurse/mesh", "mesh")], spec={"prompt": "warm"}),
             "for": "people/nurse", "approve": "on-delivery", "asked": new[0]["asked"]}
    new[2]["inputs"] = [asset("people/nurse/colour", "mesh")]
    m.write_bytes(dump_bytes(manifest(*new[:2], extra, new[2])))
    assert outcomes(env.materialize(m, lock, extra=("--kind", "texture"))) == {}
    assert env.materialize(m, lock, "people/nurse", extra=("--renew", "--kind", "texture")).returncode == 2
    plan = {i["id"]: i for i in json.loads(env.cli("plan", "--manifest", m, "--lock-dir", lock).stdout)}
    assert plan["people/nurse/colour"]["would"] == "nothing" and len(env.calls()) == paid
    # said to be more than the author's same words: a renewal buys it
    assert outcomes(env.materialize(m, lock, "people/nurse", extra=("--renew",)))["people/nurse/colour"]["outcome"] == "locked"
    assert len(env.calls()) == paid + 1


def test_a_plan_counts_every_take(env):
    m, lock = env.checkout("a", manifest(*chain(takes=4)))
    first = json.loads(env.cli("plan", "--manifest", m, "--lock-dir", lock).stdout)[0]
    assert first["calls"] == 4 and first["estimate"] == {"amount": "0.04", "unit": "USD"}


def test_a_step_that_becomes_an_asset_of_its_own_needs_a_name(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    alone = chain()[1]
    for k in ("for", "approve"):
        del alone[k]
    m.write_bytes(dump_bytes(manifest(image("people/nurse/picture", prompt="a nurse"), alone)))
    blob = read_lock(lock).assets["people/nurse/mesh"]["blob"]
    got = outcomes(env.materialize(m, lock))["people/nurse/mesh"]
    assert got["outcome"] == "candidate" and "by name" in got["message"]
    for _ in range(2):
        assert outcomes(env.cli("approve", "--lock-dir", lock, "people/nurse/mesh", blob, "--by", "owner"))["people/nurse/mesh"]["outcome"] == "locked"
    assert read_lock(lock).assets["people/nurse/mesh"]["approval"]["by"] == "owner"
    assert outcomes(env.materialize(m, lock))["people/nurse/mesh"]["outcome"] == "locked" and len(env.calls()) == paid


def test_a_fresh_clone_is_asked_for_a_name_and_buys_no_step_again(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    alone = chain()[1]
    for k in ("for", "approve"):
        del alone[k]
    clone = Env(env.root / "clone")
    clone.remote, clone.mock_dir = env.remote, env.mock_dir
    m2, lock2 = clone.checkout("a", manifest(image("people/nurse/picture", prompt="a nurse"), alone))
    shutil.copytree(lock, lock2)
    paid = len(env.calls())
    got = outcomes(clone.materialize(m2, lock2))["people/nurse/mesh"]
    assert got["outcome"] == "candidate" and len(env.calls()) == paid
    p = clone.cli("approve", "--lock-dir", lock2, "people/nurse/mesh", got["blob"], "--by", "owner")
    assert outcomes(p)["people/nurse/mesh"]["outcome"] == "locked"


def test_a_thing_made_elsewhere_whose_files_cannot_be_had_opens_no_step(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid, blob = len(env.calls()), read_lock(lock).assets["people/nurse"]["blob"]
    for at in (env.home / "blobs/sha256" / blob[7:9] / blob[7:], env.remote_dir / "sha256" / blob[7:]):
        at.unlink()
    m2, lock2 = env.checkout("b", manifest(*chain(prompt="a nurse, evenly lit", said="a nurse", version=2)))
    got = outcomes(env.materialize(m2, lock2))
    assert list(got) == ["people/nurse"] and got["people/nurse"]["code"] == "LOCK_BLOB_MISSING" and len(env.calls()) == paid


def test_other_words_for_the_same_request_change_nothing(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    m.write_bytes(dump_bytes(manifest(*chain(said="a nurse, as I said"))))
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked"


def test_other_words_in_another_checkout_get_another_thing(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    paid = len(env.calls())
    m2, lock2 = env.checkout("b", manifest(*chain(prompt="an old nurse")))
    got = outcomes(env.materialize(m2, lock2))
    assert got["people/nurse/picture"]["outcome"] == "candidate" and got["people/nurse"]["outcome"] == "waiting"
    assert len(env.calls()) == paid + 1


def test_a_made_step_that_becomes_a_thing_needs_a_name_before_its_new_steps_are_bought(env):
    asked = {"way": "person", "version": 1, "words": words("a nurse")}
    step = {"for": "people/crowd", "asked": asked}
    first = [{**r, **step} for r in chain()]
    first[2]["approve"] = "on-delivery"
    m, lock = env.checkout("a", manifest(*first, thing("people/crowd", "people/nurse", asked=asked)))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock)
    assert read_lock(lock).assets["people/nurse"]["approval"]["by"] == "policy:on-delivery"
    paid = len(env.calls())
    more = {**image("people/nurse/more", prompt="its back"), "for": "people/nurse", "asked": asked}
    second = chain()
    second[1]["conditioning"].append(asset("people/nurse/more", "view_back"))
    m.write_bytes(dump_bytes(manifest(*second, more)))
    got = outcomes(env.materialize(m, lock))
    assert got["people/nurse"]["outcome"] == "candidate" and "by name" in got["people/nurse"]["message"]
    assert len(env.calls()) == paid


def test_a_frame_where_a_file_was_is_another_input(tmp_path):
    from palladion_materializer.conditioning import Conditioner

    c = Conditioner.__new__(Conditioner)  # nothing of it is asked: there is no size to draw the frame at
    request = {"kind": "mesh", "conditioning": [{"role": "view_front", "source": {"kind": "render", "frame": {"marker": "m"}}}]}
    assert not c.input_fresh(request, LockDirectory(tmp_path))(0, {"role": "view_front", "kind": "asset", "key": "k", "blob": "k"})


def test_an_input_of_another_source_is_compared_all_the_same(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    new = chain()
    new[2]["inputs"][0]["source"] = {"kind": "blob", "blob": BlobStore(env.home / "blobs").put_bytes(boxes_glb([Box("n", (0, 0, 0), (1, 1, 2))]))}
    del new[0]["for"], new[1]["for"], new[1]["approve"]
    m.write_bytes(dump_bytes(manifest(*new)))
    assert outcomes(env.materialize(m, lock, "people/nurse"))["people/nurse"]["outcome"] == "stale"


def test_a_blocked_step_is_approved_by_whoever_approves_it(env):
    m, lock = env.checkout("a", manifest(*chain()))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    assert env.materialize(m, lock, "people/nurse/mesh", faults="approval:after-commit=kill").returncode == -9
    shutil.move(lock, env.root / "aside")
    env.cli("reconcile")
    shutil.move(env.root / "aside", lock)
    approve(env, lock, "people/nurse/mesh")
    assert read_lock(lock).assets["people/nurse/mesh"]["approval"]["by"] == "owner"


@pytest.mark.parametrize("into", ["a", "b"])
def test_an_approval_that_meets_the_policys_own_write_loses_neither(env, monkeypatch, into):
    """The policy's write goes through between the moment a person's approval found the candidate and the moment it takes it."""
    from palladion_materializer.adapters.mock import MockAdapter
    from palladion_materializer.adapters.recipes import Recipes
    from palladion_materializer.blobstore.remote import DirectoryRemote
    from palladion_materializer.core import Materializer

    m, lock = env.checkout("a", manifest(*chain()))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    theirs = lock
    if into == "b":
        _, theirs = env.checkout("b", manifest(*chain()))
        shutil.copytree(lock, theirs)
    go = env.root / "go"
    policy = env.spawn("materialize", "--manifest", m, "--lock-dir", lock, "people/nurse/mesh", faults=f"DELIVERED:after-commit=wait:{go}")
    until = time.monotonic() + 60
    while not go.with_name("go.reached").exists():
        assert policy.poll() is None and time.monotonic() < until
        time.sleep(0.01)
    paid = len(env.calls())
    row = next(r for r in env.rows() if r["asset"] == "people/nurse/mesh")
    assert row["state"] == "DELIVERED" and row["approval"] is None
    store = BlobStore(env.home / "blobs")
    with Materializer(home=env.home, store=store, remote=DirectoryRemote(env.remote_dir),
                      adapters=[MockAdapter(store, env.mock_dir), Recipes(store, env.home)]) as it:
        real = it.ledger.claim

        def claim(attempt, complete):
            go.touch()
            out, err = policy.communicate(timeout=60)
            assert policy.returncode == 0, out + err
            return real(attempt, complete)

        monkeypatch.setattr(it, "walk", lambda *_: None)  # it found nothing to do, before
        monkeypatch.setattr(it.ledger, "claim", claim)
        o = it.approve("people/nurse/mesh", row["blob"], "owner", theirs)
    assert o.outcome == "locked", o
    now = next(r for r in env.rows() if r["asset"] == "people/nurse/mesh")
    assert now["state"] == "LOCKED" and json.loads(now["approval"])["by"] == "policy:on-delivery"  # what others adopt is whole
    assert read_lock(theirs).assets["people/nurse/mesh"]["approval"]["by"] == "owner"
    m3, third = env.checkout("c", manifest(*chain()))
    assert outcomes(env.materialize(m3, third, "people/nurse/picture", "people/nurse/mesh"))["people/nurse/mesh"]["outcome"] == "adopted"
    assert len(env.calls()) == paid


def test_approving_a_thing_twice_is_no_error(env):
    m, lock = env.checkout("a", manifest(*chain()))
    finished(env, m, lock)
    p = env.cli("approve", "--lock-dir", lock, "people/nurse", read_lock(lock).assets["people/nurse"]["blob"], "--by", "owner")
    assert outcomes(p)["people/nurse"]["outcome"] == "locked", p.stderr


def test_the_files_of_an_input_that_was_replaced_since_still_reach_an_empty_remote(env):
    m, lock = env.checkout("a", manifest(*chain(spec={"several": True})))
    finished(env, m, lock)
    old = read_lock(lock).assets["people/nurse"]["inputs"][0]
    assert old["container"] == "files"
    env.materialize(m, lock, "people/nurse/mesh", extra=("--regenerate",))
    assert read_lock(lock).assets["people/nurse/mesh"]["blob"] != old["blob"]
    p = env.cli("lock", "push", "--lock-dir", lock, remote=f"file://{env.root / 'empty'}")
    assert p.returncode == 0, p.stderr
    for r in read_files(old["blob"], BlobStore(env.home / "blobs"))["files"]:
        assert (env.root / "empty/sha256" / r["blob"][7:]).is_file()


# --- the formats -------------------------------------------------------------------------------


@pytest.mark.parametrize("edit, why", [
    (lambda r: r[1].pop("for"), "only a step of a thing"),
    (lambda r: r[2].update({"approve": "on-delivery"}), "only a step of a thing"),
    (lambda r: r[1].update({"for": "people/nurse/picture"}), "is no made request"),
    (lambda r: r[1].update(takes=2), "several takes"),
    (lambda r: r[2]["inputs"].clear(), "takes 1 mesh, got 0"),
    (lambda r: r[0].update(tier="final", takes=4), "3 attempts at most"),
    (lambda r: r[2].update(form={**FORM, "parts": [{"name": "lid", "moves": False}]}), "true, or left out"),
    (lambda r: r[2]["inputs"][0]["source"].update(id="people/nurse/picture"), "needs a mesh"),
    (lambda r: r[2]["recipe"].update(version=9), "is at version {} here".format(DEFAULT["thing"].version)),
    (lambda r: r[2]["recipe"].update(name="magic"), "no recipe 'magic'"),
    (lambda r: r[2]["recipe"]["parameters"].update(turned="90.0"), "shortest form"),
    (lambda r: r[2].pop("form"), "needs what the thing is fitted to"),
    (lambda r: r[2].update(form={**FORM, "extent": ["0.50", "0.4", "1.7"]}), "shortest form"),
    (lambda r: r[2].update(form={**FORM, "extent": ["0.5", "0", "1.7"]}), "not above 0"),
    (lambda r: r[2].update(form={**FORM, "origin": "part:foot"}), "part:<one of its parts>"),
    (lambda r: r[2].update(form={**FORM, "parts": [{"name": "a/b"}]}), "a part's name"),
    (lambda r: r[1].update(conditioning=[]), "from words or an input"),
])
def test_a_chain_that_cannot_be_is_refused_before_anything_is_spent(edit, why):
    doc = manifest(*json.loads(json.dumps(chain())))
    edit(doc["requests"])
    from palladion_materializer.adapters.mock import MODELS
    with pytest.raises(MaterializerError, match="(?s)") as e:
        validate_manifest(doc, {k: m.capabilities for k, m in MODELS.items()})
    assert why in str(e.value)


def test_a_list_of_files_is_canonical_and_says_the_same_place_once(tmp_path):
    store = BlobStore(tmp_path)
    a, b = store.put_bytes(b"glb"), store.put_bytes(b"png")
    rows = [{"path": "m.glb", "role": "model", "media_type": "model/gltf-binary", "blob": a, "size": 3},
            {"path": "maps/c.png", "role": "coat", "media_type": "image/png", "blob": b, "size": 3}]
    data = dump_files(rows, "m.glb")
    assert data == dump_files(rows[::-1], "m.glb")
    blob = store.put_bytes(data)
    main = lay_out(blob, store, tmp_path / "laid")
    assert main.read_bytes() == b"glb" and (main.parent / "maps/c.png").read_bytes() == b"png"
    for path in ("../m.glb", "/m.glb", "a//b", "a/./b", "M.glb", "maps", "a\\b", "a ", "é"):
        with pytest.raises(MaterializerError):
            dump_files([rows[0], {**rows[1], "path": path}, {**rows[1], "path": "maps/c.png"}], "m.glb")
    with pytest.raises(MaterializerError):
        validate_files({**json.loads(data), "main": "x.glb"})


def test_schemas_take_what_the_library_writes(env):
    from test_schemas import validator

    m, lock = env.checkout("a", manifest(*chain(spec={"several": True})))
    finished(env, m, lock)
    validator("requests").validate(json.loads(m.read_text()))
    for p in (lock / "assets").rglob("*.json"):
        entry = json.loads(p.read_text())
        validator("asset").validate(entry)
        for bad in ({"blob": "x"}, {"more": 1}, *([{"media": {}}] if entry["kind"] != "image" else [])):
            assert not validator("asset").is_valid({**entry, **bad})
    blob = read_lock(lock).assets["people/nurse/mesh"]["blob"]
    validator("files").validate(read_files(blob, BlobStore(env.home / "blobs")))


# --- stand-ins, measuring, fitting ----------------------------------------------------------------


def test_a_stand_in_has_the_room_and_the_parts_that_were_stated(tmp_path):
    form = {**FORM, "origin": "top", "parts": [{"name": "shade", "box": [["-0.1", "-0.1", "-0.3"], ["0.1", "0.1", "0"]]}, {"name": "foot"}, {"name": "rod"}]}
    data = standin(form)
    assert data == standin(form)
    (tmp_path / "s.glb").write_bytes(data)
    media = measure(tmp_path / "s.glb")
    assert media["extent"] == form["extent"] and media["unread"] is None
    assert [(p["name"], p["closed"]) for p in media["parts"]] == [("shade", True), ("foot", True), ("rod", True)]
    low, high = Glb.read(tmp_path / "s.glb").box()
    assert high[1] == 0 and abs(low[1] + 1.7) < 1e-6


@pytest.mark.parametrize("origin", ["ground", "middle", "top"])
@pytest.mark.parametrize("turned", ["0", "90"])
def test_a_thing_takes_its_stand_ins_place(tmp_path, origin, turned):
    from palladion_materializer import recipes

    form = {**FORM, "origin": origin}
    (tmp_path / "in.glb").write_bytes(boxes_glb([Box("mesh", (3, 5, 7), (5, 6, 11), (1, 0, 0))]))
    (tmp_path / "job.json").write_text(json.dumps({"recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": {"turned": turned}},
                                                   "form": form, "inputs": [["mesh", "in.glb"]]}))
    done = recipes.run(tmp_path)
    assert done["ok"], done
    across, away = (.425, .85) if turned == "90" else (.85, .425)  # evenly scaled: 4 high becomes 1.7
    assert [float(v) for v in done["media"]["extent"]] == pytest.approx([across, away, 1.7], abs=1e-4)
    (tmp_path / "s.glb").write_bytes(standin(form))
    got, want = Glb.read(tmp_path / "out/thing.glb").box(), Glb.read(tmp_path / "s.glb").box()
    assert [got[0][1], got[1][1]] == pytest.approx([want[0][1], want[1][1]], abs=1e-6)
    assert [(got[0][a] + got[1][a]) / 2 for a in (0, 2)] == pytest.approx([0, 0], abs=1e-6)


def test_what_cannot_be_read_is_said_and_nothing_raises(tmp_path):
    whole = boxes_glb([Box("a", (0, 0, 0), (1, 1, 1))])
    for data in (b"", b"PK\3\4", whole[:200], whole[:60] + b"\xff" * 40 + whole[100:], b"glTF" + b"\2\0\0\0" + b"\xff" * 40):
        (tmp_path / "x.glb").write_bytes(data)
        assert measure(tmp_path / "x.glb")["unread"], data[:20]


def test_what_is_measured_is_what_is_drawn(tmp_path):
    """A strip and a fan count as their triangles; a mesh on a skeleton stands where its bones are; a small file that draws a
    mesh a million times, or a point that is nowhere, is said not to be read."""
    import numpy as np

    g = Glb.read(_box(tmp_path))
    whole = g.doc["meshes"][0]["primitives"][0]
    for mode, most in ((5, 34), (6, 34)):
        whole["mode"] = mode
        (tmp_path / "m.glb").write_bytes(g.bytes())
        assert measure(tmp_path / "m.glb")["triangles"] == most
    whole["mode"] = 4
    n = whole["attributes"]["POSITION"]
    joints, weights = np.zeros((24, 4), "u1"), np.tile(np.float32([1, 0, 0, 0]), (24, 1))
    for name, a, kind in (("JOINTS_0", joints, 5121), ("WEIGHTS_0", weights, 5126)):
        g.doc["bufferViews"].append({"buffer": 0, "byteOffset": len(g.data), "byteLength": a.nbytes})
        g.data += a.tobytes()
        g.doc["accessors"].append({"bufferView": len(g.doc["bufferViews"]) - 1, "componentType": kind, "count": 24, "type": "VEC4"})
        whole["attributes"][name] = len(g.doc["accessors"]) - 1
    g.doc["nodes"] += [{"name": "bone"}, {"name": "root", "children": [0, 1], "scale": [2, 2, 2]}]
    g.doc["nodes"][0]["skin"], g.doc["skins"], g.doc["scenes"][0]["nodes"] = 0, [{"joints": [1]}], [2]
    (tmp_path / "m.glb").write_bytes(g.bytes())
    got = measure(tmp_path / "m.glb")
    assert got["extent"] == ["2", "2", "2"] and got["joints"] == 1, got
    g = Glb.read(_box(tmp_path))
    for n_nodes, count in ((200_000, 24), (1000, 1 << 15)):  # too many places, and too many points in them
        g.doc["nodes"] = [{"mesh": 0}] * n_nodes
        g.doc["scenes"][0]["nodes"] = list(range(n_nodes))
        g.doc["accessors"][n]["count"] = count
        (tmp_path / "m.glb").write_bytes(g.bytes())
        assert "too many" in measure(tmp_path / "m.glb")["unread"]
    g = Glb.read(_box(tmp_path))
    at = g.doc["bufferViews"][g.doc["accessors"][n]["bufferView"]]["byteOffset"]
    g.data = g.data[:at] + np.float32([np.nan]).tobytes() + g.data[at + 4:]
    (tmp_path / "m.glb").write_bytes(g.bytes())
    got = measure(tmp_path / "m.glb")
    assert "nowhere" in got["unread"] and got["extent"] is None and got["parts"] == []


def _box(folder):
    (folder / "box.glb").write_bytes(boxes_glb([Box("a", (0, 0, 0), (1, 1, 1))]))
    return folder / "box.glb"


def test_a_stand_in_hangs_from_its_socket_and_shows_its_room(tmp_path):
    form = {**FORM, "origin": "part:hook", "parts": [{"name": "hook", "box": [["0", "0", "1.7"], ["0", "0", "1.7"]]}]}
    (tmp_path / "s.glb").write_bytes(standin(form))
    g = Glb.read(tmp_path / "s.glb")
    low, high = g.box()
    assert abs(low[1] + 1.7) < 1e-6 and abs(high[1]) < 1e-6
    assert {n["name"]: tuple(m[:3, 3]) for _, n, m in g.nodes()}["hook"] == (0, 0, 0)
    assert measure(tmp_path / "s.glb")["extent"] == form["extent"]


@pytest.mark.parametrize("already", [1, 3])
def test_a_new_chain_finishes_a_pending_page_without_buying_the_same_pictures_again(env, already):
    rid = "people/nurse/picture"
    m, lock = env.checkout("a", manifest(*chain(takes=already)))
    env.materialize(m, lock)
    first = candidates(env, rid)
    m.write_bytes(dump_bytes(manifest(*chain(prompt="a nurse, legs apart", takes=3, said="a nurse", version=2))))
    env.materialize(m, lock)
    assert len(candidates(env, rid)) == len(env.calls()) == 3
    approve(env, lock, rid, first[0])
    assert outcomes(env.materialize(m, lock))[rid]["outcome"] == "locked"
    assert len(env.calls()) == 4  # the mesh, no more pictures
    env.materialize(m, lock, rid, extra=("--regenerate",))
    assert len(env.calls()) == 5


def test_a_rewording_does_not_reuse_pictures_of_a_different_reference(env):
    def draw(prompt, version):
        requests = chain(prompt=prompt, said="a nurse", version=version)
        requests[0]["conditioning"] = [asset("reference", "reference")]
        return manifest(image("reference"), *requests)
    m, lock = env.checkout("a", draw("a nurse", 1))
    env.materialize(m, lock)
    approve(env, lock, "reference")
    env.materialize(m, lock)
    env.materialize(m, lock, "reference", extra=("--regenerate",))
    approve(env, lock, "reference")
    m.write_bytes(dump_bytes(draw("a nurse, legs apart", 2)))
    env.materialize(m, lock)
    assert len(candidates(env, "people/nurse/picture")) == 2
