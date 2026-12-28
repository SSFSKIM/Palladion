"""A shape in few triangles that keeps the look of the dense one: `thinned` takes points away where they say least, `upright` is the dense surface's
normal at each place of its picture, and `leaning` writes that down as a normal map of the thin one (as the engine reads one on a mesh that bends:
by each triangle's own way of u, laid across the smooth normal)."""
import ctypes
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from scipy.ndimage import distance_transform_edt
from scipy.spatial import cKDTree

import seen as S
from palladion.figures.draft import _pieces
from people import Mesh
from wrap import _closest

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


def _drawn(T, uv, size, high=None):
    """Which triangle and which place in it each pixel of the picture shows, `size` wide and as high, or `high`; those that none does are left out."""
    high = high or size
    V = np.concatenate([uv % 1.0001 * (size, high), np.ones((*uv.shape[:2], 1))], 2).reshape(-1, 3)
    t, at, share = _pieces(V, np.arange(len(V)).reshape(-1, 3), size, high)
    first = np.unique(at, return_index=True)[1]
    return t[first], at[first], share[first]


def upright(m, size=2048):
    """The normal of a mesh's surface at each pixel of its picture, with the generator's own relief (`normal` beside its colours) where it has one."""
    T, uv = S.triangles(m)
    t, at, share = _drawn(T, uv, size)
    n, along, over = _frame(m.P, T, uv, t, share, _normals(m, T))
    if "relief" in m.pictures:
        lean = S.looked_up(m.pictures["relief"], (uv[t] * share[..., None]).sum(1)) / 127.5 - 1
        n = unit(along * lean[:, :1] + over * lean[:, 1:2] + n * np.maximum(lean[:, 2:], .15))
    out, on = np.zeros((size * size, 3), np.float32), np.zeros(size * size, bool)
    out[at], on[at] = n, True
    return filled(out.reshape(size, size, 3), on.reshape(size, size))


def unwrapped(P, T, size):
    """A picture's places for each corner of these triangles, new ones that don't overlap, with room between the pieces."""
    import xatlas

    a, pack, cut = xatlas.Atlas(), xatlas.PackOptions(), xatlas.ChartOptions()
    a.add_mesh(P.astype(np.float32), T.astype(np.uint32))
    pack.padding, pack.resolution, pack.bilinear = 4, size, True
    cut.max_cost, cut.max_iterations = 4.0, 2
    a.generate(cut, pack)
    back, F, uv = a[0]
    assert (back[F] == T).all()
    return uv[F].astype(np.float64)


