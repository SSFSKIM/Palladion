"""From a generated figure, and the same person's head generated close, to a figure that acts.

    actor.py <figure.glb> <head.glb|-> <figures/name> --height 1.22 --age 7 --gender 0 [--picture figure.jpg]

1. The face: MakeHuman's laid on the generated one (`wrap.py`). 2. The body: joints are found in a picture of the figure from the front, their depth is
the middle between its front and its back; our body, posed and stretched so, gives each point of the mesh its bones. 3. What of the head isn't face (hair,
ears, neck, a beard) goes with ours too, by its joints and its shapes. The colours of the face are the head's own, with eyes and mouth taken out."""
from __future__ import annotations

import argparse
import time
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix, diags
from scipy.spatial import cKDTree

import body as B
import glb
import seen as S
import wrap as W
from body import OURS
from people import Mesh, Person, write_figure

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
        hands = 0
        for s in "LR":
            w, e = self.J[f"wrist.{s}"], self.J[f"lowerarm01.{s}"]
            along = (w - e) / np.linalg.norm(w - e)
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
                hands += 1
                for n, (a, b_, c_) in FINGERS.items():
                    for k, i in zip((1, 2, 3), (a, b_, c_)):
                        self.J[f"finger{n}-{k}.{s}"] = best[1][i]
        # The trunk hangs between hips and shoulders.
        hip, top = (self.J["upperleg01.L"] + self.J["upperleg01.R"]) / 2, (self.J["upperarm01.L"] + self.J["upperarm01.R"]) / 2
        self.hip, self.top = hip, top
        log(f"a body of {tall:.2f} m, shoulders {np.linalg.norm(self.J['upperarm01.L'] - self.J['upperarm01.R']):.2f} wide, {hands} hands found")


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
        # The hand: by its knuckles where they were found.
        mine = [f"finger{n}-1.{s}" for n in (2, 3, 4, 5)]
        if mine[0] in sk.J:
            a = np.array([H[at[n]] for n in [*mine, f"wrist.{s}", f"finger1-1.{s}"]])
            b = np.array([sk.J[n] for n in mine] + [sk.J[f"wrist.{s}"], sk.J[f"finger1-1.{s}"]])
            kh, Rh, th = W.similar(a, b, np.array([1, 1, 1, 1, 2, .7]))
            M[f"wrist.{s}"] = kh * Rh, th
            for n in FINGERS:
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


def without(m, gone):
    """A mesh without some of its faces."""
    F, uv = m.F[~gone], m.uv[~gone]
    used, back = np.unique(F, return_inverse=True)
    return Mesh(m.P[used], back.reshape(F.shape), uv, {k: v[used] for k, v in m.W.items()}, {k: v[used] for k, v in m.keys.items()}, m.look, m.pictures, m.divide)


def pieces(m, least):
    """Takes out what hangs together with fewer faces than this."""
    from scipy.sparse.csgraph import connected_components

    T = m.F[:, :3]
    n, of = connected_components(coo_matrix((np.ones(len(T) * 2), (np.r_[T[:, 0], T[:, 1]], np.r_[T[:, 1], T[:, 2]])), (len(m.P),) * 2), directed=False)
    size = np.bincount(of[T[:, 0]], minlength=n)
    return without(m, size[of[T[:, 0]]] < least)
