"""The recipes on meshes that are made here, each with one of the faults that generated ones come with."""

import io
import json
import subprocess
import sys

import numpy as np
import pytest
from PIL import Image

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.standins import standin
from palladion_materializer.recipes import matter, thing
from palladion_materializer.recipes.bake import Worn, encoded
from palladion_materializer.recipes.crossing import crossings
from palladion_materializer.recipes.glb import Glb
from palladion_materializer.recipes.measure import closed, measure
from palladion_materializer.recipes.rays import across, dot, unit

FORM = {"extent": ["2", "2", "2"], "exact": "z", "origin": "middle", "front": "-y", "parts": [], "limits": {"triangles": 60000, "picture": 512}}


def ball(n=24, radius=1.0, at=(0, 0, 0), bumps=0.0):
    """Six sheets blown up to a ball: points (a sheet's own), faces, coordinates on a picture of 3 by 2 fields with ground between."""
    points, faces, uv = [], [], []
    v, u = np.mgrid[0:n + 1, 0:n + 1] / n
    x, y = np.tan((u.ravel() * 2 - 1) * np.pi / 4), np.tan((v.ravel() * 2 - 1) * np.pi / 4)
    one = np.ones_like(x)
    for k, side in enumerate(((x, y, one), (-x, y, -one), (one, y, -x), (-one, y, x), (x, one, -y), (x, -one, y))):
        i = (np.arange(n)[:, None] * (n + 1) + np.arange(n)).ravel() + k * (n + 1) ** 2
        faces.append(np.concatenate([np.stack([i, i + 1, i + n + 2], 1), np.stack([i, i + n + 2, i + n + 1], 1)]))
        points.append(np.round(unit(np.stack(side, 1)), 12))
        uv.append(np.stack([(k % 3 + 0.1 + 0.8 * u.ravel()) / 3, (k // 3 + 0.9 - 0.8 * v.ravel()) / 2], 1))
    p, uv = np.concatenate(points), np.concatenate(uv)
    if bumps:
        p = p * (1 + bumps * _bump(p))[:, None]
    return p * radius + at, np.concatenate(faces), uv


def _bump(p):
    return np.sin(24 * p[:, 0]) * np.sin(24 * p[:, 1]) * np.sin(24 * p[:, 2])


def box(low, high):
    p = np.array([[x, y, z] for x in (low[0], high[0]) for y in (low[1], high[1]) for z in (low[2], high[2])], float)
    return p, np.array([[0, 1, 3], [0, 3, 2], [4, 6, 7], [4, 7, 5], [0, 4, 5], [0, 5, 1], [2, 3, 7], [2, 7, 6], [0, 2, 6], [0, 6, 4], [1, 5, 7], [1, 7, 3]])


def joined(*meshes):
    shift = np.cumsum([0, *(len(m[0]) for m in meshes)])
    return np.concatenate([m[0] for m in meshes]), np.concatenate([m[1] + s for m, s in zip(meshes, shift)])


def png(pixels):
    out = io.BytesIO()
    Image.fromarray(pixels).save(out, "PNG")
    return out.getvalue()


def file(path, *parts, pictures=(), materials=None, more=None):
    """A GLB: a node a part, ``{points, faces, normals, uv, name, material, node, more}``."""
    g = Glb({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": list(range(len(parts)))}], "nodes": [], "meshes": [],
             "accessors": [], "bufferViews": []}, b"")
    for i, d in enumerate(parts):
        at = {"POSITION": g.put(d["points"].astype("f4"))}
        for name, key in (("NORMAL", "normals"), ("TEXCOORD_0", "uv"), ("COLOR_0", "colours")):
            if key in d:
                at[name] = g.put(d[key].astype("f4"))
        prim = {"attributes": at, "indices": g.put(d["faces"].ravel().astype("u4"), corners=True)}
        if "material" in d:
            prim["material"] = d["material"]
        g.doc["meshes"].append({"primitives": [prim]})
        g.doc["nodes"].append({"name": d.get("name", f"part {i}"), "mesh": i, **d.get("node", {})})
    if materials is not None:
        g.doc["materials"] = materials
    for k, p in enumerate(pictures):
        g.doc.setdefault("images", []).append({"bufferView": g.hold(png(p)), "mimeType": "image/png"})
        g.doc.setdefault("textures", []).append({"source": k})
    if more:
        more(g)
    path.write_bytes(g.bytes())
    return path


def run(folder, source, form=(), **parameters):
    folder.mkdir(exist_ok=True)
    (folder / "job.json").write_text(json.dumps({"recipe": {"name": "thing", "version": DEFAULT["thing"].version, "parameters": parameters},
                                                 "form": {**FORM, **dict(form)}, "inputs": [["mesh", str(source)]]}))
    return recipes.run(folder)


def made(folder, source, form=(), **parameters):
    done = run(folder, source, form, **parameters)
    assert done["ok"], done
    return done, Glb.read(folder / "out/thing.glb")


def one(g):
    d, = g.drawn()
    return d


def room(points, faces):
    p = points[faces]
    return dot(p[:, 0], np.cross(p[:, 1], p[:, 2])).sum() / 6


def _quad(folder, picture):
    """Two triangles that wear a whole picture of roughness and metal, all of it but its corners between their points."""
    points, uv = np.array([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0]]), np.array([[0, 1], [1, 1], [1, 0], [0, 0]])
    said = np.dstack([np.zeros(picture.shape[:2]), np.rint(picture * 255).clip(0, 255)]).astype("u1")
    return Glb.read(file(folder / "quad.glb", {"points": points, "faces": np.array([[0, 1, 2], [0, 2, 3]]), "uv": uv, "material": 0}, pictures=[said],
                         materials=[{"pbrMetallicRoughness": {"metallicRoughnessTexture": {"index": 0}}}]))


@pytest.mark.parametrize("of, part, living, factor, picture", [
    ((.6, .5), (.3, 1.), False, None, True),  # a buckle on a bag
    ((.7, .92), (.2, 1.), True, None, True),  # what a creature wears
    ((1., 1.), (.2, 1.), True, None, True),
    ((.7, .92), (.7, .1), True, 0, False),  # its eyes are no metal, and none is lost with the rest
    ((.6, 0.), (.3, 0.), False, None, True),  # a glossy part
    ((.6, .5), None, False, 0, False),
])
def test_a_part_that_is_of_another_matter_keeps_it(tmp_path, of, part, living, factor, picture):
    has = np.full((128, 128, 2), of)
    if part:
        has[40:60, 50:66] = part  # 2 % of it, and no corner
    g = _quad(tmp_path, has)
    matter.mended(g, living)
    pbr = g.doc["materials"][0]["pbrMetallicRoughness"]
    assert pbr.get("metallicFactor") == factor and ("metallicRoughnessTexture" in pbr) == picture


@pytest.mark.parametrize("much", [.08, .13])  # of the second, a hundredth is over what a whole metal is
def test_half_a_metal_with_noise_is_none(tmp_path, much):
    noise = np.random.default_rng(1).normal(0, much, (256, 256, 2))
    g = _quad(tmp_path, (.7, .5) + noise)
    assert "half of one" in matter.mended(g)["of"] and g.doc["materials"][0]["pbrMetallicRoughness"]["metallicFactor"] == 0


def limits(triangles, picture=512):
    return {"limits": {"triangles": triangles, "picture": picture}}


def pixels(g, image=0):
    return np.asarray(Image.open(io.BytesIO(g.picture(image))))


def worn(g, name, uv):
    """What a material's picture gives at places, linear."""
    m = g.doc["materials"][0]
    use = m[name] if name in m else m["pbrMetallicRoughness"][name]
    p = pixels(g, g.doc["textures"][use["index"]]["source"])
    means = "paint" if "Color" in name else "normal" if name == "normalTexture" else "data"
    return Worn(p, 0, (33071, 33071), means).at(uv)


def mean(values, faces):
    return values[faces].mean(1)


# --- what is clean stays ---------------------------------------------------------------------------


def test_a_clean_mesh_within_its_limits_keeps_its_points_and_pictures(tmp_path):
    p, f, uv = ball()
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "normals": p, "uv": uv, "material": 0}, pictures=[np.full((64, 64, 3), 90, "u1")],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    done, g = made(tmp_path / "job", source)
    was = Glb.read(source)
    a, b = (x.doc["meshes"][0]["primitives"][0] for x in (was, g))
    for name in a["attributes"]:
        assert np.array_equal(was.table(a["attributes"][name]), g.table(b["attributes"][name]))
    assert np.array_equal(was.table(a["indices"]), g.table(b["indices"])) and g.picture(0) == was.picture(0)
    assert "mended" not in done["tools"] and "thinned" not in done["tools"]
    part, = done["media"]["parts"]
    assert (part["closed"], part["crosses_itself"]) == (True, False)
    assert done["tools"]["meshoptimizer"] and done["tools"]["xatlas"]


# --- mending ---------------------------------------------------------------------------------------


def test_loose_specks_go_and_what_is_fixed_to_it_stays(tmp_path):
    big = ball()[:2]
    specks = [ball(2, 0.006, at)[:2] for at in ((1.2, 0, 0), (0, 1.1, 0.4))]
    stud = ball(2, 0.006, (0, 0, 1.0))[:2]
    source = file(tmp_path / "in.glb", dict(zip(("points", "faces"), joined(big, *specks, stud))))
    done, g = made(tmp_path / "job", source)
    assert done["tools"]["mended"] == "2 loose pieces"
    assert len(one(g).faces) == len(big[1]) + len(stud[1])
    assert done["media"]["extent"][0] == "2"  # nothing beside it counts for its size
    done, g = made(tmp_path / "job", source, specks="0")
    assert len(one(g).faces) == len(big[1]) + 3 * len(stud[1])


def test_a_part_is_never_left_out_as_a_speck_or_as_unseen(tmp_path):
    small, inner = ball(2, 0.006, (1.2, 0, 0))[:2], ball(4, 0.3)[:2]
    source = file(tmp_path / "in.glb", *(dict(points=p, faces=f, name=n) for n, (p, f) in (("ball", ball()[:2]), ("bead", small), ("core", inner))))
    done, _ = made(tmp_path / "job", source, {"parts": [{"name": "bead"}, {"name": "core"}]})
    assert [p["name"] for p in done["media"]["parts"]] == ["ball", "bead", "core"]


@pytest.mark.parametrize("wrong", ["some", "all"])
def test_faces_that_are_turned_over_are_turned_back(tmp_path, wrong):
    p, f, _ = ball()
    over = np.random.default_rng(1).random(len(f)) < (0.3 if wrong == "some" else 2)
    bad = np.where(over[:, None], f[:, ::-1], f)
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": bad, "normals": p if wrong == "some" else -p}))
    d = one(g)
    assert closed(d.points, d.faces) and room(d.points, d.faces) > 4
    n = g.table(d.primitive["attributes"]["NORMAL"]).astype(float)
    assert (dot(mean(n, d.faces), unit(across(d.points, d.faces))) > 0.9).all()  # its normals look out too
    assert f"{over.sum()} faces turned over" in done["tools"]["mended"]


def test_a_shell_inside_that_nobody_sees_goes_unless_the_thing_acts_or_is_of_glass(tmp_path):
    outer, inner = ball()[:2], ball(16, 0.97)[:2]
    p, f = joined(outer, inner)
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": f}))
    assert len(one(g).faces) == len(outer[1]) and "that nobody sees" in done["tools"]["mended"]
    _, g = made(tmp_path / "job", tmp_path / "in.glb", shells=False)
    assert len(one(g).faces) == len(f)
    acts = file(tmp_path / "acts.glb", {"points": p, "faces": f}, more=lambda g: g.doc["meshes"][0]["primitives"][0].update(
        targets=[{"POSITION": g.put(np.zeros((len(p), 3), "f4"))}]))
    assert len(one(made(tmp_path / "job", acts)[1]).faces) == len(f)
    glass = file(tmp_path / "glass.glb", {"points": outer[0], "faces": outer[1], "material": 0}, {"points": inner[0], "faces": inner[1], "material": 1, "name": "part 0"},
                 materials=[{"alphaMode": "BLEND", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 0.2]}}, {}])
    assert sum(len(d.faces) for d in made(tmp_path / "job", glass)[1].drawn()) == len(f)


