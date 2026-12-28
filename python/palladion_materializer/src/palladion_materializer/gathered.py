"""A ``.gltf`` with its files beside it as one table of bytes, as a GLB has it. Standard library only: the SDK takes an
author's own file so, and the recipes a library's."""

from __future__ import annotations

import base64
import json
import re
from typing import Callable
from urllib.parse import unquote

_DATA = re.compile(r"^data:([\w/+.-]*)[^,]*;base64,")
_TYPE = {"png": "image/png", "jpg": "image/jpeg", "jpeg": "image/jpeg", "webp": "image/webp", "ktx2": "image/ktx2"}


def gathered(text: bytes, beside: Callable[[str], bytes]) -> tuple[dict, bytes]:
    """The document with every buffer and picture in its one buffer, and that. ``beside`` gives a file by its relative path
    and decides which it gives. ``ValueError`` says what is wrong with the file."""
    doc = json.loads(text)
    if not isinstance(doc, dict):
        raise ValueError("says nothing of itself")
    data, tables = bytearray(), []  # of each table: where it begins, and how long it is

    def read(uri) -> bytes:
        if not isinstance(uri, str):
            raise ValueError("names a file by no name")
        if m := _DATA.match(uri):
            return base64.b64decode(uri[m.end():])
        name = unquote(uri)
        if re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:|^/", name) or ".." in re.split(r"[/\\]", name):
            raise ValueError(f"names a file elsewhere: {name!r}")
        return beside(name)

    def held(raw: bytes) -> int:
        data.extend(b"\0" * (-len(data) % 4))
        at = len(data)
        data.extend(raw)
        return at

    for b in doc.get("buffers", ()):
        raw = read(b.get("uri"))
        size = b.get("byteLength", len(raw))
        if len(raw) < size:
            raise ValueError(f"has a table of {len(raw)} bytes that says it has {size}")
        tables.append((held(raw), size))
    for v in doc.get("bufferViews", ()):
        of, at = v.get("buffer", 0), v.get("byteOffset", 0)
        if not (0 <= of < len(tables) and 0 <= at and 0 <= v["byteLength"] <= tables[of][1] - at):  # else it would read the next one's
            raise ValueError("reads past the end of a table")
        v["buffer"], v["byteOffset"] = 0, tables[of][0] + at
    for i in doc.get("images", ()):
        if "uri" in i:
            uri = i.pop("uri")
            raw = read(uri)
            kind = m[1] if (m := _DATA.match(uri)) else _TYPE.get(uri.rsplit(".", 1)[-1].lower())
            i.setdefault("mimeType", kind or "image/png")
            doc.setdefault("bufferViews", []).append({"buffer": 0, "byteOffset": held(raw), "byteLength": len(raw)})
            i["bufferView"] = len(doc["bufferViews"]) - 1
    doc["buffers"] = [{"byteLength": len(data)}]
    return doc, bytes(data)
