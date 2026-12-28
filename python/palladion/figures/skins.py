"""The points of the meshes that a rig bends, for many moments: shape keys, skin, lattice, corrective smooth, thickness, subdivision.

`Skins(arrays, rig)` takes them as `blend_skin.py` writes them; `skins.points(name, state, until=)` gives moments x points x 3 at rest in the rig's
space. The stages are those of the artist's mesh in the artist's order; the engine's are held against these."""
import json

from . import turns as T
from .divide import Division
from .bones import _piece
from .tape import np


class Mesh:
    def __init__(self, name, A, meta):
        self.name, self.meta = name, meta
        for k, v in A.items():
            setattr(self, k.replace(".", "_"), v)
        self.keys = [(*k, A[f"key{i}.at"], A[f"key{i}.by"]) for i, k in enumerate(meta["keys"])]
        self.n = len(self.points)
        self.of = meta.get("of", name)  # the figure's mesh that it is another form of: whose drivers move its keys, and whose picture lies on it
        self.asks = {}


class _Meshes(dict):
    """The meshes of a figure's own, which one goes through; and by its name also one that was made for it (`Skins.more`)."""

    def __init__(self, those, more):
        super().__init__(those)
        self._more = more

    def __missing__(self, name):
        if self._more.get(name) is None:
            raise KeyError(name)
        return self._more[name]


