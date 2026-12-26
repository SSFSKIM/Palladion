"""The recipe ``thing``: a mesh fitted to what the author stated of it, so that it takes its stand-in's place."""

from __future__ import annotations

import numpy as np

from . import Job, NotMade
from .glb import Glb, Unread

_AXIS = {"x": 0, "y": 2, "z": 1}  # the engine's axes in glTF's


def make(job: Job) -> dict:
    form = job.form
    try:
        g = Glb.read(job.input("mesh"))
        turn = np.radians(float(job.parameters.get("turned", "0")))
        c, s = np.cos(-turn), np.sin(-turn)
        back = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
        points = [(d.part, d.points[d.faces.ravel()] @ back.T) for d in g.drawn() if len(d.faces)]
        if not points:
            raise Unread("draws nothing")
        _named(g, form, list(dict.fromkeys(n for n, _ in points)))
        low, high = np.min([p.min(0) for _, p in points], 0), np.max([p.max(0) for _, p in points], 0)
        axis = _AXIS[form["exact"]]
        if not high[axis] > low[axis]:
            raise NotMade(f"the mesh is flat along {form['exact']}, so no scale gives it that size")
        scale = float(form["extent"]["xyz".index(form["exact"])]) / (high[axis] - low[axis])
        at = (low + high) / 2
        if form["origin"] == "ground":
            at[1] = low[1]
        elif form["origin"] == "top":
            at[1] = high[1]
        elif form["origin"].startswith("part:"):
            place = {node.get("name"): m[:3, 3] for _, node, m in g.nodes()}
            at = back @ place[form["origin"][5:]]
    except Unread as e:
        raise NotMade(f"the mesh {e}") from None
    nodes = g.doc["nodes"]
    nodes.append({"name": "thing", "children": g.roots(), "scale": [scale] * 3,
                  "rotation": [0.0, float(np.sin(-turn / 2)), 0.0, float(np.cos(-turn / 2))],
                  "translation": [float(v) for v in -at * scale]})
    g.doc["scenes"], g.doc["scene"] = [{"nodes": [len(nodes) - 1]}], 0
    (job.out / "thing.glb").write_bytes(g.bytes())
    return {"main": "thing.glb", "files": [{"path": "thing.glb", "role": "model", "media_type": "model/gltf-binary"}],
            "tools": {"numpy": np.__version__}}


def _named(g: Glb, form: dict, there: list[str]) -> None:
    """The parts the author named are the mesh's: one that is all of it takes the one name; others must be in the file."""
    wanted = [p["name"] for p in form["parts"]]
    names = {n.get("name") for _, n, _ in g.nodes()}
    if len(wanted) == 1 and wanted[0] not in names and len(there) == 1:
        for i, node, _ in g.nodes():
            if (node.get("name") or f"node {i}") == there[0]:
                node["name"] = wanted[0]
        return
    if missing := [w for w in wanted if w not in names]:
        raise NotMade(f"the mesh has no part named {', '.join(map(repr, missing))} (it has {', '.join(map(repr, there[:12]))})")
