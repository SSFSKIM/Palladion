"""From a generated figure, and the same person's head generated close, to a figure that acts.

    actor.py <figure.glb> <head.glb|-> <figures/name> --height 1.22 --age 7 --gender 0 [--picture figure.jpg]

1. The face: MakeHuman's laid on the generated one (`wrap.py`). 2. The body: joints are found in a picture of the figure from the front, their depth is
the middle between its front and its back; our body, posed and stretched so, gives each point of the mesh its bones. 3. What of the head isn't face (hair,
ears, neck, a beard) goes with ours too, by its joints and its shapes. The colours of the face are the head's own, with eyes and mouth taken out."""
from __future__ import annotations

import argparse
import functools
import pickle
import re
import time
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage as ndi
from scipy.sparse import coo_matrix, diags
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

import body as B
import bound
import bust
import cloth
import finish
import glb
import hands
import one
import paint
import play
import relief
import seen as S
import sewn
import wrap as W
from body import OURS
from headed import Headed, filled, our_part
from lids import Lid
from people import Mesh, Person, iris_picture, write_figure

#: The detector's points of a body that are joints of ours: its left is ours.
JOINTS = {"upperarm01": (11, 12), "lowerarm01": (13, 14), "wrist": (15, 16), "upperleg01": (23, 24), "lowerleg01": (25, 26), "foot": (27, 28), "toes": (31, 32)}
FINGERS = {1: (2, 3, 4), 2: (5, 6, 7), 3: (9, 10, 11), 4: (13, 14, 15), 5: (17, 18, 19)}  # of a hand's 21: where each finger's bones begin


class Skeleton:
    """The joints of a generated person who stands with arms a little away from the body."""

    def __init__(self, m, log=print):
        low, high = m.P.min(0), m.P.max(0)
        self.tall = tall = high[2] - low[2]
        mid = np.array([0, 0, (low[2] + high[2]) / 2])
        front, back = S.View([m], mid, tall * 1.15, size=1100), S.View([m], mid, tall * 1.15, size=1100, back=True)
        xy = S.found(front.picture, "pose")
        if xy is None:
            raise ValueError("no body is found in a picture of this figure from the front")
        self.J = {}

        def inside(p, f=front, b=back):
            """The place in the middle of what lies behind a pixel."""
            a, z = f.places(*f.lift(p[None])[:2])[0], b.places(*b.lift(p[None])[:2])[0]
            return (a + z) / 2, abs(z[1] - a[1])
        self.thick = {}
        for name, (l, r) in JOINTS.items():
            for s, i in (("L", l), ("R", r)):
                self.J[f"{name}.{s}"], self.thick[f"{name}.{s}"] = inside(xy[i, :2])
        for s in "LR":  # an ankle and a toe lie near the ground; a wrist in the arm, not in the coat behind it
            self.J[f"toes.{s}"][2] = low[2] + .02 * tall
        found, self.hands, self.bare = 0, {}, {}
        for s in "LR":
            w, e = self.J[f"wrist.{s}"], self.J[f"lowerarm01.{s}"]
            along = (w - e) / np.linalg.norm(w - e)
            f = self.hands[s] = hands.Found(m, w, e, tall)
            if (got := hands.fingers(f)) is not None:
                found += 1
                for n, q in got.items():
                    for k in range(4):
                        self.J[f"finger{n}-{k + 1}.{s}"] = q[k]
                continue
            c, wide = w + along * .055 * tall, .17 * tall
            best = None
            for turn in (0, 25 if s == "L" else -25, 60 if s == "L" else -60, -30 if s == "L" else 30):
                f = S.View([m], c, wide, size=640, turn=turn)
                h = S.found(f.picture, "hand")
                if h is None:
                    continue
                b = S.View([m], c, wide, size=640, turn=turn, back=True)
                X = []
                for p in h[:, :2]:
                    a, z = f.places(*f.lift(p[None])[:2])[0], b.places(*b.lift(p[None])[:2])[0]
                    X.append(a + (z - a) * min(.5, .011 * tall / max(np.linalg.norm(z - a), 1e-6)))
                X = np.array(X)
                far = np.linalg.norm(X[0] - w) / tall
                long = np.linalg.norm(X[9] - X[0]) / tall
                if far < .06 and .02 < long < .09 and (best is None or far < best[0]):
                    best = far, X
            if best is not None:
                found += 1
                for n, (a, b_, c_) in FINGERS.items():
                    for k, i in zip((1, 2, 3), (a, b_, c_)):
                        self.J[f"finger{n}-{k}.{s}"] = best[1][i]
        # The trunk hangs between hips and shoulders.
        hip, top = (self.J["upperleg01.L"] + self.J["upperleg01.R"]) / 2, (self.J["upperarm01.L"] + self.J["upperarm01.R"]) / 2
        self.hip, self.top = hip, top
        log(f"a body of {tall:.2f} m, shoulders {np.linalg.norm(self.J['upperarm01.L'] - self.J['upperarm01.R']):.2f} wide, {found} hands found")


