"""How far a face goes: the shapes of a plain man's face, carried to a drawn one, are too small where its features are large and lie wrong where they are
others than his. Each is measured here on the face itself, in heights of its own lips and eyes, and made as large as an audience reads."""
from __future__ import annotations

import numpy as np
from scipy.spatial import cKDTree

import body as B
import seen as S
import wrap as W
from body import OURS
from people import Mesh

BROWS = {"Right": ((55, 107), (52, 105), (46, 70)), "Left": ((285, 336), (282, 334), (276, 300))}  # inner end, middle, outer end: lower and upper edge


def marks(X):
    c, s = W.our_landmarks()
    return (X[c] * s[..., None]).sum(1)


def rims(X):
    return {s: [(X[c] * w[..., None]).sum(1) for c, w in arcs] for s, arcs in W.our_rims().items()}


def step(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def brow_shapes(P):
    """The brows by three points each: the inner end, the middle, the outer end; the skin of the brow goes along, sliding over the skull."""
    L, R, out = marks(P), rims(P), {}
    T = W.shown_triangles()
    skin = np.setdiff1d(np.unique(T), np.nonzero(W.over_ball() < 1.03)[0])  # not a lid's edge or lining
    for side, s in (("Right", "R"), ("Left", "L")):
        a, m, b = (L[list(i)].mean(0) for i in BROWS[side])
        lid = np.concatenate(R[s])
        wide, tall = np.ptp(lid[:, 0]), np.ptp(lid[:, 2])
        h, x = np.clip(tall, .42 * wide, .66 * wide), 1 if side == "Left" else -1
        u = np.clip((P[skin, 0] - a[0]) * x / abs(b[0] - a[0]), -3, 3)
        t = np.clip(u, 0, 1)
        wa, wb = np.clip(1 - 2 * t, 0, 1), np.clip(2 * t - 1, 0, 1)
        wm = 1 - wa - wb
        line = wa * a[2] + wm * m[2] + wb * b[2]
        gap = max(m[2] - lid[:, 2].max(), .25 * wide)
        v = P[skin, 2] - line
        f = np.where(v > 0, 1 - step((v / wide - .10) / .75), step((1 + v / gap - .14) / .72))
        aside = np.where(u < 0, np.exp(-(u * abs(b[0] - a[0]) / (.34 * wide)) ** 2), np.where(u > 1, np.exp(-((u - 1) * abs(b[0] - a[0]) / (.30 * wide)) ** 2), 1))
        f = f * aside * (P[skin, 1] < L[[234, 454], 1].mean())

        def moved(da, dm, db, out_=0.0):
            """Each end by so many heights of an eye: across (outwards) and up."""
            D = np.zeros((len(skin), 3))
            for w, (dx, dz) in ((wa, da), (wm, dm), (wb, db)):
                D[:, 0] += w * dx * h * x
                D[:, 2] += w * dz * h
            Y = P[skin] + D * f[:, None]
            c, q = W.nearest(P, T, Y)
            N = S.normals(P, W.skin_triangles())
            on = (P[c] * q[..., None]).sum(1)
            X = np.zeros_like(P)
            X[skin] = np.where((f > .003)[:, None], on - P[skin] + (N[c] * q[..., None]).sum(1) * (out_ * h * f * wa)[:, None], 0)
            return W.THEIRS(X)
        out["browDown" + side] = moved((-.12, -.40), (-.04, -.32), (0, -.14), .03)
        k = max(1.0, .0155 / (1.10 * h))  # worry has to be read from a chair away: a grown face's brow goes 14 mm at least
        out["browInnerLift" + side] = moved((0, 1.10 * k), (0, .40 * k), (0, -.06))
        out["browOuterUp" + side] = moved((0, .10), (0, .52), (.03, .44))
        out["browIn" + side] = moved((-.15, -.10), (-.06, 0), (0, 0), .05)
        out["browLevel" + side] = moved((0, -.50), (0, 0), (0, .10))  # for the rest alone: a brow drawn worried made level
    out["browInnerUp"] = out["browInnerLiftLeft"] + out["browInnerLiftRight"]
    return out


def cheek_shapes(P, balls):
    """The lower lid up over the eye, and the cheek that pushes it up as one laughs."""
    R, out = rims(P), {}
    T = W.shown_triangles()
    skin = np.zeros(len(P), bool)
    skin[np.unique(W.skin_faces())] = True
    N = S.normals(P, W.skin_triangles())
    ring, _ = W.sockets()
    lining = (W.over_ball() < 1.03) & skin
    for side, s in (("Right", "R"), ("Left", "L")):
        up, low = R[s]
        c, r, *_ = balls[s]
        lid = np.concatenate([up, low])
        wide, tall, mid = np.ptp(lid[:, 0]), np.ptp(lid[:, 2]), (lid[:, 0].max() + lid[:, 0].min()) / 2
        o = np.argsort(low[:, 0])
        u = np.abs(P[:, 0] - mid) / (wide / 2)
        v = P[:, 2] - np.interp(P[:, 0], low[o, 0], low[o, 2])  # over the edge of the lid
        front = skin & (P[:, 1] < c[1] + .3 * r)
        under = v < .012 * wide
        lining_low = lining & (P[:, 2] < np.interp(P[:, 0], up[np.argsort(up[:, 0]), 0], (up[np.argsort(up[:, 0]), 2] + np.interp(np.sort(up[:, 0]), low[o, 0], low[o, 2])) / 2)) & (np.linalg.norm(P - c, axis=1) < 1.25 * r)
        width = np.exp(-(u / .92) ** 4)
        out["eyeSquint" + side], out["cheekSquint" + side] = {}, {}
        for n, much, reach, puff in (("eyeSquint", .26 * tall, .55 * wide, 0.0), ("cheekSquint", .13 * tall, 1.15 * wide, .05 * wide)):
            f = np.where(under | lining_low, 1 - step(-v / reach), 0) * width * front
            D = np.zeros_like(P)
            D[:, 2] = much * f
            if puff:  # a cushion half an eye under it
                h = np.exp(-((v + .48 * wide) / (.30 * wide)) ** 2 - (u / .85) ** 2) * front
                D[:, 2] += 1.5 * puff * h
                D += N * (puff * h)[:, None]
            Y = P + D
            w = Y - c
            d = np.linalg.norm(w, axis=1)
            least = np.where(skin, W.over_ball(), 1.0) * r
            go = (f > .01) & (d < least) & (Y[:, 1] < c[1])
            Y = np.where(go[:, None], c + w * (least / np.maximum(d, 1e-9))[:, None], Y)
            D = np.where(((f > .003) | (np.abs(D).max(1) > 1e-6))[:, None], Y - P, 0)
            i, on = W.roots()[s]
            D[i] = D[on].mean(1)
            out[n + side] = W.THEIRS(D)
    return out


def _over(X, n=12):
    """The highest places of points from the front to the back."""
    y = np.linspace(X[:, 1].min(), X[:, 1].max(), n + 1)
    of = np.clip(np.searchsorted(y, X[:, 1]) - 1, 0, n - 1)
    on = np.unique(of)
    return (y[on] + y[on + 1]) / 2, np.array([X[of == i, 2].max() for i in on])


def tuned(P, keys, log=print):
    """The shapes of the mouth and the lids as large as this face needs, its teeth and its tongue where they belong in an open mouth."""
    L = marks(P)
    lips, wide = abs(L[0, 2] - L[17, 2]), np.linalg.norm(L[61] - L[291])
    at = lambda *n: marks(P + sum(OURS(keys[k]) for k in n))  # noqa: E731
    gain = {}
    F, U, J = at("mouthFrownLeft", "mouthFrownRight"), at("mouthPucker"), at("jawOpen")
    gain["mouthFrown"] = (.55 * lips, L[[61, 291], 2].mean() - F[[61, 291], 2].mean())
    gain["mouthPucker"] = (.36 * wide, wide - abs(U[61, 0] - U[291, 0]))
    gain["jawOpen"] = (np.clip(1.8 * lips, .55 * wide, .85 * wide), (L[17, 2] - J[17, 2]) - (L[0, 2] - J[0, 2]))
    G = at("mouthSmileLeft", "mouthSmileRight")
    gain["mouthSmile"] = (.17 * wide, np.linalg.norm(G[[61, 291]] - L[[61, 291]], axis=1).mean())
    said = []
    for n, (want, have) in gain.items():
        k = float(np.clip(want / max(have, 1e-5), 1.0 if n == "mouthSmile" else .7, 2.4))
        said.append(f"{n} {k:.2f}")
        for q in (n, n + "Left", n + "Right"):
            if q in keys:
                keys[q] = keys[q] * k
    # A jaw turns about its joint; the shape made for a small turn, drawn out for a large mouth, would go back into the neck.
    D = OURS(keys["jawOpen"]).copy()
    chin = marks(P + D)[152] - L[152]
    D[:, 1] *= np.clip(.55 * abs(chin[2]) / max(chin[1], 1e-6), .3, 1)
    keys["jawOpen"] = W.THEIRS(D)
    for s in ("Left", "Right"):
        keys["mouthNarrow" + s] = keys["mouthNarrow" + s] * float(said[1].split()[1])
    log("this face's shapes beside a plain man's: " + ", ".join(said))
    # Lips rolled outward, as in a pout: there is no such shape, only the one inward; back from that, a fifth of the lips' height.
    out = -(.5 * (OURS(keys["mouthRollUpper"])) + .6 * OURS(keys["mouthRollLower"]))
    keys["mouthRollOut"] = W.THEIRS(out * .20 * lips / max(np.linalg.norm(out, axis=1).max(), 1e-5))
    # Shut lips hide both rows of teeth. An open mouth: the lower teeth behind the lip with their tips above it, the tongue behind and under them.
    g = B.base()[2]
    part = lambda n: np.unique(g[f"helper-{n}"][..., 0])  # noqa: E731
    low, tongue, up = part("lower-teeth"), part("tongue"), part("upper-teeth")
    size = W.size_of(P)
    bag = np.nonzero(W._bag())[0]
    # The lower lip's edge: what goes with the jaw and is then highest in the middle. (The detector's mark for it lies on the upper lip of a shut mouth.)
    skin, J = np.unique(W.skin_faces()), OURS(keys["jawOpen"])
    lo = skin[(np.abs(P[skin, 0] - L[17, 0]) < .1 * wide) & (np.linalg.norm(P[skin] - L[17], axis=1) < 1.3 * lips) & (np.linalg.norm(J[skin], axis=1) > .6 * np.linalg.norm(J[skin[np.linalg.norm(P[skin] - L[17], axis=1).argmin()]]))]
    lo = lo[P[lo, 1] < P[lo, 1].min() + .010 * size]
    edge = lo[(P + J)[lo, 2].argmax()]
    for n in ("jawOpen", "mouthFunnel", "mouthPucker", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthShrugLower", "mouthRollLower", "jawForward"):
        D = OURS(keys[n])
        T = P + D
        lip = T[edge]
        mid = lambda i: i[np.abs(T[i, 0] - lip[0]) < .16 * wide]  # noqa: E731
        q = mid(low)
        back = max(0.0, lip[1] + .0022 * size - T[q, 1].min())
        down = (lip[2] + .0020 * size - T[q, 2].max()) if n == "jawOpen" else 0.0
        D[low] += (0, back, down)
        if n == "jawOpen":  # and nowhere out through the lip, the chin or the cheeks
            Q, shown = P + D, W.shown_triangles()
            shown = shown[~W._inside()[shown].any(1)]
            N = S.normals(Q, W.skin_triangles())
            mid_x = lip[0]
            for _ in range(4):
                X = (P + D)[low]
                c, s = W.nearest(Q, shown, X)
                normal = (N[c] * s[..., None]).sum(1)
                out = np.einsum("ni,ni->n", X - (Q[c] * s[..., None]).sum(1), normal) + .0025 * size
                out = np.where(np.linalg.norm(X - (Q[c] * s[..., None]).sum(1), axis=1) < .03 * size, np.maximum(out, 0), 0)
                sides = np.abs(normal[:, 0]) > .6
                go = float(np.percentile((out / np.maximum(-normal[:, 1], .5))[~sides], 97)) if (~sides).any() else 0.0
                wide_ = np.abs(X[:, 0] - mid_x)
                k = float(np.clip(1 - np.percentile((out / np.maximum(wide_, .3 * wide_.max())), 97), .9, 1)) if (out[sides] > 0).any() else 1.0
                D[low] += np.stack([(k - 1) * (X[:, 0] - mid_x), np.full(len(low), min(go, .006 * size)), 0 * X[:, 0]], 1)
                back += min(go, .006 * size)
        deep = np.clip((T[bag, 2].max() - T[bag, 2]) / max(np.ptp(T[bag, 2]), 1e-6), 0, 1)  # the floor of the bag with them
        D[bag] += np.stack([0 * deep, back * deep, min(down, 0) * deep], 1)
        T = P + D
        if n == "jawOpen":
            length = np.ptp(P[tongue, 1])
            T = P + D
            q = mid(low)
            D[tongue] += (0, T[q, 1].max() + .06 * length - T[tongue, 1].min(), 0)
            # It lies behind them, its tip a little lower than theirs, and rises to the back as their two rows do.
            Y = (P + D)[tongue]
            ys = np.linspace(Y[:, 1].min(), Y[:, 1].max(), 9)
            high = np.array([Y[np.argsort(np.abs(Y[:, 1] - y))[:24], 2].max() for y in ys])
            row = T[low][T[low, 2] > np.interp(T[low, 1], *_over(T[low])) - .003 * size]
            rise = np.polyfit(row[:, 1], row[:, 2], 1)[0]
            bed = T[q, 2].max() - .0045 * size + max(.22, .9 * rise) * (ys - ys[0])
            D[tongue, 2] += np.interp(Y[:, 1], ys, bed - high)
        else:
            D[tongue] += (0, back, 0)
        keys[n] = W.THEIRS(D)
    return keys


def at_rest(P, balls, look):
    """What a face drawn wide awake or worried needs to look calm: how much of which shape it has at rest."""
    out, R, L = {}, rims(P), marks(P)
    for side, s in (("Left", "L"), ("Right", "R")):
        c, r, *_ = balls[s]
        iris, (up, low) = r * np.sin(look), R[s]
        drop = up[10:15, 2].mean() - (c[2] + .62 * iris)  # a fifth of the iris lies under the lid
        out["eyeBlink" + side] = float(np.clip(drop / (up[10:15, 2].mean() - low[10:15, 2].mean()), 0, .34))
        a, m, b = (L[list(i)].mean(0) for i in BROWS[side])
        wide = np.ptp(np.concatenate(R[s])[:, 0])
        h = np.clip(np.ptp(np.concatenate(R[s])[:, 2]), .42 * wide, .66 * wide)
        # Calm is a brow whose inner end stands a little under its middle and no lower than its outer end, or it looks stern.
        out["browLevel" + side] = float(np.clip((a[2] - max(m[2] - .10 * wide, b[2] + .03 * wide)) / (.5 * h), -1.2, 1))
    for k in ("eyeBlink", "browLevel"):  # alike on both sides, or it winks
        out[k + "Left"] = out[k + "Right"] = (out[k + "Left"] + out[k + "Right"]) / 2
    return out


def rested(meshes, rest):
    """Meshes that stand at rest with so much of some shapes, and their other shapes from there."""
    for m in meshes:
        by = {}
        for k, a in rest.items():
            if abs(a) > .01 and k in m.keys:
                by[k] = a * m.keys[k] + (4 * a * (1 - a) * m.keys[k + ".mid"] if k + ".mid" in m.keys else 0)
        if not by:
            continue
        m.P = m.P + sum(by.values())
        for side in ("Left", "Right"):
            if (d := by.get("eyeBlink" + side)) is None:
                continue
            a = rest["eyeBlink" + side]
            m.keys["eyeBlink" + side] = m.keys["eyeBlink" + side] - d
            if f"eyeBlink{side}.mid" in m.keys:
                m.keys[f"eyeBlink{side}.mid"] = m.keys[f"eyeBlink{side}.mid"] * (1 - a) ** 2
            for n, k in (("eyeWide", .35), ("eyeLookUp", .6)):
                m.keys[n + side] = k * m.keys.get(n + side, 0 * d) - (1.0 if n == "eyeWide" else .5) * d
    for m in meshes:
        for k in [k for k in m.keys if k.startswith("browLevel")]:
            del m.keys[k]
    return meshes
