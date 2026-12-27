"""One closed skin from crown to toe under everything, and of the generated meshes only what is grown or worn: hair, a beard, clothes, a helmet.

A generator's skin is a shell of many pieces, with a neck that ends in a collar and a forearm that ends at the hand put in its place; each such end is
a crack as soon as something bends. Here the whole of our body is laid onto the generated skin, face, ears, neck, arms and hands as one mesh, and what
the generated meshes had of skin goes. What stays lies over a closed surface: its borders may be of any shape, nothing opens under them."""
from __future__ import annotations

import functools

import numpy as np
from scipy.ndimage import distance_transform_edt
from scipy.sparse import coo_matrix, identity
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

import body as B
import paint
import relief
import seen as S
import wrap as W
from headed import filled, finer, neighbours, our_part
from palladion.figures.draft import _pieces
from people import Mesh

ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731
unit = relief.unit


@functools.lru_cache(None)
def grid(levels=2):
    """Our whole skin in small faces: `used`, the old points; the matrix from them to the new ones; the faces and their places in MakeHuman's own
    picture; which of the new points each point of `Headed.face` is; and which faces are the face's."""
    F, uv = W.skin_faces(), B.base()[1][B.base()[2]["body"][..., 1]]
    behind, socket = W.sockets()
    R = np.random.default_rng(5).random((len(B.base()[0]), 3))  # a name for each point that its middle places inherit

    def made(keep):
        used, G = np.unique(F[keep], return_inverse=True)
        G, M, L, q, of = G.reshape(-1, 4), identity(len(used)).tocsr(), identity(len(used)).tocsr(), uv[keep], np.nonzero(keep)[0]
        for _ in range(levels):
            L = finer(G, q, smooth=False)[0] @ L
            m, G, q = finer(G, q)
            M, of = m @ M, np.tile(of, 4)
        return used, M, L @ R[used], G, q, of
    used, M, name, G, q, of = made(~(socket & ~behind)[F].any(1))
    face = our_part()[0]
    d, at = cKDTree(name).query(made(face)[2])
    assert d.max() < 1e-9
    return used, M, G, q, at, face[of]


@functools.lru_cache(None)
def ears():
    """How much each of our points is of an ear, by side: those that MakeHuman's own shapes of ears move."""
    out = {}
    for s in "LR":
        w = np.zeros(len(B.base()[0]))
        for n in ("scale-incr", "scale-vert-incr", "wing-incr", "shape-round"):
            i, d = B.target(f"mpfb2/targets/ears/{s.lower()}-ear-{n}.target.gz")
            if len(i):
                w[i] = np.maximum(w[i], np.linalg.norm(d, axis=1) / max(np.linalg.norm(d, axis=1).max(), 1e-9))
        out[s] = w
    return out


def laid(m, X, N, most):
    """Next to each place, the place on a mesh that looks the same way: where, which triangle, its shares, and whether it is nearer than `most`."""
    t, s = relief.across(m, X, N)
    there = (m.P[S.triangles(m)[0][t]] * s[..., None]).sum(1)
    return there, t, s, np.linalg.norm(there - X, axis=1) < most


def some(m, on):
    """A mesh of some of its triangles, its points as they are."""
    T, uv = S.triangles(m)
    T, uv = T[on], uv[on]
    return Mesh(m.P, np.c_[T, T[:, 2]], np.concatenate([uv, uv[:, 2:]], 1), {}, {}, m.look, m.pictures, 0)


def all_of(meshes):
    """Several meshes as one shape."""
    P, T, n = [], [], 0
    for m in meshes:
        P.append(m.P), T.append(S.triangles(m)[0] + n)
        n += len(m.P)
    T = np.concatenate(T)
    return Mesh(np.concatenate(P), np.c_[T, T[:, 2]], np.zeros((len(T), 4, 2)), {}, {}, {}, {}, 0)


def colours(m):
    T, uv = S.triangles(m)
    X = S.looked_up(m.pictures[m.look["picture"]], uv.reshape(-1, 2))
    return np.stack([np.bincount(T.ravel(), X[:, i], len(m.P)) for i in range(3)], 1) / np.maximum(np.bincount(T.ravel(), minlength=len(m.P)), 1)[:, None]


