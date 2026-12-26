"""The near mesh of a person painted anew by the picture model, sharp and without light, before `actor.py` makes the figure of it.

    python3 anew.py out-folder "words of who it is" name=mesh.glb:picture.png ...  [--style "..."] [--apart 0]     with a card

`repaint.py` of `tools/things` does the work (side after side, only what isn't painted yet open, the light taken out, laid on the texture); this says
what a head needs beside it: its sides, its words, the face once more from near, and whether eyes, nose and mouth stayed where they are in the mesh.
Writes out-folder/<name>.glb, the same mesh with the new picture in it, and out-folder/<name>/ with what was drawn.
"""
import argparse
import io
import json
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path.home() / "pbw/gen-things")]  # `repaint.py`, `onto.py`, `glbs.py` and `apart.py` of tools/things lie beside this
import onto  # noqa: E402
import repaint as R  # noqa: E402
from comfy import ROOT, Comfy  # noqa: E402

STYLE = "a finished frame of an animated feature film from a great studio"
HOLD = "exactly the same position, outline, face, expression, size and framing: nothing moves, nothing is added, eyes, nose and mouth stay where they are"
SIDES = "0:0,40:0,-40:0,80:0,-80:0,125:5,-125:5,180:10,0:45,0:-30"


def words(style):
    even = "Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere."
    R.HOLD, R.EVEN = HOLD, even
    R.SHEET = ("The first picture is a sheet with {n} views of one computer model of {what}, turned a little from view to view. Make each view " + style + " with the same single person, in exactly the same place "
               "on the sheet, with " + HOLD + ". Skin, brows, lips and hair get the fine detail of the second picture, alike in all views. A view that shows no face in the model shows none. " + even + " No text, no lines.")
    R.SIDE = ("The first picture shows {what}{place}; a part of it is finished and the rest is a blurred computer model. Make all of it " + style + " with " + HOLD + ". The sharp part stays as it is; the blurred part gets the "
              "fine detail, colours and pattern of the sharp part beside it. {model}" + even)
    R.MODEL = "The second picture shows the same person from about the same side: take the look from there and not the position. "
    R.NEAR = ("The first picture is a close view of the face of {what}, not quite sharp. Make it " + style + ", an extreme close-up with " + HOLD + ". Real fine pores and soft colour changes of the skin, single hairs in the brows, "
              "the fine lines of the lips. The colours stay. " + even)


def written(source, texture, target):
    """The mesh's file with another picture of its colour."""
    raw = source.read_bytes()
    n = struct.unpack_from("<I", raw, 12)[0]
    g, body = json.loads(raw[20:20 + n]), bytearray(raw[20 + n + 8:])
    image = g["images"][g["textures"][g["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"]].get("source", 0)]
    held = io.BytesIO()
    texture.save(held, "PNG")
    body += b"\0" * (-len(body) % 4)
    g["bufferViews"].append({"buffer": 0, "byteOffset": len(body), "byteLength": held.tell()})
    image["bufferView"], image["mimeType"] = len(g["bufferViews"]) - 1, "image/png"
    body += held.getvalue()
    body += b"\0" * (-len(body) % 4)
    g["buffers"][0]["byteLength"] = len(body)
    head = json.dumps(g).encode()
    head += b" " * (-len(head) % 4)
    target.write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(head) + len(body)) + struct.pack("<I4s", len(head), b"JSON") + head + struct.pack("<I4s", len(body), b"BIN\0") + bytes(body))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("out", type=Path), a.add_argument("who"), a.add_argument("each", nargs="+"), a.add_argument("--style", default=STYLE), a.add_argument("--sides", default=SIDES)
    a.add_argument("--near", default="0:0.62:.20,-35:0.62:.2,35:0.62:.2", help="side:height:half the width, of the face from near, in heights of the mesh")
    a.add_argument("--size", type=int, default=4096), a.add_argument("--high", type=int, default=1024), a.add_argument("--apart", type=int, default=1)
    a = a.parse_args()
    words(a.style)
    pairs = lambda text: [tuple(map(float, s.split(":"))) for s in text.split(",")]  # noqa: E731
    apart = None
    if a.apart:
        from apart import Apart
        apart = Apart()
    with Comfy(card_gb=4) as comfy:
        for one in a.each:
            name, files = one.split("=")
            mesh, first = (f if f.exists() else a.out.parent / f for f in map(Path, files.split(":")))
            folder = a.out / name
            folder.mkdir(parents=True, exist_ok=True)
            thing = R.Thing(mesh)
            shutil.copy(first, ROOT / "in" / f"{name}-first.png")
            p = R.Painter(comfy, name, a.who, thing, folder, a.size, a.high, apart)
            p.sheet(pairs("0:0,45:0,-45:0,180:10,100:0,-100:0"), f"{name}-first.png")
            for k, s in enumerate(pairs(a.sides)):
                p.side(k, s)
            for k, (side, high, half) in enumerate(pairs(a.near) if a.near else []):
                s = np.radians(side - 90)
                to = np.array([0, 0, high])
                p.shot(k, onto.looking(to + 4 * np.array([np.cos(s), np.sin(s), 0]), to, half / 4))
            p.done()
            written(mesh, Image.open(folder / "texture.png"), a.out / f"{name}.glb")


if __name__ == "__main__":
    main()
