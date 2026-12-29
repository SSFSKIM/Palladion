"""A GLB read as points and triangles, and the same file written with bones: its pictures, materials and tables stay as
they came. The file is data from elsewhere: tables are read within their bounds, and nothing in it is run."""

from __future__ import annotations

import copy
import json
import struct

import numpy as np

_TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_WIDE = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


class Solid:
    def __init__(self, raw: bytes):
        magic, version, _ = struct.unpack_from("<4sII", raw)
        if magic != b"glTF" or version != 2:
            raise ValueError("the mesh is no GLB of version 2")
        size, kind = struct.unpack_from("<I4s", raw, 12)
        self.doc = json.loads(raw[20:20 + size])
        self.data = bytearray(raw[28 + size:28 + size + struct.unpack_from("<I", raw, 20 + size)[0]]) if len(raw) > 28 + size else bytearray()
        if self.doc.get("skins"):
            raise ValueError("the mesh has bones already")
        self.parts = []  # (node, primitive, its place, its points' numbers among all, its triangles among all)
        points, faces, count = [], [], 0
        eyes = set()
        for n, place in self._places():
            node = self.doc["nodes"][n]
            if "mesh" not in node:
                continue
            mesh = self.doc["meshes"][node["mesh"]]
            if node.get("name") in ("eye.l", "eye.r"):
                # Linked copies of a ball share tables and paint, but each needs its own joint and weight accessors.
                if node["mesh"] in eyes:
                    node["mesh"] = len(self.doc["meshes"])
                    mesh = copy.deepcopy(mesh)
                    self.doc["meshes"].append(mesh)
                eyes.add(node["mesh"])
            for p in mesh["primitives"]:
                if p.get("mode", 4) != 4:
                    raise ValueError("the mesh is not all triangles")
                at = self.table(p["attributes"]["POSITION"]).astype(float)
                f = self.table(p["indices"]).astype(np.int64).ravel() if "indices" in p else np.arange(len(at))
                f = f[:len(f) // 3 * 3].reshape(-1, 3)
                if len(f) and (f.min() < 0 or f.max() >= len(at)):
                    raise ValueError("a triangle names a point that isn't there")
                points.append(at @ place[:3, :3].T + place[:3, 3])
                faces.append(f + count)
                self.parts.append((n, p, place, slice(count, count + len(at))))
                count += len(at)
        if not count:
            raise ValueError("the mesh draws nothing")
        self.points, self.faces = np.concatenate(points), np.concatenate(faces)

    def _places(self):
        nodes = self.doc["nodes"]
        todo = [(n, np.eye(4)) for n in self.doc["scenes"][self.doc.get("scene", 0)]["nodes"]]
        seen = set()
        while todo:
            n, above = todo.pop()
            if n in seen:
                raise ValueError("a node of the mesh hangs from itself")
            seen.add(n)
            here = above @ _matrix(nodes[n])
            yield n, here
            todo += [(c, here) for c in nodes[n].get("children", ())]

    def table(self, i: int) -> np.ndarray:
        a = self.doc["accessors"][i]
        if "sparse" in a or "bufferView" not in a:
            raise ValueError("the mesh has sparse tables, which aren't read here: save it without")
        v = self.doc["bufferViews"][a["bufferView"]]
        kind, wide = np.dtype(_TYPES[a["componentType"]]).newbyteorder("<"), _WIDE[a["type"]]
        step = v.get("byteStride") or kind.itemsize * wide
        out = np.ndarray((a["count"], wide), kind, bytes(self.data), v.get("byteOffset", 0) + a.get("byteOffset", 0), (step, kind.itemsize))
        if a.get("normalized") and kind.kind in "iu":
            out = np.maximum(out / np.iinfo(kind).max, -1.0)
        return out[:, 0] if wide == 1 else out

    def _add(self, values: np.ndarray, kind: str) -> int:
        self.data += b"\0" * (-len(self.data) % 4)
        values = np.ascontiguousarray(values)
        self.doc.setdefault("bufferViews", []).append({"buffer": 0, "byteOffset": len(self.data), "byteLength": values.nbytes})
        self.data += values.tobytes()
        code = next(k for k, v in _TYPES.items() if v == values.dtype)
        self.doc["accessors"].append({"bufferView": len(self.doc["bufferViews"]) - 1, "componentType": code, "count": len(values), "type": kind})
        return len(self.doc["accessors"]) - 1

    def boned(self, names, parents, joints, weights, human: dict[str, int] | None) -> bytes:
        """The file with a skeleton. ``joints``: places in the file's own scene; ``weights``: every point's share of every
        bone. ``human``: {VRM's name of a bone: its number}, which makes the file a VRM 1 that readers know by name."""
        nodes = self.doc["nodes"]
        first = len(nodes)
        joints, weights = np.asarray(joints, float), np.pad(weights, ((0, 0), (0, max(0, 4 - len(joints)))))
        for i, (name, p) in enumerate(zip(names, parents)):
            nodes.append({"name": name, "translation": (joints[i] - (joints[p] if p >= 0 else 0)).tolist()})
        roots = self.doc["scenes"][self.doc.get("scene", 0)]["nodes"]
        for i, p in enumerate(parents):
            (nodes[first + p].setdefault("children", []) if p >= 0 else roots).append(first + i)
        order = np.argsort(-weights, 1, kind="stable")[:, :4]
        share = np.take_along_axis(weights, order, 1)
        share[share < 0.01] = 0
        none = share.sum(1) <= 0
        share[none, 0] = 1
        share = share / share.sum(1, keepdims=True)
        order = np.where(share > 0, order, 0)
        skins, dressed = {}, set()
        for n, p, place, some in self.parts:
            if id(p) in dressed:
                raise ValueError("one form stands in the mesh several times, and can't move with bones as one")
            dressed.add(id(p))
            p["attributes"]["JOINTS_0"] = self._add(order[some].astype(np.uint16), "VEC4")
            p["attributes"]["WEIGHTS_0"] = self._add(share[some].astype(np.float32), "VEC4")
            if n not in skins:  # a mesh on bones no longer stands by its node, so its place goes into its bones' own
                back = np.repeat(place[None], len(joints), 0)
                back[:, :3, 3] -= joints
                self.doc.setdefault("skins", []).append({
                    "joints": list(range(first, first + len(joints))),
                    "inverseBindMatrices": self._add(back.transpose(0, 2, 1).reshape(-1, 16).astype(np.float32), "MAT4")})
                skins[n] = nodes[n]["skin"] = len(self.doc["skins"]) - 1
        if human:
            self.doc.setdefault("extensionsUsed", []).append("VRMC_vrm")
            self.doc.setdefault("extensions", {})["VRMC_vrm"] = {
                "specVersion": "1.0",
                "meta": {"name": "generated", "version": "1", "authors": ["generated"], "licenseUrl": "https://vrm.dev/licenses/1.0/"},
                "humanoid": {"humanBones": {k: {"node": first + i} for k, i in human.items()}}}
        self.data += b"\0" * (-len(self.data) % 4)
        self.doc["buffers"] = [{"byteLength": len(self.data)}]
        head = json.dumps(self.doc, separators=(",", ":")).encode()
        head += b" " * (-len(head) % 4)
        return b"".join((struct.pack("<4sII", b"glTF", 2, 28 + len(head) + len(self.data)), struct.pack("<I4s", len(head), b"JSON"), head,
                         struct.pack("<I4s", len(self.data), b"BIN\0"), bytes(self.data)))


def _matrix(node: dict) -> np.ndarray:
    if "matrix" in node:
        return np.array(node["matrix"], float).reshape(4, 4).T
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    m = np.eye(4)
    m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                          [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(node.get("scale", (1, 1, 1)), float)
    m[:3, 3] = node.get("translation", (0, 0, 0))
    return m


def normals_of(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    n = np.cross(points[faces[:, 1]] - points[faces[:, 0]], points[faces[:, 2]] - points[faces[:, 0]])
    n = np.stack([np.bincount(faces.ravel(), np.repeat(n[:, c], 3), len(points)) for c in range(3)], 1)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-20)


def welded(points: np.ndarray, faces: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Points at one place as one: the points, the triangles over them, and which of them each point was."""
    fine = max(float(np.ptp(points, axis=0).max()), 1e-12) * 1e-5
    _, first, of = np.unique(np.round(points / fine).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    of = of.reshape(-1)
    f = of[faces]
    return points[first], f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 2] != f[:, 0])], of
