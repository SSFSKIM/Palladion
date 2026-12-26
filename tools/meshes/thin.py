"""A stood mesh with fewer triangles and its own pictures: the same step for every route.   python3 thin.py st/a.glb glb/a.glb [--to 200000]

It keeps the places in the pictures (points at the borders of their pieces stay), so a mesh whose pictures lie in thousands of small pieces can't be
thinned far; `reached` says how far it went, `off` how far the surface moved at most, in thousandths of the thing's size. Loose crumbs (pieces with
less than a thousandth of the surface) go first."""
import argparse
import ctypes
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, next(str(p) for p in (Path(__file__).resolve().parent / "gen", Path(__file__).resolve().parent.parent / "people/generate") if p.exists()))
import glb  # noqa: E402
from stood import pieces  # noqa: E402

a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
a.add_argument("file", type=Path), a.add_argument("out", type=Path), a.add_argument("--to", type=int, default=200_000)
a = a.parse_args()
import meshoptimizer._loader as mo  # noqa: E402

g = glb.Glb(a.file)
P, F, N, uv = g.mesh()
had = len(F)
key = np.round(np.concatenate([P * 2e5, uv * 65536, N * 8], 1)).astype(np.int64)
_, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
F = back.reshape(-1)[F].astype(np.int64)
P, N, uv = P[first], N[first], uv[first]
_, w, one = np.unique(np.round(P * 2e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
one = one.reshape(-1)
of = pieces(one[F], len(w))
area = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)
_, of = np.unique(of, return_inverse=True)
much = np.bincount(of, area)
keep = much[of] > .001 * much.sum()
dropped, F = int((much <= .001 * much.sum()).sum()), F[keep]
F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])]
off = 0.0
if len(F) > a.to:
    big = float(np.ptp(P, 0).max())
    X = np.ascontiguousarray((P / big).astype(np.float32))
    A = np.ascontiguousarray(np.concatenate([N * .5, uv * .5], 1).astype(np.float32))
    I = np.ascontiguousarray(F.astype(np.uint32).ravel())
    out, q, err = np.zeros(len(I), np.uint32), np.ones(A.shape[1], np.float32), np.zeros(1, np.float32)
    f, to, z = mo.lib.meshopt_simplifyWithAttributes, lambda x: x.ctypes.data_as(ctypes.c_void_p), ctypes.c_size_t
    f.argtypes, f.restype = [ctypes.c_void_p] * 2 + [z, ctypes.c_void_p, z, z, ctypes.c_void_p, z, ctypes.c_void_p, z, ctypes.c_void_p, z, ctypes.c_float, ctypes.c_uint, ctypes.c_void_p], z
    n = f(to(out), to(I), len(I), to(X), len(X), X.strides[0], to(A), A.strides[0], to(q), len(q), None, 3 * a.to, 1.0, 0, to(err))
    F, off = out[:n].reshape(-1, 3).astype(np.int64), float(err[0])
used, F = np.unique(F, return_inverse=True)
F, P, N, uv = F.reshape(-1, 3), P[used], N[used], uv[used]
w, m = glb.Writer(), g.json["materials"][0]
at = {"POSITION": w.array(P.astype(np.float32), "VEC3", bounds=True, target=34962), "NORMAL": w.array(N.astype(np.float32), "VEC3", target=34962), "TEXCOORD_0": w.array(uv.astype(np.float32), "VEC2", target=34962)}
prim = {"attributes": at, "indices": w.array(F.astype(np.uint32).ravel(), "SCALAR", target=34963), "material": 0}
w.json |= {"images": [{"mimeType": i["mimeType"], "bufferView": w.view(g.view(i["bufferView"]))} for i in g.json["images"]], "textures": g.json["textures"], "samplers": [{}], "materials": [m]}
w.json |= {"meshes": [{"name": "thing", "primitives": [prim]}], "nodes": [{"name": "thing", "mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0}
a.out.parent.mkdir(parents=True, exist_ok=True)
w.write(a.out)
said = json.loads(a.file.with_suffix(".json").read_text()) if a.file.with_suffix(".json").exists() else {}
said["thinned"] = dict(had=had, asked=a.to, reached=len(F), off=round(1000 * off, 2), crumbs_dropped=dropped)
a.file.with_suffix(".json").write_text(json.dumps(said))
print(a.file.stem, said["thinned"], flush=True)