class Bare:
    """What of the generated meshes is skin, told by their parts as seen from all sides and by their colour."""

    def __init__(self, meshes, flesh, middle, wide, tall):
        shown = [m for k, m in meshes.items() if not k.startswith(("cornea", "lashes"))]
        near = [((0, middle[1], middle[2] + .04 * wide), 2.5 * wide, t, 3) for t in (0, 45, -45, 90, -90, 135, -135, 180)]
        self.of = S.Parted(shown, near + [((0, 0, .5 * tall), 1.12 * tall, t, 1) for t in (0, 50, -50, 90, -90, 130, -130, 180)])
        self.flesh, self.hairs = flesh, None

    def __call__(self, m):
        lab, is_ = W._lab(colours(m) / 255), self.of(m.P, S.normals(m.P, S.triangles(m)[0]))
        if self.hairs is None and (is_[:, 1] > .7).mean() > .03:
            self.hairs = np.median(lab[is_[:, 1] > .7], 0)
        lit = lab * np.c_[np.ones(len(lab)), np.tile((self.flesh[0] + 16) / (lab[:, :1] + 16), 2)]
        far = np.minimum(np.linalg.norm((lab - self.flesh) / (45, 14, 18), axis=1), np.linalg.norm((lit - self.flesh) / (60, 18, 22), axis=1))
        out = ease((is_[:, 2] - .3) / .3) * ease((1.5 - far) / .4)
        if self.hairs is not None:
            by = lambda c: np.linalg.norm((lab - c) / (38, 13, 16), axis=1)  # noqa: E731
            out *= ease(.5 + (by(self.hairs) - by(self.flesh)) / .4)
        A = neighbours(m.F, len(m.P))
        for _ in range(4):
            out = .5 * out + .5 * (A @ out)
        return out, is_


def ear_laid(X, n, mine, P, N, tall, log):
    """The way of our ear, points `mine` of `X`, onto the generated one, points `P`: turned, shifted and scaled as a whole."""
    if len(P) < 200 or len(mine) < 50:
        return None
    k, R, t = 1.0, np.eye(3), P.mean(0) - X[mine].mean(0)
    by = .012 * tall
    for i in range(60):
        Y, M = k * X[mine] @ R.T + t, n[mine] @ R.T
        d, j = cKDTree(np.c_[P, by * N]).query(np.c_[Y, by * M])
        e, l = cKDTree(np.c_[Y, by * M]).query(np.c_[P, by * N])
        there, here = d < np.percentile(d, 80), e < np.percentile(e, 80)
        a, b = np.r_[mine[there], mine[l[here]]], np.concatenate([P[j[there]], P[here]])
        w = np.r_[np.full(there.sum(), 1 / there.sum()), np.full(here.sum(), 1 / here.sum())]
        k, R, t = W.similar(X[a], b, w)
    log(f"an ear goes there {k:.2f} times as large, turned by {np.degrees(np.arccos(np.clip((np.trace(R) - 1) / 2, -1, 1))):.0f} degrees, {np.median(d) * 1000:.1f} mm off")
    return k * X @ R.T + t


def islands(G, uv, P, on, boost, pad=4 / 2048):
    """MakeHuman's own pieces of skin, those that are `on`, laid out anew in a square: each as large as it is on the body (`boost` times that)."""
    _, k = np.unique(np.c_[G.ravel(), np.round(uv.reshape(-1, 2) * 65536).astype(np.int64)], axis=0, return_inverse=True)
    q = k.reshape(G.shape)[on]
    _, of = connected_components(coo_matrix((np.ones(3 * len(q)), (np.repeat(q[:, 0], 3), q[:, 1:].ravel())), (k.max() + 1,) * 2), directed=False)
    names, of = np.unique(of[q[:, 0]], return_inverse=True)
    out, box, big = uv.copy(), [], np.nonzero(on)[0]
    cross = lambda a, b: a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]  # noqa: E731
    for i in range(len(names)):
        f = big[of == i]
        a, u = P[G[f]], uv[f]
        size = .5 * np.linalg.norm(np.cross(a[:, 2] - a[:, 0], a[:, 3] - a[:, 1]), axis=1).sum()
        s = np.sqrt(size / max(.5 * np.abs(cross(u[:, 2] - u[:, 0], u[:, 3] - u[:, 1])).sum(), 1e-12)) * boost(f)
        lo, hi = u.reshape(-1, 2).min(0), u.reshape(-1, 2).max(0)
        box.append((f, lo, s, (hi - lo) * s))
    box.sort(key=lambda b: -b[3][1])

    def packed(k):
        x, y, high, at = pad, pad, 0.0, []
        for *_, (w, h) in box:
            if x + k * w + pad > 1:
                x, y, high = pad, y + high + pad, 0.0
            at.append((x, y))
            x, high = x + k * w + pad, max(high, k * h)
        return at, y + high + pad < 1 and all(k * b[3][0] + 2 * pad < 1 for b in box)
    lo, hi = 0.0, 50.0
    for _ in range(40):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if packed(mid)[1] else (lo, mid)
    for (f, low, s, _), at in zip(box, packed(lo)[0]):
        out[f] = (uv[f] - low) * s * lo + at
    return out, lo


