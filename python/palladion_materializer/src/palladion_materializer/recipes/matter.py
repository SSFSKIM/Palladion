"""What a surface is said to be of, where that says nothing. A generator that knows no more than colours calls all of it a metal, and as
rough as can be, in a white picture or by leaving it out, which glTF reads the same way: wool of dull metal is what that would be. Others
give a whole bird a metal of a half, or of nine tenths with the gloss of its feathers: near, that is wet lacquer."""

from __future__ import annotations

import numpy as np

from .bake import opened
from .glb import Glb, shown

ALL = 0.97  # so much of both, everywhere, is no metal that there is
ROUGH = 0.8  # skin, cloth, wood and stone in plain daylight
HALF = 0.15, 0.8  # a surface is a metal or it isn't: between these, and everywhere about the same, nobody has decided
SAME = 0.2  # how far apart the middle half of the values may lie for that
LEVEL = 0.05  # a picture that varies by less is one number
POLISHED = 0.5  # what lives and is said to be all metal, and rougher than this, is none: a suit of armour shines


def mended(g: Glb, living: bool = False) -> dict[str, str]:
    """Takes the metal out of what can't be one; and what was found, in words. For a plain mesh (``thin.meant``). ``living``: a creature or
    a person, of which nobody said what it is made of."""
    materials, count, half = g.doc.setdefault("materials", []), 0, 0
    bare = [p for m in g.doc.get("meshes", ()) for p in m["primitives"] if "material" not in p]
    if bare:
        materials.append({})
        for p in bare:
            p["material"] = len(materials) - 1
    for i, m in enumerate(materials):
        pbr = m.get("pbrMetallicRoughness", {})
        least = np.array([float(pbr.get("roughnessFactor", 1)), float(pbr.get("metallicFactor", 1))])
        at = _worn(g, i, use) * least if (use := pbr.get("metallicRoughnessTexture")) else least[None]
        if not len(at):
            continue
        if (np.percentile(at, 1, 0) >= ALL).all():
            m["pbrMetallicRoughness"] = {**{k: v for k, v in pbr.items() if k != "metallicRoughnessTexture"}, "metallicFactor": 0.0, "roughnessFactor": ROUGH}
            count += 1
        elif use:  # one number for all of it is a statement, a picture of one value isn't
            rough, (low, metal, high) = np.median(at[:, 0]), np.percentile(at[:, 1], (25, 50, 75))
            if high - low < SAME and (HALF[0] < metal < HALF[1] or living and metal >= HALF[1] and rough > POLISHED):
                pbr, at = {**pbr, "metallicFactor": 0.0}, at * (1, 0)
                half += 1
            # A picture as large as the others for two numbers, unless it says more, as where light hardly comes to.
            if (np.ptp(np.percentile(at, (1, 99), 0), axis=0) < LEVEL).all() and m.get("occlusionTexture", {}).get("index") != use["index"]:
                pbr = {k: v for k, v in pbr.items() if k != "metallicRoughnessTexture"}
                pbr |= {k: round(float(v), 3) for k, v in zip(("roughnessFactor", "metallicFactor"), np.median(at, 0))}
            m["pbrMetallicRoughness"] = pbr
    if not materials:
        del g.doc["materials"]
    said = [f"{n} material{'s' * (n > 1)} that {what}" for n, what in (
        (count, "said nothing but that all of it is one, and rough"), (half, "called all of it one, or half of one, alike everywhere")) if n]
    return {"of": "no metal: " + "; ".join(said)} if said else {}


def _worn(g: Glb, material: int, use: dict) -> np.ndarray:
    """How rough and how much of a metal a picture says it is, wherever the triangles of a material wear it: what lies between its pieces may
    be of any colour. No rows where they don't."""
    worn = [p["attributes"].get(f"TEXCOORD_{use.get('texCoord', 0)}") for m in g.doc["meshes"] for p in m["primitives"] if p.get("material") == material]
    if not worn or None in worn:
        return np.zeros((0, 2))
    pixels = opened(g.picture(shown(g.doc["textures"][use["index"]])))
    high, wide = pixels.shape[:2]
    uv = np.concatenate([g.table(a) for a in worn]).astype(float) % 1
    return pixels[np.minimum((uv[:, 1] * high).astype(int), high - 1), np.minimum((uv[:, 0] * wide).astype(int), wide - 1), 1:3] / 255
