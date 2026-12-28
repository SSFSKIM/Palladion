"""Bodies that act: their stand-ins, and the recipe ``figure`` on what a rigger gives, nameless and in disorder."""

from __future__ import annotations

import json
import sys
from types import SimpleNamespace

import numpy as np
import pytest

from palladion_materializer import bodies, recipes, standin_figures
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes import bake, bones, matter
from palladion_materializer.recipes import figure as made
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.measure import measure
from palladion_materializer.standins import standin

if sys.version_info >= (3, 11):
    import tomllib
else:  # the materializer's Python 3.10 hosts
    import tomli as tomllib

SIZE = {"person": ("0.924", "0.37", "1.68"), "upright": ("0.36", "0.24", "0.6"), "four-legged": ("0.33", "1.4", "1"), "bird": ("0.4", "0.8", "0.95"), "songbird": ("0.07", "0.168", "0.14"),
        "fish": ("0.25", "1", "0.4"), "snake": ("0.15", "1", "0.1")}


def form(body, **more):
    return {"extent": list(SIZE[body]), "exact": "z", "origin": "ground", "front": "-y", "card": body, "parts": [{"name": "it"}], "limits": {"triangles": 60000, "picture": 1024}, **more}


def rig(body, seed=0, *, root=None, doubles=3, stray=True, spoil=None, of=None) -> bytes:
    """A stand-in as an automatic rigger would give it: bones without names in any order, some there twice, some that move nothing, another one at
    the root, weights on the wrong bone, no shapes and nothing that says it is a person."""
    rng = np.random.default_rng(seed)
    b = of or standin_figures.standing(form(body))
    names = [n for n in b.bones if n not in ("leftEye", "rightEye")]
    parents = {n: b.bones[n][0] for n in names}
    at = {n: np.array(b.bones[n][1]) for n in names}
    swap = {"leftEye": "head", "rightEye": "head"}
    turned = {}
    if spoil:
        spoil(names, parents, at, swap)
    if root:
        way = [root]
        while parents[way[-1]]:
            way.append(parents[way[-1]])
        for below, above in zip(way, way[1:]):
            parents[above] = below
        parents[root] = None
        # A bone moves the stretch that begins at it, and between this root and the hips that is now the one on their side.
        swap |= {f"stretch {b}": b for b in way}
        turned = {above: f"stretch {below}" for below, above in zip(way, way[1:])}
    for k, n in enumerate(rng.choice(names, doubles, replace=False)):
        parents[f"twice {k}"], at[f"twice {k}"] = n, at[n] + rng.normal(size=3) * 1e-3
        names.append(f"twice {k}")
    first = next(n for n in names if parents[n] is None)
    names.append("ground")
    parents["ground"], parents[first], at["ground"] = None, "ground", np.zeros(3)
    order = [names[i] for i in rng.permutation(len(names))]
    number = {n: i for i, n in enumerate(order)}
    points, faces, rows = [], [], []
    for s in b.skins.values():
        faces += [tuple(i + len(points) for i in f) for f in s.faces]
        points += s.points
        rows += s.weights
    p = np.array(points)
    weights = np.zeros((len(p), len(order)))
    for i, w in enumerate(rows):
        for n, v in w.items():
            n = turned.get(n, n)
            while n in swap:
                n = swap[n]
            weights[i, number[n]] += v
    for k in range(doubles):  # half of what a bone moves is on its twin
        n = parents[f"twice {k}"]
        weights[::2, number[f"twice {k}"]], weights[::2, number[n]] = weights[::2, number[n]].copy(), 0
    if stray:  # what is highest goes a little with what is lowest
        top, low = np.argsort(p[:, 2])[-12:], weights[np.argmin(p[:, 2])].argmax()
        weights[top] *= 0.4
        weights[top, low] += 0.6
    g = Glb({"asset": {"version": "2.0"}, "scene": 0, "nodes": [], "accessors": [], "bufferViews": [], "materials": [{"name": "all"}]}, b"")
    to = made.GLTF
    share = np.argsort(-weights, 1)[:, :4]
    prim = {"attributes": {"POSITION": g.put((p @ to.T).astype("<f4")), "JOINTS_0": g.put(share.astype("<u2")), "WEIGHTS_0": g.put(np.take_along_axis(weights, share, 1).astype("<f4"))},
            "indices": g.put(np.array(faces, "<u4").ravel(), corners=True), "material": 0}
    back = np.repeat(np.eye(4)[None], len(order), 0)
    for i, n in enumerate(order):
        here = to @ at[n]
        back[i, :3, 3] = -here
        g.doc["nodes"].append({"name": f"bone {i}", "translation": (here - (to @ at[parents[n]] if parents[n] else 0)).tolist()})
    for n in order:
        if parents[n]:
            g.doc["nodes"][number[parents[n]]].setdefault("children", []).append(number[n])
    g.doc["accessors"].append({"bufferView": g.hold(back.transpose(0, 2, 1).astype("<f4").tobytes()), "componentType": 5126, "count": len(order), "type": "MAT4"})
    g.doc["skins"] = [{"joints": list(range(len(order))), "inverseBindMatrices": len(g.doc["accessors"]) - 1}]
    g.doc["meshes"] = [{"primitives": [prim]}]
    g.doc["nodes"].append({"mesh": 0, "skin": 0})
    g.doc["scenes"] = [{"nodes": [number["ground"], len(order)]}]
    return g.bytes()


def run(tmp_path, data, body, **more):
    (tmp_path / "in.glb").write_bytes(data)
    parameters = more.pop("parameters", {})
    (tmp_path / "job.json").write_text(json.dumps({"recipe": {"name": "figure", "version": DEFAULT["figure"].version, "parameters": {"body": body, **parameters}},
                                                   "form": form(body, **more), "inputs": [["mesh", "in.glb"]]}))
    return recipes.run(tmp_path)


def places(path):
    g = Glb.read(path)
    return {n["name"]: made.OURS @ m[:3, 3] for i, n, m in g.nodes() if i in g.doc["skins"][0]["joints"]}


@pytest.mark.parametrize("body", SIZE)
def test_a_stand_in_that_acts_is_its_forms_alone_and_has_its_room(tmp_path, body):
    data = standin(form(body))
    assert data == standin(form(body)) and data != standin(form(body, extent=[*SIZE[body][:2], "2"]))
    (tmp_path / "s.glb").write_bytes(data)
    media = measure(tmp_path / "s.glb")
    assert media["unread"] is None and [p["name"] for p in media["parts"]] == ["it"]
    has, room = ([float(v) for v in e] for e in (media["extent"], SIZE[body]))
    assert has[2] == pytest.approx(room[2], abs=1e-4)
    assert all(h <= r * 1.02 for h, r in zip(has, room)) and has[0] > 0.9 * room[0]
    low, _ = Glb.read(tmp_path / "s.glb").box()
    assert low[1] == pytest.approx(0, abs=1e-5)
    assert Glb.read(tmp_path / "s.glb").box()[1][1] == pytest.approx(room[2], abs=1e-4)