class One:
    """`meshes` and `st`, what `actor.whole` made and knows. `.skin` is the one skin; `.stripped(name)` a generated mesh without what it had of it."""

    def __init__(self, meshes, st, log=print, size=2048):
        self.meshes, self.st, self.log, self.size = meshes, st, log, size
        self.tall, face = st["height"], meshes["face"]
        self.used, self.M, self.G, self.uv, self.at, self.in_face = grid()
        self.T = np.concatenate([self.G[:, :3], self.G[:, [0, 2, 3]]])
        self.n = self.M.shape[0]
        self.A = neighbours(self.G, self.n)
        assert len(face.P) == len(self.at)
        self.ours = np.zeros(self.n, bool)
        self.ours[self.at] = True
        self.hands = [meshes[k] for k in ("hand.L", "hand.R") if k in meshes]
        self.bare = Bare({k: m for k, m in meshes.items() if k not in ("neck", "scalp")}, st["flesh"], st["at"][[10, 152]].mean(0), st["wide"], self.tall)
        self.told = {k: self.bare(meshes[k]) for k in ("head", "figure")}
        self._begun(face)
        self._eared()
        self._fitted()
        self._kept_in()
        self._seen()
        self._made(face)

    def of(self, *bones):
        """How much each point goes with these bones."""
        D = self.st["D"][self.used]
        return np.asarray(self.M @ D[:, [i for i, n in enumerate(self.st["names"]) if n.startswith(bones)]].sum(1)).ravel()

    def spread(self, by, band):
        """Values at the face's points gone over into the skin round it, within a `band`."""
        out = np.zeros((self.n, 3))
        out[self.at] = by
        for i in range(3):
            out[:, i] = filled(out[:, i], band, self.A)
        return out

    def _begun(self, face):
        """Our body in the figure's pose, its face the one that was made."""
        X = self.M @ self.st["Q"][self.used]
        rim = np.intersect1d(self.at, self.G[~self.in_face])
        back = np.full(self.n, -1)
        back[self.at] = np.arange(len(self.at))
        self.from_face = np.where(self.ours, 0, cKDTree(face.P[back[rim]]).query(X)[0])
        self.X = X + self.spread(face.P - X[self.at], ~self.ours & (self.from_face < .10 * self.tall))

    def _eared(self):
        H = self.meshes["head"]
        TH = S.triangles(H)[0]
        N, seen = S.normals(H.P, TH), S.outside(H.P, TH, size=600) & (self.told["head"][0] > .3)
        for s, side in (("L", 1), ("R", -1)):
            u = np.asarray(self.M @ ears()[s][self.used]).ravel()
            core = (u > .2) & ~self.ours
            n = S.normals(self.X, self.T)
            # The generated ear: skin beside ours that stands out from the head as we laid it, without its ears.
            flat = np.unique(self.T[~(u > .08)[self.T].any(1)])
            mid, r = self.X[core].mean(0), .065 * self.tall
            P = np.nonzero(seen & (np.linalg.norm(H.P - mid, axis=1) < r))[0]
            if len(P) < 50:
                continue
            d, i = cKDTree(self.X[flat]).query(H.P[P])
            up = ((H.P[P] - self.X[flat][i]) * n[flat][i]).sum(1)
            P = P[(d > .006 * self.tall) & (up > .004 * self.tall)]
            Y = ear_laid(self.X, n, np.nonzero(core)[0], H.P[P], N[P], self.tall, self.log)
            if Y is None:
                self.log("an ear wasn't found")
                continue
            ring = ~core & (cKDTree(self.X[core]).query(self.X)[0] < .022 * self.tall) & ~self.ours
            go = np.where(core[:, None], Y - self.X, 0)
            for j in range(3):
                go[:, j] = filled(go[:, j], ring, self.A)
            self.X = self.X + go

    def _fitted(self):
        """The rest onto the generated skin, from the large shape to the small one."""
        T = {k: S.triangles(self.meshes[k])[0] for k in ("head", "figure")}
        self.skins = [some(self.meshes[k], (self.told[k][0][T[k]] > .5).all(1)) for k in T] + self.hands
        self.others = [some(self.meshes[k], (self.told[k][0][T[k]] < .5).any(1)) for k in T]
        to, free = all_of(self.skins), np.nonzero(~self.ours)[0]
        calm = ease(self.from_face / (.012 * self.tall)) * ~self.ours
        for k, reach in ((80, .035), (40, .025), (20, .016), (8, .010), (4, .007), (2, .005), (1, .004)):
            n = S.normals(self.X, self.T)
            there, _, _, ok = laid(to, self.X[free], n[free], reach * self.tall)
            v = there - self.X[free]
            up = (v * n[free]).sum(1)
            ok &= np.linalg.norm(v - up[:, None] * n[free], axis=1) < .6 * reach * self.tall
            val, much = np.zeros(self.n), np.zeros(self.n)
            val[free], much[free] = up * ok, ok
            for _ in range(k):
                val, much = .5 * val + .5 * (self.A @ val), .5 * much + .5 * (self.A @ much)
            self.X = self.X + n * (val / (much + .02) * calm)[:, None]
        n = S.normals(self.X, self.T)
        there, _, _, ok = laid(to, self.X[free], n[free], .004 * self.tall)
        self.on = np.zeros(self.n, bool)
        self.on[free[ok]] = True
        self.log(f"ours lies {np.median(np.linalg.norm(there - self.X[free], axis=1)[ok]) * 1000:.2f} mm from the generated skin where that is, for {ok.mean() * 100:.0f} % of it")

    def _worn(self):
        m = all_of(self.others)
        T = S.triangles(m)[0]
        i = np.unique(T)
        return m.P[i], S.normals(m.P, T)[i]

    def _kept_in(self):
        """Under what is worn or grown it stays inside."""
        P, N = self._worn()
        tree, free = cKDTree(P), np.nonzero(~self.ours & ~self.on)[0]
        for r in range(8):
            n = S.normals(self.X, self.T)
            d, i = tree.query(self.X[free], 8, workers=8)
            same = np.einsum("nkj,nj->nk", N[i], n[free]) > .3
            out = np.where(same, np.einsum("nkj,nkj->nk", self.X[free][:, None] - P[i], N[i]), -9.0).max(1)
            push = np.zeros(self.n)
            push[free] = np.where(d[:, 0] < .035 * self.tall, np.clip(out + .0022 * self.tall, 0, .02 * self.tall), 0)
            if r < 6:
                push = np.maximum(push, .6 * (self.A @ push)) * ~self.ours
            self.X = self.X - n * push[:, None]

    def _seen(self):
        """Which of it can come to be seen: what lies further than a hand's breadth under cloth goes, so that no cloth can show it."""
        P, N = self._worn()
        n = S.normals(self.X, self.T)
        i = cKDTree(P).query(self.X, 24, workers=8)[1]
        v = P[i] - self.X[:, None]
        up = np.einsum("nkj,nj->nk", v, n)
        over = (up > -.001 * self.tall) & (np.linalg.norm(v - up[..., None] * n[:, None], axis=2) < .008 * self.tall) & (np.einsum("nkj,nj->nk", N[i], n) > .1)
        shown = (~over.any(1)).astype(float)
        for _ in range(6):
            shown = .5 * shown + .5 * (self.A @ shown)
        shown = (shown > .6) | self.ours
        near = cKDTree(self.X[shown]).query(self.X, workers=8)[0] < .035 * self.tall
        self.stay = near[self.G].any(1) | (self.of("head") > .3)[self.G].all(1)
        self.log(f"{self.stay.mean() * 100:.0f} % of the skin can come to be seen")

    def _made(self, face):
        G, in_face = self.G, self.in_face
        # Its picture: the face as it was on the left, the rest beside it, each piece as large as it is on the body.
        q, here = np.zeros((len(G), 4, 2)), np.full(self.n, -1)
        here[self.at] = np.arange(len(self.at))
        order = {tuple(sorted(f)): i for i, f in enumerate(face.F.tolist())}
        mine = np.array([order.get(tuple(sorted(f)), -1) for f in here[G[in_face]].tolist()])
        f = np.nonzero(in_face)[0]
        self.stay[f[mine < 0]] = False
        k, b = f[mine >= 0], mine[mine >= 0]
        turn = (face.F[b][:, :, None] == here[G[k]][:, None, :]).argmax(1)  # which corner of the face's own face each is
        q[k] = face.uv[b][np.arange(len(k))[:, None], turn] * (.5, 1)
        rest = self.stay & ~in_face
        near, finger = ((x > .3)[G].mean(1) > .5 for x in (self.of("head", "neck"), self.of("wrist", "finger")))
        new, scale = islands(G, self.uv, self.X, rest, lambda f: 1.5 if near[f].mean() > .5 else 1.15 if finger[f].mean() > .5 else 1.0)
        q[rest] = new[rest] * (.5, 1) + (.5, 0)
        self.log(f"its picture has {scale * self.size / 1000:.1f} points to a millimetre beside the face")
        D, band = self.st["D"][self.used], ~self.ours & (self.from_face < .04 * self.tall)
        weights = {n: np.asarray(self.M @ D[:, i]).ravel() for i, n in enumerate(self.st["names"]) if D[:, i].max() > 1e-3}
        for n, v in face.W.items():
            if n in weights:
                weights[n][self.at] = v
        keys = {}
        for k, d in face.keys.items():
            e = np.asarray(self.M @ self.st["shapes"][k][self.used]) if k in self.st["shapes"] else np.zeros((self.n, 3))
            keys[k] = e * (np.linalg.norm(e, axis=1, keepdims=True) > 1e-6) + self.spread(d - e[self.at], band)
        used, F = np.unique(G[self.stay], return_inverse=True)
        self.skin = m = Mesh(self.X[used], F.reshape(-1, 4), q[self.stay], {n: v[used] for n, v in weights.items()}, {k: v[used] for k, v in keys.items()}, dict(face.look), {}, 0)
        four = m.F[:, 2] != m.F[:, 3]
        part = (~in_face[self.stay]).astype(np.int32)
        m.parts = ["face", "body"], np.r_[part, part[four]]
        self._painted(face)

    def _painted(self, face):
        """The colours and the relief: the face's own picture, and beside it what the generated skin has there."""
        m, w, h = self.skin, 2 * self.size, self.size
        T, uv = S.triangles(m)
        V = np.concatenate([uv * (w, h), np.ones((*uv.shape[:2], 1))], 2).reshape(-1, 3)
        t, at, sh = _pieces(V, np.arange(len(V)).reshape(-1, 3), w, h)
        one = np.unique(at, return_index=True)[1]
        t, at, sh = t[one], at[one], sh[one]
        im, on, lean = np.zeros((h * w, 3), np.uint8), np.zeros(h * w, bool), np.zeros((h * w, 3), np.float32)
        N = S.normals(m.P, T)
        lean[at], on[at] = unit((N[T[t]] * sh[..., None]).sum(1)), True
        rest = m.parts[1][t] == 1
        X, n = (m.P[T[t[rest]]] * sh[rest][..., None]).sum(1), lean[at[rest]]
        col, sure, up = np.zeros((len(X), 3)), np.full(len(X), np.inf), n.copy()
        for s in self.skins:
            if not len(s.F):
                continue
            there, k, b, ok = laid(s, X, n, .006 * self.tall)
            d = np.linalg.norm(there - X, axis=1)
            ok &= d < sure
            Ts, us = S.triangles(s)
            place = (us[k] * b[..., None]).sum(1)
            col[ok], sure[ok] = S.looked_up(s.pictures[s.look["picture"]], place)[ok], d[ok]
            ns, al, ov = relief._frame(s.P, Ts, us, k, b, S.normals(s.P, Ts))
            if "relief" in s.pictures:
                q = S.looked_up(s.pictures["relief"], place) / 127.5 - 1
                ns = unit(al * q[:, :1] + ov * q[:, 1:2] + ns * np.maximum(q[:, 2:], .15))
            good = ok & ((ns * n).sum(1) > .5)
            up[good] = ns[good]
        known = np.isfinite(sure)
        self.log(f"{known.mean() * 100:.0f} % of what isn't the face has the generated skin's colours")
        if known.sum() > 100:
            q = np.nonzero(known)[0][::5]
            d, i = cKDTree(X[q]).query(X[~known], 24, workers=8)
            g = np.exp(-(d / (d[:, :1] + .004 * self.tall)) ** 2)
            col[~known] = (col[q][i] * g[..., None]).sum(1) / g.sum(1)[:, None]
        else:
            col[~known] = 255 * paint.rgb(self.st["flesh"][None])[0]
        H, is_ = self.meshes["head"], self.told["head"][1]
        hair = is_[:, 1] > .6
        if hair.any():  # under a head of hair the skin is dark, or it shines through between the locks
            d, i = cKDTree(H.P[hair]).query(X, 4, distance_upper_bound=.012 * self.tall, workers=8)
            k = (ease((np.isfinite(d).mean(1) - .4) / .5) * ~known)[:, None]
            col = col * (1 - k) + .8 * colours(H)[hair][np.minimum(i, hair.sum() - 1)].mean(1) * k
        im[at[rest]], lean[at[rest]] = np.clip(col + .5, 0, 255).astype(np.uint8), up
        im = im.reshape(h, w, 3)
        j, i = np.divmod(at[~rest], w)
        im[j, i] = relief.halved(face.pictures[face.look["picture"]][..., :3], self.size)[j, i]
        to = distance_transform_edt(~on.reshape(h, w), return_distances=False, return_indices=True)
        m.pictures, m.upright = {m.look["picture"]: im[to[0], to[1]], "flesh": np.full((8, 8), 255, np.uint8)}, lean.reshape(h, w, 3)[to[0], to[1]]
        paint.rough(m, np.full(len(m.P), .5))
        if "rough" in face.pictures:  # the lips' and the nose's own
            r, half = m.pictures["rough"], m.pictures["rough"].shape[1] // 2
            place = np.stack(np.meshgrid((np.arange(half) + .5) / half, (np.arange(len(r)) + .5) / len(r)), -1)
            r[:, :half] = S.looked_up(np.repeat(face.pictures["rough"][..., None], 3, 2), place)[..., 0]

    def stripped(self, name, sliced, pieces):
        """A generated mesh without its skin: what is grown on it goes down into ours at its border, what is worn ends on it."""
        m, (bare, is_), tall, skin = self.meshes[name], self.told[name], self.tall, self.skin
        T = S.triangles(skin)[0]
        c, s = W.nearest(skin.P, T, m.P)
        at, n = ((x[c] * s[..., None]).sum(1) for x in (skin.P, S.normals(skin.P, T)))
        up = ((m.P - at) * n).sum(1)
        g, A = bare * ease((.008 * tall - np.linalg.norm(m.P - at, axis=1)) / (.003 * tall)), neighbours(m.F, len(m.P))
        for _ in range(6):
            g = .5 * g + .5 * (A @ g)
        normals = getattr(m, "normals", None)
        normals = S.normals(m.P, S.triangles(m)[0]) if normals is None else normals
        m, g, up, n, normals, grown = sliced(m, g - .5, up, n, normals, is_[:, 1])
        rim, k = np.abs(g) < 1e-9, m.F[:, :3]
        gone = (g[k].max(1) > 1e-9) & (g[k].min(1) >= 0)
        if rim.any():
            near = ease(1 - cKDTree(m.P[rim]).query(m.P, workers=8)[0] / (.006 * tall)) * (np.abs(up) < .009 * tall)
            m.P = m.P + n * ((np.where(grown > .5, -.0012, -.0004) * tall - up) * near)[:, None]
        left = pieces(m, gone, 40, unit(normals), np.zeros(len(m.P), bool))
        self.log(f"{name}: {int(gone.sum())} faces of skin taken away, {len(left.F)} stay")
        return left


def one(meshes, st, sliced, pieces, log=print):
    """The meshes of a figure with one closed skin, `face`, in the place of face, neck, scalp, hands and all generated skin."""
    o = One(meshes, st, log)
    out = {k: m for k, m in meshes.items() if k not in ("hand.L", "hand.R", "neck", "scalp")}
    out["face"] = o.skin
    for k in ("head", "figure"):
        out[k] = o.stripped(k, sliced, pieces)
    return out
