"""The hands of a generated figure. Bare ones make place for ours. Of others (gloves) the fingers are traced on the mesh: a finger is what still stands
alone when the hand is cut across ever further from the wrist, as the surface goes; of fingers that hang together the fan is shared out among four."""
from __future__ import annotations

import numpy as np
from scipy.sparse import coo_matrix, identity
from scipy.sparse.csgraph import connected_components, dijkstra

import seen as S


def _apart(D, E, least):
    """The heights of `D` over a graph that stand at least `least` over the pass to a higher one: `{top: (pass, points above it)}`."""
    order = np.argsort(-D)
    up, of, tops, out = np.full(len(D), -1), {}, {}, {}
    near = [[] for _ in D]
    for a, b in E:
        near[a].append(b), near[b].append(a)

    def root(i):
        while up[i] != i:
            up[i] = up[up[i]]
            i = up[i]
        return i
    for i in order:
        roots = {root(j) for j in near[i] if up[j] >= 0}
        up[i] = i
        if not roots:
            tops[i], of[i] = i, [i]
            continue
        keep = max(roots, key=lambda r: D[tops[r]])
        for r in roots - {keep}:
            if D[tops[r]] - D[i] >= least:
                out.setdefault(tops[r], (D[i], list(of[r])))
                if D[tops[keep]] - D[i] >= least:
                    out.setdefault(tops[keep], (D[i], list(of[keep])))
            of[keep] += of.pop(r)
            up[r] = keep
        up[i] = keep
        of[keep].append(i)
    return out


def _way(P, d, n=9):
    """The middle line of a finger from its tip on: `d`, how far each of its points is from the tip along the surface."""
    long = np.percentile(d, 96)
    at = [P[np.abs(d - x) < .75 * long / n] for x in np.linspace(.12, .94, n) * long]
    line = np.array([(np.percentile(q, 4, axis=0) + np.percentile(q, 96, axis=0)) / 2 for q in at if len(q) > 3])
    for _ in range(2):
        line[1:-1] = .5 * line[1:-1] + .25 * (line[:-2] + line[2:])
    tip = P[d < .06 * long + 1e-9].mean(0)
    return np.concatenate([[tip], line])


def _on(line, s):
    """The place so far along a line, and on past its end the way it went."""
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
    if s <= far[-1]:
        return np.array([np.interp(s, far, line[:, i]) for i in range(3)])
    e = line[-1] - line[-3]
    return line[-1] + e / np.linalg.norm(e) * (s - far[-1])


