"""A GLB as numpy tables, for measuring and for recipes. The file is untrusted: what it says of sizes and places is
checked against what it has, and anything that isn't read (a compressed mesh) is ``Unread`` with the reason."""

from __future__ import annotations

import io
import json
import struct
from collections import deque
from pathlib import Path
from typing import Any, Iterator, NamedTuple

import numpy as np

from .. import signs
from ..gathered import gathered
from ..standins import pack

_TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
_WIDE = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}
_COLUMNS = {"MAT2": 2, "MAT3": 3, "MAT4": 4}
DEEP = 200
MOST = 1 << 24  # points that are looked at, each standing of a mesh for itself: a small file may draw one a million times
MOST_NODES = 1 << 17
MOST_COPIES = 100_000  # as many as the SDK reads
_TRIANGLES, _STRIP, _FAN = 4, 5, 6
_PACKED = {"KHR_draco_mesh_compression", "EXT_meshopt_compression"}


class Unread(Exception):
    """Why a file can't be read here."""


class Drawn(NamedTuple):
    """One primitive as it stands in the file's scene."""

    part: str  # the node's name, or "node <n>"
    points: np.ndarray  # (n, 3), glTF's axes, in place
    faces: np.ndarray  # (m, 3)
    primitive: dict
    mirrored: bool = False  # whether its node turns the triangles' fronts over


