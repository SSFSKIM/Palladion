"""A shape in few triangles that keeps the look of the dense one: `thinned` takes points away where they say least, `upright` is the dense surface's
normal at each place of its picture, and `leaning` writes that down as a normal map of the thin one (as the engine reads one on a mesh that bends:
by each triangle's own way of u, laid across the smooth normal)."""
import ctypes

import numpy as np
from scipy.ndimage import distance_transform_edt

import seen as S
from palladion.figures.draft import _pieces
from people import Mesh

unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)  # noqa: E731


def _ways(P, T, uv):
    """For each triangle the way in which u grows, and the side on which v does."""
    b, c = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    side = np.where(b[:, 0] * c[:, 1] - c[:, 0] * b[:, 1] < 0, -1.0, 1.0)
    return unit(((P[T[:, 1]] - P[T[:, 0]]) * c[:, 1:] - (P[T[:, 2]] - P[T[:, 0]]) * b[:, 1:]) * side[:, None]), side


def _frame(P, T, uv, t, share, N):
    """At places of triangles: the smooth normal, and the picture's two ways across it."""
    n = unit((N[T[t]] * share[..., None]).sum(1))
    way, side = _ways(P, T, uv)
    along = way[t] - n * (n * way[t]).sum(1)[:, None]
    along = unit(along)
    return n, along, np.cross(n, along) * side[t][:, None]


def _drawn(T, uv, size):
    """Which triangle and which place in it each pixel of the picture shows; those that none does are left out."""
    V = np.concatenate([uv % 1.0001 * size, np.ones((*uv.shape[:2], 1))], 2).reshape(-1, 3)
    t, at, share = _pieces(V, np.arange(len(V)).reshape(-1, 3), size, size)
    first = np.unique(at, return_index=True)[1]
    return t[first], at[first], share[first]


def upright(m, size=2048):
    """The normal of a mesh's surface at each pixel of its picture, with the generator's own relief (`normal` beside its colours) where it has one."""
    T, uv = S.triangles(m)
    t, at, share = _drawn(T, uv, size)
    n, along, over = _frame(m.P, T, uv, t, share, S.normals(m.P, T))
    if "relief" in m.pictures:
        lean = S.looked_up(m.pictures["relief"], (uv[t] * share[..., None]).sum(1)) / 127.5 - 1
        n = unit(along * lean[:, :1] + over * lean[:, 1:2] + n * np.maximum(lean[:, 2:], .15))
    out, on = np.zeros((size * size, 3), np.float32), np.zeros(size * size, bool)
    out[at], on[at] = n, True
    return filled(out.reshape(size, size, 3), on.reshape(size, size))


def filled(picture, on):
    i, j = distance_transform_edt(~on, return_distances=False, return_indices=True)
    return picture[i, j]


def leaning(m, normals):
    """A normal map of a mesh for a surface whose `normals` lie in its picture, as bytes."""
    size = len(normals)
    T, uv = S.triangles(m)
    t, at, share = _drawn(T, uv, size)
    n, along, over = _frame(m.P, T, uv, t, share, S.normals(m.P, T))
    want = unit(normals.reshape(-1, 3)[at])
    lean = np.stack([(want * along).sum(1), (want * over).sum(1), np.maximum((want * n).sum(1), .12)], 1)
    out, on = np.tile(np.array([128, 128, 255], np.uint8), (size * size, 1)), np.zeros(size * size, bool)
    out[at], on[at] = np.clip(unit(lean) * 127.5 + 128, 0, 255).astype(np.uint8), True
    return filled(out.reshape(size, size, 3), on.reshape(size, size))


