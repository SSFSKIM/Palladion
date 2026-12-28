"""The recipe ``thing``: a mesh as it came, mended, brought within its limits, stood up and fitted to what the author stated of
it, so that it takes its stand-in's place. What is clean and within the limits keeps its points and its pictures."""

from __future__ import annotations

from copy import deepcopy
from importlib.metadata import version
from typing import Any, Mapping

import numpy as np

from . import Job, NotMade, clean, likeness, matter, meshopt, stand, thin
from .bake import opened, written
from .glb import Glb, Unread, shown

_AXIS = {"x": 0, "y": 2, "z": 1}  # the engine's axes in glTF's
DEFAULTS: dict[str, Any] = {"turned": "0", "level": "none", "faced": False, "faces": True, "holes": "0.02", "shells": True,
                            "specks": "0.01", "thin": True, "layout": "new", "relief": True, "crease": "50"}
_CHOICES = {"level": ("none", "rest", "flat"), "layout": ("new", "own")}


def make(job: Job) -> dict:
    ask = asked(job.parameters)
    try:
        g = Glb.read(job.input("mesh"))
        named(g, job.form)
        found = pictured(g, job) | within(g, job.form["limits"], ask, drawable=True) | _glass(g) | placed(g, job.form, ask)
        g.compact(job.signs)
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    (job.out / "thing.glb").write_bytes(g.bytes())
    return {"main": "thing.glb", "files": [{"path": "thing.glb", "role": "model", "media_type": "model/gltf-binary"}],
            "tools": {**tools(), **found}}


# What follows works on a file that was read and changes it in place, for this recipe and for others. ``Unread`` and ``NotMade``
# say why one can't be; what comes back is what was found, in words, for the result's ``tools``.


def asked(parameters: Mapping[str, Any]) -> dict[str, Any]:
    """The parameters with those that were left out."""
    ask = {**DEFAULTS, **parameters}
    for name, may in _CHOICES.items():
        if ask[name] not in may:
            raise NotMade(f"{name} is {ask[name]!r}, and may be {', '.join(may)}")
    return ask


def tools() -> dict[str, str]:
    return {**{k: version(k) for k in ("numpy", "scipy", "pillow", "embreex", "xatlas")}, "meshoptimizer": meshopt.VERSION}


def pictured(g: Glb, job: Job, living: bool = False) -> dict[str, str]:
    """Lays the picture on the mesh that was made from it, where the job has one and the mesh is as a generator gives it. What it is of is settled
    first (``matter.mended``), since what a picture shows of a metal is the room."""
    if not any(r == "picture" for r, _ in job.inputs) or thin.meant(g, thin.pieces(g)):
        return {}
    unlit = [p.read_bytes() for p in job.all("unlit")]
    return matter.mended(g, living) | likeness.over(g, job.input("picture").read_bytes(), *unlit)


def _glass(g: Glb) -> dict[str, str]:
    """The engine draws a clear pane by opacity, not refraction. Keep the normal-incidence reflection of a dielectric,
    and any coverage the artist gave it. A map of transmission or a cutout needs more than a single opacity."""
    name = "KHR_materials_transmission"
    count = 0
    for m in g.doc.get("materials", ()):
        ext = m.get("extensions", {})
        if name not in ext:
            continue
        glass = ext.pop(name)
        if not ext:
            del m["extensions"]
        amount = glass.get("transmissionFactor", 0)
        if not amount:
            continue
        mode = m.get("alphaMode", "OPAQUE")
        if "transmissionTexture" in glass or mode == "MASK" or "KHR_materials_volume" in ext:
            raise NotMade(f"{m.get('name', 'a material')} has transmission that a single opacity can't show; export it with glass by opacity instead")
        pbr = m.setdefault("pbrMetallicRoughness", {})
        *rgb, alpha = pbr.get("baseColorFactor", (1, 1, 1, 1))
        if mode == "OPAQUE" and (use := pbr.get("baseColorTexture")):
            # Its alpha (also a baked vertex alpha) had no effect. Other materials may read the very same file with it.
            tex = g.doc["textures"][use["index"]]
            if (source := shown(tex)) is None:
                raise NotMade("the glass has a colour picture that cannot be read; export it as PNG")
            pixels = opened(g.picture(source))
            if pixels.shape[2] == 4:
                g.doc["images"].append({"bufferView": g.hold(written(pixels[..., :3])), "mimeType": "image/png"})
                g.doc["textures"].append({**{k: v for k, v in tex.items() if k != "extensions"}, "source": len(g.doc["images"]) - 1})
                use["index"] = len(g.doc["textures"]) - 1
        ior = ext.get("KHR_materials_ior", {}).get("ior", 1.5)
        reflection = ((ior - 1) / (ior + 1)) ** 2
        pbr["baseColorFactor"] = [*rgb, (alpha if mode == "BLEND" else 1) * (1 - amount * (1 - reflection))]
        m["alphaMode"] = "BLEND"
        count += 1
    for key in ("extensionsUsed", "extensionsRequired"):
        if name in g.doc.get(key, ()):
            g.doc[key].remove(name)
            if not g.doc[key]:
                del g.doc[key]
    return {"glass": f"{count} by opacity, without refraction"} if count else {}