def test_a_face_that_is_there_twice_is_there_once_and_a_sheet_keeps_both_its_sides(tmp_path):
    p, f, _ = ball()
    twice = np.concatenate([f, f[:40], f[100:130, ::-1]])
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": twice}))
    assert len(one(g).faces) == len(f) and "70 doubled faces" in done["tools"]["mended"]
    assert done["media"]["parts"][0]["closed"]
    sheet, front = np.array([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0.0]]), np.array([[0, 1, 2], [0, 2, 3]])
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": sheet, "faces": np.concatenate([front, front[:, ::-1]])}))
    assert len(one(g).faces) == 4 and not done["media"]["parts"][0]["closed"]


def test_a_small_hole_is_closed_and_wears_what_is_beside_it(tmp_path):
    p, f, uv = ball(40)
    lost = np.linalg.norm(p[f].mean(1) - unit(np.array([0.2, 0.1, 1.0])), axis=1) < 0.03
    assert 2 < lost.sum() < 12
    red = np.zeros((96, 96, 3), "u1")
    red[..., 0] = 200
    source = file(tmp_path / "in.glb", {"points": p, "faces": f[~lost], "normals": p, "uv": uv, "material": 0}, pictures=[red],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    done, g = made(tmp_path / "job", source, holes="0.05")
    d = one(g)
    assert done["media"]["parts"][0]["closed"] and "1 holes closed" in done["tools"]["mended"]
    assert (pixels(g).reshape(-1, 3) == (200, 0, 0)).all()
    assert (dot(unit(across(d.points, d.faces)), unit(d.points[d.faces].mean(1))) > 0.9).all()
    for off in ("0.001", "0"):  # one that is wider than told is meant
        assert not made(tmp_path / "job", source, holes=off)[0]["media"]["parts"][0]["closed"]


def test_a_cup_stays_open_and_a_sheet_a_sheet(tmp_path):
    p, f, _ = ball(20)
    cup = f[p[f].mean(1)[:, 1] < 0.4]
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": cup}))
    assert len(one(g).faces) == len(cup) and "mended" not in done["tools"]
    leaf = np.array([[0, 0, 0], [0.01, 0, 0], [0.01, 0.01, 0], [0, 0.01, 0.0]]) + (0, 1, 0)
    source = file(tmp_path / "in.glb", dict(zip(("points", "faces"), joined((p, f), (leaf, np.array([[0, 1, 2], [0, 2, 3]]))))))
    assert len(one(made(tmp_path / "job", source)[1]).faces) == len(f) + 2


# --- within the limits -----------------------------------------------------------------------------


def coloured(p):
    return np.clip(p * 0.35 + 0.5, 0, 1)


def painted_ball(n, size=512):
    """A ball whose picture says where on it one is, on a green ground that no triangle wears."""
    p, f, uv = ball(n)
    fine, _, at = ball(size)
    picture = np.zeros((size, size, 3), "u1")
    picture[..., 1] = 255
    x = np.round(at * size - 0.5).astype(int)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            picture[x[:, 1] + dy, x[:, 0] + dx] = np.rint(encoded(coloured(unit(fine))) * 255)
    return p, f, uv, picture


def test_thinned_it_keeps_its_form_and_its_colours_over_the_seams(tmp_path):
    p, f, uv, picture = painted_ball(64)
    rough = np.zeros((64, 64, 3), "u1") + np.array([0, 77, 200], "u1")
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "normals": p, "uv": uv, "material": 0}, pictures=[picture, rough],
                  materials=[{"name": "skin", "doubleSided": True, "pbrMetallicRoughness": {
                      "baseColorFactor": [1, 0.5, 1, 1], "baseColorTexture": {"index": 0}, "metallicRoughnessTexture": {"index": 1}},
                      "occlusionTexture": {"index": 1, "strength": 0.5}}])
    done, g = made(tmp_path / "job", source, limits(3000, 256))
    d, media = one(g), done["media"]
    assert 2500 < media["triangles"] <= 3000 and media["parts"][0]["closed"] and "49152 triangles to" in done["tools"]["thinned"]
    assert np.abs(np.linalg.norm(d.points, axis=1) - 1).max() < 0.005
    assert all(max(q["width"], q["height"]) <= 256 for q in media["pictures"]) and {q["name"] for q in media["pictures"]} == {
        "colour", "metal and roughness", "occlusion", "normal"}
    m = g.doc["materials"][0]
    assert m["name"] == "skin" and m["doubleSided"] and m["pbrMetallicRoughness"]["baseColorFactor"] == [1, 0.5, 1, 1]
    assert m["occlusionTexture"]["index"] == m["pbrMetallicRoughness"]["metallicRoughnessTexture"]["index"]  # one picture, as it was
    at = d.primitive["attributes"]
    uv = g.table(at["TEXCOORD_0"]).astype(float)
    for share in np.random.default_rng(0).dirichlet((1, 1, 1), 8):  # anywhere on the triangles, their edges too
        there = np.einsum("k,nkd->nd", share, uv[d.faces]), np.einsum("k,nkd->nd", share, d.points[d.faces])
        assert np.abs(worn(g, "baseColorTexture", there[0]) - coloured(unit(there[1]))).max() < 0.03
        assert np.abs(worn(g, "metallicRoughnessTexture", there[0]) * 255 - (0, 77, 200)).max() < 1
    n = g.table(at["NORMAL"]).astype(float)
    assert (dot(unit(n), unit(d.points)) > 0.98).all()


