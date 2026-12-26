"""What the reader of glTF files finds in files written here, and that a broken file ends in its own words, in time."""

import base64
import json
import math
import time

import numpy as np
import pytest

from palladion.mobject.frame import quaternion_matrix
from palladion.three_d import gltf

from .gltf_maker import Maker, png

TURN = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)  # glTF's axes to the scene's: y goes up, z comes to the front


def none(name):
    raise gltf.GltfError(f"no file {name}")


def read(m, **kw):
    return gltf.read(m.glb() if isinstance(m, Maker) else m, none, **kw)


def matrix(part) -> np.ndarray:
    m = np.identity(4)
    m[:3, :3] = quaternion_matrix(part.rotation) * np.array(part.scale)
    m[:3, 3] = part.translation
    return m


def drawn(contents) -> np.ndarray:
    """Every corner of every triangle in the scene, in the file's order."""
    out = []

    def walk(part, above):
        w = above @ matrix(part)
        for p in part.pieces:
            points, faces = p.mesh[0].reshape(-1, 3), p.mesh[1]
            out.append(points[faces] @ w[:3, :3].T + w[:3, 3])
        for c in part.children:
            walk(c, w)
    for p in contents.parts:
        walk(p, np.identity(4))
    return np.concatenate(out)


CORNERS = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0)], float)


def test_places_turns_and_sizes_go_down_the_tree_in_the_scenes_axes():
    m, rng = Maker(), np.random.default_rng(5)
    mesh, want = m.triangle(), np.identity(4)
    last = None
    q = rng.normal(size=(3, 4))
    q /= np.linalg.norm(q, axis=1, keepdims=True)
    places, sizes = rng.normal(size=(3, 3)), rng.uniform(.5, 2, (3, 3))
    for k in (2, 1, 0):
        node = dict(translation=places[k].tolist(), rotation=q[k].tolist(), scale=sizes[k].tolist())
        if k == 1:  # the same as one matrix
            whole = np.identity(4)
            whole[:3, :3], whole[:3, 3] = quaternion_matrix(q[1]) * sizes[1], places[1]
            node = dict(matrix=whole.T.reshape(-1).tolist())
        if last is None:
            node["mesh"] = mesh
        else:
            node["children"] = [last]
        last = m.add("nodes", name="abc"[k], **node)
    for k in range(3):
        step = np.identity(4)
        step[:3, :3], step[:3, 3] = quaternion_matrix(q[k]) * sizes[k], places[k]
        want = want @ step
    m.add("scenes", nodes=[last])
    found = read(m)
    np.testing.assert_allclose(drawn(found), (CORNERS @ want[:3, :3].T + want[:3, 3]) @ TURN.T, atol=1e-6)
    assert found.parts[0].name == "a" and found.parts[0].children[0].children[0].name == "c"
    assert not found.lacks and not found.left


def test_a_mirrored_and_a_flat_matrix_are_a_turn_and_sizes():
    for size in ((-1, 2, 3), (1, 0, 2), (0, 0, 1)):
        m, turn = Maker(), quaternion_matrix(np.array((.1, .5, -.3, .8)) / np.linalg.norm((.1, .5, -.3, .8)))
        whole = np.identity(4)
        whole[:3, :3] = turn * size
        m.add("nodes", mesh=m.triangle(), matrix=whole.T.reshape(-1).tolist())
        np.testing.assert_allclose(drawn(read(m)), CORNERS @ whole[:3, :3].T @ TURN.T, atol=1e-6)


@pytest.mark.parametrize("mode, corners, want", [
    (4, [0, 1, 2, 2, 1, 3], [(0, 1, 2), (2, 1, 3)]), (5, [0, 1, 2, 3, 4], [(0, 1, 2), (1, 3, 2), (2, 3, 4)]),
    (6, [0, 1, 2, 3], [(1, 2, 0), (2, 3, 0)]), (5, None, [(0, 1, 2), (1, 3, 2), (2, 3, 4)]), (4, [0, 1, 2, 3], [(0, 1, 2)])])
def test_triangles_strips_and_fans(mode, corners, want):
    m, points = Maker(), np.random.default_rng(1).normal(size=(5, 3))
    more = {} if corners is None else {"indices": m.rows(corners, np.uint8)}
    m.add("nodes", mesh=m.triangle(points, mode=mode, **more))
    np.testing.assert_allclose(drawn(read(m)).reshape(-1, 3, 3), points[np.array(want)] @ TURN.T, atol=1e-6)


