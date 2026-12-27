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


def one_piece(P, F, small=.03, off=.012):
    """The triangles without crumbs: pieces of under `small` of the skin that hang in the air, further than `off` of the thing's height from its largest piece."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import cKDTree
    _, back = np.unique(np.round(P / np.ptp(P, axis=0).max() * 1e5).astype(np.int64), axis=0, return_inverse=True)
    W = back.reshape(-1)[F]
    e = np.concatenate([W[:, [0, 1]], W[:, [1, 2]]])
    piece = connected_components(coo_matrix((np.ones(len(e)), e.T), (W.max() + 1,) * 2), directed=False)[1][W[:, 0]]
    area = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)
    much = np.bincount(piece, area)
    main = cKDTree(P[np.unique(F[piece == much.argmax()])])
    keep = np.ones(len(F), bool)
    for k in np.flatnonzero((much > 0) & (much < small * much.sum())):
        if main.query(P[np.unique(F[piece == k])])[0].min() > off * np.ptp(P, axis=0).max():
            keep &= piece != k
    return F[keep]


def round_eyes(P, F, much):
    """The form with its eyes as balls: a generator leaves them lumpy, and a wet lump mirrors a window in shreds. `much`: how far each corner is an eye's, 0 to 1."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    one, W = P[first].copy(), back[F]
    w = np.bincount(back, much) / np.bincount(back)
    e = np.concatenate([W[:, [0, 1]], W[:, [1, 2]], W[:, [2, 0]]])
    e = e[(w[e] > .4).all(1)]
    which = connected_components(coo_matrix((np.ones(len(e)), e.T), (len(one),) * 2), directed=False)[1]
    ids, many = np.unique(which[w > .4], return_counts=True)
    for k in ids[many > max(40, .15 * many.max())]:
        at = np.flatnonzero(which == k)
        p = one[at]
        A, b = np.c_[2 * p, np.ones(len(p))], (p * p).sum(1)
        for _ in range(4):  # what does not lie on the ball, a lid, counts for less and less
            x = np.linalg.lstsq(A, b, rcond=None)[0]
            middle, r = x[:3], np.sqrt(max(x[3] + (x[:3] ** 2).sum(), 1e-9))
            off = np.abs(np.linalg.norm(p - middle, axis=1) - r)
            keep = off < 2.5 * np.median(off) + 1e-6
            A, b = np.c_[2 * p[keep], np.ones(keep.sum())], (p[keep] ** 2).sum(1)
        broad = np.ptp(p, axis=0).max()
        print(f"   an eye at {middle.round(3)}, {2 * r:.3f} across, {broad:.3f} of it seen, {100 * np.median(off) / r:.1f}% off a ball")
        if not .4 * broad < r < 2.5 * broad or np.median(off) > .06 * r or broad > .1 * np.ptp(P, axis=0).max():
            continue
        out = p - middle
        ball = middle + r * out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
        one[at] = p + np.clip((w[at] - .4) / .4, 0, 1)[:, None] * (ball - p)
    return one[back], normals_of(one, W[(W[:, 0] != W[:, 1]) & (W[:, 1] != W[:, 2]) & (W[:, 2] != W[:, 0])])[back]