def seen_normals(g, d, share):
    """What the engine makes of the normal map (``tangentNormal`` in shaders/package/palladion/shader.slang)."""
    at = d.primitive["attributes"]
    mix = lambda k: np.einsum("k,nkd->nd", share, g.table(at[k]).astype(float)[d.faces])  # noqa: E731
    n, t = unit(mix("NORMAL")), g.table(at["TANGENT"]).astype(float)[d.faces]
    way = unit(np.einsum("k,nkd->nd", share, t[:, :, :3]))
    m = worn(g, "normalTexture", mix("TEXCOORD_0")) * 2 - 1
    return unit(way * m[:, :1] + np.cross(n, way) * t[:, 0, 3:] * m[:, 1:2] + n * m[:, 2:3])


def test_relief_that_the_triangles_lose_is_in_the_normal_map(tmp_path):
    p, f, _ = ball(160, bumps=0.004)
    source = file(tmp_path / "in.glb", {"points": p, "faces": f})
    done, g = made(tmp_path / "job", source, limits(2000, 1024))
    d = one(g)
    share = np.array([0.4, 0.35, 0.25])
    at = unit(np.einsum("k,nkd->nd", share, d.points[d.faces]))
    e = 1e-5  # the true normal of the bumps, from their slope
    slope = np.stack([(_bump(at + e * w) - _bump(at - e * w)) / (2 * e) for w in np.eye(3)], 1) * 0.004
    true = unit(at - (slope - dot(slope, at)[:, None] * at))
    off = lambda n: np.degrees(np.arccos(np.clip(dot(n, true), -1, 1))).mean()  # noqa: E731
    flat = off(unit(across(d.points, d.faces)))
    assert flat > 2 and off(seen_normals(g, d, share)) < flat / 4
    done, _ = made(tmp_path / "job", source, limits(2000), relief=False)
    assert done["media"]["pictures"] == []


def test_a_normal_map_is_carried_into_the_new_layout(tmp_path):
    p, f, uv = ball(48)
    tilt = np.array([0.45, 0.3, np.sqrt(1 - 0.45**2 - 0.3**2)])
    flat = np.zeros((64, 64, 3), "u1") + np.rint((tilt * 0.5 + 0.5) * 255).astype("u1")
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "normals": p, "uv": uv, "material": 0}, pictures=[flat],
                  materials=[{"normalTexture": {"index": 0, "scale": 0.5}}])
    _, g = made(tmp_path / "job", source, limits(2500))
    d, share = one(g), np.full(3, 1 / 3)
    assert "scale" not in g.doc["materials"][0]["normalTexture"]
    # On a sheet of the ball, u grows along one way and falling v along another: what the first map says there.
    q, was = p[f], uv[f]
    e1, e2, a, b = q[:, 1] - q[:, 0], q[:, 2] - q[:, 0], was[:, 1] - was[:, 0], was[:, 2] - was[:, 0]
    along = (e1 * b[:, 1:] - e2 * a[:, 1:]) / (a[:, :1] * b[:, 1:] - b[:, :1] * a[:, 1:])
    n = unit(q.mean(1))
    along = unit(along - dot(along, n)[:, None] * n)
    down = (e2 * a[:, :1] - e1 * b[:, :1]) / (a[:, :1] * b[:, 1:] - b[:, :1] * a[:, 1:])
    side = np.cross(n, along)
    side *= np.where(dot(side, down) < 0, 1, -1)[:, None]  # a map's green looks up the picture
    told = unit(0.5 * (along * tilt[0] + side * tilt[1]) + n * tilt[2])
    from scipy.spatial import cKDTree

    far, near = cKDTree(n).query(unit(d.points[d.faces].mean(1)))
    got = seen_normals(g, d, share)
    turned = np.degrees(np.arccos(np.clip(dot(got, told[near]), -1, 1)))
    assert np.quantile(turned, 0.95) < 4
    # The hand is the one that the engine works out itself where a mesh bends (``with_tangents``, v upwards).
    at = d.primitive["attributes"]
    n, t, uv = (g.table(at[k]).astype(float)[d.faces] for k in ("NORMAL", "TANGENT", "TEXCOORD_0"))
    a, b = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    assert (np.sign(-(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0])) == t[:, 0, 3]).mean() > 0.999


