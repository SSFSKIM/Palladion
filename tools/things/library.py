"""A made thing as one file that others can use without this folder: a GLB with its colours, gloss and relief, its eyes as balls of their own, and its coat as numbers on its skin.

    python3 library.py library.toml name ... [--out library]       by a Python with numpy, scipy, PIL

Reads made/<name>/ (or made/<`from`>/), as `made.py` does, and writes <out>/<name>.glb and <out>/<name>.txt, the command that enters it into the library
(`palladion.library add`). In glTF's axes, metres (`height`, of the whole), its front to +z, on the ground under its middle. Beside `is` and the rest of
`things.py`'s words each thing here has `height` in metres, `says`, a few words of what it is, and `licence`, `limits`, `source`, `made_by`, where they aren't ours.
`eye.l` and `eye.r` are nodes whose origin is the ball's middle. A coat: `_COAT_WHERE`, `_COAT_LENGTH` (metres), `_COAT_LEAN` (radians), `_COAT_COMB` (a way), `_COAT_COLOR` and `_COAT_TIP` (sRGB)
at each corner, and its few numbers in the mesh's `extras.coat`: what `P.Fur` takes.
"""
import argparse
import io
import json
import struct
import tomllib
from pathlib import Path

import numpy as np
from PIL import Image

from glbs import rests, seated
from marks import carried, packet_of

HERE = Path(__file__).resolve().parent
OURS = np.array([[1.0, 0, 0], [0, 0, 1], [0, -1, 0]])  # of (x, y, z) here, z up and its front to -y, into glTF's
GLOSS, SHINES = {"polished": .09, "wet": .2, "satin": .42, "waxy": .3, "dull": .62}, {"eyes": .06, "nose": .35, "claws": .35}  # as in made.py
OPEN = dict(licence="CC0-1.0", source="generated for Palladion from words alone; no picture of a real person or thing went in",
            made_by="picture by FLUX.2-klein-4B (Apache-2.0); mesh by Pixal3D (MIT); painted anew by FLUX.2-klein-4B; light taken out by PRISM-Flux (Apache-2.0)")
BOUGHT = dict(licence="free for any use, with two limits", limits="Not for training AI models that compete with Meshy, and not for any use that export or sanctions law forbids (Meshy's terms of 4 December 2026).")  # what the owner decided for a mesh of Meshy's, 28 December 2026


class File:
    def __init__(self):
        self.doc = dict(asset=dict(version="2.0", generator="palladion tools/things"), scene=0, scenes=[dict(nodes=[0])], nodes=[], meshes=[], materials=[], textures=[], images=[],
                        samplers=[dict(magFilter=9729, minFilter=9987)], accessors=[], bufferViews=[], buffers=[])
        self.body = bytearray()

    def bytes(self, data, **more):
        self.body += b"\0" * (-len(self.body) % 4)
        self.doc["bufferViews"].append(dict(buffer=0, byteOffset=len(self.body), byteLength=len(data), **more))
        self.body += data
        return len(self.doc["bufferViews"]) - 1

    def array(self, a, faces=False):
        a = np.asarray(a, np.uint32 if faces else np.float32)
        a = a.reshape(-1) if faces else a
        its = dict(bufferView=self.bytes(a.tobytes(), target=34963 if faces else 34962), componentType=5125 if faces else 5126, count=len(a), type={1: "SCALAR", 2: "VEC2", 3: "VEC3"}[1 if a.ndim == 1 else a.shape[1]])
        self.doc["accessors"].append(its | dict(min=np.atleast_1d(a.min(0)).tolist(), max=np.atleast_1d(a.max(0)).tolist()))
        return len(self.doc["accessors"]) - 1

    def picture(self, image, exact=False):
        b = io.BytesIO()
        image.convert("RGB").save(b, "PNG") if exact else image.convert("RGB").save(b, "JPEG", quality=95, subsampling=0)
        self.doc["images"].append(dict(bufferView=self.bytes(b.getvalue()), mimeType="image/png" if exact else "image/jpeg"))
        self.doc["textures"].append(dict(source=len(self.doc["images"]) - 1, sampler=0))
        return dict(index=len(self.doc["textures"]) - 1)

    def node(self, name, points, faces, normals, uv, material, more=None, extras=None, **where):
        its = dict(POSITION=self.array(points), NORMAL=self.array(normals), TEXCOORD_0=self.array(uv)) | {k: self.array(v) for k, v in (more or {}).items()}
        self.doc["materials"].append(material)
        self.doc["meshes"].append(dict(name=name, primitives=[dict(attributes=its, indices=self.array(faces, True), material=len(self.doc["materials"]) - 1)]) | (dict(extras=extras) if extras else {}))
        self.doc["nodes"].append(dict(name=name, mesh=len(self.doc["meshes"]) - 1, **where))

    def written(self, path):
        self.doc["buffers"] = [dict(byteLength=len(self.body))]
        text = json.dumps({k: v for k, v in self.doc.items() if v != []}, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        self.body += b"\0" * (-len(self.body) % 4)
        path.write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 28 + len(text) + len(self.body), len(text), b"JSON") + text + struct.pack("<I4s", len(self.body), b"BIN\0") + bytes(self.body))


