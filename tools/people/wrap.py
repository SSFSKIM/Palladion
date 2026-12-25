"""A person round a generated mesh: MakeHuman's face, with its lids, lips and 52 shapes, laid on the face of any mesh whose face a detector finds, and
the rest of that mesh, hair, ears, clothes, going with it. What a generator can't give (eyes that turn, lids that shut, a mouth that opens, joints)
comes from the body; what a body of numbers can't give (this very person, dressed) from the generator.

The face is found in a picture of the mesh from the front, on ours once for all; its 468 points pull ours over as a thin plate bends, then every
point goes to the nearest place of the mesh, skin alone. Nobody marks anything by hand."""
from __future__ import annotations

import functools
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix, diags, vstack
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

import body as B
import seen as S
from body import OURS
from people import Mesh, Person, hexed

OVAL = [10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127, 162, 21, 54, 103, 67, 109]
LIDS = {"R": [33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7], "L": [263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249]}
IRIS = {"R": range(468, 473), "L": range(473, 478)}
CHEEKS = [50, 280, 101, 330, 205, 425, 5, 195, 151, 9, 108, 337, 36, 266, 117, 346]
THEIRS = lambda P: np.stack([P[..., 0], P[..., 2], -P[..., 1]], -1) * 10  # noqa: E731  back to the body's file


@functools.lru_cache(None)
def skin_faces():
    return B.base()[2]["body"][..., 0]


@functools.lru_cache(None)
def skin_triangles():
    F = skin_faces()
    return np.concatenate([F[:, :3], F[:, [0, 2, 3]]])


@functools.lru_cache(None)
def shown_triangles():
    """Those of our skin that are seen from outside."""
    T = skin_triangles()
    return T[~_inside()[T].any(1)]


LID_ARCS = {"R": ([33, 246, 161, 160, 159, 158, 157, 173, 133], [33, 7, 163, 144, 145, 153, 154, 155, 133]),
            "L": ([263, 466, 388, 387, 386, 385, 384, 398, 362], [263, 249, 390, 373, 374, 380, 381, 382, 362])}
ARC = np.linspace(0, 1, 13)


def along(X, at=ARC):
    """Places along a line of points, by its length."""
    d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(X, axis=0), axis=1))]
    return np.stack([np.interp(at, d / d[-1], X[:, i]) for i in range(3)], 1)


@functools.lru_cache(None)
def our_rims():
    """The rim of each lid of ours as one sees it from in front: for each eye the upper and the lower arc, from the outer corner to the inner one, as
    `(corners, shares)`."""
    P, g, out = OURS(B.base()[0]), B.base()[2], {}
    T = skin_triangles()
    face = Mesh(P, skin_faces(), np.zeros((len(skin_faces()), 4, 2)), {}, {}, {})
    for s in "LR":
        c, r = B.balls(B.base()[0])[s]
        c, r = OURS(c), r * .1
        f = g[f"helper-{s.lower()}-eye"][..., 0]
        v = S.View([face, Mesh(P, f, np.zeros((len(f), 4, 2)), {}, {}, {})], c, 4 * r, size=700)
        ball = (v.tri >= 0) & (v.of[v.tri] == 1)
        ball = ball.reshape(v.size, v.size)
        ys, xs = np.nonzero(ball)
        side = 1 if s == "L" else -1
        columns = np.unique(xs)
        outer, inner = (columns.max(), columns.min()) if side > 0 else (columns.min(), columns.max())
        arcs = []
        for up in (True, False):
            line = []
            for x in np.arange(outer, inner - side, -side):
                y = ys[xs == x]
                if len(y):
                    line.append((x + .5, (y.min() - 1 if up else y.max() + 1) + .5))
            t, share, _ = v.lift(np.array(line))
            at = v.places(t, share)
            arcs.append(at)
        ends = [(arcs[0][k] + arcs[1][k]) / 2 for k in (0, -1)]
        out[s] = [nearest(P, T, along(np.concatenate([[ends[0]], a[1:-1], [ends[1]]]))) for a in arcs]
    return out


