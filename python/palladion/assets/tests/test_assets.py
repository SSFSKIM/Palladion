"""Things that a script asks for by words: what is written for the materializer, what stands in, and what is shown once it is there."""

from __future__ import annotations

import json
import os
import sys
import textwrap

import numpy as np
import pytest

import palladion as P
from palladion.assets.project import Project
from palladion.generation.generation import RequestRefused
from palladion.runner import write_requests
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import LockDirectory, load_manifest, validate_requests
from palladion_materializer.standins import Box, boxes_glb


@pytest.fixture
def home(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "film", "assets": "cast.py"}))
    (tmp_path / "ward.py").write_text("")
    return tmp_path


@pytest.fixture
def scene(home):
    s = P.Scene()
    s.lock_dir = home / "ward.lock"
    return s


def extent(model):
    low, high = (np.array([model.get_critical_point(d * np.array(w))[i] for i, w in enumerate(np.eye(3))], float) for d in (-1, 1))
    return high - low


def cast(home, text):
    (home / "cast.py").write_text("import palladion as P\n" + textwrap.dedent(text))


def test_a_person_is_a_chain_whose_steps_the_materializer_takes(scene):
    nurse = scene.person("people/nurse", "a night nurse of fifty with kind eyes", height=1.68, seed=3)
    kinds = [(r["id"], r["kind"]) for r in scene.requests]
    assert kinds == [("people/nurse/picture", "image"), ("people/nurse/head", "made"), ("people/nurse/near", "image"), ("people/nurse/portrait", "made"), ("people/nurse/near-mesh", "mesh"),
                     ("people/nurse/unlit", "image"), ("people/nurse/near-unlit", "image"), ("people/nurse/mesh", "mesh"), ("people/nurse/skeleton", "skeleton"), ("people/nurse", "made")]
    validate_requests(scene.requests)
    first, last = scene.requests[0], scene.requests[-1]
    assert "A night nurse of fifty with kind eyes. Full-length" in first["spec"]["prompt"] and first["takes"] == 1  # a seed gives the same again
    assert last["form"]["extent"][2] == "1.68" and last["form"]["exact"] == "z" and last["form"]["card"] == "person"
    assert not nurse.bound and "not made yet" in str(nurse)


@pytest.mark.parametrize("said, near", [
    ("a stout tram driver of eighty with a big nose, thick eyebrows and a bald crown, wearing a yellow cardigan over a blue shirt, brown corduroy trousers and felt slippers",
     "a stout tram driver of eighty with a big nose, thick eyebrows and a bald crown, wearing a yellow cardigan over a blue shirt"),
    ("a girl of ten in red rubber boots and a yellow raincoat with the hood up.", "a girl of ten in a yellow raincoat with the hood up"),
    ("a bald man in slippers and a cardigan, holding a lantern in his left hand, with a white moustache", "a bald man in a cardigan, with a white moustache"),
    ("a nurse holding a red umbrella with white dots and a blue scarf", "a nurse with a blue scarf"), ("a barefoot child with freckles", "a child with freckles"),
    ("a one-legged pirate", "a one-legged pirate")])
def test_a_portrait_is_asked_for_without_what_is_below_the_chest(scene, said, near):
    scene.person("somebody", said, height=1.7)
    full, close = (next(r for r in scene.requests if r["id"] == f"somebody/{n}")["spec"]["prompt"] for n in ("picture", "near"))
    assert said.rstrip(".")[1:] in full and f"seen from very near: {near}. Head and shoulders alone" in close


def test_as_many_pictures_are_asked_for_as_may_be_tried(scene):
    takes = [scene.thing(f"jug-{i}", "a jug", height=.3, **more).steps[0].request["takes"] for i, more in enumerate(
        (dict(), dict(tier="final"), dict(attempt_cap={"draft": 2}), dict(tier="final", attempt_cap={"final": 9}), dict(takes=6)))]
    assert takes == [4, 3, 2, 4, 6]