def test_numbers_of_every_kind_apart_sparse_and_small():
    m = Maker()
    points = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0), (.5, .5, 1)])
    # Positions and normals row by row in one stretch; the last position put in by a sparse table.
    rows = np.concatenate([np.vstack([points[:3], (9, 9, 9)]), np.tile((0, 0, 2.0), (4, 1))], 1).astype("<f4")
    v = m.view(rows.tobytes(), byteStride=24)
    of = dict(bufferView=v, componentType=5126, count=4, type="VEC3")
    m.doc["accessors"] += [{**of, "sparse": {"count": 1, "indices": {"bufferView": m.view(b"\3"), "componentType": 5121},
                                             "values": {"bufferView": m.view(points[3:].astype("<f4").tobytes())}}},
                           {**of, "byteOffset": 12}]
    small = m.rows((points * 32767).round(), np.int16, normalized=True)
    for position in (0, small):
        m.add("meshes", primitives=[{"attributes": {"POSITION": position, "NORMAL": 1}, "indices": m.rows([0, 1, 3], np.uint16)}])
        m.add("nodes", mesh=len(m.doc["meshes"]) - 1)
    found = read(m)
    np.testing.assert_allclose(drawn(found), np.tile(points[[0, 1, 3]], (2, 1)) @ TURN.T, atol=1e-4)
    mesh = found.parts[0].pieces[0].mesh
    assert len(mesh[0]) == 9 and mesh[1].dtype == np.uint32  # the point it does not use is left out
    np.testing.assert_allclose(mesh[2].reshape(-1, 3), np.tile((0, -1, 0), (3, 1)), atol=1e-12)


def test_like_parts_share_a_mesh_and_copies_of_a_part_are_parts():
    m = Maker()
    mesh, turn = m.triangle(), [(0, 0, math.sin(.5), math.cos(.5)), (0, 0, 0, 1)]
    given = {"TRANSLATION": m.rows([(1, 2, 3), (4, 5, 6)]), "ROTATION": m.rows(turn)}
    m.add("nodes", mesh=mesh)
    m.add("nodes", mesh=mesh, extensions={"EXT_mesh_gpu_instancing": {"attributes": given}})
    found = read(m)
    assert found.parts[0].pieces[0].mesh[0] is found.parts[1].children[1].pieces[0].mesh[0]
    want = [CORNERS, *(CORNERS @ quaternion_matrix(q).T + p for q, p in zip(turn, ((1, 2, 3), (4, 5, 6))))]
    np.testing.assert_allclose(drawn(found), np.concatenate(want) @ TURN.T, atol=1e-6)


def test_materials():
    m = Maker()
    looks = [{}, {"name": "paint", "pbrMetallicRoughness": {"baseColorFactor": [.1, .2, .3, .4], "metallicFactor": 0, "roughnessFactor": .5},
                  "alphaMode": "BLEND", "doubleSided": True},
             {"pbrMetallicRoughness": {"baseColorFactor": [.1, .2, .3, .4]}, "emissiveFactor": [1, .5, 0],
              "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 4}, "KHR_materials_clearcoat": {},
                             "KHR_materials_ior": {"ior": 1.5}}}]
    for look in looks:
        m.add("nodes", mesh=m.triangle(material=m.add("materials", **look)))
    m.add("nodes", mesh=m.triangle())
    found = read(m)
    a, b, c, d = (p.pieces[0].material for p in found.parts)
    assert a == d == gltf.Material() and a.metalness == a.roughness == 1 and not a.double_sided
    assert b == gltf.Material("paint", (.1, .2, .3), .4, 0, .5, (0, 0, 0), True)
    assert c.opacity == 1 and (c.emission, c.strength) == ((1, .5, 0), 4) and not found.lacks


