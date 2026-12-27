"""A mesh as a service wants it: turned about the upright axis, without its pictures if `--bare`.   python3 bare.py glb/a.glb out.glb [--turn 90] [--bare]"""
import argparse
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, next(str(p) for p in (Path(__file__).resolve().parent / "gen", Path(__file__).resolve().parent.parent / "people/generate") if p.exists()))
import glb  # noqa: E402

a = argparse.ArgumentParser(description=__doc__)
a.add_argument("file", type=Path), a.add_argument("out", type=Path), a.add_argument("--turn", type=float, default=0), a.add_argument("--bare", action="store_true")
a = a.parse_args()
g = glb.Glb(a.file)
P, F, N, uv = g.mesh()
N = glb.normals_of(P, F) if N is None else N
t = np.radians(a.turn)
R = np.array([[np.cos(t), 0, np.sin(t)], [0, 1, 0], [-np.sin(t), 0, np.cos(t)]])
P, N, w = P @ R.T, N @ R.T, glb.Writer()
at = {"POSITION": w.array(P.astype(np.float32), "VEC3", bounds=True, target=34962), "NORMAL": w.array(N.astype(np.float32), "VEC3", target=34962), "TEXCOORD_0": w.array(uv.astype(np.float32), "VEC2", target=34962)}
prim = {"attributes": at, "indices": w.array(F.astype(np.uint32).ravel(), "SCALAR", target=34963), "material": 0}
if a.bare:
    w.json |= {"materials": [{"name": "thing", "pbrMetallicRoughness": {"baseColorFactor": [.8, .8, .8, 1], "metallicFactor": 0, "roughnessFactor": .8}}]}
else:
    w.json |= {"images": [{"mimeType": i["mimeType"], "bufferView": w.view(g.view(i["bufferView"]))} for i in g.json["images"]], "textures": g.json["textures"], "samplers": [{}], "materials": g.json["materials"]}
w.json |= {"meshes": [{"name": "thing", "primitives": [prim]}], "nodes": [{"name": "thing", "mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0}
w.write(a.out)
print(a.out, len(F), a.out.stat().st_size)
