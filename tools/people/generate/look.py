"""A sheet of a mesh, worked out by the processor: from the front, three quarters, the side and behind, and its head near; clay above,
colours below.

    python3 look.py x.glb ... --out <folder> [--near 0.86,0.2]

`--near`: where the close-up looks, as a share of the height, and how much of the height it shows; `--head` for a head alone."""

from __future__ import annotations

import argparse
import importlib.util
import io
import os
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from glb import Glb

# The drawer alone, by its file: the package around it wants the engine's own dependencies.
CHECKOUT = Path(os.environ.get("PALLADION_CHECKOUT", Path(__file__).resolve().parents[3]))
_spec = importlib.util.spec_from_file_location("draft", CHECKOUT / "python/palladion/figures/draft.py")
draft = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(draft)


def picture_of(glb, name="baseColorTexture"):
    for m in glb.json.get("materials", ()):
        t = m.get("pbrMetallicRoughness", {}).get(name)
        if t:
            tx = glb.json["textures"][t["index"]]
            source = tx.get("source", tx.get("extensions", {}).get("EXT_texture_webp", {}).get("source"))
            return np.asarray(Image.open(io.BytesIO(glb.view(glb.json["images"][source]["bufferView"]))).convert("RGB")).astype(float)
    return None


def sheet(path, near=None, head=False, high=640):
    glb = Glb(path)
    points, faces, _, uv = glb.mesh()
    points = points @ np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]]).T  # to z up, facing -y
    low, top = points.min(0), points.max(0)
    size = top - low
    middle = (low + top) / 2
    # One point may lie on two seams: corners by themselves carry the picture.
    corners = faces.ravel()
    colours = picture_of(glb)
    clay = draft.Part(faces, color=(0.55, 0.55, 0.55), rough=0.5, shines=0.25)
    painted = clay if colours is None else draft.Part(faces, uv=uv[corners].reshape(-1, 3, 2), picture=colours, rough=0.6, shines=0.15)
    wide = max(size[2] * 0.62, max(size[0], size[1]) * 1.04)
    w = round(high * wide / (size[2] * 1.06)) if size[2] > 0.5 * max(size[:2]) else round(high * 1.3)
    if w >= high * 1.3:
        w, wide = round(high * 1.3), max(max(size[0], size[1]) * 1.1, size[2] * 1.06 * 1.3)
    views = []
    for degrees in (0, 40, 90, 180):
        a = np.radians(degrees)
        away = np.array([np.sin(a), -np.cos(a), 0.06]) * size.max() * 4
        views.append((draft.Eye(middle + away, middle, wide), w))
    if near is not None or not head:
        at, much = near or (0.89, 0.22)
        # Where the head is: the middle of what lies that high.
        z = low[2] + at * size[2]
        band = points[np.abs(points[:, 2] - z) < 0.4 * much * size[2]]
        to = np.array([*(band.min(0)[:2] + band.max(0)[:2]) / 2, z]) if len(band) else middle
        for degrees in (0, 40):
            a = np.radians(degrees)
            views.append((draft.Eye(to + np.array([np.sin(a), -np.cos(a), 0.03]) * size.max() * 2, to, much * size[2]), high))
    rows = []
    for part in (clay, painted):
        rows.append(np.concatenate([draft.draw([(part, points)], eye, w, high) for eye, w in views], 1))
        if colours is None:
            break
    out = Image.fromarray(np.concatenate(rows, 0))
    ImageDraw.Draw(out).text((6, 4), f"{Path(path).name}  {len(faces)} triangles", fill=(255, 220, 90))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--near")
    parser.add_argument("--head", action="store_true")
    a = parser.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    for path in a.files:
        near = tuple(map(float, a.near.split(","))) if a.near else None
        sheet(path, near, a.head).save(a.out / (path.stem.replace("_00001_", "") + ".jpg"), quality=90)
        print(path.stem, flush=True)


if __name__ == "__main__":
    main()