def test_what_is_not_drawn_yet_is_said_by_name_and_left_out_when_asked():
    m = Maker()
    shiny = m.add("materials", name="lacquer", extensions={"KHR_materials_transmission": {"transmissionFactor": 1}})
    wood = m.add("materials", name="wood", pbrMetallicRoughness={"baseColorTexture": {"index": 0}})
    m.add("textures", extensions={"KHR_texture_basisu": {"source": 0}})
    m.add("nodes", name="lid", mesh=m.triangle(material=shiny))
    m.add("nodes", name="base", mesh=m.triangle(material=wood), camera=0)
    colored = m.triangle()
    m.doc["meshes"][colored]["primitives"][0]["attributes"]["COLOR_0"] = m.rows([(1, 0, 0)] * 3)
    m.add("nodes", name="flag", mesh=colored)
    m.add("nodes", name="wire", mesh=m.triangle(mode=1), extensions={"KHR_lights_punctual": {"light": 0}})
    m.add("animations", name="open", channels=[], samplers=[])
    found = read(m)
    assert found.lacks == {"transmission": ["lacquer"], "KTX2 textures": ["wood"], "vertex colors": ["flag"], "lines": ["wire"]}
    assert found.left == {"cameras": ["base"], "lights": ["wire"]} and found.motions == ("open",)
    assert not read(m, without=("transmission", "KTX2 textures", "vertex colors", "lines")).lacks


def test_a_materials_images_come_with_their_places_and_the_meshs_coordinates():
    m = Maker()
    red = np.zeros((2, 4, 4), np.uint8) + np.uint8([200, 100, 50, 128])
    m.add("images", bufferView=m.view(png(red)), mimeType="image/png")
    m.add("images", uri="data:image/png;base64," + base64.b64encode(png(red[:, :2])).decode())
    m.add("samplers", wrapS=33071, wrapT=33648, magFilter=9728)
    m.add("textures", source=0, sampler=0)
    m.add("textures", source=1)
    moved = {"KHR_texture_transform": {"offset": [.25, .5], "scale": [2, 4], "texCoord": 1}}
    paint = m.add("materials", alphaMode="BLEND", normalTexture={"index": 1, "scale": .5}, emissiveFactor=[1, 1, 1],
                  emissiveTexture={"index": 1, "texCoord": 1},
                  pbrMetallicRoughness={"baseColorTexture": {"index": 0, "extensions": moved}, "metallicRoughnessTexture": {"index": 1}})
    mesh = m.triangle(normals=[(0, 0, 1)] * 3, material=paint)
    given = m.doc["meshes"][mesh]["primitives"][0]["attributes"]
    given |= {"TEXCOORD_0": m.rows([(0, 0), (1, 0), (0, .75)]), "TEXCOORD_1": m.rows([(0, 1), (1, 1), (0, 0)]),
              "TANGENT": m.rows([(0, 0, 1, -1)] * 3)}
    m.add("nodes", mesh=mesh)
    found = read(m)
    assert not found.lacks
    piece = found.parts[0].pieces[0]
    color, rough, normal, light = piece.material.images
    assert [i.kind for i in piece.material.images] == ["color", "metal_rough", "normal", "emission"]
    assert (color.pixels == red).all() and rough.pixels.shape == (2, 2, 4) and rough.pixels is light.pixels
    assert piece.material.uv_sets == (1, 0) and [i.uv_set for i in piece.material.images] == [0, 1, 1, 0]
    assert color.alpha and color.pixelated and color.wrap == ("pad", "reflect") and rough.wrap == ("repeat", "repeat")
    assert normal.strength == .5 and piece.material.emission == (1, 1, 1) and piece.material.metalness == 1
    # The file's (u, v), v down from the image's top, is (0.25 + 2 u, 0.5 + 4 v) on it: its top left is at u -1/8, v -1/8.
    a, b, c, d, x, y = color.place
    at = lambda s, t: (a * s + c * t + x, b * s + d * t + y)  # noqa: E731
    assert np.allclose(at(0, 1), (-.125, 1.125)) and np.allclose(at(1, 0), (.375, 1 - .125))
    assert rough.place == (1, 0, 0, 1, 0, 0)
    uvs, uvs2, tangents = piece.skin
    assert np.allclose(uvs, [0, 0, 1, 0, 0, 1]) and np.allclose(uvs2, [0, 1, 1, 1, 0, .25])
    assert np.allclose(tangents.reshape(-1, 4), (0, -1, 0, -1))  # z of the file, in the scene
    # Three sets of coordinates are not drawn yet. An image cuts holes where its alpha times the material's is under the cutoff.
    m.doc["materials"][0] |= {"alphaMode": "MASK", "emissiveTexture": {"index": 1, "texCoord": 2}}
    m.doc["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"] = [1, 1, 1, .8]
    got = read(m)
    assert set(got.lacks) == {"a third set of texture coordinates"}
    material = got.parts[0].pieces[0].material
    assert np.isclose(material.cut, .5 / .8) and material.opacity == 1 and not any(i.alpha for i in material.images)
    m.doc["materials"][0]["alphaCutoff"] = .9  # over all that the image can have: nothing of it is left
    material = read(m).parts[0].pieces[0].material
    assert material.cut == 0 and material.opacity == 0


