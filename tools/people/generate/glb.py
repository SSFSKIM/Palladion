"""Binary glTF read and written with numpy alone: one mesh with its pictures, and bones with weights when it has them."""

from __future__ import annotations

import json
import struct
from pathlib import Path

import numpy as np

TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDE = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Glb:
    def __init__(self, path):
        data = Path(path).read_bytes()
        if data[:4] != b"glTF":
            raise ValueError(f"{path} is no binary glTF")
        size = struct.unpack("<I", data[12:16])[0]
        self.json, self.body = json.loads(data[20 : 20 + size]), data[28 + size :]

    def view(self, i):
        v = self.json["bufferViews"][i]
        return self.body[v.get("byteOffset", 0) : v.get("byteOffset", 0) + v["byteLength"]]

    def array(self, i):
        a = self.json["accessors"][i]
        kind, wide = np.dtype(TYPES[a["componentType"]]), WIDE[a["type"]]
        v = self.json["bufferViews"][a["bufferView"]]
        step = v.get("byteStride") or kind.itemsize * wide
        start = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        raw = np.frombuffer(self.body, np.uint8, (a["count"] - 1) * step + kind.itemsize * wide, start)
        out = np.lib.stride_tricks.as_strided(raw, (a["count"], kind.itemsize * wide), (step, 1)).copy().view(kind)
        return out[:, 0] if wide == 1 else out

    def mesh(self):
        """The file's meshes as one: points, triangles, normals, uv (or None); nodes' places are taken in."""
        nodes = self.json["nodes"]
        at = {}

        def place(i, above):
            n = nodes[i]
            m = np.eye(4)
            if "matrix" in n:
                m = np.array(n["matrix"], float).reshape(4, 4).T
            else:
                x, y, z, w = n.get("rotation", (0, 0, 0, 1))
                turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)], [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])
                m[:3, :3] = turn * np.array(n.get("scale", (1, 1, 1)), float)
                m[:3, 3] = n.get("translation", (0, 0, 0))
            at[i] = above @ m
            for c in n.get("children", ()):
                place(c, at[i])

        for i in self.json["scenes"][self.json.get("scene", 0)]["nodes"]:
            place(i, np.eye(4))
        points, faces, normals, uvs, count = [], [], [], [], 0
        for i, n in enumerate(nodes):
            for p in self.json["meshes"][n["mesh"]]["primitives"] if "mesh" in n else ():
                m, a = at[i], p["attributes"]
                v = self.array(a["POSITION"]).astype(float) @ m[:3, :3].T + m[:3, 3]
                points.append(v)
                faces.append((self.array(p["indices"]).astype(int) if "indices" in p else np.arange(len(v))).reshape(-1, 3) + count)
                if "NORMAL" in a:
                    normals.append(self.array(a["NORMAL"]).astype(float) @ np.linalg.inv(m[:3, :3]))
                if "TEXCOORD_0" in a:
                    uvs.append(self.array(a["TEXCOORD_0"]).astype(float))
                count += len(v)
        whole = lambda rows: np.concatenate(rows) if sum(map(len, rows)) == count else None  # noqa: E731
        return whole(points), np.concatenate(faces), whole(normals), whole(uvs)


def normals_of(points, faces):
    n = np.cross(points[faces[:, 1]] - points[faces[:, 0]], points[faces[:, 2]] - points[faces[:, 0]])
    n = np.stack([np.bincount(faces.ravel(), np.repeat(n[:, c], 3), len(points)) for c in range(3)], 1)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-20)


def ball(around=32, high=20):
    """A round of radius 1: points and triangles."""
    a, b = np.meshgrid(np.linspace(0, 2 * np.pi, around, endpoint=False), np.linspace(0, np.pi, high + 1))
    p = np.stack([np.sin(b) * np.cos(a), np.cos(b), np.sin(b) * np.sin(a)], -1).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(around), np.arange(high))
    at = lambda i, j: (j * around + i % around).ravel()  # noqa: E731
    f = np.concatenate([np.stack([at(i, j), at(i + 1, j), at(i + 1, j + 1)], 1), np.stack([at(i, j), at(i + 1, j + 1), at(i, j + 1)], 1)])
    return p, f[np.linalg.norm(np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]), axis=1) > 1e-9]


