"""A generated mesh as points, triangles and normals in our space: z up, its front towards -y, 1 high, standing on 0."""
import json
import struct
from pathlib import Path

import numpy as np


KIND, WIDE = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}, {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def read(path):
    data = Path(path).read_bytes()
    size = struct.unpack("<I", data[12:16])[0]
    g, body = json.loads(data[20 : 20 + size]), data[28 + size :]

    def array(i):
        a = g["accessors"][i]
        v = g["bufferViews"][a["bufferView"]]
        out = np.frombuffer(body, KIND[a["componentType"]], a["count"] * WIDE[a["type"]], v.get("byteOffset", 0) + a.get("byteOffset", 0))
        return out.reshape(-1, WIDE[a["type"]])

    p = g["meshes"][0]["primitives"][0]
    return array(p["attributes"]["POSITION"]).astype(float), array(p["indices"]).reshape(-1, 3).astype(int), g, body


def normals_of(P, F):
    n = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    n = np.stack([np.bincount(F.ravel(), np.repeat(n[:, c], 3), len(P)) for c in range(3)], 1)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-20)


def smoothed(P, F, times, out=.53):
    """Taubin's smoothing: the small relief goes, the size stays. `out` nearer .5 goes on to larger relief, and many times need it: what
    stays is stretched a little each time."""
    e = np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]])
    e = np.unique(np.sort(np.r_[e], 1), axis=0)
    n = np.bincount(e.ravel(), minlength=len(P)).clip(1)[:, None]
    for k in range(2 * times):
        s = np.stack([np.bincount(e[:, 0], P[e[:, 1], c], len(P)) + np.bincount(e[:, 1], P[e[:, 0], c], len(P)) for c in range(3)], 1) / n
        P = P + (.5 if k % 2 == 0 else -out) * (s - P)
    return P


def thing(path, smooth=0):
    P, F, _, _ = read(path)
    P = np.stack([P[:, 0], -P[:, 2], P[:, 1]], 1)
    P = (P - [(P[:, 0].max() + P[:, 0].min()) / 2, (P[:, 1].max() + P[:, 1].min()) / 2, P[:, 2].min()]) / np.ptp(P[:, 2])
    _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    P, F = P[first], back.reshape(-1)[F]
    F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])]
    if smooth:
        P = smoothed(P, F, smooth)
    return P, F, normals_of(P, F)