@pytest.mark.parametrize("mode,coverage", [("BLEND", .4), ("OPAQUE", 1)])
def test_a_glass_pane_lets_what_is_behind_it_show_and_keeps_its_gloss(tmp_path, mode, coverage):
    p, f, _ = ball(5)
    name = "KHR_materials_transmission"
    glass = {"name": "pane", "alphaMode": mode, "extensions": {name: {"transmissionFactor": 1}},
             "pbrMetallicRoughness": {"baseColorFactor": [.7, .8, .9, .4], "metallicFactor": 0, "roughnessFactor": .2}}
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "material": 0}, materials=[glass],
                  more=lambda g: g.doc.update(extensionsUsed=[name], extensionsRequired=[name]))
    done, g = made(tmp_path / "job", source)
    m = g.doc["materials"][0]
    assert m["alphaMode"] == "BLEND" and name not in m.get("extensions", {}) and name not in g.doc.get("extensionsRequired", ())
    assert m["pbrMetallicRoughness"]["baseColorFactor"] == pytest.approx([.7, .8, .9, coverage * .04])
    assert m["pbrMetallicRoughness"]["roughnessFactor"] == .2 and "opacity" in done["tools"]["glass"]


def test_a_colour_shared_by_all_points_multiplies_only_their_own_material(tmp_path):
    p, f, uv = ball(6)
    part = {"points": p, "faces": f, "uv": uv, "material": 0}
    picture = np.full((8, 8, 3), 120, "u1")
    material = {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "baseColorFactor": [.5, .8, 1, 1]}}
    source = file(tmp_path / "in.glb", {**part, "colours": np.ones((len(p), 4))},
                  {**part, "points": p + 3, "colours": np.tile([.2, .5, 1], (len(p), 1))}, pictures=[picture], materials=[material])
    _, g = made(tmp_path / "job", source)
    a, b = [d.primitive for d in g.drawn()]
    assert all("COLOR_0" not in q["attributes"] for q in (a, b))
    assert g.doc["materials"][a["material"]] == material
    assert g.doc["materials"][b["material"]]["pbrMetallicRoughness"]["baseColorFactor"] == pytest.approx([.1, .4, 1, 1])
    assert g.picture(0) == png(picture)


@pytest.mark.parametrize("limit", [2000, 60000])
def test_colours_that_points_have_become_a_picture(tmp_path, limit):
    p, f, _ = ball(64)
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "colours": coloured(p)})
    _, g = made(tmp_path / "job", source, limits(limit))
    d = one(g)
    at = d.primitive["attributes"]
    assert "COLOR_0" not in at
    got = worn(g, "baseColorTexture", mean(g.table(at["TEXCOORD_0"]).astype(float), d.faces))[:, :3]
    assert np.abs(got - coloured(unit(mean(d.points, d.faces)))).max() < 0.03


def test_a_mesh_with_bones_and_shapes_is_thinned_with_them(tmp_path):
    p, f, _ = ball(48)
    share = np.clip(p[:, 1] * 0.5 + 0.5, 0, 1)
    grin = np.where(p[:, 2:] > 0.5, (p[:, 2:] - 0.5) * (0, 0.3, 0.1), 0)

    def more(g):
        n = len(p)
        prim = g.doc["meshes"][0]["primitives"][0]
        prim["attributes"]["JOINTS_0"] = g.put(np.tile(np.array([0, 1, 0, 0], "u1"), (n, 1)))
        prim["attributes"]["WEIGHTS_0"] = g.put(np.stack([1 - share, share, 0 * share, 0 * share], 1).astype("f4"))
        prim["targets"] = [{"POSITION": g.put(grin.astype("f4"))}]
        g.doc["meshes"][0]["extras"] = {"targetNames": ["grin"]}
        g.doc["skins"] = [{"joints": [1, 2]}]
        g.doc["nodes"][0]["skin"] = 0
        g.doc["nodes"] += [{"name": "hip", "children": [2]}, {"name": "head"}]
        g.doc["scenes"][0]["nodes"] = [0, 1]
        g.doc["animations"] = [{"channels": [{"sampler": 0, "target": {"node": 2, "path": "translation"}}],
                                "samplers": [{"input": g.put(np.array([0, 1], "f4")), "output": g.put(np.array([[0, 0, 0], [0, 1, 0]], "f4"))}]}]

    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": f}, more=more), limits(3000))
    assert done["media"]["joints"] == 2 and done["media"]["shapes"] == ["grin"] and done["media"]["triangles"] <= 3000
    prim = g.doc["meshes"][0]["primitives"][0]
    at = {k: g.table(v).astype(float) for k, v in prim["attributes"].items()}
    q = at["POSITION"]
    assert np.abs(at["WEIGHTS_0"][:, 1] - np.clip(q[:, 1] * 0.5 + 0.5, 0, 1)).max() < 1e-5 and (at["JOINTS_0"][:, 1] == 1).all()
    moved = g.table(prim["targets"][0]["POSITION"])
    assert np.abs(moved - np.where(q[:, 2:] > 0.5, (q[:, 2:] - 0.5) * (0, 0.3, 0.1), 0)).max() < 1e-5
    assert g.table(g.doc["animations"][0]["samplers"][0]["output"])[1].tolist() == [0, 1, 0]
    # Where it is bent, it is bent as the rich one is: the lids and the lips are where the triangles are.
    assert (np.abs(q[:, 2] - 0.5) < 0.1).sum() > 60


def test_parts_and_materials_stay_themselves_and_share_the_limit(tmp_path):
    p, f, _ = ball(48)
    small = ball(24, 0.3)[:2]
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "name": "body", "material": 0},
                  {"points": small[0], "faces": small[1], "name": "lamp", "material": 1, "node": {"translation": [0, 1.5, 0], "scale": [-1, 1, 1]}},
                  {"points": p, "faces": f, "name": "twin", "node": {"translation": [3, 0, 0]}},
                  materials=[{"name": "clay"}, {"name": "light", "emissiveFactor": [1, 1, 0]}],
                  more=lambda g: g.doc["nodes"][2].update(mesh=0))  # one mesh, standing twice
    done, g = made(tmp_path / "job", source, {**limits(6000), "parts": [{"name": "lamp"}, {"name": "body"}]})
    its = {d.part: d for d in g.drawn()}
    assert list(its) == ["body", "lamp", "twin"] and 5000 < done["media"]["triangles"] <= 6000
    assert its["body"].primitive is its["twin"].primitive and all(q["closed"] for q in done["media"]["parts"])
    name = lambda d: g.doc["materials"][d.primitive["material"]]["name"]  # noqa: E731
    assert (name(its["body"]), name(its["lamp"])) == ("clay", "light") and len(its["lamp"].faces) > 100
    lamp = its["lamp"]
    assert lamp.mirrored and room(lamp.points - lamp.points.mean(0), lamp.faces) < 0  # its node turns it over, as it did