def test_a_white_gloss_is_read_and_one_of_a_colour_is_said():
    m = Maker()
    m.add("images", bufferView=m.view(png(np.full((2, 2, 4), 99, np.uint8))), mimeType="image/png")
    m.add("textures", source=0)
    dull = m.add("materials", name="earth", extensions={"KHR_materials_specular": {"specularFactor": .25, "specularTexture": {"index": 0}}})
    gold = m.add("materials", name="shell", extensions={"KHR_materials_specular": {"specularColorFactor": [1, .5, 0]}})
    for material in (dull, gold):
        mesh = m.triangle(normals=[(0, 0, 1)] * 3, material=material)
        m.doc["meshes"][mesh]["primitives"][0]["attributes"]["TEXCOORD_0"] = m.rows([(0, 0), (1, 0), (0, 1)])
        m.add("nodes", mesh=mesh)
    found = read(m)
    a, b = (p.pieces[0].material for p in found.parts)
    assert a.specular == .25 and [i.kind for i in a.images] == ["specular"] and b.specular == 1 and not b.images
    assert found.lacks == {"specular": ["shell"]}


def test_without_its_images_a_material_has_no_metal_and_no_light_they_would_say_how_much():
    m = Maker()
    lamp = m.add("materials", name="lamp", emissiveFactor=[1, 1, 1], emissiveTexture={"index": 0},
                 pbrMetallicRoughness={"baseColorFactor": [.2, .3, .4, 1], "metallicRoughnessTexture": {"index": 0}})
    m.add("nodes", mesh=m.triangle([(0, 0, 0), (1, 0, 0), (0, 1, 0)], material=lamp))
    got = read(m, without=("textures",)).parts[0].pieces[0].material
    assert got.color == (.2, .3, .4) and got.metalness == 0 and got.emission == (0, 0, 0)


def test_other_looks_are_said():
    m = Maker()
    m.add("nodes", mesh=m.triangle([(0, 0, 0), (1, 0, 0), (0, 1, 0)]))
    m.doc |= {"extensionsUsed": ["KHR_materials_variants"],
              "extensions": {"KHR_materials_variants": {"variants": [{"name": "blue"}, {"name": "red"}]}}}
    assert read(m).left == {"material variants": ["blue", "red"]}


def test_a_skeleton_holds_the_shape_as_the_file_is_saved():
    m = Maker()
    points = np.array([(0, 0, 0), (0, 1, 0), (0, 2, 0), (1, 2, 0)], float)
    mesh = m.triangle(points, indices=m.rows([0, 1, 2, 1, 3, 2], np.uint16), normals=[(0, 0, 1)] * 4)
    m.doc["meshes"][mesh]["primitives"][0]["attributes"] |= {
        "JOINTS_0": m.rows([(0, 0, 0, 0), (0, 1, 0, 0), (1, 0, 0, 0), (1, 0, 0, 0)], np.uint8),
        "WEIGHTS_0": m.rows([(1, 0, 0, 0), (.5, .5, 0, 0), (1, 0, 0, 0), (1, 0, 0, 0)])}
    bent = quaternion_matrix((0, 0, math.sin(.4), math.cos(.4)))
    m.add("nodes", children=[1], translation=[3, 0, 0])
    m.add("nodes", translation=[0, 1, 0], rotation=[0, 0, math.sin(.4), math.cos(.4)])
    back = np.tile(np.identity(4), (2, 1, 1))
    back[1, 1, 3] = -1
    m.add("skins", joints=[0, 1], inverseBindMatrices=m.rows(back.transpose(0, 2, 1).reshape(2, 16)))
    m.add("nodes", mesh=mesh, skin=0, translation=[0, 0, 7], name="body")  # its own place counts for nothing
    m.add("scenes", nodes=[0, 2])
    found = read(m)
    second = (points - (0, 1, 0)) @ bent.T + (3, 1, 0)
    want = points + (3, 0, 0)
    want[1], want[2:] = (want[1] + second[1]) / 2, second[2:]
    np.testing.assert_allclose(drawn(found), want[[0, 1, 2, 1, 3, 2]] @ TURN.T, atol=1e-6)
    assert found.left == {"skeletons": ["body"]}