def turn_to(a, b):
    """The least turn that takes the way a to the way b."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v, c = np.cross(a, b), a @ b
    if c < -.9999:
        return np.diag([-1.0, -1, 1])
    K = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + K + K @ K / (1 + c)


def all_weights():
    """Each point of the body's file by bone, what isn't skin as the skin next to it."""
    P, (names, ups, heads, D) = B.base()[0], B.rig_of(B.base()[0])
    D = D.copy()
    none = D.sum(1) < .5
    skin = np.unique(W.skin_faces())
    d, i = cKDTree(P[skin]).query(P[none], 4)
    D[none] = D[skin][i].mean(1)
    for s in "LR":
        for k, f in B.base()[2].items():
            if k == f"helper-{s.lower()}-eye":
                D[np.unique(f[..., 0])] = np.eye(len(names))[names.index(f"eye.{s}")]
    return D


def posed(person, sk, face_at):
    """Our body in the figure's pose and measures. `face_at`: `(size, turn, shift)` that take our head there. Returns its points and joints."""
    P = OURS(person.body.P)
    names, ups, heads, _ = B.rig_of(person.body.P)
    H, D = OURS(heads), all_weights()
    at = {n: i for i, n in enumerate(names)}
    k, R, t = face_at
    M = {}

    def put(n, A, to):
        M[n] = A, to - A @ H[at[n]]
    hip0, top0 = (H[at["upperleg01.L"]] + H[at["upperleg01.R"]]) / 2, (H[at["upperarm01.L"]] + H[at["upperarm01.R"]]) / 2
    up0, up1 = top0 - hip0, sk.top - sk.hip
    wide = lambda n: np.linalg.norm(sk.J[f"{n}.L"] - sk.J[f"{n}.R"]) / np.linalg.norm(H[at[f"{n}.L"]] - H[at[f"{n}.R"]])  # noqa: E731
    long, Rt = np.linalg.norm(up1) / np.linalg.norm(up0), turn_to(up0, up1)
    trunk = [n for n in names if n == "root" or n.startswith("spine")]
    for i, n in enumerate(sorted(trunk, key=lambda n: H[at[n]][2])):
        x = i / (len(trunk) - 1)
        across = wide("upperleg01") * (1 - x) + wide("upperarm01") * x
        A = Rt @ np.diag([across, (across + long) / 2, long])
        M[n] = A, sk.hip - A @ hip0
    chain = {"upperarm01": "lowerarm01", "lowerarm01": "wrist", "upperleg01": "lowerleg01", "lowerleg01": "foot", "foot": "toes"}
    for s in "LR":
        put(f"clavicle.{s}", M["spine01"][0], M["spine01"][0] @ H[at[f"clavicle.{s}"]] + M["spine01"][1])
        for a, b in chain.items():
            v, u = H[at[f"{b}.{s}"]] - H[at[f"{a}.{s}"]], sk.J[f"{b}.{s}"] - sk.J[f"{a}.{s}"]
            q, e = np.linalg.norm(u) / np.linalg.norm(v), v / np.linalg.norm(v)
            put(f"{a}.{s}", turn_to(v, u) @ (long * np.eye(3) + (q - long) * np.outer(e, e)), sk.J[f"{a}.{s}"])
        A = M[f"foot.{s}"][0]
        put(f"toes.{s}", A, sk.J[f"toes.{s}"])
        A = M[f"lowerarm01.{s}"][0]
        put(f"lowerarm02.{s}", A, A @ H[at[f"lowerarm02.{s}"]] + M[f"lowerarm01.{s}"][1])
        if s in sk.bare:  # ours, as large as the generated one, as it hangs from our arm
            f, w = sk.hands[s], H[at[f"wrist.{s}"]]
            v = H[at[f"finger3-1.{s}"]] - w
            v /= np.linalg.norm(v)
            y = H[at[f"finger2-1.{s}"]] - H[at[f"finger5-1.{s}"]]
            y = (y - y @ v * v) / np.linalg.norm(y - y @ v * v)
            X = P[D[:, [i for n, i in at.items() if n.startswith(("wrist", "finger")) and n.endswith(s)]].sum(1) > .5] - w
            far = 1.03 * (X @ v).max()
            across = np.ptp(np.percentile(X[(X @ v > .35 * far) & (X @ v < .5 * far)] @ y, (3, 97)))
            size = np.clip(f.far / far, .8 * long, 1.45 * long)
            thick = np.clip(f.wide / (size * across), .9, 1.25)
            U, _, Vt = np.linalg.svd(M[f"lowerarm01.{s}"][0])
            put(f"wrist.{s}", U @ Vt @ (size * thick * np.eye(3) + size * (1 - thick) * np.outer(v, v)), sk.J[f"wrist.{s}"])
            for n in FINGERS:
                for i in (1, 2, 3):
                    M[f"finger{n}-{i}.{s}"] = M[f"wrist.{s}"]
            continue
        # The hand: by its knuckles where they were found.
        mine = [f"finger{n}-1.{s}" for n in (2, 3, 4, 5)]
        if mine[0] in sk.J:
            a = np.array([H[at[n]] for n in [*mine, f"wrist.{s}", f"finger1-1.{s}"]])
            b = np.array([sk.J[n] for n in mine] + [sk.J[f"wrist.{s}"], sk.J[f"finger1-1.{s}"]])
            kh, Rh, th = W.similar(a, b, np.array([1, 1, 1, 1, 2, .7]))
            M[f"wrist.{s}"] = kh * Rh, th
            traced = f"finger2-4.{s}" in sk.J
            for n in FINGERS if traced else ():
                for i in (1, 2, 3):
                    b_, h = f"finger{n}-{i}.{s}", H[at[f"finger{n}-{i}.{s}"]]
                    if i < 3:
                        v = H[at[f"finger{n}-{i + 1}.{s}"]] - h
                    else:  # to the finger's end
                        v = h - H[at[f"finger{n}-2.{s}"]]
                        v = v / np.linalg.norm(v)
                        v = v * ((P[D[:, at[b_]] > .5] - h) @ v).max()
                    u = sk.J[f"finger{n}-{i + 1}.{s}"] - sk.J[b_]
                    q, e = np.linalg.norm(u) / np.linalg.norm(v), v / np.linalg.norm(v)
                    put(b_, turn_to(kh * Rh @ v, u) @ Rh @ (kh * np.eye(3) + (q - kh) * np.outer(e, e)), sk.J[b_])
            for n in () if traced else FINGERS:
                for i in (1, 2, 3):
                    b_ = f"finger{n}-{i}.{s}"
                    put(b_, kh * Rh, sk.J[b_] if i == 1 and False else M[f"wrist.{s}"][0] @ H[at[b_]] + M[f"wrist.{s}"][1] if i == 1 else M[f"finger{n}-{i - 1}.{s}"][0] @ H[at[b_]] + M[f"finger{n}-{i - 1}.{s}"][1])
                    if i < 3:
                        v = H[at[f"finger{n}-{i + 1}.{s}"]] - H[at[b_]]
                        here = M[b_][0] @ H[at[b_]] + M[b_][1]
                        u = sk.J[f"finger{n}-{i + 1}.{s}"] - (sk.J[b_])
                        if np.linalg.norm(u) > .3 * kh * np.linalg.norm(v):
                            put(b_, turn_to(kh * Rh @ v, u) @ (kh * Rh), here)
        else:
            A = M[f"lowerarm01.{s}"][0]
            A = A / np.cbrt(np.linalg.det(A)) * long
            put(f"wrist.{s}", A, sk.J[f"wrist.{s}"])
            for n in FINGERS:
                for i in (1, 2, 3):
                    M[f"finger{n}-{i}.{s}"] = M[f"wrist.{s}"]
    M["head"] = M["eye.L"] = M["eye.R"] = k * R, t
    base = M["spine01"][0] @ H[at["neck01"]] + M["spine01"][1]
    end = k * R @ H[at["head"]] + t
    for i, n in enumerate(("neck01", "neck02", "neck03")):
        x = np.clip((H[at[n]] - H[at["neck01"]]) @ (H[at["head"]] - H[at["neck01"]]) / ((H[at["head"]] - H[at["neck01"]]) ** 2).sum(), 0, 1)
        put(n, (1 - x) * M["spine01"][0] * 1.0 + x * k * R, base * (1 - x) + end * x)
    Q = np.zeros_like(P)
    for n, i in at.items():
        w = D[:, i]
        on = w > 0
        Q[on] += w[on, None] * (P[on] @ M[n][0].T + M[n][1])
    joints = {n: M[n][0] @ H[i] + M[n][1] for n, i in at.items()}
    return Q, joints


def carried_to(m, P, F, W0, keys, reach, rounds=6, of=None):
    """Bones and shapes for the points of a mesh from our body next to it. `reach`: how far from ours, in metres, a shape still moves what it moves
    there; `of`: which of our points count."""
    T3 = np.concatenate([F[:, :3], F[:, [0, 2, 3]]])
    used = np.unique(T3) if of is None else of
    N, T, _ = S.normals(P, T3), *S.triangles(m)
    n = S.normals(m.P, T)
    d, i = cKDTree(P[used]).query(m.P, 16)
    i = used[i]
    ok = np.einsum("nkj,nj->nk", N[i], n) > .1
    w = np.where(ok, 1, .02) / np.maximum(d, 1e-4) ** 2
    w /= w.sum(1, keepdims=True)
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    E = np.concatenate([E, E[:, ::-1]])
    A = coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (len(m.P),) * 2).tocsr()
    A = diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
    pick = coo_matrix((w.ravel(), (np.repeat(np.arange(len(m.P)), 16), i.ravel())), (len(m.P), len(P))).tocsr()

    def smooth(X, r):
        for _ in range(r):
            X = .5 * X + .5 * (A @ X)
        return X
    bones = smooth(pick @ W0, rounds)
    bones[bones < .01] = 0
    bones /= np.maximum(bones.sum(1, keepdims=True), 1e-9)
    near = np.exp(-(np.maximum(d[:, 0] - .15 * reach, 0) / reach) ** 2)
    out = {}
    for k, D in keys.items():
        X = pick @ D
        if np.abs(X).max() < 1e-5:
            continue
        X = smooth(X * near[:, None], 3)
        if np.linalg.norm(X, axis=1).max() > 2e-4:
            out[k] = X
    return bones, out


def drawn_over(m, by, ok, edge, soft):
    """How far each point of a mesh goes when those at its `edge` go `by` (where that is `ok`): the `soft` ones between as a skin of soap hangs, the
    rest stays."""
    A, _ = bound._joined(m)
    A = diags(1 / np.maximum(np.asarray((A > 0).sum(1)).ravel(), 1)) @ (A > 0).astype(float)
    D = np.where((edge & ok)[:, None], by, 0.0)
    unknown = soft | edge & ~ok
    D = filled(D, unknown, A)
    for _ in range(4):  # what is told point by point is rough
        D = np.where((edge | soft)[:, None], .5 * D + .5 * (A @ D), D)
    return D


