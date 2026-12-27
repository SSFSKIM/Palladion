"""The recipes ``near`` and ``person``. The detector is a model of 4 MB that is fetched, so here its marks are those that the plain face has: the
plain head itself, larger, turned and coloured, is what a generator is taken to have made."""

from __future__ import annotations

import json
import tomllib

import numpy as np
import pytest
from PIL import Image
from test_figures_made import form, rig

from palladion_materializer import bodies, recipes
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.measure import measure
from palladion_materializer.recipes.person import detect, head, marks, plain, within
from palladion_materializer.recipes.person import surface as S

SKIN = np.array([198, 150, 128], "u1")


@pytest.fixture(scope="module")
def face():
    return plain.Face()


def other(size=1.4, turn=.1, shift=(.3, -.2, .1)):
    """A head that isn't ours: the plain one, larger, turned, with a nose further out; and the marks that a detector would find on it."""
    d = plain.data()
    c, s = np.cos(turn), np.sin(turn)
    go = lambda x: size * (x + np.exp(-(np.linalg.norm(x - nose, axis=1) / .02) ** 2)[:, None] * (0, -.006, 0)) @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]).T + shift  # noqa: E731
    p, corner, share = d["points"].astype(float), d["marks"], d["marks_share"].astype(float)
    at = (p[corner] * share[..., None]).sum(1)
    nose = at[1]
    quads = d["faces"][d["part"] <= 1].astype(np.int64)
    used, quads = np.unique(quads, return_inverse=True)
    f = plain.three(quads.reshape(-1, 4))
    iris = np.concatenate([[b[:3] - (0, b[3], 0) + b[3] * .45 * np.array(o) for o in ((0, 0, 0), (1, 0, 0), (0, 0, 1), (-1, 0, 0), (0, 0, -1))] for b in d["balls"][::-1].astype(float)])
    its = go(np.concatenate([at, iris]))
    s = S.Surface(go(p[used]), f, np.full((len(f), 3, 2), .5), {"colour": np.broadcast_to(SKIN, (16, 16, 3)).copy()})
    view = S.View([s], its[1], 1.4 * float(np.ptp(its[plain.OVAL, 0])), 300)
    return s, marks.Marks(its, np.ones(478), float(np.ptp(its[plain.OVAL, 0])), view.pixels(its)[:, :2], view)


def white(surfaces, balls, middle, wide, **shapes):
    """How many points of a picture show the ball of an eye."""
    moved = [S.replace(s, points=s.points + sum((v * s.shapes[n] for n, v in shapes.items() if n in s.shapes), np.zeros_like(s.points))) for s in surfaces]
    v = S.View([*moved, *balls], middle, wide, 240)
    return int((v.of[v.face[v.face >= 0]] >= len(moved)).sum())


def test_a_face_that_was_laid_on_another_shuts_its_eyes_and_opens_its_mouth(face):
    theirs, its = other()
    h = head.headed(face, theirs, its)
    inside = within.filled_in(face, h, None)
    d = S.Near(theirs.points, theirs.faces)
    skin = h.at_rest[~face.inner & (face.lining < .1) & (face.edge > .01)]
    off = np.linalg.norm(d.at(theirs.points, d(skin)) - skin, axis=1)
    assert np.median(off) < .002 * its.wide
    for side in plain.SIDES:
        ball, eye = [inside.meshes[f"{side} eye"]], its.at[[i for line in plain.LIDS[side] for i in line]].mean(0)
        key = "eyeBlink" + side.capitalize()
        seen = [white([h.face, h.rest], ball, eye, .3 * its.wide, **{key: a, key + ".mid": 4 * a * (1 - a)}) for a in (0, .5, 1)]
        assert seen[0] > 1.4 * seen[1] > 0 and seen[2] == 0, side
    chin = np.linalg.norm(h.rest.points - its.at[152], axis=1).argmin()
    assert h.rest.shapes["jawOpen"][chin, 2] < -.05 * its.wide  # what isn't ours goes along
    assert {"jawOpen", "mouthSmileLeft", "browInnerUp", "eyeLookDownRight", "mouthPucker"} <= set(h.face.shapes)


def job(tmp_path, recipe, inputs, of=None, **parameters):
    (tmp_path / "job.json").write_text(json.dumps({"recipe": {"name": recipe, "version": DEFAULT[recipe].version, "parameters": parameters}, "form": of, "inputs": inputs}))
    return recipes.run(tmp_path)


