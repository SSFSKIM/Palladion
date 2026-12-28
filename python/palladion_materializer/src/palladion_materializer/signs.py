"""Statements of machine origin, never credentials. One list of distinct, verbatim statements in the lock, the
GLB, a figure's rig and the library. Never copy a prompt, an editor's ordinary metadata or a C2PA signature onto
different bytes. Never open an image decoder to read or write a statement. The SDK reads this too (stdlib only)."""

from __future__ import annotations

import base64
import json
import logging
import os
import struct
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path
from urllib.parse import unquote

from .formats.jsonio import canonical_bytes

_log = logging.getLogger(__name__)
_PNG = b"\x89PNG\r\n\x1a\n"
_KEY = b"XML:com.adobe.xmp"
_APP1 = b"http://ns.adobe.com/xap/1.0/\0"
_IPTC = "{http://iptc.org/std/Iptc4xmpExt/2008-02-29/}DigitalSourceType"
_RDF = "{http://www.w3.org/1999/02/22-rdf-syntax-ns#}"
_SOURCES = "{urn:palladion:provenance:1}signs"
_TYPES = {"trainedAlgorithmicMedia", "compositeWithTrainedAlgorithmicMedia", "algorithmicMedia", "compositeSynthetic"}
_GENERATORS = {"https://tripo3d.ai", "https://www.meshy.ai", "https://www.hi3d.ai"}
_LIMIT = 60_000  # one JPEG APP1, with room for its header
_MAX_SIGNS = 32


def _xml(text: str) -> ET.Element:
    # UTF-8 only. No DTD, entity declarations, external resources or alternate encoding. Bound the tree as well
    # as the packet: namespace expansion can otherwise give a short name a very long one many times over.
    if (len(text) > _LIMIT or len(text.encode()) > _LIMIT or "\0" in text or "<!" in text
            or text.count("<") > 512 or text.count("=") > 512):
        raise ValueError
    if text.count("<?xpacket begin") != text.count("<?xpacket end"):
        raise ValueError
    root = ET.fromstring(text)
    if root.tag not in ("{adobe:ns:meta/}xmpmeta", _RDF + "RDF"):
        raise ValueError
    return root


def _statement(text: str) -> str | None:
    """Keep a maker-only packet verbatim. In mixed XMP, select only the disclosure and its identifiers,
    not the prompt, location, edit history or other descriptions sharing its envelope."""
    root = _xml(text)
    if root.find(".//" + _SOURCES) is not None:
        return None
    fields, machine = [], False
    clean = "<?" not in text.replace("<?xpacket ", "")
    for node in root.iter():
        if node.tag in ("{adobe:ns:meta/}xmpmeta", _RDF + "RDF", _RDF + "Description"):
            clean &= not (node.text or "").strip()
            properties = node.items()
        else:
            clean &= not (node.attrib.keys() - {_RDF + "resource"})
            properties = [(node.tag, node.text or node.get(_RDF + "resource", ""))]
        clean &= not (node.tail or "").strip()
        for name, value in properties:
            if name == _RDF + "about" and not value:
                continue
            local = name.rsplit("}", 1)[-1]
            if name == _IPTC and value.strip().rsplit("/", 1)[-1] in _TYPES:
                machine = True
            elif (local == "AIGenerated" and value.lower() in ("true", "1")) or (local == "AIGC" and value):
                machine = True
            elif name not in ("{http://ns.adobe.com/xap/1.0/}CreateDate", "{http://purl.org/dc/elements/1.1/}publisher") and local not in (
                    "Provider", "System", "ContentID", "Info", "AIModel", "AIModelVersion", "ContentProducer", "ProduceID"):
                clean = False
                continue
            fields.append((name, value))
    if not machine:
        return None
    if clean:
        return text
    rdf = ET.Element(_RDF + "RDF")
    desc = ET.SubElement(rdf, _RDF + "Description", {_RDF + "about": ""})
    for key, value in fields:
        ET.SubElement(desc, key).text = value
    return ET.tostring(rdf, encoding="unicode")


def merge(*groups) -> list[dict[str, str]]:
    """Validate again on crossing a file boundary, including a sign written by us. Never unpack a bundle recursively."""
    out, size = [], 0
    for group in groups:
        if not isinstance(group, (tuple, list)) or len(group) > _MAX_SIGNS:
            _log.warning("Ignoring malformed or excessive source signs")
            continue
        for item in group:
            try:
                if not isinstance(item, dict) or len(item) != 1:
                    raise ValueError
                (key, value), = item.items()
                if not isinstance(value, str) or not value or len(value) > _LIMIT:
                    raise ValueError
                if item in out:
                    continue
                if key == "xmp":
                    value = _statement(value)
                    if not value:
                        continue
                    item = {"xmp": value}
                    if item in out:
                        continue
                elif key == "generator":
                    if value not in _GENERATORS:
                        continue
                elif key == "AIGenerated" and value.lower() not in ("true", "1"):
                    continue
                elif key not in ("AIGC", "AIGenerated") or not value.isprintable():
                    raise ValueError
                n = len(value.encode())
                if size + n > _LIMIT or len(out) >= _MAX_SIGNS:
                    raise ValueError
                out.append(item)
                size += n
            except (ValueError, ET.ParseError, LookupError):
                _log.warning("Ignoring a broken or oversized source sign")
    return out