def test_a_small_part_is_not_lost_when_much_is_thinned(tmp_path):
    bead = ball(8, 0.004, (0, 0, 1.1))[:2]
    source = file(tmp_path / "in.glb", *(dict(points=p, faces=f, name=n) for n, (p, f) in (("ball", ball(64)[:2]), ("bead", bead))))
    done, _ = made(tmp_path / "job", source, limits(300))
    assert [p["name"] for p in done["media"]["parts"]] == ["ball", "bead"] and done["media"]["triangles"] <= 300


def test_what_cannot_be_kept_within_the_limits_is_refused_with_the_reason(tmp_path):
    p, f, _ = ball()
    source = file(tmp_path / "in.glb", {"points": p, "faces": f})
    assert "it was asked not to be thinned" in run(tmp_path / "job", source, limits(100), thin=False)["reason"]
    assert "the limit is 6" in run(tmp_path / "job", source, limits(6))["reason"]
    assert "level is 'up'" in run(tmp_path / "job", source, level="up")["reason"]


def test_a_picture_over_the_limit_takes_nothing_in_from_beside_its_pieces(tmp_path):
    p, f, uv, picture = painted_ball(24, 768)
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "normals": p, "uv": uv, "material": 0}, pictures=[picture],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    done, g = made(tmp_path / "job", source, limits(60000, 100))
    assert (done["media"]["pictures"][0]["width"], done["media"]["pictures"][0]["height"]) == (100, 100)
    was, d = Glb.read(source), one(g)
    assert np.array_equal(was.table(0), g.table(d.primitive["attributes"]["POSITION"]))
    got = worn(g, "baseColorTexture", uv)
    assert np.abs(got - coloured(p)).max() < 0.06


def test_a_layout_that_repeats_its_picture_is_kept(tmp_path):
    n = 60
    v, u = np.mgrid[0:n + 1, 0:n + 1] / n
    p = np.stack([u.ravel() * 2 - 1, v.ravel() * 2 - 1, 0.02 * np.sin(9 * u.ravel())], 1)
    i = (np.arange(n)[:, None] * (n + 1) + np.arange(n)).ravel()
    f = np.concatenate([np.stack([i, i + 1, i + n + 2], 1), np.stack([i, i + n + 2, i + n + 1], 1)])
    uv = np.stack([u.ravel(), v.ravel()], 1) * 12  # tiles
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[np.full((32, 32, 3), 9, "u1")],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    done, g = made(tmp_path / "job", source, limits(800, 32))
    d = one(g)
    q, got = g.table(d.primitive["attributes"]["POSITION"]), g.table(d.primitive["attributes"]["TEXCOORD_0"])
    assert done["media"]["triangles"] <= 800 and np.allclose(got, (q[:, :2] + 1) * 6, atol=1e-4)


def test_the_same_mesh_gives_the_same_bytes(tmp_path):
    p, f, uv, picture = painted_ball(64)
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[picture],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    a, b = (made(tmp_path / k, source, limits(20000))[1].bytes() for k in ("a", "b"))
    assert a == b


def test_what_is_narrower_than_a_point_of_its_picture_wears_its_own_colour(tmp_path):
    """Needles beside a ball that needs few points: each is a piece of the layout with none of the picture's points over it."""
    needles = [box((x, y, 1.02), (x + 0.3, y + 0.002, 1.022)) for x in (-0.6, -0.2, 0.2) for y in np.linspace(-0.6, 0.6, 9)]
    p, f, _ = ball(32)
    p, f = joined((p, f[np.linalg.norm(p[f].mean(1) - (0, -1, 0), axis=1) > 0.05]), *needles)  # a hole has it laid out anew
    colours = np.where(np.arange(len(p))[:, None] < len(p) - 8 * len(needles), (0.0, 0, 1), (1.0, 0, 0))
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": f, "colours": colours}), holes="0.05")
    d = one(g)
    red = d.points[d.faces][:, :, 2].min(1) > 0.99
    uv = g.table(d.primitive["attributes"]["TEXCOORD_0"]).astype(float)[d.faces]
    assert red.sum() == 12 * len(needles) and done["media"]["pictures"][0]["width"] < 400
    for share in np.random.default_rng(0).dirichlet((0.5, 0.5, 0.5), 8):
        got = worn(g, "baseColorTexture", np.einsum("k,nkd->nd", share, uv))[:, :3]
        assert np.abs(got - np.where(red[:, None], (1, 0, 0), (0, 0, 1))).max() < 0.02


def test_all_that_wears_a_material_gets_a_new_layout_or_none(tmp_path):
    p, f, uv, picture = painted_ball(32)
    open_ = f[np.linalg.norm(p[f].mean(1) - unit(np.array([0.2, 0.1, 1.0])), axis=1) > 0.05]
    parts = [{"points": p + at, "faces": h, "normals": p, "uv": uv, "material": 0} for at, h in (((0, 0, 0), open_), ((3, 0, 0), f))]
    source = file(tmp_path / "in.glb", *parts, pictures=[picture], materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    done, g = made(tmp_path / "job", source, {"extent": ["5", "2", "2"]}, holes="0.05")
    assert "holes closed" in done["tools"]["mended"]
    for d in g.drawn():
        middle = mean(d.points, d.faces) - (d.points.min(0) + d.points.max(0)) / 2
        got = worn(g, "baseColorTexture", mean(g.table(d.primitive["attributes"]["TEXCOORD_0"]).astype(float), d.faces))[:, :3]
        assert np.quantile(np.abs(got - coloured(unit(middle))).max(1), 0.98) < 0.05


def test_a_small_piece_of_another_material_is_not_lost_when_much_is_thinned(tmp_path):
    lamp = ball(6, 0.01, (0, 0, 1.0))[:2]
    source = file(tmp_path / "in.glb", *(dict(points=p, faces=f, material=i) for i, (p, f) in enumerate((ball(64)[:2], lamp))),
                  materials=[{"name": "clay"}, {"name": "light", "emissiveFactor": [1, 1, 1]}],
                  more=lambda g: (g.doc["meshes"][0]["primitives"].extend(g.doc["meshes"].pop()["primitives"]), g.doc["nodes"].pop(), g.doc["scenes"][0]["nodes"].pop()))
    done, g = made(tmp_path / "job", source, limits(400))
    assert done["media"]["triangles"] <= 400 and {g.doc["materials"][d.primitive["material"]]["name"] for d in g.drawn()} == {"clay", "light"}


def test_what_was_turned_over_has_its_normals_with_it_when_it_is_thinned_on_its_own_layout(tmp_path):
    p, f, uv = ball(48)
    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": f[:, ::-1], "normals": -p, "uv": uv}), limits(3000), layout="own")
    d = one(g)
    assert "turned over" in done["tools"]["mended"] and done["media"]["triangles"] <= 3000
    assert (dot(mean(g.table(d.primitive["attributes"]["NORMAL"]).astype(float), d.faces), unit(d.points[d.faces].mean(1))) > 0.9).all()


def test_two_parts_keep_the_faces_that_they_have_in_common(tmp_path):
    p, f = box(*CUBE)
    done, _ = made(tmp_path / "job", file(tmp_path / "in.glb", *(dict(points=p, faces=f, name=n) for n in ("lid", "pot"))))
    assert [q["triangles"] for q in done["media"]["parts"]] == [12, 12]


def test_a_texture_that_names_a_sampler_the_file_lacks_is_read_as_one_without(tmp_path):
    p, f, uv, picture = painted_ball(24)
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[picture],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}], more=lambda g: g.doc["textures"][0].update(sampler=2))
    done, _ = made(tmp_path / "job", source, limits(9000))
    assert "left" not in done["tools"]


