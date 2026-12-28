"""A made or bought thing from in front, both sides, behind and below on one sheet, to be looked at before it is used: a leg too many hides behind the others in the one view that a picture shows.

    python3 around.py it.glb ...      writes <name>-around.jpg here, and says how many separate pieces a level cut has at six heights (a dog 4, with a hanging tail 5)

Points strewn over the skin and drawn far to near: no card, about 20 seconds each on one core.
"""
import io
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import binary_dilation, binary_fill_holes, label

from marks import read

KINDS = {5126: "<f4", 5125: "<u4", 5123: "<u2", 5122: "<i2", 5121: "u1", 5120: "i1"}
SIDES = ((-90, 5), (0, 5), (90, 5), (180, 5), (45, -25), (0, -85), (-135, -30), (-55, 25))  # degrees round it, degrees above it


def skin(path):
    """Points (z up, standing on 0), faces, places in the paint, and the paint, of the largest mesh in the file."""
    d, body = read(path)

    def of(k):
        a = d["accessors"][k]
        v, t, wide = d["bufferViews"][a["bufferView"]], np.dtype(KINDS[a["componentType"]]), {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        got = np.ndarray((a["count"], wide), t, body, v.get("byteOffset", 0) + a.get("byteOffset", 0), (v.get("byteStride") or t.itemsize * wide, t.itemsize)).astype(float)
        return got / np.iinfo(t).max if a.get("normalized") else got

    it = max((p for m in d["meshes"] for p in m["primitives"]), key=lambda p: d["accessors"][p["indices"]]["count"])
    v = d["bufferViews"][d["images"][d["textures"][d["materials"][it["material"]]["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"]]["bufferView"]]
    paint = Image.open(io.BytesIO(body[v.get("byteOffset", 0) : v.get("byteOffset", 0) + v["byteLength"]])).convert("RGB").resize((2048, 2048))
    p = of(it["attributes"]["POSITION"])
    p = np.c_[p[:, 0], -p[:, 2], p[:, 1]]
    return p - p.min(0), of(it["indices"]).astype(int).reshape(-1, 3), of(it["attributes"]["TEXCOORD_0"]), np.asarray(paint) / 255


def around(path, size=620, many=6_000_000):
    p, faces, uv, paint = skin(path)
    r, e = np.random.default_rng(0), p[faces]
    out = np.cross(e[:, 1] - e[:, 0], e[:, 2] - e[:, 0])
    area = np.linalg.norm(out, axis=1)
    k = r.choice(len(faces), many, p=area / area.sum())
    w = r.dirichlet((1, 1, 1), many)[..., None]
    q, c = (e[k] * w).sum(1), ((uv[faces][k] * w).sum(1) % 1 * 2048).astype(int).clip(0, 2047)
    colour, out = paint[c[:, 1], c[:, 0]], (out / np.maximum(area, 1e-12)[:, None])[k]
    pieces = []
    for at in (0.06, 0.1, 0.15, 0.2, 0.25, 0.3):
        s, ground = q[abs(q[:, 2] / p[:, 2].max() - at) < 0.004], np.zeros((400, 400), bool)
        ground[tuple((s[:, :2] / p.max() * 380 + 10).astype(int).T)] = 1
        marks, n = label(binary_fill_holes(binary_dilation(ground)), np.ones((3, 3)))
        pieces.append(int((np.bincount(marks.ravel(), minlength=n + 1)[1:] > 25).sum()))
    middle, wide, sheet = p.max(0) / 2, 0.95 * np.linalg.norm(p.max(0)), []
    for turn, up in np.radians(SIDES):
        eye = np.array([np.cos(turn) * np.cos(up), np.sin(turn) * np.cos(up), np.sin(up)])
        right = np.array([-np.sin(turn), np.cos(turn), 0])
        top, u, one = np.cross(eye, right), q - middle, np.full((size, size, 3), 0.35)
        i, j, near = ((u @ right / wide + 0.5) * size).astype(int).clip(0, size - 1), ((0.5 - u @ top / wide) * size).astype(int).clip(0, size - 1), np.argsort(u @ eye)
        one[j[near], i[near]] = (colour * (0.35 + 0.65 * np.clip(out @ (eye + 0.5 * top - 0.4 * right) / 1.2, 0, 1))[:, None])[near]
        sheet.append(one)
    return np.vstack([np.hstack(sheet[:4]), np.hstack(sheet[4:])]), pieces


if __name__ == "__main__":
    for f in sys.argv[1:]:
        sheet, pieces = around(f)
        Image.fromarray((sheet * 255).astype(np.uint8)).save(f"{Path(f).stem}-around.jpg", quality=88)
        print(Path(f).stem, "pieces of a level cut, from the ground up:", pieces, flush=True)
