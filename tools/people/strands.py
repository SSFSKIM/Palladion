"""Where a figure's hair is, which way it lies and its colours, as strands: out of the lump that a generator models.

    strands.py <figures/name> <keep/name.pkl> <out folder> [how many]

A lump has grooves between its locks, in its shape and in its colours. Along a groove nothing changes, across it all does: that gives a direction at
each place, smoothed over its neighbours. Strands follow it on the lump's surface, a little under it and some over it; the end that lies nearer to the
skull is the root. Brows grow where the picture on the face is dark, outward and up. Written are `<name>.hair.npz` and `<name>.brows.npz`: `points`
(n, k, 3), root first, in the figure's own space; `radius` (n, k); `color`, `tip_color` (n, 3), sRGB from 0 to 1; `ground` (n, 3), out of the skin at the
root; and, to go along when the face moves, `mesh`, `corners` (n, 3) and `shares` (n, 3): the triangle that each root is on."""
import pickle
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy.spatial import cKDTree

import seen as S
import skin
import wrap as W

rng = np.random.default_rng(3)
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)  # noqa: E731
BROWS = {"right": [70, 63, 105, 66, 107, 55, 65, 52, 53, 46], "left": [300, 293, 334, 296, 336, 285, 295, 282, 283, 276]}


def ways(P, N, c, r):
    """The way in which the least changes at each of the places `P` (normals `N`, colours `c`), and how sure that is, from what lies within `r`."""
    tree = cKDTree(P)
    d, i = tree.query(P, 40, distance_upper_bound=2.5 * r, workers=8)
    w = np.where(np.isfinite(d), np.exp(-(d / (1.2 * r)) ** 2), 0)
    i = np.minimum(i, len(P) - 1)
    calm = unit((N[i] * w[..., None]).sum(1))
    f = np.concatenate([N - calm, (c - (c[i] * w[..., None]).sum(1) / w.sum(1)[:, None]) / 60], 1)  # what is finer than the head's own roundness
    a = unit(np.cross(N, np.where(np.abs(N[:, 2:]) < .8, (0, 0, 1.0), (0, 1.0, 0))))
    b = np.cross(N, a)
    x = P[i] - P[:, None]
    x = np.stack([np.einsum("nkj,nj->nk", x, a), np.einsum("nkj,nj->nk", x, b)], -1)
    A = np.einsum("nk,nki,nkj->nij", w, x, x) + 1e-12 * np.eye(2)
    G = np.linalg.solve(A, np.einsum("nk,nki,nkj->nij", w, x, f[i] - f[:, None]))  # how fast each of them changes along `a` and `b`
    J = np.einsum("nik,njk->nij", G, G)
    J = np.einsum("nij,nik,njl->nkl", J, np.stack([a, b], 1), np.stack([a, b], 1))  # as a matrix in space
    for far in (1.0, 2.0, 3.0):
        d, i = tree.query(P, 60, distance_upper_bound=far * 1.6 * r, workers=8)
        w = np.where(np.isfinite(d), np.exp(-(d / (far * r)) ** 2), 0)
        J = np.einsum("nk,nkij->nij", w, J[np.minimum(i, len(P) - 1)])
    J /= np.maximum(np.trace(J, axis1=1, axis2=2), 1e-12)[:, None, None]
    e, V = np.linalg.eigh(J + 3 * N[:, :, None] * N[:, None])  # the normal is out of the question
    return unit(V[:, :, 0]), (e[:, 1] - e[:, 0]) / np.maximum(e[:, 1] + e[:, 0], 1e-9)


def traced(P, N, way, sure, at, steps, step):
    """Lines from the places `at` along `way`, half to each side, on the surface: (n, 2 * steps + 1, 3), the surface's normals there, and how many
    steps of each side are good."""
    tree = cKDTree(P)

    def field(x, last):
        d, i = tree.query(x, 8, workers=8)
        w = np.exp(-(d / step) ** 2) * (.05 + sure[i])
        v = way[i] * np.sign(np.einsum("nkj,nj->nk", way[i], last))[..., None]
        n = unit((N[i] * w[..., None]).sum(1))
        v = unit((v * w[..., None]).sum(1))
        q = (P[i] * w[..., None]).sum(1) / w.sum(1)[:, None]
        return v, n, x - n * ((x - q) * n).sum(1)[:, None], d[:, 0]
    i = tree.query(at)[1]
    out, normals, good = [at], [N[i]], np.zeros((2, len(at)), int)
    for side, sign in enumerate((1, -1)):
        x, v, on = at.copy(), sign * way[i], np.ones(len(at), bool)
        line, turn = [], []
        for _ in range(steps):
            v1, n, y, far = field(x + step * v, v)
            on &= (far < 2.2 * step) & ((v1 * v).sum(1) > .5)
            x, v = np.where(on[:, None], y, x), np.where(on[:, None], v1, v)
            good[side] += on
            line.append(x), turn.append(n)
        out = out + line if sign > 0 else line[::-1] + out
        normals = normals + turn if sign > 0 else turn[::-1] + normals
    return np.stack(out, 1), np.stack(normals, 1), good


