"""A generated head with our face in it: the face is a mesh of ours (lids, lips, the mouth's inside), dense, laid on the generated one point by point and
painted with its colours; the rest of the head, hair, ears, a cap, stays as the generator made it and goes along by bones and shapes next to it."""
from __future__ import annotations

import functools

import numpy as np
from scipy.ndimage import distance_transform_edt, map_coordinates
from scipy.sparse import coo_matrix, diags, identity
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

from palladion.figures.draft import _pieces

import body as B
import seen as S
import wrap as W
from body import OURS
from people import Mesh, _find, material, picture

W_EASE = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731
BROWS = (([70, 63, 105, 66, 107], [46, 53, 52, 65, 55]), ([300, 293, 334, 296, 336], [276, 283, 282, 295, 285]))  # upper and lower edge
LIPS_IN = [78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 415, 310, 311, 312, 13, 82, 81, 80, 191]


def _in_polygon(x, y, poly):
    inside, j = np.zeros(len(x), bool), len(poly) - 1
    for i in range(len(poly)):
        (xi, yi), (xj, yj) = poly[i], poly[j]
        inside ^= ((yi > y) != (yj > y)) & (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi)
        j = i
    return inside


@functools.lru_cache(None)
def our_part(size=.985):
    """The faces of our skin that take the place of the generated ones, and how many rings from the edge each of our points lies."""
    P, F = OURS(B.base()[0]), W.skin_faces()
    c, s = W.our_landmarks()
    L = (P[c] * s[..., None]).sum(1)
    N = S.normals(P, W.skin_triangles())
    mid = L[W.OVAL].mean(0)
    flat = lambda k: _in_polygon(P[:, 0], P[:, 2], (L[W.OVAL][:, [0, 2]] - mid[[0, 2]]) * k + mid[[0, 2]])  # noqa: E731
    skin = np.zeros(len(P), bool)
    skin[np.unique(F)] = True
    inner = W._inside()
    front = P[:, 1] < L[[234, 454], 1].max() + .01
    on = skin & flat(size) & (inner | (front & (flat(.8) & (N[:, 1] < .5) | (N[:, 1] < -.12))))
    names, _, _, D = B.rig_of(B.base()[0])
    on &= D[:, names.index("head")] + D[:, names.index("neck03")] > .5
    keep = on[F].all(1)
    f = F[keep]
    _, of = connected_components(coo_matrix((np.ones(3 * len(f)), (f[:, :3].ravel(), f[:, 1:].ravel())), (len(P),) * 2), directed=False)
    keep &= of[F[:, 0]] == np.bincount(of[f[:, 0]]).argmax()
    whole, F = F, F[keep]
    E = np.sort(np.concatenate([F[:, [i, (i + 1) % 4]] for i in range(4)]), 1)
    E, times = np.unique(E[E[:, 0] != E[:, 1]], axis=0, return_counts=True)
    ring = np.full(len(P), 99)
    ring[np.setdiff1d(np.arange(len(P)), F)] = -1
    ring[E[times == 1].ravel()] = 0
    for r in range(1, 12):
        a = np.concatenate([E[ring[E[:, 0]] == r - 1, 1], E[ring[E[:, 1]] == r - 1, 0]])
        ring[a[ring[a] > r]] = r
    behind, socket = W.sockets()
    keep &= ~(socket & ~behind)[whole].any(1)  # the ball fills the place behind the lids
    return keep, ring