def our_landmarks():
    """Where the detector's points lie on our skin: `(corners, shares)`, found on several bodies and brought together on the plain one."""
    file = Path(S.MODELS) / "ours.npz"
    if file.exists():
        z = np.load(file)
        return z["corners"], z["shares"]
    plain, got = OURS(B.base()[0]), []
    for numbers, skin, brow in ((dict(age=25, gender=0), "young_caucasian_female", "eyebrow001"), (dict(age=30, gender=1), "young_caucasian_male", "eyebrow002"), (dict(age=45, gender=.5), "middleage_asian_female", "eyebrow004"),
                                (dict(age=12, gender=0), "young_caucasian_female", "eyebrow001"), (dict(age=30, gender=1, people={"african": 1}), "young_african_male", "eyebrow002")):
        p = Person("one", **numbers).skin(skin).eyes().wear(brow)
        m = p._body()
        eye = (p.eye_L[0] + p.eye_R[0]) / 2
        for turn in (0, -12, 12):
            v = S.View([m, *(q for k, q in p.meshes.items() if "cornea" not in k)], eye - (0, 0, .025), .30, turn=turn)
            xy = S.found(v.picture, "face")
            if xy is None:
                continue
            t, s, far = v.lift(xy[:, :2])
            # On the skin: the nearest place of it to what the pixel shows, a brow or a ball too.
            at = v.places(t, s)
            corners, shares = nearest(OURS(p.body.P), shown_triangles(), at)
            got.append((plain[corners] * shares[..., None]).sum(1))
    corners, shares = nearest(plain, shown_triangles(), np.median(got, 0))
    np.savez(file, corners=corners, shares=shares)
    return corners, shares


def nearest(P, T, Q, k=12):
    """The nearest places of a surface to points: the corners of the triangle there and their shares."""
    mid = P[T].mean(1)
    _, near = cKDTree(mid).query(Q, k)
    a, b, c = (P[T[near, i]] for i in range(3))
    s = _closest(Q[:, None], a, b, c)
    d = np.linalg.norm((np.stack([a, b, c], 2) * s[..., None]).sum(2) - Q[:, None], axis=2)
    j = d.argmin(1)
    r = np.arange(len(Q))
    return T[near[r, j]], s[r, j]


def _closest(p, a, b, c):
    """The shares of the corners at the nearest place of a triangle to a point (Ericson)."""
    ab, ac, ap = b - a, c - a, p - a
    dot = lambda x, y: (x * y).sum(-1)  # noqa: E731
    d1, d2 = dot(ab, ap), dot(ac, ap)
    d3, d4 = dot(ab, p - b), dot(ac, p - b)
    d5, d6 = dot(ab, p - c), dot(ac, p - c)
    va, vb, vc = d3 * d6 - d5 * d4, d5 * d2 - d1 * d6, d1 * d4 - d3 * d2
    e = 1e-30
    n = np.maximum(va + vb + vc, e)
    out = np.stack([va / n, vb / n, vc / n], -1)
    put = lambda on, u, v, w: np.copyto(out, np.stack(np.broadcast_arrays(u, v, w), -1), where=on[..., None])  # noqa: E731
    w = (d4 - d3) / np.maximum((d4 - d3) + (d5 - d6), e)
    put((va <= 0) & (d4 - d3 >= 0) & (d5 - d6 >= 0), 0.0, 1 - w, w)
    w = d2 / np.where(np.abs(d2 - d6) < e, 1, d2 - d6)
    put((vb <= 0) & (d2 >= 0) & (d6 <= 0), 1 - w, 0.0, w)
    v = d1 / np.where(np.abs(d1 - d3) < e, 1, d1 - d3)
    put((vc <= 0) & (d1 >= 0) & (d3 <= 0), 1 - v, v, 0.0)
    put((d6 >= 0) & (d5 <= d6), 0.0, 0.0, 1.0)
    put((d3 >= 0) & (d4 <= d3), 0.0, 1.0, 0.0)
    put((d1 <= 0) & (d2 <= 0), 1.0, 0.0, 0.0)
    return out