def thinned(m, triangles, keep=(), bones=.6, bends=.8, lock=None):
    """A mesh with so many triangles, its points some of the old ones. More of them stay where the surface bends, where a joint is, and where the
    shapes `keep` move it; `lock`: points that stay in any case."""
    import meshoptimizer as mo
    import meshoptimizer._loader

    T, uv = S.triangles(m)
    if len(T) <= triangles:
        return m
    key = np.concatenate([T.reshape(-1, 1), np.round(uv.reshape(-1, 2) * 65536).astype(np.int64)], 1)
    U, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
    at, uv1 = U[:, 0], uv.reshape(-1, 2)[first]
    big = float(np.ptp(m.P, axis=0).max())
    N = S.normals(m.P, T)
    W = sorted(m.W.values(), key=lambda w: -w.sum())[:10]
    moves = [m.keys[k] for k in keep if k in m.keys][:5]
    A = [N * .5, *([np.stack(W, 1) * bones] if len(W) > 1 else []), *(d / big * 40 * bends for d in moves)]
    A = np.concatenate(A, 1)[:, :30].astype(np.float32)[at]
    A = np.ascontiguousarray(np.concatenate([A, uv1.astype(np.float32) * .5], 1))
    X = np.ascontiguousarray((m.P / big).astype(np.float32)[at])
    I = np.ascontiguousarray(back.reshape(-1).astype(np.uint32))
    out = np.zeros(len(I), np.uint32)
    q, k = np.ones(A.shape[1], np.float32), None if lock is None else lock[at].astype(np.uint8)
    f, to = mo._loader.lib.meshopt_simplifyWithAttributes, lambda x: None if x is None else x.ctypes.data_as(ctypes.c_void_p)
    z = ctypes.c_size_t  # the package's own call names no types, and falls over
    f.argtypes, f.restype = [ctypes.c_void_p] * 2 + [z, ctypes.c_void_p, z, z, ctypes.c_void_p, z, ctypes.c_void_p, z, ctypes.c_void_p, z, ctypes.c_float, ctypes.c_uint, ctypes.c_void_p], z
    n = f(to(out), to(I), len(I), to(X), len(X), X.strides[0], to(A), A.strides[0], to(q), len(q), to(k), 3 * triangles, 1.0, 0, None)
    G = out[:n].reshape(-1, 3)
    F, q = at[G], uv1[G]
    ok = (F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])
    F, q = F[ok], q[ok]
    used, F = np.unique(F, return_inverse=True)
    F = F.reshape(-1, 3)
    return Mesh(m.P[used], np.c_[F, F[:, 2]], np.concatenate([q, q[:, 2:]], 1), {k: w[used] for k, w in m.W.items()}, {k: d[used] for k, d in m.keys.items()}, m.look, m.pictures, m.divide)


#: How many triangles of a figure go to what: three quarters to the head, which is seen nearest, a third of them to the lids and the lips.
SHARE = {"face": 14000, "head": 12000, "figure": 12000, "hand.L": 1600, "hand.R": 1600, "teeth_base": 900, "eye.L": 700, "eye.R": 700, "cornea.L": 400, "cornea.R": 400}
MOVES = ("eyeBlinkLeft", "eyeBlinkRight", "jawOpen", "mouthSmileLeft", "mouthSmileRight")


def light(meshes, much=1.0, size=2048, log=print):
    """The meshes of a figure in few triangles, with what is lost in their normal maps. `much` times as many as `SHARE` says."""
    out, was, now = {}, 0, 0
    for k, m in meshes.items():
        n = len(S.triangles(m)[0])
        if k in SHARE and n > SHARE[k] * much:
            up = m.pictures.get("upright")
            seen = k in ("face", "head", "figure", "hand.L", "hand.R")
            if seen and up is None:
                up = upright(m, size if not k.startswith("hand") else 512)
            m = thinned(m, int(SHARE[k] * much), MOVES if k == "face" else ())
            if seen:
                m.pictures = {**{q: p for q, p in m.pictures.items() if q != "upright"}, "normal": leaning(m, up)}
        out[k] = m
        was, now = was + n, now + len(S.triangles(m)[0])
    log(f"{was} triangles become {now}")
    return out