def _chunks(data: bytes):
    """(start, end, key, value) of XMP and explicit PNG text only. Lengths checked before taking slices."""
    if data.startswith(_PNG):
        i = 8
        while i + 12 <= len(data):
            size, kind = struct.unpack_from(">I4s", data, i)
            end = i + 12 + size
            if end > len(data):
                raise ValueError
            if kind in (b"iTXt", b"tEXt", b"zTXt"):
                key = data[i + 8:min(i + 88, end - 4)].split(b"\0", 1)[0]
                if key in (_KEY, b"AIGC", b"AIGenerated"):
                    value = None
                    if size <= _LIMIT + 128 and zlib.crc32(data[i + 4:end - 4]) == struct.unpack_from(">I", data, end - 4)[0]:
                        raw = data[i + 9 + len(key):end - 4]
                        if kind == b"iTXt" and raw.startswith(b"\0\0"):
                            fields = raw[2:].split(b"\0", 2)
                            if len(fields) == 3:
                                value = fields[2]
                        elif kind == b"tEXt":
                            value = raw
                    yield i, end, key, value  # None: bad or compressed, but the following chunk can still be read
            if kind == b"IEND":
                break
            i = end
    elif data.startswith(b"RIFF") and data[8:12] == b"WEBP":
        i = 12
        while i + 8 <= len(data):
            kind, size = struct.unpack_from("<4sI", data, i)
            end = i + 8 + size + size % 2
            if end > len(data):
                raise ValueError
            if kind == b"XMP ":
                if size > _LIMIT:
                    raise ValueError
                yield i, end, _KEY, data[i + 8:i + 8 + size]
            i = end
    elif data.startswith(b"\xff\xd8"):
        i = 2
        while i + 4 <= len(data) and data[i] == 255 and data[i + 1] not in (0xda, 0xd9):
            if data[i + 1] == 255:
                i += 1
                continue
            kind, size = struct.unpack_from(">HH", data, i)
            end = i + 2 + size
            if size < 2 or end > len(data):
                raise ValueError
            if kind == 0xffe1 and data.startswith(_APP1, i + 4, end):
                yield i, end, _KEY, data[i + 4 + len(_APP1):end]
            i = end


def _read(data: bytes):
    records, xmp = [], None
    try:
        for count, (start, end, key, value) in enumerate(_chunks(data)):
            if count >= _MAX_SIGNS:
                raise ValueError
            try:
                if value is None:
                    raise ValueError
                if key == _KEY:
                    text = value.decode()
                    root = _xml(text)
                    bundle = root.find(".//" + _SOURCES)
                    records = merge(records, json.loads(bundle.text or "") if bundle is not None else [{"xmp": text}])
                    xmp = (start, end, root) if xmp is None else False  # ambiguous: don't write a third
                else:
                    records = merge(records, [{key.decode(): value.decode()}])
            except (ValueError, LookupError, ET.ParseError, RecursionError):
                _log.warning("Ignoring a damaged or unsupported source sign")
                if key == _KEY:
                    xmp = False
        return records, xmp
    except (ValueError, LookupError, ET.ParseError, RecursionError):
        _log.warning("Ignoring damaged or unsupported picture metadata")
        return records, False


def picture(data: bytes) -> list[dict]:
    return _read(data)[0]


def _packet(records: list[dict], existing) -> bytes:
    # A single packet is left byte-for-byte intact. For several sources don't pretend one maker made them
    # all: one standard XMP slot holds the originals separately, and their common IPTC term if there is one.
    if existing is None and len(records) == 1 and "xmp" in records[0]:
        return records[0]["xmp"].encode()
    root = existing if existing is not None else ET.Element("x:xmpmeta", {"xmlns:x": "adobe:ns:meta/"})
    rdf = root if root.tag == _RDF + "RDF" else root.find(_RDF + "RDF")
    if rdf is None:
        rdf = ET.SubElement(root, _RDF + "RDF")
    desc = ET.SubElement(rdf, _RDF + "Description", {_RDF + "about": ""})
    terms = {v for row in records if "xmp" in row for node in _xml(row["xmp"]).iter()
             if (v := node.get(_IPTC) or (node.text if node.tag == _IPTC else None))}
    if len(terms) == 1:
        desc.set(_IPTC, terms.pop())
    ET.SubElement(desc, _SOURCES).text = canonical_bytes(records).decode()
    return ET.tostring(root, encoding="utf-8")