class Collar:
    """Where the head ends and what is worn below it begins, on the figure `M` and on the head `HM` that was generated close: the shortest way round the
    neck that keeps to creases and to where the colour changes. What is below is the body's, so that two pictures of one collar never lie in each other."""

    def __init__(self, M, HM, face, top, hair, height, long=True):
        """`top(X)`: above 0 where the head's mesh may be the one that shows; `hair(mesh)`: how much like hair each point is."""
        self.long = long
        self.face, self.height, self.chin, L = face, height, face.at[152][2], face.at
        self.bare = np.median(W._lab(face.colours[face.skin > .9]), 0)
        self.heads, self.trees = {}, {}
        over = lambda X, t: (self.below(X) < -.2 * (L[14][2] - L[152][2])) & (t > 0)  # noqa: E731
        t = top(M.P)
        self._cut("M", M, over(M.P, t), t < 0, hair)
        # One line for both: where a collar begins on the figure, whose collar shows, there ends what the head brings.
        T = S.triangles(M)[0]
        c, s = W.nearest(M.P, T, HM.P)
        a, b = (q.query((M.P[c] * s[..., None]).sum(1))[0] for q in self.trees["M"])
        t = top(HM.P)
        self.line = np.where(over(HM.P, t), np.maximum(b - a, .002 * height), np.where(t < 0, np.minimum(b - a, -.002 * height), b - a))
        self.heads["HM"] = self.line > 0
        self.moved("HM", HM.P)

    def below(self, X):
        """How far places are under the line from the chin up to the nape, where collars stand higher."""
        L = self.face.at
        front, back = L[152], L[[234, 454]].mean(0)
        return front[2] + (L[2][2] - front[2]) * np.clip((X[:, 1] - front[1]) / (back[1] - front[1]) - .1, 0, 1) - X[:, 2]

    def grown(self, m, hair):
        """The hair of a mesh as far as it hangs together with that of the scalp: a white shirt is like white hair."""
        if not self.long:
            return hair * (self.below(m.P) < 0)
        A, lab = S.joined(m).tocoo(), W._lab(face_colours(m))
        step = np.linalg.norm((lab[A.row] - lab[A.col]) / (1.6, 1, 1), axis=1) > 5
        edge = np.bincount(A.row, step, len(m.P)) > 0  # it doesn't grow over a border of colours
        ok = (hair > .6) & ~edge
        _, of = connected_components(coo_matrix((ok[A.row] & ok[A.col], (A.row, A.col)), A.shape), directed=False)
        seeds = ok & (m.P[:, 2] > self.face.at[10][2])
        if not seeds.any():
            return 0 * hair
        size = np.bincount(of[seeds], minlength=of.max() + 1)
        on = np.isin(of, np.nonzero(size > .1 * seeds.sum())[0]) & ok
        A = A.tocsr()
        for _ in range(3):
            on = on | (A @ on.astype(float) > 0) & (hair > .3)
        return hair * on

    def _skin(self, lab):
        return np.clip(1.6 - np.linalg.norm((lab - self.bare) / (40, 11, 11), axis=1), 0, 1)

    def _cut(self, which, m, head, body, hair):
        from scipy.sparse.csgraph import breadth_first_order, maximum_flow

        T, lab = S.triangles(m)[0], W._lab(face_colours(m))
        N = S.normals(m.P, T)
        E = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1), axis=0)
        a, b = E.T
        v = m.P[b] - m.P[a]
        far = np.linalg.norm(v, axis=1) + 1e-9
        alike = np.exp(-(np.linalg.norm((lab[a] - lab[b]) / (1.6, 1, 1), axis=1) / 9) ** 2)
        flat = np.exp(-(np.maximum(-((N[b] - N[a]) * v).sum(1) / far, 0) / .35) ** 2)
        below = self.below(m.P)
        jaw = 1 + 2 * np.clip((.010 * self.height - below[E].mean(1)) / (.008 * self.height), 0, 1)  # not along the jaw's own crease
        w = far * (.05 + .95 * alike * flat) * jaw
        at = np.where(head, 0, np.where(body, 1, 2))
        free = np.nonzero(at == 2)[0]
        at[free] = 2 + np.arange(len(free))
        i, j = at[a], at[b]
        k = (i != j) & ~((i < 2) & (j < 2))
        w = np.maximum((w[k] / np.median(far) * 1000).astype(np.int32), 1)
        G = coo_matrix((np.r_[w, w], (np.r_[i[k], j[k]], np.r_[j[k], i[k]])), (len(free) + 2,) * 2, dtype=np.int32).tocsr()
        # What lies near is the near mesh's as far as that reaches, a collar, lapels and a bow tie with it: so much for each centimetre of it.
        area = np.bincount(T.ravel(), np.repeat(np.linalg.norm(np.cross(m.P[T[:, 1]] - m.P[T[:, 0]], m.P[T[:, 2]] - m.P[T[:, 0]]), axis=1) / 6, 3), len(m.P))[free]
        low = np.clip(below[free] / (.010 * self.height), 0, 1)
        much = area * 50 / np.median(far) * 1000
        to0, to1 = (np.r_[0, 0, much * x].astype(np.int32) for x in (low, 0 * low))
        node = np.arange(len(free) + 2)
        G = G + coo_matrix((np.r_[to0, to1], (np.r_[0 * node, node], np.r_[node, 0 * node + 1])), G.shape, dtype=np.int32).tocsr()
        G.sum_duplicates()
        G.setdiag(0)
        G.eliminate_zeros()
        G = G.astype(np.int32)
        left = G - maximum_flow(G, 0, 1).flow
        left.data[left.data < 0] = 0
        left.eliminate_zeros()
        mine = np.zeros(len(free) + 2, bool)
        mine[breadth_first_order(left, 0, return_predecessors=False)] = True
        self.heads[which] = mine[at]
        self.moved(which, m.P)

    def moved(self, which, P):
        on = self.heads[which]
        self.trees[which] = cKDTree(P[on]), cKDTree(P[~on])

    def far(self, X, which):
        """How far places are from the border, above 0 on the head's side."""
        a, b = (t.query(X)[0] for t in self.trees[which])
        return np.where(a < b, b, -a)

    def of(self, m, which, hair):
        """What of a mesh is worn there and stands on the shoulders, 0 to 1."""
        skin = self._skin(W._lab(face_colours(m)))
        below = self.below(m.P) / self.height
        out = (1 - skin) * (1 - np.clip(self.grown(m, hair) * 1.5, 0, 1)) * np.clip((below + .005) / .02, 0, 1)
        # An earring or a helmet's strap goes with the head: worn at the neck is what hangs together down to the shoulders.
        A = S.joined(m).tocoo()
        ok = out > .3
        _, of = connected_components(coo_matrix((ok[A.row] & ok[A.col], (A.row, A.col)), A.shape), directed=False)
        low = np.zeros(of.max() + 1)
        np.maximum.at(low, of[ok], below[ok])
        out *= low[of] > .05
        if out.max() > .5:  # a neck comes to rest towards its collar, or the skin there would be drawn out like rubber
            d = cKDTree(m.P[out > .5]).query(m.P, workers=8)[0] / self.height
            out = np.maximum(out, np.clip(1.15 - d / .014, 0, 1) * np.clip(below / .01, 0, 1) * (1 - self.grown(m, hair)))
        _, mean = bound._joined(m)
        for _ in range(4):
            out = .5 * out + .5 * (mean @ out)
        return out


def crumbless(m, h, wide, log=print):
    """The generated head without the small pieces that its cut leaves lying on our face: ends of a moustache that hang together with nothing."""
    _, of = connected_components(S.joined(m), directed=False)
    n = of.max() + 1
    small = np.max([ndi.maximum(m.P[:, j], of, np.arange(n)) - ndi.minimum(m.P[:, j], of, np.arange(n)) for j in range(3)], 0) < .16 * wide
    on = cKDTree(h.face.P).query(m.P, workers=8)[0]
    gone = small & (ndi.mean(on, of, np.arange(n)) < .05 * wide) & (ndi.mean(h.edge(m.P), of, np.arange(n)) > .08 * wide)
    if gone.any():
        log(f"{int(gone.sum())} crumbs taken off the face")
        m = without(m, gone[of[m.F[:, 0]]])
    return m


def outermost(m, deep):
    """Which points of a mesh have none of its own surface above them, looking the same way, within so far."""
    N = S.normals(m.P, S.triangles(m)[0])
    d, i = cKDTree(m.P).query(m.P, 48, distance_upper_bound=deep, workers=8)
    ok, i = np.isfinite(d), np.minimum(i, len(m.P) - 1)
    v = m.P[i] - m.P[:, None]
    up = np.einsum("nkj,nj->nk", v, N)
    side = np.linalg.norm(v - up[..., None] * N[:, None], axis=2)
    return ~(ok & (up > .13 * deep) & (side < .5 * up) & (np.einsum("nkj,nj->nk", N[i], N) > .3)).any(1)