@pytest.mark.parametrize("extent, exact", [(("0.5", "0.37", "1.68"), "room"), (("0.9", "0.1", "1.68"), "room"), (("1.2", "0.37", "1.68"), "x"), (("0.924", "0.6", "1.68"), "y")])
def test_a_persons_stand_in_is_scaled_evenly_to_what_is_to_be_met(tmp_path, extent, exact):
    (tmp_path / "s.glb").write_bytes(standin(form("person", extent=list(extent), exact=exact, origin="top")))
    low, high = Glb.read(tmp_path / "s.glb").box()
    has, room = (high - low)[[0, 2, 1]], np.array(extent, float)
    if exact == "room":
        assert (has <= room + 1e-4).all() and np.isclose(has, room, atol=1e-4).any()
    else:
        assert has["xyz".index(exact)] == pytest.approx(room["xyz".index(exact)], abs=1e-4)
    assert high[1] == pytest.approx(0, abs=1e-4)


def test_a_persons_stand_in_has_every_bone_and_says_every_expression(tmp_path):
    (tmp_path / "s.glb").write_bytes(standin(form("person")))
    doc = Glb.read(tmp_path / "s.glb").doc
    vrm = doc["extensions"]["VRMC_vrm"]
    assert set(vrm["humanoid"]["humanBones"]) == set(bodies.HUMAN)
    for name, bone in vrm["humanoid"]["humanBones"].items():
        above = next((n["name"] for n in doc["nodes"] if bone["node"] in n.get("children", ())), None)
        assert doc["nodes"][bone["node"]]["name"] == name and above == bodies.HUMAN[name]
    assert {"aa", "ih", "ou", "ee", "oh", "happy", "angry", "sad", "surprised", "relaxed", "blink", "blinkLeft", "blinkRight"} == set(vrm["expressions"]["preset"])
    shapes = doc["meshes"][0]["extras"]["targetNames"]
    assert all(len(p["targets"]) == len(shapes) for p in doc["meshes"][0]["primitives"])
    assert all(b["index"] < len(shapes) for e in vrm["expressions"]["preset"].values() for b in e["morphTargetBinds"])


def test_a_stand_in_stands_where_its_origin_is_said_to_be(tmp_path):
    for origin, low in (("middle", -0.84), ("top", -1.68)):
        (tmp_path / "s.glb").write_bytes(standin(form("person", origin=origin)))
        assert Glb.read(tmp_path / "s.glb").box()[0][1] == pytest.approx(low, abs=1e-4)
    hook = {"name": "badge", "box": [["0.08", "-0.1", "1.3"]] * 2}
    (tmp_path / "s.glb").write_bytes(standin(form("person", parts=[{"name": "it"}, hook])))
    at = {n.get("name"): made.OURS @ m[:3, 3] for _, n, m in Glb.read(tmp_path / "s.glb").nodes()}
    assert at["badge"] == pytest.approx((0.08, -0.1, 1.3))


@pytest.mark.parametrize("body, root", [("person", None), ("person", "chest"), ("upright", None), ("four-legged", None), ("four-legged", "spine 3"), ("bird", None), ("bird", "neck 1"), ("fish", None), ("fish", "head"),
                                        ("snake", "tail 6")])
def test_bones_without_names_are_named_by_where_they_are(tmp_path, body, root):
    done = run(tmp_path, rig(body, seed=len(body), root=root), body)
    assert done["ok"], done
    want = {n: np.array(p) for n, (_, p) in standin_figures.standing(form(body)).bones.items() if "Eye" not in n}
    has = places(tmp_path / "out/figure.glb")
    if root is None:
        assert set(has) == set(want)
        far = {n: np.linalg.norm(has[n] - want[n]) / max(map(float, SIZE[body])) for n in want}
        assert max(far.values()) < 5e-3, max(far, key=far.get)
    else:  # one joint fewer: the hips are where the root wasn't
        assert {n for n in want if "eg" in n or "Hand" in n or "fin" in n or n in ("hips", "head")} <= set(has) and abs(len(has) - len(want)) < 3
    assert [f["role"] for f in done["files"]] == ["model", "card"]  # of a person: where the features are of a face that has no bones for them


def test_stray_weights_are_cleared_and_a_bone_moves_what_is_its_own(tmp_path):
    done = run(tmp_path, rig("person"), "person")
    assert "points taken" in done["tools"]["bones"]
    g = Glb.read(tmp_path / "out/figure.glb")
    p = g.doc["meshes"][0]["primitives"][0]["attributes"]
    points, joints, weights = g.table(p["POSITION"]) @ made.OURS.T, g.table(p["JOINTS_0"]), g.table(p["WEIGHTS_0"])
    names = [n["name"] for n in g.doc["nodes"]]
    head = (joints == names.index("head")) * weights
    assert (head.sum(1)[points[:, 2] > 1.6] > 0.99).all()
    assert np.allclose(weights.sum(1), 1, atol=1e-5)
    assert set(g.doc["extensions"]["VRMC_vrm"]["humanoid"]["humanBones"]) == set(bodies.HUMAN) - {"leftEye", "rightEye"}


@pytest.mark.parametrize("body", ["person", "bird"])
def test_what_is_made_has_its_origin_and_its_places_where_its_stand_in_has_them(tmp_path, body):
    own = {"origin": "part:hook", "parts": [{"name": "it"}, *({"name": n, "box": [list(p)] * 2} for n, p in (("hook", ("0.05", "-0.1", "0.8")), ("badge", ("0.08", "-0.1", "0.6"))))]}
    done = run(tmp_path, rig(body), body, **own)
    assert done["ok"], done
    (tmp_path / "s.glb").write_bytes(standin(form(body, **own)))
    has, stands = ({n["name"]: made.OURS @ m[:3, 3] for _, n, m in Glb.read(p).nodes()} for p in (tmp_path / "out/figure.glb", tmp_path / "s.glb"))
    for name in ("hook", "badge", "hips", "head"):
        assert has[name] == pytest.approx(stands[name], abs=5e-3), name
    assert has["hook"] == pytest.approx((0, 0, 0)) and Glb.read(tmp_path / "out/figure.glb").box()[0][1] == pytest.approx(-0.8, abs=1e-4)