def _tints(g: Glb, its: list[thin.Piece]) -> set[int | None]:
    """A colour common to all points multiplies the material (often just white). Where it varies, the baker
    multiplies the base picture instead: give all pieces of that material a single new layout, even below the limit."""
    bake = set()
    for p in its:
        q = p.drawn.primitive
        at = q["attributes"]
        if any(k.startswith("COLOR_") and k != "COLOR_0" for k in at):
            raise NotMade(f"{p.drawn.part} has several sets of vertex colours; export it with just one")
        if "COLOR_0" not in at:
            continue
        tint = g.table(at["COLOR_0"])
        if not (tint == tint[0]).all():
            bake.add(p.material)
            continue
        del at["COLOR_0"]
        if (tint[0] == 1).all():
            continue
        materials = g.doc.setdefault("materials", [])
        material = deepcopy(materials[p.material]) if p.material is not None else {}
        pbr = material.setdefault("pbrMetallicRoughness", {})
        rgba = np.ones(4)
        rgba[:tint.shape[1]] = tint[0]
        pbr["baseColorFactor"] = (rgba * pbr.get("baseColorFactor", (1, 1, 1, 1))).tolist()
        q["material"] = len(materials)
        materials.append(material)
    for m in bake:
        if why := thin.meant(g, [p for p in its if p.material == m], tint=True):
            raise NotMade(f"can't bake the vertex colours: {why}; export it with those colours in its base picture")
    return bake


