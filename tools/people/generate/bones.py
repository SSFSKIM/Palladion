"""Plans of a mesh from the front, its left and above, with rulers in metres, and a rigged one's bones on them, coloured by what moves each point.

    python3 bones.py x.glb ... --out <folder>

Figures' own ways: x to its left, y behind it, z up. A place for a card or a part is read off two of the plans."""

from __future__ import annotations

import argparse
import colorsys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import glb


def skeleton(g):
    """Names, parents (-1: none) and places of the joints of the file's one skin."""
    nodes, joints = g.json["nodes"], g.json["skins"][0]["joints"]
    above = {c: i for i, n in enumerate(nodes) for c in n.get("children", ())}
    at = lambda i: np.array(nodes[i].get("translation", (0, 0, 0)), float) + (at(above[i]) if i in above else 0)  # noqa: E731
    return [nodes[j]["name"] for j in joints], [joints.index(above[j]) if above.get(j) in joints else -1 for j in joints], np.array([at(j) for j in joints])


def picture(path, high=1000):
    g = glb.Glb(path)
    points, faces, normals, _ = g.mesh()
    turn = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])
    points = points @ turn.T
    normals = (glb.normals_of(points, faces) if normals is None else normals @ turn.T)[faces].mean(1)
    a = g.json["meshes"][0]["primitives"][0]["attributes"]
    names, base = [], np.full((len(faces), 3), 190.0)
    if "JOINTS_0" in a:
        joint, share = g.array(a["JOINTS_0"]), g.array(a["WEIGHTS_0"])
        names, parents, places = skeleton(g)
        places = places @ turn.T
        most = joint[np.arange(len(joint)), share.argmax(1)][faces[:, 0]]
        base = np.array([colorsys.hsv_to_rgb(i * 0.381 % 1, 0.55, 0.95) for i in range(len(names))])[most] * 255
    low, size = points.min(0), np.ptp(points, 0)
    scale = (high - 90) / size[2]
    step = min((s for s in (0.02, 0.05, 0.1, 0.2, 0.5, 1.0) if s * scale >= 45), default=1.0)
    middle = points[faces].mean(1)
    out = []
    # What goes right, what goes up, from where one looks and which way that is.
    for title, u, v, look, sign in (("from the front", 0, 2, 1, -1), ("from its left", 1, 2, 0, 1), ("from above", 0, 1, 2, 1)):
        wide, tall = int(size[u] * scale) + 90, int(size[v] * scale) + 90
        on = lambda p: np.stack([60 + (p[:, u] - low[u]) * scale, tall - 40 - (p[:, v] - low[v]) * scale], -1)  # noqa: E731,B023
        im = Image.new("RGB", (wide, max(tall, high)), (46, 48, 52))
        d = ImageDraw.Draw(im)
        seen = np.nonzero(normals[:, look] * sign > 0)[0]
        seen = seen[np.argsort(middle[seen, look] * sign)]
        xy = on(points)
        shade = base[seen] * (0.4 + 0.6 * np.abs(normals[seen, look]))[:, None]
        for f, c in zip(faces[seen], shade.astype(int)):
            d.polygon([tuple(xy[k]) for k in f], fill=tuple(c))
        for axis, along in ((u, 0), (v, 1)):
            for k in range(int(np.ceil(low[axis] / step)), int((low[axis] + size[axis]) / step) + 1):
                p = np.array([low, low])[:1].copy()
                p[0, axis] = k * step
                x, y = on(p)[0]
                line = [(x, 0), (x, im.height)] if along == 0 else [(0, y), (wide, y)]
                d.line(line, fill=(95, 98, 105) if k else (150, 120, 60), width=1)
                d.text((x + 2, im.height - 12) if along == 0 else (2, y - 11), f"{k * step:.2f}".rstrip("0").rstrip("."), fill=(255, 220, 120))
        if names:
            j = on(places)
            for i, p in enumerate(parents):
                if p >= 0:
                    d.line([tuple(j[p]), tuple(j[i])], fill=(0, 0, 0), width=4)
                    d.line([tuple(j[p]), tuple(j[i])], fill=(255, 255, 255), width=2)
            for i, name in enumerate(names):
                x, y = j[i]
                d.ellipse([x - 4, y - 4, x + 4, y + 4], fill=(255, 60, 40))
                if len(names) < 60 and look != 2:
                    d.text((x + 5, y - 5), name.replace("bone ", ""), fill=(255, 255, 160))
        d.text((64, 4), f"{path.stem} {title}: {'xyz'[u]} across, {'xyz'[v]} up", fill=(255, 255, 255))
        out.append(im)
    whole = Image.new("RGB", (sum(i.width for i in out), max(i.height for i in out)), (46, 48, 52))
    x = 0
    for i in out:
        whole.paste(i, (x, 0))
        x += i.width
    return whole


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    a = parser.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    for f in a.files:
        picture(f).save(a.out / f"{f.stem}-bones.jpg", quality=90)