def test_what_is_mirrored_and_stretched_shows_its_front(tmp_path):
    (tmp_path / "rig.glb").write_bytes(rig("bird"))
    g = Glb.read(tmp_path / "rig.glb")
    ball = standin_figures.Body({"b": (None, (0.0, 0.0, 0.0))})
    ball.ball((0.0, 0.0, 0.0), (0.05, 0.05, 0.05), "b")
    p, f = np.array(ball.skin().points), np.array(ball.skin().faces)
    way = p / np.linalg.norm(p, axis=1, keepdims=True)
    along = np.cross(way, (0.3, 0.8, 0.2))
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    at = {"POSITION": g.put(p.astype("<f4")), "NORMAL": g.put(way.astype("<f4")), "TANGENT": g.put(np.c_[along, np.ones(len(p))].astype("<f4"))}
    g.doc["meshes"].append({"primitives": [{"attributes": at, "indices": g.put(f.astype("<u4").ravel(), corners=True), "material": 0}]})
    g.doc["nodes"].append({"name": "eye", "mesh": 1, "scale": [-1, 2, 1], "rotation": [0, 0, 0.3826834, 0.9238795], "translation": [0, 0.5, 0]})
    g.doc["scenes"][0]["nodes"].append(len(g.doc["nodes"]) - 1)
    assert run(tmp_path, g.bytes(), "bird")["ok"]
    g = Glb.read(tmp_path / "out/figure.glb")
    q = next(m for m in g.doc["meshes"] if m["name"] == "eye")["primitives"][0]
    points, up, tangent, faces = (g.table(i).astype(float) for i in (q["attributes"]["POSITION"], q["attributes"]["NORMAL"], q["attributes"]["TANGENT"], q["indices"]))
    faces = faces.astype(int).reshape(-1, 3)
    fronts = np.cross(points[faces[:, 1]] - points[faces[:, 0]], points[faces[:, 2]] - points[faces[:, 0]])
    fronts /= np.maximum(np.linalg.norm(fronts, axis=1, keepdims=True), 1e-12)
    assert np.einsum("ij,ij->i", fronts, points[faces].mean(1) - points.mean(0)).min() > -1e-6
    assert np.median(np.einsum("ij,ij->i", fronts, up[faces].mean(1))) > 0.98
    assert np.abs(np.einsum("ij,ij->i", up, tangent[:, :3])).max() < 1e-5 and (tangent[:, 3] == -1).all()


@pytest.mark.parametrize("body", ["four-legged", "bird", "fish", "snake"])
def test_what_is_made_and_its_stand_in_have_one_card_with_its_own_places(tmp_path, body):
    done = run(tmp_path, rig(body), body)
    assert done["ok"], done
    card, stands = tomllib.loads((tmp_path / "out/card.toml").read_text()), standin_figures.card(form(body))
    assert {k: set(v) for k, v in card.items() if isinstance(v, dict)} == {k: set(v) for k, v in stands.items() if isinstance(v, dict)}
    size = max(map(float, SIZE[body]))
    for table in ("places", "eyes"):
        for name, (bone, *at) in ((n, v) for n, v in stands[table].items() if n != "reach"):
            assert (card[table][name][0] == bone or name in ("back", "belly")) and np.linalg.norm(np.subtract(card[table][name][1:], at)) < 0.09 * size, name


def _animal(tmp_path, body, winged=False, *, mirrored=False, linked=False):
    """An author's file, through the card's GLB reader and writer. The rigger guesses both eyes go with a foot."""
    from palladion_materializer.card.bones import Solid, welded

    b = held_out(body) if winged else standin_figures.standing(form(body))
    b.skins.pop("eyes", None)
    b.skins.pop("iris", None)
    g = Glb.read(_written(tmp_path / "rig.glb", rig(body, of=b, stray=False)))
    a = g.doc["meshes"][0]["primitives"][0]["attributes"]
    names = [n["name"] for n in g.doc["nodes"][:-1]]
    above = {c: i for i, n in enumerate(g.doc["nodes"]) for c in n.get("children", ())}
    parents = [above.get(i, -1) for i in range(len(names))]
    at = {i: m[:3, 3] for i, _, m in g.nodes()}
    joints = [at[i] for i in range(len(names))]
    indexes, shares = (g.table(a.pop(k)) for k in ("JOINTS_0", "WEIGHTS_0"))
    g.doc.pop("skins")
    g.doc["nodes"] = [{"name": "body", "mesh": 0}]
    g.doc["scenes"] = [{"nodes": [0, 1, 2]}]
    # Small enough to be specks, inside the skull, and with a seam (the last point repeats the first).
    p = np.array([[1, 0, 0], [0, 1, 0], [-1, 0, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1], [1, 0, 0]], "f4")
    f = np.array([[i, (i + 1) % 4, 4] for i in range(4)] + [[(i + 1) % 4, i or 6, 5] for i in range(4)], "u2")
    for i, (name, sign) in enumerate((("eye.l", 1), ("eye.r", -1)), 1):
        g.doc["nodes"].append({"name": name, "mesh": i, "scale": [0.002] * 3, "translation": [sign * 0.02, 0.9, 0.18 if winged else 0.5]})
        g.doc["materials"].append({"name": f"iris {i}", "pbrMetallicRoughness": {"baseColorFactor": [0.4 * i, 0.1, 0.3, 1]}})
        eyes = {"POSITION": g.put(p), "TEXCOORD_0": g.put((p[:, :2] + 1) / 2)}
        g.doc["meshes"].append({"primitives": [{"attributes": eyes, "indices": g.put(f.ravel(), corners=True), "material": i}]})
    if linked:
        g.doc["nodes"][2]["mesh"] = 1
        g.doc["meshes"].pop()
    if mirrored:
        g.doc["nodes"][2]["scale"][0] *= -1
        # Reverse the local x-axis without moving the stood body relative to its bones.
        g.doc["nodes"][0]["scale"] = [-1, 1, 1]
        a["POSITION"] = g.put((g.table(a["POSITION"]) * [-1, 1, 1]).astype("f4"))
        a["_COAT_COMB"] = g.put(np.tile(np.array([1, 0, 0], "f4"), (len(indexes), 1)))
        q = g.doc["meshes"][0]["primitives"][0]
        q["indices"] = g.put(g.table(q["indices"]).reshape(-1, 3)[:, ::-1].ravel(), corners=True)
    g.compact()
    solid = Solid(g.bytes())
    _, _, source = welded(solid.points, solid.faces)
    w = np.zeros((len(solid.points), len(names)))
    for node, _, _, rows in solid.parts:
        if node:
            w[rows, int(indexes[g.table(a["POSITION"])[:, 1].argmin(), 0])] = 1
        else:
            np.add.at(w[rows], (np.arange(len(indexes))[:, None], indexes), shares)
    _, first = np.unique(source, return_index=True)
    return solid.boned(names, parents, joints, w[first][source], None)


@pytest.mark.parametrize("body", ["four-legged", "bird", "upright"])
def test_a_pair_of_eyes_has_its_own_turn_even_after_thinning_and_opening_wings(tmp_path, body):
    winged = body == "bird"
    data = _animal(tmp_path, body, winged)
    before = list(Glb.read(_written(tmp_path / "boned.glb", data)).drawn())
    limit = sum(len(d.faces) for d in before) * 3 // 4
    more = dict(extent=list(WINGED[body]), wings=2, parameters={"wings": 2}) if winged else {}
    done = run(tmp_path, data, body, limits={"triangles": limit, "picture": 128}, **more)
    assert done["ok"] and done["media"]["triangles"] <= limit, done
    card = tomllib.loads((tmp_path / "out/card.toml").read_text())
    path = tmp_path / "out/figure.glb"
    g = Glb.read(path)
    at = places(path)
    assert {d.part for d in g.drawn()} == {"body", "eye.l", "eye.r"}
    head = next(n for n in g.doc["nodes"] if n.get("name") == "head")
    for i, side in enumerate(("left", "right"), 1):
        name = card["eyes"]["bone"].replace("*", side)
        assert 15 <= card["eyes"]["reach"][0] <= 35
        eye = next(d for d in g.drawn() if d.part == "eye." + side[0])
        a = eye.primitive["attributes"]
        joint = g.table(a["JOINTS_0"])[:, 0]
        assert (joint == joint[0]).all() and (g.table(a["WEIGHTS_0"]) == [1, 0, 0, 0]).all()
        bone = g.doc["skins"][0]["joints"][joint[0]]
        assert bone in head["children"] and g.doc["nodes"][bone]["name"] == name
        assert at[name] == pytest.approx((eye.points.max(0) + eye.points.min(0)) / 2 @ made.OURS.T, abs=3e-6)
        assert len(eye.faces) == 8 and g.table(a["TEXCOORD_0"]).shape == (7, 2)
        assert g.doc["materials"][eye.primitive["material"]]["name"] == f"iris {i}"
    if winged:
        assert "wings open" in card["own"]