def lined(m, others, deep, far, log=print):
    """How far each point of a generated mesh goes in where it is an inner side that lies close under an outer one, its own or one of `others`: thinned, the one would stick out of
    the other as chips. It is led away and not taken away, for what no view shows is at times the back of a lock that the next turn of the head does."""
    T = S.triangles(m)[0]
    N, seen = S.normals(m.P, T), S.outside(m.P, T, extra=[(x.P, S.triangles(x)[0]) for x in others], size=700)
    hid = np.nonzero(~seen)[0]
    P, N_ = np.concatenate([m.P, *(x.P for x in others)]), np.concatenate([N, *(S.normals(x.P, S.triangles(x)[0]) for x in others)])
    d, i = cKDTree(P).query(m.P[hid], 64, distance_upper_bound=deep, workers=8)
    near, i = np.isfinite(d), np.minimum(i, len(P) - 1)
    ok = near & (np.einsum("nkj,nj->nk", N_[i], N[hid]) < -.4)
    ahead = np.einsum("nkj,nj->nk", P[i] - m.P[hid][:, None], N[hid]) / np.maximum(d, 1e-9)
    room = np.where(near & (ahead > .5), d, np.inf).min(1)  # to the inner side across, of a thin lock, or to what is worn over it
    go = np.zeros(len(m.P))
    go[hid] = np.where((ok & (ahead < 0)).any(1), np.minimum(far, .35 * room), 0)
    log(f"{int((go > 0).sum())} points of an inner side led further in")
    return np.where(seen, 0, smooth(m, go, 3))[:, None] * N


def without(m, gone):
    """A mesh without some of its faces."""
    F, uv = m.F[~gone], m.uv[~gone]
    used, back = np.unique(F, return_inverse=True)
    return Mesh(m.P[used], back.reshape(F.shape), uv, {k: v[used] for k, v in m.W.items()}, {k: v[used] for k, v in m.keys.items()}, m.look, m.pictures, m.divide)


def without_too(m, gone, *values):
    """The same, and values of its points."""
    used = np.unique(m.F[~gone])
    return without(m, gone), *(v[used] for v in values)


def sliced(m, g, *values):
    """A mesh of triangles cut along the line where the numbers `g` of its points are 0, so that the line is smooth and not one of the old edges; its new
    points come after the old ones. Also `g` and other values of its points, as far as the new ones have them."""
    T, uv = S.triangles(m)
    g = g.astype(float).copy()
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    for a, b in (E.T, E[:, ::-1].T):  # a line that passes next to a point goes through it
        k = (g[a] * g[b] < 0) & (np.abs(g[a]) < .18 * np.abs(g[a] - g[b]))
        g[a[k]] = 0
    sign = np.sign(g)[T]
    lone, half = np.full(len(T), -1), np.full(len(T), -1)
    for i in range(3):
        a, b, c = sign[:, i], sign[:, (i + 1) % 3], sign[:, (i + 2) % 3]
        lone[(a * b < 0) & (a * c < 0)] = i
        half[(a == 0) & (b * c < 0)] = i
    stay, turn = (lone < 0) & (half < 0), lambda i, k: (np.arange(3)[None] + i[k][:, None]) % 3  # noqa: E731
    made, at = {}, []

    def between(a, ua, b, ub):
        n = len(m.P)
        key = np.minimum(a, b) * n + np.maximum(a, b)
        at.append(key)
        x, y = key // n, key % n
        s = g[x] / (g[x] - g[y])
        w = np.where(a == x, s, 1 - s)[:, None]
        return key, ua * (1 - w) + ub * w
    out, places = [T[stay]], [uv[stay]]
    new = lambda key: -1 - key  # numbered when all are known  # noqa: E731
    k = np.nonzero(lone >= 0)[0]
    r = turn(lone, k)
    a, b, c = np.take_along_axis(T[k], r, 1).T
    A, B_, C = np.take_along_axis(uv[k], r[..., None], 1).transpose(1, 0, 2)
    (p, Up), (q, Uq) = between(a, A, b, B_), between(a, A, c, C)
    for t, u in (((a, new(p), new(q)), (A, Up, Uq)), ((new(p), b, c), (Up, B_, C)), ((new(p), c, new(q)), (Up, C, Uq))):
        out.append(np.stack(t, 1)), places.append(np.stack(u, 1))
    k = np.nonzero(half >= 0)[0]
    r = turn(half, k)
    a, b, c = np.take_along_axis(T[k], r, 1).T
    A, B_, C = np.take_along_axis(uv[k], r[..., None], 1).transpose(1, 0, 2)
    p, Up = between(b, B_, c, C)
    for t, u in (((a, b, new(p)), (A, B_, Up)), ((a, new(p), c), (A, Up, C))):
        out.append(np.stack(t, 1)), places.append(np.stack(u, 1))
    F, uv = np.concatenate(out), np.concatenate(places)
    keys = np.unique(np.concatenate(at))
    x, y = keys // len(m.P), keys % len(m.P)
    s = g[x] / (g[x] - g[y]) if len(keys) else np.zeros(0)
    F = np.where(F < 0, len(m.P) + np.searchsorted(keys, -1 - F), F)

    def more(v):
        if v.dtype.kind in "bi":
            return np.concatenate([v, np.where(s < .5, v[x], v[y]) if v.dtype.kind == "i" else v[x] & v[y]])
        w = s.reshape(-1, *[1] * (v.ndim - 1))
        return np.concatenate([v, v[x] * (1 - w) + v[y] * w])
    one = Mesh(more(m.P), np.c_[F, F[:, 2]], np.concatenate([uv, uv[:, 2:]], 1), {k: more(v) for k, v in m.W.items()}, {k: more(v) for k, v in m.keys.items()}, m.look, m.pictures, m.divide)
    return one, np.concatenate([g, np.zeros(len(keys))]), *(more(v) for v in values)


def smooth(m, g, rounds):
    _, mean = bound._joined(m)
    for _ in range(rounds):
        g = .5 * g + .5 * (mean @ g)
    return g


def pieces(m, gone, least, normals=None, lock=None):
    """A mesh without the faces that are `gone`, and without what hangs together with fewer faces than `least`, or than twelve times that where a cut left it. `normals` it is lit by and the points to `lock` go with it to `relief.light`."""
    torn = np.zeros(len(m.P), bool)
    torn[m.F[gone]] = True
    m, normals, lock, torn = without_too(m, gone, normals, np.zeros(len(m.P), bool) if lock is None else lock, torn)
    T, n = S.triangles(m)[0], len(m.P)
    _, of = connected_components(coo_matrix((np.ones(2 * len(T)), (np.r_[T[:, 0], T[:, 1]], np.r_[T[:, 1], T[:, 2]])), (n, n)), directed=False)
    least = np.where(np.bincount(of, torn, n) > 0, 12, 1) * least
    m, normals, lock = without_too(m, (np.bincount(of[T[:, 0]], minlength=n) < least)[of[m.F[:, 0]]], normals, lock)
    m.normals, m.lock = normals, lock
    return m


def eyes_of(person, face, balls, iris=None, picture=None, log=print):
    """The eyes: how large the iris and the pupil are and of which colour, from the picture that the head was made from, or from the head."""
    im = face.picture if picture is None else np.asarray(Image.open(picture).convert("RGB"))
    xy = S.found(im, "face")
    if xy is None:
        im = face.picture
        xy = S.found(im, "face")
    wide = np.ptp(xy[W.OVAL, 0])
    got = []
    for s, ids in W.IRIS.items():
        q, r0 = xy[ids[0], :2], np.linalg.norm(xy[list(ids)[1:], :2] - xy[ids[0], :2], axis=1).mean()
        a = np.radians(np.r_[-25:26:3, 155:206:3, 60:121:6])  # to both sides and down: the upper lid hides the rest
        r = np.linspace(.05, 2.6, 103)
        X = q + r0 * r[:, None, None] * np.stack([np.cos(a), np.sin(a)], 1)
        c = S.looked_up(im[::-1], np.stack([X[..., 0] / im.shape[1], 1 - X[..., 1] / im.shape[0]], -1)) / 255
        l = np.median(c @ (.3, .59, .11), 1)
        rise = np.convolve(l, np.r_[np.ones(4), 0, -np.ones(4)] / 4, "same")
        rise[:5] = rise[-5:] = 0
        i1 = 20 + rise[20:].argmax()  # to the white
        within = l[:max(int(i1 * .92), 8)]
        dark, light = np.percentile(within, 5), np.percentile(within, 92)
        i0 = 3 + np.argmax(within[3:] > dark + .4 * (light - dark))  # from the pupil
        ring = c[int(i0 * 1.1) + 1:int(i1 * .88)].reshape(-1, 3)
        ring = ring[ring.mean(1) > np.percentile(ring.mean(1), 40)] if len(ring) else np.full((1, 3), .3)
        got.append((r[i1] * r0 / wide * face.wide / balls[s][1], r[i0] / r[i1], np.median(ring, 0)))
    size, pupil = np.clip(np.mean([g[0] for g in got]), .3, .85), float(np.clip(np.mean([g[1] for g in got]), .28, .62))
    look = float(np.arcsin(size))
    tone = np.mean([g[2] for g in got], 0) if iris is None else iris
    log(f"an iris {np.degrees(look):.0f} degrees wide each way, its pupil {pupil:.2f} of it, of colour {np.round(tone * 255) if iris is None else iris}")
    return look, pupil, tone