def ball(r, out, across=64, along=40):
    """An eye's ball about its middle, a pole where it looks: points, triangles, normals, and where on its picture each lies, the way it looks in the middle and its back at the rim."""
    side = np.cross((0, 0, 1.0), out)
    side /= np.linalg.norm(side)
    up = np.cross(out, side)
    t, a = np.meshgrid(np.linspace(0, np.pi, along), np.arange(across) * 2 * np.pi / across, indexing="ij")
    n = (np.cos(t)[..., None] * out + np.sin(t)[..., None] * (np.cos(a)[..., None] * side + np.sin(a)[..., None] * up)).reshape(-1, 3)
    uv = .5 + .5 * (t / np.pi)[..., None] * np.stack([np.cos(a), -np.sin(a)], -1)
    k = np.arange((along - 1) * across)
    beside = k // across * across + (k + 1) % across
    F = np.concatenate([np.stack([k, k + across, beside + across], 1), np.stack([k, beside + across, beside], 1)])
    return n * r, F[(np.linalg.norm(np.cross(n[F[:, 1]] - n[F[:, 0]], n[F[:, 2]] - n[F[:, 0]]), axis=1) > 1e-9)], n, uv.reshape(-1, 2)


def iris(colour, slit=1.0, pupil=.45, broad=.9, size=1024):
    """The picture of an eye's ball, as the shader `Eye` of made.slang draws it, without its depth."""
    y, x = (np.mgrid[:size, :size] + .5) / size * 2 - 1
    far = np.hypot(x, y)
    r = np.where(far < .5, np.sin(np.pi * np.minimum(far, .5)), 1.2) / broad
    turn, step = np.arctan2(-y, x), lambda lo, hi, v: (t := np.clip((v - lo) / (hi - lo), 0, 1)) * t * (3 - 2 * t)
    qx, qy = r * np.cos(turn), r * np.sin(turn)
    rays = 1 + .35 * np.sin(43 * turn + 2 * np.sin(5 * turn)) * np.sin(29 * turn + 3 * r) + .15 * np.sin(90 * turn)
    c = np.array(colour) ** 2.2 * (rays * (1.7 - 1.2 * step(pupil, .95, r)) * (1 + .35 * step(0, .9, -qy)))[..., None]
    c = np.where((np.hypot(qx / slit, qy) < pupil)[..., None], .0012, c)
    c = c + (.1 * np.array(colour) ** 2.2 - c) * step(.88, 1.02, r)[..., None]
    c = Image.fromarray((np.clip(c, 0, 1) ** (1 / 2.2) * 255 + .5).astype(np.uint8))
    return c.resize((size // 2,) * 2, Image.LANCZOS)


def coat_of(c, points, normals, height):
    """The coat's strands as numbers at each corner of the skin, and the few that hold for all of it."""
    from scipy.spatial import cKDTree
    from scipy.spatial.transform import Rotation
    beard = c["size"] > 1.3 * np.quantile(c["size"], .99)
    s = {k: c[k][~beard] for k in ("place", "turn", "size", "root", "tip", "skin")}
    way = Rotation.from_quat(s["turn"]).apply((0, 0, 1.0))
    lean = np.arccos(np.clip((way * s["skin"]).sum(1), -1, 1))
    comb = way - (way * s["skin"]).sum(1, keepdims=True) * s["skin"]
    d, k = cKDTree(s["place"]).query(points, 24, workers=4)
    w = np.exp(-(d / np.maximum(d[:, 11:12], 1e-9)) ** 2) * np.clip((s["skin"][k] * normals[:, None]).sum(2), 0, 1) + 1e-6
    w /= w.sum(1, keepdims=True)
    mean = lambda v: np.einsum("nk,nk...->n...", w, v[k])  # noqa: E731
    dense = 1 / np.maximum(d[:, -1], 1e-6) ** 2
    dense = np.clip(dense / np.quantile(dense, .9), 0, 1) * (d[:, 0] < .02)
    srgb = lambda v: np.where(v <= .0031308, 12.92 * v, 1.055 * np.maximum(v, 1e-9) ** (1 / 2.4) - .055).clip(0, 1)  # noqa: E731
    comb = mean(comb)
    comb /= np.maximum(np.linalg.norm(comb, axis=1, keepdims=True), 1e-9)
    its = dict(_COAT_WHERE=dense, _COAT_LENGTH=mean(s["size"]) * height, _COAT_LEAN=mean(lean), _COAT_COMB=comb @ OURS.T, _COAT_COLOR=srgb(mean(s["root"])), _COAT_TIP=srgb(mean(s["tip"])))
    said = dict(many=len(s["size"]), radius=5e-5 * height, uneven=.35, bend=.55, clump=.2, messy=.22, varied=.1)
    if beard.any():
        said["whiskers"] = [dict(many=int(beard.sum()), length=float(np.median(c["size"][beard]) * height), radius=3e-4 * height, at=(np.median(c["place"][beard], 0) * height @ OURS.T).round(5).tolist())]
    return its, said


def added(name, its):
    """The command that adds its file to the library."""
    kind = its.get("sort", "creature" if its.get("kind") == "animal" else "thing")
    say = OPEN | (BOUGHT if "Meshy" in its.get("made_by", "") else {}) | {k: its[k] for k in ("licence", "limits", "source", "made_by") if k in its}
    limits = f' --limits "{say["limits"]}"' if "limits" in say else ""
    return f"""python3 -m palladion.library add {name} {name}.glb --kind {kind} --words "{its['says']}" --licence "{say['licence']}"{limits} --credit nobody --source "{say['source']}" --made "{say['made_by']}"\n"""


def entry(name, words, out):
    folder, height = HERE / "made" / words.get("from", name), float(words["height"])
    its = (json.loads((folder / "words.json").read_text()) if (folder / "words.json").exists() else {}) | words
    d, g = np.load(folder / "thing.npz"), File()
    pic = lambda n, mode="L": np.asarray(Image.open(folder / n).convert(mode), np.float32) / 255  # noqa: E731
    points, faces, normals, uv = (d[k] for k in ("points", "faces", "normals", "uv"))
    normals = np.where(np.linalg.norm(normals, axis=1, keepdims=True) > .5, normals, (0, 0, 1.0))
    used = np.unique(faces)
    if its.get("kind") != "animal":
        turn, a = rests(points[used]), np.radians(its.get("turn", 0))
        turn = np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]]) @ turn
        points, normals = points @ turn.T, normals @ turn.T
    eyes = sorted(json.loads((folder / "eyes.json").read_text()) if (folder / "eyes.json").exists() else [], key=lambda e: e["at"][0])
    points, balls = seated(points, normals, eyes)
    low = np.array([*(points[used][:, :2].max(0) + points[used][:, :2].min(0)) / 2, points[used][:, 2].min()])
    points = (points - low) * height
    rough, metal = GLOSS[its.get("gloss", "dull")], bool(its.get("metal"))
    look = dict(metallicFactor=float(metal), roughnessFactor=rough)
    texture = (pic("texture.png", "RGB") ** float(its.get("deep", 1.12)) * 255 + .5).astype(np.uint8)
    look["baseColorTexture"] = g.picture(Image.fromarray(texture))
    parts = json.loads((folder / "parts.json").read_text()) if (folder / "parts.json").exists() else {}
    shines = {k: v for k, w in enumerate(parts) for said, v in SHINES.items() if said in w and not (said == "eyes" and balls) and (folder / f"part-{k}.png").exists()}
    if shines or (folder / "gloss.png").exists():
        paper = pic("gloss.png") if (folder / "gloss.png").exists() else np.full((1024, 1024), rough, np.float32)
        for k, v in shines.items():
            part = np.asarray(Image.open(folder / f"part-{k}.png").convert("L").resize(paper.shape[::-1], Image.BILINEAR), np.float32) / 255
            paper = paper * (v / np.maximum(paper, .01)) ** part
        look |= dict(roughnessFactor=1.0, metallicRoughnessTexture=g.picture(Image.fromarray(np.stack([0 * paper, 255 * paper, 0 * paper + 255], -1).clip(0, 255).astype(np.uint8))))
    look = dict(name=name, pbrMetallicRoughness=look)
    relief = .8 if metal else float(np.clip((rough - .1) / .25, 0, 1))
    if relief and (folder / "relief.png").exists():
        look["normalTexture"] = g.picture(Image.open(folder / "relief.png"), exact=True) | dict(scale=relief)
    more, extras, coat = {}, None, None
    if (folder / "coat.npz").exists() and ("coat" in its or "strands" in its):
        coat = np.load(folder / "coat.npz")
        more, few = coat_of(coat, d["points"], normals, height)
        extras = dict(coat=few)
    g.node(name, points @ OURS.T, faces, normals @ OURS.T, uv, look, more, extras)
    for k, (e, (middle, r, wide)) in enumerate(zip(eyes[:2], balls)):
        way, colour = np.array(e["out"]), e["colour"]
        if "iris" in its:
            colour = [int(its["iris"][i : i + 2], 16) / 255 for i in (1, 3, 5)]
        p, F, n, at = ball(r * height, way)
        shown = dict(name=f"eye.{'rl'[k]}", pbrMetallicRoughness=dict(metallicFactor=0.0, roughnessFactor=.05, baseColorTexture=g.picture(iris(colour, .25 if its.get("pupil") == "slit" else 1.0, broad=wide))))
        g.node(f"eye.{'rl'[k]}", p @ OURS.T, F, n @ OURS.T, at, shown, translation=((middle - low) * height @ OURS.T).round(6).tolist())  # its right is to -x
        g.doc["nodes"][0].setdefault("children", []).append(len(g.doc["nodes"]) - 1)
    out.mkdir(parents=True, exist_ok=True)
    g.written(out / f"{name}.glb")
    if "mesh" in its:  # what its maker signed as made by a model stays signed
        packet = packet_of(HERE / its["mesh"])
        print(f"{name}: its maker's sign in {carried(out / f'{name}.glb', packet) if packet else 0} pictures")
    (out / f"{name}.txt").write_text(added(name, its))
    print(f"{name}: {len(faces)} triangles, {np.ptp(points[used], axis=0).round(3).tolist()} m, {(out / f'{name}.glb').stat().st_size / 1e6:.1f} MB, {len(eyes)} eyes, {'a coat' if coat else 'no coat'}", flush=True)


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("names", nargs="+"), a.add_argument("--out", type=Path, default=HERE / "library")
    a = a.parse_args()
    all_ = tomllib.loads(a.words.read_text())
    for n in a.names:
        entry(n, all_[n], a.out)
