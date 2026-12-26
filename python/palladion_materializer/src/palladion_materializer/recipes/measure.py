"""What a solid is, measured on arrival: ``media`` of a mesh, a skeleton, a texture and a made thing.

Nothing paid for is refused here: what can't be read stays null, and ``unread`` says why. Sizes are metres of the
file in the engine's axes."""

from __future__ import annotations

import tempfile
from decimal import Decimal
from pathlib import Path

import numpy as np

from .glb import Glb, Unread, picture_size, summary

_PICTURES = (("colour", ("pbrMetallicRoughness", "baseColorTexture"), "srgb"),
             ("metal and roughness", ("pbrMetallicRoughness", "metallicRoughnessTexture"), "linear"),
             ("normal", ("normalTexture",), "linear"), ("occlusion", ("occlusionTexture",), "linear"),
             ("emission", ("emissiveTexture",), "srgb"))


def length(value: float) -> str:
    """Metres to a hundredth of a millimetre, as a decimal string."""
    text = format(Decimal(str(round(float(value), 5))), "f")
    return (text.rstrip("0").rstrip(".") if "." in text else text) or "0"


def closed(points: np.ndarray, faces: np.ndarray) -> bool:
    """Whether the triangles bound a solid: every edge has as many triangles on one side as on the other, turning the same way
    (two solids may meet along one), and there is room inside. Points at one place are one, since a file splits them where its
    texture coordinates part."""
    if not len(faces):
        return False
    size = max(float(np.ptp(points[faces.ravel()], axis=0).max()), 1e-12)
    fine = size * 1e-7
    _, one = np.unique(np.round(points / fine).astype(np.int64), axis=0, return_inverse=True)
    f = one.reshape(-1)[faces]
    f = f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 2] != f[:, 0])]
    if not len(f):
        return False
    a, b = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]).T
    n = int(f.max()) + 1
    if not np.array_equal(np.sort(a * n + b), np.sort(b * n + a)):
        return False
    p = (points - points[faces[0, 0]])[faces]
    return bool(abs(np.einsum("ij,ij->i", p[:, 0], np.cross(p[:, 1], p[:, 2])).sum()) > 6e-9 * size ** 3)


def _crosses(points: np.ndarray, faces: np.ndarray) -> tuple[bool | None, str | None]:
    """Whether it goes through itself; None and why, where that can't be told. It is a measure, and refuses nothing."""
    from .crossing import crossings  # what it needs is heavy, and only a measuring process loads it

    try:
        return bool(len(crossings(points, faces))), None
    except Exception as e:  # noqa: BLE001 - whatever the ray library says of a mesh from outside
        return None, f"can't tell whether it crosses itself: {type(e).__name__}: {e}"


def measure(path: str | Path, container: str = "glb") -> dict:
    empty = {"container": container, "gives": "solid", "extent": None, "triangles": None, "parts": [], "pictures": [],
             "joints": None, "shapes": [], "unread": None}
    media = {**empty, "parts": []}
    try:
        g = Glb.read(path)
        media.update(summary(g.doc))
        drawn = list(g.drawn())
        low, high = g.box(drawn)
        x, up, away = high - low
        media["extent"] = [length(x), length(away), length(up)]
        media["triangles"] = int(sum(len(d.faces) for d in drawn))
        names = dict.fromkeys(d.part for d in drawn)
        for name in names:
            its = [d for d in drawn if d.part == name]
            shift = np.cumsum([0, *(len(d.points) for d in its)])
            points, faces = np.concatenate([d.points for d in its]), np.concatenate([d.faces + s for d, s in zip(its, shift)])
            crosses, why = _crosses(points, faces)
            media["unread"] = media["unread"] or why
            media["parts"].append({"name": name, "triangles": len(faces), "closed": closed(points, faces), "crosses_itself": crosses})
        media["pictures"] = _pictures(g, drawn)
    except Unread as e:
        return {**empty, "unread": str(e)}  # nothing half measured
    except (KeyError, IndexError, TypeError, ValueError, AttributeError, ArithmeticError) as e:
        return {**empty, "unread": f"is broken: {type(e).__name__}: {e}"}
    return media


def measure_bytes(files: dict[str, bytes], main: str) -> dict:
    """``measure`` of files that are at hand by their paths."""
    with tempfile.TemporaryDirectory(prefix="measured-") as folder:
        for path, raw in files.items():
            (at := Path(folder) / path).parent.mkdir(parents=True, exist_ok=True)
            at.write_bytes(raw)
        return measure(Path(folder) / main, "files" if len(files) > 1 else "glb")


def _pictures(g: Glb, drawn) -> list[dict]:
    """Each picture that a material wears, once, and how many of its points lie on a metre of surface: how near a camera
    may come before they show."""
    worn: dict[tuple[int, str], list] = {}
    for d in drawn:
        if "material" not in d.primitive:
            continue
        m = g.doc["materials"][d.primitive["material"]]
        for name, way, space in _PICTURES:
            at = m
            for step in way:
                at = (at or {}).get(step)
            if at is not None:
                texture = g.doc["textures"][at["index"]]
                source = texture.get("source", next(iter((e["source"] for e in texture.get("extensions", {}).values() if "source" in e)), None))
                if source is not None:
                    worn.setdefault((source, name), [space, []])[1].append((d, at.get("texCoord", 0)))
    out = []
    for (image, name), (space, where) in worn.items():
        w, h = picture_size(g.picture(image))
        flat = solid = 0.0
        for d, uv_set in where:
            at = d.primitive["attributes"].get(f"TEXCOORD_{uv_set}")
            if at is None:
                continue
            uv, p = g.table(at)[d.faces].astype(float), d.points[d.faces]
            u, v = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
            flat += float(np.abs(u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]).sum()) / 2 * w * h
            solid += float(np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1).sum()) / 2
        out.append({"name": name, "width": w, "height": h, "colour_space": space,
                    "per_metre": round((flat / solid) ** 0.5) if solid > 0 else None})
    return out
