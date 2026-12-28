"""One closed skin from crown to toe under everything, and of the generated meshes only what is grown or worn: hair, a beard, clothes, a helmet.

A generator's skin is a shell of many pieces, with a neck that ends in a collar and a forearm that ends at the hand put in its place; each such end is
a crack as soon as something bends. Here the whole of our body is laid onto the generated skin, face, ears, neck, arms and hands as one mesh, and what
the generated meshes had of skin goes. What stays lies over a closed surface: its borders may be of any shape, nothing opens under them."""
from __future__ import annotations

import functools

import numpy as np
from scipy.ndimage import distance_transform_edt
from scipy.sparse import bsr_matrix, coo_matrix, identity, kron
from scipy.sparse.csgraph import connected_components
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

import beneath
import body as B
import mouth
import paint
import relief
import seen as S
import sewn
import wrap as W
from body import OURS
from headed import filled, finer, neighbours, our_part, unfolded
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
    # Besides the face only what hangs together: the insides of lids and nostrils that the face doesn't bring are of no use.
    mine = face[of]
    rest = np.nonzero(~mine)[0]
    E = np.concatenate([G[rest][:, [i, (i + 1) % 4]] for i in range(4)])
    _, piece = connected_components(coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (len(name),) * 2), directed=False)
    piece = piece[G[rest][:, 0]]
    use = mine.copy()
    use[rest] = piece == np.bincount(piece).argmax()
    return used, M, G, q, at, mine, use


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


def shown(P, T, hides, size=900):
    """How many pixels of each triangle one sees from its front and from behind, in pictures from all round. `hides`: `(P, T)` of what stands before them."""
    Q, F, n = [P], [T], len(P)
    for p, t in hides:
        Q.append(p), F.append(t + n)
        n += len(p)
    Q, F = np.concatenate(Q), np.concatenate(F)
    N = np.cross(Q[F[:, 1]] - Q[F[:, 0]], Q[F[:, 2]] - Q[F[:, 0]])
    front, back = np.zeros(len(F)), np.zeros(len(F))
    lo, hi = Q.min(0), Q.max(0)
    for turn in range(0, 360, 30):
        for up in (0, 40, -40) if turn % 90 == 0 else (0,):
            a, b = np.radians(turn), np.radians(up)
            d = np.array([np.sin(a) * np.cos(b), -np.cos(a) * np.cos(b), np.sin(b)])  # to the eye
            x = np.array([np.cos(a), np.sin(a), 0])
            y = np.cross(d, x)
            wide = 1.02 * max(np.ptp(Q @ x), np.ptp(Q @ y))
            mid = (lo + hi) / 2
            V = np.stack([(Q - mid) @ x * size / wide + size / 2, (Q - mid) @ y * size / wide + size / 2, -(Q - mid) @ d + 1000.0], 1)
            t, at, share = _pieces(V, F, size, size)
            z = (V[F[t], 2] * share).sum(1)
            o = np.lexsort((z, at))
            first = t[o[np.r_[True, at[o][1:] != at[o][:-1]]]]
            many = np.bincount(first, minlength=len(F))
            to = N @ d > 0
            front += many * to
            back += many * ~to
    return front[:len(T)], back[:len(T)]


