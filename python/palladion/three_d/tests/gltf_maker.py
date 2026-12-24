"""Small glTF files for the tests, written here byte by byte."""

from __future__ import annotations

import json
import struct

import numpy as np

KINDS = {np.int8: 5120, np.uint8: 5121, np.int16: 5122, np.uint16: 5123, np.uint32: 5125, np.float32: 5126}
FORMS = {1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4", 16: "MAT4"}


class Maker:
    def __init__(self):
        self.doc: dict = {"asset": {"version": "2.0"}, "accessors": [], "bufferViews": []}
        self.data = bytearray()

    def view(self, data: bytes, **more) -> int:
        self.data += b"\0" * (-len(self.data) % 4)
        self.doc["bufferViews"].append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(data), **more})
        self.data += data
        return len(self.doc["bufferViews"]) - 1

    def rows(self, rows, kind=np.float32, **more) -> int:
        a = np.asarray(rows, kind)
        a = a.reshape(len(a), -1)
        self.doc["accessors"].append({"bufferView": self.view(a.astype(np.dtype(kind).newbyteorder("<")).tobytes()),
                                      "componentType": KINDS[kind], "count": len(a), "type": FORMS[a.shape[1]], **more})
        return len(self.doc["accessors"]) - 1

    def add(self, table: str, **entry) -> int:
        self.doc.setdefault(table, []).append(entry)
        return len(self.doc[table]) - 1

    def triangle(self, points=((0, 0, 0), (1, 0, 0), (0, 1, 0)), normals=None, **more) -> int:
        """A mesh of three points, and which one it is."""
        given = {"POSITION": self.rows(points)}
        if normals is not None:
            given["NORMAL"] = self.rows(normals)
        return self.add("meshes", primitives=[{"attributes": given, **more}])

    def glb(self) -> bytes:
        doc = dict(self.doc)
        if self.data:
            doc["buffers"] = [{"byteLength": len(self.data)}]
        text = json.dumps(doc).encode()
        text += b" " * (-len(text) % 4)
        chunks = struct.pack("<I4s", len(text), b"JSON") + text
        if self.data:
            data = bytes(self.data) + b"\0" * (-len(self.data) % 4)
            chunks += struct.pack("<I4s", len(data), b"BIN\0") + data
        return struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks


def png(pixels) -> bytes:
    """Height by width by 4 bytes as a PNG file."""
    import zlib

    a = np.asarray(pixels, np.uint8)
    h, w, _ = a.shape
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))  # noqa: E731
    rows = b"".join(b"\0" + row.tobytes() for row in a)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows))
            + chunk(b"IEND", b""))