# --- somebody's work -------------------------------------------------------------------------------


def test_the_colours_of_points_and_of_the_picture_multiply_in_linear_light(tmp_path):
    p, f, uv = ball(12)
    picture = np.full((32, 32, 3), 128, "u1")
    colour = np.linspace(.1, .8, len(p))[:, None] * np.ones(3)
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": uv, "colours": colour, "material": 0}, pictures=[picture],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])
    _, g = made(tmp_path / "job", source)
    d = one(g)
    at = d.primitive["attributes"]
    assert "COLOR_0" not in at
    got = worn(g, "baseColorTexture", mean(g.table(at["TEXCOORD_0"]).astype(float), d.faces))[:, :3]
    assert np.quantile(got, [.1, .9]) == pytest.approx([.17 * .216, .73 * .216], abs=.012)


def test_glass_with_a_map_is_refused_before_asking_for_approval(tmp_path):
    p, f, uv = ball(5)
    glass = {"extensions": {"KHR_materials_transmission": {"transmissionFactor": 1, "transmissionTexture": {"index": 0}}}}
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, materials=[glass], pictures=[np.full((8, 8, 3), 120, "u1")])
    done = run(tmp_path / "job", source)
    assert not done["ok"] and "transmission" in done["reason"] and "opacity" in done["reason"]


def _moved(g):
    g.doc["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["extensions"] = {"KHR_texture_transform": {"scale": [-1, 1]}}


def _coated(g):
    g.doc["materials"][0]["extensions"] = {"KHR_materials_clearcoat": {"clearcoatFactor": 1, "clearcoatNormalTexture": {"index": 0, "scale": 0.5}}}


def _squares(g):
    g.doc["samplers"] = [{"magFilter": 9728}]
    g.doc["textures"][0]["sampler"] = 0


def _twice(g):
    g.doc["nodes"].append({"name": "twin", "mesh": 0, "translation": [3, 0, 0]})
    g.doc["scenes"][0]["nodes"].append(1)


@pytest.mark.parametrize("more, why", [(_moved, "moves its picture"), (_coated, "clearcoatNormalTexture"), (_squares, "squares"), (_twice, "several places")])
def test_a_mesh_that_says_more_than_a_generator_does_keeps_its_layout_and_its_materials(tmp_path, more, why):
    p, f, uv, picture = painted_ball(48)
    inner = ball(8, 0.5)[:2]  # hidden, and left
    points, faces = joined((p, f), inner)
    source = file(tmp_path / "in.glb", {"points": points, "faces": faces, "uv": np.concatenate([uv, np.zeros((len(inner[0]), 2))]), "material": 0},
                  pictures=[picture], materials=[{"name": "skin", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}], more=more)
    done, g = made(tmp_path / "job", source, limits(9000))
    was = Glb.read(source)
    assert why in done["tools"]["left"] and "mended" not in done["tools"] and 6000 < done["media"]["triangles"] <= 9000
    assert g.doc["materials"] == was.doc["materials"] and g.picture(0) == was.picture(0)
    d = next(g.drawn())
    assert np.linalg.norm(d.points[d.faces].mean(1) - d.points.mean(0), axis=1).min() < 0.6
    q, got = (g.table(d.primitive["attributes"][k]).astype(float) for k in ("POSITION", "TEXCOORD_0"))
    out = np.linalg.norm(q, axis=1) > 0.9
    assert np.abs(Worn(picture, 0, (33071, 33071), "paint").at(got[out]) - coloured(unit(q[out]))).max() < 0.05


def test_a_mesh_is_measured_with_its_copies_and_in_the_shape_that_it_is_saved_with(tmp_path):
    p, f = box((0, 0, 0), (1, 1, 1))

    def more(g):
        g.doc["nodes"][0]["extensions"] = {"EXT_mesh_gpu_instancing": {"attributes": {
            "TRANSLATION": g.put(np.array([[0, 0, 0], [4, 0, 0]], "f4")), "SCALE": g.put(np.array([[1, 1, 1], [1, 2, 1]], "f4"))}}}
        g.doc["meshes"][0]["primitives"][0]["targets"] = [{"POSITION": g.put((p[:, 1:2] * (0, 1, 0)).astype("f4"))}]
        g.doc["meshes"][0]["weights"] = [0.5]

    source = file(tmp_path / "in.glb", {"points": p, "faces": f}, more=more)
    media = measure(source)
    assert (media["extent"], media["triangles"]) == (["5", "1", "3"], 24)
    assert made(tmp_path / "job", source, {"extent": ["9", "9", "6"]})[0]["media"]["extent"] == ["10", "2", "6"]
    assert "the limit is 20" in run(tmp_path / "job", source, limits(20))["reason"]


# --- pictures and tables ---------------------------------------------------------------------------


def _webp(pixels):
    out = io.BytesIO()
    Image.fromarray(pixels).save(out, "WEBP", lossless=True)
    return out.getvalue()


def test_the_picture_that_is_drawn_is_the_one_that_is_measured_and_made_smaller(tmp_path):
    p, f, uv = ball(4)

    def more(g):
        g.doc["images"].append({"bufferView": g.hold(_webp(np.full((64, 64, 3), 200, "u1"))), "mimeType": "image/webp"})
        g.doc["textures"][0]["extensions"] = {"EXT_texture_webp": {"source": 1}}

    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": uv, "material": 0}, pictures=[np.zeros((8, 8, 3), "u1")],
                  materials=[{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}], more=more)
    assert measure(source)["pictures"][0]["width"] == 64
    done, g = made(tmp_path / "job", source, limits(9000, 32))
    assert done["media"]["pictures"][0]["width"] == 32 and (pixels(g) == 200).all() and len(g.doc["images"]) == 1