def similar(A, Bp, w):
    """The size, turn and shift that take points A nearest to B."""
    w = w / w.sum()
    a, b = (A * w[:, None]).sum(0), (Bp * w[:, None]).sum(0)
    U, D, V = np.linalg.svd(((Bp - b) * w[:, None]).T @ (A - a))
    s = np.diag([1, 1, np.sign(np.linalg.det(U @ V))])
    R = U @ s @ V
    k = (D * np.diag(s)).sum() / ((A - a) ** 2 * w[:, None]).sum()
    return k, R, b - k * R @ a


class Face:
    """The face of a generated mesh: its landmarks in space, how sure each is, what of it is skin."""

    def __init__(self, mesh, middle=None, wide=None, log=print):
        self.mesh = m = mesh
        low, high = m.P.min(0), m.P.max(0)
        tall = high[2] - low[2]
        tries = [(middle, wide)] if middle is not None else [((0, 0, low[2] + tall * z), tall * w) for z, w in ((.5, 1.1), (.88, .34), (.84, .42), (.9, .26), (.8, .5), (.72, .6), (.6, .8))]
        best = None
        for mid, w in tries:
            for turn in (0, -10, 10):
                v = S.View([m], mid, w, turn=turn)
                if (xy := S.found(v.picture, "face")) is not None:
                    best = v.places(*v.lift(xy[:, :2])[:2])
                    break
            if best is not None:
                break
        if best is None:
            raise ValueError("no face is found from the front of this mesh")
        # Again, close, and from both sides a little: each point from where it is seen best.
        for _ in range(2):
            c, w = np.median(best[OVAL], 0), np.ptp(best[OVAL], axis=0)[[0, 2]].max()
            got = []
            for turn in (0, -14, 14):
                v = S.View([m], c, w * 1.7, turn=turn)
                xy = S.found(v.picture, "face")
                if xy is None:
                    continue
                t, s, far = v.lift(xy[:, :2])
                n = S.normals(v.P, v.T) @ v.R.T
                facing = np.clip(-(n[v.T[t]] * s[..., None]).sum(1)[:, 1], .02, 1) ** 2 / (1 + far)
                got.append((v.places(t, s), facing, xy))
            G, W = np.stack([g[0] for g in got]), np.stack([g[1] for g in got])
            best = (G * W[..., None]).sum(0) / W.sum(0)[:, None]
        self.at, self.sure = best, np.clip(W.max(0), .05, 1)
        spread = np.linalg.norm(G - best, axis=2).max(0) / w
        self.sure /= 1 + (spread / .02) ** 2
        self.wide = float(np.ptp(best[OVAL, 0]))
        self.picture = S.View([m], np.median(best[OVAL], 0), w * 1.7).picture
        log(f"the face is {self.wide * 100:.1f} cm wide, its landmarks agree to {np.median(spread) * 100:.1f} % of it from three sides")

    @functools.cached_property
    def colours(self):
        """A colour for each point of the mesh, sRGB from 0 to 1."""
        m = self.mesh
        T, uv = S.triangles(m)
        im = m.pictures[m.look["picture"]]
        out, k = np.zeros((len(m.P), 3)), np.zeros(len(m.P))
        c = S.looked_up(im, uv) / 255
        for i in range(3):
            for x in range(3):
                out[:, x] += np.bincount(T[:, i], c[:, i, x], len(m.P))
            k += np.bincount(T[:, i], minlength=len(m.P))
        return out / np.maximum(k, 1)[:, None]

    @functools.cached_property
    def skin(self):
        """How much of skin each point of the mesh is, by its colour beside that of the cheeks, the nose and the brow."""
        c = _lab(self.colours)
        _, i = cKDTree(self.mesh.P).query(self.at[CHEEKS], 12)
        like = c[i.ravel()]
        mid = np.median(like, 0)
        off = np.maximum(np.median(np.abs(like - mid), 0) * 1.48, (5, 3.5, 3.5))
        d = np.sqrt((((c - mid) / off / (2.6, 2.2, 2.2)) ** 2).sum(1))
        w = np.clip(1.9 - d, 0, 1)
        T, _ = S.triangles(self.mesh)
        E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
        E = np.concatenate([E, E[:, ::-1]])
        k = np.maximum(np.bincount(E[:, 0], minlength=len(w)), 1)
        for _ in range(4):
            w = .5 * w + .5 * np.bincount(E[:, 0], w[E[:, 1]], len(w)) / k
        return w