def within(g: Glb, limits: Mapping[str, int], ask: Mapping[str, Any], living: bool = False, *, apart: frozenset[str] = frozenset(),
           drawable: bool = False) -> dict[str, str]:
    """Mends the mesh and brings it within ``limits`` (``triangles``, ``picture``); one that is somebody's work (``thin.meant``) isn't
    mended, and keeps its layout. ``living``: see ``matter.mended``."""
    its = thin.pieces(g)
    if why := ("it has parts that move on their own" if apart else thin.meant(g, its)):
        ask = {**ask, "layout": "own", "faces": False, "holes": "0", "shells": False, "specks": "0"}
    said = {} if why else matter.mended(g, living)
    names = list(dict.fromkeys(p.drawn.part for p in its))
    shift = np.cumsum([0, *(len(p.drawn.points) for p in its)])
    faces = np.concatenate([(p.drawn.faces[:, ::-1] if p.drawn.mirrored else p.drawn.faces) + s for p, s in zip(its, shift)])
    of = np.repeat(np.arange(len(its)), [len(p.drawn.faces) for p in its])
    materials = [{} if p.material is None else g.doc["materials"][p.material] for p in its]
    clear = np.array([m.get("alphaMode", "OPAQUE") != "OPAQUE" or "KHR_materials_transmission" in m.get("extensions", {}) for m in materials])
    acts = bool(g.doc.get("animations")) or any("targets" in p.drawn.primitive or "JOINTS_0" in p.drawn.primitive["attributes"] for p in its)
    m, found = clean.cleaned(np.concatenate([p.drawn.points for p in its]), faces, of, np.array([names.index(p.drawn.part) for p in its]),
                             clear=clear, acts=acts, faces_too=ask["faces"], holes=float(ask["holes"]), shells=ask["shells"],
                             specks=float(ask["specks"]))
    new = [m.faces[m.piece == i] - s for i, s in zip(range(len(its)), shift)]
    new = [f[:, ::-1] if p.drawn.mirrored else f for f, p in zip(new, its)]
    turned, patch = ([v[m.piece == i] for i in range(len(its))] for v in (m.turned, m.source < 0))
    if found:
        said["mended"] = ", ".join(f"{n} {what}" for what, n in found.items())
    if why:
        said["left"] = f"as it came, but for its size and its limits: {why}"

    count, most = sum(len(f) * p.times for f, p in zip(new, its)), limits["triangles"]
    many = count > most
    if many and not ask["thin"]:
        raise NotMade(f"{count} triangles, and the limit is {most}; it was asked not to be thinned")
    # A hole that is closed wears nothing yet, and a new layout gives it something. All that wears a material gets it, or none.
    holed = {p.material for p, c in zip(its, patch) if c.any()}
    bake = _tints(g, its) if drawable else set()
    own = [p.material not in bake and (ask["layout"] == "own" or not (many or p.material in holed)) for p in its]
    for i, p in enumerate(its):
        if own[i] and len(new[i]) and (len(new[i]) != len(p.drawn.faces) or turned[i].any() or patch[i].any()):
            its[i], new[i] = thin.mended(g, p, new[i], turned[i])
    got, strayed = thin.fewer(g, its, new, own, most, apart) if many else (new, 0.0)
    anew: dict[int | None, list[int]] = {}
    for i, p in enumerate(its):
        if not len(got[i]):  # left out below
            continue
        if not own[i]:
            anew.setdefault(p.material, []).append(i)
        elif many:
            thin.mended(g, p, got[i])
    for material, which in anew.items():
        thin.laid_anew(g, [(its[i], new[i], turned[i], patch[i], got[i]) for i in which], material, limits["picture"], strayed,
                       ask["relief"] and many, np.radians(float(ask["crease"])))
    if any(not len(f) for f in got):  # a primitive of nothing is no primitive
        gone = {id(p.drawn.primitive) for p, f in zip(its, got) if not len(f)}
        _without(g, gone)
    thin.pictures_within(g, limits["picture"])
    if many:
        said["thinned"] = f"{count} triangles to {sum(len(f) * p.times for f, p in zip(got, its))}, straying {strayed / _size(its) * 100:.2g} % of its size"
    return said


def _without(g: Glb, gone: set[int]) -> None:
    """Leaves primitives out, and a mesh that has no other with them; its node stays, since something may hang from it."""
    meshes, at = [], {}
    for i, mesh in enumerate(g.doc["meshes"]):
        if left := [q for q in mesh["primitives"] if id(q) not in gone]:
            at[i] = len(meshes)
            meshes.append({**mesh, "primitives": left})
    g.doc["meshes"] = meshes
    for node in g.doc["nodes"]:
        if "mesh" in node:
            if node["mesh"] in at:
                node["mesh"] = at[node["mesh"]]
            else:
                for k in ("mesh", "skin", "weights"):
                    node.pop(k, None)


def _size(its: list) -> float:
    points = np.concatenate([p.drawn.points[p.drawn.faces.ravel()] for p in its])
    return float(np.linalg.norm(np.ptp(points, axis=0))) or 1.0