class Found:
    """The end of an arm on a generated mesh, from a wrist on: its points, how far each is from the wrist along the surface, its lay and its size."""

    def __init__(self, m, wrist, elbow, tall):
        along = (wrist - elbow) / np.linalg.norm(wrist - elbow)
        T = S.triangles(m)[0]
        s = (m.P - wrist) @ along
        k = np.nonzero((s > -.012 * tall) & (np.linalg.norm(m.P - wrist - .06 * tall * along, axis=1) < .115 * tall))[0]
        new = np.full(len(m.P), -1)
        new[k] = np.arange(len(k))
        F = new[T]
        F = F[(F >= 0).all(1)]
        self.ok, self.tall, self.wrist, self.k = False, tall, wrist, k
        self.P = P = m.P[k]
        if len(P) < 100:
            return
        self.E = E = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1), axis=0)
        w = np.linalg.norm(P[E[:, 0]] - P[E[:, 1]], axis=1) + 1e-9
        self.G = coo_matrix((np.r_[w, w], (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (len(P),) * 2).tocsr()
        _, of = connected_components(self.G, directed=False)
        self.mine = of == np.bincount(of).argmax()
        start = np.nonzero(self.mine & (np.abs(s[k]) < .008 * tall))[0]
        if len(start) < 4:
            return
        self.D = dijkstra(self.G, indices=start, min_only=True)
        self.D[~np.isfinite(self.D)] = 0
        self.far = self.D.max()
        self.ok = self.far > .05 * tall
        self.x, self.y = _palm(P, self.D, wrist, along, self.far)
        mid = P[(self.D > .35 * self.far) & (self.D < .5 * self.far)] @ self.y
        self.wide = np.ptp(np.percentile(mid, (3, 97))) if len(mid) > 8 else 0.0

    def around(self, low, high):
        """How thick the arm is there, its middle line's radius."""
        s = (self.P - self.wrist) @ self.x / self.tall
        q = self.P[self.mine & (s > low) & (s < high)]
        q = q - q.mean(0)
        return float(np.median(np.linalg.norm(q - (q @ self.x)[:, None] * self.x, axis=1))) if len(q) > 8 else None


def fingers(f):
    """The joints of each finger of a `Found` hand from the palm out and its tip, `{1 to 5: four places}`, the thumb first; None where no thumb stands
    apart from the rest."""
    if not f.ok:
        return None
    P, D, G, E, mine, wrist, tall, x, y = f.P, f.D, f.G, f.E, f.mine, f.wrist, f.tall, f.x, f.y
    far, tops = D.max(), {}
    for top, (low, q) in _apart(D, E, .0045 * tall).items():
        if D[top] > max(.055 * tall, .5 * far):
            tops[top] = low, np.array(q)
    turn = lambda X: np.arctan2((X - wrist) @ y, (X - wrist) @ x)  # noqa: E731
    order = sorted(tops, key=lambda t: turn(P[t]))
    if len(order) < 2:
        return None
    # The thumb is the one at an end that leaves the hand nearest the wrist and ends nearest it, with the widest gap beside it.
    gap = lambda a, b: np.linalg.norm(P[a] - P[b]) / far  # noqa: E731
    ends = [tops[order[i]][0] / D[order[i]] + .6 * D[order[i]] / far - .5 * gap(order[i], order[j]) for i, j in ((0, 1), (-1, -2))]
    if ends[1] < ends[0]:
        order = order[::-1]
    thumb, rest = order[0], order[1:]
    if len(rest) > 4:
        rest = sorted(sorted(rest, key=lambda t: tops[t][0] - D[t])[:4], key=order.index)

    def seen(t):
        """What of a finger stands alone: its middle line."""
        q = tops[t][1]
        d = dijkstra(G[q][:, q], indices=int(np.nonzero(q == t)[0][0]))
        return _way(P[q], np.where(np.isfinite(d), d, 0))
    length = lambda line: np.linalg.norm(np.diff(line, axis=0), axis=1).sum()  # noqa: E731
    line = seen(thumb)
    whole = np.clip(length(line) / .6, .45 * D[thumb], .8 * D[thumb])
    a = [_on(line, f * whole) for f in (.26, .57)]
    back = wrist - a[1]
    root = a[1] + back / np.linalg.norm(back) * min(.43 * whole, .75 * np.linalg.norm(back))
    out = {1: np.array([root, a[1], a[0], line[0]])}
    k = (D > .62 * far) & mine
    if len(rest) < 4:  # fingers that hang together: the fan they make has room for four
        k[tops[thumb][1]] = False
        k = np.nonzero(k)[0]
        if len(k) < 12:
            return None
        t = turn(P[k])
        lo, hi = np.percentile(t, (2, 98))
        side = np.sign(turn(P[thumb]) - (lo + hi) / 2)
        edge = np.linspace(hi if side > 0 else lo, lo if side > 0 else hi, 5)
        slots = [k[(t - a) * (t - b) <= 0] for a, b in zip(edge, edge[1:])]
        if min(len(q) for q in slots) < 3:
            return None
        rest = [q[D[q].argmax()] for q in slots]
        tips = [P[q[D[q] > D[q].max() - .012 * tall]].mean(0) for q in slots]
        lines, share = [None] * 4, .48
    else:
        lines = [seen(t) for t in rest]
        share = float(np.clip(np.percentile([length(q) / D[t] for q, t in zip(lines, rest)], 80) / .79, .32, .54))
        tips = [q[0] for q in lines]
    for i, (t, line, tip) in enumerate(zip(rest, lines, tips), 2):
        whole = share * D[t]
        if line is not None and length(line) > .62 * .79 * whole:
            e, back = line[-1] - line[-3], wrist - line[-1]
            back = e / np.linalg.norm(e) + back / np.linalg.norm(back)
            rest_ = max(whole - length(line), .1 * whole)
            line = np.concatenate([line, [line[-1] + back / np.linalg.norm(back) * rest_]])
        else:  # too little of it stands alone to say its way: toward the wrist, the knuckles half as far apart as the tips
            off = tip - wrist
            to = wrist + .5 * (off - off @ x * x) - tip
            line = tip + to / np.linalg.norm(to) * whole * np.linspace(0, 1, 9)[:, None]
        out[i] = np.array([_on(line, whole), _on(line, .52 * whole), _on(line, .23 * whole), line[0]])
    return out


def _palm(P, D, wrist, along, far):
    """The hand's own plane: along it and across it."""
    X = P[D > .35 * far]
    x = X.mean(0) - wrist
    x /= np.linalg.norm(x)
    Y = X - X.mean(0)
    Y = Y - (Y @ x)[:, None] * x
    return x, np.linalg.svd(Y, full_matrices=False)[2][0]


def bare(f, colours, skin):
    """Whether a hand is of the colour of the face's `skin`, not gloved: then its colour, else None. All in Lab."""
    c = colours[f.k][f.mine & (f.D > .25 * f.far)]
    own = np.median(c, 0)
    like = np.linalg.norm((c - own) / (2.5, 1, 1), axis=1) < 14
    return own if np.linalg.norm((own - skin)[1:]) < 20 and abs(own[0] - skin[0]) < 34 and like.mean() > .6 else None


class Ours:
    """Our own hand in the place of a generated one. A hand is so small a part of a generated figure that its fingers hang together, are bent or are
    six; ours has five that close to a fist. It goes on into the sleeve; on a bare arm it is led into the arm's surface and colour."""

    def __init__(self, Q, D, names, side, joints, f, m, colours, tone, skin, levels=1):
        from body import base
        import wrap as W
        from headed import finer
        from people import Mesh, _find, material, picture

        at = {n: i for i, n in enumerate(names)}
        w, tall = joints[f"wrist.{side}"], f.tall
        x = joints[f"finger3-1.{side}"] - w
        x /= np.linalg.norm(x)
        arm = D[:, [i for n, i in at.items() if n.endswith("." + side) and n.startswith(("lowerarm", "wrist", "finger"))]].sum(1)
        a = w - joints[f"lowerarm01.{side}"]
        a /= np.linalg.norm(a)
        s = np.minimum((Q - w) @ x, (Q - w) @ a) / tall
        FF = W.skin_faces()
        keep = (arm[FF] > .5).all(1) & (s[FF] > -.045).all(1)
        F, uv = FF[keep], base()[1][base()[2]["body"][keep][..., 1]]
        used, G = np.unique(F, return_inverse=True)
        G, M = G.reshape(F.shape), identity(len(used)).tocsr()
        for _ in range(levels):
            more, G, uv = finer(G, uv)
            M = more @ M
        P, d = M @ Q[used], np.asarray(M @ D[used])
        s = (P - w) @ x / tall
        back = (P - w) @ a / tall
        s = np.where(back < 0, np.minimum(s, back), s)
        # As thick at the wrist as the arm that it stands on.
        axis = w + (s * tall)[:, None] * np.where((s < 0)[:, None], a, x)
        ring = (s > .006) & (s < .024)
        own, theirs = np.median(np.linalg.norm(P[ring] - axis[ring], axis=1)), f.around(.008, .024)
        k = np.clip((theirs or own) / own, .8, 1.45)
        u = np.clip(1 - s / .05, 0, 1)
        P = axis + (P - axis) * (1 + (k - 1) * u * u * (3 - 2 * u))[:, None]
        # What of the generated mesh it takes the place of: the hand, and what is of its colour next to it. An arm that is bare too goes on to it.
        like = np.linalg.norm((colours - np.median(colours[f.k][f.mine & (f.D > .25 * f.far)], 0)) / (2.5, 1, 1), axis=1)
        t = (m.P - w) @ a / tall
        near = np.linalg.norm(m.P - w - t[:, None] * tall * a, axis=1) < .06 * tall
        arm = near & (t > -.06) & (t < -.03)
        self.under = np.zeros(len(m.P))  # how far what is left of the arm goes under this
        self.on_arm = np.zeros(len(P))
        self.sleeve = not (arm.sum() > 8 and (like[arm] < 16).mean() > .6)
        self.gone = np.zeros(len(m.P), bool)
        self.gone[f.k[f.mine & (f.D > .3 * f.far)]] = True
        may = near & (t < .1) & ((like < 16) & (t > (-.035 if self.sleeve else -.004)) | (like < 30) & (t > .012))
        A = S.joined(m)
        for _ in range(60):
            more = may & ~self.gone & ((A @ self.gone.astype(float)) > 0)
            if not more.any():
                break
            self.gone |= more
        left = np.nonzero(~self.gone)[0]
        _, of = connected_components(A[left][:, left], directed=False)
        out = np.zeros(of.max() + 1)
        np.maximum.at(out, of, np.linalg.norm(m.P[left] - w, axis=1))
        self.gone[left[out[of] < .11 * tall]] = True  # crumbs of the old hand
        if self.sleeve:
            u = np.clip((.004 - s) / .022, 0, 1)
            P = axis + (P - axis) * (1 - .45 * u * u * (3 - 2 * u))[:, None]
        # Its picture: the lines and nails of a painted skin, the colour of the generated one.
        im = picture(material(_find("mhmat", skin))["folder"] / material(_find("mhmat", skin))["diffuseTexture"])
        low, high = uv.reshape(-1, 2).min(0), uv.reshape(-1, 2).max(0)
        h, v = im.shape[:2]
        i0, i1, j0, j1 = int(low[0] * v), int(np.ceil(high[0] * v)) + 1, int(low[1] * h), int(np.ceil(high[1] * h)) + 1
        im = im[j0:j1, i0:i1, :3] / 255.0
        uv = (uv * (v, h) - (i0, j0)) / (im.shape[1], im.shape[0])
        mids = S.looked_up(im * 255, uv.mean(1)) / 255
        rgb = np.clip(tone * np.clip(im / np.median(mids, 0), .62, 1.22) ** .85, 0, 1)
        self.mesh = Mesh(P, G, uv, {n: d[:, i] for n, i in at.items() if d[:, i].max() > 1e-3}, {}, dict(rough=.5, picture="skin"), {"skin": (rgb * 255 + .5).astype(np.uint8)}, divide=0)
        if not self.sleeve:
            TM = S.triangles(m)[0]
            u = np.clip((.004 - s) / .03, 0, 1)
            u = self.on_arm = u * u * (3 - 2 * u)
            c, b = W.nearest(m.P, TM, P)
            n = (S.normals(m.P, TM)[c] * b[..., None]).sum(1)
            self.mesh.P = P + ((m.P[c] * b[..., None]).sum(1) + n * 1e-4 * tall - P) * u[:, None]
            # Along its edge it is lit as the arm is, and the arm goes under it from there on: so nothing shows where it ends.
            n = S.normals(self.mesh.P, S.triangles(self.mesh)[0]) * (1 - u[:, None]) + n * u[:, None]
            self.mesh.normals = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
            E = np.sort(np.concatenate([G[:, [i, (i + 1) % 4]] for i in range(4)]), 1)
            E, many = np.unique(E[E[:, 0] != E[:, 1]], axis=0, return_counts=True)
            self.mesh.lock = np.zeros(len(P), bool)
            self.mesh.lock[E[many == 1]] = True
            across = np.linalg.svd(a[None])[2][1:]
            round_ = lambda X: np.arctan2(*((X - w) @ across.T).T)  # noqa: E731
            e = self.mesh.P[self.mesh.lock]
            q = np.argsort(round_(e))
            begins = np.interp(round_(m.P), round_(e)[q], ((e - w) @ a / tall)[q], period=2 * np.pi)  # its edge is no straight ring
            self.under = np.where(near, np.clip((t - begins - .003) * tall * .3, 0, .003 * tall), 0)
            import paint

            paint.led_into(self.mesh, u, m, TM)