def placed(H, M, log=print):
    """The size, turn and shift that lay a head `H` on that of a whole figure `M`, two faces: first by what the detector finds on both, then by the
    surfaces, for a small face of a whole figure is found badly."""
    w = np.minimum(H.sure, M.sure)[:468]
    w[W.OVAL] *= .5
    w[[*range(11, 18), 0, *W.LIPS]] *= .2
    k, R, t = W.similar(H.at[:468], M.at[:468], w)
    T, _ = S.triangles(M.mesh)
    N, tree = S.normals(M.mesh.P, T), cKDTree(M.mesh.P)
    TH, _ = S.triangles(H.mesh)
    NH = S.normals(H.mesh.P, TH)
    up = H.at[10] - H.at[152]
    on = np.nonzero((np.linalg.norm(H.mesh.P - H.at[1], axis=1) < 1.5 * H.wide) & ((H.mesh.P - H.at[152]) @ up > -.05 * up @ up))[0]
    on = np.random.default_rng(0).choice(on, min(len(on), 12000), replace=False)
    X, NX = H.mesh.P[on], NH[on]
    for i in range(30):
        Y = k * X @ R.T + t
        d, j = tree.query(Y, 1)
        ok = (np.einsum("ni,ni->n", N[j], NX @ R.T) > .5)
        ok &= d < np.percentile(d[ok], 80)
        c = Y - N[j] * ((Y - M.mesh.P[j]) * N[j]).sum(1)[:, None]
        k, R, t = W.similar(X[ok], c[ok], np.ones(ok.sum()))
    log(f"the head goes there {k:.3f} times as large, {np.median(d[ok]) * 1000:.1f} mm from the figure's own")
    return k, R, t


def lids_of(rims, balls, look, face):
    """How both eyes' lids move."""
    brows = {"R": face.at[[46, 53, 52, 65, 55]], "L": face.at[[276, 283, 282, 295, 285]]}
    return {s: Lid(*rims[s], *balls[s][:2], look, brows[s]) for s in "LR"}


def shut(P, keys, balls, look, face):
    """The shapes of the lids made to these eyes, and how they move."""
    skin = np.zeros(len(P), bool)
    skin[np.unique(W.skin_faces())] = True
    on = lambda X, c_, s_: (X[c_] * s_[..., None]).sum(1)  # noqa: E731
    rims = {s: [on(P, *arc) for arc in W.our_rims()[s]] for s in "LR"}
    lids = lids_of(rims, balls, look, face)
    least, lining = W.over_ball(), W.lining()
    for side, s in (("Left", "L"), ("Right", "R")):
        lid = lids[s]
        c, r = balls[s][:2]
        to = lambda a, lower=1.0: np.where((skin & (np.linalg.norm(P - c, axis=1) < 2.8 * r))[:, None], lid.moved(P, a, least, lining, lower) - P, 0)  # noqa: B023, E731
        D = with_lashes(P, to(1), c, s)
        keys["eyeBlink" + side], keys[f"eyeBlink{side}.mid"] = W.THEIRS(D), W.THEIRS(with_lashes(P, to(.5), c, s) - D / 2)
        up, _ = W.our_rims()[s]
        tall = on(D, *up)[8:17, 2].mean()
        t, h, _ = lid.polar(P)
        under = np.interp(t, lid.t, (lid.hu + lid.hl) / 2) > h
        for n in ("eyeWide", "eyeLookDown", "eyeLookUp"):  # the upper lid by so much of the same way, the lower one as it was made
            was = OURS(W.behind_rims(keys[n + side]))
            lid.part = getattr(lid, "part", {}) | {n: float(np.clip(on(was, *up)[8:17, 2].mean() / tall, -.35, .75))}
            keys[n + side] = W.THEIRS(with_lashes(P, to(lid.part[n], 0) + was * under[:, None], c, s))
    return keys, lids


def with_lashes(P, D, c, s):
    """How far each point goes, `D`, with the lashes standing on the edge of their lid and turned with it about the ball."""
    i, on = W.roots()[s]
    D, at, by = D.copy(), P[on].mean(1), D[on].mean(1)
    a, b = np.arctan2(at[:, 2] - c[2], c[1] - at[:, 1]), np.arctan2((at + by)[:, 2] - c[2], c[1] - (at + by)[:, 1])
    t = .7 * (b - a)  # how far the lid turns, up
    o = P[i] - at
    turned = np.stack([o[:, 0], np.cos(t) * o[:, 1] + np.sin(t) * o[:, 2], np.cos(t) * o[:, 2] - np.sin(t) * o[:, 1]], 1)
    D[i] = by + turned - o
    return D


def headed(face, numbers, iris=None, lashes=None, picture=None, log=print, **look):
    """A person with the generated head whose face was found, and our face in it."""
    p = Person("one", **numbers)
    plain = OURS(p.body.P)
    P, put = W.laid_on(plain, face, log=log)
    P, balls = W.balls_in(P, face, log=log)
    P = W.set_back(P, W.follow(B.carried(W.THEIRS(P), 40), W.THEIRS(P)), log)
    p.body.P = W.THEIRS(P)
    angle, pupil, tone = eyes_of(p, face, balls, iris, picture, log)
    keys, lids = shut(P, W.follow(B.carried(p.body.P, 40), p.body.P), balls, angle, face)
    log("the upper lid's part of a blink: " + ", ".join(f"{k} {v:.2f}" for k, v in lids["L"].part.items()))
    keys = play.tuned(P, keys | play.brow_shapes(P) | play.cheek_shapes(P, balls), log)
    p.__dict__["shapes"] = keys
    p.eyes(**dict(dict(iris=np.clip(np.asarray(tone) * .85, 0, 1) if iris is None else iris, size=float(np.arcsin(min(np.sin(angle) * 1.06, .9))) - .60, pupil=pupil), **look))
    p.look = angle
    man = numbers.get("gender", .5) >= .5
    eye = np.mean([np.ptp((P[c] * w[..., None]).sum(1)[:, 0]) for c, w in (W.our_rims()[s][0] for s in "LR")]) / face.wide
    p.wear("teeth_base").wear("tongue01")
    p.meshes["teeth_row"] = finish.teeth(p.meshes["teeth_base"], W.size_of(P), drawn=eye > .225)
    h = Headed(p, face, lambda rims: lids_of(rims, balls, angle, face), lids, edge_dark=.40 if man else .55, log=log)
    if lashes:
        p.wear(lashes)
    else:
        p.meshes["lashes"] = finish.lashes(h.rims, h.rims_go, balls, man, drawn=eye > .225)
    for n in ("teeth_base", "tongue01"):  # a mouth is dark inside, whatever lamp stands before it
        paint.deepened(p.meshes[n], P[:, 1][np.unique(B.base()[2]["helper-lower-teeth"][..., 0])].min(), .024 * W.size_of(P))
    rest = play.at_rest(P, balls, angle)
    log("at rest it has " + ", ".join(f"{a:.2f} of {k}" for k, a in rest.items() if k.endswith("Left")))
    return p, face, h, balls, put, plain, rest


def face_colours(m):
    """A colour for each point of a mesh, sRGB from 0 to 1."""
    f = object.__new__(W.Face)
    f.mesh = m
    return f.colours