def placed(g: Glb, form: Mapping[str, Any], ask: Mapping[str, Any]) -> dict[str, str]:
    """Stands the thing up, turns it to face us and fits it to its form, all by one node above it, which has the name of the whole.
    The author's sockets come beside it as empty nodes, where the stand-in has them (``standins.placed``)."""
    drawn = [d for d in g.drawn() if len(d.faces)]
    shift = np.cumsum([0, *(len(d.points) for d in drawn)])
    points, faces = np.concatenate([d.points for d in drawn]), np.concatenate([d.faces + s for d, s in zip(drawn, shift)])
    used, faces = np.unique(faces, return_inverse=True)
    points, faces = points[used], faces.reshape(-1, 3)
    said, turned = [], float(ask["turned"])
    back = {"none": lambda *_: np.eye(3), "rest": stand.at_rest, "feet": stand.on_feet, "flat": stand.thinnest}[ask["level"]](points, faces)
    if ask["level"] != "none":
        said.append(f"leaned by {np.degrees(np.arccos(np.clip(back[1, 1], -1, 1))):.1f} degrees")
    if ask["faced"]:
        by = stand.aside(points @ back.T, faces, turned)
        said.append(f"alike on no side, so taken as turned by {turned:g} degrees" if by is None else f"turned by {by:.1f} degrees" + (
            ", to the other side than was told" if by * turned < 0 and abs(turned) > stand.ASIDE else ""))
        turned = turned if by is None else by
    back = stand.about_up(-turned) @ back
    points = points @ back.T
    low, high = points.min(0), points.max(0)
    size = high - low
    exact = [k for k in ("xyz" if form["exact"] == "room" else form["exact"]) if size[_AXIS[k]] > 1e-9 * size.max()]
    if not exact:
        raise NotMade(f"the mesh is flat along {form['exact']}, so no scale gives it that size")
    scale = min(float(form["extent"]["xyz".index(k)]) / size[_AXIS[k]] for k in exact)
    origin, at, places, all_ = form["origin"], (low + high) / 2, sockets(form), whole(form)
    if origin != "middle":
        at[1] = high[1] if origin == "top" else low[1]
    if (part := origin.removeprefix("part:")) in places:
        at = at + places[part] / scale
    elif part != origin:
        at = _middle(g, part, [d.points[d.faces.ravel()] @ back.T for d in drawn if part in (d.part, all_)], back)
    if part != origin:  # they are told about the ground under it, and it moves
        ground = np.array([(low[0] + high[0]) / 2, low[1], (low[2] + high[2]) / 2])
        places = {k: p + (ground - at) * scale for k, p in places.items()}
    nodes = g.doc["nodes"]
    nodes.append({"name": all_ or "thing", "children": g.roots(), "scale": [scale] * 3, "rotation": _quaternion(back),
                  "translation": [float(v) for v in -at * scale]})
    first = len(nodes) - 1
    nodes += [{"name": k, "translation": [round(float(v), 6) + 0.0 for v in p]} for k, p in places.items()]
    g.doc["scenes"], g.doc["scene"] = [{"nodes": list(range(first, len(nodes)))}], 0
    return {"stood": ", ".join(said)} if said else {}


def _middle(g: Glb, part: str, its: list[np.ndarray], back: np.ndarray) -> np.ndarray:
    """The middle of a part, as its stand-in has it; of one that draws nothing by itself, where its node is."""
    if its:
        return (np.min([p.min(0) for p in its], 0) + np.max([p.max(0) for p in its], 0)) / 2
    return back @ {node.get("name"): m[:3, 3] for _, node, m in g.nodes()}[part]


def sockets(form: Mapping[str, Any]) -> dict[str, np.ndarray]:
    """The points that the author named, a part of no extent each, in glTF's axes."""
    at = {p["name"]: [float(v) for v in p["box"][0]] for p in form["parts"] if "box" in p and p["box"][0] == p["box"][1]}
    return {k: np.array([x, z, -y]) for k, (x, y, z) in at.items()}


def whole(form: Mapping[str, Any]) -> str | None:
    """The name of all of it: the one row that is neither a socket nor said to move by itself."""
    rows = [p["name"] for p in form["parts"] if p["name"] not in sockets(form) and not p.get("moves")]
    return rows[0] if len(rows) == 1 else None


def _quaternion(m: np.ndarray) -> list[float]:
    """glTF's (x, y, z, w) of a turn."""
    k = np.array([[m[0, 0] - m[1, 1] - m[2, 2], 0, 0, 0], [m[0, 1] + m[1, 0], m[1, 1] - m[0, 0] - m[2, 2], 0, 0],
                  [m[0, 2] + m[2, 0], m[1, 2] + m[2, 1], m[2, 2] - m[0, 0] - m[1, 1], 0],
                  [m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], m[0, 0] + m[1, 1] + m[2, 2]]])
    q = np.linalg.eigh(k)[1][:, -1]  # of the lower half
    return [float(v) for v in (q if q[3] >= 0 else -q)]


def named(g: Glb, form: Mapping[str, Any]) -> None:
    """The parts the author named must be the file's, but for the one name of the whole and the sockets, which ``placed`` gives."""
    there = list(dict.fromkeys(d.part for d in g.drawn() if len(d.faces)))
    if not there:
        raise Unread("draws nothing")
    known = {whole(form), *sockets(form), *(n.get("name") for _, n, _ in g.nodes())}
    if missing := [p["name"] for p in form["parts"] if p["name"] not in known]:
        raise NotMade(f"the mesh has no part named {', '.join(map(repr, missing))} (it has {', '.join(map(repr, there[:12]))})")