def test_a_picture_that_goes_on_over_its_side_counts_whole_and_one_worn_in_two_ways_is_not_made_smaller(tmp_path):
    p, f, _ = ball(4)
    half = np.zeros((64, 64, 3), "u1")
    half[:, 32:] = 255
    use = {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}
    source = file(tmp_path / "in.glb", {"points": p, "faces": f, "uv": np.stack([1.1 + 0.1 * p[:, 0], 0.5 + 0.1 * p[:, 1]], 1), "material": 0}, pictures=[half],
                  materials=[use], more=lambda g: (g.doc.update(samplers=[{"wrapS": 33071, "wrapT": 33071}]), g.doc["textures"][0].update(sampler=0)))
    got = pixels(made(tmp_path / "job", source, limits(9000, 16))[1])
    assert (got[:, 9:] == 255).all() and (got[:, :7] == 0).all()
    use["pbrMetallicRoughness"]["metallicRoughnessTexture"] = {"index": 0}
    source = file(tmp_path / "two.glb", {"points": p, "faces": f, "uv": p[:, :2] * 0.4 + 0.5, "material": 0}, pictures=[half], materials=[use])
    assert "worn as data and as paint" in run(tmp_path / "job", source, limits(9000, 16))["reason"]


def test_the_packed_copy_of_a_table_goes_with_the_places_that_it_names(tmp_path):
    p, f, _ = ball(4)

    def more(g):
        g.doc["meshes"][0]["primitives"][0]["extensions"] = {"KHR_draco_mesh_compression": {"bufferView": g.hold(b"old"), "attributes": {"POSITION": 0}}}
        g.doc["bufferViews"][0]["extensions"] = {"EXT_meshopt_compression": {"buffer": 0, "byteOffset": 9, "byteLength": 9}}
        g.doc["extensionsUsed"] = ["KHR_draco_mesh_compression", "EXT_meshopt_compression"]

    _, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p, "faces": f}, more=more))
    assert "compression" not in json.dumps(g.doc) and len(g.doc["bufferViews"]) == 2


# --- how it stands ---------------------------------------------------------------------------------


def turn(axis, degrees):
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]] if axis == "x" else [[c, 0, s], [0, 1, 0], [-s, 0, c]])


@pytest.mark.parametrize("told", ["40", "70"])
def test_what_was_drawn_from_above_and_three_quarters_stands_up_and_faces_us(tmp_path, told):
    """A box with a nose, lopsided from front to back, tipped by 20 degrees and turned by 50."""
    p, f = joined(box((-0.5, 0, -0.8), (0.5, 0.6, 0.8)), box((-0.1, 0.3, 0.8), (0.1, 0.5, 1.2)), box((-0.3, 0.6, 0.1), (0.3, 1.0, 0.6)))
    m = turn("x", 20) @ turn("y", 50)
    source = file(tmp_path / "in.glb", {"points": p @ m.T, "faces": f})
    done, g = made(tmp_path / "job", source, {"extent": ["1", "2", "1"], "origin": "ground"}, level="rest", faced=True, turned=told)
    d = one(g)
    assert np.allclose(d.points - d.points.min(0), p - p.min(0), atol=0.02), done["tools"]
    lean, by = done["tools"]["stood"].split(", ")
    assert lean == "leaned by 20.0 degrees" and abs(float(by.split()[-2]) - 50) <= 1


def test_a_chair_that_looks_to_the_other_side_than_told_is_found_there(tmp_path):
    p, f = joined(box((-0.5, 0, -0.5), (0.5, 0.4, 0.5)), box((-0.5, 0.4, -0.5), (0.5, 1.8, -0.3)))
    source = file(tmp_path / "in.glb", {"points": p @ turn("y", 45).T, "faces": f})
    done, g = made(tmp_path / "job", source, {"extent": ["1", "1", "1.8"], "origin": "ground"}, faced=True, turned="-40")
    assert np.allclose(one(g).points, p, atol=0.02) and done["tools"]["stood"].endswith("degrees, to the other side than was told")


def test_what_is_alike_on_all_sides_or_on_none_is_left_as_it_was(tmp_path):
    jar, _ = made(tmp_path / "job", file(tmp_path / "in.glb", dict(zip(("points", "faces"), ball()[:2]))), faced=True, turned="10")
    assert jar["tools"]["stood"] == "alike on no side, so taken as turned by 10 degrees"


def test_a_boat_is_laid_the_way_it_is_thinnest_with_its_bones(tmp_path):
    p, f = box((-1, -0.2, -3), (1, 0.2, 3))
    m = turn("x", 30)

    def more(g):
        g.doc["meshes"][0]["primitives"][0]["attributes"].update(
            JOINTS_0=g.put(np.zeros((8, 4), "u1")), WEIGHTS_0=g.put(np.tile(np.array([1, 0, 0, 0], "f4"), (8, 1))))
        g.doc["skins"], g.doc["nodes"][0]["skin"] = [{"joints": [1]}], 0
        g.doc["nodes"].append({"name": "keel"})
        g.doc["scenes"][0]["nodes"] = [0, 1]

    done, g = made(tmp_path / "job", file(tmp_path / "in.glb", {"points": p @ m.T, "faces": f}, more=more), {"exact": "y", "extent": ["2", "6", "1"]}, level="flat")
    assert [float(v) for v in done["media"]["extent"]] == pytest.approx([2, 6, 0.4], abs=0.02)


def test_a_thing_fits_into_its_room_and_touches_it(tmp_path):
    source = file(tmp_path / "in.glb", dict(zip(("points", "faces"), box((0, 0, 0), (1, 2, 4)))))  # wide, high, deep in the file
    done, _ = made(tmp_path / "job", source, {"exact": "room", "extent": ["3", "2", "3"]})
    assert done["media"]["extent"] == ["0.5", "2", "1"]


def _places(g):
    """Each node of the scene in the engine's axes, the thing's own by its room's corners."""
    at = {n["name"]: (m[0, 3], -m[2, 3], m[1, 3]) for _, n, m in g.nodes()}
    low, high = g.box()
    return at, [(low[0], -high[2], low[1]), (high[0], -low[2], high[1])]


@pytest.mark.parametrize("origin", ["ground", "middle", "top", "part:hook", "part:kettle"])
def test_it_takes_its_stand_ins_place_with_the_points_that_its_author_named(tmp_path, origin):
    form = {"extent": ["1", "2", "4"], "origin": origin, "parts": [{"name": "kettle"}, *({"name": n, "box": [at, at]} for n, at in (
        ("hook", ["0.1", "0.2", "3"]), ("foot", ["-0.3", "0", "0"])))]}
    (tmp_path / "standin.glb").write_bytes(standin({**FORM, **form}))
    parts = [dict(zip(("points", "faces"), box(*b)), name=n) for n, b in (("body", ((2, 0, 0), (3, 3, 2))), ("lid", ((2, 3, 0), (3, 4, 2))))]
    _, g = made(tmp_path / "job", file(tmp_path / "in.glb", *parts), form)
    (at, corners), (there, room_) = _places(g), _places(Glb.read(tmp_path / "standin.glb"))
    assert np.allclose(corners, room_, atol=1e-5) and all(np.allclose(at[k], there[k], atol=1e-5) for k in ("hook", "foot"))
    assert g.doc["nodes"][g.roots()[0]]["name"] == "kettle" and {"body", "lid"} < set(at)


