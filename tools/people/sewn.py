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
from beneath import put_under, spread_over
from headed import filled, neighbours
from people import Mesh

NAMES = "background hat hair glasses upper skirt trousers dress belt shoe shoe face leg leg arm arm bag scarf".split()
KINDS = ("upper", "dress", "skirt", "trousers", "shoes")
#: The author's words for a garment of each kind; the first is what it is called without one.
WORDS = {"upper": "top shirt blouse coat overcoat raincoat jacket cardigan sweater jumper pullover hoodie tunic waistcoat vest chemise blazer cape cloak mantle shawl poncho t-shirt mail scrubs",
         "dress": "dress gown robe tunic toga nightgown nightshirt kimono smock habit shift", "skirt": "skirt kilt",
         "trousers": "trousers pants jeans shorts breeches leggings overalls dungarees corduroys knickerbockers", "shoes": "shoes"}
WHOLE = r"\b(space ?suit|jumpsuit|romper|onesie|boiler ?suit|diving suit|suit of armou?r)\b"  # one garment, whatever the net says
THICK = .0016  # of a garment, in heights of the figure
ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731


@functools.lru_cache(None)
def _net():
    import onnxruntime

    o = onnxruntime.SessionOptions()
    o.intra_op_num_threads = 4
    return onnxruntime.InferenceSession(str(Path(S.MODELS) / "schp" / "parsing_atr.onnx"), o)


def told(im):
    """How likely each kind of `NAMES` is, on a grid of 128, in a picture of a person (Self-Correction Human Parsing, MIT)."""
    from PIL import Image

    x = np.asarray(Image.fromarray(im).resize((512, 512), Image.BILINEAR), np.float32)[..., ::-1] / 255
    x = ((x - (.406, .456, .485)) / (.225, .224, .229)).astype(np.float32)
    y = _net().run(None, {_net().get_inputs()[0].name: x.transpose(2, 0, 1)[None]})[1][0]
    y = np.exp(y - y.max(0))
    return (y / y.sum(0)).transpose(1, 2, 0)


class Seen:
    """What a figure wears, told from eight sides with all that belongs to it: how much a place is of each of `KINDS`."""

    def __init__(self, meshes, tall, near=None):
        """`near`: `(middle, wide)` of the head, looked at once more from near."""
        self.views, self.tall, self.close = [], tall, []
        shown = [meshes[k] for k in ("figure", "head", "face", "eye.L", "eye.R") if k in meshes]
        for turn in range(0, 360, 45):
            v = S.View(shown, (0, 0, .5 * tall), 1.15 * tall, size=1024, turn=turn, light=.35)
            self.views.append((v, told(v.picture)))
            self.close.append((v, S.parts(v.picture).astype(np.float32)))
            if near:
                v = S.View(shown, near[0], 3.2 * near[1], size=1024, turn=turn, light=.35)
                self.views.append((v, told(v.picture)))
                self.close.append((v, S.parts(v.picture).astype(np.float32)))

    def cloth(self, m):
        """How surely each point is worn and not skin or hair, 0 to 1."""
        a, b = self._votes(m, self.views), self._votes(m, self.close)  # a white beard is a scarf to the one net and hair to the other
        worn = [i for i, n in enumerate(NAMES) if n in ("upper", "skirt", "trousers", "dress", "belt", "shoe", "scarf", "bag")]
        share = lambda x, on: x[:, on].sum(1) / np.maximum(x[:, 1:].sum(1), 1e-6)  # noqa: E731
        out, sure = np.minimum(share(a, worn), 1.5 * share(b, [3, 4])), a[:, 1:].sum(1)
        dark = sure < .05
        if dark.any() and not dark.all():  # what no picture shows is what is next to it
            out[dark] = out[~dark][cKDTree(m.P[~dark]).query(m.P[dark], workers=8)[1]]
        return np.clip(out, 0, 1)

    @staticmethod
    def _votes(m, views):
        N, out = S.normals(m.P, S.triangles(m)[0]), 0
        for v, p in views:
            px, cell = v.pixels(m.P), v.size / p.shape[0]
            i, j = (np.clip((px[:, k] / cell).astype(int), 0, p.shape[0] - 1) for k in (0, 1))
            a, b = (np.clip(px[:, k].astype(int), 0, v.size - 1) for k in (0, 1))
            inside = ((px[:, :2] > 0) & (px[:, :2] < v.size)).all(1)
            w = np.where(inside & (px[:, 2] < v.depth[b * v.size + a] + 4 / v.k), np.clip(-(N @ v.R.T)[:, 1], 0, 1) ** 2, 0)
            out = out + w[:, None] * p[j, i]
        return out

    def __call__(self, m):
        whole, out = self._votes(m, self.views), np.zeros((len(m.P), len(KINDS)))
        for k, n in enumerate(NAMES):
            n = {"scarf": "upper", "bag": "upper", "shoe": "shoes"}.get(n, n)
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
    upper, dress, skirt, legs, _ = share = seen_ @ p / seen_.sum()
    log("the net sees " + ", ".join(f"{x * 100:.0f} % {k}" for x, k in zip(share, KINDS)))
    hip = np.mean([joints[f"upperleg01.{s}"][2] for s in "LR"])
    trousers = legs > .05
    if re.search(WHOLE, wear.lower()):
        p = p.sum(1, keepdims=True) * np.eye(5)[0]
    elif skirt > .06 and upper > .06 and dress < .5 * (upper + skirt):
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
    return p, sure, [k for k in range(5) if (area * (sure > .05) * (p.argmax(1) == k)).sum() > (.02 if k < 4 else .004)], trousers