@pytest.mark.parametrize("linked", [False, True])
def test_a_mirrored_eye_and_coat_keep_their_front_through_the_card(tmp_path, linked):
    done = run(tmp_path, _animal(tmp_path, "four-legged", mirrored=True, linked=linked), "four-legged")
    assert done["ok"], done
    g = Glb.read(tmp_path / "out/figure.glb")
    body, left, right = g.drawn()
    comb = g.table(body.primitive["attributes"]["_COAT_COMB"])
    assert np.allclose(comb, [-1, 0, 0])
    for eye in (left, right):
        a, b, c = eye.points[eye.faces].transpose(1, 0, 2)
        assert (np.einsum("ij,ij->i", np.cross(b - a, c - a), a - eye.points.mean(0)) > 0).all()
    assert left.points[:, 0].mean() > 0 > right.points[:, 0].mean()


@pytest.mark.parametrize("winged", [False, True])
def test_a_coat_follows_the_points_and_their_units(tmp_path, winged):
    body = "bird" if winged else "four-legged"
    data = _animal(tmp_path, body, winged)
    g = Glb.read(_written(tmp_path / "boned.glb", data))
    mesh = g.doc["meshes"][0]
    a = mesh["primitives"][0]["attributes"]
    p = g.table(a["POSITION"])
    index = np.arange(len(p))
    a["NORMAL"] = g.put(np.tile(np.array([0, 0, -1], "f4"), (len(p), 1)))
    a["_COAT_COMB"] = g.put(np.tile(np.array([0, 0, -127], "i1"), (len(p), 1)))
    a["_COAT_LENGTH"] = g.put((0.03 + p[:, 1] * 0.01).astype("f4"))
    a["_COAT_LEAN"] = g.put((p[:, 1] * 0.3).astype("f4"))
    a["_COAT_WHERE"] = g.put((index % 256).astype("u1"))
    a["_COAT_COLOR"] = g.put(np.c_[index % 256, index % 7, index % 13].astype("u1"))
    a["_COAT_TIP"] = g.put(np.abs(p))
    a["_SOURCE"] = g.put(index.astype("u2"))
    for name in ("_COAT_WHERE", "_COAT_COLOR", "_COAT_COMB"):
        g.doc["accessors"][a[name]]["normalized"] = True
    mesh["extras"] = {"coat": {"many": 99000, "radius": 0.002, "whiskers": [{"length": 0.07, "curl": 0.03, "curls": 4}]}}
    limit = sum(len(d.faces) for d in g.drawn()) * 3 // 4
    more = dict(wings=2, parameters={"wings": 2}) if winged else {"parameters": {"turned": "15"}}
    done = run(tmp_path, g.bytes(), body, extent=["1", "1", "0.24"], limits={"triangles": limit, "picture": 128}, **more)
    assert done["ok"], done
    out = Glb.read(tmp_path / "out/figure.glb")
    m = next(m for m in out.doc["meshes"] if m["name"] == "body")
    table = {k: out.table(v) for k, v in m["primitives"][0]["attributes"].items()}
    source = table["_SOURCE"].ravel()
    assert len(np.unique(source)) < len(p)
    for k in ("_COAT_WHERE", "_COAT_COLOR", "_COAT_LEAN", "_COAT_TIP"):
        np.testing.assert_allclose(table[k], g.table(a[k])[source], atol=1e-7)
    np.testing.assert_allclose(table["_COAT_COMB"], table["NORMAL"], atol=1e-6)
    # The eyes and body have the same scale, even when the wings have been laid flat and all of it fitted twice.
    eye = next(d for d in out.drawn() if d.part == "eye.l")
    scale = np.linalg.norm(eye.points[0] - eye.points[2]) / 0.004
    np.testing.assert_allclose(table["_COAT_LENGTH"], scale * g.table(a["_COAT_LENGTH"])[source], rtol=2e-5)
    coat = m["extras"]["coat"]
    assert coat["many"] == 99000 and coat["radius"] == pytest.approx(0.002 * scale, rel=2e-5)
    assert coat["whiskers"][0] == pytest.approx({"length": 0.07 * scale, "curl": 0.03 * scale, "curls": 4}, rel=2e-5)


def test_a_new_layout_keeps_an_unknown_attribute_and_turns_the_comb_without_eye_nodes(tmp_path):
    g = Glb.read(_written(tmp_path / "rig.glb", rig("bird")))
    a = g.doc["meshes"][0]["primitives"][0]["attributes"]
    count = len(g.table(a["POSITION"]))
    a["_COAT_COMB"] = g.put(np.tile(np.array([0, 0, 1], "f4"), (count, 1)))
    a["_MARK"] = g.put((np.arange(count) % 256).astype("u1"))
    # Byte matrices have padding after each column, not only after each row.
    rows = np.tile(np.array([1, 2, 3, 0, 4, 5, 6, 0, 7, 8, 9, 0], "u1"), (count, 1))
    a["_FRAME"] = len(g.doc["accessors"])
    g.doc["accessors"].append({"bufferView": g.hold(rows.tobytes(), 34962), "type": "MAT3", "count": count, "componentType": 5121})
    g.doc["accessors"][a["_MARK"]]["normalized"] = True
    a["_SOURCE"] = g.put(np.arange(count, dtype="u2"))
    done = run(tmp_path, g.bytes(), "bird", parameters={"turned": "15"}, limits={"triangles": 5000, "picture": 128})
    assert done["ok"] and "thinned" in done["tools"], done
    out = Glb.read(tmp_path / "out/figure.glb")
    attrs = out.doc["meshes"][0]["primitives"][0]["attributes"]
    mark = out.doc["accessors"][attrs["_MARK"]]
    assert mark["componentType"] == 5121 and mark["normalized"]
    assert np.all(out.table(attrs["_FRAME"]) == np.arange(1, 10))
    frame = out.doc["accessors"][attrs["_FRAME"]]
    assert g.view(g.doc["accessors"][a["_FRAME"]]["bufferView"])[:12] * frame["count"] == out.view(frame["bufferView"])
    np.testing.assert_allclose(out.table(attrs["_MARK"]), out.table(attrs["_SOURCE"]) % 256 / 255)
    angle = np.radians(15)
    expected = np.array([-np.sin(angle), 0, np.cos(angle)])
    assert np.max(np.abs(out.table(attrs["_COAT_COMB"]) - expected)) < 1e-6
    assert tomllib.loads((tmp_path / "out/card.toml").read_text())["eyes"]["left"][0] == "head"


