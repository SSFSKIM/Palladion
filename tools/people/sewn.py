"""Clothes that are pieces of their own: each a shell with an outer wall, an inner wall and a hem, and what is worn under it whole beneath it.

A generated figure is one surface: below its hem a coat's outside is at once the outside of the thighs, and no leg can be lifted under it. Here that
surface is cut where one garment ends and another begins, told by a net for clothes in pictures from all sides and by the colours; holes that no neck, arm
or leg goes through are filled; and what a garment hides of the one beneath it, a trouser leg up to the waist, is made from the body."""
from __future__ import annotations

import functools
import re
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix, diags
from scipy.sparse.csgraph import connected_components
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

import body as B
import relief
import seen as S
import wrap as W
from headed import filled, neighbours
from people import Mesh

NAMES = "background hat hair glasses upper skirt trousers dress belt shoe shoe face leg leg arm arm bag scarf".split()
KINDS = ("upper", "dress", "skirt", "trousers")
#: The author's words for a garment of each kind; the first is what it is called without one.
WORDS = {"upper": "top shirt blouse coat overcoat raincoat jacket cardigan sweater jumper pullover hoodie tunic waistcoat vest chemise blazer oilskin cape cloak mantle shawl poncho t-shirt mail scrubs",
         "dress": "dress gown robe tunic toga nightgown nightshirt kimono smock habit shift", "skirt": "skirt kilt",
         "trousers": "trousers pants jeans shorts breeches leggings overalls dungarees corduroys knickerbockers"}
WHOLE = r"\b(space ?suit|jumpsuit|romper|onesie|boiler ?suit|diving suit|suit of armou?r)\b"  # one garment, whatever the net says
THICK = .0016  # of a garment, in heights of the figure
ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731


@functools.lru_cache(None)
def _net():
    import onnxruntime

    o = onnxruntime.SessionOptions()
    o.intra_op_num_threads = 4
    return onnxruntime.InferenceSession(str(Path(S.MODELS) / "clothes" / "model.onnx"), o)


def told(im):
    """How likely each kind of `NAMES` is, on a grid of 128, in a picture of a person."""
    from PIL import Image

    x = np.asarray(Image.fromarray(im).resize((512, 512), Image.BILINEAR), np.float32) / 255
    x = ((x - (.485, .456, .406)) / (.229, .224, .225)).astype(np.float32)
    y = _net().run(None, {_net().get_inputs()[0].name: x.transpose(2, 0, 1)[None]})[0][0]
    y = np.exp(y - y.max(0))
    return (y / y.sum(0)).transpose(1, 2, 0)


class Seen:
    """What a figure wears, told from eight sides with all that belongs to it: how much a place is of each of `KINDS`."""

    def __init__(self, meshes, tall):
        self.views, self.tall = [], tall
        shown = [meshes[k] for k in ("figure", "head", "face", "eye.L", "eye.R") if k in meshes]
        for turn in range(0, 360, 45):
            v = S.View(shown, (0, 0, .5 * tall), 1.15 * tall, size=1024, turn=turn, light=.35)
            self.views.append((v, told(v.picture)))

    def __call__(self, m):
        N, whole, out = S.normals(m.P, S.triangles(m)[0]), np.zeros((len(m.P), len(NAMES))), np.zeros((len(m.P), len(KINDS)))
        for v, p in self.views:
            px = v.pixels(m.P)
            i, j = (np.clip((px[:, k] / 8).astype(int), 0, 127) for k in (0, 1))
            a, b = (np.clip(px[:, k].astype(int), 0, 1023) for k in (0, 1))
            w = np.where(px[:, 2] < v.depth[b * 1024 + a] + 4 / v.k, np.clip(-(N @ v.R.T)[:, 1], 0, 1) ** 2, 0)
            whole += w[:, None] * p[j, i]
        for k, n in enumerate(NAMES):
            n = {"scarf": "upper", "bag": "upper", "shoe": "trousers"}.get(n, n)
            if n in KINDS:
                out[:, KINDS.index(n)] += whole[:, k]
        return out


