"""A GLB as numpy tables, for measuring and for recipes. The file is untrusted: what it says of sizes and places is
checked against what it has, and anything that isn't read (a compressed mesh) is ``Unread`` with the reason."""

from __future__ import annotations

import io
import json
import struct
from pathlib import Path
from typing import Any, Iterator, NamedTuple

import numpy as np

from ..standins import pack

_TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_WIDE = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}
DEEP = 200


class Unread(Exception):
    """Why a file can't be read here."""


class Drawn(NamedTuple):
    """One primitive as it stands in the file's scene."""

    part: str  # the node's name, or "node <n>"
    points: np.ndarray  # (n, 3), glTF's axes, in place
    faces: np.ndarray  # (m, 3)
    primitive: dict


class Glb:
    def __init__(self, doc: dict, data: bytes):
        self.doc, self.data = doc, data

    @classmethod
    def read(cls, path: str | Path) -> "Glb":
        raw = Path(path).read_bytes()
        try:
            magic, version, _ = struct.unpack_from("<4sII", raw)
            if magic != b"glTF" or version != 2:
                raise Unread("is no GLB of version 2")
            at, doc, data = 12, None, b""
            while at + 8 <= len(raw):
                size, kind = struct.unpack_from("<I4s", raw, at)
                chunk = raw[at + 8:at + 8 + size]
                if len(chunk) != size:
                    raise Unread("is cut off")
                if kind == b"JSON" and doc is None:
                    doc = json.loads(chunk)
                elif kind == b"BIN\0" and not data:
                    data = chunk
                at += 8 + size
        except (struct.error, ValueError, RecursionError) as e:
            raise Unread(f"is no GLB: {e}") from None
        if not isinstance(doc, dict):
            raise Unread("says nothing of itself")
        if packed := {"KHR_draco_mesh_compression", "EXT_meshopt_compression"} & set(doc.get("extensionsRequired", ())):
            raise Unread(f"is compressed ({', '.join(sorted(packed))})")
        if any("uri" in b for b in doc.get("buffers", ())):
            raise Unread("keeps its tables in another file")
        return cls(doc, data)

    def bytes(self) -> bytes:
        self.doc["buffers"] = [{"byteLength": len(self.data)}]
        return pack(self.doc, self.data)

    def view(self, i: int) -> bytes:
        v = self.doc["bufferViews"][i]
        at, size = v.get("byteOffset", 0), v["byteLength"]
        if at < 0 or size < 0 or at + size > len(self.data):
            raise Unread(f"bufferView {i} lies outside the file")
        return self.data[at:at + size]

    def table(self, i: int) -> np.ndarray:
        a = self.doc["accessors"][i]
        if "sparse" in a or "bufferView" not in a:
            raise Unread(f"accessor {i} is sparse")
        kind, wide, count = np.dtype(_TYPES[a["componentType"]]).newbyteorder("<"), _WIDE[a["type"]], a["count"]
        raw = self.view(a["bufferView"])
        step = self.doc["bufferViews"][a["bufferView"]].get("byteStride") or kind.itemsize * wide
        at = a.get("byteOffset", 0)
        if at < 0 or count < 0 or step < kind.itemsize * wide or (count and at + step * (count - 1) + kind.itemsize * wide > len(raw)):
            raise Unread(f"accessor {i} lies outside its view")
        out = np.ndarray((count, wide), kind, raw, at, (step, kind.itemsize))
        if a.get("normalized") and kind.kind in "iu":
            out = np.maximum(out / np.iinfo(kind).max, -1.0)
        return out

    def matrix(self, node: dict) -> np.ndarray:
        if "matrix" in node:
            return np.array(node["matrix"], float).reshape(4, 4).T
        x, y, z, w = node.get("rotation", (0, 0, 0, 1))
        turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        m = np.eye(4)
        m[:3, :3] = turn * np.array(node.get("scale", (1, 1, 1)), float)
        m[:3, 3] = node.get("translation", (0, 0, 0))
        return m

    def roots(self) -> list[int]:
        scenes = self.doc.get("scenes") or []
        return list(scenes[self.doc.get("scene", 0)].get("nodes", ())) if scenes else []

    def nodes(self) -> Iterator[tuple[int, dict, np.ndarray]]:
        """Every node of the scene with its place in it."""
        todo, seen = [(n, np.eye(4), 0) for n in self.roots()], set()
        while todo:
            n, above, deep = todo.pop(0)
            if n in seen or deep > DEEP:
                raise Unread(f"node {n} hangs from itself, or too deep")
            seen.add(n)
            node = self.doc["nodes"][n]
            here = above @ self.matrix(node)
            yield n, node, here
            todo += [(c, here, deep + 1) for c in node.get("children", ())]

    def drawn(self) -> Iterator[Drawn]:
        try:
            for n, node, here in self.nodes():
                if "mesh" not in node:
                    continue
                m = np.eye(4) if "skin" in node else here  # a mesh on a skeleton stands where its bones are
                for p in self.doc["meshes"][node["mesh"]]["primitives"]:
                    if p.get("mode", 4) != 4:
                        continue
                    points = self.table(p["attributes"]["POSITION"]).astype(float)
                    faces = (self.table(p["indices"]).astype(np.int64).ravel() if "indices" in p else np.arange(len(points)))
                    faces = faces[:len(faces) // 3 * 3].reshape(-1, 3)
                    if len(faces) and (faces.max() >= len(points) or faces.min() < 0):
                        raise Unread(f"a triangle of {node.get('name') or n} names a point that isn't there")
                    yield Drawn(node.get("name") or f"node {n}", points @ m[:3, :3].T + m[:3, 3], faces, p)
        except (KeyError, IndexError, TypeError, ValueError, AttributeError) as e:
            raise Unread(f"is broken: {type(e).__name__}: {e}") from None

    def box(self) -> tuple[np.ndarray, np.ndarray]:
        """The corners of all that is drawn."""
        ends = [(d.points[d.faces.ravel()].min(0), d.points[d.faces.ravel()].max(0)) for d in self.drawn() if len(d.faces)]
        if not ends:
            raise Unread("draws nothing")
        return np.min([a for a, _ in ends], 0), np.max([b for _, b in ends], 0)

    def picture(self, image: int) -> bytes:
        im = self.doc["images"][image]
        if "bufferView" not in im:
            raise Unread(f"picture {image} is another file")
        return self.view(im["bufferView"])


def picture_size(data: bytes) -> tuple[int, int]:
    from PIL import Image

    try:
        with Image.open(io.BytesIO(data)) as im:  # the head alone: no pixel is read
            return im.size
    except Exception as e:  # noqa: BLE001 - whatever a broken picture raises
        raise Unread(f"a picture can't be read: {e}") from None


def summary(doc: dict) -> dict[str, Any]:
    joints = [len(s.get("joints", ())) for s in doc.get("skins", ())]
    shapes = dict.fromkeys(str(n) for m in doc.get("meshes", ()) for n in (m.get("extras") or {}).get("targetNames", ()))
    return {"joints": max(joints) if joints else None, "shapes": [s for s in shapes if s]}