def _lab(c):
    l = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    x = l @ np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]]).T / (.9505, 1, 1.089)
    f = np.where(x > .008856, np.cbrt(x), 7.787 * x + 16 / 116)
    return np.stack([116 * f[:, 1] - 16, 500 * (f[:, 0] - f[:, 1]), 200 * (f[:, 1] - f[:, 2])], 1)


@functools.lru_cache(None)
def _inside():
    """The points of our skin that are never seen: the mouth's bag, the sockets behind the balls, the nostrils' ends."""
    P = OURS(B.base()[0])
    g = B.base()[2]
    extra = []
    for k in ("helper-l-eye", "helper-r-eye"):
        F = g[k][..., 0]
        extra.append((P, np.concatenate([F[:, :3], F[:, [0, 2, 3]]])))
    return ~S.outside(P, skin_triangles(), extra)


@functools.lru_cache(None)
def _deep():
    """What is inside and not next to a rim or a landmark."""
    deep = _inside().copy()
    E, _ = B.edges_of(skin_faces(), len(deep))
    rims = np.zeros(len(deep), bool)
    rims[np.concatenate([our_landmarks()[0][:468].ravel(), *(c.ravel() for arcs in our_rims().values() for c, _ in arcs)])] = True
    rims[E[rims[E[:, 0]], 1]] = True
    deep &= ~rims
    alone = np.bincount(E[~deep[E[:, 0]] & ~deep[E[:, 1]], 0], minlength=len(deep)) == 0  # a point all of whose neighbours are deep is so too
    return deep | alone