def as_glb(s: S.Surface) -> bytes:
    from palladion_materializer.recipes.bake import written

    g = Glb({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}], "accessors": [], "bufferViews": []}, b"")
    a = {"POSITION": g.put((s.points @ S.OURS)[s.faces.ravel()].astype("<f4")), "TEXCOORD_0": g.put(s.uv.reshape(-1, 2).astype("<f4"))}
    g.doc["meshes"] = [{"primitives": [{"attributes": a, "indices": g.put(np.arange(s.faces.size, dtype="<u4"), corners=True), "material": 0}]}]
    g.doc["images"], g.doc["textures"] = [{"bufferView": g.hold(written(s.pictures["colour"])), "mimeType": "image/png"}], [{"source": 0}]
    g.doc["materials"] = [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}]
    return g.bytes()


def test_a_person_has_a_face_that_acts_on_the_body_of_a_rigger(tmp_path, monkeypatch):
    theirs, its = other()
    (tmp_path / "body.glb").write_bytes(rig("person"))
    (tmp_path / "near.glb").write_bytes(as_glb(theirs))
    told = []

    def found(s, where=None):
        if where is None:
            return its
        low = s.points[s.bones.argmax(1) == s.bones[np.argmax(s.points[:, 2])].argmax()]  # the head of the stand-in, whatever its bone is called
        k = float(np.ptp(low[:, 2])) / (2.2 * its.wide)
        at = (its.at - its.at[1]) * k + [np.median(low[:, 0]), low[:, 1].min(), np.percentile(low[:, 2], 45)]
        told.append(where)
        return marks.Marks(at, its.sure, its.wide * k, its.pixels, its.view)

    monkeypatch.setattr(marks, "found", found)
    done = job(tmp_path, "person", [["mesh", "body.glb"], ["near", "near.glb"]], form("person", limits={"triangles": 40000, "picture": 512}))
    assert done["ok"], done
    path = tmp_path / "out" / "figure.glb"
    m = measure(path, "files")
    assert m["triangles"] <= 40000 and told and abs(float(m["extent"][2]) - 1.68) < .25
    g = Glb.read(path)
    human = g.doc["extensions"]["VRMC_vrm"]["humanoid"]["humanBones"]
    assert {"leftEye", "rightEye", *bodies.NEEDED} <= set(human)
    named = {x["name"]: x for x in g.doc["meshes"]}
    assert {"body", "head", "face", "left eye", "right cornea", "lashes", "teeth", "tongue"} <= set(named)
    assert {"eyeBlinkLeft", "eyeBlinkLeft.mid", "jawOpen", "mouthFunnel"} <= set(named["face"]["extras"]["targetNames"])
    assert "jawOpen" in named["teeth"]["extras"]["targetNames"]
    card = tomllib.loads((tmp_path / "out" / "card.toml").read_text())
    eye = g.table(named["left eye"]["primitives"][0]["attributes"]["POSITION"]).astype(float) @ S.OURS.T
    assert card["eyes"]["left"][0] == "leftEye" and np.linalg.norm(eye - np.array(card["eyes"]["left"][1:]), axis=1).max() < .05
    assert card["clear"] == ["left cornea", "right cornea"]


def test_without_a_face_a_person_is_a_figure_and_says_so(tmp_path):
    (tmp_path / "body.glb").write_bytes(rig("person"))
    done = job(tmp_path, "person", [["mesh", "body.glb"]], form("person"))
    assert done["ok"] and "none that acts" in done["tools"]["face"]


def test_the_head_is_cut_out_of_a_picture_and_a_mask_is_refused(tmp_path, monkeypatch):
    im = np.full((600, 400, 3), 200, "u1")
    im[60:160, 160:240] = (180, 120, 100)
    Image.fromarray(im).save(tmp_path / "in.png")
    at = np.zeros((478, 3))
    at[:, 0], at[:, 1] = np.linspace(170, 230, 478), np.linspace(70, 150, 478)
    monkeypatch.setattr(detect, "face", lambda picture, *a, **k: at if picture.shape[0] == 600 else None)
    done = job(tmp_path, "near", [["picture", "in.png"]])
    assert done["ok"] and (done["media"]["width"], done["media"]["gives"]) == (1024, "picture")
    monkeypatch.setattr(detect, "face", lambda *a, **k: None)
    (tmp_path / "again").mkdir()
    (tmp_path / "again" / "in.png").write_bytes((tmp_path / "in.png").read_bytes())
    done = job(tmp_path / "again", "near", [["picture", "in.png"]])
    assert not done["ok"] and "upright" in done["reason"]


def test_a_small_face_is_looked_for_in_parts_of_the_picture():
    parts = list(detect._parts(1536, 896))
    assert parts[0] is None and len(parts) < 60
    for y, x in ((40, 450), (1500, 20), (700, 890)):
        assert any(abs(x - m[0]) <= s / 2 and abs(y - m[1]) <= s / 2 for m, s in (p for p in parts if p))