def test_a_stand_in_has_the_size_and_the_parts_that_were_stated(scene, home):
    (home / "kettle.glb").write_bytes(boxes_glb([Box("pot", (0, 0, 0), (1, 1, 1)), Box("lid", (0, 0, 1), (1, 1, 2))]))
    kettle = scene.thing("kettle", mesh=home / "kettle.glb", width=.24, size=(1, .2, .3), parts=("pot", "lid"), made_of="enamel", places={"hook": (0, 0, .3)})
    m = P.Model(kettle)
    assert np.allclose(extent(m), (.24, .2, .3), atol=1e-6)
    assert m["lid"].name == "lid" and m["pot"].name == "pot" and m["hook"].name == "hook"
    assert kettle.form["of"] == "enamel" and not any("of" in p for p in kettle.form["parts"])
    assert [p.get("moves") for p in kettle.form["parts"]] == [True, True, None] and "moves" not in scene.thing("cup", "a cup", height=.1).form["parts"][0]
    with pytest.raises(TypeError, match=r"P\.Model\(kettle\)"):
        scene.add(kettle)
    with pytest.raises(TypeError, match=r"P\.Model\(kettle\)"):
        kettle["lid"]
    assert np.allclose(extent(P.Model(kettle, height=.6))[2], .6)


def test_a_creature_says_its_body_and_the_refusal_names_those_there_are(scene):
    with pytest.raises(RequestRefused, match="'four-legged', 'bird'"):
        scene.creature("heron", "a grey heron", height=.95)
    heron = scene.creature("heron", "a grey heron", body="bird", height=.95)
    assert heron.form["card"] == "bird" and heron.request["recipe"]["name"] == "figure" and "a guess" in str(heron)


@pytest.mark.parametrize("body,wings,visible", [
    ("four-legged", 0, "four legs"), ("four-legged", 2, "four legs"), ("bird", 2, "two legs"), ("songbird", 0, "two legs"),
    ("upright", 0, "two legs"), ("fish", 0, "fins"), ("snake", 0, "uncoiled"),
])
def test_the_picture_shows_what_the_skeleton_has_to_find(scene, body, wings, visible):
    beast = scene.creature("beast", "a shaggy grey animal", body=body, wings=wings, height=1)
    prompt = beast.steps[0].request["spec"]["prompt"].lower()
    assert all(word in prompt for word in ("shaggy", "head", "tail", visible))
    assert ("gap" in prompt) == ("legs" in visible)


def test_a_creature_that_never_lands_is_drawn_in_flight(scene):
    animal = scene.creature("bat", "a fruit bat", body="songbird", wings=2, lands=False, width=.8)
    prompt = animal.steps[0].request["spec"]["prompt"]
    assert "in flight" in prompt and "tucked" in prompt and "gap" not in prompt and "standing" not in prompt
    assert animal.form["lands"] is False and "cannot land" in str(animal)
    assert scene.creature("young", "a small one", based_on=animal).form["lands"] is False
    with pytest.raises(RequestRefused, match="wings=2"):
        scene.creature("odd", "a bird", body="bird", lands=False, height=.12)


def test_asking_only_to_fly_does_not_buy_another_skeleton(scene, home):
    mesh = home / "animal.glb"
    mesh.write_bytes(boxes_glb([Box("body", (0, 0, 0), (1, 1, 1))]))
    how = dict(body="bird", wings=2, width=.5, mesh=mesh)
    standing = scene.creature("standing", **how)
    flying = scene.creature("flying", **how, lands=False)
    assert flying.steps[0].request["asked"] == standing.steps[0].request["asked"]
    assert flying.request["asked"] != standing.request["asked"]


def test_wings_are_asked_for_by_their_number_and_drawn_open(scene):
    dragon = scene.creature("dragon", "a green dragon", body="four-legged", wings=2, height=2)
    picture, *_, thing = [s.request for s in (*dragon.steps, dragon)]
    assert thing["recipe"]["parameters"]["wings"] == thing["form"]["wings"] == 2 and dragon.size[0] > 2 * dragon.size[2]
    assert "wing" in picture["spec"]["prompt"] and picture["spec"]["prompt"] != scene.creature("bear", "a bear", body="four-legged", height=2).steps[0].request["spec"]["prompt"]
    owl = scene.creature("owl", "an owl", body="songbird", height=.3)
    assert "wings" not in owl.form and owl.form["card"] == "songbird" and owl.request["recipe"]["parameters"]["body"] == "bird"  # a build of the stand-in alone
    young = scene.creature("young", "small and grey", based_on=dragon, height=1)
    assert young.form["wings"] == 2
    for body, wings in ("fish", 2), ("bird", 6):
        with pytest.raises(RequestRefused, match="wings=2"):
            scene.creature("odd", "an odd one", body=body, wings=wings, height=1)