def laid_on(P, face, rounds=14, log=print):
    """Our points `P` (ours, metres) with the head laid on a face. The whole of `P` is first put there by one size, turn and shift."""
    corners, shares = our_landmarks()
    names, _, _, W = B.rig_of(B.base()[0])
    n = len(corners)
    lm = lambda X: (X[corners] * shares[..., None]).sum(1)  # noqa: E731
    sure = face.sure[:n].copy()
    sure[OVAL] *= .15
    k, R, t = similar(lm(P)[:468], face.at[:468], sure[:468])
    P = P @ R.T * k + t
    log(f"ours goes there {k:.3f} times as large")
    skin = np.unique(skin_faces())
    head = np.zeros(len(P), bool)
    head[skin] = (W[:, names.index("head")] + W[:, names.index("neck03")])[skin] > .02
    inner = head & _deep()  # the bag of the mouth, the sockets, the nostrils: they follow when the outside is done
    head &= ~inner
    at = np.nonzero(head)[0]
    to = np.full(len(P), -1)
    to[at] = np.arange(len(at))
    E, _ = B.edges_of(skin_faces(), len(P))
    E = E[head[E[:, 0]] & head[E[:, 1]]]
    w = 1 / np.maximum(np.linalg.norm(P[E[:, 0]] - P[E[:, 1]], axis=1), 1e-5)
    L = coo_matrix((w, (to[E[:, 0]], to[E[:, 1]])), (len(at),) * 2).tocsr()
    d = np.asarray(L.sum(1)).ravel()
    L = diags(1 / d) @ (diags(d) - L)
    K = (L.T @ L).tocsr()
    on = np.nonzero(head[corners].all(1) & (np.arange(n) < 468))[0]
    A = coo_matrix((shares[on].ravel(), (np.repeat(np.arange(len(on)), 3), to[corners[on]].ravel())), (len(on), len(at))).tocsr()
    goal, wl = face.at[on], sure[on]
    wl = np.where(np.isin(on, LIDS["L"] + LIDS["R"]), 0, wl)  # the lids go by their rims
    rows, more = [A], []
    for s, arcs in our_rims().items():
        for (cr, sh), theirs in zip(arcs, LID_ARCS[s]):
            rows.append(coo_matrix((sh.ravel(), (np.repeat(np.arange(len(cr)), 3), to[cr].ravel())), (len(cr), len(at))).tocsr())
            more.append(along(face.at[theirs]))
    A, goal, wl = vstack(rows).tocsr(), np.concatenate([goal, *more]), np.r_[wl, np.full(sum(map(len, more)), 3.0)]
    # What of the mesh ours may be drawn to: what is seen from outside, dense enough.
    m = face.mesh
    T, _ = S.triangles(m)
    out = S.outside(m.P, T, size=600)
    N = S.normals(m.P, T)
    near = np.linalg.norm(m.P - face.at[1], axis=1) < 1.6 * face.wide
    Q, NQ, skinny = m.P[out & near], N[out & near], face.skin[out & near]
    tree = cKDTree(Q)
    eyes = {s: (face.at[LIDS[s]].mean(0), np.ptp(face.at[LIDS[s]][:, 0]) / 2) for s in "LR"}
    free = np.ones(len(at), bool)
    ears = np.isin(at, np.concatenate([v for q, v in B.parts_of_face(B.base()[0]).items() if q.startswith("ears")]))
    here = P[at].copy()
    X = here.copy()
    F = to[skin_triangles()[(head[skin_triangles()]).all(1)]]
    last = None
    for r in range(rounds):
        x = r / (rounds - 1)
        stiff, pull = 10 ** (1.2 - 3.0 * x), 0 if r < 2 else .02 + .5 * x
        c, v = X.copy(), np.zeros(len(at))
        if pull:
            NX = S.normals(X, F)
            dist, i = tree.query(X, 6)
            ok = np.einsum("nkj,nj->nk", NQ[i], NX) > .35
            j = np.where(ok, dist, np.inf).argmin(1)
            i = i[np.arange(len(i)), j]
            off = ((X - Q[i]) * NQ[i]).sum(1)
            c = X - NQ[i] * off[:, None]  # to the plane of the mesh there: it may slide along
            d = dist[np.arange(len(dist)), j]
            v = free * ok.any(1) * skinny[i] * np.exp(-(d / (face.wide * (.10 - .06 * x))) ** 2) * np.where(ears, .15, 1)
            for s, (mid, half) in eyes.items():  # the balls are none of the skin's
                v *= np.clip((np.linalg.norm((X - mid) * (1, .7, 1.25), axis=1) / half - .75) / .4, 0, 1)
        M = stiff * K + A.T @ diags(wl) @ A + pull * diags(v) + 1e-7 * diags(np.ones(len(at)))
        rhs = np.asarray(A.T @ (wl[:, None] * (goal - A @ here))) + pull * v[:, None] * (c - here)
        X = here + splu(M.tocsc()).solve(rhs)
    P0, P = P, P.copy()
    move = X - here
    P[at] = X
    fits = np.linalg.norm(A @ X - goal, axis=1)[wl > .3] / face.wide
    log(f"landmarks lie {np.median(fits) * 100:.2f} % of the face's width from theirs, skin {np.median(np.abs(off[v > .5])) / face.wide * 100:.2f} %")
    # The inside goes as a skin of soap would between its rims: nowhere further than they do.
    q = np.nonzero(inner)[0]
    E, _ = B.edges_of(skin_faces(), len(P))
    E = E[inner[E[:, 0]] & (inner | head)[E[:, 1]]]
    w = 1 / np.maximum(np.linalg.norm(P0[E[:, 0]] - P0[E[:, 1]], axis=1), 1e-5)
    G = coo_matrix((w, (E[:, 0], E[:, 1])), (len(P),) * 2).tocsr()
    G = (diags(np.asarray(G.sum(1)).ravel() + 1e-9) - G).tocsr()
    P[q] = P0[q] + splu(G[q][:, q].tocsc()).solve(-np.asarray(G[q][:, at] @ move))
    rest = np.setdiff1d(np.arange(len(P)), skin)
    d8, i8 = cKDTree(here).query(P[rest], 8)
    q = 1 / np.maximum(d8, 1e-4) ** 2
    P[rest] += (move[i8] * q[..., None]).sum(1) / q.sum(1)[:, None] * np.exp(-(d8[:, 0] / (.35 * face.wide)) ** 2)[:, None]
    return P, k