def across(m, X, N, chunk=400000):
    """The place on a dense mesh next to each point `X` on the side that `N` looks to: which triangle, the shares of its corners."""
    P, T = m.P.astype(np.float32), S.triangles(m)[0]
    n = S.normals(m.P, T).astype(np.float32)
    corner = np.argsort(T.ravel(), kind="stable")
    many = np.bincount(T.ravel(), minlength=len(P))
    first = np.r_[0, np.cumsum(many)[:-1]]
    about = np.stack([corner[np.minimum(first + np.minimum(i, np.maximum(many - 1, 0)), len(corner) - 1)] // 3 for i in range(8)], 1)
    used = np.unique(T)
    tree = cKDTree(P[used])

    def some(i):
        x, d = X[i:i + chunk].astype(np.float32), N[i:i + chunk]
        k = used[tree.query(x, min(16, len(used)))[1]]  # two sheets may lie on each other there, in an armpit
        ok = np.einsum("nkj,nj->nk", n[k], d) > .15
        r = np.arange(len(x))
        two = about[k[r, ok.argmax(1)]]
        a, b, c = (P[T[two, j]] for j in range(3))
        s = _closest(x[:, None], a, b, c)
        far = np.linalg.norm((np.stack([a, b, c], 2) * s[..., None]).sum(2) - x[:, None], axis=2)
        j = far.argmin(1)
        return two[r, j], s[r, j]
    with ThreadPoolExecutor(6) as pool:
        out = list(pool.map(some, range(0, len(X), chunk)))
    return np.concatenate([o[0] for o in out]), np.concatenate([o[1] for o in out])


def baked(dense, thin, size):
    """A thin mesh with pictures of its own: the dense one's colours, gloss and flesh, and its shape as a leaning of the normal."""
    T = S.triangles(thin)[0]
    uv = unwrapped(thin.P, T, size)
    t, at, share = _drawn(T, uv, size)
    n, along, over = _frame(thin.P, T, uv, t, share, S.normals(thin.P, T))
    TD, uvD = S.triangles(dense)
    X = (thin.P[T[t]] * share[..., None]).sum(1)
    k, s, of = np.zeros(len(X), int), np.zeros((len(X), 3)), [np.arange(len(X))]
    if hasattr(thin, "parts"):  # a cape has its own colours, not those of the tunic next beneath it
        of = [np.nonzero(thin.parts[1][t] == i)[0] for i in np.unique(thin.parts[1])]
        for i, at_ in zip(np.unique(thin.parts[1]), of):
            mine = np.nonzero(dense.parts[1] == i)[0]
            one = Mesh(dense.P, np.c_[TD[mine], TD[mine][:, 2]], np.zeros((len(mine), 4, 2)), {}, {}, {}, {}, 0)
            k_, s[at_] = across(one, X[at_], n[at_])
            k[at_] = mine[k_]
    else:
        k, s = across(dense, X, n)
    there = (uvD[k] * s[..., None]).sum(1)
    m, al, ov = _frame(dense.P, TD, uvD, k, s, _normals(dense, TD))
    if "relief" in dense.pictures:
        lean = S.looked_up(dense.pictures["relief"], there) / 127.5 - 1
        m = unit(al * lean[:, :1] + ov * lean[:, 1:2] + m * np.maximum(lean[:, 2:], .15))
    m = np.where((m * n).sum(1)[:, None] > .05, m, n)
    on = np.zeros(size * size, bool)
    on[at] = True
    to = distance_transform_edt(~on.reshape(size, size), return_distances=False, return_indices=True)

    def picture(values):
        out = np.zeros((size * size, values.shape[1]), np.uint8)
        out[at] = np.clip(values + .5, 0, 255).astype(np.uint8)
        return out.reshape(size, size, -1)[to[0], to[1]]
    pictures = {}
    for q, im in dense.pictures.items():
        if q in ("relief", "gloss", "upright", "normal"):
            continue
        if im.shape[0] < 16:
            pictures[q] = im
            continue
        one = S.looked_up(im if im.ndim == 3 else np.repeat(im[..., None], 3, 2), there)
        if q == dense.look["picture"]:
            one = one.astype(np.float32)
            for i in of:
                one[i] = cut_clean(one[i], X[i], n[i], np.ptp(dense.P, axis=0).max() / 512)
        one = picture(one)
        pictures[q] = one if im.ndim == 3 else one[::2, ::2, 0]
    lean = unit(np.stack([(m * along).sum(1), (m * over).sum(1), np.maximum((m * n).sum(1), .12)], 1))
    pictures["normal"] = picture(lean * 127.5 + 127.5)
    out = Mesh(thin.P, np.c_[T, T[:, 2]], np.concatenate([uv, uv[:, 2:]], 1), thin.W, thin.keys, thin.look, pictures, thin.divide)
    if hasattr(thin, "parts"):
        out.parts = thin.parts
    return out


def _normals(m, T):
    """The normals a mesh is lit by: its own, or those that it brings, where two meshes shall look as one."""
    own = getattr(m, "normals", None)
    return S.normals(m.P, T) if own is None else own


def filled(picture, on):
    i, j = distance_transform_edt(~on, return_distances=False, return_indices=True)
    return picture[i, j]


def leaning(m, normals):
    """A normal map of a mesh for a surface whose `normals` lie in its picture, as bytes."""
    high, size = normals.shape[:2]
    T, uv = S.triangles(m)
    t, at, share = _drawn(T, uv, size, high)
    n, along, over = _frame(m.P, T, uv, t, share, S.normals(m.P, T))
    want = unit(normals.reshape(-1, 3)[at])
    lean = np.stack([(want * along).sum(1), (want * over).sum(1), np.maximum((want * n).sum(1), .12)], 1)
    out, on = np.tile(np.array([128, 128, 255], np.uint8), (high * size, 1)), np.zeros(high * size, bool)
    out[at], on[at] = np.clip(unit(lean) * 127.5 + 128, 0, 255).astype(np.uint8), True
    return filled(out.reshape(high, size, 3), on.reshape(high, size))


def thinned(m, triangles, keep=(), bones=.6, bends=.8, lock=None, picture=True):
    """A mesh with so many triangles, its points some of the old ones. More of them stay where the surface bends, where a joint is, and where the
    shapes `keep` move it; `lock`: points that stay in any case; `picture`: whether the borders of its picture's pieces stay, or it gets a new one."""
    import meshoptimizer as mo
    import meshoptimizer._loader

    T, uv = S.triangles(m)
    if len(T) <= triangles:
        return m
    if not picture:
        uv = np.zeros_like(uv)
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
    out = Mesh(m.P[used], np.c_[F, F[:, 2]], np.concatenate([q, q[:, 2:]], 1), {k: w[used] for k, w in m.W.items()}, {k: d[used] for k, d in m.keys.items()}, m.look, m.pictures, m.divide)
    if hasattr(m, "kinds"):  # its garments share no points
        of = np.zeros(len(m.P), np.int32)
        of[T] = m.parts[1][:, None]
        out.parts = m.parts[0], of[used][F[:, 0]]
    return out


#: How many triangles of a figure go to what: two thirds to the head, which is seen nearest, a third of them to the lids and the lips. Hair of many
#: small locks has many triangles when it is generated, and so it keeps more: a share of what it had, no fewer and no more than so many.
SHARE = {"face": 28000, "head": (.17, 12000, 28000), "figure": 15000, "hand.L": 1600, "hand.R": 1600, "teeth_base": 900, "cornea.L": 400, "cornea.R": 400}
MOVES = ("eyeBlinkLeft", "eyeBlinkRight", "jawOpen", "mouthSmileLeft", "mouthSmileRight")


def cut_clean(c, X, N, cell, least=34):
    """The colours `c` of places `X` of a surface with normals `N`. A generator holds its colours in cells, so where two stuffs meet, their border runs in
    steps. Here each such border, of two colours at least so far apart, is drawn anew as a smooth line; what is no border stays, and a thin line does."""
    c = c.astype(np.float32)
    first = np.unique(np.floor(X / (.45 * cell)).astype(np.int64), axis=0, return_index=True)[1]
    x, n, k = X[first], N[first], c[first]
    tree = cKDTree(x)
    i = tree.query(x, 24, workers=8)[1]
    border = np.linalg.norm(k[i].std(1), axis=1) > least / 2.4
    if border.sum() < 50:
        return c
    near = np.nonzero(np.isfinite(cKDTree(x[border]).query(X, distance_upper_bound=1.2 * cell, workers=8)[0]))[0]
    out = c.copy()
    for at in np.array_split(near, max(len(near) // 60000, 1)):
        d, i = tree.query(X[at], 72, workers=8)
        w = np.exp(-(d / cell) ** 2 / 2 / .8 ** 2) * (np.einsum("nkj,nj->nk", n[i], N[at]) > .1)
        w /= np.maximum(w.sum(1), 1e-9)[:, None]
        q = k[i]
        e = q - np.einsum("nk,nkj->nj", w, q)[:, None]
        C = np.einsum("nk,nki,nkj->nij", w, e, e)
        way = np.tile(np.array([.64, .57, .51]), (len(at), 1))
        for _ in range(8):  # the way in which the colours round a place differ most
            way = np.einsum("nij,nj->ni", C, way)
            way /= np.maximum(np.linalg.norm(way, axis=1, keepdims=True), 1e-9)
        one = np.einsum("nkj,nj->nk", e, way) > 0
        share = (w * one).sum(1)
        hi, lo = (np.einsum("nk,nkj->nj", w * m, q) / np.maximum((w * m).sum(1), 1e-3)[:, None] for m in (one, ~one))
        s = np.clip((share - .5) * 5 + .5, 0, 1)[:, None]
        much = np.clip((np.linalg.norm(hi - lo, axis=1) - least) / least, 0, 1) * np.clip((.5 - np.abs(share - .5)) / .15, 0, 1)
        # A place that would change sides though all next to it are as it is lies in a thin line or a dot, not in a step.
        mine, close = one[:, 0], d < .45 * cell + d[:, :1]
        much *= np.where((mine != (share > .5)) & (((one == mine[:, None]) & close).sum(1) > .92 * close.sum(1)), 0, 1)
        out[at] = c[at] * (1 - much[:, None]) + (lo * (1 - s) + hi * s) * much[:, None]
    return out


def halved(im, most):
    """A picture no larger than `most` pixels: each the mean of those that it stands for."""
    while max(im.shape[:2]) > most and not im.shape[0] % 2 and not im.shape[1] % 2:
        x = im.astype(np.uint16)
        im = ((x[::2, ::2] + x[1::2, ::2] + x[::2, 1::2] + x[1::2, 1::2] + 2) // 4).astype(np.uint8)
    return im


def light(meshes, much=1.0, size=2048, log=print):
    """The meshes of a figure in few triangles, with what is lost in their normal maps. `much` times as many as `SHARE` says. The generator's pictures are
    of a thousand small pieces, whose borders neither thin well nor hide where they are cut across: its meshes get pictures of their own."""
    out, was, now = {}, 0, 0
    for k, m in meshes.items():
        n = len(S.triangles(m)[0])
        to = SHARE.get(k, n)
        to = int(much * (to if np.isscalar(to) else np.clip(to[0] * n, *to[1:])))
        if getattr(m, "lock", None) is not None:
            to += 2 * int(m.lock.sum())
        if k in SHARE and n > to:
            new = k in ("head", "figure")
            thin = thinned(m, to, MOVES if k == "face" else (), lock=getattr(m, "lock", None), picture=not new)
            if hasattr(m, "upright"):
                thin.upright = m.upright
            if new:
                thin = baked(m, thin, size)
            elif k in ("face", "hand.L", "hand.R"):
                at = getattr(m, "upright", None)
                thin.pictures = {**thin.pictures, "normal": leaning(thin, upright(m, size if k == "face" else 512) if at is None else at)}
            m = thin
        most = 2 * size if hasattr(m, "upright") else size if k in ("face", "head", "figure") else size // 2
        m.pictures = {q: halved(p, most) for q, p in m.pictures.items()}
        out[k] = m
        was, now = was + n, now + len(S.triangles(m)[0])
    log(f"{was} triangles become {now}")
    return out