def _webp(data: bytes, packet: bytes, where) -> bytes:
    """XMP requires extended WebP. A simple file only needs its canvas copied from the frame header."""
    start, end = where[:2] if where else (len(data), len(data))
    frame = data[12:start] + data[end:]
    if frame.startswith(b"VP8X") and len(frame) >= 18:
        frame = frame[:8] + bytes([frame[8] | 4]) + frame[9:]
    else:
        if frame.startswith(b"VP8 ") and frame[11:14] == b"\x9d\x01\x2a":
            w, h = struct.unpack_from("<HH", frame, 14)
            alpha, width, height = 0, (w & 16383) - 1, (h & 16383) - 1
        elif frame.startswith(b"VP8L") and frame[8:9] == b"\x2f":
            v, = struct.unpack_from("<I", frame, 9)
            alpha, width, height = (v >> 24) & 16, v & 16383, (v >> 14) & 16383
        else:
            raise ValueError
        frame = struct.pack("<4sII", b"VP8X", 10, 4 | alpha) + width.to_bytes(3, "little") + height.to_bytes(3, "little") + frame
    body = b"WEBP" + frame + struct.pack("<4sI", b"XMP ", len(packet)) + packet + b"\0" * (len(packet) % 2)
    return b"RIFF" + struct.pack("<I", len(body)) + body


def signed(data: bytes, records: list[dict]) -> bytes:
    """The encoded picture, changing only a metadata chunk. No second APP1 or competing iTXt."""
    webp = data.startswith(b"RIFF") and data[8:12] == b"WEBP"
    if not records or not (webp or data.startswith((_PNG, b"\xff\xd8"))):
        return data
    old, where = _read(data)
    both = merge(old, records)
    if where is False or both == old:
        return data
    try:
        packet = _packet(both, where[2] if where and not old else None)
        if len(packet) > _LIMIT:
            raise ValueError
        if webp:
            return _webp(data, packet, where)
        if data.startswith(_PNG):
            start = end = 33  # after IHDR
            chunk = b"iTXt" + _KEY + b"\0\0\0\0\0" + packet
            chunk = struct.pack(">I", len(chunk) - 4) + chunk + struct.pack(">I", zlib.crc32(chunk))
        else:
            start = end = 2
            if data[2:4] == b"\xff\xe0":  # JFIF must be first
                start = end = 4 + struct.unpack_from(">H", data, 4)[0]
            chunk = b"\xff\xe1" + struct.pack(">H", 2 + len(_APP1) + len(packet)) + _APP1 + packet
        if where:
            start, end = where[:2]
        if end > len(data):
            raise ValueError
        return data[:start] + chunk + data[end:]
    except (ValueError, RecursionError, OverflowError, struct.error):
        _log.warning("Source signs do not fit this picture")
        return data


def model(doc: dict, view, files=None) -> list[dict]:
    """Also used when the SDK turns the textures into arrays and there will be nowhere in them for a packet."""
    asset = doc.get("asset", {})
    if not isinstance(asset, dict):
        return []
    extra, generator = asset.get("extras"), asset.get("generator")
    out = merge(extra.get("signs", []) if isinstance(extra, dict) else [],
                [{"generator": generator}] if isinstance(generator, str) and generator in _GENERATORS else [])
    seen = set()
    images = doc.get("images", [])
    if not isinstance(images, list):
        return out
    for image in images:
        try:
            if "uri" in image:
                uri = image["uri"]
                if uri[:5].lower() == "data:":
                    head, _, body = uri.partition(",")
                    if not head.endswith(";base64"):
                        raise ValueError
                    raw = base64.b64decode(body, validate=True)
                else:  # only the supplied map; never resolve a path or address ourselves
                    raw = files[os.path.normpath(unquote(uri))].read_bytes()
                out = merge(out, picture(raw))
            elif (i := image["bufferView"]) not in seen:
                seen.add(i)
                out = merge(out, picture(view(i)))
        except Exception:  # noqa: BLE001 - an unreadable view isn't grounds to lose the other signs, let alone a purchase
            _log.warning("Cannot read a model picture for source signs")
    return out


def file(path: Path, files=None) -> list[dict]:
    """An input, also of an old lock whose media didn't record any signs."""
    try:
        with path.open("rb") as f:
            magic = f.read(8)
            if magic.startswith((_PNG, b"\xff\xd8", b"RIFF")):
                return picture(magic + f.read())
        if magic.startswith(b"glTF") or path.suffix.lower() == ".gltf":
            from .recipes.glb import Glb

            g = Glb.read(path)
            return model(g.doc, g.view, files)
    except Exception:  # noqa: BLE001 - optional metadata must never block a recipe
        _log.warning("Cannot read source signs from a file")
    return []
