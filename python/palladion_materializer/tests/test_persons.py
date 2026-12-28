"""The recipes ``near`` and ``person``. The detector is a model of 4 MB that is fetched, so here its marks are those that the plain face has: the
plain head itself, larger, turned and coloured, is what a generator is taken to have made."""

from __future__ import annotations

import json
import sys
from dataclasses import replace

import numpy as np
import pytest
from PIL import Image
from helpers import with_reader
from test_figures_made import form, rig
from test_recipes import png

from palladion_materializer import bodies, recipes
from palladion_materializer.formats.recipes import DEFAULT, FACE_LEAST
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.measure import measure
from palladion_materializer.recipes.person import detect, fit, gaze, head, make, marks, paint, plain, wears, within
from palladion_materializer.recipes.person import surface as S

if sys.version_info >= (3, 11):
    import tomllib
else:  # the materializer's Python 3.10 hosts
    import tomli as tomllib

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


def by_colour(picture, middle, side):
    """What is what in a picture, in place of the net that tells it, which is fetched: clothes are blue, and hair is a dark brown."""
    small, back = detect._cut(picture, middle, side, 0.0, 256, "nearest")
    r, g, b = np.moveaxis(small, -1, 0)
    cloth, hair = b > 1.15 * r, r > 2.2 * b
    nothing = np.ptp(small, axis=-1) < .02
    what = np.select([nothing, cloth, hair], [0, 4, 1], 3)
    return np.eye(6)[what], back


def white(surfaces, balls, middle, wide, **shapes):
    """How many points of a picture show the ball of an eye."""
    moved = [replace(s, points=s.points + sum((v * s.shapes[n] for n, v in shapes.items() if n in s.shapes), np.zeros_like(s.points))) for s in surfaces]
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


def test_a_face_of_few_triangles_shuts_its_eyes_and_keeps_its_seams(face):
    theirs, its = other()
    h = head.headed(face, theirs, its)
    inside = within.filled_in(face, h, None, fine=False)
    parts = {"body": replace(theirs, points=theirs.points + (0, 0, -3)), "head": h.rest, "face": h.face, **inside.meshes}
    for s in parts.values():
        s.bones = np.ones((len(s.points), 1))
    stays = make.held(parts, its.wide, h.lids)
    assert stays["face"].sum() > h.lids.sum() > 100 and stays["head"].any()
    for most in (FACE_LEAST, 10000):
        few = make.shared(parts, most, stays)
        assert sum(len(few[n][0]) if n in few else len(s.faces) for n, s in parts.items()) <= most and all(len(f) for f, _ in few.values())
        for n in ("head", "face"):
            assert np.isin(np.flatnonzero(stays[n]), few[n][0]).all(), n
        skin = [replace(parts[n], faces=few[n][0], uv=np.zeros((len(few[n][0]), 3, 2))) for n in ("face", "head")]
        for side in plain.SIDES:
            eye, key = its.at[[i for line in plain.LIDS[side] for i in line]].mean(0), "eyeBlink" + side.capitalize()
            assert white(skin, [inside.meshes[f"{side} eye"]], eye, .3 * its.wide, **{key: 1}) == 0
    with pytest.raises(recipes.NotMade, match="limits="):
        make.shared(parts, 1700, stays)


def test_a_person_takes_the_room_that_was_asked_for_from_the_origin_that_was():
    box = np.array([(-.3, -.1, .2), (.5, .3, 1.0)])
    of = lambda **more: make.fitted([box], {"extent": ["0.6", "0.4", "1.6"], "exact": "z", "origin": "ground", **more})  # noqa: E731
    assert of()[0] == pytest.approx(2) and np.allclose(of()[1], (0, 0, .2))
    assert of(exact="room")[0] == pytest.approx(.75) and of(exact="x")[0] == pytest.approx(.75)
    assert np.allclose(of(origin="top")[1], (0, 0, 1)) and np.allclose(of(origin="middle")[1], (0, 0, .6))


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