def whole(figure, head, numbers, height, turn=0, picture=None, whole_picture=None, wear="", who="", log=print, **how):
    """A figure that acts from a generated one, `figure`, and its head generated close: the meshes, the bones, and the person with its card."""
    M, H = glb.static(figure, height, turn=turn, log=log), glb.static(head, 1.0, log=log)
    if whole_picture:
        paint.as_in_picture(M, whole_picture, "pose", log)
    if picture:
        paint.as_in_picture(H, picture, "face", log)
    sk = Skeleton(M, log)
    fm, fh = W.Face(M, log=log), W.Face(H, log=log)
    face = fh.moved(*placed(fh, fm, log))
    p, face, h, balls, put, plain, rest = headed(face, numbers, picture=picture, log=log, **how)
    laid = OURS(p.body.P)
    names, ups, _, D = p.rig
    q = Person("one", **numbers)
    flesh = np.median(W._lab(face.colours[face.skin > .9]), 0)
    lab = W._lab(face_colours(M))
    sk.bare = {s: c for s, f in sk.hands.items() if f.ok and (c := hands.bare(f, lab, flesh)) is not None}
    Q, joints = posed(q, sk, put)
    at = {n: i for i, n in enumerate(names)}
    DA = all_weights()
    keep, ring = our_part()
    g = np.clip((DA[:, at["head"]] + DA[:, at["neck03"]] + DA[:, at["eye.L"]] + DA[:, at["eye.R"]]) * 1.3, 0, 1)
    g[np.unique(W.skin_faces()[keep])] = 1
    Q = Q * (1 - g[:, None]) + laid * g[:, None]
    for s in "LR":
        joints[f"eye.{s}"] = balls[s][0]
    p.body.P = W.THEIRS(Q)
    p.__dict__["rig"] = names, ups, W.THEIRS(np.array([joints[n] for n in names])), D
    # The head from one mesh, the body from the other. The cut goes round the collar, as far out as the head's own mesh reaches.
    locks = paint.hair(face.mesh, laid, face, log)
    skin = np.unique(W.skin_faces())
    T3 = W.skin_triangles()
    up = DA[:, [at[n] for n in ("neck01", "neck02", "neck03", "head")]].sum(1)
    tree = cKDTree(Q[skin])

    def of_head(X):
        d, i = tree.query(X, 12)
        w = 1 / np.maximum(d, .004 * height) ** 2
        return (up[skin[i]] * w).sum(1) / w.sum(1)
    base = joints["neck01"] * .6 + (joints["upperarm01.L"] + joints["upperarm01.R"]) / 2 * .4
    half = np.linalg.norm(joints["upperarm01.L"] - joints["upperarm01.R"]) / 2
    TM, _ = S.triangles(M)
    # A white shirt is like white hair, a brown cloak like brown hair: whether any hangs below the chin the author's sentence says.
    long_ = not who or bool(re.search(r"braid|plait|pigtail|ponytail|tresses|dreadlock|long[^,;]* hair|hair[^,;]{0,10} (long|loose|down|over (her|his|the)|to (her|his|the)) ?(shoulder|waist|back|chest)?|shoulder-length", who.lower()))
    # The near mesh has the better bust too: it is bent onto the figure below the chin, and the figure's stuffs take its colours.
    HM, L = crumbless(h.rest, h, face.wide, log), face.at
    nape = L[[234, 454]].mean(0)
    below = lambda X: L[152][2] + (L[2][2] - L[152][2]) * np.clip((X[:, 1] - L[152][1]) / (nape[1] - L[152][1]) - .1, 0, 1) - X[:, 2]  # noqa: E731
    if locks is not None:
        tone = np.median(W._lab(face.colours[locks > .9]), 0)
        locks_ = np.clip(1.8 - np.linalg.norm((W._lab(face_colours(HM)) - tone) / (30, 14, 14), axis=1), 0, 1)
        HM = finish.combed(HM, locks_ if long_ else locks_ * (below(HM.P) < 0), face.wide, face.mesh, log)
    free = bust.ease(below(HM.P) / (.03 * height)) * bust.ease(h.edge(HM.P) / (.012 * height) - .4)
    tint = W._lab(face_colours(HM)), W._lab(face_colours(M))
    HM.P = bust.bent(HM, M, free, tint, height, log)
    deep = np.nonzero(free > .9)[0]
    d, i = cKDTree(M.P).query(HM.P[deep], 6)
    ok = np.einsum("nkj,nj->nk", S.normals(M.P, TM)[i], S.normals(HM.P, S.triangles(HM)[0])[deep]) > .6
    k = i[np.arange(len(i)), ok.argmax(1)]
    ok = ok.any(1) & (d[:, 0] < .006 * height) & (np.linalg.norm(tint[0][deep] - tint[1][k], axis=1) < 45)
    if ok.sum() > 500:
        off_, n_ = paint.moved(M, tint[1][k[ok]], tint[0][deep[ok]])
        log(f"the figure's stuffs take the near one's colours, {np.average(np.linalg.norm(off_, axis=1), weights=n_):.0f} away in the mean")
        lab = W._lab(face_colours(M))
        sk.bare = {s: c for s in sk.bare if (c := hands.bare(sk.hands[s], lab, flesh)) is not None}
    # What is worn is the figure's throughout, collar and all: two pictures of one coat never lie so well on each other that no gap opens between them.
    worn_ = sewn.Seen({"figure": M}, height).cloth
    from_head, fM = cKDTree(HM.P).query(M.P)[0], of_head(M.P)
    away = np.linalg.norm(M.P - base, axis=1)
    for R in np.arange(.95, .44, -.05) * half:
        shell = (np.abs(away - R) < .1 * half) & (fM < .5)
        if shell.sum() > 20 and (from_head[shell] < .09 * half + .004).mean() > .93:
            break

    def of_top(X, f):
        """Above 0 what is the head's, 1 a band further in."""
        return np.maximum((R - np.linalg.norm(X - base, axis=1)) / (.3 * half), (f - .5) / .3)
    log(f"head and body meet {R * 100:.0f} cm round the neck")
    likes_ = np.median(W._lab(face.colours[locks > .9]), 0) if locks is not None else None
    worn = Collar(M, HM, face, lambda X: of_top(X, of_head(X)), lambda m: 0 * m.P[:, 0] if likes_ is None else np.clip(1.8 - np.linalg.norm((W._lab(face_colours(m)) - likes_) / (30, 14, 14), axis=1), 0, 1), height, long_)
    unit = .3 * half
    # The line between head and body is drawn smooth over the triangles, and the head's are cut along it. Next to our own face, which ends on the head at
    # the jaw, the head stays as it is, however high a collar stands.
    HM, line = sliced(HM, np.maximum(smooth(HM, worn.line, 12), .004 * height * np.clip(3 - h.edge(HM.P) / (.005 * height), -1e9, 1)))
    calms = lambda: np.clip(h.edge(HM.P) / (.008 * height) - .5, 0, 1)[:, None]  # noqa: E731
    calm = calms()
    worn.heads["HM"] = line > 0
    fH = line / unit
    t = np.clip(1.1 - 1.1 * fH, 0, 1)
    t = t * t * (3 - 2 * t)
    c, s = W.nearest(M.P, TM, HM.P)
    there = (M.P[c] * s[..., None]).sum(1)
    # Only skin goes over into skin and cloth into cloth: a neck in a collar keeps its colour, stays inside it and turns in it.
    kinds = [worn._skin(W._lab(face_colours(m))) for m in (HM, M)]
    kinds = smooth(HM, np.clip(1.6 - 2.4 * np.abs(kinds[0] - (kinds[1][c] * s).sum(1)), 0, 1), 3)
    ok = (np.linalg.norm(there - HM.P, axis=1) < .035 * height) & (kinds > .5)
    # What lies near the line goes with it, all that lies on each other by the same way: a collar's flap stays on its shirt.
    outer = outermost(HM, .006 * height)
    ring = ok & outer & (fH <= .02) & (fH > -.4) & (np.einsum("ni,ni->n", (S.normals(M.P, TM)[c] * s[..., None]).sum(1), S.normals(HM.P, S.triangles(HM)[0])) > .3)
    if ring.sum() > 30:
        near = np.nonzero((fH < 1) & (fH > -1.5))[0]
        go = bust.field(HM.P[ring], (there - HM.P)[ring], np.ones(ring.sum()), HM.P[near], .012 * height)
        HM.P[near] += go * bust.ease(1 - np.maximum(fH[near], 0))[:, None] * calm[near]
    to = W.nearest(M.P, TM, HM.P)
    there, NT = ((x[to[0]] * to[1][..., None]).sum(1) for x in (M.P, S.normals(M.P, TM)))
    w = (np.clip(1 - np.maximum(fH, 0) / .1, 0, 1) * (fH > -.4) * (np.linalg.norm(there - HM.P, axis=1) < .004 * height) * kinds)[:, None]
    snap = (there - HM.P) * w * calm
    snap[~outer] = snap[outer][cKDTree(HM.P[outer]).query(HM.P[~outer])[1]]
    HM.P = HM.P + snap
    NH = S.normals(HM.P, S.triangles(HM)[0])  # and it is lit as one skin across it
    w = (np.clip(1.2 - np.maximum(fH, 0) / .5, 0, 1) * (fH > -.4) * np.clip((np.einsum("ni,ni->n", NH, NT) - .3) / .3, 0, 1) * (np.linalg.norm(there - HM.P, axis=1) < .006 * height) * kinds)[:, None]
    NH = NH * (1 - w) + NT * w
    lit = NH / np.maximum(np.linalg.norm(NH, axis=1, keepdims=True), 1e-9)
    worn.moved("HM", HM.P)
    alike = W._lab(face_colours(HM)) - (W._lab(face_colours(M))[c] * s[..., None]).sum(1)
    t = t * kinds * smooth(HM, np.clip(2.2 - np.linalg.norm(alike / (22, 9, 9), axis=1), 0, 1), 10)
    paint.led_into(HM, t * ok, M, TM)
    # Hair has the head's bones and its own, the rest that of our body as far as the figure's inside leads to it; where head and body meet they go alike.
    tone = np.median(W._lab(face.colours[locks > .9]), 0) if locks is not None else None
    like = lambda m: np.clip(1.8 - np.linalg.norm((W._lab(face_colours(m)) - tone) / (30, 14, 14), axis=1), 0, 1) if tone is not None else np.zeros(len(m.P))  # noqa: E731
    more = [] if not long_ else bound.braids((HM, M), (like(HM), like(M)), face.at[152], face.at[[234, 454]].mean(0), height, log)
    bare = np.median(W._lab(h.face.pictures["skin"][::64, ::64].reshape(-1, 3) / 255.0), 0)
    inside, M0 = bound.Inside(M, height), M
    fleshy = lambda m: np.clip(1.6 - np.linalg.norm((W._lab(face_colours(m)) - bare) / (40, 11, 11), axis=1), 0, 1)  # noqa: E731
    M.W = {"#bones": np.zeros((len(M.P), 1)), "#hair": worn.grown(M, like(M)), "#skin": fleshy(M), "#on": np.full(len(M.P), -1)}
    told = np.zeros(len(M.P), int)
    for s_ in "LR":
        arm = bound.Arm(M, *bound.by_surface(M, Q, W.skin_triangles(), D, names, inside, ask=True), joints, s_)
        if arm.grown:
            M.W["#on"] = np.where(arm.on, 9, -1)
            M, a, b = bound.cut_loose(M, arm.on, None, np.zeros(len(M.P)), 9, seam=arm.seam)
            told = np.r_[told, np.zeros(len(M.P) - len(told), int)] + arm.told(M.P, M.W["#on"] == 9, height)
            log(f"the {'left' if s_ == 'L' else 'right'} arm taken off the flank along {a} faces, {b} holes closed")
    for m in (M, HM):
        m.W = {"#bones": bound.by_surface(m, Q, W.skin_triangles(), D, names, inside, np.clip(told, -1, 1) if m is M else None), "#hair": worn.grown(m, like(m)) if not long_ else like(m), "#skin": fleshy(m), "#on": np.full(len(m.P), -1), "#cloth": worn_(m) if m is M else 0 * m.P[:, 0]}
        # Clothes at the neck stand on the shoulders: a collar, a tie, a helmet's ring don't stretch when the head goes up.
        necks = [at[n] for n in ("neck01", "neck02", "neck03", "head")]
        go = m.W["#bones"][:, necks] * (.9 * worn.of(m, "M" if m is M else "HM", m.W["#hair"]))[:, None]
        m.W["#bones"][:, necks] -= go
        m.W["#bones"][:, at["spine01"]] += go.sum(1)
        for j, b in enumerate(more):
            m.W["#on"][b.of(m, m.W["#hair"])] = j
    k = (t * ok)[:, None]
    HM.W["#bones"] = HM.W["#bones"] * (1 - k) + (M.W["#bones"][c] * s[..., None]).sum(1) * k
    HM.W["#on"] = np.where(k[:, 0] > .5, M.W["#on"][c[np.arange(len(c)), s.argmax(1)]], HM.W["#on"])
    top, line_at = [at[n] for n in ("neck01", "neck02", "neck03", "head")], cKDTree(HM.P)
    for j, b in enumerate(more):
        HM, *a = bound.cut_loose(HM, HM.W["#on"] == j, b, HM.W["#hair"], j, top)
        M, *c = bound.cut_loose(M, M.W["#on"] == j, b, M.W["#hair"], j, top)
        log(f"the {b.side} braid taken off along {a[0] + c[0]} faces, {a[1] + c[1]} holes closed")
    ours, off, sunk = {}, np.zeros(len(M.P), bool), np.zeros(len(M.P))
    old = {0: "young", 1: "middleage", 2: "old"}[int(numbers.get("age", 30) > 42) + int(numbers.get("age", 30) > 62)] + "_caucasian_" + ("male" if numbers.get("gender", .5) >= .5 else "female")
    for s, tone_ in sk.bare.items():
        one = ours[f"hand.{s}"] = hands.Ours(Q, DA, names, s, joints, sk.hands[s], M0, lab, paint.rgb(.6 * tone_ + .4 * flesh), old)
        off[:len(M0.P)] |= one.gone
        sunk[:len(M0.P)] += one.under
        if not one.sleeve:  # where it lies on the arm it goes as that does, or a ring shows round a raised arm
            c, s_ = W.nearest(M.P, S.triangles(M)[0], one.mesh.P)
            to = (M.W["#bones"][c] * s_[..., None]).sum(1)
            for i, n in enumerate(names):
                now = one.mesh.W.get(n, 0) * (1 - one.on_arm) + to[:, i] * one.on_arm
                if now.max() > 1e-3:
                    one.mesh.W[n] = now
        log(f"{'left' if s == 'L' else 'right'} hand: ours, {'out of a sleeve' if one.sleeve else 'on a bare arm'}, for {one.gone.sum()} points")
    # Along the line the head lies on the body's skin; beyond it its edge goes under that, and before it the body's goes under the head's.
    d, i = line_at.query(HM.P)  # where a braid was cut off there are more points
    line, lit = np.where(d < 1e-9, line[i], np.where(line[i] == 0, -1e-6, line[i])), lit[i]
    mm, fM = height / 1700, worn.far(M.P, "M") / unit
    TM, TH = S.triangles(M)[0], S.triangles(HM)[0]
    NM, NH = S.normals(M.P, TM), S.normals(HM.P, TH)
    c, s = W.nearest(HM.P, TH, M.P)
    of_line = (line[c] * s).sum(1)
    to = ((HM.P - NH * (.3 * mm + .4 * np.clip(line, 0, 6 * mm))[:, None])[c] * s[..., None]).sum(1) - M.P
    far = np.linalg.norm(to, axis=1)
    alike = np.einsum("ni,ni->n", (NH[c] * s[..., None]).sum(1), NM) > .3
    own = M.W["#cloth"] < .5
    under = own & (of_line > 0) & (fM < .7) & (M.W["#on"] < 0) & ((fM > -.02) & (far < .02 * height) | (M.W["#skin"] > .5) & (far < .004 * height)) & alike
    MP = M.P + drawn_over(M, np.where(under[:, None], to, 0), under, under, own & (of_line <= 0) & (of_line > -.15 * unit) & (fM > -.35) & (M.W["#on"] < 0) & (far < .02 * height))
    c, s = W.nearest(M.P, TM, HM.P)
    q, n = ((x[c] * s[..., None]).sum(1) for x in (M.P, NM))
    out = ((HM.P - q) * n).sum(1)  # how far it stands out of the body
    past, calm = (line < 0) & (HM.W["#on"] < 0), calms()
    led = past & (np.linalg.norm(HM.P - q, axis=1) < .02 * height) & (np.einsum("ni,ni->n", NH, n) > .3)
    HM.P = np.where(led[:, None] & (calm > .5), q - n * (.1 * mm + .35 * np.clip(-line, 0, 10 * mm))[:, None], HM.P + NH * (.15 * mm * (np.abs(line) < 3 * mm))[:, None])
    shows = past & ~led & (out > -.3 * mm) & (calm[:, 0] > .5)
    M.P = MP - NM * sunk[:, None]
    lock = np.abs(line) < 1e-9
    HM = pieces(HM, (line[HM.F[:, :3]].max(1) < -.2 * unit) | shows[HM.F].any(1), 60, lit, lock)
    HM.P = HM.P + lined(HM, [h.face, M], .005 * height, .0024 * height, log) * np.clip(h.edge(HM.P) / (.05 * face.wide) - .4, 0, 1)[:, None]  # not at the edge of the face, or it opens there
    # What is worn ends where it was cut, the skin a little further in, under the head's.
    ends = smooth(M, fM - .06 - .18 * np.clip(M.W["#skin"] * 1.5 - .25, 0, 1), 8)
    ends = np.where((of_line < .24 * unit) & (M.W["#skin"] > .5), np.minimum(ends, -.01), ends)
    ends = np.minimum(ends, .5 - smooth(M, M.W["#cloth"], 2))
    M, ends, off, NM = sliced(M, ends, off, NM)
    body = pieces(M, (ends[M.F[:, :3]].max(1) > 1e-9) & (ends[M.F[:, :3]].min(1) >= 0) | off[M.F].any(1), 60, NM / np.maximum(np.linalg.norm(NM, axis=1, keepdims=True), 1e-9))
    body.P = body.P + lined(body, [HM, h.face], .005 * height, .0024 * height, log)
    keys, likes = {k: OURS(d) for k, d in p.shapes.items() if ".mid" not in k}, []
    for m, kk in ((HM, keys), (body, {})):
        on, bones = m.W["#on"], m.W["#bones"] * (m.W["#on"] < 0)[:, None]
        likes.append((m.W["#hair"], m.W["#skin"]))
        m.W = {}
        for j, b in enumerate(more):
            w = b.weights(m.P) * (on == j)[:, None]
            bones[:, at["head"]] += w[:, 0]
            m.W |= {n: w[:, i + 1] for i, n in enumerate(b.names)}
        m.W |= {n: bones[:, i] for i, n in enumerate(names) if bones[:, i].max() > 1e-3}
        _, m.keys = carried_to(m, Q, W.skin_faces(), D[:, :1], kk, .12 * face.wide)
        if m is HM:
            h.joined(HM)
    names, ups, heads = list(names), list(ups), [joints[n] for n in names]
    for b in more:
        for n, up, x in zip(b.names, ["head", *b.names], b.at):
            names.append(n), ups.append(names.index(up)), heads.append(x)
    p.__dict__["rig"] = names, ups, W.THEIRS(np.array(heads)), np.concatenate([D, np.zeros((len(D), 3 * len(more)))], 1)
    p.hangs = {}
    away = lambda b, r: [b, *map(float, joints[b]), r]  # noqa: E731
    for b in more:
        p.hangs[("left" if b.side == "L" else "right") + " braid"] = dict(bones=b.names, gives=[.25, .45, .6], swings=[1.9, .3], falls=0, to=[float(x) for x in b.at[3]], before=[away("spine01", .8 * half), away("spine03", .8 * half)])
    gloss = paint.told(M0, "gloss")
    of = cKDTree(M0.P)
    if gloss is not None and not any(x in wear for x in ("leather", "silk", "satin", "rubber", "latex", "metal", "bronze", "iron", "armour", "armor", "patent", "oilskin", "plastic", "vinyl")):
        gloss = np.where(M0.P[:, 2] > .07 * height, np.maximum(gloss, .56), gloss)  # but for the shoes: it takes velvet and wool for leather at times
    for m, (hair, skin) in zip((HM, body), likes):
        paint.stuffs(m, skin, hair, None if gloss is None else gloss[of.query(m.P)[1]])
    paint.skin_of_face(h.face, face)
    for m in (h.face, *(v.mesh for v in ours.values())):
        m.pictures["flesh"] = np.full((8, 8), 255, np.uint8)
    p.flesh, p.lit = face.wide / .145, ["face", "head", "figure", *(["neck"] if "neck" in p.meshes else []), *ours]
    p.under = cloth.under(Q, D[:, :len(DA[0])], list(p.rig[0])[:len(DA[0])], [HM, body, h.face, *(v.mesh for v in ours.values())], log=log)
    throat = (fleshy(HM) > .5) & (HM.P[:, 2] < face.at[152][2])
    if (neck := cloth.neck(p.under, face, [HM, h.face, body], paint.rgb(.5 * flesh + .5 * np.median(W._lab(face_colours(HM))[throat], 0) if throat.any() else flesh))) is not None:
        p.meshes["neck"] = neck
    if locks is not None and (scalp := cloth.scalp(p.under, face, [HM, h.face], paint.rgb(np.median(W._lab(face.colours[locks > .9]), 0) * (.55, 1, 1)))) is not None:
        p.meshes["scalp"] = scalp
    hair_, bare_ = (x[S.triangles(HM)[0]].mean(1) for x in likes[0])
    p.parts = cloth.parts(body, W._lab(face_colours(body)), likes[1][1], joints, height, wear, log)
    p.parts_near = ["skin", "hair", "clothes"], np.where(hair_ > np.maximum(bare_, .4), 1, np.where(bare_ > .4, 0, 2))
    play.rested([h.face, HM, *(m for m in p.meshes.values() if m.keys)], rest)
    h.tucked()
    if "lashes" in p.meshes and p.meshes["lashes"].divide == 0:
        finish.before(p.meshes["lashes"], h.face.P, h.skin, balls, face.wide)
    p.state = dict(Q=Q, D=D, names=list(p.rig[0]), shapes={k: OURS(d) for k, d in p.shapes.items()}, rest=rest, hair={"head": likes[0][0], "figure": likes[1][0]}, skin={"head": likes[0][1], "figure": likes[1][1]}, at=face.at, wide=face.wide, joints=joints, height=height, flesh=flesh, bare=list(sk.bare), look=dict(h.face.look), balls=balls)
    log(f"a face of {len(h.face.F)}, a head of {len(HM.F)}, a body of {len(body.F)} faces")
    return p, {"face": h.face, "head": HM, "figure": body, **{k: v.mesh for k, v in ours.items()}, **p.meshes}, sk, face