def test_a_shape_between_shapes_is_held_at_the_files_weights():
    m = Maker()
    mesh = m.triangle(targets=[{"POSITION": m.rows([(0, 0, 1)] * 3)}, {"POSITION": m.rows([(5, 0, 0)] * 3)}])
    m.doc["meshes"][mesh]["weights"] = [.5, 0]
    m.add("nodes", mesh=mesh)
    m.add("nodes", mesh=mesh, weights=[0, 1])
    np.testing.assert_allclose(drawn(read(m)), np.concatenate([CORNERS + (0, 0, .5), CORNERS + (5, 0, 0)]) @ TURN.T, atol=1e-6)


def test_a_file_with_its_numbers_beside_it_or_in_it():
    m = Maker()
    m.add("nodes", mesh=m.triangle())
    data = bytes(m.data)
    doc = {**m.doc, "buffers": [{"byteLength": len(data), "uri": "my%20shape.bin"}]}
    asked = []
    found = gltf.read(json.dumps(doc).encode(), lambda n: asked.append(n) or data)
    assert asked == ["my shape.bin"] and len(drawn(found)) == 3
    doc["buffers"][0]["uri"] = "data:application/octet-stream;base64," + base64.b64encode(data).decode()
    np.testing.assert_allclose(drawn(gltf.read(json.dumps(doc).encode(), none)), drawn(found))
    for uri, says in (("https://a.b/c.bin", "no address"), ("/etc/passwd", "no address"), ("data:,abc", "base64"), ("data:;base64,@@", "broken")):
        doc["buffers"][0]["uri"] = uri
        with pytest.raises(gltf.GltfError, match=says):
            gltf.read(json.dumps(doc).encode(), none)


def _broken():
    """`(what is said of it, the file)`"""
    def of(change):
        m = Maker()
        m.add("nodes", mesh=m.triangle(indices=m.rows([0, 1, 2], np.uint16)))
        m.add("scenes", nodes=[0])
        out = change(m)
        return out if isinstance(out, bytes) else m.glb()

    put = lambda table, i, **kw: lambda m: m.doc[table][i].update(kw)  # noqa: E731
    yield "neither a glTF nor", lambda: of(lambda m: b"<svg/>")
    yield "neither a glTF nor", lambda: of(lambda m: b"[" * 200_000)
    yield "NaN is no number", lambda: of(lambda m: json.dumps({"asset": {"version": math.nan}}).encode())
    yield "ends early", lambda: of(lambda m: m.glb()[:-8])
    yield "asset", lambda: of(lambda m: b"{}")
    yield "1.0", lambda: of(lambda m: m.doc["asset"].update(version="1.0"))
    yield "KHR_draco", lambda: of(lambda m: m.doc.update(extensionsRequired=["KHR_draco_mesh_compression"]))
    yield "past the end of bufferViews", lambda: of(put("accessors", 0, count=4))
    yield "past the end of bufferViews", lambda: of(put("accessors", 0, count=1 << 50))
    yield "rows of nothing", lambda: of(lambda m: m.doc["accessors"].__setitem__(1, dict(componentType=5126, type="VEC3", count=1 << 50)))
    yield "past the end of bufferViews", lambda: of(put("bufferViews", 0, byteLength=1 << 40))
    yield "whole number", lambda: of(put("accessors", 0, byteOffset=-4))
    yield "whole number", lambda: of(put("accessors", 0, count=2.5))
    yield "past the end", lambda: of(put("bufferViews", 0, byteStride=1))
    yield "past its 3 positions", lambda: of(lambda m: m.doc["meshes"][0]["primitives"][0].update(indices=m.rows([0, 1, 3], np.uint16)))
    yield "not finite", lambda: of(lambda m: m.doc["meshes"][0]["primitives"][0]["attributes"].update(
        POSITION=m.rows([(0, 0, 0), (1, 0, 0), (0, math.inf, 0)])))
    yield "hangs from two", lambda: of(lambda m: m.doc["nodes"].extend([dict(children=[0]), dict(children=[0])]))
    yield "hangs from itself", lambda: of(put("nodes", 0, children=[0]))
    yield "hangs from another", lambda: of(lambda m: (m.add("nodes", children=[2]), m.add("nodes", children=[1]), m.doc["scenes"][0].update(nodes=[1])))
    yield "deep", lambda: of(lambda m: ([m.add("nodes", children=[k + 2]) for k in range(2000)], m.add("nodes"), m.doc["scenes"][0].update(nodes=[1])))
    yield "length 0", lambda: of(put("nodes", 0, rotation=[0, 0, 0, 0]))
    yield "shear", lambda: of(put("nodes", 0, matrix=[1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]))
    yield "names meshes", lambda: of(put("nodes", 0, mesh=7))
    yield "names meshes", lambda: of(put("nodes", 0, mesh="0"))
    yield "4 finite numbers", lambda: of(lambda m: m.doc["meshes"][0]["primitives"][0].update(
        material=m.add("materials", pbrMetallicRoughness={"baseColorFactor": [1, 1, 1]})))