def finer(F, uv, smooth=True):
    """Each face in four, the new points smooth (Catmull and Clark's, the edge left as it is; or only in the middle): a matrix from the old points to the
    new, the faces."""
    n = F.max() + 1
    E = np.concatenate([np.stack([F[:, i], F[:, (i + 1) % 4]], 1) for i in range(4)])
    U, back, times = np.unique(np.sort(E, 1), axis=0, return_inverse=True, return_counts=True)
    back = back.reshape(4, -1).T + n
    mid = n + len(U) + np.arange(len(F))
    rows = np.concatenate([np.arange(n), np.repeat(n + np.arange(len(U)), 2), np.repeat(mid, 4)])
    cols, vals = np.concatenate([np.arange(n), U.ravel(), F.ravel()]), np.concatenate([np.ones(n), np.full(2 * len(U), .5), np.full(4 * len(F), .25)])
    m = n + len(U) + len(F)
    M = coo_matrix((vals, (rows, cols)), (m, n)).tocsr()
    G = np.concatenate([np.stack([F[:, i], back[:, i], mid, back[:, i - 1]], 1) for i in range(4)])
    cen = uv.mean(1)
    new = np.concatenate([np.stack([uv[:, i], (uv[:, i] + uv[:, (i + 1) % 4]) / 2, cen, (uv[:, i] + uv[:, i - 1]) / 2], 1) for i in range(4)])
    if not smooth:
        return M, G, new
    k = np.bincount(G.ravel(), minlength=m)
    A = coo_matrix((np.ones(G.size), (G.ravel(), np.repeat(np.arange(len(G)), 4))), (m, len(G))).tocsr()
    A = diags(1 / np.maximum(k, 1)) @ A @ (A.T / 4)
    edge = np.zeros(m, bool)
    rim = np.nonzero(times == 1)[0]
    edge[U[rim].ravel()] = edge[n + rim] = True
    w = np.where(edge | (k == 0), 0, 4 / np.maximum(k, 1))
    return ((identity(m) + diags(w) @ (A - identity(m))) @ M).tocsr(), G, new


def neighbours(F, n):
    E = np.concatenate([F[:, [i, (i + 1) % F.shape[1]]] for i in range(F.shape[1])])
    E = np.unique(np.sort(E[E[:, 0] != E[:, 1]], 1), axis=0)
    E = np.concatenate([E, E[:, ::-1]])
    A = coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (n, n)).tocsr()
    return diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A


def filled(X, bad, A):
    """Values where `bad` is, as a skin of soap hangs between those round it."""
    q, X = np.nonzero(bad)[0], X.copy()
    if len(q):
        G = (identity(len(X)) * 1.0001 - A).tocsr()
        X[q] = 0
        X[q] = splu(G[q][:, q].tocsc()).solve(-np.asarray(G[q] @ X))
    return X


def unfolded(X, T, A, may, rounds=4):
    """Skin that was laid in a fold drawn flat, where it `may`: a fold's triangles look another way than those round it."""
    n = 0
    for _ in range(rounds):
        N = S.normals(X, T)
        M = N
        for _ in range(12):
            M = A @ M
        f = np.cross(X[T[:, 1]] - X[T[:, 0]], X[T[:, 2]] - X[T[:, 0]])
        m = M[T].sum(1)
        turned = (f * m).sum(1) < -.1 * np.linalg.norm(f, axis=1) * np.linalg.norm(m, axis=1)
        bad = np.zeros(len(X), bool)
        bad[T[turned]] = True
        bad &= may
        n = max(n, bad.sum())
        if bad.sum() < 3:
            break
        bad = (A @ bad.astype(float) > 0) & may
        X = filled(X, bad, A)
    return X, n


def from_line(X, line):
    """How far points are from a line of points."""
    a, b = line[:-1], line[1:]
    v = b - a
    t = np.clip(((X[:, None] - a) * v).sum(2) / np.maximum((v * v).sum(1), 1e-12), 0, 1)
    return np.linalg.norm(X[:, None] - (a + t[..., None] * v), axis=2).min(1)