class Skins:
    def __init__(self, arrays, rig):
        self.rig, meta, by = rig, json.loads(str(arrays["meta"])), {}
        for k, v in arrays.items():
            if k == "meta":
                continue
            m, a = k.split("/", 1)
            by.setdefault(m, {})[a] = v
        self.more = {}  # meshes that were made for the figure: `Mesh.of` is the one whose shape keys they share, and `asks` where the rig is told of each of their own (`tears.py`)
        self.meshes = _Meshes({n: Mesh(n, by[n], m) for n, m in meta.items() if "stages" in m}, self.more)
        self.lattices = {n: {**m, **by[n]} for n, m in meta.items() if "hooks" in m}
        for m in self.meshes.values():
            self._bind(m)
        self.unseen = {}  # what the rig bends and nobody sees: what a garment hangs from and meets (`garments.py`)

    def mesh(self, name):
        return self.meshes.get(name) or self.more.get(name) or self.unseen[name]

    def hide(self, name, A, meta):
        """Takes a mesh among those that are not seen. What is worked out of one goes by its name, so another is called otherwise."""
        m = self.unseen[name] = Mesh(name, A, meta)
        self._bind(m)

    def _bind(self, m):
        """The weights by bone, and the joints: one of a plain bone, one for each piece of a curved one."""
        m.joints, rows = [], []
        for g, name in enumerate(m.meta["groups"]):
            b, at = self.rig.bones.get(name), np.nonzero(m.weight_group == g)[0]
            if b is None or not b["deform"] or not len(at):
                continue
            k = b["curved"]["segments"] if "curved" in b else 0
            rows.append((m.weight_point[at], np.full(len(at), len(m.joints)), np.full(len(at), k), np.repeat((b["back"][1] / b["length"])[None], len(at), 0), m.weight[at]))
            m.joints += [(name, i if k else None) for i in range(k + 1)]
        m.p, m.first, m.pieces, m.along, m.w = (np.concatenate(x) for x in zip(*rows))
        total = np.bincount(m.p, m.w, m.n)
        m.w, m.loose = m.w / np.maximum(total, 1e-30)[m.p], total <= 1e-4
        X = np.array(m.meta["matrix"], float)
        m.own = None if np.abs(X - np.eye(4)).max() < 1e-7 else (X, np.linalg.inv(X))

    @staticmethod
    def _joints(m, P):
        """Which joints pull each point of one moment. Where a point lies along a curved bone goes by its shape keys too, so it is
        found at every moment."""
        y = np.einsum("ij,ij->i", m.along[:, :3], P[m.p]) + m.along[:, 3]
        curved = m.pieces > 0
        i, f = _piece(y, np.maximum(m.pieces, 1))
        i, f = np.where(curved, i, 0), np.where(curved, f, 0.)
        on = f > 0
        return np.r_[m.p, m.p[on]], np.r_[m.first + i, (m.first + i + 1)[on]], np.r_[m.w * (1 - f), (m.w * f)[on]]

    def palette(self, m, state):
        out, seen = np.zeros((state.n, len(m.joints), 4, 4)), {}
        for i, (b, piece) in enumerate(m.joints):
            if b not in seen:
                M, back = state.matrix(b), self.rig.bones[b]["back"]
                seen[b] = (M @ back)[:, None] if piece is None else M[:, None] @ state.pieces(b) @ np.linalg.inv(state.rest_pieces(b))[None] @ back
            out[:, i] = seen[b][:, piece or 0]
        return out

    @staticmethod
    def _moved(X, P):
        return P if X is None else P @ X[:3, :3].T + X[:3, 3]

    def key_values(self, m, state):
        out = []
        for name, v, lo, hi, _, _ in m.keys:
            if name in m.asks:
                bone, what = m.asks[name].split("|", 1)
                x = state.said.get((bone, what))
            else:
                x = state.driven(f'key_blocks["{name}"].value', 0, "keys:" + m.of)
            out.append(np.full(state.n, v) if x is None else np.clip(x, lo, hi))
        return out

    def points(self, name, state, until="end"):
        m, n = self.mesh(name), state.n
        P = np.repeat(m.points[None], n, 0)
        for (_, _, _, _, at, by), v in zip(m.keys, self.key_values(m, state)):
            if v.any():
                P[:, at] += by[None] * v[:, None, None]
        to, back = m.own or (None, None)  # from the mesh's own space to the rig's
        for s in m.meta["stages"]:
            kind = s["kind"]
            if kind == "skin":
                P = self._moved(back, self._skin(m, self._moved(to, P), self.palette(m, state), s["volume"]))
                if until == "skin":
                    return P[:, ~m.hidden] if any(q["kind"] == "mask" for q in m.meta["stages"][:m.meta["stages"].index(s)]) else P
            elif kind == "lattice":
                P = self._moved(back, self._lattice(s, self._moved(to, P), state))
            elif kind == "smooth":
                P = self._smooth(m, s, P)
            elif kind == "solidify":
                P = self._solid(m, s, P)
            elif kind == "subdivide" and until == "end":
                return self.division(name)(P if P.shape[1] != m.n else P[:, ~m.hidden])
        return P if P.shape[1] != m.n else P[:, ~m.hidden]

    def _skin(self, m, P, K, volume):
        n = len(P)
        if volume:
            return self._by_dual(m, P, K)
        out = np.empty_like(P)
        for t in range(n):
            p, j, w = self._joints(m, P[t])
            q = np.einsum("ijk,ik->ij", K[t][j][:, :3, :3], P[t][p]) + K[t][j][:, :3, 3]
            for c in range(3):
                out[t, :, c] = np.bincount(p, q[:, c] * w, m.n)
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
            pt, j, by = self._joints(m, P[t])
            first = np.zeros(m.n, int)
            first[pt[::-1]] = j[::-1]
            sign = np.where((q[j] * q[first[pt]]).sum(1) < 0, -1., 1.) * by
            add = lambda X, W: np.stack([np.bincount(pt, X[:, i] * W, m.n) for i in range(X.shape[1])], 1)  # noqa: E731
            Q, D = add(q[j], sign), add(d[j], sign)
            p = add(np.einsum("ijk,ik->ij", S[j], P[t][pt]), by)
            l = np.linalg.norm(Q, axis=1, keepdims=True)
            l[l == 0] = 1
            Q, D = Q / l, D / l
            r = T.from_quat(Q)
            w, v, dw, dv = Q[:, :1], Q[:, 1:], D[:, :1], D[:, 1:]
            move = 2 * (w * dv - dw * v + np.cross(v, dv))
            out[t] = np.einsum("ijk,ik->ij", r, p) + move
        out[:, m.loose] = P[:, m.loose]
        return out

    # -- what is drawn -------------------------------------------------------------------
    def cage(self, name):
        """The faces of what the stages before the subdivision leave: sizes, corners, and for each corner the author's own."""
        m = self.mesh(name)
        sizes, corners, start = m.face_sizes, m.corners, np.cumsum(m.face_sizes) - m.face_sizes
        own = np.arange(len(corners))
        if m.hidden.any():
            face = np.repeat(np.arange(len(sizes)), sizes)
            keep = np.bincount(face, m.hidden[corners], len(sizes)) == 0
            number = np.cumsum(~m.hidden) - 1
            own, sizes, corners = own[keep[face]], sizes[keep], number[corners[keep[face]]]
            start = np.cumsum(sizes) - sizes
        if any(s["kind"] == "solidify" for s in m.meta["stages"]):
            back = np.concatenate([np.arange(a + k - 1, a - 1, -1) for a, k in zip(start, sizes)])
            before, after = _around(sizes)
            a, b = corners, corners[after]
            key = np.minimum(a, b) * m.n + np.maximum(a, b)
            _, of, count = np.unique(key, return_inverse=True, return_counts=True)
            rim = np.nonzero(count[of] == 1)[0]
            quads = np.stack([corners[after[rim]], corners[rim], corners[rim] + m.n, corners[after[rim]] + m.n], 1)
            q_own = np.stack([own[after[rim]], own[rim], own[rim], own[after[rim]]], 1)
            own = np.concatenate([own, own[back], q_own.ravel()])
            corners = np.concatenate([corners, corners[back] + m.n, quads.ravel()])
            sizes = np.concatenate([sizes, sizes, np.full(len(rim), 4)])
        return sizes, corners, own

    def division(self, name, levels=None):
        """The surface that a mesh's cage goes to, with the points of so many levels, or as the artist has it."""
        m = self.mesh(name)
        if levels is not None and not hasattr(m, "divided"):
            m.few = getattr(m, "few", {})
            if levels not in m.few:
                m.few[levels] = self._division(name, levels)
            return m.few[levels]
        if levels is not None:
            return m.divided.but(levels)
        if not hasattr(m, "divided"):
            m.divided = self._division(name)
        return m.divided

    def _division(self, name, levels=None):
        m = self.mesh(name)
        sizes, corners, _ = self.cage(name)
        s = next(s for s in m.meta["stages"] if s["kind"] == "subdivide")
        on, number = np.nonzero(m.crease > 0)[0] if s["creases"] else [], np.where(m.hidden, -1, np.cumsum(~m.hidden) - 1)
        pairs = number[m.edges[on]].reshape(-1, 2)
        there = (pairs >= 0).all(1)
        return Division(sizes, corners, s["levels"] if levels is None else levels, sharp=(pairs[there], 10 * m.crease[on][there] ** 2))

    def _solid(self, m, s, P):
        """A second skin at `thickness` along the normals, as deep as the points' weights say."""
        if s["offset"] != -1 or s["even"] or not s["rim"]:
            raise ValueError(f"{m.name}: a thickness that isn't known")
        if not hasattr(m, "fan"):
            m.fan = _fan(m)
        before, after = m.fan
        out = []
        for p in P:
            a, b = T.unit(p[before] - p[m.corners]), T.unit(p[after] - p[m.corners])
            face = np.repeat(np.arange(len(m.face_sizes)), m.face_sizes)
            q = np.cross(p[m.corners], p[after])
            flat = T.unit(np.stack([np.bincount(face, q[:, c], len(m.face_sizes)) for c in range(3)], 1))
            w = np.arccos(np.clip((a * b).sum(1), -1, 1))
            N = T.unit(np.stack([np.bincount(m.corners, flat[face, c] * w, m.n) for c in range(3)], 1))
            by = s["thickness"] * (s["least"] + (1 - s["least"]) * m.thick)
            out.append(np.concatenate([p, p - N * by[:, None]]))
        return np.stack(out)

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
        L = up @ _whole(l["inverse"]) @ _whole(l["basis"])
        back = np.linalg.inv(L)
        Q = np.repeat(l["rest"][None], state.n, 0)
        for h in l["hooks"]:
            M = back @ state.matrix(h["bone"]) @ _whole(h["inverse"])
            at = np.array(h["at"], int)
            if h["falloff"] == "NONE" or h["radius"] == 0:
                w = np.ones(len(at))
            else:
                w = np.clip(1 - np.linalg.norm(l["rest"][at] - np.array(h["center"]), axis=1) / h["radius"], 0, 1)
                w = {"LINEAR": w, "SMOOTH": 3 * w * w - 2 * w ** 3, "SPHERE": np.sqrt(np.maximum(2 * w - w * w, 0)), "ROOT": np.sqrt(w), "SHARP": w * w, "INVERSE_SQUARE": w * (2 - w), "CONSTANT": (w > 0) * 1.}[h["falloff"]]
            new = np.einsum("tij,pj->tpi", M[:, :3, :3], l["rest"][at]) + M[:, None, :3, 3]
            Q[:, at] += (new - np.einsum("pj->pj", l["rest"][at])) * (w * h["strength"])[None, :, None]
        D = Q - l["rest"]
        return (L, back, D) if (np.abs(D) >= 1e-7).any() else None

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


def _whole(M):
    """A matrix from a file, whose corner is 1 but for a rounding."""
    M = np.array(M, float)
    M = M / M[3, 3]
    M[3] = 0, 0, 0, 1
    return M


def _around(sizes):
    """For each corner the one before it and the one after it in its face."""
    start = np.repeat(np.cumsum(sizes) - sizes, sizes)
    size, i = np.repeat(sizes, sizes), np.arange(int(sizes.sum()))
    return start + (i - start - 1) % size, start + (i - start + 1) % size


def _fan(m):
    before, after = _around(m.face_sizes)
    return m.corners[before], m.corners[after]


def _frames(m, P):
    """A frame at each corner, from the two edges that meet there, and the angle between them as its weight."""
    before, after = m.fan
    a, b = T.unit(P[:, before] - P[:, m.corners]), T.unit(P[:, m.corners] - P[:, after])
    z = T.unit(np.cross(a, b))
    x = T.unit(a + b)
    return np.stack([x, np.cross(z, x), z], -1), np.abs(np.arccos(np.clip((a * b).sum(-1), -1, 1)))