def shaped(m, **by):
    """A mesh with some of its shapes on, as a draft shows it."""
    P = m.P.copy()
    for k, x in by.items():
        for n in (k, k + "Left", k + "Right"):
            if n in m.keys:
                P += x * m.keys[n]
            if n + ".mid" in m.keys:
                P += x * (1 - x) * 4 * m.keys[n + ".mid"]
    return Mesh(P, m.F, m.uv, m.W, {}, m.look, m.pictures, m.divide)


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument("figure"), a.add_argument("head"), a.add_argument("out", type=Path)
    for n, v in (("height", 1.7), ("age", 30), ("gender", .5), ("weight", .5), ("turn", 0)):
        a.add_argument("--" + n, type=float, default=v)
    a.add_argument("--picture", help="what the head was made from"), a.add_argument("--whole-picture", help="what the figure was made from"), a.add_argument("--iris"), a.add_argument("--lashes")
    a.add_argument("--who", default="", help="who it is, in the author's words"), a.add_argument("--keep", help="a file for the figure before it is thinned")
    a.add_argument("--wear", default="", help="what they have on, in the author's words"), a.add_argument("--much", type=float, default=1.0, help="so many times the usual triangles; 0: all of them")
    a = a.parse_args()
    t = time.time()
    say = lambda *x: print(f"{time.time() - t:5.1f} s", *x, flush=True)  # noqa: E731
    p, meshes, sk, face = whole(a.figure, a.head, dict(age=a.age, gender=a.gender, weight=a.weight), a.height, a.turn, picture=a.picture, whole_picture=a.whole_picture, wear=a.wear, who=a.who, iris=a.iris, lashes=a.lashes, log=say)
    a.out.mkdir(parents=True, exist_ok=True)
    names, ups, heads, _ = p.rig
    surface = np.concatenate([meshes[k].P for k in ("face", "head", "figure")])
    if a.keep:
        with open(a.keep, "wb") as f:
            pickle.dump((p.under, p.parts, meshes, names, p.state, p.parts_near), f)
    was = {k: (of, meshes[k].P, S.triangles(meshes[k])[0]) for k, of in (("figure", p.parts), ("head", p.parts_near))}
    meshes = one.one(meshes, p.state, sliced, pieces, a.wear, log=say)
    p.lit = [k for k in p.lit if k in meshes]
    was |= {k: (meshes[k].parts, meshes[k].P, S.triangles(meshes[k])[0]) for k in ("face", "figure")}
    kinds = meshes["figure"].kinds
    if a.much:
        meshes = relief.light(meshes, a.much, log=say)
    for k, (of, *old) in was.items():
        meshes[k].parts = of[0], cloth.told_again(old, of[1], meshes[k])
    meshes["figure"] = sewn.lined(meshes["figure"], kinds, p.state, say)
    write_figure(a.out, meshes, names, ups, OURS(heads))
    np.savez_compressed(a.out / f"{a.out.name}.under.npz", **p.under)
    p.name = a.out.name
    (a.out / f"{a.out.name}.card.toml").write_text(p.card(surface, inside=["teeth_base", "teeth_row", "tongue01"]))
    say("written", a.out)
    np.savez(a.out / "joints.npz", names=names, at=OURS(heads), up=[-1 if u is None else u for u in ups])


if __name__ == "__main__":
    main()