def settled(p, m, joints, wear, tall, log=print):
    """What the net takes now for one garment and now for another, from the side a coat for a dress, made one; and which kinds there are."""
    T, z, words = S.triangles(m)[0], m.P[:, 2], set(re.findall(r"[a-z]+", wear.lower()))
    area = np.bincount(T.ravel(), np.repeat(np.linalg.norm(np.cross(m.P[T[:, 1]] - m.P[T[:, 0]], m.P[T[:, 2]] - m.P[T[:, 0]]), axis=1) / 6, 3), len(m.P))
    sure, area = p.sum(1), area / area.sum()
    p = p / np.maximum(sure, 1e-6)[:, None]
    seen_ = area * (sure > .05)
    upper, dress, skirt, _ = share = seen_ @ p / seen_.sum()
    log("the net sees " + ", ".join(f"{x * 100:.0f} % {k}" for x, k in zip(share, KINDS)))
    hip = np.mean([joints[f"upperleg01.{s}"][2] for s in "LR"])
    trousers = seen_[z > .12 * tall] @ p[z > .12 * tall, 3] > .05  # more than shoes
    if re.search(WHOLE, wear.lower()):
        p = p.sum(1, keepdims=True) * np.eye(4)[0]
    elif skirt > .06 and upper > .06 and dress < upper + skirt:
        p[:, 2] += p[:, 1] * (z < hip + .05 * tall)
        p[:, 0] += p[:, 1] * (z >= hip + .05 * tall)
        p[:, 1] = 0
    elif trousers and dress < 1.2 * upper:
        p[:, 0] += p[:, 1] + p[:, 2]
        p[:, 1:3] = 0
    else:
        p[:, 1] += p[:, 2]
        p[:, 2] = 0
        if upper < .3 * dress and not words & {"cape", "cloak", "mantle", "shawl", "jacket", "coat", "cardigan", "waistcoat"}:
            p[:, 1] += p[:, 0]
            p[:, 0] = 0
    return p, sure, [k for k in range(4) if (area * (sure > .05) * (p.argmax(1) == k)).sum() > .02], trousers