def test_one_word_has_a_service_make_the_solid_and_says_what_that_costs(scene):
    nurse = scene.person("nurse", "a night nurse", height=1.68, made_by="hi3d")
    rows = {s.asset_id: s.request for s in (*nurse.steps, nurse)}
    assert [rows[f"nurse/{n}"]["spec"]["model"] for n in ("near-mesh", "mesh")] == ["hi3dv3.0"] * 2
    assert rows["nurse/posed"]["inputs"] == [{"role": r, "source": {"kind": "asset", "id": f"nurse/{n}"}} for r, n in (("mesh", "mesh"), ("picture", "picture"))]
    assert rows["nurse/skeleton"]["conditioning"][0]["source"]["id"] == "nurse/posed"  # the bones stay ours
    assert {i["role"]: i["source"]["id"] for i in rows["nurse"]["inputs"]}["near"] == "nurse/near-posed"
    assert str(nurse).count("$0.90 at hi3d") == 2 and "still to be bought: $1.80" in str(nurse)
    heron = scene.creature("heron", "a grey heron", body="bird", height=.95, made_by="tripo")
    assert "still to be bought: $0.50" in str(heron) and next(s for s in heron.steps if s.asset_id == "heron/posed").request["recipe"]["parameters"] == {"front": "+x"}
    old = scene.person("nurse-old", "now eighty", based_on=nurse)  # what isn't said is as the other has it
    assert "$1.80" in str(old) and scene.requests[-1]["id"] == "nurse-old"
    kept = {s.request["id"].split("/")[1]: s.request["conditioning"][0]["source"]["id"] for s in old.steps if s.request["kind"] == "mesh"}
    assert kept == {"near-mesh": "nurse-old/near-shorn", "mesh": "nurse-old/picture"} and old.steps[0].request["conditioning"][0]["source"]["id"] == "nurse/picture"
    validate_requests(scene.requests)


def test_a_services_solid_keeps_its_colours_and_is_made_of_a_picture_without_whiskers(scene):
    fox = scene.creature("fox", "a red fox", body="four-legged", height=.4, made_by="hi3d")
    rows = {s.asset_id: s.request for s in (*fox.steps, fox)}
    of = lambda r: [i["source"]["id"] for i in rows[r].get("conditioning", rows[r].get("inputs"))]  # noqa: E731
    assert rows["fox/shorn"]["kind"] == "made" and of("fox/shorn") == ["fox/picture"] and of("fox/mesh") == ["fox/shorn"] and of("fox/posed") == ["fox/mesh", "fox/shorn"]
    assert [i["role"] for i in rows["fox"]["inputs"]] == ["mesh"] and "fox/unlit" not in rows  # nothing is laid on it
    bare = scene.creature("bare", "a red fox", body="four-legged", height=.4, made_by="hi3d", unlit=True)  # the same without its light, to compare
    rows = {s.asset_id: s.request for s in (*bare.steps, bare)}
    assert of("bare/unlit") == ["bare/shorn"] and of("bare/mesh") == ["bare/unlit"] and of("bare/posed") == ["bare/mesh", "bare/unlit"]
    old = scene.creature("old", "grey now", based_on=bare)
    assert old.steps[0].request["conditioning"][0]["source"]["id"] == "bare/picture"  # not what was done to it for the solid alone
    nurse = scene.person("nurse", "a night nurse", height=1.68, made_by="hi3d")
    assert nurse.request["recipe"]["parameters"]["colours"] == "led" and [i["role"] for i in nurse.request["inputs"]] == ["mesh", "near", "picture", "near_picture"]
    validate_requests(scene.requests)


