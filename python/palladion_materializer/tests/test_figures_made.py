"""Bodies that act: their stand-ins, and the recipe ``figure`` on what a rigger gives, nameless and in disorder."""

from __future__ import annotations

import json
import tomllib

import numpy as np
import pytest

from palladion_materializer import bodies, recipes, standin_figures
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.recipes import figure as made
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.measure import measure
from palladion_materializer.standins import standin

SIZE = {"person": ("0.924", "0.37", "1.68"), "upright": ("0.36", "0.24", "0.6"), "four-legged": ("0.33", "1.4", "1"), "bird": ("0.4", "0.8", "0.95"),
        "fish": ("0.25", "1", "0.4"), "snake": ("0.15", "1", "0.1")}


def form(body, **more):
    return {"extent": list(SIZE[body]), "exact": "z", "origin": "ground", "front": "-y", "card": body, "parts": [{"name": "it"}], "limits": {"triangles": 60000, "picture": 1024}, **more}


def rig(body, seed=0, *, root=None, doubles=3, stray=True, spoil=None) -> bytes:
    """A stand-in as an automatic rigger would give it: bones without names in any order, some there twice, some that move nothing, another one at
    the root, weights on the wrong bone, no shapes and nothing that says it is a person."""
    rng = np.random.default_rng(seed)
    b = standin_figures.standing(form(body))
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


def test_a_face_that_is_only_painted_is_found_by_its_profile(tmp_path):
    run(tmp_path, rig("person"), "person")
    card = tomllib.loads((tmp_path / "out/card.toml").read_text())
    b = standin_figures.standing(form("person"))
    assert np.linalg.norm(np.subtract(card["places"]["mouth"][1:], b.spots["mouth"])) < 0.02
    for s in ("left", "right"):
        assert np.linalg.norm(np.subtract(card["eyes"][s][1:], b.bones[f"{s}Eye"][1])[[0, 2]]) < 0.02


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
    assert not done["ok"] and why in done["reason"] and "Another seed" in done["reason"]


def test_a_mesh_without_bones_and_an_unknown_body_are_refused(tmp_path):
    from palladion_materializer.standins import Box, boxes_glb

    assert "no bones" in run(tmp_path, boxes_glb([Box("a", (0, 0, 0), (1, 1, 1))]), "person")["reason"]
    assert "body is" in run(tmp_path, rig("bird"), "bird", parameters={"body": "table"})["reason"]


def test_a_card_as_large_as_its_figure():
    card = standin_figures.card(form("four-legged"))
    twice = bodies.scaled(card, 2)
    assert twice["places"]["nose"][1:] == pytest.approx([2 * v for v in card["places"]["nose"][1:]], abs=1e-3)
    much = lambda c, k: float(c["own"]["sits"][k].rsplit(" ", 1)[1])  # noqa: E731
    assert much(twice, 0) == much(card, 0) and much(twice, 1) == pytest.approx(2 * much(card, 1), abs=1e-3)  # a turn stays, a way grows
    assert bodies.scaled(card, 1) == card and tomllib.loads(bodies.toml(card)) == json.loads(json.dumps(card))