def test_a_comb_with_no_negative_direction_is_refused_by_name(tmp_path):
    g = Glb.read(_written(tmp_path / "rig.glb", rig("bird")))
    a = g.doc["meshes"][0]["primitives"][0]["attributes"]
    a["_COAT_COMB"] = g.put(np.zeros_like(g.table(a["POSITION"]), "u1"))
    g.doc["accessors"][a["_COAT_COMB"]]["normalized"] = True
    done = run(tmp_path, g.bytes(), "bird")
    assert not done["ok"] and "_COAT_COMB" in done["reason"] and not done["unfit"]


def test_a_face_that_is_only_painted_is_found_by_its_profile(tmp_path):
    run(tmp_path, rig("person"), "person")
    card = tomllib.loads((tmp_path / "out/card.toml").read_text())
    b = standin_figures.standing(form("person"))
    assert np.linalg.norm(np.subtract(card["places"]["mouth"][1:], b.spots["mouth"])) < 0.02
    for s in ("left", "right"):
        assert np.linalg.norm(np.subtract(card["eyes"][s][1:], b.bones[f"{s}Eye"][1])[[0, 2]]) < 0.02


@pytest.mark.parametrize("origin", ["middle", "top"])
def test_one_that_lies_does_so_wherever_its_origin_is(origin):
    card, same = (standin_figures.card(form("four-legged", origin=o)) for o in ("ground", origin))
    assert card["own"] == same["own"]


def test_a_head_without_a_profile_leaves_its_face_to_the_drafted_card(tmp_path):
    crown = lambda names, parents, at, swap: at["head"].__setitem__(2, 1.6796)  # noqa: E731
    done = run(tmp_path, rig("person", spoil=crown), "person")
    assert done["ok"] and [f["role"] for f in done["files"]] == ["model"]
    held = SimpleNamespace(size=1.68, its=SimpleNamespace(names=["neck", "head"]), at=lambda b: np.zeros(3), of=lambda *names, least: np.zeros((0, 3)))
    assert made._persons(held) == {}


def test_a_hand_of_four_fingers_has_its_outer_ones(tmp_path):
    def three(names, parents, at, swap):
        for n in [n for n in names if "Little" in n]:
            names.remove(n), swap.update({n: n[: n.index("Little")] + "Hand"})

    assert run(tmp_path, rig("person", spoil=three), "person")["ok"]
    has = {n.removeprefix("left") for n in places(tmp_path / "out/figure.glb") if n.startswith("left") and n.endswith("Proximal")}
    assert has == {"ThumbProximal", "IndexProximal", "MiddleProximal", "LittleProximal"}


def test_a_snake_without_a_back_rears_not_at_all():
    b = standin_figures.standing(form("snake"))
    card = bodies.card("snake", {n: v for n, v in b.bones.items() if not n.startswith("spine")}, b.spots)
    assert card["own"]["rears"] == [] and card["own"]["coils"]


def test_a_tail_whose_last_bone_leads_no_skin_ends_where_its_skin_does():
    b = standin_figures.standing(form("four-legged"))
    names, skins = list(b.bones), list(b.skins.values())
    weights = np.array([[w.get(n, 0) for n in names] for s in skins for w in s.weights])
    two, three = names.index("tail 2"), names.index("tail 3")
    weights[:, two] += 0.6 * weights[:, three]
    weights[:, three] *= 0.4
    its = bones.Named(names, [names.index(up) if up else -1 for up, _ in b.bones.values()], np.array([p for _, p in b.bones.values()]), weights)
    end = made._spots(made.Skin(its, [SimpleNamespace(points=np.array(s.points), faces=np.array(s.faces)) for s in skins]), "four-legged")["tail's end"]
    assert end == pytest.approx(b.spots["tail's end"], abs=0.02) and np.linalg.norm(end - b.bones["tail 3"][1]) > 0.1


@pytest.mark.parametrize("body, stands", [("bird", 5.0), ("bird", -100.0), ("four-legged", 70.0), ("four-legged", 0.0), ("person", 160.0), ("fish", -100.0)])
def test_which_way_it_looks_its_bones_say_whatever_its_head_does(tmp_path, body, stands):
    """A mesh whose head is turned aside is alike on no side, and one leg may be ahead."""
    def aside(names, parents, at, swap):
        for n in [n for n in names if n.startswith(("head", "snout", "neck 2"))]:
            at[n] = at[n] + (0.06, 0.02, 0)

    g = Glb.read(_written(tmp_path / "rig.glb", rig(body, spoil=aside)))
    half = np.radians(stands) / 2
    g.doc["nodes"].append({"children": g.roots(), "rotation": [0, np.sin(half), 0, np.cos(half)]})
    g.doc["scenes"] = [{"nodes": [len(g.doc["nodes"]) - 1]}]
    done = run(tmp_path, g.bytes(), body, parameters={"faced": True, "turned": "-90" if body == "fish" else "-65"})
    assert done["ok"] and "as its bones have it" in done["tools"]["stood"], done
    has, want = places(tmp_path / "out/figure.glb"), standin_figures.standing(form(body)).bones
    for n in ("hips", "leftUpperLeg", "left hind leg 1", "left leg 1", "tail 1"):
        if n in want:
            assert has[n] == pytest.approx(want[n][1], abs=0.03), n


def test_a_rigger_that_names_its_bones_is_taken_at_its_word_but_for_the_fingers(tmp_path):
    g = Glb.read(_written(tmp_path / "s.glb", standin(form("person"))))
    want = {n["name"]: made.OURS @ m[:3, 3] for _, n, m in g.nodes() if n["name"] in bodies.HUMAN}
    other = {"leftThumb": "leftLittle", "leftLittle": "leftIndex", "leftIndex": "leftThumb"}
    for n in g.doc["nodes"]:
        if finger := next((f for f in other if n["name"].startswith(f)), None):
            n["name"] = other[finger] + n["name"].removeprefix(finger)
    assert run(tmp_path, g.bytes(), "person")["ok"]
    has = places(tmp_path / "out/figure.glb")
    assert set(has) == set(want) and all(has[n] == pytest.approx(want[n], abs=1e-4) for n in want)


def _no_head(names, parents, at, swap):
    for n in ("neck 1", "neck 2", "head", "snout 1", "left ear 1", "right ear 1"):
        names.remove(n), swap.update({n: "spine 3"})


def _one_leg(names, parents, at, swap):
    for n in ("rightUpperLeg", "rightLowerLeg", "rightFoot", "rightToes"):
        names.remove(n), swap.update({n: "hips"})


@pytest.mark.parametrize("body, spoil, why", [("four-legged", _no_head, "none goes on to its head"), ("person", _one_leg, "none reaches the ground on its right"), ("four-legged", None, "stands on 4")])
def test_what_cannot_be_named_is_said_and_makes_nothing(tmp_path, body, spoil, why):
    data = rig(body, spoil=spoil) if spoil else rig("bird")
    done = run(tmp_path, data, body)
    assert not done["ok"] and why in done["reason"] and done["unfit"] == "mesh"  # another take of the skeleton may do