def cut_to(X, Y, a, b, k):
    """Of lines with points `X` and beside them `Y`, the part from the `a`th to the `b`th point, in `k` points as far from each other."""
    t = a[:, None] + (b - a)[:, None] * np.linspace(0, 1, k)
    i = np.minimum(t.astype(int), X.shape[1] - 2)
    f, r = (t - i)[..., None], np.arange(len(X))[:, None]
    return tuple(Z[r, i] * (1 - f) + Z[r, i + 1] * f for Z in (X, Y))


def spread(P, T, on, many):
    """Places evenly over the triangles that are `on`: which one, its corners' shares."""
    T_ = np.nonzero(on)[0]
    area = np.linalg.norm(np.cross(P[T[T_, 1]] - P[T[T_, 0]], P[T[T_, 2]] - P[T[T_, 0]]), axis=1)
    t = T_[rng.choice(len(T_), many, p=area / area.sum())]
    s = np.sort(rng.random((many, 2)), 1)
    return t, np.stack([s[:, 0], s[:, 1] - s[:, 0], 1 - s[:, 1]], 1)


def main():
    folder, keep, out = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    meshes, L = skin.read(folder)
    shown = [m for k, m in meshes.items() if not k.startswith("cornea")]
    F = meshes["face"]
    wide, mid = np.ptp(F.P[:, 0]), (F.P.min(0) + F.P.max(0)) / 2
    of_all = S.Parted(shown, [((0, mid[1], mid[2] + .04 * wide), 2.5 * wide, t, 1) for t in (0, 45, -45, 90, -90, 135, -135, 180)])
    with open(keep, "rb") as f:
        under, _, dense, *_ = pickle.load(f)
    HM = dense["head"]
    T = S.triangles(HM)[0]
    N, k = S.normals(HM.P, T), wide / .145  # sizes are those of a man's head
    thin = meshes["head"]
    TT, uvT = S.triangles(thin)
    c, s = W.nearest_of(thin.P, TT, HM.P)
    colour = S.looked_up(L["head/color"], (uvT[c] * s[..., None]).sum(1))
    is_, lab = of_all(HM.P, N), W._lab(colour / 255)
    tone, flesh = (np.median(lab[is_[:, i] > .75], 0) for i in (1, 2))
    far = lambda q: np.linalg.norm((lab - q) / (38, 13, 16), axis=1)  # noqa: E731
    hair = (far(tone) < far(flesh)) & (far(tone) < 1.6) & (is_[:, 3] < .5) & (is_[:, 2] < .6)
    good = np.nonzero(hair & S.outside(HM.P, T, extra=[(F.P, S.triangles(F)[0])], size=700))[0]
    print(f"{len(good)} points of hair, of colour {tone.round()}", flush=True)
    P, Nh = HM.P[good], N[good]
    way, sure = ways(P, Nh, colour[good], .004 * k)
    print(f"its way is sure by {np.median(sure):.2f} in the middle", flush=True)

    many, step, steps = int(sys.argv[4]) if len(sys.argv) > 4 else 70000, .005 * k, 16
    whole = np.zeros(len(HM.P), bool)
    whole[good] = True
    t, sh = spread(HM.P, T, whole[T].all(1), many)
    X, Y, ok = traced(P, Nh, way, sure, (HM.P[T[t]] * sh[..., None]).sum(1), steps, step)
    long = rng.uniform(.55, 1, (2, many))
    X, Y = cut_to(X, Y, steps - ok[1] * long[0], steps + ok[0] * long[1], 20)
    keep_ = np.linalg.norm(np.diff(X, axis=1), axis=2).sum(1) > .012 * k
    X, Y = X[keep_], Y[keep_]
    skull = cKDTree(under["points"])
    turn = skull.query(X[:, 0])[0] > skull.query(X[:, -1])[0]
    X[turn], Y[turn] = X[turn, ::-1], Y[turn, ::-1]
    n, u = len(X), np.linspace(0, 1, 20)[None, :, None]
    # Not all on one skin: from under the surface to a little over it, in tufts that part towards their tips; a few stand off.
    off = rng.random((n, 1, 1)) < .035
    side = unit(np.cross(Y, np.gradient(X, axis=1)))
    tuft = np.sin(cKDTree(X[:, 10]).query(X[:, 10], 2)[1][:, 1] * 12.9898)[:, None, None]
    X = X + Y * (rng.uniform(-.0022, .0009, (n, 1, 1)) + u ** 2 * np.where(off, rng.uniform(.002, .008, (n, 1, 1)), .0006 * rng.random((n, 1, 1)))) * k
    X = X + side * (u * tuft * .0012 + .0007 * np.sin(u * rng.uniform(4, 9, (n, 1, 1)) + rng.uniform(0, 6.3, (n, 1, 1)))) * k
    X[:, 0] -= Y[:, 0] * .0015 * k  # it comes out of what lies under it
    c, s = W.nearest_of(thin.P, TT, X[:, 6])
    col = S.looked_up(L["head/color"], (uvT[c] * s[..., None]).sum(1)) / 255
    col = np.clip(.65 * col + .35 * np.median(colour[good], 0) / 255, 0, 1) * rng.uniform(.8, 1.18, (n, 1))
    c, s = W.nearest_of(thin.P, TT, X[:, 0])
    out.mkdir(parents=True, exist_ok=True)
    taper = np.interp(np.linspace(0, 1, 20), (0, .1, .7, 1), (.8, 1, .9, .25))
    kept = lambda x: x.astype(np.float32)  # noqa: E731
    np.savez_compressed(out / f"{folder.name}.hair.npz", points=kept(X), radius=kept(rng.uniform(.030e-3, .045e-3, (n, 1)) * k ** .5 * taper), color=kept(np.clip(col, 0, 1)), tip_color=kept(np.clip(col * 1.12, 0, 1)),
                        ground=kept(Y[:, 0]), mesh="head", corners=TT[c].astype(np.int32), shares=kept(s))
    print(f"{n} strands of hair, {np.linalg.norm(np.diff(X, axis=1), axis=2).sum(1).mean() * 100:.1f} cm long in the mean", flush=True)

    # Brows: where the face's picture is dark within the landmarks of a brow.
    across = 1.3 * max(np.ptp(F.P[:, 0]), np.ptp(F.P[:, 2]))
    v, a = S.View([F], mid, across, size=1400), S.found(S.View(shown, mid, across, size=1400).picture, "face")
    TF, uvF = S.triangles(F)
    NF, rows = S.normals(F.P, TF), []
    for ids in BROWS.values():
        p = a[ids, :2]
        inner, outer = (p[4] + p[5]) / 2, (p[0] + p[9]) / 2
        along = unit(outer - inner)
        area = Image.new("L", (1400, 1400))
        ImageDraw.Draw(area).polygon([tuple(map(float, q)) for q in p.mean(0) + (p - p.mean(0)) * (1.12, 1.35)], fill=255)
        ask = rng.uniform(p.min(0) - 12, p.max(0) + 12, (60000, 2))
        ask = ask[np.asarray(area)[ask[:, 1].astype(int), ask[:, 0].astype(int)] > 0]
        t, s, gap = v.lift(ask)
        c = S.looked_up(L["face/color"], (uvF[t] * s[..., None]).sum(1))
        bare = W._lab(c / 255)[:, 0]
        bare = np.abs(bare - np.percentile(bare, 90 if tone[0] < flesh[0] else 10))
        dark = bare / max(np.percentile(bare, 92), 6)
        ok = np.nonzero((gap < 1) & (rng.random(len(t)) < np.clip(dark * 1.5 - .55, 0, 1)))[0][:900]
        if len(ok) < 60:
            continue
        ask, t, s, dark, c = ask[ok], t[ok], s[ok], dark[ok], c[ok]
        x, n = (F.P[TF[t]] * s[..., None]).sum(1), unit((NF[TF[t]] * s[..., None]).sum(1))
        u = np.clip((ask - inner) @ along / np.linalg.norm(outer - inner), 0, 1)
        up = np.radians(np.interp(u, (0, .15, .5, 1), (75, 50, 22, -8)) + rng.normal(0, 7, len(u)))
        # From the picture's plane into space: across is x, up is z; then laid on the skin.
        w = np.stack([along[0] * np.cos(up), np.zeros(len(u)), -along[1] * np.cos(up) + np.sin(up)], 1)
        w = unit(w - n * (w * n).sum(1)[:, None])
        long = (rng.uniform(.006, .0095, len(u)) * k * np.interp(u, (0, .2, .8, 1), (.75, 1, .9, .6)))[:, None, None]
        q = np.linspace(0, 1, 8)[None, :, None]
        X = x[:, None] - n[:, None] * .0004 + (w[:, None] * q + n[:, None] * np.sin(q * 2.4) * .16) * long
        rows.append((X, np.median(c[dark > .8], 0) / 255 * rng.uniform(.75, 1.2, (len(u), 1)), n, TF[t], s))
    if rows:
        X, col, n, t, s = (np.concatenate(x) for x in zip(*rows))
        taper = np.interp(np.linspace(0, 1, 8), (0, .5, 1), (1, .9, .2))
        np.savez_compressed(out / f"{folder.name}.brows.npz", points=kept(X), radius=kept(rng.uniform(.035e-3, .05e-3, (len(X), 1)) * k ** .5 * taper), color=kept(np.clip(col, 0, 1)), tip_color=kept(np.clip(col * 1.1, 0, 1)),
                            ground=kept(n), mesh="face", corners=t.astype(np.int32), shares=kept(s))
        print(f"{len(X)} hairs of brows", flush=True)


if __name__ == "__main__":
    main()