class Writer:
    def __init__(self):
        self.body, self.json = bytearray(), {"asset": {"version": "2.0", "generator": "palladion tools/people/generate"}, "bufferViews": [], "accessors": []}

    def view(self, data, target=None):
        while len(self.body) % 4:
            self.body.append(0)
        self.json["bufferViews"].append({"buffer": 0, "byteOffset": len(self.body), "byteLength": len(data), **({"target": target} if target else {})})
        self.body += data
        return len(self.json["bufferViews"]) - 1

    def array(self, values, kind, *, target=None, bounds=False):
        values = np.ascontiguousarray(values)
        code = {np.dtype(v): k for k, v in TYPES.items()}[values.dtype]
        out = {"bufferView": self.view(values.tobytes(), target), "componentType": code, "count": len(values), "type": kind}
        if bounds:
            out |= {"min": values.min(0).tolist(), "max": values.max(0).tolist()}
        self.json["accessors"].append(out)
        return len(self.json["accessors"]) - 1

    def write(self, path):
        while len(self.body) % 4:
            self.body.append(0)
        self.json["buffers"] = [{"byteLength": len(self.body)}]
        head = json.dumps(self.json, separators=(",", ":")).encode()
        head += b" " * (-len(head) % 4)
        size = 12 + 8 + len(head) + 8 + len(self.body)
        Path(path).write_bytes(struct.pack("<4sII", b"glTF", 2, size) + struct.pack("<I4s", len(head), b"JSON") + head + struct.pack("<I4s", len(self.body), b"BIN\0") + bytes(self.body))


def _moved(of, by, key="source"):
    """The same with every number under `key` raised: pictures of a second file come after the first one's."""
    if isinstance(of, dict):
        return {k: v + by if k == key and isinstance(v, int) else _moved(v, by, key) for k, v in of.items()}
    return [_moved(v, by, key) for v in of] if isinstance(of, list) else of


