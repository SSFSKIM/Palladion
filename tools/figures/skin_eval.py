"""The points of the meshes that a rig bends, for many moments: shape keys, skin, lattice, corrective smooth, thickness, subdivision.

`Skins(file, rig)` takes what `blend_skin.py` wrote; `skins.points(name, state, until=)` gives moments x points x 3 at rest in the rig's
space. The stages are those of the artist's mesh in the artist's order; the engine's are held against these."""
import json

import numpy as np

import turns as T
from rig_eval import _piece


class Mesh:
    def __init__(self, name, A, meta):
        self.name, self.meta = name, meta
        for k, v in A.items():
            setattr(self, k.replace(".", "_"), v)
        self.keys = [(*k, A[f"key{i}.at"], A[f"key{i}.by"]) for i, k in enumerate(meta["keys"])]
        self.n = len(self.points)


class Skins:
    def __init__(self, path, rig):
        Z = dict(np.load(path, allow_pickle=False))
        self.rig, meta, by = rig, json.loads(str(Z.pop("meta"))), {}
        for k, v in Z.items():
            m, a = k.split("/", 1)
            by.setdefault(m, {})[a] = v
        self.meshes = {n: Mesh(n, by[n], m) for n, m in meta.items() if "stages" in m}
        self.lattices = {n: {**m, **by[n]} for n, m in meta.items() if "hooks" in m}
        for m in self.meshes.values():
            self._bind(m)

    def _bind(self, m):
        """Weights over plain joints: a place along a curved bone lies between two of its pieces, which is settled at rest."""
        joints, rows = {}, []
        for g, name in enumerate(m.meta["groups"]):
            b, at = self.rig.bones.get(name), np.nonzero(m.weight_group == g)[0]
            if b is None or not b["deform"] or not len(at):
                continue
            p, w = m.weight_point[at], m.weight[at]
            if "curved" not in b:
                rows.append((p, np.full(len(p), joints.setdefault((name, None), len(joints))), w))
                continue
            y = m.points[p] @ b["back"][1, :3] + b["back"][1, 3]
            i, f = _piece(y / b["length"], b["curved"]["segments"])
            for k, part in ((i, w * (1 - f)), (i + 1, w * f)):
                on = part > 0
                rows.append((p[on], np.array([joints.setdefault((name, int(q)), len(joints)) for q in k[on]], int), part[on]))
        m.joints = list(joints)
        P, J, W = (np.concatenate(x) if rows else np.zeros(0) for x in zip(*rows))
        order = np.lexsort((J, P))
        m.p, m.j, m.w = P[order].astype(int), J[order].astype(int), W[order]
        total = np.bincount(m.p, m.w, m.n)
        m.w, m.loose = m.w / np.maximum(total, 1e-30)[m.p], total <= 1e-4

    def palette(self, m, state):
        out = np.zeros((state.n, len(m.joints), 4, 4))
        rest = {}
        for i, (b, piece) in enumerate(m.joints):
            K = state.matrix(b)
            if piece is not None:
                if b not in rest:
                    rest[b] = np.linalg.inv(state.rest_pieces(b)[0] if state.rest_pieces(b).ndim == 4 else state.rest_pieces(b))
                K = K @ state.pieces(b)[:, piece] @ rest[b][piece]
            out[:, i] = K @ self.rig.bones[b]["back"]
        return out

    def key_values(self, m, state):
        out = []
        for name, v, lo, hi, _, _ in m.keys:
            x = state.driven(f'key_blocks["{name}"].value', 0, "keys:" + m.name)
            out.append(np.full(state.n, v) if x is None else np.clip(x, lo, hi))
        return out

    def points(self, name, state, until="end"):
        m, n = self.meshes[name], state.n
        P = np.repeat(m.points[None], n, 0)
        for (_, _, _, _, at, by), v in zip(m.keys, self.key_values(m, state)):
            if v.any():
                P[:, at] += by[None] * v[:, None, None]
        for s in m.meta["stages"]:
            kind = s["kind"]
            if kind == "skin":
                P = self._skin(m, P, self.palette(m, state), s["volume"])
                if until == "skin":
                    return P[:, ~m.hidden] if any(q["kind"] == "mask" for q in m.meta["stages"][:m.meta["stages"].index(s)]) else P
            elif kind == "lattice":
                P = self._lattice(s, P, state)
            elif kind == "smooth":
                P = self._smooth(m, s, P)
            elif kind == "solidify":
                if until == "cage":
                    return P
                raise NotImplementedError(kind)
            elif kind == "subdivide" and until == "end":
                raise NotImplementedError(kind)
        return P[:, ~m.hidden]

    def _skin(self, m, P, K, volume):
        n = len(P)
        if volume:
            return self._by_dual(m, P, K)
        out = np.empty_like(P)
        for t in range(n):
            q = np.einsum("ijk,ik->ij", K[t][m.j][:, :3, :3], P[t][m.p]) + K[t][m.j][:, :3, 3]
            for c in range(3):
                out[t, :, c] = np.bincount(m.p, q[:, c] * m.w, m.n)
        out[:, m.loose] = P[:, m.loose]
        return out

    def _by_dual(self, m, P, K):
        """Turns blended as turns: each joint's own stretch first, then the dual quaternions."""
        out = np.empty_like(P)
        for t in range(len(P)):
            M = K[t]
            R = T.right_angles(M)[:, :3, :3]
            q = T.to_quat(R)
            S = np.swapaxes(R, 1, 2) @ M[:, :3, :3]
            tr = M[:, :3, 3]
            w, x, y, z = q.T
            a, b, c = tr.T
            d = .5 * np.stack([-a * x - b * y - c * z, a * w + b * z - c * y, -a * z + b * w + c * x, a * y - b * x + c * w], 1)
            first = np.zeros(m.n, int)
            first[m.p[::-1]] = m.j[::-1]
            sign = np.where((q[m.j] * q[first[m.p]]).sum(1) < 0, -1., 1.) * m.w
            add = lambda X, W: np.stack([np.bincount(m.p, X[:, i] * W, m.n) for i in range(X.shape[1])], 1)  # noqa: E731
            Q, D = add(q[m.j], sign), add(d[m.j], sign)
            p = add(np.einsum("ijk,ik->ij", S[m.j], P[t][m.p]), m.w)
            l = np.linalg.norm(Q, axis=1, keepdims=True)
            l[l == 0] = 1
            Q, D = Q / l, D / l
            r = T.from_quat(Q)
            w, v, dw, dv = Q[:, :1], Q[:, 1:], D[:, :1], D[:, 1:]
            move = 2 * (w * dv - dw * v + np.cross(v, dv))
            out[t] = np.einsum("ijk,ik->ij", r, p) + move
        out[:, m.loose] = P[:, m.loose]
        return out

    # -- lattice -------------------------------------------------------------------------
    def _lattice(self, s, P, state):
        l = self.lattices[s["lattice"]]
        moved = self._hooked(l, state)
        if moved is None:
            return P
        L, back, D = moved
        nu, nv, nw = l["counts"]
        q = np.einsum("tij,tpj->tpi", back[:, :3, :3], P) + back[:, None, :3, 3]
        rest, share = l["rest"], np.ones(P.shape[:2] + (1,))
        lo, hi = rest.min(0), rest.max(0)
        out = np.zeros_like(P)
        W, I = [], []
        for a, k in enumerate((nu, nv, nw)):
            step = (hi[a] - lo[a]) / (k - 1) if k > 1 else 1
            x = (q[..., a] - lo[a]) / step
            i = np.floor(x).astype(int)
            f = x - i
            if l["ways"][a] != "KEY_BSPLINE":
                raise ValueError("a lattice that goes as " + l["ways"][a])
            W.append(np.stack([(1 - f) ** 3 / 6, .5 * f ** 3 - f * f + 2 / 3, -.5 * f ** 3 + .5 * f * f + .5 * f + 1 / 6, f ** 3 / 6], -1))
            I.append(np.clip(i[..., None] + np.arange(-1, 3), 0, k - 1))
        t = np.arange(len(P))[:, None]
        for c in range(4):
            for b in range(4):
                for a in range(4):
                    at = I[0][..., a] + nu * (I[1][..., b] + nv * I[2][..., c])
                    out += (W[0][..., a] * W[1][..., b] * W[2][..., c])[..., None] * D[t, at]
        return P + np.einsum("tij,tpj->tpi", L[:, :3, :3], out) * s["strength"] * share

    def _hooked(self, l, state):
        """Where the lattice stands, and how far its points are out of their places; None where they all are in them."""
        if np.abs(l["points"] - l["rest"]).max() > 1e-6:
            raise ValueError("a lattice bent at rest")
        b = self.rig.bones[l["parent"]]
        up = state.matrix(l["parent"]).copy()
        up[:, :3, 3] += up[:, :3, 1] * b["length"]
        L = up @ np.array(l["inverse"]) @ np.array(l["basis"])
        back, D = np.linalg.inv(L), np.zeros((state.n, len(l["rest"]), 3))
        Q = np.repeat(l["rest"][None], state.n, 0)
        for h in l["hooks"]:
            M = back @ state.matrix(h["bone"]) @ np.array(h["inverse"])
            at = np.array(h["at"], int)
            if h["falloff"] == "NONE" or h["radius"] == 0:
                w = np.ones(len(at))
            else:
                w = np.clip(1 - np.linalg.norm(l["rest"][at] - np.array(h["center"]), axis=1) / h["radius"], 0, 1)
                w = {"LINEAR": w, "SMOOTH": 3 * w * w - 2 * w ** 3, "SPHERE": np.sqrt(np.maximum(2 * w - w * w, 0)), "ROOT": np.sqrt(w), "SHARP": w * w, "INVERSE_SQUARE": w * (2 - w), "CONSTANT": (w > 0) * 1.}[h["falloff"]]
            new = np.einsum("tij,pj->tpi", M[:, :3, :3], l["rest"][at]) + M[:, None, :3, 3]
            Q[:, at] += (new - np.einsum("pj->pj", l["rest"][at])) * (w * h["strength"])[None, :, None]
        D = Q - l["rest"]
        return None if np.abs(D).max() < 1e-7 else (L, back, D)

    # -- corrective smooth ---------------------------------------------------------------
    def _smooth(self, m, s, P):
        if not hasattr(m, "way"):
            a, b = m.edges.T
            count = np.bincount(np.r_[a, b], minlength=m.n)
            m.way = (np.r_[a, b], np.r_[b, a], s["factor"] / np.maximum(count, 1) * (m.smooth if hasattr(m, "smooth") else 1.))
            m.fan = _fan(m)
            soft = self._rounds(m, s, m.points[None])
            A, _ = _frames(m, soft)
            m.kept = np.einsum("cij,ci->cj", A[0], (m.points - soft[0])[m.corners])
        soft = self._rounds(m, s, P)
        A, w = _frames(m, soft)
        d = np.einsum("tcij,cj->tci", A, m.kept) * w[..., None]
        out = np.empty_like(P)
        for t in range(len(P)):
            total = np.maximum(np.bincount(m.corners, w[t], m.n), 1e-30)
            for c in range(3):
                out[t, :, c] = soft[t, :, c] + s["scale"] * np.bincount(m.corners, d[t, :, c], m.n) / total
        return out

    @staticmethod
    def _rounds(m, s, P):
        a, b, by = m.way
        P = P.copy()
        for _ in range(s["rounds"]):
            for t in range(len(P)):
                d = P[t][b] - P[t][a]
                P[t] += np.stack([np.bincount(a, d[:, c], m.n) for c in range(3)], 1) * by[:, None]
        return P


def _fan(m):
    """For each corner the point before it and the one after it in its face."""
    start = np.repeat(np.cumsum(m.face_sizes) - m.face_sizes, m.face_sizes)
    size, i = np.repeat(m.face_sizes, m.face_sizes), np.arange(len(m.corners))
    return m.corners[start + (i - start - 1) % size], m.corners[start + (i - start + 1) % size]


def _frames(m, P):
    """A frame at each corner, from the two edges that meet there, and the angle between them as its weight."""
    before, after = m.fan
    a, b = T.unit(P[:, before] - P[:, m.corners]), T.unit(P[:, m.corners] - P[:, after])
    z = T.unit(np.cross(a, b))
    x = T.unit(a + b)
    return np.stack([x, np.cross(z, x), z], -1), np.abs(np.arccos(np.clip((a * b).sum(-1), -1, 1)))