def test_without_the_word_nothing_is_bought_and_with_it_the_picture_stays(scene, home):
    ours = scene.person("nurse", "a night nurse", height=1.68)
    assert {s.request["spec"]["provider"] for s in ours.steps if "spec" in s.request} == {"open"} and "$" not in str(ours)
    other = P.Scene()
    other.lock_dir = home / "other.lock"
    theirs = other.person("nurse", "a night nurse", height=1.68, made_by="tripo")
    was, now = ({s.asset_id: s.request["asked"] for s in (*a.steps, a)} for a in (ours, theirs))
    assert [k for k in was if was[k] != now.get(k, was[k])] == ["nurse/near-mesh", "nurse/mesh", "nurse"]  # and not the picture that was picked


def test_the_film_says_it_once_for_its_persons_and_creatures(scene, home, film):
    (home / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "film", "assets": "cast.py", "made_by": "hi3d"}))
    cast(home, """
        P.project.person("nurse", "a night nurse", height=1.68)
        P.project.creature("heron", "a grey heron", body="bird", height=.95, made_by="card")
        P.project.thing("jug", "a jug", height=.3)
    """)
    book = film._book(str(home / "ward.py"))
    bought = {d.request["for"] for d in book._declared if d.request.get("spec", {}).get("provider") == "hi3d"}
    assert bought == {"nurse"}
    assert "$1.80" in str(scene.person("clerk", "a clerk", height=1.8))  # of a scene's own, too
    (home / "jug.glb").write_bytes(boxes_glb([Box("jug", (0, 0, 0), (1, 1, 1))]))
    assert "$" not in str(scene.person("statue", mesh=home / "jug.glb", height=1.8))
    (home / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "film", "assets": "cast.py"}))
    again = film._book(str(home / "ward.py"))
    assert again.digest != book.digest and not any(d.request.get("spec", {}).get("provider") == "hi3d" for d in again._declared)
    (home / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "film", "made_by": "meshy"}))
    with pytest.raises(RequestRefused, match=r'"made_by": "meshy" in .*palladion.json: "hi3d" \(\$0.90 a mesh\), "tripo"'):
        scene.person("porter", "a porter", height=1.8)


def test_a_picture_that_a_service_wouldn_t_take_is_refused_at_the_line(scene, home):
    (home / "big.png").write_bytes(b"\x89PNG\r\n\x1a\n" + bytes(20_000_001))
    (home / "heron.webp").write_bytes(b"RIFF\0\0\0\0WEBPVP8 ")
    for name, why in ("big.png", "20 MB at most"), ("heron.webp", "PNG or JPEG"):
        with pytest.raises(RequestRefused, match=why):
            scene.creature("heron", picture=home / name, body="bird", height=.9, made_by="tripo")
    with pytest.raises(RequestRefused, match="made_by='hi3d' with mesh="):
        scene.thing("jug", mesh=home / "big.png", height=.4, made_by="hi3d")
    assert not scene.requests


def test_the_room_alone_is_what_it_is_to_fit_into(scene):
    apple = scene.thing("apple", "an apple", size=(.08, .08, .09))
    assert apple.form["exact"] == "room" and "guess" not in str(apple)
    validate_requests(scene.requests)


def test_the_sides_that_nobody_said_are_half_as_long_and_what_stands_is_not_stale_by_that(home, scene):
    tree = scene.thing("tree", "a birch", height=3.6, near=2)
    assert tree.size == (1.8, 1.8, 3.6) and "width and depth are a guess" in str(tree)
    assert scene.thing("table", "a table", width=1.2).size == (1.2, .6, .6)
    scene = P.Scene()
    scene.thing("tree", "a birch", height=3.6, near=2)
    scene.requests[-1]["form"]["extent"] = ["3.6", "3.6", "3.6"]  # as it was guessed before
    bound(home, scene.requests, home / "ward.lock", BlobStore(home / "blobs").put_bytes(boxes_glb([Box("tree", (-1, -1, 0), (1, 1, 3.6))])))
    again = P.Scene()
    again.lock_dir = home / "ward.lock"
    tree = again.thing("tree", "a birch", height=3.6, near=2)
    assert (tree.status.status, tree.status.newer, tree.scaled) == ("LOCKED", False, 1.0)


