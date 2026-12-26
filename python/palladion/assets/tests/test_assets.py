"""Things that a script asks for by words: what is written for the materializer, what stands in, and what is shown once it is there."""

from __future__ import annotations

import json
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
    assert kinds == [("people/nurse/picture", "image"), ("people/nurse/mesh", "mesh"), ("people/nurse/skeleton", "skeleton"), ("people/nurse", "made")]
    validate_requests(scene.requests)
    first, last = scene.requests[0], scene.requests[-1]
    assert "A night nurse of fifty with kind eyes. Full-length" in first["spec"]["prompt"] and first["takes"] == 4
    assert last["form"]["extent"][2] == "1.68" and last["form"]["exact"] == "z" and last["form"]["card"] == "person"
    assert not nurse.bound and "not made yet" in str(nurse)


def test_a_stand_in_has_the_size_and_the_parts_that_were_stated(scene):
    kettle = scene.thing("kettle", "an enamel kettle", width=.24, size=(1, .2, .3), parts=("pot", "lid"), made_of="enamel", places={"hook": (0, 0, .3)})
    m = P.Model(kettle)
    assert np.allclose(extent(m), (.24, .2, .3), atol=1e-6)
    assert m["lid"].name == "lid" and m["pot"].name == "pot" and m["hook"].name == "hook"
    assert kettle.form["of"] == "enamel" and not any("of" in p for p in kettle.form["parts"])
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


def test_the_room_alone_is_what_it_is_to_fit_into(scene):
    apple = scene.thing("apple", "an apple", size=(.08, .08, .09))
    assert apple.form["exact"] == "room" and "guess" not in str(apple)
    validate_requests(scene.requests)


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
    assert asked[0][:2] == asked[2][:2] and asked[0][2] != asked[2][2]  # a new limit buys nothing


@pytest.mark.parametrize("more, why", [
    (dict(), "one of height=, width= and depth="),
    (dict(size=(1, 1)), "width, depth and height"),
    (dict(height=0), "a length above 0"),
    (dict(height=1, made_of={"lid": "tin"}), "made_of= names 'lid'"),
    (dict(height=1, parts=("top",)), "no part is called that"),
    (dict(height=1, near=.5, limits={}), "not both"),
    (dict(height=1, parts=("lid",), places={"lid": (0, 0, 0)}), "named twice"),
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


def test_a_file_that_the_author_has_buys_nothing(scene, home):
    (home / "crate.glb").write_bytes(boxes_glb([Box("crate", (0, 0, 0), (1, 1, 1))]))
    crate = scene.thing("crate", mesh=home / "crate.glb", height=.5)
    assert [r["kind"] for r in scene.requests] == ["made"] and crate.request["inputs"][0]["source"]["kind"] == "blob"


def test_a_librarys_piece_is_taken_by_its_name_and_not_mended(scene):
    scene.thing("chair", library="polyhaven/ArmChair_01", height=1.06)
    mesh, chair = scene.requests
    assert mesh["spec"] == {"provider": "library", "model": "polyhaven", "name": "ArmChair_01", "resolution": "2k"}
    assert chair["recipe"]["parameters"]["holes"] == "0"
    with pytest.raises(RequestRefused, match='"polyhaven/<name>"'):
        scene.thing("sofa", library="sofa", height=1)


def bound(home, scene_requests, lock, blob):
    """The thing's entry as the materializer writes it."""
    from palladion_materializer.formats.lockfile import validate_entry
    from palladion_materializer.formats.made import made_key
    from palladion_materializer.recipes.measure import measure

    r = scene_requests[-1]
    store = BlobStore(home / "blobs")
    pins = [{"role": "mesh", "kind": "asset", "id": r["inputs"][0]["source"]["id"], "key": blob, "blob": blob}]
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


def test_the_films_own_assets_reach_the_materializer_with_what_this_scene_shows(home, monkeypatch):
    project = Project()
    monkeypatch.setattr(P, "project", project)
    monkeypatch.setattr(sys.modules["palladion.assets"], "project", project)
    cast(home, """
        P.project.person("nurse", "a night nurse", height=1.68)
        P.project.thing("kettle", "an enamel kettle", width=.24)
    """)
    monkeypatch.setattr("palladion.files.beside", lambda site: home / "ward.py")
    s = P.Scene()
    s.lock_dir = home / "ward.lock"
    s.add(P.Model(P.project["kettle"]))
    cup = s.thing("cup", "a cup in the style of the kettle", height=.1, references=P.project["kettle/picture"])
    assert cup.steps[0].request["conditioning"][0]["source"] == {"kind": "asset", "id": "kettle/picture", "scope": "project"}
    with pytest.raises(KeyError, match="kettle"):
        P.project["kettel"]
    write_requests(s, home / "ward.py", home / "requests.json")
    mine, shared = load_manifest(home / "requests.json"), load_manifest(home / "project-requests.json")
    assert mine["uses"] == ["kettle"] and shared["scene"] == "cast" and shared["declared"]["by"] == "ward"
    assert {"nurse", "kettle", "kettle/mesh"} <= {r["id"] for r in shared["requests"]}