@pytest.mark.parametrize("says, make", list(_broken()), ids=lambda v: v if isinstance(v, str) else "")
def test_a_broken_file_is_named_where_it_is_broken(says, make):
    start = time.perf_counter()
    with pytest.raises(gltf.GltfError, match=says):
        read(make())
    assert time.perf_counter() - start < 2


def _mutated(rng, doc):
    """The description with one value somewhere changed, taken out or put elsewhere."""
    doc = json.loads(json.dumps(doc))
    places = []

    def walk(v):
        for k in (v if isinstance(v, dict) else range(len(v)) if isinstance(v, list) else ()):
            places.append((v, k))
            walk(v[k])
    walk(doc)
    for _ in range(rng.integers(1, 4)):
        v, k = places[rng.integers(len(places))]
        if isinstance(v, list) and k >= len(v) or isinstance(v, dict) and k not in v:
            continue
        other, at = places[rng.integers(len(places))]
        new = [None, -1, 0, 1, 2**31, 2**53, 1e308, -0.5, "", "x", [], {}, True, [0], [[]], {"a": 1}, 65535]
        if rng.random() < .2:
            v.pop(k)
        elif rng.random() < .3 and (isinstance(other, dict) and at in other or isinstance(other, list) and at < len(other)):
            v[k] = other[at]
        else:
            v[k] = new[rng.integers(len(new))]
    try:
        json.dumps(doc)
    except (ValueError, RecursionError):  # put into itself
        return None
    return doc


def test_a_mutated_file_is_read_or_refused_in_words():
    """The parent's hardening bar (`D6` of the plan): nothing but a `GltfError` leaves the reader. A longer run is by hand."""
    m = Maker()
    points = np.random.default_rng(0).normal(size=(6, 3))
    mesh = m.triangle(points, normals=points, indices=m.rows(range(6), np.uint16), material=m.add(
        "materials", name="a", alphaMode="MASK", pbrMetallicRoughness={"baseColorFactor": [1, 1, 1, 1]},
        extensions={"KHR_materials_sheen": {"sheenColorFactor": [0, 0, 0]}}), targets=[{"POSITION": m.rows(points)}])
    m.doc["meshes"][mesh]["primitives"][0]["attributes"] |= {"JOINTS_0": m.rows([(0, 1, 0, 0)] * 6, np.uint8),
                                                             "WEIGHTS_0": m.rows([(.5, .5, 0, 0)] * 6)}
    m.doc["accessors"][0]["sparse"] = {"count": 1, "indices": {"bufferView": m.view(b"\2"), "componentType": 5121},
                                       "values": {"bufferView": m.view(bytes(12))}}
    m.add("nodes", children=[1, 2], name="root")
    m.add("nodes", mesh=mesh, skin=0, matrix=np.identity(4).reshape(-1).tolist())
    m.add("nodes", mesh=mesh, weights=[1], scale=[1, 2, 3], rotation=[0, 0, 0, 1], extensions={
        "EXT_mesh_gpu_instancing": {"attributes": {"TRANSLATION": m.rows(points)}}})
    m.add("skins", joints=[0, 2], inverseBindMatrices=m.rows(np.tile(np.identity(4), (2, 1, 1)).reshape(2, 16)))
    m.add("scenes", nodes=[0])
    times, turns = m.rows([0, .5, 1.3]), m.rows([(0, 0, 0, 1), (1, 0, 0, 0), (0, 1, 0, 0)])
    slopes = m.rows(np.random.default_rng(1).normal(size=(9, 3)))
    m.add("animations", name="go", samplers=[{"input": times, "output": turns},
                                             {"input": times, "output": slopes, "interpolation": "CUBICSPLINE"}],
          channels=[{"sampler": 0, "target": {"node": 0, "path": "rotation"}},
                    {"sampler": 1, "target": {"node": 2, "path": "scale"}}])
    m.doc |= {"extensionsUsed": ["EXT_mesh_gpu_instancing", "OTHER"], "extensionsRequired": ["EXT_mesh_gpu_instancing"]}
    read(m)
    rng, whole = np.random.default_rng(20261223), m.glb()
    good, start = 0, time.perf_counter()
    for k in range(3000):
        if k % 4:
            doc = _mutated(rng, m.doc)
            if doc is None:
                continue
            made = Maker()
            made.doc, made.data = doc, m.data
            data = made.glb()
        else:
            data = bytearray(whole)
            for _ in range(rng.integers(1, 6)):
                data[rng.integers(len(data))] = rng.integers(256)
            data = bytes(data[:rng.integers(len(data)) if rng.random() < .1 else None])
        try:
            made = gltf.read(data, none)
            for i in range(len(made.motions)):
                made.motion(i)
            good += 1
        except gltf.GltfError:
            pass
    assert 100 < good < 2900 and time.perf_counter() - start < 60