@pytest.mark.parametrize("picture, factor, metal", [((255, 254, 255), 1.0, 0.0), (None, 1.0, 0.0), ((0, 90, 255), 1.0, 1.0), ((255, 254, 255), 0.3, 1.0)])
def test_what_is_all_metal_and_all_rough_said_nothing(tmp_path, picture, factor, metal):
    g = Glb.read(_written(tmp_path / "rig.glb", rig("bird")))
    pbr = {"roughnessFactor": factor}
    if picture:
        pixels = np.zeros((8, 8, 3), "u1")
        pixels[:, 4:] = picture
        g.doc["images"], g.doc["textures"] = [{"bufferView": g.hold(bake.written(pixels)), "mimeType": "image/png"}], [{"source": 0}]
        pbr["metallicRoughnessTexture"] = {"index": 0}
        p = g.doc["meshes"][0]["primitives"][0]["attributes"]
        p["TEXCOORD_0"] = g.put(np.full((g.doc["accessors"][p["POSITION"]]["count"], 2), 0.8, "<f4"))
    g.doc["materials"] = [{"pbrMetallicRoughness": pbr}]
    done = run(tmp_path, g.bytes(), "bird")
    assert done["ok"] and ("no metal" in done["tools"].get("of", "")) == (metal == 0)
    has = Glb.read(tmp_path / "out/figure.glb").doc["materials"][0]["pbrMetallicRoughness"]
    rough = 0.8 if metal == 0 else factor * picture[1] / 255
    assert has["metallicFactor"] == metal and abs(has["roughnessFactor"] - rough) < 0.001 and "metallicRoughnessTexture" not in has


@pytest.mark.parametrize("rough, metal, living, thing", [(.68, .92, 0, 1), (.86, .5, 0, 0), (.3, .95, 1, 1), (.6, .05, 1, 1)])
def test_feathers_are_no_metal_and_half_a_metal_is_none(tmp_path, rough, metal, living, thing):
    """What a picture of one value makes of a creature (``living``) and of a thing: 1 where the metal stays."""
    for alive, stays in ((True, living), (False, thing)):
        g = Glb.read(_written(tmp_path / "rig.glb", rig("bird")))
        picture = bake.written(np.tile(np.uint8([0, 255 * rough, 255 * metal]), (4, 4, 1)))
        g.doc["images"], g.doc["textures"] = [{"bufferView": g.hold(picture), "mimeType": "image/png"}], [{"source": 0}]
        p = g.doc["meshes"][0]["primitives"][0]["attributes"]
        p["TEXCOORD_0"] = g.put(np.full((g.doc["accessors"][p["POSITION"]]["count"], 2), 0.5, "<f4"))
        g.doc["materials"] = [{"pbrMetallicRoughness": {"metallicRoughnessTexture": {"index": 0}}}]
        said = matter.mended(g, alive)
        pbr = g.doc["materials"][0]["pbrMetallicRoughness"]
        assert ("of" not in said) == bool(stays) and abs(pbr["metallicFactor"] - metal * stays) < .01 and abs(pbr["roughnessFactor"] - rough) < .01
        assert "metallicRoughnessTexture" not in pbr  # one value is no picture


def _written(path, data):
    path.write_bytes(data)
    return path


def test_a_mesh_without_bones_and_an_unknown_body_are_refused(tmp_path):
    from palladion_materializer.standins import Box, boxes_glb

    assert "no bones" in run(tmp_path, boxes_glb([Box("a", (0, 0, 0), (1, 1, 1))]), "person")["reason"]
    assert "body is" in run(tmp_path, rig("bird"), "bird", parameters={"body": "table"})["reason"]


def test_a_card_as_large_as_its_figure():
    card = standin_figures.card(form("four-legged"))
    twice = bodies.scaled(card, 2)
    assert twice["places"]["nose"][1:] == pytest.approx([2 * v for v in card["places"]["nose"][1:]], abs=1e-3)
    much = lambda c, what: next(float(row.rsplit(" ", 1)[1]) for row in c["own"]["sits"] if row.startswith(what))  # noqa: E731
    assert much(twice, "hips turn.x") == much(card, "hips turn.x") and much(twice, "hips move.z") == pytest.approx(2 * much(card, "hips move.z"), abs=1e-3)  # a turn stays, a way grows
    assert bodies.scaled(card, 1) == card and tomllib.loads(bodies.toml(card)) == json.loads(json.dumps(card))


# -- wings ----------------------------------------------------------------------------------------------------
WINGED = {"bird": ("1.8", "0.8", "0.95"), "four-legged": ("3", "1.4", "1")}


def held_out(body, lifted=0.6, hangs=0.7):
    """A stand-in with wings as a picture shows them: lifted, their blades hanging, and with no bone that only says how they lie;
    and its tail swung to its left."""
    b = standin_figures.standing(form(body, extent=list(WINGED[body]), wings=2))
    for sign, side in ((1.0, "left"), (-1.0, "right")):
        root, (a, c) = np.array(b.bones[f"{side} wing 2"][1]), (sign * -lifted, -hangs)
        about_y = np.array([[np.cos(a), 0, np.sin(a)], [0, 1, 0], [-np.sin(a), 0, np.cos(a)]])
        go = about_y @ np.array([[1, 0, 0], [0, np.cos(c), -np.sin(c)], [0, np.sin(c), np.cos(c)]])
        for n in [n for n in b.bones if n.startswith(f"{side} wing")]:
            b.bones[n] = b.bones[n][0], tuple(root + go @ (np.array(b.bones[n][1]) - root))
        for s in b.skins.values():
            for i, w in enumerate(s.weights):
                if much := sum(v for n, v in w.items() if n.startswith(f"{side} wing")):
                    p = np.array(s.points[i])
                    s.points[i] = tuple(p + much * (root + go @ (p - root) - p))
        b.bones[f"{side} wing 2"] = b.bones.pop(f"{side} wing 1")[0], tuple(root)
    root, tail = np.array(b.bones["tail 1"][1]), lambda n: n.startswith("tail")
    swung = lambda p, much: tuple(p + much * (np.array([[np.cos(1.2), np.sin(1.2), 0], [-np.sin(1.2), np.cos(1.2), 0], [0, 0, 1]]) @ (p - root) - (p - root)))  # noqa: E731
    for n in filter(tail, list(b.bones)):
        b.bones[n] = b.bones[n][0], swung(np.array(b.bones[n][1]), 1)
    for s in b.skins.values():
        for i, w in enumerate(s.weights):
            s.points[i] = swung(np.array(s.points[i]), sum(v for n, v in w.items() if tail(n)))
    return b


