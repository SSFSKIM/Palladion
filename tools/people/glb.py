"""A mesh from a binary glTF without bones, as `people.Mesh`: `static(path, height=)`, in metres, standing on the ground, facing -y."""
import io

import numpy as np
from PIL import Image
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

from palladion.figures.vrm import Glb
from people import Mesh


def static(path, height=None, bone="root", turn=0, log=print):
    f = Glb(path)
    P, F, UV, N, ims, more = [], [], [], 0, None, {}
    for node in f.json["nodes"]:
        if "mesh" not in node:
            continue
        M = np.eye(4)
        if "matrix" in node:
            M = np.array(node["matrix"], float).reshape(4, 4).T
        for p in f.json["meshes"][node["mesh"]]["primitives"]:
            v = np.asarray(f.array(p["attributes"]["POSITION"]), float) @ M[:3, :3].T * node.get("scale", (1, 1, 1)) + M[:3, 3] + node.get("translation", (0, 0, 0))
            t = np.asarray(f.array(p["indices"])).reshape(-1, 3).astype(int)
            uv = np.asarray(f.array(p["attributes"]["TEXCOORD_0"]), float) if "TEXCOORD_0" in p["attributes"] else np.zeros((len(v), 2))
            P.append(v), F.append(t + N), UV.append(uv)
            N += len(v)
            m = f.json["materials"][p["material"]] if "material" in p else {}
            t = m.get("pbrMetallicRoughness", {}).get("baseColorTexture")
            if t is not None and ims is None:
                image = f.json["images"][f.json["textures"][t["index"]].get("source", 0)]
                ims = np.asarray(Image.open(io.BytesIO(f.view(image["bufferView"]))).convert("RGB"))[::-1]
                t = m["pbrMetallicRoughness"].get("metallicRoughnessTexture")
                if t is not None:
                    image = f.json["images"][f.json["textures"][t["index"]].get("source", 0)]
                    more["gloss"] = np.asarray(Image.open(io.BytesIO(f.view(image["bufferView"]))).convert("RGB"))[::-1, :, 1]
                if "normalTexture" in m:
                    image = f.json["images"][f.json["textures"][m["normalTexture"]["index"]].get("source", 0)]
                    more["relief"] = np.asarray(Image.open(io.BytesIO(f.view(image["bufferView"]))).convert("RGB"))[::-1]
    P, F, UV = map(np.concatenate, (P, F, UV))
    P = np.stack([P[:, 0], -P[:, 2], P[:, 1]], 1)  # y up, facing z, to ours
    if turn:
        a = np.radians(turn)
        P = P @ np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]]).T
    if height:
        P *= height / np.ptp(P[:, 2])
    P -= ((P[:, 0].max() + P[:, 0].min()) / 2, (P[:, 1].max() + P[:, 1].min()) / 2, P[:, 2].min())
    # Points that only the picture tears apart are one point.
    key = np.round(P / max(np.ptp(P[:, 2]), 1e-9) * 2e5).astype(np.int64)
    _, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
    T = back.reshape(-1)[F]
    ok = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])
    ok &= ~loose(P[first], T, log)
    uv = np.stack([UV[F][..., 0], 1 - UV[F][..., 1]], -1)[ok]
    return Mesh(P[first], np.c_[T[ok], T[ok][:, 2]], np.concatenate([uv, uv[:, 2:]], 1), {bone: np.ones(len(first))}, {}, dict(rough=.6, picture="color"), {"color": ims} | more, divide=0)


def loose(P, T, log=print, reach=.012):
    """Which triangles belong to a piece that floats beside the thing: a generator makes such out of nothing."""
    k, of = connected_components(coo_matrix((np.ones(2 * len(T)), (np.r_[T[:, 0], T[:, 1]], np.r_[T[:, 1], T[:, 2]])), (len(P),) * 2), directed=False)
    much = np.bincount(of[T[:, 0]], minlength=k)
    on, left = of == much.argmax(), [i for i in np.nonzero(much)[0] if i != much.argmax()]
    while left:  # what touches what is kept is kept
        d = cKDTree(P[on]).query(P)[0]
        near = [i for i in left if d[of == i].min() < reach * np.ptp(P[:, 2])]
        if not near:
            break
        on |= np.isin(of, near)
        left = [i for i in left if i not in near]
    if left:
        log(f"{len(left)} loose pieces dropped, of {much[left].tolist()} faces")
    return ~on[T[:, 0]]