def write(path, points, faces, uv=None, *, source: Glb | None = None, normals=None, bones=None, human=None, name="figure", more=()):
    """`source`: whose material and pictures it keeps. `bones`: dict(names, parents (-1: none), joints, weights n x bones).
    `human`: {VRM's name of a bone: its number}; with it the file is a VRM 1, whose bones every reader knows by name.
    `more`: things of their own beside it, each moved whole by one bone: dict(name, bone, points, faces, normals) and either `source` with `uv`, the
    file whose look it has, or a `color` and `roughness`."""
    w = Writer()
    points = np.asarray(points, np.float32)
    normals = np.asarray(normals_of(points, faces) if normals is None else normals, np.float32)
    at = {"POSITION": w.array(points, "VEC3", target=34962, bounds=True), "NORMAL": w.array(normals, "VEC3", target=34962)}
    if uv is not None:
        at["TEXCOORD_0"] = w.array(np.asarray(uv, np.float32), "VEC2", target=34962)
    primitive = {"attributes": at, "indices": w.array(np.asarray(faces, np.uint32).ravel(), "SCALAR", target=34963)}
    if source is not None and source.json.get("materials"):
        g = source.json
        for key in ("samplers", "textures", "materials"):
            if key in g:
                w.json[key] = g[key]
        w.json["images"] = [{"mimeType": im["mimeType"], "bufferView": w.view(source.view(im["bufferView"]))} for im in g.get("images", ())]
        for key in ("extensionsUsed", "extensionsRequired"):
            if key in g:
                w.json[key] = list(g[key])
        primitive["material"] = next((p["material"] for m in g["meshes"] for p in m["primitives"] if "material" in p), 0)
    w.json["meshes"] = [{"name": name, "primitives": [primitive]}]
    nodes = [{"name": name, "mesh": 0}]
    roots = [0]
    if bones is not None:
        joints, parents = np.asarray(bones["joints"], float), [int(p) for p in bones["parents"]]
        weights = np.pad(bones["weights"], ((0, 0), (0, max(0, 4 - len(joints)))))  # four each, as glTF wants it
        order = np.argsort(-weights, 1)[:, :4]
        share = np.take_along_axis(weights, order, 1)
        share = np.where(share < 0.01, 0, share)
        share = share / np.maximum(share.sum(1, keepdims=True), 1e-9)
        at["JOINTS_0"] = w.array(np.where(share > 0, order, 0).astype(np.uint16), "VEC4", target=34962)
        at["WEIGHTS_0"] = w.array(share.astype(np.float32), "VEC4", target=34962)
        for i, (n, p) in enumerate(zip(bones["names"], parents)):
            nodes.append({"name": n, "translation": (joints[i] - (joints[p] if p >= 0 else 0)).tolist()})
        for i, p in enumerate(parents):
            if p >= 0:
                nodes[p + 1].setdefault("children", []).append(i + 1)
            else:
                roots.append(i + 1)
        back = np.repeat(np.eye(4, dtype=np.float32)[None], len(joints), 0)
        back[:, 3, :3] = -joints
        w.json["skins"] = [{"joints": list(range(1, len(joints) + 1)), "inverseBindMatrices": w.array(back.reshape(-1, 16), "MAT4")}]
        nodes[0]["skin"] = 0
        for thing in more:
            p, many = np.asarray(thing["points"], np.float32), len(thing["points"])
            joint = np.zeros((many, 4), np.uint16)
            joint[:, 0] = bones["names"].index(thing["bone"])
            looks = w.json.setdefault("materials", [])
            attributes = {"POSITION": w.array(p, "VEC3", target=34962, bounds=True), "NORMAL": w.array(np.asarray(thing["normals"], np.float32), "VEC3", target=34962)}
            if "source" in thing:
                g = thing["source"].json
                images, pictures = w.json.setdefault("images", []), w.json.setdefault("textures", [])
                material = json.loads(json.dumps(g["materials"][0])) | {"name": thing["name"]}
                shift = len(pictures)
                for t in g["textures"]:  # its samplers are the first file's: all of them come from one maker
                    pictures.append(_moved(t, len(images)))
                images += [{"mimeType": im["mimeType"], "bufferView": w.view(thing["source"].view(im["bufferView"]))} for im in g["images"]]
                looks.append(_moved(material, shift, "index"))
                attributes["TEXCOORD_0"] = w.array(np.asarray(thing["uv"], np.float32), "VEC2", target=34962)
            else:
                looks.append({"name": thing["name"], "pbrMetallicRoughness": {"baseColorFactor": [*thing["color"], 1.0], "metallicFactor": 0.0, "roughnessFactor": thing.get("roughness", 0.06)}})
            attributes |= {"JOINTS_0": w.array(joint, "VEC4", target=34962), "WEIGHTS_0": w.array(np.eye(4, dtype=np.float32)[np.zeros(many, int)], "VEC4", target=34962)}
            w.json["meshes"].append({"name": thing["name"], "primitives": [{"attributes": attributes, "indices": w.array(np.asarray(thing["faces"], np.uint32).ravel(), "SCALAR", target=34963), "material": len(looks) - 1}]})
            roots.append(len(nodes))
            nodes.append({"name": thing["name"], "mesh": len(w.json["meshes"]) - 1, "skin": 0})
        if human:
            w.json.setdefault("extensionsUsed", []).append("VRMC_vrm")
            meta = {"name": name, "version": "1", "authors": ["generated"], "licenseUrl": "https://vrm.dev/licenses/1.0/"}
            w.json["extensions"] = {"VRMC_vrm": {"specVersion": "1.0", "meta": meta, "humanoid": {"humanBones": {k: {"node": int(i) + 1} for k, i in human.items()}}}}
    w.json |= {"nodes": nodes, "scenes": [{"nodes": roots}], "scene": 0}
    w.write(path)