class Headed:
    """`person`: its `body.P` is laid on `face` already, with the balls in. Makes `.face` (ours, dense, painted) and `.gone` (what of the generated mesh
    it takes the place of). `lids_of`: how the lids move, given their rims; `lids`: those of the coarse one."""

    def __init__(self, person, face, lids_of, lids, levels=2, size=4096, edge_dark=.75, skin="young_caucasian_female", log=print):
        P, keys = OURS(person.body.P), person.shapes
        names, _, _, D = person.rig
        m, wide = face.mesh, face.wide
        keep, ring = our_part()
        F, uv = W.skin_faces()[keep], B.base()[1][B.base()[2]["body"][keep][..., 1]]
        used, G = np.unique(F, return_inverse=True)
        G, M = G.reshape(F.shape), identity(len(used)).tocsr()
        for _ in range(levels):
            s, G, uv = finer(G, uv)
            M = s @ M
        Q = Q0 = M @ P[used]
        inner = np.asarray(M @ W._inside()[used].astype(float)) > .6
        rings = np.asarray(M @ np.clip(ring[used], 0, 12).astype(float))
        T = np.concatenate([G[:, :3], G[:, [0, 2, 3]]])
        rims = {s: np.concatenate([(P[c] * w[..., None]).sum(1) for c, w in arcs]) for s, arcs in W.our_rims().items()}
        eyes = [((rim.max(0) + rim.min(0)) / 2, np.ptp(rim, axis=0) / 2) for rim in rims.values()]

        def eyed(X, more=0.0):
            """1 on the rim of a lid, less between the lids, more away from them."""
            return np.min([np.linalg.norm((X - mid)[:, [0, 2]] / (half[0] + more, half[2] + more), axis=1) + 9 * (np.abs(X[:, 1] - mid[1]) > 1.6 * half[0]) for mid, half in eyes], 0)
        of_rim = np.min([from_line(Q, np.concatenate([rim[:25], rim[:24:-1], rim[:1]])) for rim in rims.values()], 0) / wide
        of_lips = from_line(Q, face.at[LIPS_IN + LIPS_IN[:1]]) / wide
        # The mesh round ours: where it lies, what is paint on the skin and what stands over it.
        TM, UM = S.triangles(m)
        seen = S.outside(m.P, TM, size=600)
        ok = seen[TM].any(1) & (np.linalg.norm(m.P[TM].mean(1) - face.at[1], axis=1) < 2 * wide)
        TM, UM, NM = TM[ok], UM[ok], S.normals(m.P, TM)
        c, s = W.nearest(m.P, TM, Q, 16)
        there, n = (m.P[c] * s[..., None]).sum(1), S.normals(Q, T)
        up = ((there - Q) * n).sum(1) / wide
        agree = np.einsum("ni,ni->n", (NM[c] * s[..., None]).sum(1), n)
        skinny = (face.skin[c] * s).sum(1)
        ramp = np.clip((of_rim - .012) / .03, 0, 1) * np.clip((of_lips - .006) / .02, 0, 1) * ~inner
        A = neighbours(G, len(Q))
        ok = (agree > .3) & (np.linalg.norm(there - Q, axis=1) / wide < .035)
        ok &= A @ ok.astype(float) > .7
        free = ramp * ok
        paint = np.clip(skinny * 1.5 + (np.abs(up) < .009), 0, 1)
        # Where the two can't be laid on each other (a lash modelled as a wedge), ours goes over from one side to the other without a step.
        by = ramp * filled(up * np.where(up < 0, 1, paint) * (ramp > 0), (ramp > 0) & ~ok, A)
        lift = np.where(paint > .5, 0.0, -.006) * free * (up < .004)  # under hair ours keeps below it
        # Round the eyes a generator models lashes, wedges and folds: there ours takes the large shape only and keeps its own small one.
        calm, soft = by, W_EASE((.13 - of_rim) / .05)
        for _ in range(40):
            calm = .3 * calm + .7 * (A @ calm)
        by = by * (1 - soft) + np.clip(calm, -.012, .006) * soft
        for _ in range(2):
            by, lift = .5 * by + .5 * (A @ by), .5 * lift + .5 * (A @ lift)
        Q = Q + n * ((by + lift) * wide)[:, None]
        Q = self._eyes_anew(Q, M @ OURS(B.base()[0])[used], P, A, inner, wide)
        # At its edge it dips under the generated skin or hair, wherever that is.
        rim = np.nonzero((rings < 1.6) & ~inner)[0]
        c_, s_ = W.nearest(m.P, TM, Q[rim], 16)
        to = ((m.P[c_] - .0014 * wide * NM[c_]) * s_[..., None]).sum(1)
        Q[rim] += (to - Q[rim]) * (W_EASE((1.6 - rings[rim]) / 1.6) * (np.linalg.norm(to - Q[rim], axis=1) < .09 * wide))[:, None]
        log(f"ours is {len(G)} faces, {np.abs(up[(free > .9) & (skinny > .8)]).mean() * wide * 1000:.2f} mm from the mesh before its last fit")
        # -- colours
        MU = self._layout(uv, inner, G)
        V = np.concatenate([MU * size, np.ones((*MU.shape[:2], 1))], 2).reshape(-1, 3)
        four, flat = np.arange(len(V)).reshape(-1, 4), G.ravel()
        TT = np.concatenate([four[:, :3], four[:, [0, 2, 3]]])
        t, at, share = _pieces(V, TT, size, size)
        mix = lambda X: (X[flat[TT[t]]] * (share[..., None] if X.ndim > 1 else share)).sum(1)  # noqa: E731
        X = mix(Q)
        cs = [W.nearest_of(m.P, TM, X[i:i + 200000]) for i in range(0, len(X), 200000)]
        tri, sh = np.concatenate([x[0] for x in cs]), np.concatenate([x[1] for x in cs])
        im = m.pictures[m.look["picture"]]
        col = S.looked_up(im, (UM[tri] * sh[..., None]).sum(1)) / 255
        tv, sv = W.nearest_of(m.P, TM, Q)
        own = S.looked_up(im, (UM[tv] * sv[..., None]).sum(1)) / 255
        bad = np.clip(1.6 - of_rim / .022, 0, 1) + (eyed(Q) < 1.0) + np.clip(1.5 - of_lips / .009, 0, 1) + inner
        lashes = np.clip(2.0 - eyed(Q, .02 * wide), 0, 1) * (own.mean(1) < .45)
        lashes = np.maximum(lashes, np.clip(2.0 - eyed(Q, .02 * wide), 0, 1) * np.clip(1.8 - 2 * (face.skin[TM[tv]] * sv).sum(1), 0, 1))  # and the white of its eyes
        for _ in range(3):
            lashes = np.maximum(lashes, .9 * (A @ lashes))
        bad = np.clip(bad + lashes, 0, 1)
        smooth = filled(own, bad > .02, A)
        theirs = picture(material(_find("mhmat", skin))["folder"] / material(_find("mhmat", skin))["diffuseTexture"]) if isinstance(skin, str) else skin
        look = S.looked_up(theirs, (uv.reshape(-1, 2)[TT[t]] * share[..., None]).sum(1)) / 255
        cheek = np.isin(flat, np.nonzero((of_rim > .12) & (of_lips > .12) & ~inner)[0])
        ratio = np.clip(look / np.median(S.looked_up(theirs, uv.reshape(-1, 2)[cheek]) / 255, 0), np.where(mix((of_rim < .2).astype(float))[:, None] > .5, .62, .35), 1.25)
        b = mix(bad)[:, None]
        col = col * (1 - b) + b * np.clip(mix(smooth) * ratio, 0, 1)
        brows = [(face.at[a] + face.at[b]) / 2 for a, b in BROWS]
        brows = [np.concatenate([[b[0] + (b[0] - b[1])], b]) for b in brows]  # its tail goes further than the detector's last point
        # A brow stands before the skin, and what looks down of it a generator leaves pale: it is painted as one sees it from in front.
        brow = np.min([from_line(Q, b) for b in brows], 0) / wide
        k = mix(np.clip((.085 - brow) / .03, 0, 1) * (of_rim > .012))
        if (k > .02).any():
            mid_ = np.concatenate(brows).mean(0)
            v = S.View([m], mid_, 1.25 * wide, size=1500, light=0)
            on = np.nonzero(k > .02)[0]
            px = v.pixels(X[on])
            seen = np.stack([map_coordinates(v.picture[..., i].astype(float), [px[:, 1] - .5, px[:, 0] - .5], order=1, mode="nearest") for i in range(3)], 1) / 255
            col[on] = col[on] * (1 - k[on, None]) + seen * k[on, None]
        # The edge of the lids, dark as lashes make it from a step away.
        over, under = (np.min([from_line(Q, rim[i]) for rim in rims.values()], 0) / wide for i in (slice(0, 25), slice(25, 50)))
        line = np.maximum(np.exp(-(over / .0085) ** 2), .38 * np.exp(-(under / .006) ** 2)) * (eyed(Q) < 1.5)
        for c0, _ in B.balls(person.body.P).values():  # not on the lids' lining: a fold of it would show as a dark splinter
            v_ = Q - OURS(c0)
            line = line * np.where((np.linalg.norm(v_, axis=1) < .3 * wide) & (np.einsum("ni,ni->n", S.normals(Q, T), v_) < 0), 0, 1)
        col = col * (1 - edge_dark * mix(line)[:, None] * (1, 1.05, 1.08))
        out, k = np.stack([np.bincount(at, col[:, i], size * size) for i in range(3)], 1), np.bincount(at, minlength=size * size)
        out = (out / np.maximum(k, 1)[:, None]).reshape(size, size, 3)
        i, j = distance_transform_edt((k == 0).reshape(size, size), return_distances=False, return_indices=True)
        skin_picture = (np.clip(out[i, j], 0, 1) * 255 + .5).astype(np.uint8)
        # -- ours as a mesh
        # A smile draws the cheeks back over the mouth's inside, which stays: at its corners that lies further in and deeper, or it comes out there.
        corner = face.at[[61, 291]]
        mid_, half = corner[:, 0].mean(), np.ptp(corner[:, 0]) / 2
        x = Q[:, 0] - mid_
        aside = np.clip((np.abs(x) / half - .66) / .34, 0, 1.5) * (inner & (Q[:, 2] < face.at[1][2])) * np.clip((of_lips - .006) / .02, 0, 1)
        Q = Q + np.stack([-.5 * np.sign(x) * np.maximum(np.abs(x) - .66 * half, 0) * (aside > 0) * np.minimum(aside * 4, 1), .035 * wide * aside, 0 * x], 1)
        DW = np.asarray(M @ D[used])
        kk = {k: np.asarray(M @ OURS(d[used])) for k, d in keys.items()}
        kk = {k: np.where(np.linalg.norm(d, axis=1, keepdims=True) > 1e-6, d, 0) for k, d in kk.items() if np.abs(d).max() > 1e-5}
        for s, (c0, r) in B.balls(person.body.P).items():  # what is dense keeps outside of the ball too
            side, c0, r = "Left" if s == "L" else "Right", OURS(c0), r * .1
            near = (np.linalg.norm(Q - c0, axis=1) < 1.7 * r) & (Q[:, 1] < c0[1] - .1 * r)

            def clear(Y, k=np.asarray(M @ W.over_ball()[used]) - .004):
                v = Y - c0
                d = np.linalg.norm(v, axis=1)
                go = near & (d < k * r) & (Y[:, 1] < c0[1])
                return np.where(go[:, None], c0 + v * (k * r / np.maximum(d, 1e-9))[:, None], Y)
            Q = clear(Q)
            if "eyeSquint" + side in kk:
                kk["eyeSquint" + side] = clear(Q + kk["eyeSquint" + side]) - Q
        front = T[~inner[T].any(1)]
        lining = np.asarray(M @ W.lining()[used].astype(float))
        front = front[lining[front].max(1) < .5]
        may = ~inner & (lining < .5) & (eyed(Q) < 2.4)
        flat, folds = unfolded(Q, front, A, may & (of_rim > .012))
        d = flat - Q
        far = np.linalg.norm(d, axis=1)
        log(f"{folds} points of folds by the eyes drawn flat, by {far.max() * 1000:.1f} mm at most")
        Q = Q + d * np.minimum(1, .03 * wide / np.maximum(far, 1e-9))[:, None]
        c_, s_ = W.nearest_of(Q0, front, np.concatenate([(P[c] * w[..., None]).sum(1) for s in "LR" for c, w in W.our_rims()[s]]))
        on = lambda X: (X[front[c_]] * s_[..., None]).sum(1).reshape(2, 2, -1, 3)  # noqa: E731
        lines = on(Q)
        moves = lids_of({s: list(lines[i]) for i, s in enumerate("LR")})
        least = np.asarray(M @ W.over_ball()[used])
        for side, s in (("Left", "L"), ("Right", "R")):
            by = lambda a, lower=1.0: moves[s].moved(Q, a, least, lining, lower) - Q  # noqa: B023, E731
            one, half_ = (unfolded(Q + by(x), front, A, may & (of_rim > .006), 2)[0] - Q for x in (1, .5))
            kk["eyeBlink" + side] = one
            kk[f"eyeBlink{side}.mid"] = half_ - one / 2
            t, h_, _ = moves[s].polar(Q)
            under = np.interp(t, moves[s].t, (moves[s].hu + moves[s].hl) / 2) > h_
            for n, a in lids[s].part.items():
                if n + side in kk:
                    kk[n + side] = by(a, 0) + kk[n + side] * under[:, None]
        # Of what lies behind a lid only its thickness is kept: the ball fills the place, and a pouch made for a man's eye comes out beside a drawn one.
        plain = M @ OURS(B.base()[0])[used]
        behind, bad = (inner | (lining > .3) | (S.normals(plain, T)[:, 1] > .1)), np.zeros(len(Q), bool)
        for s, arcs in W.our_rims().items():
            loop = [(OURS(B.base()[0])[c] * w[..., None]).sum(1) for c, w in arcs]
            c0, r = B.balls(B.base()[0])[s]
            near = np.nonzero(behind & (np.linalg.norm(plain - OURS(c0), axis=1) < .3 * r))[0]
            far = from_line(plain[near], np.concatenate([loop[0], loop[1][::-1], loop[0][:1]]))
            sheet = front[~behind[front].any(1)]
            tp, sp = W.nearest_of(Q, sheet, Q[near])
            over = ((Q[near] - (Q[sheet[tp]] * sp[..., None]).sum(1)) * (S.normals(Q, sheet)[sheet[tp]] * sp[..., None]).sum(1)).sum(1)
            bad[near[(far > .022 * r) | (far > .004 * r) & (over > -.0004 * wide)]] = True
        G, MU = G[~bad[G].any(1)], MU[~bad[G].any(1)]
        self.rims, on_rims = {s: lines[i, 0] for i, s in enumerate("LR")}, {k: on(d) for k, d in kk.items()}
        self.rims_go = {s: {k: d[i, 0] for k, d in on_rims.items()} for i, s in enumerate("LR")}
        self.face = Mesh(Q, G, MU, {n: DW[:, i] for i, n in enumerate(names) if DW[:, i].max() > 1e-3}, kk, dict(rough=.5, picture="skin"), {"skin": skin_picture}, divide=0)
        # -- what of the generated mesh goes
        FT, n = m.F[:, :3], S.normals(Q, T)
        mid = m.P[FT].mean(1)
        idx = np.nonzero(np.linalg.norm(mid - face.at[1], axis=1) < 1.6 * wide)[0]
        tq, sq = W.nearest_of(Q, T, mid[idx])
        at_q, nq = (Q[T[tq]] * sq[..., None]).sum(1), (n[T[tq]] * sq[..., None]).sum(1)
        over, dist = ((mid[idx] - at_q) * nq).sum(1) / wide, np.linalg.norm(mid[idx] - at_q, axis=1) / wide
        deep = (rings[T[tq]] * sq).sum(1)
        within = (inner[T[tq]] * sq).sum(1) > .5
        cut = (deep > 1.2) & (over < .008) & (dist < .12) & ~within | within & (dist < .045)
        cut |= (deep > 1.2) & (eyed(mid[idx], .015 * wide) < 1.15) & (dist < .12)
        cut |= (deep > 2) & ((of_lips[T[tq]] * sq).sum(1) < .05) & (over < .02) & (dist < .12)
        over_brow = np.min([from_line(mid[idx], b) for b in brows], 0) / wide
        cut |= (over_brow < .05) & (deep > .2) & (over < .035) & (over > np.where(deep > 1.2, -1, .001)) & (dist < .06) & ~within  # a modelled brow: ours is painted and moves
        dark = face.colours[FT[idx]].mean(1)
        dark = dark.mean(1) < .72 * np.median(face.colours[c.ravel()].mean(1)[(of_rim[:, None] > .1).repeat(3, 1).ravel() & (skinny[:, None] > .8).repeat(3, 1).ravel()])
        cut |= (eyed(mid[idx], .02 * wide) < 2.0) & (deep > .5) & (over < .05) & (dist < .08)  # nothing of the generated lids stays before ours
        cut |= (eyed(mid[idx], .02 * wide) < 1.6) & (dist < .12) & (over > -.03)  # ours is there, whatever stands over it
        cut |= dark & (eyed(mid[idx], .02 * wide) < 1.35) & (dist < .12) & (deep > .5)  # painted and modelled lashes
        cut |= dark & (eyed(mid[idx], .02 * wide) < 1.7) & (over < .03) & (dist < .05) & (deep > 1.2)
        # Hair over the forehead stays, or its edge is torn: it lies before our skin there.
        lab_ = W._lab(face.colours[FT[idx]].mean(1))
        plain_ = np.median(lab_[(deep > 2) & (over_brow > .07) & (face.skin[FT[idx]].mean(1) > .8)], 0)
        cut &= ~((np.linalg.norm((lab_ - plain_) / (1.6, 1, 1), axis=1) > 20) & (mid[idx, 2] > np.concatenate(brows)[:, 2].max() + .03 * wide) & (over_brow > .07) & (over > -.002))
        for c0, r in B.balls(person.body.P).values():
            cut |= (np.linalg.norm(mid[idx] - OURS(c0), axis=1) < 1.05 * r * .1) & (deep > .5)
        self.gone = np.zeros(len(FT), bool)
        self.gone[idx[cut]] = True
        self.wide, self.skin, self.inner, self.lining = wide, T[~inner[T].any(1)], inner, lining
        self.rest = self._dived(m, FT)

    @staticmethod
    def _eyes_anew(Q, plain, P, A, inner, wide):
        """The skin round the eyes with the small shape of our own lids, bent onto the generated rim and the skin round it: a generator models lashes and
        folds there that no lid can move with. `plain`: the same points on the body as it is made."""
        from scipy.ndimage import gaussian_filter1d

        P0, Q = OURS(B.base()[0]), Q.copy()
        for arcs in W.our_rims().values():
            a, b = ([(X[c] * w[..., None]).sum(1) for c, w in arcs] for X in (P0, P))
            b = [np.concatenate([x[:1], gaussian_filter1d(x, 1.6, axis=0, mode="nearest")[1:-1], x[-1:]]) for x in b]
            for k in (0, -1):
                b[0][k] = b[1][k] = (b[0][k] + b[1][k]) / 2
            a_, b_ = np.concatenate(a), np.concatenate(b)
            ca, cb, size = a_.mean(0), b_.mean(0), np.ptp(b_[:, 0]) / np.ptp(a_[:, 0])
            X, Y = a_ - ca, b_ - cb
            ridge = .02 * np.trace(X.T @ X)
            L = np.linalg.solve(X.T @ X + ridge * np.eye(3), X.T @ Y + ridge * size * np.eye(3))
            laid = (plain - ca) @ L + cb
            half = np.ptp(a_, axis=0) / 2
            off = (plain - (a_.max(0) + a_.min(0)) / 2) / half[0]
            e = np.hypot(off[:, 0], off[:, 2] * min(half[0] / half[2], 1.7) * .9)
            free = (e < 1.75) & (np.abs(off[:, 1]) < 2.6)
            near = np.nonzero(free & (e < 1.4))[0]
            far, to = np.full(len(near), np.inf), np.zeros((len(near), 3))
            for p, q in zip(a, b):  # what lies on the rim goes where the rim goes
                v = p[1:] - p[:-1]
                t = np.clip(((plain[near, None] - p[:-1]) * v).sum(2) / np.maximum((v * v).sum(1), 1e-12), 0, 1)
                d = np.linalg.norm(plain[near, None] - (p[:-1] + t[..., None] * v), axis=2)
                k = d.argmin(1)
                r = np.arange(len(near))
                on, by = p[k] + t[r, k, None] * v[k], q[k] + t[r, k, None] * (q[k + 1] - q[k])
                better = d[r, k] < far
                far = np.where(better, d[r, k], far)
                to[better] = (by - ((on - ca) @ L + cb))[better]
            rim = near[far < .035 * half[0]]
            R = Q - laid
            R[rim] = to[far < .035 * half[0]]
            held = np.zeros(len(Q), bool)
            held[rim] = True
            new = laid + filled(R, free & ~held, A)
            Q[free] = new[free]
            band = free & (e > 1.35) & ~inner
            for _ in range(8):
                Q[band] = (.5 * Q + .5 * (A @ Q))[band]
        return Q

    def _dived(self, m, FT):
        """The generated mesh without what goes, its new edge led under our skin, so that neither stands over the other as a rim with a shadow."""
        kept, wide, Q = FT[~self.gone], self.wide, self.face.P
        edges = lambda F: np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1)  # noqa: E731
        (E, a), (A, b) = (np.unique(edges(F), axis=0, return_counts=True) for F in (kept, FT))
        n = len(m.P)
        old = (A @ (n, 1))[b == 1]
        rim = np.unique(E[(a == 1) & ~np.isin(E @ (n, 1), old)])
        t, s = W.nearest_of(Q, self.skin, m.P[rim])
        N = S.normals(Q, self.skin)
        to = ((Q[self.skin[t]] - .0016 * wide * N[self.skin[t]]) * s[..., None]).sum(1)
        by = np.zeros((n, 3))
        near = np.linalg.norm(to - m.P[rim], axis=1) < .07 * wide
        by[rim[near]] = (to - m.P[rim])[near]
        far = np.linalg.norm(m.P[E[:, 0]] - m.P[E[:, 1]], axis=1) + 1e-9
        d, _, of = dijkstra(coo_matrix((np.r_[far, far], (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (n, n)).tocsr(), indices=rim, limit=.12 * wide, min_only=True, return_predecessors=True)
        ok = np.isfinite(d) & (of >= 0)
        go = by[np.where(ok, of, 0)]
        w = np.where(ok, W_EASE(1 - np.where(ok, d, 0) / (.012 * wide + 2.2 * np.linalg.norm(go, axis=1))), 0)
        P = m.P + w[:, None] * go
        _, of = connected_components(coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (n, n)), directed=False)
        self.gone |= np.bincount(of[kept[:, 0]], minlength=n)[of[FT[:, 0]]] < 60  # shards
        used, F = np.unique(m.F[~self.gone], return_inverse=True)
        return Mesh(P[used], F.reshape(-1, m.F.shape[1]), m.uv[~self.gone], {k: v[used] for k, v in m.W.items()}, {}, m.look, m.pictures, m.divide)

    def tucked(self):
        """The inner side of the lids led back behind the outer one, where the pose at rest lets it out: it shows as dark chips on the rim."""
        Q, inside = self.face.P, self.lining >= .5
        sheet = self.skin[~inside[self.skin].any(1)]
        E = np.sort(np.concatenate([sheet[:, [0, 1]], sheet[:, [1, 2]], sheet[:, [2, 0]]]), 1)
        E, many = np.unique(E, axis=0, return_counts=True)
        i = np.nonzero(inside)[0]
        to_rim = cKDTree(Q[E[many == 1]].reshape(-1, 3)).query(Q[i])[0]
        t, s = W.nearest_of(Q, sheet, Q[i])
        N = S.normals(Q, sheet)
        at, n = ((X[sheet[t]] * s[..., None]).sum(1) for X in (Q, N))
        over = ((Q[i] - at) * n).sum(1) + np.minimum(.0035 * self.wide, .4 * to_rim)
        go = np.where(np.linalg.norm(Q[i] - at, axis=1) < .03 * self.wide, np.clip(over, 0, .012 * self.wide), 0)
        self.face.P = Q.copy()
        self.face.P[i] -= go[:, None] * n

    def edge(self, X):
        """How far places are from our skin's own edge, where the head goes on."""
        E = np.sort(np.concatenate([self.skin[:, [0, 1]], self.skin[:, [1, 2]], self.skin[:, [2, 0]]]), 1)
        E, many = np.unique(E, axis=0, return_counts=True)
        P = self.face.P[E[many == 1]]
        return cKDTree(np.concatenate([P[:, 0], P.mean(1), P[:, 1]])).query(X, workers=8)[0]

    def joined(self, m):
        """Bones and shapes of a mesh made our skin's own where it lies on or under that, so that the two part nowhere."""
        i = np.nonzero(np.linalg.norm(m.P - self.face.P.mean(0), axis=1) < 1.4 * self.wide)[0]
        Q = self.face.P
        t, s = W.nearest_of(Q, self.skin, m.P[i])
        at = self.skin[t]
        w = W_EASE((.030 - np.linalg.norm((Q[at] * s[..., None]).sum(1) - m.P[i], axis=1) / self.wide) / .022)
        i, at, s, w = i[w > 0], at[w > 0], s[w > 0], w[w > 0]
        for mine, theirs in ((m.keys, self.face.keys), (m.W, self.face.W)):
            for k in {*mine, *theirs}:
                if k.endswith(".mid"):
                    continue
                X = mine[k].copy() if k in mine else np.zeros((len(m.P), *next(iter(theirs.values())).shape[1:]))
                Y = (theirs[k][at] * (s if theirs[k].ndim == 1 else s[..., None])).sum(1) if k in theirs else 0 * X[i]
                X[i] += (Y - X[i]) * (w if X.ndim == 1 else w[:, None])
                if k in mine or np.abs(X).max() > 1e-4:
                    mine[k] = X

    def _layout(self, uv, inner, G):
        """Where each corner lies in the face's own picture: what is seen fills it, what lies inside gets a strip at its side."""
        deep = inner[G].all(1)
        lo, hi = (np.percentile(uv[~deep].reshape(-1, 2), x, axis=0) for x in (1, 99))
        lo, hi = lo - (hi - lo) * .06, hi + (hi - lo) * .06
        c = uv.mean(1)
        side = deep | ((c < lo) | (c > hi)).any(1)
        a = (uv - lo) / (hi - lo) * (.93, .99) + (.0, .005)
        l2, h2 = uv[side].reshape(-1, 2).min(0), uv[side].reshape(-1, 2).max(0)
        b = (uv - l2) / np.maximum(h2 - l2, 1e-6) * (.055, .98) + (.94, .01)
        return np.where(side[:, None, None], b, np.clip(a, 0, (.932, .998)))