def test_the_nearer_a_camera_comes_the_finer_it_may_be(scene):
    far, near = (scene.thing(n, "a jug", height=.3, near=m).limits for n, m in (("far", 6), ("near", .3)))
    assert far["triangles"] < 60_000 < near["triangles"] and far["picture"] < near["picture"] == 4096


def test_the_same_one_changed_is_drawn_from_its_picture(scene):
    nurse = scene.person("nurse", "a night nurse", height=1.68)
    winter = scene.person("nurse-winter", "in a long grey winter coat", based_on=nurse)
    assert winter.form["extent"] == nurse.form["extent"]
    lamp = scene.thing("lamp", "a tin lamp", height=.3, places={"hook": (0, 0, .3)}, origin="hook", made_of={"lamp": "tin"})
    bent = scene.thing("lamp-bent", "bent", based_on=lamp)
    assert lamp.form["origin"] == bent.form["origin"] == "part:hook" and bent.form["of"] == "tin" and bent.form["parts"][0]["name"] == "lamp-bent"
    picture = winter.steps[0].request
    assert picture["conditioning"] == [{"role": "base", "source": {"kind": "asset", "id": "nurse/picture"}}]
    assert "The same person as in the picture" in picture["spec"]["prompt"]


def test_what_is_said_is_asked_and_what_the_chain_words_is_not(scene, monkeypatch):
    from palladion.assets import chains

    one = scene.thing("a", "a cup", height=.1)
    monkeypatch.setitem(chains.FRAME, "thing", "Seen otherwise.")
    two = P.Scene().thing("a", "a cup", height=.1)
    three = P.Scene().thing("a", "a cup", height=.1, limits={"triangles": 20_000})
    asked = [[s.request["asked"]["words"] for s in [*x.steps, x]] for x in (one, two, three)]
    assert asked[0] == asked[1]
    assert asked[0][:-1] == asked[2][:-1] and asked[0][-1] != asked[2][-1]  # a new limit buys nothing


def test_an_origin_said_by_a_word_is_that_whatever_the_thing_is_called(scene):
    assert scene.thing("ground", "a clod", height=.2, origin="ground").form["origin"] == "ground"
    assert scene.thing("hook", "a hook", height=.2, origin="hook").form["origin"] == "part:hook"


@pytest.mark.parametrize("more, why", [
    (dict(), "one of height=, width= and depth="),
    (dict(size=(1, 1)), "width, depth and height"),
    (dict(height=0), "a length above 0"),
    (dict(height=1, made_of={"lid": "tin"}), "made_of= names 'lid'"),
    (dict(height=1, places={"top": (0, 0, 1)}), "no part is called that"),
    (dict(height=1, parts=("lid",)), "as a thing of its own, or bring a file"),
    (dict(height=1, tier="final", takes=4), "3 attempts at most"),
    (dict(height=1, seed=3, takes=2), "the same picture every time"),
    (dict(height=1, near=.5, limits={}), "not both"),
    (dict(height=1, library="polyhaven/cup", parts=("lid",), places={"lid": (0, 0, 0)}), "named twice"),
    (dict(height=1, body="bird"), "is a creature's"),
    (dict(height=1, width=1), "one of height=, width= and depth="),
    (dict(height=1, origin="hook"), "part:<one of its parts>"),
    (dict(height=1, picture="no.png"), "there is no file"),
])
def test_what_cannot_be_is_refused_at_the_line_and_leaves_the_scene_as_it_was(scene, more, why):
    with pytest.raises(RequestRefused, match=why):
        scene.thing("cup", "a cup", **more)
    assert scene.requests == []
    scene.thing("cup", "a cup", height=.1)


def test_a_person_has_triangles_enough_for_a_face_however_far_off(scene):
    with pytest.raises(RequestRefused, match="6000 triangles at least"):
        scene.person("nurse", "a nurse", height=1.68, limits={"triangles": 5000})
    assert scene.requests == [] and scene.person("nurse", "a nurse", height=1.68, near=60).limits["triangles"] == 8000