@with_reader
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
    monkeypatch.setattr(detect, "face", lambda picture: None)
    monkeypatch.setattr(detect, "stuffs", by_colour)
    y, x = np.mgrid[:200, :150]
    who = np.where(((x - 75) ** 2 + (y - 110) ** 2 < 55 ** 2)[..., None], np.where((x // 12 % 2)[..., None] == 1, (150, 95, 70), (60, 40, 90)), 215).astype("u1")
    for name, c in {"seen": who, "unlit": who // 2 + 40, "another": np.where(who == 215, 215, 128 + 60 * (y[..., None] // 9 % 2)).astype("u1")}.items():
        (tmp_path / f"{name}.png").write_bytes(png(c))
    pictures = [["picture", "seen.png"], ["near_picture", "seen.png"], ["unlit", "unlit.png"], ["near_unlit", "another.png"]]
    done = job(tmp_path, "person", [["mesh", "body.glb"], ["near", "near.glb"], *pictures], form("person", limits={"triangles": 40000, "picture": 512}))
    assert done["ok"], done
    whole, head = done["tools"]["picture"].split("; of the head, ")
    assert whole.startswith("of the whole, light and shade of") and "shows something else" in head  # a refusal is said, for each picture
    path = tmp_path / "out" / "figure.glb"
    m = measure(path, "files")
    assert m["triangles"] <= 40000 and told and abs(float(m["extent"][2]) - 1.68) < 2e-3
    g = Glb.read(path)
    human = g.doc["extensions"]["VRMC_vrm"]["humanoid"]["humanBones"]
    assert {"leftEye", "rightEye", *bodies.NEEDED} <= set(human)
    named = {x["name"]: x for x in g.doc["meshes"]}
    assert {"body", "neck", "head", "face", "left eye", "right cornea", "lashes", "teeth", "tongue"} <= set(named)
    assert {"eyeBlinkLeft", "eyeBlinkLeft.mid", "jawOpen", "mouthFunnel", "mouthRollOut"} <= set(named["face"]["extras"]["targetNames"])
    assert named["face"]["extras"]["halfway"]["eyeBlinkLeft.mid"] == "eyeBlinkLeft"
    assert "jawOpen" in named["teeth"]["extras"]["targetNames"]
    card = tomllib.loads((tmp_path / "out" / "card.toml").read_text())
    eye = g.table(named["left eye"]["primitives"][0]["attributes"]["POSITION"]).astype(float) @ S.OURS.T
    assert card["eyes"]["left"][0] == "leftEye" and np.linalg.norm(eye - np.array(card["eyes"]["left"][1:]), axis=1).max() < .05
    assert card["clear"] == ["left cornea", "right cornea"] and card["eyes"]["moves"] == 1  # a round eye turns as far as it is asked
    assert ("normalTexture" in g.doc["materials"][named["body"]["primitives"][0]["material"]]) and np.ptp(g.table(named["face"]["primitives"][0]["targets"][named["face"]["extras"]["targetNames"].index("mouthRollOut")]["POSITION"]), axis=0).max() > 1e-3


def test_the_line_between_lips_is_taken_from_the_picture():
    seen = plain.Face().marks_of() @ np.array([[4000.0, 0, 0], [0, 0, 1], [0, -4000, 0]]) + (400, 3200, 0)
    seen = np.concatenate([seen, np.zeros((10, 3))])
    y = seen[13, 1] + 9  # where it is dark; the marks lie above that
    im = np.full((900, 800, 3), 190, "u1")
    im[int(y) - 1:int(y) + 2] = 60
    out = gaze.lipped(im, seen)
    assert abs(out[13, 1] - y) < 2 and abs(out[14, 1] - y) < 2 and out[0, 1] == seen[0, 1]


def test_drawn_eyes_are_as_wide_as_the_picture_has_them():
    seen = plain.Face().marks_of() @ np.array([[4000.0, 0, 0], [0, 0, 1], [0, -4000, 0]]) + (400, 3200, 0)
    seen = np.concatenate([seen, np.zeros((10, 3))])
    y, x = np.mgrid[:900, :800] + .5
    im = np.broadcast_to(SKIN, (900, 800, 3)).copy()
    for side in plain.SIDES:
        at = seen[[i for line in plain.LIDS[side] for i in line], :2].mean(0)
        seen[list(plain.IRIS[side]), :2] = at + 34 * np.array([(0, 0), (1, 0), (0, 1), (-1, 0), (0, -1)])
        far = np.hypot(x - at[0], y - at[1])
        im[np.hypot((x - at[0]) / 80, (y - at[1]) / 62) < 1], im[far < 34], im[far < 14] = (238, 240, 244), (110, 70, 40), (10, 10, 10)
    out = gaze.opened(im, seen)
    for side in plain.SIDES:
        (a, b), at_ = out[[plain.LIDS[side][0][0], plain.LIDS[side][0][-1]], :2], out[plain.IRIS[side][0], :2]
        assert abs(a[1] - at_[1]) < 5 and abs(b[1] - at_[1]) < 5  # its corners as high as its middle, not on the lower lid
        assert abs(abs(a[0] - b[0]) - 160) < 8 and abs(out[plain.LIDS[side][1][4], 1] - out[plain.LIDS[side][0][4], 1] - 124) < 8
    im[:] = SKIN
    assert (gaze.opened(im, seen) == seen).all()


def test_the_skin_about_a_drawn_eye_goes_with_its_lids_evenly(face):
    room = fit.Room(face, other()[1], lambda *_: None)
    own, x = room(face.points, face.points, face.deep), face.points.copy()
    for e, eye in zip(face.eyes, room.eyes):
        bell = np.sin(np.pi * np.clip(e.t, 0, 1)) ** .7
        eye.high, eye.low = e.high + .5 * bell, e.low - .5 * bell
        x[e.on] = e.posed(eye.high, eye.low, 1)
    a, b = head._hung(face, room, x), room(x, face.points, face.deep)
    i, j = (e := S.edges(face.three))[~(head._wider(face, face.lining > .05, 10) | face.inner)[e].any(1)].T
    torn = lambda q: np.percentile(np.linalg.norm((q - own)[i] - (q - own)[j], axis=1) / np.linalg.norm(own[i] - own[j], axis=1), 99.9)  # noqa: E731
    assert torn(a) < .7 * torn(b) and np.allclose(a[face.lining > .05], b[face.lining > .05])
    held = np.linalg.norm(own - own[face.lining > .05][0], axis=1) < .02
    assert np.allclose(S.filled(np.full((len(own), 1), 5.0), held, face.mean), 5, atol=1e-3)  # it goes to what is around, and not to 0


def test_a_face_found_from_aside_alone_is_told_as_it_is_seen_from_in_front(monkeypatch):
    s, its = other(turn=0)
    last = []

    def view(*a, **k):
        last.append(S.View(*a, **k))
        return last[-1]

    monkeypatch.setattr(marks, "View", view)
    monkeypatch.setattr(detect, "face", lambda picture: None if last[-1].turn == 0 else np.c_[last[-1].pixels(its.at)[:, :2], np.zeros(478)])
    got = marks.found(s)
    assert got.view.turn == 0 and np.abs(got.pixels - got.view.pixels(its.at)[:, :2])[[1, 4, 10, 13, 152]].max() < .02 * got.view.size


def test_a_picture_is_worn_by_what_it_shows_alone():
    s, its = other(turn=0)
    view = S.View([s], its.at[1], 3 * its.wide, 300)
    its = replace(its, view=view, pixels=view.pixels(its.at)[:, :2])
    im = np.full((300, 300, 3), 90, "u1")
    im[its.view.face.reshape(300, 300) >= 0] = SKIN
    seen = np.c_[its.pixels, np.zeros(478)]
    shown, n = paint.Shown(its, im, seen, size=1024), np.tile((0.0, -1.0, 0.0), (1, 1))
    cheek = shown.v.lift(shown.v.pixels(its.at[[50]])[:, :2])[0]
    behind = cheek + (0, .004 * shown.v.size / shown.v.k, 0)  # another layer, under it by less than a fitted skin may lie beside it
    assert shown(cheek, n, own=True)[1] > .9 and shown(behind, n)[1] > .9 and shown(behind, n, own=True)[1] == 0
    end = int(its.pixels[17, 1])  # a picture that ends below the lips
    shown = paint.Shown(its, im[:end], seen, size=512)
    assert shown(cheek, n)[1] > .9 and shown(its.at[[152]], n)[1] == 0


@with_reader
def test_a_bought_head_keeps_its_own_colours():
    s, its = other(turn=0)
    view = S.View([s], its.at[1], 3 * its.wide, 300)
    its = replace(its, view=view, pixels=view.pixels(its.at)[:, :2])
    im = np.full((300, 300, 3), 90, "u1")
    im[view.face.reshape(300, 300) >= 0] = np.array(SKIN) - (40, 10, 0)
    of = {}
    for keeps in (True, False):
        h, *_ = make.faced(s, its, (im, np.c_[its.pixels, np.zeros(478)], im), lambda *_: None, False, keeps)
        of[keeps] = np.abs(np.median(h.face.colours, 0) * 255 - SKIN).max()
    assert of[True] < 2 and of[False] > 15


def test_what_is_painted_anew_goes_a_little_over_its_edge_and_not_onto_its_neighbour():
    uv = np.array([[(0, 0), (.5, 0), (.5, 1)], [(.5, 1), (0, 1), (0, 0)], [(.55, 0), (1, 0), (1, 1)], [(1, 1), (.55, 1), (.55, 0)]])
    s = S.Surface(np.array([(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1), (2, 0, 0), (3, 0, 0), (3, 0, 1), (2, 0, 1)], float), np.array([(0, 1, 2), (2, 3, 0), (4, 5, 6), (6, 7, 4)]), uv,
                  {"colour": np.full((40, 40, 3), 9, "u1")})
    im = S.painted(s, np.arange(4) < 2, np.ones((8, 3))).pictures["colour"][..., 0]
    assert (im[:, :22] == 255).all() and (im[:, 22:] == 9).all()


def test_a_relief_is_flat_where_its_bake_met_another_skin():
    relief = np.tile(np.array((128, 128, 255), "u1"), (512, 512, 1))
    relief[:, 200:204], relief[300:310, 300:310] = (153, 128, 252), (240, 128, 180)  # a crease, and a fold of cloth that was met over it
    made = S.trued(relief) / 127.5 - 1
    assert made[100, 202, 0] > .15 and np.abs(made[295:315, 295:315, :2]).max() < .25 and np.abs(made[300:310, 300:310, :2]).max() < .02


def test_glasses_are_found_taken_off_and_drawn_anew(face):
    theirs, its = other()
    of, parts = [theirs], []
    for side in plain.SIDES:
        eye = its.at[plain.IRIS[side][0]]
        t = np.linspace(-np.pi, np.pi, 97)[:-1]
        line = np.stack([eye[0] + .17 * its.wide * np.cos(t), np.full(96, its.at[4, 1] + .02 * its.wide), eye[2] + .17 * its.wide * np.sin(t)], 1)
        parts.append(wears._tube(line, .012 * its.wide, .012 * its.wide, True))
    for q in parts:
        q.pictures["colour"] = np.full((4, 4, 3), 20, "u1")
    n = np.cumsum([0, *(len(q.points) for q in (*of, *parts))])
    whole = S.Surface(np.concatenate([q.points for q in (*of, *parts)]), np.concatenate([q.faces + k for q, k in zip((*of, *parts), n)]),
                      np.concatenate([theirs.uv * (.4, 1), *(q.uv * (.4, 1) + (.55, 0) for q in parts)]), {"colour": np.concatenate([np.broadcast_to(SKIN, (16, 8, 3)), np.full((16, 8, 3), 20, "u1")], 1)})
    skin = head.Skin(whole, its).much
    worn = wears.glasses(whole, its, skin)
    assert worn is not None and (worn.which[len(theirs.faces):]).mean() > .95 and worn.which[:len(theirs.faces)].mean() < .01
    assert wears.glasses(theirs, its, head.Skin(theirs, its).much) is None
    bare = wears.off(whole, worn.which, its)
    assert bare.points[bare.faces][..., 1].min() > theirs.points[:, 1].min() - 1e-6  # nothing stands before the nose now
    frame = wears.before(replace(worn.frame, points=worn.frame.points + (0, .15 * its.wide, 0)), theirs, its)
    assert frame.points[:, 1].min() < worn.frame.points[:, 1].min() + .15 * its.wide  # one that lay in the skin comes out of it


def test_an_iris_has_no_gloss_of_its_own_and_the_white_beside_it_is_wet():
    """A flat dish with gloss mirrors a whole lamp at once: eyes that go grey as a head turns."""
    b = within.Ball(np.zeros(3), .012, np.radians(24), .4, np.array([30.0, 5, 8]), np.array([88.0, 1, 4]))
    ball, front = within.eyeball(b, 0)
    rough = ball.pictures["rough"]
    at = (ball.uv.mean(1) * len(rough)).astype(int)
    of = rough[(len(rough) - 1 - at[:, 1]).clip(0, len(rough) - 1), at[:, 0].clip(0, len(rough) - 1)] / 255
    middle = ball.points[ball.faces].mean(1)
    away = np.degrees(np.arccos(-middle[:, 1] / np.linalg.norm(middle, axis=1)))
    assert of[away < 21].min() > .97 and of[away > 29].max() < .25
    assert "rough" not in front.pictures  # its glints are those of the clear front


def test_the_arms_of_glasses_go_from_their_rims_to_the_ears():
    y = np.r_[np.linspace(.05, .30, 200), np.linspace(.42, .60, 200)]  # it doesn't begin at the rim, and lacks some in the middle and before the ear
    arm = np.stack([.5 + .1 * y, y, .04 * y], 1) + np.random.default_rng(0).normal(0, .003, (400, 3))
    parts = wears._mended(arm, np.array([.5, 0, 0]), .8, .01, 1.0)
    has = np.concatenate([q.points[:, 1] for q in parts] + [arm[:, 1]])
    assert np.diff(np.sort(np.concatenate([np.linspace(q.points[:, 1].min(), q.points[:, 1].max(), 50) for q in parts] + [arm[:, 1]]))).max() < .03
    assert has.min() < .01 and .78 < has.max() < .83
    for q in parts:
        assert np.abs(q.points - np.stack([.5 + .1 * q.points[:, 1], q.points[:, 1], .04 * q.points[:, 1]], 1)).max() < .02
    straight = wears._mended(arm * (0, 1, 0) + (.5, 0, 0), np.array([.5, 0, 0]), .8, .01, 1.0)  # one that goes straight back is as thick
    assert straight and all(np.ptp(q.points[:, k]) > .015 for q in straight for k in (0, 2))
    assert not wears._mended(arm[:20], np.array([.5, 0, 0]), .8, .01, 1.0)  # of a mesh's arm there is too little to go by


def test_hairs_are_combed_and_a_stuff_is_strewn_without_its_square():
    rng = np.random.default_rng(0)
    square = rng.normal(size=(90, 90))
    a, b = rng.uniform(-500, 500, (2, 20000))
    got = paint._strewn(square, a, b)
    assert abs(got.std() - 1) < .1 and abs(np.corrcoef(got, paint._strewn(square, a + 180, b))[0, 1]) < .2
    s, its = other()
    hair = wears._tube(its.at[1] + np.outer(np.linspace(0, 1, 40), (0, -.4, .1)) * its.wide, .004 * its.wide, .004 * its.wide, False)
    both = S.Surface(np.concatenate([s.points, hair.points]), np.concatenate([s.faces, hair.faces + len(s.points)]), np.concatenate([s.uv, hair.uv]), s.pictures)
    combed = S.combed(both, its.wide)
    assert combed.points[combed.faces][..., 1].min() > s.points[:, 1].min() - 1e-6 and len(combed.faces) > .98 * len(s.faces)


def test_a_shell_of_hair_that_frays_at_its_rim_is_no_loose_hair():
    n, m, thick = 360, 24, .012
    way, down = (v.ravel() for v in np.meshgrid(np.arange(n), np.arange(m), indexing="ij"))
    k = way * m + down
    on = (down < m - 1) & ~((way % 4 < 2) & (down > m - 7) & (down % 4 < 2))  # holes along its rim, and what is left between them is as thin as a lock
    p = lambda r: np.stack([r * np.cos(way / n * 2 * np.pi), r * np.sin(way / n * 2 * np.pi), -.006 * down], 1)  # noqa: E731
    quads = np.stack([k, k + 1, (k + m) % (n * m) + 1, (k + m) % (n * m)], 1)[on]
    e = np.concatenate([quads[:, [i, (i + 1) % 4]] for i in range(4)])
    key = lambda a, b: a * n * m + b  # noqa: E731
    e = e[~np.isin(key(e[:, 0], e[:, 1]), key(e[:, 1], e[:, 0]))]  # its sides
    f = plain.three(np.concatenate([quads, quads[:, ::-1] + n * m, np.stack([e[:, 1], e[:, 0], e[:, 0] + n * m, e[:, 1] + n * m], 1)]))
    shell = S.Surface(np.concatenate([p(.5), p(.5 - thick)]), f, np.zeros((len(f), 3, 2)), {"colour": np.zeros((16, 16, 3), "u1")})
    assert S.tubes(shell, 1.0, np.ones(len(shell.points), bool), .03)[0].mean() > .1  # it is taken for hairs
    assert len(S.combed(shell, 1.0).faces) == len(shell.faces)
    strand = wears._tube(np.array([.495, 0, 0]) + np.outer(np.linspace(0, 1, 40), (.4, 0, .1)), .004, .004, False)
    both = S.Surface(np.concatenate([shell.points, strand.points]), np.concatenate([f, strand.faces + len(shell.points)]), np.concatenate([shell.uv, strand.uv]), shell.pictures)
    left = S.combed(both, 1.0)
    assert left.points[left.faces][..., 0].max() < .51 and len(left.faces) == len(shell.faces)


def test_a_head_that_has_nothing_to_lay_a_face_on_is_said(face, monkeypatch):
    s, its = other()
    away = S.Surface(s.points + (0, its.wide, 0), s.faces, s.uv, s.pictures)
    with pytest.raises(S.Nothing, match="no skin where its picture shows a face"):
        head.headed(face, away, its)
    monkeypatch.setattr(head, "seen", lambda points, faces, ways: np.zeros(len(points)))
    with pytest.raises(S.Nothing, match="look inwards"):
        head.headed(face, s, its)


def test_without_a_face_a_person_is_a_figure_and_says_so(tmp_path):
    (tmp_path / "body.glb").write_bytes(rig("person"))
    done = job(tmp_path, "person", [["mesh", "body.glb"]], form("person"))
    assert done["ok"] and "none that acts" in done["tools"]["face"]


@pytest.mark.parametrize("colours, laid", [("picture", ["mesh", "picture", "unlit"]), ("own", ["mesh"]), ("led", ["mesh"])])
def test_without_a_face_a_person_keeps_the_colours_that_were_asked_for(tmp_path, monkeypatch, colours, laid):
    """The figure lays a picture on whatever is given one."""
    given = []
    monkeypatch.setattr(make.figure, "make", lambda job: given.extend(r for r, _ in job.inputs) or {"main": "x", "files": [], "tools": {}})
    job = recipes.Job(tmp_path, {"colours": colours}, form("person"), tuple((r, tmp_path / r) for r in ("mesh", "picture", "unlit")))
    assert "none that acts" in make.make(job)["tools"]["face"] and given == laid


def test_where_nothing_runs_the_detector_a_person_is_refused_with_the_reason(monkeypatch):
    def none(name):
        raise detect.PackageNotFoundError(name)

    monkeypatch.setattr(detect, "version", none)
    with pytest.raises(recipes.NotMade, match="Python 3.11 or later"):
        detect.reader()


@with_reader
def test_the_head_is_cut_out_of_a_picture_and_a_mask_is_refused(tmp_path, monkeypatch):
    im = np.full((600, 400, 3), 200, "u1")
    im[60:160, 160:240] = (180, 120, 100)
    Image.fromarray(im).save(tmp_path / "in.png")
    at = np.zeros((478, 3))
    at[:, 0], at[:, 1] = np.linspace(170, 230, 478), np.linspace(70, 150, 478)
    monkeypatch.setattr(detect, "face", lambda picture, *a, **k: at if picture.shape[0] == 600 else None)
    done = job(tmp_path, "near", [["picture", "in.png"]])
    assert done["ok"] and (done["media"]["width"], done["media"]["gives"]) == (1024, "picture")
    im[:] = (255, 0, 0)  # past its edge the ground goes on, however wide it is asked
    for wide, ok in (("0", False), ("400", True)):
        (tmp_path / wide).mkdir()
        Image.fromarray(im).save(tmp_path / wide / "in.png")
        done = job(tmp_path / wide, "near", [["picture", "in.png"]], wide=wide)
        assert done["ok"] is ok and (ok or "wide is 0" in done["reason"])
    assert (np.asarray(Image.open(tmp_path / "400" / "out" / "head.png")) == (255, 0, 0)).all()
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