def posed(path, card, said):
    """The points of a file by the lines of its card, as `palladion.figures` moves them."""
    g = Glb.read(path)
    at = places(path)
    above = {g.doc["nodes"][c]["name"]: n["name"] for n in g.doc["nodes"] for c in n.get("children", ()) if n["name"] in at}
    moves = {n: [np.zeros(3), np.ones(3), np.zeros(3)] for n in at}
    said = {**card.get("stands", {}), **said}
    for lines, much in [(card["always"], 1.0), *((card["own"][w], v) for w, v in said.items())]:
        for line in lines:
            bone, channel, by = line.rsplit(" ", 2)
            what, axis = channel.lstrip("~").split(".")
            for side in ("left", "right") if "*" in bone else ("",):
                sign = -1 if side == "right" and channel[0] == "~" else 1
                moves[bone.replace("*", side)][("turn", "scale", "move").index(what)]["xyz".index(axis)] += sign * float(by) * much

    def whole(n):
        (x, y, z), size, shift = moves[n]
        turn = np.eye(3)
        for k, a in ((2, z), (1, y), (0, x)):
            i, j = (k + 1) % 3, (k + 2) % 3
            r = np.eye(3)
            r[i, i], r[i, j], r[j, i], r[j, j] = np.cos(a), -np.sin(a), np.sin(a), np.cos(a)
            turn = turn @ r
        m = np.eye(4)
        m[:3, :3] = turn * size
        m[:3, 3] = at[n] + shift - m[:3, :3] @ at[n]
        return whole(above[n]) @ m if n in above else m

    names = [g.doc["nodes"][j]["name"] for j in g.doc["skins"][0]["joints"]]
    all_ = np.array([whole(n) for n in names])
    out, held = [], []
    for d in g.drawn():
        a = d.primitive["attributes"]
        p, j, w = g.table(a["POSITION"]) @ made.OURS.T, g.table(a["JOINTS_0"]).astype(int), g.table(a["WEIGHTS_0"])
        out.append(np.einsum("nk,nkij,nj->ni", w, all_[j][:, :, :3, :3], p) + np.einsum("nk,nki->ni", w, all_[j][:, :, :3, 3]))
        held.append((w * np.array([" wing " in n for n in names])[j]).sum(1))
    return np.concatenate(out), np.concatenate(held)


@pytest.mark.parametrize("body", WINGED)
@pytest.mark.parametrize("seed, turned, root", [(0, 0, None), (1, -40, None), (2, -40, "tail 1"), (3, 0, "left wing 5"), (4, 0, "right wing 3")])
def test_wings_that_were_drawn_half_open_lie_on_the_body_and_open_to_their_span(tmp_path, body, seed, turned, root):
    b = held_out(body)
    c, s = np.cos(np.radians(turned)), np.sin(np.radians(turned))
    b.moved(lambda p: (c * p[0] - s * p[1], s * p[0] + c * p[1], p[2]))
    done = run(tmp_path, rig(body, seed, stray=False, of=b, root=root), body, extent=list(WINGED[body]), wings=2, parameters={"wings": 2, "faced": True, "level": "rest", "turned": str(turned)})
    path, card = tmp_path / "out" / done["main"], tomllib.loads((tmp_path / "out" / "card.toml").read_text())
    at = places(path)
    assert {f"{s} wing {k}" for s in ("left", "right") for k in range(1, 6)} <= set(at) and at["left wing 5"][0] > at["left wing 2"][0] > 0
    span, _, high = map(float, WINGED[body])
    points, wing = posed(path, card, {})
    trunk = np.abs(points[wing < 0.1][:, 0]).max()
    assert np.ptp(points[:, 2]) == pytest.approx(high, rel=0.03)  # it is as high as was said with its wings shut
    assert np.abs(points[:, 0]).max() < 1.5 * trunk < 0.35 * span
    assert points[wing > 0.9][:, 2].max() < at["left wing 2"][2] + 0.12 * high  # on the flank, not up behind the back
    rump = points[(wing == 0) & (points[:, 1] > at["hips"][1])]
    points, wing = posed(path, card, {"wings open": 1})
    assert np.array_equal(rump, points[(wing == 0) & (points[:, 1] > at["hips"][1])]) and len(rump) > 20
    assert wing[points[:, 1] > np.quantile(points[:, 1], 0.99)].max() == 0  # its tail stays where it is
    assert np.ptp(points[:, 0]) > 0.8 * span and np.ptp(points[wing > 0.9][:, 2]) < 0.12 * span
    up, down = (posed(path, card, {"wings open": 1, "flaps": v})[0][wing > 0.9][:, 2] for v in (1, -1))
    assert up.max() > points[wing > 0.9][:, 2].max() + 0.1 * span and down.min() < points[wing > 0.9][:, 2].min() - 0.1 * span
    assert set(card["goes"]["flies"]) == {"opens", "with", "beats", "strokes", "pace"} and card["places"]["left wing's tip"][1] == pytest.approx(span / 2, rel=0.25)


@pytest.mark.parametrize("body, root", [("bird", None), ("four-legged", None), ("bird", "right wing 4")])
def test_a_bone_that_both_wings_hang_from_is_the_trunks(tmp_path, body, root):
    how = dict(extent=list(WINGED[body]), wings=2, parameters={"wings": 2, "level": "rest"})
    without = places(tmp_path / "out" / run(tmp_path, rig(body, 5, stray=False, of=held_out(body)), body, **how)["main"])
    b = held_out(body)
    one, other = (np.array(b.bones[f"{s} wing 2"][1]) for s in ("left", "right"))
    spine = b.bones["left wing 2"][0]
    b.bones["girdle"] = spine, tuple((one + other) / 2 + (0, 0, 0.06))
    for s in ("left", "right"):
        b.bones[f"{s} wing 2"] = "girdle", b.bones[f"{s} wing 2"][1]
    for s in b.skins.values():
        for w in s.weights:
            if spine in w:
                w[spine], w["girdle"] = w[spine] / 2, w[spine] / 2
    done = run(tmp_path, rig(body, 5, stray=False, of=b, root=root), body, **how)
    assert done["ok"], done
    g = Glb.read(tmp_path / "out" / done["main"])
    above = {g.doc["nodes"][c].get("name"): n.get("name") for n in g.doc["nodes"] for c in n.get("children", ())}
    assert above["left wing 1"] == above["right wing 1"] and above["left wing 1"].startswith(("spine", "hips"))
    at = places(tmp_path / "out" / done["main"])
    assert all(at[n] == pytest.approx(without[n], abs=0.04 if root else 0.01) for n in without if " wing " in n)  # as if there were none


def test_what_has_wings_stands_on_its_feet_and_not_on_a_wing_too():
    from palladion_materializer.recipes import stand

    def box(low, high):
        p = np.array([[(low, high)[k >> a & 1][a] for a in range(3)] for k in range(8)], float)
        return p, np.array([(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4), (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6), (1, 3, 5), (3, 7, 5)])

    parts = [box((-.1, 0, -.1), (.1, .05, .1)), box((-.15, .5, -.2), (.15, 1, .2)), box((-.02, .3, .9), (.02, .35, 1)), box((-.02, .8, .2), (.02, .84, .95))]
    points, faces = np.concatenate([p for p, _ in parts]), np.concatenate([f + 8 * k for k, (_, f) in enumerate(parts)])
    lean = lambda back: np.degrees(np.arccos(back[1, 1]))  # noqa: E731
    assert lean(stand.at_rest(points, faces)) > 10 and lean(stand.on_feet(points, faces)) < 0.1


