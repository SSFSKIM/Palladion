"""What a surface is said to be of, where that says nothing. A generator that knows no more than colours calls all of it a metal, and as
rough as can be, in a white picture or by leaving it out, which glTF reads the same way: wool of dull metal is what that would be. Others
give a whole bird a metal of a half, or of nine tenths with the gloss of its feathers: near, that is wet lacquer."""

from __future__ import annotations

import numpy as np

from .bake import opened
from .glb import Drawn, Glb, shown

ALL = 0.97  # so much of both, everywhere, is no metal that there is
ROUGH = 0.8  # skin, cloth, wood and stone in plain daylight
HALF = 0.15, 0.8  # a surface is a metal or it isn't: between these, and everywhere about the same, nobody has decided
SAME = 0.2  # how far apart the middle half of the values may lie for that
LEVEL = 0.05  # a picture that varies by less is one number
POLISHED = 0.5  # what lives and is said to be all metal, and rougher than this, is none: a suit of armour shines
PART = 0.002  # so much of a surface is a part of its own, a buckle on a bag, and no noise
PLACES = 1 << 18  # of a surface, at which its picture is read


def mended(g: Glb, living: bool = False) -> dict[str, str]:
    """Takes the metal out of what can't be one, as long as no part of it is another matter than the rest; and what was found, in words.
    For a plain mesh (``thin.meant``). ``living``: a creature or a person, of which nobody said what it is made of."""
    materials, count, half = g.doc.setdefault("materials", []), 0, 0
    bare = [p for m in g.doc.get("meshes", ()) for p in m["primitives"] if "material" not in p]
    if bare:
        materials.append({})
        for p in bare:
            p["material"] = len(materials) - 1
    drawn = list(g.drawn())
    for i, m in enumerate(materials):
        pbr = m.get("pbrMetallicRoughness", {})
        least = np.array([float(pbr.get("roughnessFactor", 1)), float(pbr.get("metallicFactor", 1))])
        at = _worn(g, drawn, i, use) * least if (use := pbr.get("metallicRoughnessTexture")) else least[None]
        if not len(at):
            continue
        rough, (low, metal, high) = np.median(at[:, 0]), np.percentile(at[:, 1], (25, 50, 75))
        whole = max(HALF[1], metal + SAME)
        decided = (over := (at[:, 1] > whole).mean()) >= PART and over > (at[:, 1] > (metal + whole) / 2).mean() / 2  # some of what is half a metal is a whole one, and not the far end of its noise
        polished = ((at[:, 1] >= HALF[1]) & (at[:, 0] < min(POLISHED, rough - SAME / 2))).mean() >= PART  # some of what is dull shines
        if (np.percentile(at, 1, 0) >= ALL).all() and not polished:
            m["pbrMetallicRoughness"] = {**{k: v for k, v in pbr.items() if k != "metallicRoughnessTexture"}, "metallicFactor": 0.0, "roughnessFactor": ROUGH}
            count += 1
        elif use:  # one number for all of it is a statement, a picture of one value isn't
            if high - low < SAME and (HALF[0] < metal < HALF[1] and not decided or living and metal >= HALF[1] and rough > POLISHED and not polished):
                pbr, at = {**pbr, "metallicFactor": 0.0}, at * (1, 0)
                half += 1
            # A picture as large as the others for two numbers, unless it says more, as where light hardly comes to.
            ends = np.percentile(at, (100 * PART / 2, 1, 99, 100 - 100 * PART / 2), 0)
            if (ends[2] - ends[1] < LEVEL).all() and (ends[3] - ends[0] < SAME).all() and m.get("occlusionTexture", {}).get("index") != use["index"]:
                pbr = {k: v for k, v in pbr.items() if k != "metallicRoughnessTexture"}
                pbr |= {k: round(float(v), 3) for k, v in zip(("roughnessFactor", "metallicFactor"), np.median(at, 0))}
            m["pbrMetallicRoughness"] = pbr
    if not materials:
        del g.doc["materials"]
    said = [f"{n} material{'s' * (n > 1)} that {what}" for n, what in (
        (count, "said nothing but that all of it is one, and rough"), (half, "called all of it one, or half of one, alike everywhere")) if n]
    return {"of": "no metal: " + "; ".join(said)} if said else {}


def _worn(g: Glb, drawn: list[Drawn], material: int, use: dict) -> np.ndarray:
    """How rough and how much of a metal a picture says it is, at places strewn evenly over the triangles that wear a material: what lies
    between its pieces may be of any colour, and what lies within a large triangle is seen as well as its corners. No rows where none do."""
    worn = [(d, d.primitive["attributes"].get(f"TEXCOORD_{use.get('texCoord', 0)}")) for d in drawn if d.primitive.get("material") == material and len(d.faces)]
    if not worn or None in (at for _, at in worn):
        return np.zeros((0, 2))
    pixels = opened(g.picture(shown(g.doc["textures"][use["index"]])))
    high, wide = pixels.shape[:2]
    a, b, c = np.concatenate([d.points[d.faces] for d, _ in worn]).transpose(1, 0, 2)
    uv = np.concatenate([g.table(at)[d.faces] for d, at in worn]).astype(float)
    ends = np.cumsum(np.linalg.norm(np.cross(b - a, c - a), axis=1))
    if ends[-1] > 0:
        n = np.arange(PLACES)
        t = np.minimum(np.searchsorted(ends, (n + 0.5) / PLACES * ends[-1]), len(ends) - 1)
        second, third = n * 0.7548776662466927 % 1, n * 0.5698402909980532 % 1  # as even as can be, however many fall into one triangle
        over = second + third > 1
        second, third = (np.where(over, 1 - v, v)[:, None] for v in (second, third))
        uv = uv[t, 0] * (1 - second - third) + uv[t, 1] * second + uv[t, 2] * third
    uv = uv.reshape(-1, 2) % 1
    return pixels[(uv[:, 1] * high).astype(int).clip(0, high - 1), (uv[:, 0] * wide).astype(int).clip(0, wide - 1), 1:3] / 255