def walked(p, sure, m, lab, pull=.03):
    """Kinds gone over from where they are sure to all points, further along one colour than across the border of two."""
    T, n = S.triangles(m)[0], len(m.P)
    E = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1), axis=0)
    w = np.exp(-(np.linalg.norm(lab[E[:, 0]] - lab[E[:, 1]], axis=1) / 5) ** 2) + .01
    A = coo_matrix((np.r_[w, w], (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (n, n)).tocsr()
    L = diags(np.asarray(A.sum(1)).ravel() + pull * sure + 1e-6) - A
    return splu(L.tocsc()).solve(pull * sure[:, None] * p)


def rims(T):
    """The edges that only one triangle has, as it runs round them."""
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    n = E.max() + 1
    key = E.min(1) * n + E.max(1)
    _, back, many = np.unique(key, return_inverse=True, return_counts=True)
    return E[many[back] == 1]


def loops(T):
    """The borders of a surface, each a row of points once round."""
    E, out = rims(T), []
    after = {}
    for a, b in E:
        after.setdefault(int(a), []).append(int(b))
    while after:
        a = start = next(iter(after))
        row = []
        while a in after:
            row.append(a)
            b = after[a].pop()
            if not after[a]:
                del after[a]
            a = b
            if a == start:
                break
        if a == start and len(row) > 2:
            out.append(np.array(row))
    return out


def crossed(X, joints, ups):
    """Whether a bone goes through the loop of places `X`: then it is an opening, for a neck, a leg, an arm, and no hole."""
    c = X.mean(0)
    a, b = X - c, np.roll(X, -1, 0) - c
    for i, u in enumerate(ups):
        if u is None or u < 0:
            continue
        o, d = joints[u] - c, joints[i] - joints[u]
        h = np.cross(d, b)
        det = (a * h).sum(1)
        ok = np.abs(det) > 1e-14
        det = np.where(ok, det, 1)
        s = (o * h).sum(1) / det
        q = np.cross(o, a)
        t = (q * d).sum(1) / det
        r = (b * q).sum(1) / det
        if (ok & (s >= 0) & (t >= 0) & (s + t <= 1) & (r >= -.1) & (r <= 1.1)).any():
            return True
    return False


class Piece:
    """A garment while it is sewn: its triangles, places in the picture, and per point what is known of it."""

    def __init__(self, m, on, kind, name):
        T, uv = S.triangles(m)
        self.used, F = np.unique(T[on], return_inverse=True)
        self.P, self.T, self.uv, self.kind, self.name = m.P[self.used].copy(), F.reshape(-1, 3), uv[on], kind, name


class Extra:
    """Surface that the generator didn't make, with a colour for each point: patches in holes, legs under a coat. It has a picture of its own."""

    def __init__(self):
        self.P, self.T, self.C, self.W, self.name, self.n = [], [], [], [], [], 0

    def add(self, P, T, C, W_, name):
        if len(T):
            self.P.append(P), self.T.append(T + self.n), self.C.append(C), self.W.append(W_), self.name.append(np.full(len(T), name))
            self.n += len(P)

    def painted(self, size=1024):
        P, T, C = np.concatenate(self.P), np.concatenate(self.T), np.concatenate(self.C)
        uv = relief.unwrapped(P, T, size)
        t, at, share = relief._drawn(T, uv, size)
        im, on = np.zeros((size * size, 3), np.uint8), np.zeros(size * size, bool)
        im[at], on[at] = np.clip((C[T[t]] * share[..., None]).sum(1) + .5, 0, 255).astype(np.uint8), True
        return P, T, uv, relief.filled(im.reshape(size, size, 3), on.reshape(size, size)), np.concatenate(self.W), np.concatenate(self.name)


def said(wear, kind):
    """What the author calls the garment of a kind."""
    words = re.findall(r"[a-z][a-z-]*", wear.lower())
    got = [w for w in words if w in WORDS[kind].split()]
    return got[0] if got else WORDS[kind].split()[0]


class Sewn:
    """`m`: what of the generated figure is worn, without its skin (`one.One.stripped`); `o`: the `One` with the closed skin; `net`: the `Seen` of the figure
    as it was generated; `sliced`: `actor.sliced`. `.figure` is all that is worn, sewn."""

    def __init__(self, m, o, net, wear, sliced, log=print):
        self.o, self.tall, self.log = o, o.tall, log
        self.thick, self.gap = THICK * o.tall, .0018 * o.tall
        import one

        lab, tall = W._lab(one.colours(m) / 255), o.tall
        p, sure, there, trousers = settled(net(m), m, o.st["joints"], wear, tall, log)
        x = walked(p, np.minimum(sure, 1.5), m, lab)
        x /= np.maximum(x.sum(1, keepdims=True), 1e-9)
        A = neighbours(m.F, len(m.P))
        for _ in range(3):
            x = .5 * x + .5 * (A @ x)
        rows, done = [x[:, k] for k in there], np.zeros(len(m.P))
        for k in range(len(there) - 1):  # cut along the line where two are alike, one kind after the other
            m, g, *rows, done = sliced(m, np.where(done > .5, -1.0, rows[k] - np.max(rows[k + 1:], 0)), *rows, done)
            done = np.where(g > 1e-9, 1.0, done)
        rows, T = np.stack(rows, 1), S.triangles(m)[0]
        of = self._crumbs(T, rows[T].sum(1).argmax(1), len(m.P))
        self.m, self.N, self.C = m, S.normals(m.P, T), one.colours(m)
        self.pieces, names = [], set()
        for i, k in enumerate(there):
            if not (of == i).any():
                continue
            name = said(wear, KINDS[k]) if trousers or KINDS[k] != "trousers" else "shoes"
            self.pieces.append(Piece(m, of == i, KINDS[k], name if name not in names else KINDS[k]))
            names.add(name)
        self.extra = Extra()
        log("cut into " + ", ".join(f"{p.name} ({len(p.T)} faces)" for p in self.pieces))
        self.X, self.NX = o.X, S.normals(o.X, o.T)
        for p in self.pieces:
            self._mended(p)
        self._layered()
        walls = [self._walled(p) for p in self.pieces]
        self.figure = self._joined(walls)

    def up(self, P):
        """How far places stand out from the body's skin, and the skin's normal there."""
        c, s = W.nearest(self.X, self.o.T, P)
        at, n = ((x[c] * s[..., None]).sum(1) for x in (self.X, self.NX))
        n = relief.unit(n)
        return ((P - at) * n).sum(1), n

    def _mended(self, p):
        """The holes of a garment filled: borders that no bone goes through, and that aren't the border of another garment."""
        st, others = self.o.st, np.zeros(len(self.m.P), bool)
        for q in self.pieces:
            if q is not p:
                others[q.used] = True
        joints, ups = np.array([st["joints"][n] for n in st["names"]]), B.rig_of(B.base()[0])[1]
        n = 0
        for row in loops(p.T):
            X = p.P[row]
            long = np.linalg.norm(X - np.roll(X, 1, 0), axis=1).sum()
            if others[p.used[row]].mean() > .3 or long > .9 * self.tall or crossed(X, joints, ups):
                continue
            T = eared(X)
            if long < .02 * self.tall and len(row) < 5 or len(T):
                self.extra.add(X, T[:, ::-1], self.C[p.used[row]], p.used[row], p.name)
                n += 1
        self.log(f"{p.name}: {n} holes filled")

    def _layered(self):
        """Where two garments meet, which of them lies over the other, and that one whole beneath it."""
        tall, st = self.tall, self.o.st
        ups = [self.up(p.P) for p in self.pieces]
        self.made = {}
        for i, a in enumerate(self.pieces):
            for j in range(i + 1, len(self.pieces)):
                b = self.pieces[j]
                both = np.intersect1d(a.used, b.used)
                if len(both) < 20:
                    continue
                border = self.m.P[both]
                tree, high = cKDTree(border), []
                far = [tree.query(q.P)[0] for q in (a, b)]
                for k, d in zip((i, j), far):
                    near = (d > .004 * tall) & (d < .02 * tall)
                    high.append(np.median(ups[k][0][near]) if near.any() else 0)
                over, under, do, du, ko, ku = (a, b, far[0], far[1], i, j) if high[0] >= high[1] else (b, a, far[1], far[0], j, i)
                self.log(f"{over.name} over {under.name}: {max(high) * 1000:.0f} mm from the skin beside {min(high) * 1000:.0f}")
                # What lies beneath goes in under it: no ledge at its end, and a little lower.
                u, n = ups[ku]
                ring = np.nonzero((du > .02 * tall) & (du < .04 * tall))[0]
                near = np.nonzero(du < .02 * tall)[0]
                if len(ring) > 30:
                    most = np.median(u[ring[cKDTree(under.P[ring]).query(under.P[near], 25)[1]]], 1)
                    low = np.minimum(u[near], most + .001 * tall) - (self.thick + self.gap) * ease(1 - du[near] / (.012 * tall))
                    under.P[near] += n[near] * (np.maximum(low, .0006 * tall) - u[near])[:, None]
                # The hem of the one above keeps off it.
                u2, n2 = ups[ko]
                k = np.nonzero(do < .01 * tall)[0]
                want = np.interp(tree.query(over.P[k])[0], [0, .01 * tall], [1, 0]) * .0012 * tall
                over.P[k] += n2[k] * want[:, None]
                self._beneath(over, under, border)

    def _beneath(self, over, under, border):
        """The hidden part of a garment made from the body's skin: trousers up to the waist under a coat, a shirt's end under a waistband."""
        o, tall = self.o, self.tall
        X, N, z = self.X, self.NX, self.X[:, 2]
        hip = np.mean([o.st["joints"][f"upperleg01.{s}"][2] for s in "LR"])
        if under.kind == "trousers":
            part, reach = (o.of("upperleg", "lowerleg", "pelvis", "root", "spine05", "spine04") > .5) & (z < hip + .08 * tall), np.inf
        elif under.kind == "skirt":
            return
        else:
            part, reach = (o.of("spine", "clavicle", "breast", "pelvis", "root", "upperarm") > .5) & (z > hip - .02 * tall), .05 * tall if over.kind in ("trousers", "skirt") else np.inf
        q = np.nonzero(part)[0]
        shape = lambda p: Mesh(p.P, np.c_[p.T, p.T[:, 2]], np.zeros((len(p.T), 4, 2)), {}, {}, {}, {}, 0)  # noqa: E731

        def height(p, most):
            t, s = relief.across(shape(p), X[q], N[q])
            v = (p.P[p.T[t]] * s[..., None]).sum(1) - X[q]
            h = (v * N[q]).sum(1)
            ok = (np.linalg.norm(v - h[:, None] * N[q], axis=1) < .006 * tall + .35 * np.abs(h)) & (h > -.004 * tall) & (h < most)
            return np.where(ok, h, np.nan)
        ha, hb, far = height(over, .16 * tall), height(under, .06 * tall), cKDTree(border).query(X[q])[0]
        strip = np.isfinite(hb) & (far < .03 * tall)
        above = z[q] > border[cKDTree(border).query(X[q])[1], 2] - .01 * tall if under.kind == "trousers" else np.isfinite(ha)
        hidden = ~np.isfinite(hb) & above & (far < reach)
        if hidden.sum() < 200:
            return
        # Next to the border as wide as what is seen, then nearer to the leg.
        h, on = np.zeros(len(X)), np.zeros(len(X), bool)
        h[q[strip]] = hb[strip] - .0012 * tall
        on[q[strip | hidden]] = True
        A = o.A
        for _ in range(3):  # small holes in what is hidden are hidden too
            on |= (A @ on.astype(float) > .6) & part
        free = np.zeros(len(X), bool)
        free[q] = on[q] & ~strip
        low = free & (cKDTree(border).query(X)[0] > .10 * tall)
        h[low] = .0015 * tall
        h = filled(h, free & ~low, A)
        most = np.full(len(X), np.inf)
        most[q] = np.where(np.isfinite(ha), ha - self.thick - self.gap, np.inf)
        for _ in range(3):
            h = np.where(free, np.minimum(h, most), h)
            h = np.where(free, .5 * h + .5 * (A @ h), h)
        h = np.where(free, np.minimum(h, most), h)
        on = on.astype(float)
        for _ in range(4):
            on = .5 * on + .5 * (A @ on)
        on = (on > .5)
        G = o.G[on[o.G].all(1)]
        used, F = np.unique(G, return_inverse=True)
        F = F.reshape(-1, 4)
        P = X[used] + N[used] * h[used][:, None]
        # Its colours are those of what is seen of it, mirrored at the border.
        near = border[cKDTree(border).query(P)[1]]
        C, long = self.C[under.used], .10 * tall
        d = P[:, 2] - near[:, 2]
        back = np.abs((np.abs(d) + long) % (2 * long) - long)
        there = P.copy()
        if under.kind == "trousers":
            there[:, 2] = near[:, 2] - np.maximum(back, .008 * tall)
        k = cKDTree(under.P).query(there, 4)[1]
        self.extra.add(P, np.concatenate([F[:, :3], F[:, [0, 2, 3]]]), C[k].mean(1), -1 - used, under.name)
        self.log(f"{under.name} goes on under the {over.name}: {len(F)} faces of ours")

    def _walled(self, p):
        """A garment's inner wall and the hem that joins it to the outer one: whole where it hangs, a hand's breadth in from its other borders."""
        tall, T, n = self.tall, p.T, len(p.P)
        N = relief.unit(self.N[p.used])
        A = neighbours(np.c_[T, T[:, 2]], n)
        for _ in range(3):
            N = relief.unit(.5 * N + .5 * (A @ N))
        E = rims(T)
        if not len(E):
            return np.zeros((0, 3)), np.zeros(0, int), np.zeros((0, 3), int), np.zeros((0, 3), int), np.zeros((0, 3), int)
        at_rim = cKDTree(p.P[np.unique(E)]).query(p.P)[0] < .055 * tall
        hangs = np.zeros(n, bool)
        if p.kind != "trousers":
            waist = np.mean([self.o.st["joints"][f"upperleg01.{s}"][2] for s in "LR"]) + .06 * tall
            hangs = (p.P[:, 2] < waist) & (self.o.of("wrist", "finger", "lowerarm")[cKDTree(self.X).query(p.P)[1]] < .3)
        want = at_rim | hangs
        # A generator makes some hanging cloth with both its sides: there it has its inner wall.
        tree = cKDTree(p.P)
        i = np.nonzero(want)[0]
        d, k = tree.query(p.P[i], 40, distance_upper_bound=.012 * tall)
        ok, k = np.isfinite(d), np.minimum(k, n - 1)
        v = p.P[k] - p.P[i][:, None]
        behind = ok & (np.einsum("nkj,nkj->nk", N[k], N[i][:, None].repeat(k.shape[1], 1)) < -.5) & (np.einsum("nkj,nj->nk", v, N[i]) < -.5 * d)
        want[i[behind.any(1)]] = False
        w = want.astype(float)
        for _ in range(3):
            w = .5 * w + .5 * (A @ w)
        want = w > .5
        on = want[T].all(1)
        used, F = np.unique(T[on], return_inverse=True)
        slot = np.full(n, -1)
        slot[used] = np.arange(len(used))
        E = E[(slot[E] >= 0).all(1)]
        ring = np.concatenate([np.stack([E[:, 1], E[:, 0], n + slot[E[:, 0]]], 1), np.stack([E[:, 1], n + slot[E[:, 0]], n + slot[E[:, 1]]], 1)])
        self.log(f"{p.name}: an inner wall of {on.sum()} faces, a hem of {len(E)}")
        return p.P[used] - N[used] * self.thick, used, F.reshape(-1, 3)[:, ::-1], ring, np.nonzero(on)[0]

    def _joined(self, walls):
        """All of it as one mesh with a part for each garment, its picture beside that of what was made here."""
        m, st = self.m, self.o.st
        names = ["skin", "shoes", "clothes", "inside"]
        P, F, uv, src, part, N, n = [], [], [], [], [], [], 0
        ankle = max(st["joints"][f"foot.{s}"][2] for s in "LR") + .02 * self.tall
        for p, (inner, used, G, ring, faces) in zip(self.pieces, walls):
            if p.name not in names:
                names.append(p.name)
            own = names.index(p.name)
            P += [p.P, inner]
            src += [p.used, p.used[used]]
            N += [self.N[p.used], -self.N[p.used[used]]]
            shoe = p.P[p.T].mean(1)[:, 2] < ankle
            F += [p.T + n, G + n + len(p.P), ring + n]
            of_edge = np.zeros((len(p.P) + len(inner), 2))
            of_edge[p.T.ravel()] = p.uv.reshape(-1, 2)
            of_edge[len(p.P):] = of_edge[used]
            uv += [p.uv, p.uv[faces][:, ::-1], of_edge[ring]]
            part += [np.where(shoe & (p.kind == "trousers"), 1, own), np.full(len(G), 3), np.full(len(ring), own)]
            n += len(p.P) + len(inner)
        P, F, uv, src, part, N = map(np.concatenate, (P, F, uv, src, part, N))
        W_ = {k: w[src] for k, w in m.W.items()}
        pictures = dict(m.pictures)
        if self.extra.P:
            Q, T, uq, im, of, called = self.extra.painted()
            D, body = st["D"][self.o.used], -1 - of
            mine = of < 0
            new = {}
            for i, k in enumerate(st["names"]):
                w = np.zeros(len(Q))
                if D[:, i].max() > 1e-3:
                    w[mine] = np.asarray(self.o.M @ D[:, i]).ravel()[body[mine]]
                if k in m.W:
                    w[~mine] = m.W[k][of[~mine]]
                if w.max() > 1e-3 or k in m.W:
                    new[k] = w
            for k in m.W:
                if k not in new:
                    new[k] = np.where(mine, 0, m.W[k][np.maximum(of, 0)])
            NQ = S.normals(Q, T)
            NQ[~mine] = self.N[of[~mine]]
            W_ = {k: np.r_[W_.get(k, np.zeros(len(P))), new[k]] for k in new}
            F, uv = np.concatenate([F, T + len(P)]), np.concatenate([uv * (.5, 1), uq * (.5, 1) + (.5, 0)])
            P, N = np.concatenate([P, Q]), np.concatenate([N, NQ])
            part = np.r_[part, [names.index(c) for c in called]]
            from PIL import Image

            for q, was in m.pictures.items():
                if was.shape[0] < 16:
                    continue
                if q == m.look["picture"]:
                    beside = np.asarray(Image.fromarray(im).resize(was.shape[1::-1], Image.BILINEAR))
                    beside = np.concatenate([beside, np.full((*was.shape[:2], was.shape[2] - 3), 255, np.uint8)], 2) if was.shape[2] > 3 else beside
                elif q in ("relief", "normal"):
                    beside = np.zeros_like(was) + np.array([128, 128, 255, 255][:was.shape[2]], np.uint8)
                else:
                    beside = np.full_like(was, int(np.median(was)))
                pictures[q] = np.concatenate([was, beside], 1)
        out = Mesh(P, np.c_[F, F[:, 2]], np.concatenate([uv, uv[:, 2:]], 1), W_, {}, m.look, pictures, m.divide)
        out.normals, out.parts = relief.unit(N), (names, part.astype(np.int32))
        return out

    def _crumbs(self, T, of, n, least=250):
        """Pieces of fewer faces than that go to what is round them."""
        for _ in range(3):
            E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
            key, who = np.sort(E, 1) @ (n, 1), np.tile(np.arange(len(T)), 3)
            i = np.argsort(key, kind="stable")
            same = key[i][1:] == key[i][:-1]
            a, b = who[i][:-1][same], who[i][1:][same]
            k = of[a] == of[b]
            _, c = connected_components(coo_matrix((np.ones(k.sum()), (a[k], b[k])), (len(T),) * 2), directed=False)
            small = np.bincount(c)[c] < least
            go = np.concatenate([np.stack([a, b], 1)[~k], np.stack([b, a], 1)[~k]])
            go = go[small[go[:, 0]] & ~small[go[:, 1]]]
            if not len(go):
                break
            votes = coo_matrix((np.ones(len(go)), (c[go[:, 0]], of[go[:, 1]])), (c.max() + 1, of.max() + 1)).toarray()
            of = np.where(small & (votes[c].sum(1) > 0), votes[c].argmax(1), of)
        return of


def eared(X):
    """Triangles that close a loop of places, cut off as ears one after another, the best corner first."""
    c = X - X.mean(0)
    _, _, V = np.linalg.svd(c, full_matrices=False)
    q = c @ V[:2].T
    area = .5 * (q[:, 0] * np.roll(q[:, 1], -1) - np.roll(q[:, 0], -1) * q[:, 1]).sum()
    if area < 0:
        q = q * (1, -1)
    row, out = list(range(len(X))), []
    cross = lambda a, b, p: (b[0] - a[0]) * (p[..., 1] - a[1]) - (b[1] - a[1]) * (p[..., 0] - a[0])  # noqa: E731
    while len(row) > 3:
        best, at = -np.inf, 0
        for k in range(len(row)):
            a, b, d = q[row[k - 1]], q[row[k]], q[row[(k + 1) % len(row)]]
            turn = cross(a, b, d)
            if turn <= 0:
                continue
            others = q[[r for j, r in enumerate(row) if j not in (k, (k - 1) % len(row), (k + 1) % len(row))]]
            if ((cross(a, b, others) >= 0) & (cross(b, d, others) >= 0) & (cross(d, a, others) >= 0)).any():
                continue
            good = turn / max(((a - b) ** 2).sum() + ((b - d) ** 2).sum() + ((d - a) ** 2).sum(), 1e-15)
            if good > best:
                best, at = good, k
        out.append((row[at - 1], row[at], row[(at + 1) % len(row)]))
        row.pop(at)
    return np.array([*out, tuple(row)])