def walked(p, sure, m, lab, pull=.03):
    """Kinds gone over from where they are sure to all points, further along one colour than across the border of two."""
    T, n = S.triangles(m)[0], len(m.P)
    E = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1), axis=0)
    w = np.exp(-(np.linalg.norm(lab[E[:, 0]] - lab[E[:, 1]], axis=1) / 5) ** 2) + .01
    A = coo_matrix((np.r_[w, w], (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (n, n)).tocsr()
    L = diags(np.asarray(A.sum(1)).ravel() + pull * sure + 1e-6) - A
    return splu(L.tocsc()).solve(pull * sure[:, None] * p)


def by_colour(p, sure, lab, there, many=12):
    """What the net says of each point, and what it says most of all points of that colour: a cape's front is taken for the tunic it hangs over."""
    from scipy.cluster.vq import kmeans2

    ok = sure > .05
    centres, of = kmeans2(lab[ok][::3], many, seed=1, minit="++")
    of = cKDTree(centres).query(lab)[1]
    q = np.zeros((many, p.shape[1]))
    np.add.at(q, of[ok], p[ok] * np.minimum(sure[ok], 1)[:, None])
    q = (q / np.maximum(q.sum(1, keepdims=True), 1e-6))[of]
    out = np.where(np.isin(np.arange(p.shape[1]), there), p, 0) * (q + .02) ** 1.5
    return out / np.maximum(out.sum(1, keepdims=True), 1e-9)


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


def whole(m, tall, log=print):
    """A generated mesh without the holes that its making left: tops cut off from locks, a gap in a cap. No new points; each new face has one colour of its border."""
    T, uv = S.triangles(m)
    corner = np.full(len(m.P), -1)
    corner[T.ravel()] = np.arange(T.size)
    F, U, n = [m.F], [m.uv], 0
    for row in loops(T):
        long = np.linalg.norm(m.P[row] - m.P[np.roll(row, 1)], axis=1).sum()
        if len(row) < 3 or len(row) > 900 or long > .2 * tall:
            continue
        t = np.asarray(row)[eared(m.P[row])[:, ::-1]] if len(row) > 3 else np.asarray(row)[None, ::-1]
        F.append(np.c_[t, t[:, 2]]), U.append(np.repeat(uv.reshape(-1, 2)[corner[t[:, 0]]][:, None], 4, 1))
        n += 1
    if n:
        look = {k: v for k, v in m.__dict__.items() if k not in ("P", "F", "uv", "W", "keys", "look", "pictures", "divide", "parts")}
        m = Mesh(m.P, np.concatenate(F), np.concatenate(U), m.W, m.keys, m.look, m.pictures, m.divide)
        m.__dict__.update(look)
    log(f"{n} holes of the generated head closed")
    return m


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


def said(wear, kind, there=()):
    """What the author calls the garment of a kind; `there`: the kinds there are, for a tunic over nothing is a dress and one under a cape as well."""
    words, others = re.findall(r"[a-z][a-z-]*", wear.lower()), " ".join(WORDS[k] for k in there if k != kind).split()
    got = [w for w in words if w in WORDS[kind].split()]
    return ([w for w in got if w not in others] + got + WORDS[kind].split())[0]


class Sewn:
    """`m`: what of the generated figure is worn, without its skin (`one.One.stripped`); `o`: the `One` with the closed skin; `net`: the `Seen` of the figure
    as it was generated; `sliced`: `actor.sliced`. `.figure` is all that is worn, sewn."""

    def __init__(self, m, o, net, wear, sliced, log=print):
        self.o, self.tall, self.log = o, o.tall, log
        self.thick, self.gap = THICK * o.tall, .0018 * o.tall
        import one

        lab, tall = W._lab(one.colours(m) / 255), o.tall
        p, sure, there, trousers = settled(net(m), m, o.st["joints"], wear, tall, log)
        x = walked(by_colour(p, sure, lab, there), np.minimum(sure, 1.5), m, lab)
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
            name = said(wear, KINDS[k], [KINDS[q] for q in there])
            self.pieces.append(Piece(m, of == i, KINDS[k], name if name not in names else KINDS[k]))
            names.add(name)
        self.extra = Extra()
        log("cut into " + ", ".join(f"{p.name} ({len(p.T)} faces)" for p in self.pieces))
        self.X, self.NX = o.X, S.normals(o.X, o.T)
        for p in self.pieces:
            self._even(p)
            self._mended(p)
        self._layered()
        self.figure = self._joined()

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
        self.over = []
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
                self.over.append((over.name, under.name))
                self._beneath(over, under, border)

    def _beneath(self, over, under, border):
        """The hidden part of a garment made from the body's skin: trousers up to the waist under a coat, a shirt's end under a waistband."""
        o, tall = self.o, self.tall
        X, N, z = self.X, self.NX, self.X[:, 2]
        hip = np.mean([o.st["joints"][f"upperleg01.{s}"][2] for s in "LR"])
        if under.kind == "trousers":
            part, reach = (o.of("upperleg", "lowerleg", "pelvis", "root", "spine05", "spine04") > .5) & (z < hip + .08 * tall), np.inf
        elif under.kind == "skirt" or over.kind == "shoes":
            return
        elif under.kind == "shoes":
            part, reach = o.of("lowerleg", "foot") > .5, .035 * tall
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
        ha, hb = height(over, .16 * tall), height(under, .06 * tall)
        far = cKDTree(border).query(X[q] + N[q] * np.where(np.isfinite(hb), hb, np.where(np.isfinite(ha), ha, 0))[:, None])[0]
        strip = np.isfinite(hb) & (far < .03 * tall)
        if under.kind in ("trousers", "shoes"):  # above its border all of the leg, though a net of places may miss the coat there
            rise = z[q] - border[cKDTree(border).query(X[q])[1], 2]
            hidden = (rise > .03 * tall) | (rise > -.01 * tall) & ~np.isfinite(hb)
        else:
            hidden = ~np.isfinite(hb) & np.isfinite(ha)
        hidden &= (far < reach) & ~strip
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
        if under.kind in ("trousers", "shoes"):
            there[:, 2] = near[:, 2] - np.maximum(back, .008 * tall)
        k = cKDTree(under.P).query(there, 4)[1]
        self.extra.add(P, np.concatenate([F[:, :3], F[:, [0, 2, 3]]]), C[k].mean(1), -1 - used, under.name)
        self.log(f"{under.name} goes on under the {over.name}: {len(F)} faces of ours")

    def _even(self, p):
        """The hems of a garment as smooth lines: teeth and notches of a cut drawn out, the cloth next to them taken along."""
        A = neighbours(np.c_[p.T, p.T[:, 2]], len(p.P))
        go, on = np.zeros_like(p.P), np.zeros(len(p.P), bool)
        for row in loops(p.T):
            X = p.P[row]
            step = np.linalg.norm(X - np.roll(X, 1, 0), axis=1)
            if len(row) < 24 or step.sum() < .1 * self.tall:
                continue
            w = np.exp(-(np.arange(-12, 13) * np.median(step) / (.006 * self.tall)) ** 2 / 2)
            Y = np.stack([np.convolve(np.r_[X[-12:, j], X[:, j], X[:12, j]], w / w.sum(), "valid") for j in range(3)], 1)
            go[row], on[row] = Y - X, True
        if on.any():
            band = ~on & (cKDTree(p.P[on]).query(p.P)[0] < .02 * self.tall)
            for j in range(3):
                go[:, j] = filled(np.where(on, go[:, j], 0), band, A)
            p.P = p.P + go

    def _joined(self):
        """All of it as one mesh with a part for each garment, its picture beside that of what was made here."""
        m, st = self.m, self.o.st
        names = ["skin", "shoes", "clothes", "inside"]
        P, F, uv, src, part, N, n = [], [], [], [], [], [], 0
        for p in self.pieces:
            if p.name not in names:
                names.append(p.name)
            P.append(p.P), src.append(p.used), N.append(self.N[p.used]), F.append(p.T + n), uv.append(p.uv)
            part.append(np.full(len(p.T), names.index(p.name)))
            n += len(p.P)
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
        part, W_ = part.astype(np.int32), stands(W_)
        for p in self.pieces:
            if p.kind not in ("trousers", "shoes") and not re.fullmatch("cape|cloak|mantle|shawl|poncho", p.name):
                self._hung(P, F[part == names.index(p.name)], W_)
        out = Mesh(P, np.c_[F, F[:, 2]], np.concatenate([uv, uv[:, 2:]], 1), W_, {}, m.look, pictures, m.divide)
        out.normals, out.parts, out.kinds, out.over = relief.unit(N), (names, part), {p.name: p.kind for p in self.pieces}, self.over
        return out

    def _hung(self, P, T, W_):
        """What hangs below the hips goes with the legs, before and behind: each place as the skin of either leg that lies over against it, and across the
        middle from one into the other. So a knee that comes forward takes its skirt along and doesn't come through it."""
        J, tall, bones = self.o.st["joints"], self.tall, list(self.o.st["names"])
        hip = np.mean([J[f"upperleg01.{s}"][2] for s in "LR"])
        used, G = np.unique(T, return_inverse=True)
        X = P[used]
        much = ease((hip + .02 * tall - X[:, 2]) / (.07 * tall))
        if (much > .5).sum() < 50:
            return
        D, skin, w = self.st_skin(), self.X, []
        middle = {s: (lambda z, s=s: np.stack([np.interp(z, *zip(*sorted((J[f"{b}.{s}"][2], J[f"{b}.{s}"][k]) for b in ("foot", "lowerleg01", "upperleg01")))) for k in range(2)], 1)) for s in "LR"}
        a, b = middle["L"](X[:, 2]), middle["R"](X[:, 2])
        left = ease((((X[:, :2] - (a + b) / 2) * (a - b)).sum(1) / np.maximum(((a - b) ** 2).sum(1), 1e-9)) / .9 + .5)
        for s, c in (("L", a), ("R", b)):
            leg = np.nonzero((sum(D[:, i] for i, n in enumerate(bones[:D.shape[1]]) if n.endswith("." + s) and n.startswith(("upperleg", "lowerleg", "foot"))) > .02) & ((skin[:, 0] > 0) == (J["upperleg01.L"][0] > 0) if s == "L" else (skin[:, 0] < 0) == (J["upperleg01.R"][0] < 0)))[0]
            way = lambda Q, c: np.c_[.05 * tall * relief.unit(Q[:, :2] - c), Q[:, 2]]  # noqa: E731
            d, i = cKDTree(way(skin[leg], middle[s](skin[leg][:, 2]))).query(way(X, c), 12)
            g = 1 / (d + .003 * tall) ** 2
            w.append((D[leg[i]] * g[..., None]).sum(1) / g.sum(1)[:, None])
        to = w[0] * left[:, None] + w[1] * (1 - left[:, None])
        A = neighbours(np.c_[G.reshape(-1, 3), G.reshape(-1, 3)[:, 2]], len(used))
        for _ in range(12):
            to, much = .5 * to + .5 * (A @ to), .5 * much + .5 * (A @ much)
        for k in {*W_, *(n for i, n in enumerate(bones[:D.shape[1]]) if to[:, i].max() > 1e-3)}:
            v = W_.setdefault(k, np.zeros(len(P)))
            v[used] = v[used] * (1 - much) + (to[:, bones.index(k)] if k in bones[:D.shape[1]] else 0) * much

    def st_skin(self):
        """The weights of our skin's points."""
        if not hasattr(self, "_skin_weights"):
            self._skin_weights = np.asarray(self.o.M @ self.o.st["D"][self.o.used])
        return self._skin_weights

    def _crumbs(self, T, of, n, least=250):
        """Pieces of fewer faces than that go to what is round them, and so do larger ones that lie as an island in it: two stuffs of one colour."""
        for _ in range(3):
            E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
            key, who = np.sort(E, 1) @ (n, 1), np.tile(np.arange(len(T)), 3)
            i = np.argsort(key, kind="stable")
            same = key[i][1:] == key[i][:-1]
            a, b = who[i][:-1][same], who[i][1:][same]
            k = of[a] == of[b]
            _, c = connected_components(coo_matrix((np.ones(k.sum()), (a[k], b[k])), (len(T),) * 2), directed=False)
            many, alone = np.bincount(c), np.ones(len(who), bool)
            alone[i[:-1][same]] = alone[i[1:][same]] = False  # edges where the surface ends
            most = np.zeros(of.max() + 1, int)
            np.maximum.at(most, of, many[c])
            ends, meets = np.bincount(c[who[alone]], minlength=len(many)), np.bincount(c[np.r_[a[~k], b[~k]]], minlength=len(many))
            small = ((many < least) | (ends < .1 * meets) & (many < .15 * np.bincount(c, most[of]) / many))[c]
            go = np.concatenate([np.stack([a, b], 1)[~k], np.stack([b, a], 1)[~k]])
            go = go[small[go[:, 0]] & ~small[go[:, 1]]]
            if not len(go):
                break
            votes = coo_matrix((np.ones(len(go)), (c[go[:, 0]], of[go[:, 1]])), (c.max() + 1, of.max() + 1)).toarray()
            of = np.where(small & (votes[c].sum(1) > 0), votes[c].argmax(1), of)
        return of


def stands(W_):
    """The weights of cloth: a collar stands on the shoulders and lets the neck turn in it. None of a garment goes with the head, little with the upper neck."""
    W_ = {k: np.asarray(w, float).copy() for k, w in W_.items()}
    go = sum(W_[k] for k in W_ if k.startswith(("head", "eye", "neck03"))) + .85 * W_.get("neck02", 0)
    if np.ndim(go):
        go = go * (1 - np.clip(5 * sum(W_[k] for k in W_ if k.startswith("lock.")), 0, 1))  # but a braid that lies on it
        whole_ = sum(W_[k] for k in W_ if k.startswith(("head", "eye", "neck03"))) + .85 * W_.get("neck02", 0)
        left = 1 - go / np.maximum(whole_, 1e-9)
        for k in W_:
            if k.startswith(("head", "eye", "neck03")):
                W_[k] = W_[k] * left
        if "neck02" in W_:
            W_["neck02"] = W_["neck02"] * (.15 + .85 * left)
        for k, much in (("neck01", .35), ("spine01", .65)):
            W_[k] = W_.get(k, 0) + much * go
    return W_


def kept(meshes, st, log=print):
    """The thinned figure once more: each garment under the one that lies over it, the skin under them all. Thinning takes from one the hollow that the
    other lay in."""
    tall, step, m = st["height"], .0012 * st["height"], meshes["figure"]
    T, (names, part) = m.F[:, :3], m.parts
    of = lambda n: T[part == names.index(n)]  # noqa: E731
    room = (THICK + .0004) * tall
    for over, under in m.over:
        free = np.zeros(len(m.P), bool)
        free[of(under)] = True
        m.P, n, most = put_under(m.P, m.F, free, np.full(len(m.P), .03), [(m.P, of(over))], np.full(len(m.P), room), .02 * tall, .006 * tall, step)
        log(f"{under}: {n} points go in under the {over}, by {most * 1000:.1f} mm at most")
    s = meshes["face"]
    free = np.ones(len(s.P), bool)
    free[S.triangles(s)[0][s.parts[1] == s.parts[0].index("face")]] = False
    s.P, n, most = put_under(s.P, s.F, free, np.full(len(s.P), .03), [(m.P, T)], np.full(len(s.P), room), .02 * tall, .006 * tall, step)
    log(f"skin: {n} points go in under what is worn, by {most * 1000:.1f} mm at most")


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


def lined(m, kinds, st, log=print):
    """A thinned garment mesh (`m.parts`, by name; `kinds`: of each name) with an inner wall and hems: whole where a garment hangs, a hand's breadth in from
    its other borders. Made after the thinning: two walls thinned apart come out through each other."""
    tall, joints, (names, part) = st["height"], st["joints"], m.parts
    T, uv, thick = m.F[:, :3], m.uv[:, :3], THICK * st["height"]
    waist = np.mean([joints[f"upperleg01.{s}"][2] for s in "LR"]) + .06 * tall
    hands = np.array([joints[f"{b}.{s}"] for b in ("wrist", "lowerarm01") for s in "LR"])
    P, F, U, parts, src, n = [m.P], [T], [uv], [part], [np.arange(len(m.P))], len(m.P)
    for name, kind in kinds.items():
        on = part == names.index(name)
        if not on.any():
            continue
        used, G = np.unique(T[on], return_inverse=True)
        G, X, u = G.reshape(-1, 3), m.P[used], uv[on]
        A, N = neighbours(np.c_[G, G[:, 2]], len(used)), relief.unit(S.normals(X, G))
        N = relief.unit(.6 * N + .4 * (A @ N))
        E = rims(G)
        want = cKDTree(X[np.unique(E)]).query(X)[0] < .055 * tall if len(E) else np.zeros(len(X), bool)
        if kind not in ("trousers", "shoes"):
            want |= (X[:, 2] < waist) & (cKDTree(hands).query(X)[0] > .10 * tall)
        i = np.nonzero(want)[0]
        if not len(i):
            continue
        at, face = spread_over(X, G, .004 * tall)
        nf = relief.unit(np.cross(X[G[:, 1]] - X[G[:, 0]], X[G[:, 2]] - X[G[:, 0]]))[face]
        tree = cKDTree(at)
        d, k = tree.query(X[i], 60, distance_upper_bound=.016 * tall, workers=8)
        ok, k = np.isfinite(d), np.minimum(k, len(at) - 1)
        v = at[k] - X[i][:, None]
        # A generator makes some hanging cloth with both its sides: there it has its inner wall, and that needs none.
        behind = ok & (np.einsum("nkj,nj->nk", nf[k], N[i]) < -.5) & (np.einsum("nkj,nj->nk", v, N[i]) < -.5 * d)
        inner_ = behind.copy()
        Y = X[i] - N[i] * thick
        d, k = tree.query(Y, 12, workers=8)
        up = np.einsum("nkj,nkj->nk", Y[:, None] - at[k], nf[k])
        out = (up > -.2 * thick) & (d < 2.5 * thick)  # in a fold as narrow as it is thick it would come out
        want[i[inner_.any(1) | out.any(1)]] = False
        keep = want[G].all(1)
        if not keep.any():
            continue
        mine, H = np.unique(G[keep], return_inverse=True)
        slot = np.full(len(X), -1)
        slot[mine] = np.arange(len(mine))
        E = E[(slot[E] >= 0).all(1)]
        at = np.zeros((len(X), 2))
        at[G.ravel()] = u.reshape(-1, 2)
        ring = np.concatenate([np.stack([E[:, 1], E[:, 0], E[:, 0]], 1), np.stack([E[:, 1], E[:, 0], E[:, 1]], 1)])
        inner = np.concatenate([[[0, 0, 1]] * len(E), [[0, 1, 1]] * len(E)]).astype(bool).reshape(-1, 3)
        P.append(X[mine] - N[mine] * thick), src.append(used[mine])
        F += [H.reshape(-1, 3)[:, ::-1] + n, np.where(inner, slot[ring] + n, used[ring])]
        U += [u[keep][:, ::-1], at[ring]]
        parts += [np.full(keep.sum(), names.index("inside")), np.full(len(ring), names.index(name))]
        n += len(mine)
        log(f"{name}: an inner wall of {int(keep.sum())} faces, a hem of {len(E)}")
    P, F, U, parts, src = map(np.concatenate, (P, F, U, parts, src))
    out = Mesh(P, np.c_[F, F[:, 2]], np.concatenate([U, U[:, 2:]], 1), {k: w[src] for k, w in m.W.items()}, {k: d[src] for k, d in m.keys.items()}, m.look, m.pictures, m.divide)
    out.parts = names, parts.astype(np.int32)
    return out
