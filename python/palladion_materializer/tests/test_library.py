"""A library's piece, as Poly Haven gives it: a glTF, its table and its pictures, by a list with their md5."""

from __future__ import annotations

import base64
import hashlib
import json
import shutil
import urllib.error

import pytest
from helpers import Env, manifest
from test_assets_3d import FORM, asset

from palladion_materializer.adapters.library import API, PolyHaven
from palladion_materializer.adapters.recipes import Recipes
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.core import Materializer
from palladion_materializer.formats import read_files, read_lock
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.gathered import gathered
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.standins import Box, boxes_glb


class Site:
    """Poly Haven's answers, and what was asked."""

    def __init__(self, tmp_path):
        (at := tmp_path / "x.glb").write_bytes(boxes_glb([Box("chair", (-.4, -.4, 0), (.4, .4, 1))]))
        g = Glb.read(at)
        g.doc["buffers"] = [{"byteLength": len(g.data), "uri": "chair.bin"}]
        self.files = {"https://dl.polyhaven.org/chair.gltf": json.dumps(g.doc).encode(), "https://dl.polyhaven.org/chair.bin": g.data}
        row = {u: {"url": u, "size": len(b), "md5": hashlib.md5(b).hexdigest()} for u, b in self.files.items()}
        first, second = row.values()
        self.list = {"gltf": {"2k": {"gltf": {**first, "include": {"chair.bin": second}}}}}
        self.asked = []

    def get(self, url, most):
        self.asked.append(url)
        if url == f"{API}/files/chair":
            return json.dumps(self.list).encode()
        if url == f"{API}/info/chair":
            return json.dumps({"name": "Chair", "authors": {"A Maker": "All"}, "files_hash": "abc"}).encode()
        if url in self.files:
            return self.files[url]
        raise urllib.error.HTTPError(url, 404, "no", {}, None)


@pytest.fixture
def at(tmp_path):
    env, site = Env(tmp_path), Site(tmp_path)
    store = BlobStore(env.home / "blobs")
    with Materializer(home=env.home, store=store, remote=DirectoryRemote(env.remote_dir),
                      adapters=[PolyHaven(store, site.get), Recipes(store, env.home)]) as m:
        yield env, site, m, store


def doc(name="chair", **spec):
    return manifest({"id": "chair/mesh", "kind": "mesh", "tier": "draft", "approve": "on-delivery", "for": "chair",
                     "spec": {"provider": "library", "model": "polyhaven", "name": name, "resolution": "2k", **spec}},
                    {"id": "chair", "kind": "made", "recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": {}},
                     "form": {**FORM, "parts": [{"name": "chair"}]}, "inputs": [asset("chair/mesh", "mesh")]})


def test_a_piece_is_kept_as_it_came_with_its_licence_and_fitted(at):
    env, site, m, store = at
    path, lock = env.checkout("a", doc())
    got = m.materialize(doc(), lock).outcomes
    assert [(o.asset, o.outcome) for o in got] == [("chair/mesh", "locked"), ("chair", "candidate")]
    entry = read_lock(lock).assets["chair/mesh"]
    rows = {r["path"]: r for r in read_files(entry["blob"], store)["files"]}
    assert store.get(rows["chair.bin"]["blob"]).read_bytes() == site.files["https://dl.polyhaven.org/chair.bin"]
    assert "A Maker" in store.get(rows["LICENCE.txt"]["blob"]).read_text() and entry["media"]["triangles"] == 12
    asked = len(site.asked)
    shutil.rmtree(lock)  # another checkout asks nobody
    m.materialize(doc(), lock)
    assert len(site.asked) == asked


@pytest.mark.parametrize("spec, why", [({"name": "sofa"}, "has no 'sofa'"), ({"resolution": "4k"}, "has pictures of 2k")])
def test_what_the_library_lacks_is_said_and_leaves_nothing(at, spec, why):
    env, _, m, _ = at
    _, lock = env.checkout("a", doc(**spec))
    (o, *_) = m.materialize(doc(**spec), lock).outcomes
    assert why in o.message and o.outcome != "locked"


def test_a_model_that_only_comes_in_other_formats_says_which_to_look_for(at):
    env, site, m, _ = at
    site.list = {"blend": {}, "fbx": {}, "usd": {}, "Diffuse": {}}
    _, lock = env.checkout("a", doc())
    got = m.materialize(doc(), lock).outcomes
    assert "glTF" in got[0].message and "blend" in got[0].message and "mesh=" in got[0].message
    assert not m.candidates()


def test_a_file_that_came_otherwise_is_asked_for_again_and_one_from_elsewhere_never(at):
    env, site, m, _ = at
    _, lock = env.checkout("a", doc())
    whole = site.files["https://dl.polyhaven.org/chair.bin"]
    site.files["https://dl.polyhaven.org/chair.bin"] = whole[:-4] + b"none"
    assert m.materialize(doc(), lock).outcomes[0].outcome != "locked"
    site.files["https://dl.polyhaven.org/chair.bin"] = whole
    assert m.materialize(doc(), lock).outcomes[0].outcome == "locked"


@pytest.mark.parametrize("uri", ["../secret", "/etc/passwd", "file:///etc/passwd", "http://x/y", "a/../../b", "%2e%2e/b"])
def test_a_gltf_reads_nothing_from_elsewhere(uri):
    with pytest.raises(ValueError, match="elsewhere"):
        gathered(json.dumps({"buffers": [{"uri": uri, "byteLength": 1}]}).encode(), lambda name: b"x")


def test_tables_and_pictures_that_lie_beside_or_inside_come_into_one():
    text = json.dumps({"buffers": [{"uri": "a.bin", "byteLength": 3}, {"uri": "data:application/octet-stream;base64," + base64.b64encode(b"defg").decode()}],
                       "bufferViews": [{"buffer": 1, "byteLength": 4}], "images": [{"uri": "b%20c.jpg"}]}).encode()
    out, data = gathered(text, {"a.bin": b"abc", "b c.jpg": b"jpeg"}.__getitem__)
    view = out["bufferViews"]
    assert data[view[0]["byteOffset"]:][:4] == b"defg" and data[view[1]["byteOffset"]:][:4] == b"jpeg"
    assert out["images"] == [{"mimeType": "image/jpeg", "bufferView": 1}] and all(v["buffer"] == 0 for v in view)


def test_a_table_that_is_cut_off_is_not_read_on_into_the_next():
    doc = {"buffers": [{"uri": "a", "byteLength": 8}, {"uri": "b", "byteLength": 4}], "bufferViews": [{"buffer": 0, "byteLength": 8}]}
    files = {"a": b"abcd", "b": b"efgh"}
    with pytest.raises(ValueError, match="says it has 8"):
        gathered(json.dumps(doc).encode(), files.__getitem__)
    doc["buffers"][0]["byteLength"] = 4
    with pytest.raises(ValueError, match="past the end"):
        gathered(json.dumps(doc).encode(), files.__getitem__)