def test_a_coat_a_sheen_and_a_gloss_drawn_out_come_with_a_material():
    m = Maker()
    grey, colour = np.zeros((2, 2, 4), np.uint8) + np.uint8([90, 60, 30, 40]), np.zeros((2, 2, 4), np.uint8) + np.uint8([200, 100, 50, 128])
    for p in (grey, colour):
        m.add("textures", source=m.add("images", bufferView=m.view(png(p)), mimeType="image/png"))
    looks = [{"KHR_materials_clearcoat": {"clearcoatFactor": .5, "clearcoatRoughnessFactor": .2, "clearcoatTexture": {"index": 0},
                                          "clearcoatNormalTexture": {"index": 1, "scale": .5}}},
             {"KHR_materials_sheen": {"sheenColorFactor": [.1, .2, .3], "sheenRoughnessFactor": .4, "sheenColorTexture": {"index": 1},
                                      "sheenRoughnessTexture": {"index": 1}}},
             {"KHR_materials_anisotropy": {"anisotropyStrength": .6, "anisotropyRotation": 1, "anisotropyTexture": {"index": 0}}},
             {"KHR_materials_anisotropy": {"anisotropyStrength": .6}}]
    for look in looks:
        mesh = m.triangle(material=m.add("materials", extensions=look))
        m.doc["meshes"][mesh]["primitives"][0]["attributes"]["TEXCOORD_0"] = m.rows([(0, 0), (1, 0), (0, 1)])
        m.add("nodes", mesh=mesh)
    bare = m.triangle(material=m.add("materials", extensions=looks[3]))
    m.add("nodes", mesh=bare)
    found = read(m)
    coat, cloth, metal, plain, lone = (p.pieces[0] for p in found.parts)
    assert not found.lacks
    assert dict(coat.material.over) == {"coat": .5, "coat_roughness": .2}
    assert [(i.kind, i.strength) for i in coat.material.images] == [("coat", 1.0), ("coat_normal", .5)]
    assert (coat.material.images[0].pixels == [90, 255, 255, 255]).all()  # its roughness has no image
    assert dict(cloth.material.over) == {"sheen": (.1, .2, .3), "sheen_roughness": .4}
    assert [i.kind for i in cloth.material.images] == ["sheen"] and (cloth.material.images[0].pixels == colour).all()
    assert dict(metal.material.over) == {"anisotropy": .6, "anisotropy_turn": 1} and [i.kind for i in metal.material.images] == ["anisotropy"]
    assert plain.material.uv_sets == (0,) and plain.skin[0] is not None and dict(plain.material.over)["anisotropy"] == .6
    assert not lone.material.over  # nothing says which way
