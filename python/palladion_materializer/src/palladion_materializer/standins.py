"""Stand-ins: what a scene shows of a thing that isn't there yet (assets in 3D, rule 5).

A stand-in is a GLB made here from what the author stated (``form``): the room the thing takes, its origin and front,
and a part for each name. So a scene builds before anything is spent, and nothing moves when the asset arrives. It is a
function of the form alone. Standard library only, since the SDK calls it at build time.
"""

from __future__ import annotations

import json
import struct
from typing import Any, Iterable, Mapping, NamedTuple

from .formats.form import room

GREY = (0.32, 0.34, 0.37)


class Box(NamedTuple):
    name: str
    low: tuple[float, float, float]  # engine axes, metres
    high: tuple[float, float, float]
    colour: tuple[float, float, float] = GREY  # linear


# A cube's six sides as corners of (0 or 1) along x, y and z, each seen from outside turning left.
_SIDES = (((0, 0, 0), (0, 0, 1), (0, 1, 1), (0, 1, 0)), ((1, 0, 0), (1, 1, 0), (1, 1, 1), (1, 0, 1)),
          ((0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)), ((0, 1, 0), (0, 1, 1), (1, 1, 1), (1, 1, 0)),
          ((0, 0, 0), (0, 1, 0), (1, 1, 0), (1, 0, 0)), ((0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)))


def _to_gltf(p: Iterable[float]) -> tuple[float, float, float]:
    """The engine's axes (z up, front -y) in glTF's (y up, front +z)."""
    x, y, z = p
    return x, z, -y


def boxes_glb(boxes: Iterable[Box]) -> bytes:
    """A GLB with one named part a box, each closed: the same bytes for the same boxes."""
    data, doc = bytearray(), {"asset": {"version": "2.0", "generator": "palladion stand-in"}, "scene": 0,
                              "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "materials": [], "accessors": [],
                              "bufferViews": [], "buffers": []}

    def held(raw: bytes, target: int, **accessor: Any) -> int:
        doc["bufferViews"].append({"buffer": 0, "byteOffset": len(data), "byteLength": len(raw), "target": target})
        data.extend(raw + b"\0" * (-len(raw) % 4))
        doc["accessors"].append({"bufferView": len(doc["bufferViews"]) - 1, **accessor})
        return len(doc["accessors"]) - 1

    index = struct.pack("<36H", *(4 * s + k for s in range(6) for k in (0, 1, 2, 0, 2, 3)))
    order = None
    for b in boxes:
        if not _solid(b):  # a socket: a named place that draws nothing
            doc["scenes"][0]["nodes"].append(len(doc["nodes"]))
            doc["nodes"].append({"name": b.name, "translation": list(_to_gltf((l + h) / 2 for l, h in zip(b.low, b.high)))})
            continue
        points, normals = [], []
        for side in _SIDES:
            corners = [_to_gltf(b.high[a] if c[a] else b.low[a] for a in range(3)) for c in side]
            axis = next(a for a in range(3) if len({c[a] for c in side}) == 1)
            out = _to_gltf((2 * side[0][axis] - 1 if a == axis else 0) for a in range(3))
            points += corners
            normals += [tuple(float(v) + 0.0 for v in out)] * 4
        flat = [struct.unpack("<3f", struct.pack("<3f", *p)) for p in points]
        at = held(struct.pack("<72f", *(v for p in points for v in p)), 34962, componentType=5126, count=24, type="VEC3",
                  min=[min(p[a] for p in flat) for a in range(3)], max=[max(p[a] for p in flat) for a in range(3)])
        way = held(struct.pack("<72f", *(v for p in normals for v in p)), 34962, componentType=5126, count=24, type="VEC3")
        if order is None:
            order = held(index, 34963, componentType=5123, count=36, type="SCALAR")
        n, m = len(doc["nodes"]), len(doc["meshes"])
        doc["materials"].append({"name": "stand-in", "pbrMetallicRoughness": {
            "baseColorFactor": [*b.colour, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.9}})
        doc["meshes"].append({"name": b.name, "primitives": [
            {"attributes": {"POSITION": at, "NORMAL": way}, "indices": order, "material": m}]})
        doc["nodes"].append({"name": b.name, "mesh": m})
        doc["scenes"][0]["nodes"].append(n)
    doc["buffers"].append({"byteLength": len(data)})
    return pack(doc, bytes(data))


def pack(doc: Mapping[str, Any], data: bytes) -> bytes:
    """A GLB of its JSON and its one buffer."""
    text = json.dumps(doc, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()
    text += b" " * (-len(text) % 4)
    data += b"\0" * (-len(data) % 4)
    chunks = struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(data), b"BIN\0") + data
    return struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks


def placed(form: Mapping[str, Any]) -> list[Box]:
    """Where the stand-in has each part, about the thing's origin. A part stands where its ``box`` says, and one that has
    none shares the room with the others that have none, in even slices from the ground up. Boxes are said about the
    origin; where that is a part (``part:<name>``), about the middle of the ground under the thing, and all is moved so that the
    part's middle is the origin."""
    low, high = room(form)
    boxes = [Box(p["name"], *(tuple(float(v) for v in c) for c in p["box"])) for p in form["parts"] if "box" in p]
    unplaced = [p["name"] for p in form["parts"] if "box" not in p]
    if not unplaced and not any(_solid(b) for b in boxes):
        unplaced = ["body"]  # the room is seen even where the author named nothing but sockets
    for i, name in enumerate(unplaced):
        z = [low[2] + (high[2] - low[2]) * k / len(unplaced) for k in (i, i + 1)]
        boxes.append(Box(name, (low[0], low[1], z[0]), (high[0], high[1], z[1])))
    if form["origin"].startswith("part:"):
        at = next(b for b in boxes if b.name == form["origin"][5:])
        by = [(a + b) / 2 for a, b in zip(at.low, at.high)]
        boxes = [b._replace(low=tuple(v - d for v, d in zip(b.low, by)), high=tuple(v - d for v, d in zip(b.high, by))) for b in boxes]
    return boxes


def _solid(b: Box) -> bool:
    return all(h > l for l, h in zip(b.low, b.high))


def standin(form: Mapping[str, Any]) -> bytes:
    """The stand-in of a thing: a box for each of its parts (``placed``), a socket as an empty part; of what acts, a body on
    bones (``standin_figures``)."""
    if "card" in form:
        from .standin_figures import figure

        return figure(form)
    return boxes_glb(placed(form))
