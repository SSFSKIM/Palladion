"""Reproduce the geometry from the pinned Japanese Classroom Mitsuba 3 export.

    python3 -I perf/c11/library/classroom/convert.py classroom.zip NEW_DIRECTORY

This is a conversion of one input, not a general OBJ or Mitsuba reader.
Only the XML, OBJs and licence are read, in memory. Compare decompressed
JSON across zlib versions; the staged benchmark uses the committed gzip.
"""
import gzip
import hashlib
import io
import json
import sys
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

ARCHIVE_URL = "https://benedikt-bitterli.me/resources/mitsuba/classroom.zip"
ARCHIVE_SHA256 = "a421390a9e37e844ae43b43c76d7a94b0ba34c295a4f411406aaa73ff57803f0"
ARCHIVE_SIZE = 27_531_111
ROOT = "classroom/"
SHAPE_COUNT = 79

# Flat stand-ins for the three bitmap textures, picked as 8-bit sRGB and stored as linear
# reflectance. The textures themselves are not read.
TEXTURE_SUBSTITUTES = {
    # wood1.jpg: the teacher's lectern (Lectern_0001..0005), a medium oak.
    "LecternBSDF": (170, 125, 80),
    # wood2.jpg: desk tops and chair seats (ChairWood_0001..0007), a light birch.
    "ChairWoodBSDF": (200, 160, 115),
    # blackboard.jpg: bound only to WoodFrame_0001/0002, open-backed wooden frames around the two
    # side boards (Whiteboard2_*), so a darker stained wood rather than a board colour.
    "WoodFrameBSDF": (120, 80, 50),
}

DERIVED_NOTICE = f"""\
Japanese Classroom, geometry only (geometry.json.gz in this directory)

Original work: "Japanese Classroom" by NovaZeeke,
  http://www.blendswap.com/blends/view/75940
Mitsuba 3 version: Benedikt Bitterli, https://benedikt-bitterli.me/resources/
  (archive {ARCHIVE_URL},
   SHA-256 {ARCHIVE_SHA256})
Licence: Creative Commons Attribution 3.0 (CC BY 3.0),
  https://creativecommons.org/licenses/by/3.0/

This is a modified version. convert.py in this directory made it from the archive above:
- the triangle meshes of all {SHAPE_COUNT} shapes of scene_v3.xml, each shape's to_world baked in
  and converted from Y-up to right-handed Z-up, (x, y, z) -> (x, -z, y), in metres; vertex
  positions, winding and triangle order kept; normals and texture coordinates dropped;
- each material reduced to one linear RGB colour (the first rgb value of its BSDF); the three
  image textures are not included and are replaced by fixed flat colours;
- the camera, environment map, textures and reference renders are not included.

The upstream LICENSE.txt follows (trailing whitespace trimmed).

----------------------------------------------------------------------------------------------
"""


def srgb8_to_linear(c: int) -> float:
    s = c / 255.0
    lin = s / 12.92 if s <= 0.04045 else ((s + 0.055) / 1.055) ** 2.4
    return round(lin, 6)


def mesh(archive, shape, materials):
    # The pinned transforms are positive uniform scales and translations.
    m = list(map(float, shape.find("transform/matrix").get("value").split()))
    scale = m[0]
    if not (scale > 0 and m == [scale, 0, 0, m[3], 0, scale, 0, m[7], 0, 0, scale, m[11], 0, 0, 0, 1]):
        raise ValueError("unexpected shape transform")
    positions, indices = [], []
    path = shape.find("string[@name='filename']").get("value")
    for line in archive.read(ROOT + path).decode("ascii").splitlines():
        if line.startswith("v "):
            x, y, z = map(float, line.split()[1:])
            # Bake to_world before the right-handed (x, y, z) -> (x, -z, y).
            world = (scale*x + m[3], -scale*z - m[11], scale*y + m[7])
            positions.append([round(v, 7) + 0.0 for v in world])
        elif line.startswith("f "):
            a, b, c = line.split()[1:]
            indices.append([int(t.split("/")[0])-1 for t in (a, b, c)])
    material = shape.find("ref").get("id")
    if material in TEXTURE_SUBSTITUTES:
        color = list(map(srgb8_to_linear, TEXTURE_SUBSTITUTES[material]))
    else:
        # Diffuse reflectance, or the first (specular) RGB on the conductors.
        color = list(map(float, materials[material].find(".//rgb").get("value").split(",")))
    return dict(name=shape.get("id"), material=material, color=color, positions=positions, indices=indices)


def convert(source, output):
    data = source.read_bytes()
    if len(data) != ARCHIVE_SIZE or hashlib.sha256(data).hexdigest() != ARCHIVE_SHA256:
        sys.exit("not the pinned classroom.zip")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        scene = ET.fromstring(archive.read(ROOT + "scene_v3.xml"))
        materials = {b.get("id"): b for b in scene.findall("bsdf")}
        shapes = [mesh(archive, shape, materials) for shape in scene.findall("shape")]
        notice = archive.read(ROOT + "LICENSE.txt").decode("utf-8")
    payload = json.dumps(shapes, separators=(",", ":"), allow_nan=False).encode("ascii")
    output.mkdir()
    with (output/"geometry.json.gz").open("xb") as out:
        with gzip.GzipFile(filename="", fileobj=out, mode="wb", compresslevel=9, mtime=0) as gz:
            gz.write(payload)
    licence = DERIVED_NOTICE + "\n".join(line.rstrip() for line in notice.rstrip().splitlines())
    (output/"LICENSE.txt").write_text(licence+"\n", encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    convert(Path(sys.argv[1]), Path(sys.argv[2]))
