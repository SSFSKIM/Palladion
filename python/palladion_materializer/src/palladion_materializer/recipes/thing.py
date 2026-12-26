"""The recipe ``thing``: a mesh as it came, mended, brought within its limits, stood up and fitted to what the author stated of
it, so that it takes its stand-in's place. What is clean and within the limits keeps its points and its pictures."""

from __future__ import annotations

from importlib.metadata import version
from typing import Any, Mapping

import numpy as np

from . import Job, NotMade, clean, matter, meshopt, stand, thin
from .glb import Glb, Unread

_AXIS = {"x": 0, "y": 2, "z": 1}  # the engine's axes in glTF's
DEFAULTS: dict[str, Any] = {"turned": "0", "level": "none", "faced": False, "faces": True, "holes": "0.02", "shells": True,
                            "specks": "0.01", "thin": True, "layout": "new", "relief": True, "crease": "50"}
_CHOICES = {"level": ("none", "rest", "flat"), "layout": ("new", "own")}


def make(job: Job) -> dict:
    ask = asked(job.parameters)
    try:
        g = Glb.read(job.input("mesh"))
        named(g, job.form)
        found = matter.mended(g) | within(g, job.form["limits"], ask) | placed(g, job.form, ask)
        g.compact()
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


def within(g: Glb, limits: Mapping[str, int], ask: Mapping[str, Any]) -> dict[str, str]:
    """Mends the mesh and brings it within ``limits`` (``triangles``, ``picture``)."""
    its = thin.pieces(g)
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
    said = {"mended": ", ".join(f"{n} {what}" for what, n in found.items())} if found else {}

    count, most = sum(len(f) * p.times for f, p in zip(new, its)), limits["triangles"]
    many = count > most
    if many and not ask["thin"]:
        raise NotMade(f"{count} triangles, and the limit is {most}; it was asked not to be thinned")
    # A hole that is closed wears nothing yet, and a new layout gives it something.
    own = [ask["layout"] == "own" or not (many or c.any()) or thin.repeats(g, p, p.drawn.faces) for p, c in zip(its, patch)]
    got, strayed = thin.fewer(g, its, new, own, most) if many else (new, 0.0)
    anew: dict[int | None, list[int]] = {}
    for i, p in enumerate(its):
        if not len(got[i]):  # left out below
            continue
        if not own[i]:
            anew.setdefault(p.material, []).append(i)
        elif many or len(new[i]) != len(p.drawn.faces) or turned[i].any() or patch[i].any():
            thin.mended(g, p, got[i], turned[i] if not many else np.zeros(len(got[i]), bool))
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
    """Stands the thing up, turns it to face us and fits it to its form, all by one node above it."""
    drawn = [(d.points, d.faces) for d in g.drawn() if len(d.faces)]
    shift = np.cumsum([0, *(len(p) for p, _ in drawn)])
    points, faces = np.concatenate([p for p, _ in drawn]), np.concatenate([f + s for (_, f), s in zip(drawn, shift)])
    used, faces = np.unique(faces, return_inverse=True)
    points, faces = points[used], faces.reshape(-1, 3)
    said, turned = [], float(ask["turned"])
    back = {"none": lambda *_: np.eye(3), "rest": stand.at_rest, "flat": stand.thinnest}[ask["level"]](points, faces)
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
    at = (low + high) / 2
    if form["origin"] == "ground":
        at[1] = low[1]
    elif form["origin"] == "top":
        at[1] = high[1]
    elif form["origin"].startswith("part:"):
        at = back @ {node.get("name"): m[:3, 3] for _, node, m in g.nodes()}[form["origin"][5:]]
    nodes = g.doc["nodes"]
    nodes.append({"name": "thing", "children": g.roots(), "scale": [scale] * 3, "rotation": _quaternion(back),
                  "translation": [float(v) for v in -at * scale]})
    g.doc["scenes"], g.doc["scene"] = [{"nodes": [len(nodes) - 1]}], 0
    return {"stood": ", ".join(said)} if said else {}


def _quaternion(m: np.ndarray) -> list[float]:
    """glTF's (x, y, z, w) of a turn."""
    k = np.array([[m[0, 0] - m[1, 1] - m[2, 2], 0, 0, 0], [m[0, 1] + m[1, 0], m[1, 1] - m[0, 0] - m[2, 2], 0, 0],
                  [m[0, 2] + m[2, 0], m[1, 2] + m[2, 1], m[2, 2] - m[0, 0] - m[1, 1], 0],
                  [m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], m[0, 0] + m[1, 1] + m[2, 2]]])
    q = np.linalg.eigh(k)[1][:, -1]  # of the lower half
    return [float(v) for v in (q if q[3] >= 0 else -q)]


def named(g: Glb, form: Mapping[str, Any]) -> None:
    """The parts the author named are the mesh's: one that is all of it takes the one name; others must be in the file."""
    there = list(dict.fromkeys(d.part for d in g.drawn() if len(d.faces)))
    if not there:
        raise Unread("draws nothing")
    wanted = [p["name"] for p in form["parts"]]
    names = {n.get("name") for _, n, _ in g.nodes()}
    if len(wanted) == 1 and wanted[0] not in names and len(there) == 1:
        for i, node, _ in g.nodes():
            if (node.get("name") or f"node {i}") == there[0]:
                node["name"] = wanted[0]
        return
    if missing := [w for w in wanted if w not in names]:
        raise NotMade(f"the mesh has no part named {', '.join(map(repr, missing))} (it has {', '.join(map(repr, there[:12]))})")