def balls_in(P, face, size=1.0, log=print):
    """Each eye's ball behind the lids: a ball that the lids' rim lies on, by what shows between them where that is round."""
    g, J = B.base()[2], B.base_joints()
    base = B.balls(B.base()[0])
    corners, shares = our_landmarks()
    P = P.copy()
    m, out = face.mesh, {}
    T, _ = S.triangles(m)
    N = S.normals(m.P, T)
    for s in "LR":
        rim = face.at[LIDS[s]]
        mine0 = (OURS(B.base()[0])[corners[LIDS[s]]] * shares[LIDS[s]][..., None]).sum(1)
        half, half0 = np.linalg.norm(rim[0] - rim[8]) / 2, np.linalg.norm(mine0[0] - mine0[8]) / 2
        c0, r0 = OURS(base[s][0]), base[s][1] * .1
        r = r0 / half0 * half * size
        mid = rim.mean(0)
        tall = np.ptp(rim[:, 2]) / 2
        r = max(r, tall * 1.12)
        # What shows between the lids.
        q = (m.P - mid) / (half, 1, max(tall, 1e-6))
        on = (np.hypot(q[:, 0], q[:, 2]) < .8) & (np.abs(m.P[:, 1] - mid[1]) < half * 1.2) & (N[:, 1] < -.2)
        c = None
        if on.sum() > 30:
            X = m.P[on]
            A = np.c_[2 * X, np.ones(len(X))]
            z, *_ = np.linalg.lstsq(A, (X ** 2).sum(1), rcond=None)
            rr = np.sqrt(max(z[3] + (z[:3] ** 2).sum(), 0))
            left = np.abs(np.linalg.norm(X - z[:3], axis=1) - rr).mean() / half
            if .8 * half < rr < 2.2 * half and left < .05 and z[1] > mid[1]:
                c, r = z[:3], rr
        if c is None:  # behind the rim, as deep as in life
            ends = (rim[0] + rim[8]) / 2
            c = np.array([mid[0], ends[1] + np.sqrt(max((1.04 * r) ** 2 - half ** 2, 0)), mid[2]])
            front = m.P[on][:, 1].min() if on.any() else mid[1] - .1 * half
            c[1] = min(max(c[1], front + .98 * r), front + 1.1 * r)
        c = np.asarray(c, float)
        k = r / r0
        for n, f in g.items():
            if n.startswith(f"helper-{s.lower()}-eye"):
                i = np.unique(f[..., 0])
                P[i] = (OURS(B.base()[0])[i] - c0) * k + c
        for n, i in J.items():
            if n.startswith((f"joint-{s.lower()}-eye", f"joint-{s.lower()}-upperlid", f"joint-{s.lower()}-lowerlid")):
                P[i] = (OURS(B.base()[0])[i] - c0) * k + c
        out[s] = c, r, half, tall
        log(f"eye {s}: a ball of {r * 1000:.1f} mm behind lids {half * 2000:.1f} wide and {tall * 2000:.1f} high")
    return P, out


def spread(P, T, to, w0=None, rounds=0):
    """Smooths values over a mesh."""
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    E = np.concatenate([E, E[:, ::-1]])
    A = coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (len(P),) * 2).tocsr()
    A = diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
    for _ in range(rounds):
        to = .5 * to + .5 * (A @ to)
    return to
