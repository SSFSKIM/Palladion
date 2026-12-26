"""Assets in 3D: bought and made entries, a chain from pictures to a thing, lists of files, the project's assets."""

from __future__ import annotations

import json
import shutil

import pytest
from helpers import PROJECT, Env, image, manifest, outcomes, speech, tree

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.codes import MaterializerError
from palladion_materializer.formats import (
    LockDirectory, dump_bytes, dump_files, lay_out, made_key, read_files, read_lock, validate_files, validate_manifest,
)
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
    return {"id": rid, "kind": "made", "recipe": {"name": "thing", "version": 1, "parameters": {}}, "form": form,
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
    assert entry["media"]["extent"][2] == "1.7" and entry["media"]["parts"][0]["name"] == "nurse"
    before = tree(lock)
    assert outcomes(env.materialize(m, lock))["people/nurse"]["outcome"] == "locked"
    assert tree(lock) == before and len(env.calls()) == 4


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
    newer["recipe"] = {**newer["recipe"], "version": 2}
    store = BlobStore(env.home / "blobs")
    st = binding_status(newer, entry, store, input_fresh=lambda i, pin: True)
    assert st.status == "LOCKED" and st.newer
    st = binding_status(newer, entry, store, input_fresh=lambda i, pin: False)
    assert st.status == "STALE_CONDITIONING"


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
            need = [r["id"] for r in cast_doc["requests"] if r["kind"] == "speech" and r["id"] in scene_doc["uses"]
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


# --- the formats -------------------------------------------------------------------------------


@pytest.mark.parametrize("edit, why", [
    (lambda r: r[1].pop("for"), "only a step of a thing"),
    (lambda r: r[2].update({"approve": "on-delivery"}), "only a step of a thing"),
    (lambda r: r[1].update({"for": "people/nurse/picture"}), "is no made request"),
    (lambda r: r[1].update(takes=2), "several takes"),
    (lambda r: r[2]["inputs"].clear(), "takes 1 mesh, got 0"),
    (lambda r: r[2]["inputs"][0]["source"].update(id="people/nurse/picture"), "needs a mesh"),
    (lambda r: r[2]["recipe"].update(version=9), "is at version 1 here"),
    (lambda r: r[2]["recipe"].update(name="magic"), "no recipe 'magic'"),
    (lambda r: r[2]["recipe"]["parameters"].update(turned="90.0"), "shortest form"),
    (lambda r: r[2].pop("form"), "needs what the thing is fitted to"),
    (lambda r: r[2].update(form={**FORM, "extent": ["0.50", "0.4", "1.7"]}), "shortest form"),
    (lambda r: r[2].update(form={**FORM, "extent": ["0.5", "0", "1.7"]}), "not above 0"),
    (lambda r: r[2].update(form={**FORM, "origin": "part:foot"}), "part:<one of its parts>"),
    (lambda r: r[2].update(form={**FORM, "parts": [{"name": "a/b"}]}), "a part's name"),
    (lambda r: r[1].update(conditioning=[]), "from words or pictures"),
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
        for bad in ({"blob": "x"}, {"media": {}}, {"more": 1}):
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
    (tmp_path / "job.json").write_text(json.dumps({"recipe": {"name": "thing", "version": 1, "parameters": {"turned": turned}},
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