@pytest.mark.parametrize("body, root, legs", [("bird", None, 1), ("bird", "left wing 5", 0), ("four-legged", "tail 2", 2)])
def test_only_one_that_never_lands_can_have_its_feet_drawn_in(tmp_path, body, root, legs):
    b = held_out(body)

    def tucked(names, parents, at, swap):
        # All the skin is still there. The rigger found some legs, or none.
        roots = [n for n in names if n.endswith(" leg 1")]
        for n in names.copy():
            if n in roots[legs:] or parents[n] in swap:
                swap[n] = parents[n]
                names.remove(n)

    mesh = rig(body, root=root, stray=False, of=b, spoil=tucked)
    how = dict(extent=list(WINGED[body]), wings=2, parameters={"wings": 2})
    no = run(tmp_path, mesh, body, **how)
    assert not no["ok"] and "lands=False" in no["reason"]
    done = run(tmp_path, mesh, body, lands=False, **how)
    assert done["ok"], done
    path, card = tmp_path / "out" / done["main"], tomllib.loads((tmp_path / "out" / "card.toml").read_text())
    names = places(path)
    assert {"head", "neck 1", "tail 1", "left wing 5", "right wing 5"} <= names.keys()
    assert not any(" leg " in n or " toes " in n for n in names)
    assert "limbs" not in card and "sits" not in card["own"] and card["goes"]["flies"] is True and card["goes"]["lands"] is False
    rest, wing = posed(path, card, {})
    assert np.ptp(rest[:, 0]) > .8 * float(WINGED[body][0])
    assert np.allclose(rest, posed(path, card, {"wings open": 1})[0])
    assert np.ptp(posed(path, card, {"wings open": 0})[0][:, 0]) < .7 * np.ptp(rest[:, 0])
    feet = rest[:, 2] < .15 * float(WINGED[body][2])
    assert feet.any() and not wing[feet].any()
    for beat in (1, -1):
        p, _ = posed(path, card, {"flaps": beat, "wings bent": .2})
        assert np.allclose(p[feet], rest[feet])
        assert ((p - rest)[wing > .9, 2] * beat).max() > .1 * float(WINGED[body][0])


@pytest.mark.parametrize("rump", [True, False])
def test_a_flyer_without_a_tail_or_legs_is_hung_from_its_shoulders(tmp_path, rump):
    b = held_out("bird", 0, 0)

    def short(names, parents, at, swap):
        for n in names.copy():
            if " leg " in n or " toes " in n or "tail" in n:
                swap[n] = "hips"
                names.remove(n)
        if not rump:  # the only three ends are the nose and two wings
            swap["hips"], parents["spine 1"] = "spine 1", None
            names.remove("hips")

    mesh = rig("bird", of=b, spoil=short, stray=False)
    done = run(tmp_path, mesh, "bird", wings=2, lands=False, extent=list(WINGED["bird"]), parameters={"wings": 2})
    assert done["ok"], done
    names = places(tmp_path / "out" / done["main"])
    assert {"hips", "head", "left wing 5", "right wing 5"} <= names.keys() and "tail 1" not in names


def test_a_flyer_seen_from_one_side_finds_its_front_without_feet(tmp_path):
    b = standin_figures.standing(form("bird", extent=list(WINGED["bird"]), wings=2, lands=False))
    c, s = np.cos(np.radians(-40)), np.sin(np.radians(-40))
    b.moved(lambda p: (c * p[0] - s * p[1], s * p[0] + c * p[1], p[2]))
    done = run(tmp_path, rig("bird", of=b, stray=False), "bird", wings=2, lands=False, extent=list(WINGED["bird"]),
               parameters={"wings": 2, "level": "rest", "faced": True, "turned": "-40"})
    assert done["ok"], done
    at = places(tmp_path / "out" / done["main"])
    assert at["head"][1] < at["hips"][1] < at["tail 1"][1]
    assert abs(at["left wing 4"][1] - at["right wing 4"][1]) < .04


def test_a_fork_at_the_bill_does_not_turn_the_beak_instead_of_the_head(tmp_path):
    b = standin_figures.standing(form("bird", extent=list(WINGED["bird"]), wings=2, lands=False))
    # A strong bone at the tip of the beak and a second one beside it, on a nearly level head.
    b.bones["head"] = "neck 2", (0, -.17, .79)
    b.bones["jaw"] = "head", (0, -.22, .88)
    b.bones["snout 1"] = "head", (0, -.31, .85)
    b.ball((0, -.28, .88), (.03, .03, .03), "jaw", around=10)
    b.ball((0, -.31, .86), (.03, .05, .03), "snout 1", around=20)
    mesh = rig("bird", of=b, stray=False)
    done = run(tmp_path, mesh, "bird", wings=2, lands=False, extent=list(WINGED["bird"]), parameters={"wings": 2})
    assert done["ok"], done
    at = places(tmp_path / "out" / done["main"])
    assert at["head"][1] > at["snout 1"][1]


@pytest.mark.parametrize("tail", [False, True])
def test_legs_that_trail_behind_a_flyer_are_no_tail(tmp_path, tail):
    """Drawn back in flight they reach further behind it than anything else, and the rigger gave them bones."""
    b = standin_figures.standing(form("bird", extent=list(WINGED["bird"]), wings=2))
    top = np.array(b.bones["left leg 1"][1]) * (0, 1, 1)
    back = lambda p, much=1.0: tuple(np.array(p) + much * (np.array([p[0], top[1] - (p[2] - top[2]), top[2] + .3 * (p[1] - top[1])]) - p))  # noqa: E731
    leg = lambda n: " leg " in n or " toes " in n  # noqa: E731
    for n in filter(leg, list(b.bones)):
        b.bones[n] = b.bones[n][0], back(b.bones[n][1])
    for s in b.skins.values():
        for i, w in enumerate(s.weights):
            s.points[i] = back(s.points[i], sum(v for n, v in w.items() if leg(n)))

    def docked(names, parents, at, swap):
        for n in [n for n in names if n.startswith("tail")]:
            swap[n] = parents[n]
            names.remove(n)
    mesh = rig("bird", of=b, stray=False, spoil=None if tail else docked)
    done = run(tmp_path, mesh, "bird", wings=2, lands=False, extent=list(WINGED["bird"]), parameters={"wings": 2})
    assert done["ok"], done
    path, card = tmp_path / "out" / done["main"], tomllib.loads((tmp_path / "out" / "card.toml").read_text())
    at = places(path)
    assert any(n.startswith("tail") for n in at) == tail == bool(card["own"]["wag"]) and not any(" leg " in n for n in at)
    if tail:
        assert abs(at["tail 1"][0]) < .01


def test_a_wing_that_the_rigger_hardly_holds_is_named(tmp_path):
    b = held_out("bird")
    for s in b.skins.values():
        for w in s.weights:
            for n in [n for n in w if n.startswith("left wing")]:  # nowhere is it a wing for more than six parts in ten
                w["spine 1"] = w.get("spine 1", 0) + .42 * w[n]
                w[n] *= .58
    done = run(tmp_path, rig("bird", of=b, stray=False), "bird", wings=2, extent=list(WINGED["bird"]), parameters={"wings": 2})
    assert not done["ok"] and "left wing hardly moves" in done["reason"], done


def test_wings_on_a_body_that_has_none_are_refused(tmp_path):
    assert "wings on a body" in run(tmp_path, rig("fish"), "fish", parameters={"wings": 2})["reason"]
    assert "no left wing" in run(tmp_path, rig("bird"), "bird", parameters={"wings": 2})["reason"]