class Glb:
    def __init__(self, doc: dict, data: bytes):
        self.doc, self.data = doc, data
        # Opted into by figure for a skin with authored vertex data or eyes. Other recipes retain their storage
        # and winding conventions: changing their output would require new versions for existing assets.
        self.authored_skin = False

    @classmethod
    def read(cls, path: str | Path) -> "Glb":
        raw = Path(path).read_bytes()
        if Path(path).suffix.lower() == ".gltf":
            return cls._gathered(raw, Path(path).parent)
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
        cls._plain(doc)
        if any("uri" in b for b in doc.get("buffers", ())):
            raise Unread("keeps its tables in another file")
        return cls(doc, data)

    @classmethod
    def _gathered(cls, raw: bytes, folder: Path) -> "Glb":
        """A ``.gltf`` with its files beside it, none from elsewhere."""
        def beside(name: str) -> bytes:
            at = folder / name
            if folder.resolve() != folder.resolve().joinpath(name).parents[len(Path(name).parts) - 1]:
                raise ValueError(f"names a file elsewhere: {name!r}")
            return at.read_bytes()

        try:
            doc, data = gathered(raw, beside)
        except (OSError, ValueError, KeyError, IndexError, TypeError, AttributeError, RecursionError) as e:
            raise Unread(f"is no glTF: {e}") from None
        cls._plain(doc)
        return cls(doc, data)

    @staticmethod
    def _plain(doc: dict) -> None:
        if packed := _PACKED & set(doc.get("extensionsRequired", ())):
            raise Unread(f"is compressed ({', '.join(sorted(packed))})")
        for t in doc.get("textures", ()):  # a service's rigger was seen to keep the numbers of the samplers and one sampler of the three
            if "sampler" in t and t["sampler"] not in range(len(doc.get("samplers", ()))):
                del t["sampler"]

    def bytes(self) -> bytes:
        self.doc["buffers"] = [{"byteLength": len(self.data)}]
        return pack(self.doc, self.data)

    def _signed(self, marks, painted) -> None:
        """Write the sources into the model and its textures. ``painted``: only these materials come
        from the inputs where the recipe draws other parts (the inside of the mouth, for instance) itself."""
        asset = self.doc.setdefault("asset", {"version": "2.0"})
        extras = asset.setdefault("extras", {})
        if not isinstance(extras, dict):
            asset["extras"] = extras = {"original": extras}
        extras["signs"] = marks
        used = set()
        for m in self.doc.get("materials", ()):
            name = m.get("name", "")
            if (painted is not None and name not in painted) or name in ("eye.l", "eye.r"):
                continue
            for _, t in textures(m):
                texture = self.doc["textures"][t["index"]]
                for source in (texture, *texture.get("extensions", {}).values()):
                    if "source" in source:
                        used.add(source["source"])
        for i in sorted(used):
            if "bufferView" in self.doc["images"][i]:
                data = self.picture(i)
                if (marked := signs.signed(data, marks)) is not data:
                    self.doc["images"][i]["bufferView"] = self.hold(marked)

    def view(self, i: int) -> bytes:
        v = self.doc["bufferViews"][i]
        at, size = v.get("byteOffset", 0), v["byteLength"]
        if v.get("buffer", 0) != 0 or at < 0 or size < 0 or at + size > len(self.data):
            raise Unread(f"bufferView {i} lies outside the file")
        return self.data[at:at + size]

    def table(self, i: int, *, raw: bool = False) -> np.ndarray:
        a = self.doc["accessors"][i]
        kind, wide, count = np.dtype(_TYPES[a["componentType"]]).newbyteorder("<"), _WIDE[a["type"]], a["count"]
        columns = _COLUMNS.get(a["type"], 1)
        if "bufferView" in a:
            out = self._rows(a["bufferView"], a.get("byteOffset", 0), kind, wide, count, f"accessor {i}", columns)
        elif not 0 <= count <= MOST:  # rows of nothing cost no byte of the file
            raise Unread(f"accessor {i} has {count} rows")
        else:
            out = np.zeros((count, wide), kind)
        if s := a.get("sparse"):  # most of a shape key's points don't move, and it names those that do
            some = s["count"]
            at = self._rows(s["indices"]["bufferView"], s["indices"].get("byteOffset", 0),
                            np.dtype(_TYPES[s["indices"]["componentType"]]).newbyteorder("<"), 1, some, f"accessor {i}")[:, 0].astype(np.int64)
            by = self._rows(s["values"]["bufferView"], s["values"].get("byteOffset", 0), kind, wide, some, f"accessor {i}", columns)
            if len(at) and not (0 <= at.min() and at.max() < count):
                raise Unread(f"accessor {i} names a row that it hasn't")
            out = out.copy()
            out[at] = by
        if not raw and a.get("normalized") and kind.kind in "iu":
            out = np.maximum(out / np.iinfo(kind).max, -1.0)
        return out

    def selected(self, i: int, source: np.ndarray) -> int:
        """A custom attribute at the points that remain. Keep its type and units, including normalized integers."""
        old = self.doc["accessors"][i]
        rows = self.table(i, raw=True)[source]
        a = {k: v for k, v in old.items() if k not in ("sparse", "byteOffset")}
        # Each vertex and each column of a matrix start on a four-byte boundary.
        columns = _COLUMNS.get(a["type"], 1)
        raw = np.ascontiguousarray(rows).view("u1").reshape(len(rows), columns, -1)
        pad = -raw.shape[2] % 4
        if pad:
            raw = np.pad(raw, ((0, 0), (0, 0), (0, pad)))
        a["count"], a["bufferView"] = len(rows), self.hold(raw.tobytes(), 34962)
        if pad and columns == 1:
            self.doc["bufferViews"][a["bufferView"]]["byteStride"] = raw.shape[2]
        for key, f in (("min", np.min), ("max", np.max)):
            if key in a:
                a[key] = f(rows, axis=0).tolist()
        self.doc["accessors"].append(a)
        return len(self.doc["accessors"]) - 1

    def _rows(self, view: int, at: int, kind: np.dtype, wide: int, count: int, what: str, columns: int = 1) -> np.ndarray:
        raw = self.view(view)
        column = kind.itemsize * (wide // columns)
        pad = -column % 4 if columns > 1 else 0
        row = (column + pad) * columns
        step = self.doc["bufferViews"][view].get("byteStride") or row
        if at < 0 or count < 0 or step < row or (count and at + step * (count - 1) + row - pad > len(raw)):
            raise Unread(f"{what} lies outside its view")
        if pad:
            return np.ndarray((count, columns, wide // columns), kind, raw, at, (step, column + pad, kind.itemsize)).reshape(count, wide)
        return np.ndarray((count, wide), kind, raw, at, (step, kind.itemsize))

    def put(self, table: np.ndarray, *, corners: bool = False) -> int:
        """A new table of the file, a row a point (or a number a corner): its accessor."""
        a = np.ascontiguousarray(table, table.dtype.newbyteorder("<"))
        kind = next(k for k, t in _TYPES.items() if np.dtype(t) == table.dtype)
        wide = 1 if a.ndim == 1 else a.shape[1]
        accessor = {"bufferView": self.hold(a.tobytes(), 34963 if corners else 34962), "componentType": kind, "count": len(a),
                    "type": {1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4"}[wide]}
        if wide == 3:
            accessor["min"], accessor["max"] = a.min(0).tolist(), a.max(0).tolist()
        self.doc["accessors"].append(accessor)
        return len(self.doc["accessors"]) - 1

    def hold(self, raw: bytes, target: int | None = None) -> int:
        if not isinstance(self.data, bytearray):
            self.data = bytearray(self.data)
        self.data.extend(b"\0" * (-len(self.data) % 4))
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(raw)}
        self.data.extend(raw)
        self.doc.setdefault("bufferViews", []).append(view if target is None else {**view, "target": target})
        return len(self.doc["bufferViews"]) - 1

    def compact(self, marks=(), *, painted=None) -> None:
        """Leaves out the pictures, tables and bytes that nothing names any more, and with them the packed copy of a table that is
        here unpacked, too."""
        doc = self.doc
        if marks:
            self._signed(marks, painted)
        for h in (*(p for m in doc.get("meshes", ()) for p in m["primitives"]), *doc.get("bufferViews", ())):
            if packed := _PACKED & set(h.get("extensions", ())):
                h["extensions"] = {k: v for k, v in h["extensions"].items() if k not in packed}
        if used := [e for e in doc.pop("extensionsUsed", ()) if e not in _PACKED]:
            doc["extensionsUsed"] = used
        worn = [t for m in doc.get("materials", ()) for _, t in textures(m)]
        _fewer(doc, "textures", [(t, "index") for t in worn])
        places = [(h, "source") for t in doc.get("textures", ()) for h in (t, *t.get("extensions", {}).values()) if "source" in h]
        _fewer(doc, "images", places)
        _fewer(doc, "samplers", [(t, "sampler") for t in doc.get("textures", ()) if "sampler" in t])
        prims = [p for m in doc.get("meshes", ()) for p in m["primitives"]]
        tables = [(h, k) for p in prims for h in (p["attributes"], *p.get("targets", ())) for k in h]
        tables += [(p, "indices") for p in prims if "indices" in p]
        tables += [(s, "inverseBindMatrices") for s in doc.get("skins", ()) if "inverseBindMatrices" in s]
        tables += [(s, k) for a in doc.get("animations", ()) for s in a["samplers"] for k in ("input", "output")]
        for n in doc.get("nodes", ()):
            many = n.get("extensions", {}).get("EXT_mesh_gpu_instancing", {}).get("attributes", {})
            tables += [(many, k) for k in many]
        _fewer(doc, "accessors", tables)
        views = [(a, "bufferView") for a in doc.get("accessors", ()) if "bufferView" in a]
        views += [(s[k], "bufferView") for a in doc.get("accessors", ()) if (s := a.get("sparse")) for k in ("indices", "values")]
        views += [(i, "bufferView") for i in doc.get("images", ()) if "bufferView" in i]
        _fewer(doc, "bufferViews", views)
        data = bytearray()
        for i, v in enumerate(doc.get("bufferViews", ())):
            raw = self.view(i)
            data.extend(b"\0" * (-len(data) % 4))
            v["byteOffset"] = len(data)
            data.extend(raw)
        self.data = bytes(data)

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
        if len(self.doc["nodes"]) > MOST_NODES:
            raise Unread(f"has {len(self.doc['nodes'])} nodes, too many to measure")
        todo, seen = deque((n, np.eye(4), 0) for n in self.roots()), set()
        while todo:
            n, above, deep = todo.popleft()
            if n in seen or deep > DEEP:
                raise Unread(f"node {n} hangs from itself, or too deep")
            seen.add(n)
            node = self.doc["nodes"][n]
            here = above @ self.matrix(node)
            yield n, node, here
            todo.extend((c, here, deep + 1) for c in node.get("children", ()))

    def reflected(self, joints: np.ndarray) -> bool:
        """A mirrored node goes into every joint's inverse bind matrix when the card puts it on bones."""
        return self.authored_skin and bool((np.linalg.det(joints[:, :3, :3]) < 0).all())

    def _posed(self, primitive: dict, skin: dict, places: dict[int, np.ndarray], points: np.ndarray) -> tuple[np.ndarray, bool]:
        """A mesh on a skeleton stands where its bones are, whatever its own node says."""
        joints = np.array([places[j] for j in skin["joints"]])
        if "inverseBindMatrices" in skin:
            joints = joints @ self.table(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)[:len(joints)]
        out, whole, at = np.zeros_like(points), np.zeros((len(points), 1)), primitive["attributes"]
        for k in range(sum(a.startswith("JOINTS_") for a in at)):
            for j, w in zip(self.table(at[f"JOINTS_{k}"]).T.astype(np.int64), self.table(at[f"WEIGHTS_{k}"]).T.astype(float)):
                m = joints[j]
                out += w[:, None] * (np.einsum("nij,nj->ni", m[:, :3, :3], points) + m[:, :3, 3])
                whole += w[:, None]
        return np.where(whole > 0, out / np.where(whole > 0, whole, 1), points), self.reflected(joints)

    def _standings(self, node: dict, here: np.ndarray) -> list[np.ndarray]:
        """Where a node's mesh stands: with the node, or at each of the places about it that its copies have."""
        copies = node.get("extensions", {}).get("EXT_mesh_gpu_instancing")
        if copies is None:
            return [here]
        its = {k: copies["attributes"][k] for k in ("TRANSLATION", "ROTATION", "SCALE") if k in copies["attributes"]}
        if max(self.doc["accessors"][a]["count"] for a in its.values()) > MOST_COPIES:
            raise Unread("draws a mesh too many times to measure")
        rows = {k.lower(): self.table(a).astype(float) for k, a in its.items()}
        if "rotation" in rows:
            rows["rotation"] /= np.linalg.norm(rows["rotation"], axis=1, keepdims=True)
        return [here @ self.matrix(dict(zip(rows, row))) for row in zip(*rows.values())]

    def drawn(self) -> Iterator[Drawn]:
        """All that the scene draws, as the SDK draws it: each copy, and each mesh in the shape that it is saved with."""
        try:
            nodes = list(self.nodes())
            places = {n: here for n, _, here in nodes}
            solid = [(n, node, here, p) for n, node, stands in nodes if "mesh" in node for here in self._standings(node, stands)
                     for p in self.doc["meshes"][node["mesh"]]["primitives"] if p.get("mode", 4) in (_TRIANGLES, _STRIP, _FAN)]
            many = sum(max(self.doc["accessors"][a]["count"] for a in (p["attributes"]["POSITION"], p.get("indices", p["attributes"]["POSITION"])))
                       for _, _, _, p in solid)
            if many > MOST:
                raise Unread(f"draws {many} points in all, too many to measure")
            for n, node, here, p in solid:
                points = self.table(p["attributes"]["POSITION"]).astype(float)
                for t, w in zip(p.get("targets", ()), node.get("weights", self.doc["meshes"][node["mesh"]].get("weights", ()))):
                    if w and "POSITION" in t:
                        points += w * self.table(t["POSITION"])
                faces = (self.table(p["indices"]).astype(np.int64).ravel() if "indices" in p else np.arange(len(points)))
                if (mode := p.get("mode", 4)) == _TRIANGLES:
                    faces = faces[:len(faces) // 3 * 3].reshape(-1, 3)
                elif len(faces) < 3:
                    faces = np.zeros((0, 3), np.int64)
                elif mode == _FAN:
                    faces = np.stack([np.full(len(faces) - 2, faces[0]), faces[1:-1], faces[2:]], 1)
                else:  # a strip: every other triangle turns the other way
                    odd = np.arange(len(faces) - 2) % 2
                    faces = np.stack([faces[:-2], np.where(odd, faces[2:], faces[1:-1]), np.where(odd, faces[1:-1], faces[2:])], 1)
                if len(faces) and (faces.max() >= len(points) or faces.min() < 0):
                    raise Unread(f"a triangle of {node.get('name') or n} names a point that isn't there")
                if "skin" in node:
                    points, mirrored = self._posed(p, self.doc["skins"][node["skin"]], places, points)
                else:
                    points, mirrored = points @ here[:3, :3].T + here[:3, 3], bool(np.linalg.det(here[:3, :3]) < 0)
                if not np.isfinite(points).all():
                    raise Unread(f"has a point of {node.get('name') or n} that is nowhere")
                yield Drawn(str(node.get("name") or f"node {n}"), points, faces, p, mirrored)
        except (KeyError, IndexError, TypeError, ValueError, AttributeError, ArithmeticError) as e:
            raise Unread(f"is broken: {type(e).__name__}: {e}") from None

    def box(self, drawn: list[Drawn] | None = None) -> tuple[np.ndarray, np.ndarray]:
        """The corners of all that is drawn."""
        ends = [(d.points[d.faces.ravel()].min(0), d.points[d.faces.ravel()].max(0))
                for d in (self.drawn() if drawn is None else drawn) if len(d.faces)]
        if not ends:
            raise Unread("draws nothing")
        return np.min([a for a, _ in ends], 0), np.max([b for _, b in ends], 0)

    def picture(self, image: int) -> bytes:
        im = self.doc["images"][image]
        if "bufferView" not in im:
            raise Unread(f"picture {image} is another file")
        return self.view(im["bufferView"])


def textures(at: Any, name: str = "") -> Iterator[tuple[str, dict]]:
    """Each use of a texture in a material, its extensions' too, by the member that it is."""
    if isinstance(at, dict):
        if name.endswith("Texture") and "index" in at:
            yield name, at
        else:
            for k, v in at.items():
                yield from textures(v, k)


def shown(texture: dict) -> int | None:
    """The image that the SDK draws a texture with, of those that it names; None for one that it can't read."""
    more = texture.get("extensions", {})
    return next((more[k]["source"] for k in ("EXT_texture_webp", "EXT_texture_avif") if k in more), texture.get("source"))


def _fewer(doc: dict, table: str, uses: list[tuple[dict, str]]) -> None:
    kept = sorted({holder[k] for holder, k in uses})
    new = {old: i for i, old in enumerate(kept)}
    if table in doc:
        doc[table] = [doc[table][i] for i in kept]
        if not kept:
            del doc[table]
    for holder, k in {(id(h), k): (h, k) for h, k in uses}.values():
        holder[k] = new[holder[k]]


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