class Bare:
    """What of the generated meshes is skin, told by their parts as seen from all sides and by their colour."""

    def __init__(self, meshes, flesh, middle, wide, tall, net):
        shown = [m for k, m in meshes.items() if not k.startswith(("cornea", "lashes"))]
        near = [((0, middle[1], middle[2] + .04 * wide), 2.5 * wide, t, 3) for t in (0, 45, -45, 90, -90, 135, -135, 180)]
        self.of = S.Parted(shown, near + [((0, 0, .5 * tall), 1.12 * tall, t, 1) for t in (0, 50, -50, 90, -90, 130, -130, 180)])
        self.flesh, self.hairs, self.net, self.tall = flesh, None, net, tall

    def __call__(self, m, near=None):
        lab, is_ = W._lab(colours(m) / 255), self.of(m.P, S.normals(m.P, S.triangles(m)[0]))
        if self.hairs is None and (is_[:, 1] > .7).mean() > .03:
            self.hairs = np.median(lab[is_[:, 1] > .7], 0)
        lit = lab * np.c_[np.ones(len(lab)), np.tile(np.minimum((self.flesh[0] + 16) / (lab[:, :1] + 16), 2.2), 2)]  # black cloth has a colour too, if one lights it enough
        far = np.minimum(np.linalg.norm((lab - self.flesh) / (45, 14, 18), axis=1), np.linalg.norm((lit - self.flesh) / (60, 18, 22), axis=1))
        full = (np.maximum(lit, lab)[:, 1:] @ self.flesh[1:]) / (self.flesh[1:] @ self.flesh[1:])
        out = ease((is_[:, 2] - .3) / .3) * ease((1.5 - far) / .4) * ease((full - .2) / .2)  # grey is no skin, however dark that is: a watch's strap
        if self.hairs is not None:
            by = lambda c: np.linalg.norm((lab - c) / (38, 13, 16), axis=1)  # noqa: E731
            out *= ease(.5 + (by(self.hairs) - by(self.flesh)) / .4)
        self.cloth = self.net.cloth(m)
        if near is not None:  # above the lobes nothing is a collar, and hair that lies on a dress is none of it
            hair = is_[:, 1] if self.hairs is None else np.maximum(is_[:, 1], ease((.9 - by(self.hairs)) / .4) * ease((.7 - is_[:, 3:].sum(1)) / .3))
            self.cloth = self.cloth * ease((.6 - hair) / .3) * ease((near - m.P[:, 2]) / (.012 * self.tall))
        out *= ease(((.6 if near is None else .8) - self.cloth) / .3)  # a net that knows clothes knows better what is none
        if near is None:  # but an arm's shaded side just out of a sleeve is no tongue of the sleeve, where that has another colour
            like, sure, cloth = ease((1.1 - far) / .4) * ease((full - .4) / .2), out > .7, self.cloth > .7
            q = np.nonzero((like > .5) & (out < .7))[0]
            if len(q) and sure.any() and (cloth & (like < .1)).sum() > 24:
                q = q[cKDTree(m.P[sure]).query(m.P[q], workers=8)[0] < .018 * self.tall]
                c = np.nonzero(cloth & (like < .1))[0]
                d, i = cKDTree(m.P[c]).query(m.P[q], 24, workers=8)
                its = np.linalg.norm((lit[q] - np.median(lit[c[i]], 1)) / (60, 18, 22), axis=1)
                own = np.linalg.norm((lit[q] - self.flesh) / (60, 18, 22), axis=1)
                q = q[(own < .6 * its) & (d[:, 0] < .06 * self.tall)]
                out[q] = np.maximum(out[q], like[q])
        locks = [w for k, w in m.W.items() if k.startswith("lock.")]
        if locks:  # what swings on a braid's bones is that braid
            free = 1 - ease(np.sum(locks, 0) / .3)
            out, self.cloth = out * free, self.cloth * free
        A, T = neighbours(m.F, len(m.P)), S.triangles(m)[0]
        edge = np.median(np.linalg.norm(m.P[T[:, 0]] - m.P[T[:, 1]], axis=1))
        for _ in range(int(np.clip(2 * (.0025 * self.tall / edge) ** 2, 4, 30))):  # as far in millimetres on a fine mesh as on a coarse one
            out, self.cloth = .5 * out + .5 * (A @ out), .5 * self.cloth + .5 * (A @ self.cloth)
        return out, is_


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

    def __init__(self, meshes, st, net, log=print, size=2048, legs=False):
        st = dict(st, names=st["names"][:st["D"].shape[1]])  # without a braid's own bones
        self.meshes, self.st, self.log, self.size, self.legs = meshes, st, log, size, legs
        self.tall, face = st["height"], meshes["face"]
        self.used, self.M, self.G, self.uv, self.at, self.in_face, self.use = grid()
        self.T = np.concatenate([self.G[:, :3], self.G[:, [0, 2, 3]]])
        self.n = self.M.shape[0]
        self.A = neighbours(self.G, self.n)
        assert len(face.P) == len(self.at)
        self.ours = np.zeros(self.n, bool)
        self.held = ~self._under_hair(face)
        self.ours[self.at[self.held]] = True
        self.hands = [meshes[k] for k in ("hand.L", "hand.R") if k in meshes]
        self.bare = Bare({k: m for k, m in meshes.items() if k not in ("neck", "scalp")}, st["flesh"], st["at"][[10, 152]].mean(0), st["wide"], self.tall, net)
        self.told, self.cloth = {}, {}
        for k in ("head", "figure"):
            self.told[k], self.cloth[k] = self.bare(meshes[k], st["at"][[132, 361], 2].mean() if k == "head" else None), self.bare.cloth
        self.cloth["figure"] = 0 * self.cloth["figure"]  # the figure's clothes stay, the near head's go
        ankle = max(st["joints"][f"foot.{s}"][2] for s in "LR") + .008 * self.tall
        self.told["figure"][0][meshes["figure"].P[:, 2] < ankle] = 0  # toes and sandals stay as they are
        self._begun(face)
        self._eared()
        self._fitted()
        self._kept_in()
        self._seen()
        self._cleared()
        self._made(face)

    def _under_hair(self, face):
        """Which points of the face lie under a fringe: there it was laid onto the locks and has their steps."""
        H, at = self.meshes["head"], self.st["at"]
        lab = W._lab(colours(H) / 255)
        flesh = np.linalg.norm((lab - self.st["flesh"]) / (45, 14, 18), axis=1)
        N, brow = S.normals(face.P, S.triangles(face)[0]), at[[66, 296, 105, 334], 2].max() + .03 * self.st["wide"]
        d, i = cKDTree(H.P).query(face.P, 24, distance_upper_bound=.018 * self.tall, workers=8)
        ok, i = np.isfinite(d), np.minimum(i, len(H.P) - 1)
        over = (ok & (flesh[i] > 1.1) & (np.einsum("nkj,nj->nk", H.P[i] - face.P[:, None], N) > -.25 * np.where(ok, d, 1))).mean(1)
        A = neighbours(face.F, len(face.P))
        for _ in range(10):
            over = .5 * over + .5 * (A @ over)
        return (over > .25) & (face.P[:, 2] > brow)

    def of(self, *bones):
        """How much each point goes with these bones."""
        D = self.st["D"][self.used]
        return np.asarray(self.M @ D[:, [i for i, n in enumerate(self.st["names"]) if n.startswith(bones)]].sum(1)).ravel()

    def spread(self, by, band, held=True):
        """Values at the face's points gone over into the skin round it, within a `band`; `held`: only of those that stay where the face had them."""
        out = np.zeros((self.n, 3))
        k = self.held if held else np.ones(len(by), bool)
        out[self.at[k]] = by[k]
        for i in range(3):
            out[:, i] = filled(out[:, i], band, self.A)
        return out

    def _begun(self, face):
        """Our body in the figure's pose, its face the one that was made. `P`: its old points, by which the large shape is told; `X`: the fine ones."""
        old = len(self.used)
        F = W.skin_faces()
        F = F[np.isin(F, self.used).all(1)]
        self.back = np.full(self.n, -1)
        self.back[self.at] = np.arange(len(self.at))
        behind, socket = W.sockets()
        F = np.searchsorted(self.used, F[~(socket & ~behind)[F].any(1)])
        self.F, self.TF = F, np.concatenate([F[:, :3], F[:, [0, 2, 3]]])
        self.AF, self.P = neighbours(F, old), self.st["Q"][self.used].copy()
        self.face, self.fixed = face, self.ours[:old]
        self.D = np.zeros((old, 3))
        self.D[self.fixed] = face.P[self.back[:old][self.fixed]] - (self.M @ self.P)[:old][self.fixed]
        self.hidden = W._inside()[self.used] & ~self.fixed
        self._fine()
        rim = np.intersect1d(np.nonzero(self.ours)[0], self.G[~self.ours[self.G].all(1)])
        self.from_face = np.where(self.ours, 0, cKDTree(face.P[self.back[rim]]).query(self.X)[0])
        self.D += self._soft(self.D, self.fixed)
        self._fine()

    def _soft(self, D, on):
        """What a skin takes along from the points that are `on`, over a tenth of the height."""
        far = cKDTree((self.P + self.D)[on]).query(self.P)[0]
        out = np.zeros_like(D)
        band = ~on & (far < .10 * self.tall)
        for i in range(3):
            out[:, i] = filled(np.where(on, D[:, i], 0), band, self.AF)
        return np.where(on[:, None], 0, out)

    def _fine(self):
        self.X = self.M @ (self.P + self.D)
        far = getattr(self, "from_face", None)
        band = ~self.ours & (far < .03 * self.tall) if far is not None else np.zeros(self.n, bool)
        self.X = self.X + self.spread(self.face.P - self.X[self.at], band)

    def _eared(self):
        """Ours has no ears: the generated ones are good, stand still, and go down into it. Where ours were the skin is drawn flat."""
        of = np.maximum(ears()["L"], ears()["R"])[self.used]
        self.ear = (of > .04) & ~self.fixed
        P = self.P + self.D
        self.lay = P[(of > .2) & ~self.fixed].copy()
        # A large head on a short neck lays the throat in a fold before anything is fitted: between the face's edge and the shoulders it is drawn anew as
        # a skin of soap hangs there, thin and open to all sides, and the generated neck draws it out.
        P0, D = B.base()[0][self.used], self.st["D"][self.used]
        P0 = OURS(P0)
        by = lambda *q: D[:, [i for i, n in enumerate(self.st["names"]) if n.startswith(q)]].sum(1)  # noqa: E731
        lobe = P0[of > .2, 2].min()
        self.head, throat = by("head", "eye"), ~self.fixed & ~self.ear & ((by("neck") > .3) | (by("head") > .3) & (P0[:, 2] < lobe))
        for i in range(3):
            P[:, i] = filled(P[:, i], throat, self.AF)
        for i in range(3):
            P[:, i] = filled(P[:, i], self.ear, self.AF)
        self.D = P - self.P
        self._fine()

    def _fitted(self):
        """The rest onto the generated skin and into what is worn over it: first the large shape by the old points, as a thin plate, then the small one."""
        T = {k: S.triangles(self.meshes[k])[0] for k in ("head", "figure")}
        skin = {k: self.told[k][0] > .5 for k in T}
        if self.hands:  # where our hand lies over the arm that it was set on there is one skin to follow, not two in turn
            skin["figure"] = skin["figure"] & (cKDTree(np.concatenate([m.P for m in self.hands])).query(self.meshes["figure"].P, workers=8)[0] > .012 * self.tall)
        self.skins = [some(self.meshes[k], skin[k][T[k]].all(1)) for k in T] + self.hands
        self.others = [some(self.meshes[k], (np.maximum(self.told[k][0], self.cloth[k])[T[k]] < .5).any(1)) for k in T]
        self.skins = [m for m in self.skins if len(m.F) > 60]  # not a crumb
        to, over, tall, n0 = all_of(self.skins), all_of(self.others), self.tall, len(self.used)
        TO = S.triangles(over)[0]
        ends = np.concatenate([m.P[np.unique(sewn.rims(S.triangles(m)[0]))] for m in self.hands] or [np.full((1, 3), 1e3)])
        self.seam = lambda X: ease(1.6 - cKDTree(ends).query(X)[0] / (.010 * tall))  # where a hand of ours was set on an arm neither is right
        free = np.nonzero(~self.fixed & ~self.hidden)[0]
        K = identity(n0) - self.AF
        K = kron((K.T @ K).tocsr(), identity(3)).tocsr()
        still = np.repeat(self.fixed, 3)
        for stiff, reach, close in ((60, .035, .02), (20, .03, .014), (8, .022, .010), (3, .016, .008), (1.5, .012, .006), (.8, .009, .005), (.5, .007, .005)):
            P = self.P + self.D
            n = S.normals(P, self.TF)
            there, _, _, ok = laid(to, P[free], n[free], reach * tall)
            v = there - P[free]
            up = (v * n[free]).sum(1)
            ok &= (np.linalg.norm(v - up[:, None] * n[free], axis=1) < .6 * reach * tall) & ~self.ear[free]
            ok &= (self.head[free] < .3) | (np.abs(up) < close * tall)  # what stands further out of a head is an ear or hair
            # Under what is worn or grown it goes in where the outermost of that lies below it; what lies deeper than that beneath a beard says nothing.
            out = .005 * tall - beneath.height(over.P, TO, P[free], n[free], .04 * tall, .03 * tall, .0025 * tall, .3)
            inside = ~ok & (out > 0) & (out < np.where(self.head[free] > .95, .035, .02) * tall) & ~self.ear[free]
            w, go = np.zeros(n0), np.zeros(n0)
            w[free], go[free] = np.where(ok, 1 - self.seam(P[free]), np.where(inside, .8, 0)), np.where(ok, up, np.where(inside, -np.where(inside, out, 0), 0))
            C = w[:, None, None] * (.92 * n[:, :, None] * n[:, None] + .08 * np.eye(3)) + 1e-4 * np.eye(3)
            C = bsr_matrix((C, np.arange(n0), np.arange(n0 + 1))).tocsr()
            b = C @ (self.D + n * go[:, None]).ravel()
            G = (C + stiff * K).tocsc()
            x = self.D.ravel().copy()
            x[~still] = splu(G[~still][:, ~still]).solve(b[~still] - G[~still][:, still] @ x[still])
            P, folds = unfolded(self.P + x.reshape(-1, 3), self.TF, self.AF, ~self.fixed & ~self.hidden)
            self.D = np.where(self.fixed[:, None], x.reshape(-1, 3), P - self.P)
        self.log(f"{folds} points of folds were left at the last")
        self._fine()
        free = np.nonzero(~self.ours)[0]
        calm = ease(self.from_face / (.012 * tall)) * ~self.ours * (np.asarray(self.M @ self.ear.astype(float)).ravel() < .01)
        for k, reach in ((6, .006), (3, .005), (1, .004)):
            n = S.normals(self.X, self.T)
            there, _, _, ok = laid(to, self.X[free], n[free], reach * tall)
            v = there - self.X[free]
            up = (v * n[free]).sum(1)
            ok &= np.linalg.norm(v - up[:, None] * n[free], axis=1) < .5 * reach * tall
            val, much = np.zeros(self.n), np.zeros(self.n)
            ok = ok * (1 - self.seam(self.X[free]))
            val[free], much[free] = np.clip(up, -.003 * tall, .003 * tall) * ok, ok
            for _ in range(k):
                val, much = .5 * val + .5 * (self.A @ val), .5 * much + .5 * (self.A @ much)
            self.X = self.X + n * (val / (much + .05) * calm)[:, None]
        there, _, _, ok = laid(to, self.X[free], S.normals(self.X, self.T)[free], .02 * tall)
        d = np.linalg.norm(there - self.X[free], axis=1)[ok]
        self.log(f"ours lies {np.median(d) * 1000:.2f} mm from the generated skin where that is, {np.percentile(d, 95) * 1000:.1f} at a twentieth")
        self.on = np.zeros(self.n, bool)
        self.on[free[ok]] = d < .004 * tall

    def _worn(self):
        m = all_of(self.others)
        T = S.triangles(m)[0]
        i = np.unique(T)
        return m.P[i], S.normals(m.P, T)[i]

    def _kept_in(self):
        """Under what is worn or grown it stays inside, in the small shape too: a hand's thickness from the middle of that, less at its border."""
        tall, free = self.tall, ~self.ours & (np.asarray(self.M @ self.hidden.astype(float)).ravel() < .1) & (self.from_face > .0015 * self.tall)
        bare = cKDTree(np.concatenate([m.P[np.unique(m.F)] for m in self.skins])).query(self.X, workers=8)[0]
        room = (.0008 + .0032 * ease(bare / (.018 * tall))) * tall
        covers = [(m.P, S.triangles(m)[0]) for m in self.others]
        scalp = (self.of("head") > .95) & (self.X[:, 2] > self.lay[:, 2].max()) & (self.from_face > .03 * tall)
        down = np.where(scalp, .025, .007) * tall * (np.asarray(self.M @ self.ear.astype(float)).ravel() < .3)  # an ear lies over its ground, no hair does
        self.X = unfolded(self.X, self.T, self.A, free)[0]
        for _ in range(2):
            self.X, n, most = beneath.put_under(self.X, self.G, free, np.where(self.on, 2e-3, 1e-5), covers, room, .015 * tall, down, .0009 * tall, self.A, 30)
            self.log(f"{n} points of skin go in under hair and cloth, by {most * 1000:.1f} mm at most")
        self.deep = functools.reduce(lambda v, _: self.A @ v, range(25), self._ears_stand().astype(float))
        self.X, folds = unfolded(self.X, self.T, self.A, free)
        self.log(f"{folds} points of folds drawn flat")

    def _ears_stand(self):
        """The points over which a generated ear stands: what is far out, and the hollow within it. The cheek before it and the jaw below lie on ours."""
        N = relief.unit(S.normals(functools.reduce(lambda Y, _: self.A @ Y, range(30), self.X), self.T))
        H, wide, ear = self.meshes["head"], self.st["wide"], np.asarray(self.M @ self.ear.astype(float)).ravel()
        q, head = np.nonzero(ear > .04)[0], np.nonzero(self.of("head", "neck") > .3)[0]
        out = q[beneath.height(H.P, S.triangles(H)[0], self.X[q], N[q], .03 * self.tall, .01 * self.tall, .0015 * self.tall, .1) > .05 * wide]
        on = np.zeros(self.n, bool)
        if len(out) > 20:
            on[head] = cKDTree(self.X[out]).query(self.X[head], workers=8)[0] < .10 * wide
            off = head[~on[head]]
            on[head] &= cKDTree(self.X[off]).query(self.X[head], workers=8)[0] > .07 * wide
        self.log(f"ears stand over {int(on.sum())} points of skin")
        return on

    def _seen(self):
        """Which of it can come to be seen: what lies further than a hand's breadth under cloth goes, so that no cloth can show it."""
        P, N = self._worn()
        n = S.normals(self.X, self.T)
        i = cKDTree(P).query(self.X, 24, workers=8)[1]
        v = P[i] - self.X[:, None]
        up = np.einsum("nkj,nj->nk", v, n)
        over = (up > -.003 * self.tall) & (np.linalg.norm(v - up[..., None] * n[:, None], axis=2) < .014 * self.tall) & (np.einsum("nkj,nj->nk", N[i], n) > .1)
        shown = (~over.any(1)).astype(float)
        for _ in range(12):
            shown = .5 * shown + .5 * (self.A @ shown)
        shown = shown > .7
        # A gap in the cloth no larger than a coin shows nothing.
        E = coo_matrix(self.A)
        ok = shown[E.row] & shown[E.col]
        _, of = connected_components(coo_matrix((np.ones(ok.sum()), (E.row[ok], E.col[ok])), (self.n,) * 2), directed=False)
        shown &= np.bincount(of)[of] > 1500
        shown |= self.ours
        for s in "LR":  # a gloved hand and a shod foot are the generated ones
            shown &= self.of(f"foot.{s}", f"toes.{s}") < .5
            if s not in self.st["bare"]:
                shown &= self.of(f"wrist.{s}", *(f"finger{i}-{j}.{s}" for i in range(1, 6) for j in range(1, 4))) < .5
        near = cKDTree(self.X[shown]).query(self.X, workers=8)[0] < .035 * self.tall
        near &= self.of("foot", "toes") < .8
        if self.legs:  # under a skirt they are whole, for one that lifts
            hip = np.mean([self.st["joints"][f"upperleg01.{s}"][2] for s in "LR"])
            near |= (self.of("upperleg", "lowerleg", "pelvis", "root", "spine05") > .5) & (self.X[:, 2] < hip + .06 * self.tall)
        inner = np.asarray(self.M @ self.hidden.astype(float)).ravel() > .5
        self.stay = (near[self.G].any(1) | (self.of("head") > .3)[self.G].all(1)) & ~inner[self.G].any(1) & self.use
        self.stay = self.stay & (self.deep[self.G].min(1) < .8) | self.in_face  # a generated ear is whole: ours would only come out in its hollow
        self.log(f"{self.stay.mean() * 100:.0f} % of the skin can come to be seen")

    def _cleared(self):
        """Skin of the trunk and the limbs that shows though cloth should lie over it is taken away: it was never to be seen. A head and a neck stay closed."""
        ok = self.ours | self.on | (self.of("head", "neck", "eye") > .15)
        near = cKDTree(self.X[ok]).query(self.X, workers=8)[0] < .006 * self.tall
        may = (ok | near)[self.G]
        faces = np.nonzero(self.stay)[0]
        T = np.concatenate([self.G[faces][:, :3], self.G[faces][:, [0, 2, 3]]])
        hides = [(m.P, S.triangles(m)[0]) for m in self.others]
        front, back = shown(self.X, T, hides)
        n = len(faces)
        front, back = front[:n] + front[n:], back[:n] + back[n:]
        inner = np.asarray(self.M @ W._inside()[self.used].astype(float)).ravel()[self.G[faces]].max(1) > .1
        bad = np.zeros(len(self.G), bool)
        bad[faces] = ((front > 2) & ~may[faces].any(1) | (back > 2) & ~ok[self.G[faces]].all(1)) & ~inner
        for _ in range(2):
            p = np.zeros(self.n, bool)
            p[self.G[bad]] = True
            bad |= p[self.G].any(1) & ~may.any(1)
        self.stay &= ~bad
        self.log(f"{int(bad.sum())} faces of skin that came out taken away")

    def _made(self, face):
        G, in_face, tall = self.G, self.in_face, self.tall
        # The mouth's inside keeps under a neck that was drawn in after it.
        bag, inner = (np.asarray(self.M @ x[self.used].astype(float)).ravel() > .5 for x in (W._bag(), W._inside()))
        skin, back = self.T[~inner[self.T].any(1)], G[bag[G].all(1)][:, ::-1]
        self.X, n, most = beneath.put_under(self.X, back, bag, np.full(self.n, 1e-3), [(self.X, skin)], np.full(self.n, .002 * tall), .012 * tall, .012 * tall, .001 * tall, self.A, 5)
        self.log(f"{n} points of the mouth's inside go in under the skin, by {most * 1000:.1f} mm at most")
        # Its picture: the face as it was on the left, the rest beside it, each piece as large as it is on the body.
        q, here = np.zeros((len(G), 4, 2)), np.full(self.n, -1)
        here[self.at] = np.arange(len(self.at))
        order = {tuple(sorted(f)): i for i, f in enumerate(face.F.tolist())}
        mine = np.array([order.get(tuple(sorted(f)), -1) for f in here[G[in_face]].tolist()])
        f = np.nonzero(in_face)[0]
        self.stay[f[mine < 0]] = False
        k, b = f[mine >= 0], mine[mine >= 0]
        turn = (face.F[b][:, :, None] == here[G[k]][:, None, :]).argmax(1)  # which corner of the face's own face each is
        q[k] = face.uv[b][np.arange(len(k))[:, None], turn]
        # MakeHuman's layout has the face as a narrow strip; here it fills the left half, as fine down the face as across it.
        self.strip = q[k].min((0, 1)), np.ptp(q[k], axis=(0, 1))
        q[k] = ((q[k] - self.strip[0]) / self.strip[1] * .99 + .005) * (.5, 1)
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
            keys[k] = e * (np.linalg.norm(e, axis=1, keepdims=True) > 1e-6) + self.spread(d - e[self.at], band & (self.back < 0), False)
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
            good = ok & ((ns * n).sum(1) > .5) & (self.seam(X) < .5)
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
            d, i = cKDTree(H.P[hair]).query(m.P, 24, distance_upper_bound=.03 * self.tall, workers=8)
            ok, i, NP = np.isfinite(d), np.minimum(i, hair.sum() - 1), relief.unit(S.normals(m.P, T))
            k, A = ease((((np.einsum("nkj,nj->nk", H.P[hair][i] - m.P[:, None], NP) > .7 * np.where(ok, d, 1)) & ok).mean(1) - .3) / .4), neighbours(m.F, len(m.P))
            for _ in range(6):
                k = .5 * k + .5 * (A @ k)
            k = np.where(self._islands(m, k > .5, .0014)[0] & ok.any(1), 1.0, k)  # nor is a thin place among them a bald one
            dark = (colours(H)[hair][i] * ok[..., None]).sum(1) / np.maximum(ok.sum(1), 1)[:, None] * .6
            k, dark = ((x[T[t[rest]]] * sh[rest][..., None]).sum(1) for x in (k[:, None], dark))
            col = col * (1 - k) + dark * k
        im[at[rest]], lean[at[rest]] = np.clip(col + .5, 0, 255).astype(np.uint8), up
        im = im.reshape(h, w, 3)
        j, i = np.divmod(at[~rest], w)
        was = lambda at: S.looked_up(at[0], (at[1] - .005) / .99 * self.strip[1] + self.strip[0])  # noqa: E731
        im[j, i] = np.clip(was((face.pictures[face.look["picture"]][..., :3], np.stack([(i + .5) / h, (j + .5) / h], 1))) + .5, 0, 255).astype(np.uint8)
        to = distance_transform_edt(~on.reshape(h, w), return_distances=False, return_indices=True)
        m.pictures, m.upright = {m.look["picture"]: im[to[0], to[1]], "flesh": np.full((8, 8), 255, np.uint8)}, lean.reshape(h, w, 3)[to[0], to[1]]
        paint.rough(m, np.full(len(m.P), .5))
        if "rough" in face.pictures:  # the lips' and the nose's own
            r, half = m.pictures["rough"], m.pictures["rough"].shape[1] // 2
            place = np.stack(np.meshgrid((np.arange(half) + .5) / half, (np.arange(len(r)) + .5) / len(r)), -1)
            r[:, :half] = np.clip(was((np.repeat(face.pictures["rough"][..., None], 3, 2), place))[..., 0] + .5, 0, 255).astype(r.dtype)

    def _islands(self, m, on, least):
        """The points where a mesh is not `on` in pieces smaller than so many square metres of a tall man's, and those where it is on in such pieces."""
        T, E = S.triangles(m)[0], S.joined(m).tocoo()
        area = np.bincount(T.ravel(), np.repeat(np.linalg.norm(np.cross(m.P[T[:, 1]] - m.P[T[:, 0]], m.P[T[:, 2]] - m.P[T[:, 0]]), axis=1) / 6, 3), len(m.P))
        out = []
        for q in (~on, on):
            k = q[E.row] & q[E.col]
            _, of = connected_components(coo_matrix((np.ones(k.sum()), (E.row[k], E.col[k])), E.shape), directed=False)
            out.append(q & (np.bincount(of, area)[of] < least * (self.tall / 1.75) ** 2))
        return out

    def _whole(self, m, g, least=.0004):
        """A cut without crumbs: no hole in hair or cloth, and no piece of either left over, that is smaller than so many square metres of a tall man's."""
        crumbs = self._islands(m, g > .5, least)[1]
        g = np.where(crumbs, .45, g)
        return np.where(self._islands(m, g > .5, least)[0], .55, g)

    def stripped(self, name, sliced, pieces):
        """A generated mesh without its skin: what is grown on it goes down into ours at its border, what is worn ends on it."""
        m, (bare, is_), tall, skin = self.meshes[name], self.told[name], self.tall, self.skin
        T = S.triangles(skin)[0]
        c, s = W.nearest(skin.P, T, m.P)
        at, n = ((x[c] * s[..., None]).sum(1) for x in (skin.P, S.normals(skin.P, T)))
        up = ((m.P - at) * n).sum(1)
        near, A = .008 * tall, neighbours(m.F, len(m.P))
        g = np.maximum(bare * ease((near - np.linalg.norm(m.P - at, axis=1)) / (.4 * near)), self.cloth[name])
        if name == "head":  # an ear stays whole, with its hollow
            g = g * (1 - ease((self.deep[cKDTree(self.X).query(at, workers=8)[1]] - .2) / .6))
        for _ in range(8 if name == "head" else 6):
            g = .5 * g + .5 * (A @ g)
        g = self._whole(m, g)
        normals = getattr(m, "normals", None)
        normals = S.normals(m.P, S.triangles(m)[0]) if normals is None else normals
        m, g, up, n, normals, grown = sliced(m, g - .5, up, n, normals, is_[:, 1])
        rim, k = np.abs(g) < 1e-9, m.F[:, :3]
        gone = (g[k].max(1) > 1e-9) & (g[k].min(1) >= 0)
        if name == "head":  # what is left of a near collar lies all of it below the lobes and is no hair
            at = np.unique(m.P.round(6), axis=0, return_inverse=True)[1].reshape(-1)
            E = at[k[~gone]]
            of = connected_components(coo_matrix((np.ones(2 * len(E)), (E[:, [0, 1]].ravel(), E[:, [1, 2]].ravel())), (at.max() + 1,) * 2), directed=False)[1][at]
            high, many = np.full(of.max() + 1, -np.inf), np.bincount(of)
            np.maximum.at(high, of, m.P[:, 2])
            lock = np.sum([w for q, w in m.W.items() if q.startswith("lock.")] or [np.zeros(len(m.P))], 0)
            low = (high < self.st["at"][[132, 361], 2].mean() - .03 * self.st["wide"]) & (np.bincount(of, np.maximum(grown, lock)) / many < .3)
            gone |= low[of[k[:, 0]]]
        if rim.any():
            near = ease(1 - cKDTree(m.P[rim]).query(m.P, workers=8)[0] / (.006 * tall)) * (np.abs(up) < .009 * tall)
            ankle = max(self.st["joints"][f"foot.{s}"][2] for s in "LR") + .02 * tall
            to = -.0012 if name == "head" else np.where(m.P[:, 2] < ankle, -.0006, sewn.THICK)  # hair and a foot go in, a hem lies on the skin with its inner side
            m.P = m.P + n * ((np.where(grown > .5, -.0012, to) * tall - up) * near)[:, None]
        left = pieces(m, gone, 40, unit(normals), np.zeros(len(m.P), bool))
        self.log(f"{name}: {int(gone.sum())} faces of skin taken away, {len(left.F)} stay")
        return left


