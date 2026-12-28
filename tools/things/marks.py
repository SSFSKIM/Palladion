"""The sign in a bought mesh's pictures that a model made them (XMP, `trainedAlgorithmicMedia`), kept in what is made of it. Its maker's terms forbid to take it out, and writing a picture anew does.

    python3 -I marks.py show it.glb ...                  the signs that each file's pictures carry
    python3 -I marks.py carry bought.glb made.glb ...    the bought one's sign into every picture of the others that has none, but not into an eye's, which is ours

Needs nothing but Python. The other parts of a GLB stay as they are, byte for byte; `asset.extras.made` says the same in plain words.
"""
import json
import re
import struct
import sys
import zlib
from pathlib import Path

HEAD, OPEN, CLOSE = b"http://ns.adobe.com/xap/1.0/\0", b"<?xpacket begin", b"<?xpacket end"


def sign(picture):
    """The XMP packet in a JPEG or PNG, or nothing."""
    i = picture.find(OPEN)
    i = i if i >= 0 else picture.find(b"<x:xmpmeta")
    if i < 0:
        return b""
    j = picture.find(CLOSE, i)
    return picture[i : picture.index(b"?>", j) + 2] if j >= 0 else picture[i : picture.index(b"</x:xmpmeta>", i) + 12]


def words(packet):
    """What the packet says of its making, as names and values."""
    return {k.decode(): v.decode() for k, v in re.findall(rb'(?:meshy|dc|Iptc4xmpExt|xmp):(\w+)="([^"]*)"', packet)}


def signed(picture, packet):
    """The same picture, its points untouched, with the packet; one that has a sign keeps it."""
    if not packet or sign(picture):
        return picture
    if picture[:2] == b"\xff\xd8":
        at = 2 + (2 + struct.unpack(">H", picture[4:6])[0] if picture[2:4] == b"\xff\xe0" else 0)  # after JFIF's own segment
        return picture[:at] + b"\xff\xe1" + struct.pack(">H", 2 + len(HEAD) + len(packet)) + HEAD + packet + picture[at:]
    if picture[:8] == b"\x89PNG\r\n\x1a\n":
        data = b"iTXt" + b"XML:com.adobe.xmp\0\0\0\0\0" + packet
        return picture[:33] + struct.pack(">I", len(data) - 4) + data + struct.pack(">I", zlib.crc32(data)) + picture[33:]
    raise ValueError("neither a JPEG nor a PNG")


def read(path):
    b = Path(path).read_bytes()
    n = struct.unpack("<I", b[12:16])[0]
    return json.loads(b[20 : 20 + n]), b[28 + n :]


def pictures(doc, body):
    for i in doc.get("images", []):
        v = doc["bufferViews"][i["bufferView"]]
        yield i, v, body[v.get("byteOffset", 0) : v.get("byteOffset", 0) + v["byteLength"]]


def packet_of(path):
    return next((s for _, _, p in pictures(*read(path)) if (s := sign(p))), b"")


def carried(path, packet):
    """Writes the packet into the file's pictures; how many got it."""
    doc, body = read(path)
    eyes = {doc["textures"][m["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"] for m in doc.get("materials", []) if m.get("name", "").startswith("eye.")}
    new, many = {}, 0
    for k, (_, v, p) in enumerate(pictures(doc, body)):
        q = p if k in eyes else signed(p, packet)
        many += q is not p
        new[id(v)] = q
    out = bytearray()
    for v in doc["bufferViews"]:
        part = new.get(id(v), body[v.get("byteOffset", 0) : v.get("byteOffset", 0) + v["byteLength"]])
        out += b"\0" * (-len(out) % 4)
        v["byteOffset"], v["byteLength"] = len(out), len(part)
        out += part
    out += b"\0" * (-len(out) % 4)
    doc["buffers"][0]["byteLength"] = len(out)
    doc["asset"].setdefault("extras", {})["made"] = words(packet)
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    Path(path).write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 28 + len(text) + len(out), len(text), b"JSON") + text + struct.pack("<I4s", len(out), b"BIN\0") + bytes(out))
    return many


def main():
    what, *files = sys.argv[1:]
    if what == "show":
        for f in files:
            doc, body = read(f)
            print(f, [(i["mimeType"], b"trainedAlgorithmicMedia" in sign(p), len(sign(p))) for i, _, p in pictures(doc, body)], doc["asset"].get("extras"))
        return
    packet = packet_of(files[0])
    if not packet:
        raise SystemExit(f"{files[0]}: its pictures carry no sign")
    for f in files[1:]:
        print(f, carried(f, packet), "pictures signed")


if __name__ == "__main__":
    main()