def test_a_file_that_the_author_has_buys_nothing(scene, home):
    (home / "crate.glb").write_bytes(boxes_glb([Box("crate", (0, 0, 0), (1, 1, 1))]))
    crate = scene.thing("crate", mesh=home / "crate.glb", height=.5)
    assert [r["kind"] for r in scene.requests] == ["made"] and crate.request["inputs"][0]["source"]["kind"] == "blob"


def test_what_is_drawn_first_takes_its_picture_along_and_what_somebody_made_has_none(scene, home):
    (home / "crate.glb").write_bytes(boxes_glb([Box("crate", (0, 0, 0), (1, 1, 1))]))
    chosen = {"kind": "asset", "id": "kettle/picture"}
    kettle = scene.thing("kettle", "an enamel kettle", height=.3)
    assert {"role": "picture", "source": chosen} in kettle.request["inputs"]
    unlit = next(r for r in scene.requests if r["id"] == "kettle/unlit")
    assert unlit["conditioning"] == [{"role": "base", "source": chosen}] and {"role": "unlit", "source": {"kind": "asset", "id": "kettle/unlit"}} in kettle.request["inputs"]
    for theirs in (dict(mesh=home / "crate.glb"), dict(library="polyhaven/ArmChair_01")):
        assert [i["role"] for i in scene.thing(next(iter(theirs)), height=1, **theirs).request["inputs"]] == ["mesh"]


def test_a_librarys_piece_is_taken_by_its_name_and_not_mended(scene):
    scene.thing("chair", library="polyhaven/ArmChair_01", height=1.06)
    mesh, chair = scene.requests
    assert mesh["spec"] == {"provider": "library", "model": "polyhaven", "name": "ArmChair_01", "resolution": "2k"}
    assert chair["recipe"]["parameters"]["holes"] == "0"
    near = P.Scene().thing("chair", library="polyhaven/ArmChair_01", height=1.06, near=.3).steps[0].request
    assert near["spec"]["resolution"] == "4k" and near["asked"] != mesh["asked"]  # so that renewing the chair fetches the finer one
    with pytest.raises(RequestRefused, match='"polyhaven/<name>"'):
        scene.thing("sofa", library="sofa", height=1)


def bound(home, scene_requests, lock, blob, kind="asset"):
    """The thing's entry as the materializer writes it."""
    from palladion_materializer.formats.lockfile import validate_entry
    from palladion_materializer.formats.made import made_key
    from palladion_materializer.recipes.measure import measure

    r = scene_requests[-1]
    store = BlobStore(home / "blobs")
    pins = [{"role": i["role"], "kind": kind, "id": i["source"].get("id"), "key": blob, "blob": blob} for i in r["inputs"]]
    entry = {"kind": "made", "recipe": r["recipe"], "form": r["form"], "inputs": pins, "key": made_key(r["recipe"], r["form"], pins), "blob": blob,
             "size": store.get(blob).stat().st_size, "media": measure(store.get(blob)), "sheet": None, "asked": r["asked"],
             "approval": {"by": "owner", "at": "2026-12-27T00:00:00Z", "blob": blob},
             "provenance": {"attempt": 1, "client_request_id": "pldn-" + "0" * 32, "made_at": "2026-12-27T00:00:00Z", "tools": {}, "machine": None,
                            "cost": {"amount": "0", "unit": "USD"}}}
    held = LockDirectory.create(lock, "film", lock.stem)
    held.write_asset(r["id"], validate_entry(entry))


def test_what_was_made_takes_its_stand_ins_place_and_keeps_the_size_that_is_stated_now(home, scene):
    blob = BlobStore(home / "blobs").put_bytes(boxes_glb([Box("cup", (-.04, -.04, 0), (.04, .04, .1))]))
    scene.thing("cup", "a cup", height=.1)
    bound(home, scene.requests, home / "ward.lock", blob)
    again = P.Scene()
    again.lock_dir = home / "ward.lock"
    cup = again.thing("cup", "a cup", height=.1)
    assert cup.bound and np.allclose(extent(P.Model(cup)), (.08, .08, .1), atol=1e-6)
    larger = P.Scene()
    larger.lock_dir = home / "ward.lock"
    with pytest.warns(UserWarning, match="STALE_CONDITIONING"):
        cup = larger.thing("cup", "a cup", height=.2)
    assert np.allclose(extent(P.Model(cup)), (.16, .16, .2), atol=1e-6)


