"""A generated head with our face in it: the face is a mesh of ours (lids, lips, the mouth's inside), dense, laid on the generated one point by point and
painted with its colours; the rest of the head, hair, ears, a cap, stays as the generator made it and goes along by bones and shapes next to it."""
from __future__ import annotations

import functools

import numpy as np
from scipy.ndimage import distance_transform_edt, map_coordinates
from scipy.sparse import coo_matrix, diags, identity
from scipy.sparse.csgraph import connected_components
from scipy.sparse.linalg import splu

from palladion.figures.draft import _pieces

import body as B
import seen as S
import wrap as W
from body import OURS
from people import Mesh, _find, material, picture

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


def finer(F, uv):
    """Each face in four, the new points smooth (Catmull and Clark's, the edge left as it is): a matrix from the old points to the new, the faces."""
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


def from_line(X, line):
    """How far points are from a line of points."""
    a, b = line[:-1], line[1:]
    v = b - a
    t = np.clip(((X[:, None] - a) * v).sum(2) / np.maximum((v * v).sum(1), 1e-12), 0, 1)
    return np.linalg.norm(X[:, None] - (a + t[..., None] * v), axis=2).min(1)


class Headed:
    """`person`: its `body.P` is laid on `face` already, with the balls in. Makes `.face` (ours, dense, painted) and `.gone` (what of the generated mesh
    it takes the place of)."""

    def __init__(self, person, face, levels=2, size=4096, edge_dark=.75, skin="young_caucasian_female", log=print):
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
        Q = M @ P[used]
        inner = np.asarray(M @ W._inside()[used].astype(float)) > .6
        rings = np.asarray(M @ np.clip(ring[used], 0, 12).astype(float))
        T, A = np.concatenate([G[:, :3], G[:, [0, 2, 3]]]), neighbours(G, len(Q))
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
        free = np.clip((of_rim - .012) / .03, 0, 1) * np.clip((of_lips - .006) / .02, 0, 1) * ~inner * (agree > .3) * (np.linalg.norm(there - Q, axis=1) / wide < .035)
        paint = np.clip(skinny * 1.5 + (np.abs(up) < .009), 0, 1)
        by = up * free * np.where(up < 0, 1, paint)
        lift = np.where(paint > .5, 0.0, -.006) * free * (up < .004)  # under hair ours keeps below it
        for _ in range(2):
            by, lift = .5 * by + .5 * (A @ by), .5 * lift + .5 * (A @ lift)
        edge = np.clip(1 - rings, 0, 1) * -.0012  # and at its edge it dips under
        Q = Q + n * ((by + lift + edge * ~inner) * wide)[:, None]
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
        aside = np.clip((np.abs(x) / half - .66) / .34, 0, 1.5) * inner * np.clip((of_lips - .006) / .02, 0, 1)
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
            for name in ("eyeBlink", "eyeSquint", "eyeWide", "eyeLookDown", "eyeLookUp"):
                if name + side in kk:
                    kk[name + side] = clear(Q + kk[name + side]) - Q
            if f"eyeBlink{side}.mid" in kk:
                half = Q + kk["eyeBlink" + side] / 2
                kk[f"eyeBlink{side}.mid"] = clear(half) - half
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
        cut |= (eyed(mid[idx], .02 * wide) < 1.6) & (deep > 1.2) & (over < .05) & (dist < .08)  # nothing of the generated lids stays before ours
        cut |= dark & (eyed(mid[idx], .02 * wide) < 1.35) & (dist < .12) & (deep > .5)  # painted and modelled lashes
        # Hair over the forehead stays, or its edge is torn: it lies before our skin there.
        cut &= ~((face.skin[FT[idx]].mean(1) < .35) & (mid[idx, 2] > np.concatenate(brows)[:, 2].max() + .03 * wide) & (over_brow > .07) & (over > -.002))
        for c0, r in B.balls(person.body.P).values():
            cut |= (np.linalg.norm(mid[idx] - OURS(c0), axis=1) < 1.05 * r * .1) & (deep > .5)
        self.gone = np.zeros(len(FT), bool)
        self.gone[idx[cut]] = True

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
