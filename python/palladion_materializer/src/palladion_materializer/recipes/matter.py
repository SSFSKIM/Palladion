"""What a surface is said to be of, where that says nothing: a generator that knows no more than colours calls all of it a metal, and as rough
as can be, in a white picture or by leaving it out, which glTF reads the same way. Wool of dull metal is what that would be."""

from __future__ import annotations

import numpy as np

from .bake import opened
from .glb import Glb

ALL = 0.97  # so much of both, everywhere, is no metal that there is
ROUGH = 0.8  # skin, cloth, wood and stone in plain daylight


def mended(g: Glb) -> dict[str, str]:
    """Has no metal of what is all metal and all rough, for the recipes that take what somebody made; and what was found, in words."""
    materials, count = g.doc.setdefault("materials", []), 0
    bare = [p for m in g.doc.get("meshes", ()) for p in m["primitives"] if "material" not in p]
    if bare:
        materials.append({})
        for p in bare:
            p["material"] = len(materials) - 1
    for i, m in enumerate(materials):
        pbr = m.get("pbrMetallicRoughness", {})
        least = np.array([float(pbr.get("roughnessFactor", 1)), float(pbr.get("metallicFactor", 1))])
        if (least < ALL).any():
            continue
        if (use := pbr.get("metallicRoughnessTexture")) and not _white(g, i, use, ALL / least):
            continue
        m["pbrMetallicRoughness"] = {**{k: v for k, v in pbr.items() if k != "metallicRoughnessTexture"}, "metallicFactor": 0.0, "roughnessFactor": ROUGH}
        count += 1
    if not materials:
        del g.doc["materials"]
    return {"of": f"no metal: {count} material{'s' * (count > 1)} that said nothing but that all of it is one, and rough"} if count else {}


def _white(g: Glb, material: int, use: dict, least: np.ndarray) -> bool:
    """Whether a picture has at least so much of its green and its blue wherever the triangles of a material wear it: what lies between its
    pieces may be of any colour. One that is laid out by hand was meant."""
    texture = g.doc["textures"][use["index"]]
    source = texture.get("source", next((e["source"] for e in texture.get("extensions", {}).values() if "source" in e), None))
    worn = [p["attributes"].get(f"TEXCOORD_{use.get('texCoord', 0)}") for m in g.doc["meshes"] for p in m["primitives"] if p.get("material") == material]
    if source is None or not worn or None in worn or use.get("extensions"):
        return False
    pixels = opened(g.picture(source))
    high, wide = pixels.shape[:2]
    uv = np.concatenate([g.table(a) for a in worn]).astype(float) % 1
    at = pixels[np.minimum((uv[:, 1] * high).astype(int), high - 1), np.minimum((uv[:, 0] * wide).astype(int), wide - 1), 1:3]
    return bool((np.percentile(at, 1, 0) / 255 >= least).all())