def one(meshes, st, sliced, pieces, wear="", log=print):
    """The meshes of a figure with one closed skin, `face`, in the place of face, neck, scalp, hands and all generated skin, and its clothes sewn."""
    meshes = {**meshes, "face": mouth.shut(meshes["face"], log), "head": sewn.whole(meshes["head"], st["height"], log)}
    net = sewn.Seen(meshes, st["height"], (st["at"][[10, 152]].mean(0), st["wide"]))
    _, _, there, trousers = sewn.settled(net(meshes["figure"]), meshes["figure"], st["joints"], wear, st["height"])
    o = One(meshes, st, net, log, legs=not trousers)
    out = {k: m for k, m in meshes.items() if k not in ("hand.L", "hand.R", "neck", "scalp")}
    out["face"] = o.skin
    for k in ("head", "figure"):
        out[k] = o.stripped(k, sliced, pieces)
    out["figure"] = sewn.Sewn(out["figure"], o, net, wear, sliced, log).figure
    # What is grown keeps its border when it is thinned, and the skin a row of its points beneath all borders: it goes in there and not a finger's breadth before.
    ends = {k: np.unique(sewn.rims(S.triangles(out[k])[0])) for k in ("head", "figure")}
    out["head"].lock[ends["head"]] = True
    o.skin.lock = cKDTree(np.concatenate([out[k].P[i] for k, i in ends.items()])).query(o.skin.P, workers=8)[0] < .0020 * o.tall
    log(f"borders kept: {int(o.skin.lock.sum())} points of the skin, {len(ends['head'])} of the head")
    return out