def test_a_thing_whose_file_is_another_now_says_so(home, scene):
    store = BlobStore(home / "blobs")
    one, two = (store.put_bytes(boxes_glb([Box("cup", (-w, -w, 0), (w, w, .1))])) for w in (.04, .05))
    scene.thing("cup", mesh=one, height=.1)
    bound(home, scene.requests, home / "ward.lock", one, kind="blob")
    again = P.Scene()
    again.lock_dir = home / "ward.lock"
    with pytest.warns(UserWarning, match="its mesh is another now"):
        again.thing("cup", mesh=two, height=.1)


@pytest.fixture
def film(home, monkeypatch):
    """The film's own assets, and a scene `ward.py` that reads them."""
    project = Project()
    monkeypatch.setattr(P, "project", project)
    monkeypatch.setattr(sys.modules["palladion.assets"], "project", project)
    monkeypatch.setattr("palladion.files.beside", lambda site: home / "ward.py")
    return project


def written(home, scene, script="ward.py"):
    write_requests(scene, home / script, home / "requests.json")
    at = home / "project-requests.json"
    return load_manifest(home / "requests.json"), load_manifest(at) if at.exists() else None


def test_a_picture_of_the_films_that_a_scene_only_draws_from_is_declared_to_the_materializer(home, scene, film):
    cast(home, """P.project.thing("kettle", "an enamel kettle", width=.24)""")
    scene.thing("cup", "a cup in the style of the kettle", height=.1, references=P.project["kettle/picture"])
    mine, shared = written(home, scene)
    assert "uses" not in mine and "kettle/picture" in {r["id"] for r in shared["requests"]}


def test_one_scene_of_a_films_script_has_what_it_shows_and_what_its_script_shows(home, scene, film, monkeypatch):
    from palladion.core import invocation

    (home / "film.py").write_text("")
    cast(home, """
        for name in ("lamp", "kettle", "cup"):
            P.project.thing(name, "a " + name, height=.2)
    """)
    monkeypatch.setattr(invocation, "scene_script", lambda: home / "film.py")
    P.Model(P.project["lamp"])  # above the scenes
    for name, what in (("ward", "kettle"), ("door", "cup")):
        monkeypatch.setattr(invocation, "scene_name", name)
        P.Model(P.project[what])
        scene.lock_dir = home / f"film.{name}.lock"
        assert written(home, scene, f"film.{name}.py")[0]["uses"] == sorted(["lamp", what])
        assert {d.asset_id for d in film.shown()} == {"lamp", what}


def test_a_state_of_one_whose_picture_the_film_brought_is_drawn_from_that(home, scene, film):
    cast(home, """
        portrait = P.project.image("portrait", "a nurse", model="openai/gpt-image-2.6-flare")
        P.project.person("nurse", height=1.68, picture=portrait)
    """)
    winter = scene.person("nurse-winter", "in a long grey winter coat", based_on=P.project["nurse"])
    assert winter.steps[0].request["conditioning"] == [{"role": "base", "source": {"kind": "asset", "id": "portrait", "scope": "project"}}]


def test_a_picture_of_the_films_that_is_another_now_makes_what_is_drawn_from_it_stale(home, scene, film, monkeypatch):
    from palladion.generation.generation import _status
    from palladion_materializer.conditioning import Conditioner

    cast(home, """P.project.thing("kettle", "an enamel kettle", width=.24)""")
    cup = scene.thing("cup", "a cup", height=.1, references=P.project["kettle/picture"])
    asked = []
    monkeypatch.setattr(Conditioner, "input_fresh", lambda self, *a, **k: lambda i, pin: asked.append(self.project_lock.path) or False)
    entry = {"kind": "image", "approval": {"by": "owner"}, "request_hash": "", "asked": cup.steps[0].request["asked"], "tier": "final",
             "conditioning": [{"role": "reference"}]}
    monkeypatch.setattr("palladion_materializer.formats.status.honour_entry", lambda *a, **k: None)
    assert _status(cup.steps[0].request, entry, home / "ward.lock", None).status == "STALE_CONDITIONING"
    assert asked == [home / "cast.lock"]


