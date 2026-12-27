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
    long = np.linalg.norm(n, axis=1, keepdims=True)
    return np.where(long > 1e-20, n / np.maximum(long, 1e-20), (0, 0, 1.0))  # a point of no triangle, or of flat ones


def beside(F, many):
    """A matrix that takes the mean over each point's neighbours."""
    from scipy.sparse import coo_matrix, diags
    e = np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]])
    e = np.unique(np.sort(e, 1), axis=0)
    m = coo_matrix((np.ones(2 * len(e)), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (many,) * 2).tocsr()
    return diags(1 / np.asarray(m.sum(1)).ravel().clip(1)) @ m


def smoothed(P, F, times, out=.53):
    """Taubin's smoothing: the small relief goes, the size stays. `out` nearer .5 goes on to larger relief, and many times need it: what
    stays is stretched a little each time; 0 is plain smoothing, and draws a form in."""
    m = beside(F, len(P))
    for _ in range(times):
        P = P + .5 * (m @ P - P)
        P = P - out * (m @ P - P)
    return P


def calmed(P, F, much=2.5, small=.012):
    """A form without the small bumps that stand alone on a smooth skin: a mesh maker builds a photograph's specks as studs. Where all is rough round about it stays rough,
    and what stands out by more than `small` of its size is a stalk or a claw. `much`: how far above what is common a bump may rise; 0: every dent goes, for a polished stone."""
    S, m = smoothed(P, F, 200, .505) if much else smoothed(P, F, 600, 0), beside(F, len(P))
    n = normals_of(S, F)
    d, small = ((P - S) * n).sum(1), small * np.ptp(P, axis=0).max()  # only outwards: a point that slides along the skin tears its picture
    usual = np.sqrt(np.abs(d))
    for _ in range(400):  # over some tenth of its size
        usual = .5 * (usual + m @ usual)
    stays = np.clip(np.abs(d) / small - 1, 0, 1)
    return P - n * (d * (1 - np.maximum(stays, np.minimum(1, much * usual ** 2 / np.maximum(np.abs(d), 1e-12)))))[:, None]


def rests(P, most=35.0):
    """The turn that lets a thing lie as it would come to rest from where it stands: its middle sinks as low as it can by rolling. None beyond `most` degrees."""
    from scipy.spatial import ConvexHull
    hull = P[ConvexHull(P).vertices]
    middle, down, step = (hull.min(0) + hull.max(0)) / 2, np.array([0, 0, -1.0]), .05
    best = (np.inf, down)
    for _ in range(1500):
        far = hull @ down - middle @ down
        k = far.argmax()
        best = min(best, (far[k], down), key=lambda b: b[0])
        arm = hull[k] - middle
        down = down - step * (arm - arm @ down * down)
        down /= np.linalg.norm(down)
        step *= .996
    down = best[1]
    axis, c = np.cross(down, (0, 0, -1.0)), -down[2]
    if c > 1 - 1e-9 or np.degrees(np.arccos(np.clip(c, -1, 1))) > most:
        return np.eye(3)
    x = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + x + x @ x / (1 + c)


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


def eyes_of(P, F, much, luma=None, most=.075):
    """Where a thing's eyes lie, told by how far each corner is an eye's (0 to 1): for each its middle on the skin, the way out and how broad it is. `luma`: how bright each corner
    is; where the part that the words gave is broader than any eye, its dark middle is taken."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    one, W, high = P[first], back[F], np.ptp(P[np.unique(F)], axis=0).max()
    each = lambda x: np.bincount(back, x) / np.bincount(back)  # noqa: E731
    w, n = each(much), normals_of(one, W[(W[:, 0] != W[:, 1]) & (W[:, 1] != W[:, 2]) & (W[:, 2] != W[:, 0])])
    area = np.linalg.norm(np.cross(one[W[:, 1]] - one[W[:, 0]], one[W[:, 2]] - one[W[:, 0]]), axis=1) / 2
    own, out = np.bincount(W.ravel(), np.repeat(area / 3, 3), len(one)), []
    e = np.concatenate([W[:, [0, 1]], W[:, [1, 2]], W[:, [2, 0]]])

    def pieces(on):
        k = e[on[e].all(1)]
        which = connected_components(coo_matrix((np.ones(len(k)), k.T), (len(one),) * 2), directed=False)[1]
        skin = np.bincount(which[on], own[on], which.max() + 1)
        return [np.flatnonzero(on & (which == i)) for i in np.argsort(-skin)[:4] if skin[i] > .25 * skin.max() and (on & (which == i)).sum() > 20]
    for at in pieces(w > .5):
        broad = 2 * np.sqrt(own[at].sum() / np.pi)
        if broad > most * high and luma is not None:
            dark, l = np.zeros(len(one), bool), each(luma)
            dark[at[l[at] < np.quantile(l[at], .02) + .25 * np.ptp(np.quantile(l[at], [.02, .98]))]] = True
            at = max(pieces(dark), key=lambda q: own[q].sum(), default=at)
            broad = 2 * np.sqrt(own[at].sum() / np.pi)
        if broad < 2 * most * high and all(np.linalg.norm(np.average(one[at], 0, own[at]) - e_["at"]) > broad + .5 * e_["broad"] for e_ in out):
            way = (n[at] * own[at][:, None]).sum(0)
            out.append(dict(at=np.average(one[at], 0, own[at]).round(5).tolist(), out=(way / np.linalg.norm(way)).round(4).tolist(), broad=round(float(broad), 5)))
    return out