def test_a_part_that_moves_must_be_in_the_file_and_may_be_the_origin(tmp_path):
    parts = [dict(zip(("points", "faces"), box(*b)), name=n) for n, b in (("body", ((0, 0, 0), (1, 1, 1))), ("lid", ((0, 1, 0), (1, 2, 1))))]
    source, form = file(tmp_path / "in.glb", *parts), {"parts": [{"name": "lid", "moves": True}], "origin": "part:lid"}
    _, g = made(tmp_path / "job", source, form)
    assert np.allclose(g.box(), [(-.5, -1.5, -.5), (.5, .5, .5)]) and g.doc["nodes"][g.roots()[0]]["name"] == "thing"
    _, g = made(tmp_path / "job", source, {"parts": [{"name": "pot"}, *form["parts"]]})
    assert g.doc["nodes"][g.roots()[0]]["name"] == "pot"
    one_ = file(tmp_path / "one.glb", parts[0])
    assert "no part named 'lid'" in run(tmp_path / "job", one_, form)["reason"]


# --- crossing itself -------------------------------------------------------------------------------


CUBE = ((0, 0, 0), (1, 1, 1))


@pytest.mark.parametrize("other, crosses", [
    (((0.5, 0.4, 0.3), (1.5, 1.4, 1.3)), True),  # through one another
    (((0.4, 0.4, -1), (0.6, 0.6, 2)), True),  # a stick through it
    (((1, 0, 0), (2, 1, 1)), False),  # side by side, a face shared
    (((1, 0.25, 0.25), (2, 0.75, 0.75)), False),  # lying on it, no point shared
    (((1, 1, 0), (2, 2, 1)), False),  # along an edge
    (((1, 1, 1), (2, 2, 2)), False),  # at a corner
    (((0.2, 0.2, 0.2), (0.8, 0.8, 0.8)), False),  # one inside the other
    (((3, 0, 0), (4, 1, 1)), False)])
def test_what_goes_through_itself_and_what_only_touches(tmp_path, other, crosses):
    p, f = joined(box(*CUBE), box(*other))
    m = turn("x", 17) @ turn("y", 31)
    for q in (p, p @ m.T, p @ m.T * 1e-3 + 5):
        assert bool(len(crossings(q, f))) == crosses
    media = measure(file(tmp_path / "x.glb", {"points": p, "faces": f}))
    assert media["parts"][0]["crosses_itself"] is crosses and media["unread"] is None
    assert not crosses or run(tmp_path / "job", tmp_path / "x.glb")["ok"]  # a measure, and no reason to refuse


def test_a_ball_through_a_ball_is_told_pair_by_pair():
    p, f = joined(ball(20)[:2], ball(20, 1.0, (0.7, 0.2, 0.1))[:2])
    got = crossings(p, f)
    half = len(f) // 2
    assert (got[:, 0] < half).all() and (got[:, 1] >= half).all() and 100 < len(got) < 600
    p, f, _ = ball(20)
    assert len(crossings(p, f)) == 0


def test_two_parts_that_cross_do_not_cross_themselves(tmp_path):
    boxes = [dict(zip(("points", "faces"), box(*b))) for b in (CUBE, ((0.5, 0.4, 0.3), (1.5, 1.4, 1.3)))]
    assert [q["crosses_itself"] for q in measure(file(tmp_path / "x.glb", *boxes))["parts"]] == [False, False]


def test_where_it_cannot_be_told_it_says_so(tmp_path, monkeypatch):
    from palladion_materializer.recipes import crossing

    def fails(*_):
        raise RuntimeError("no rays today")

    monkeypatch.setattr(crossing, "Rays", fails)
    media = measure(file(tmp_path / "x.glb", dict(zip(("points", "faces"), box(*CUBE)))))
    assert media["parts"][0]["crosses_itself"] is None and "no rays today" in media["unread"] and media["extent"] == ["1", "1", "1"]


# --- the table -------------------------------------------------------------------------------------


def test_the_table_says_what_the_recipe_takes_and_loads_nothing_heavy():
    assert set(DEFAULT["thing"].parameters) == set(thing.DEFAULTS)
    code = "import sys, palladion_materializer.formats, palladion_materializer.formats.recipes; print([m for m in ('numpy', 'scipy', 'PIL', 'embreex', 'xatlas', 'wasmtime') if m in sys.modules])"
    assert subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, check=True).stdout.strip() == "[]"


def test_a_primitive_that_is_nothing_but_specks_goes_whole(tmp_path):
    (p, f, uv), (q, h) = ball(), box((3, 0, 0), (3.004, .004, .004))
    source = file(tmp_path / "a.glb", {"points": p, "faces": f, "uv": uv, "name": "a", "material": 0}, {"points": q, "faces": h, "name": "a", "material": 1},
                  materials=[{"name": "x"}, {"name": "y"}])
    for most in (60_000, 2_000):
        _, g = made(tmp_path / str(most), source, limits(most))
        assert np.ptp(np.concatenate([d.points for d in g.drawn() if len(d.faces)]), axis=0).max() < 2.1


def test_a_sparse_table_is_its_rows_with_those_it_names_in_their_place():
    g = Glb({"accessors": [], "bufferViews": []}, b"")
    g.put(np.zeros((4, 3), "f4"))
    at, by = g.hold(np.array([1, 3], "<u2").tobytes()), g.hold(np.array([[1, 2, 3], [4, 5, 6]], "<f4").tobytes())
    sparse = {"count": 2, "indices": {"bufferView": at, "componentType": 5123}, "values": {"bufferView": by}}
    g.doc["accessors"] += [{"componentType": 5126, "type": "VEC3", "count": 4, "sparse": sparse},
                           {"componentType": 5126, "type": "VEC3", "count": 3, "sparse": sparse}]
    assert g.table(1).tolist() == [[0, 0, 0], [1, 2, 3], [0, 0, 0], [4, 5, 6]]
    with pytest.raises(Exception, match="names a row"):
        g.table(2)


def test_opaque_glass_keeps_ignoring_its_texture_alpha_without_losing_it_elsewhere(tmp_path):
    from palladion_materializer.recipes.bake import opened

    p, f, uv = ball(6)
    pane = {"points": p, "faces": f, "uv": uv, "material": 0}
    tex = {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0}}
    glass = {**tex, "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1}}}
    picture = np.full((8, 8, 4), [80, 120, 160, 0], "u1")
    source = file(tmp_path / "in.glb", pane, {**pane, "points": p + 3, "material": 1},
                  materials=[glass, {**tex, "alphaMode": "BLEND"}], pictures=[picture])
    _, g = made(tmp_path / "job", source)
    a, b = [opened(g.picture(g.doc["textures"][m["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"])) for m in g.doc["materials"]]
    assert np.array_equal(a, picture[..., :3]) and np.array_equal(b, picture)