def test_a_lock_of_another_film_is_refused(home, film):
    cast(home, """P.project.thing("kettle", "an enamel kettle", width=.24)""")
    LockDirectory.create(home / "cast.lock", "another", "cast")
    with pytest.raises(Exception, match="another/cast"):
        P.project["kettle"]


def test_an_entry_of_the_films_that_cannot_be_read_stops_the_scene_that_shows_it(home, scene, film):
    cast(home, """
        P.project.thing("kettle", "an enamel kettle", width=.24)
        P.project.thing("cup", "a cup", width=.1)
    """)
    held = LockDirectory.create(home / "cast.lock", "film", "cast")
    held.asset_path("kettle").parent.mkdir(exist_ok=True)
    held.asset_path("kettle").write_text("{}")
    P.project["kettle"]
    scene.add(P.Model(P.project["cup"]))
    scene.to_wire()
    scene.add(P.Model(P.project["kettle"]))
    with pytest.raises(ValueError, match="invalid: kettle"):
        scene.to_wire()


def test_what_is_declared_is_what_the_script_says_now_whatever_python_kept_of_it(home, film):
    from importlib.util import cache_from_source, spec_from_file_location

    script, when = home / "cast.py", 1_700_000_000
    for width in (".24", ".36"):  # as long, in the same second: Python takes the bytecode of the first for the second's
        cast(home, f"""P.project.thing("kettle", "an enamel kettle", width={width})""")
        os.utime(script, (when, when))
        if width == ".24":
            spec = spec_from_file_location("cast", script)
            spec.loader.get_code("cast")
            assert os.path.exists(cache_from_source(str(script)))
    assert P.project["kettle"].size[0] == .36


def test_the_assets_script_alone_says_all_that_it_declares(home, film):
    cast(home, 'P.project.thing("cup", "a cup", height=.1)\nP.project.image("sky", "a sky", model="openai/gpt-image-2.6-flare")')
    film.write(str(home / "cast.py"), str(home / "all.json"))
    doc = load_manifest(home / "all.json")
    assert (doc["scene"], doc["declared"]["by"]) == ("cast", "cast") and [r["id"] for r in doc["requests"] if "for" not in r] == ["cup", "sky"]
    cast(home, 'P.project.thing("cup", height=.1)')
    with pytest.raises(SystemExit, match=r"cast.py:2: MANIFEST_INVALID: cup: say what it is"):
        film.write(str(home / "cast.py"), str(home / "all.json"))


def test_the_films_own_assets_reach_the_materializer_with_what_this_scene_shows(home, film):
    cast(home, """
        P.project.person("nurse", "a night nurse", height=1.68)
        P.project.thing("kettle", "an enamel kettle", width=.24)
    """)
    s = P.Scene()
    s.lock_dir = home / "ward.lock"
    s.add(P.Model(P.project["kettle"]))
    cup = s.thing("cup", "a cup in the style of the kettle", height=.1, references=P.project["kettle/picture"])
    assert cup.steps[0].request["conditioning"][0]["source"] == {"kind": "asset", "id": "kettle/picture", "scope": "project"}
    with pytest.raises(KeyError, match="kettle"):
        P.project["kettel"]
    mine, shared = written(home, s)
    assert mine["uses"] == ["kettle"] and shared["scene"] == "cast" and shared["declared"]["by"] == "ward"
    assert {"nurse", "kettle", "kettle/mesh"} <= {r["id"] for r in shared["requests"]}


def test_a_turn_that_is_told_is_not_sought(scene):
    sought, told = (scene.thing(n, "a brass camera", height=.2, **k).request["recipe"]["parameters"] for n, k in (("a", {}), ("b", {"turned": 90})))
    assert sought["faced"] and "faced" not in told and told["turned"] == "90"
