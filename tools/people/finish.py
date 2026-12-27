"""What a close-up asks for besides the face itself: the dark edge of lashes on a lid, an even row of teeth, hair without cracks and stray threads."""
from __future__ import annotations

import numpy as np
from scipy.ndimage import gaussian_filter1d, maximum_filter1d
from scipy.sparse.csgraph import dijkstra
from scipy.spatial import cKDTree

import bound
import seen as S
import wrap as W
from body import OURS
from people import Mesh, hexed, linear

STEP = lambda x: (t := np.clip(x, 0, 1)) * t * (3 - 2 * t)  # noqa: E731


def lashes(rims, go, balls, man=False, drawn=True, tint="#1d120c", n=121):
    """The lashes of both upper lids as one solid dark edge that widens to the outer corner and ends in a few points (`drawn`), or as many short thin
    ones; a man's are a line. They stand on the lid's rim and turn with it about the ball. `rims`: that line for each side; `go`: how far it goes with
    each shape."""
    V, F, K, first = [], [], {}, 0
    for side, s in (("Left", "L"), ("Right", "R")):
        X, (c, r, *_) = rims[s], balls[s]
        far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(X, axis=0), axis=1))]
        t = np.linspace(0, 1, n)  # from the outer corner to the inner one
        line = lambda Y: np.stack([np.interp(t * far[-1], far, Y[:, i]) for i in range(3)], 1)  # noqa: B023, E731
        soft = np.array([1, 4, 6, 4, 1]) / 16

        def smooth(Y, r=6):
            for _ in range(r):
                Y = np.concatenate([Y[:1], Y[:1], Y, Y[-1:], Y[-1:]])
                Y = np.stack([np.convolve(Y[:, i], soft, "valid") for i in range(3)], 1)  # noqa: B023
            return Y
        R, wide = smooth(line(X)), np.linalg.norm(X[0] - X[-1])
        out = (R - c) / np.linalg.norm(R - c, axis=1, keepdims=True)
        up = np.array([0, 0, 1.0]) - out[:, 2:] * out
        up /= np.linalg.norm(up, axis=1, keepdims=True)
        aside = np.array([1.0 if s == "L" else -1.0, 0, 0])
        ends, inner = STEP(t / .04), STEP((.86 - t) / .34)
        if man:
            long, much = .030 * np.ones(n), 0
        elif drawn:
            points = 1 - np.abs(2 * ((t * 7.5) % 1) - 1) ** 1.4
            long, much = (.045 + .115 * (1 - t) ** 1.3) * (1 - .26 * (1 - points) * STEP((.55 - t) / .2)), 1
        else:
            points = 1 - np.abs(2 * ((t * 30.5) % 1) - 1) ** 1.2
            long, much = (.050 + .060 * (1 - t)) * (1 - .62 * (1 - points)), .7
        way = .80 * out + .62 * up + much * .95 * STEP((.42 - t) / .42)[:, None] * aside
        way /= np.linalg.norm(way, axis=1, keepdims=True)
        thick = (.012 if man else .030 if drawn else .016) * wide * (.35 + .65 * ends) * inner
        low = R - .006 * wide * inner[:, None] * up + .004 * wide * inner[:, None] * out
        three = [low, low + way * (long * wide * (.12 + .88 * ends) * inner)[:, None], R + thick[:, None] * up + .006 * wide * inner[:, None] * out]
        Y = np.concatenate(three)
        i = np.arange(n - 1)
        for a, b in ((0, 1), (1, 2), (2, 0)):
            F.append(first + np.stack([a * n + i, b * n + i, b * n + i + 1, a * n + i + 1], 1))
        F.append(first + np.array([[0, n, 2 * n, 2 * n], [n - 1, 3 * n - 1, 2 * n - 1, 2 * n - 1]]))
        o, root = Y - np.tile(R, (3, 1)), np.tile(R, (3, 1))

        def gone(D):
            """How far each point goes when the rim goes so far: along with it, and turned about the ball."""
            by = np.tile(smooth(line(D)), (3, 1))  # noqa: B023
            q = root + by  # noqa: B023
            x = np.arctan2(q[:, 2] - c[2], c[1] - q[:, 1]) - np.arctan2(root[:, 2] - c[2], c[1] - root[:, 1])  # noqa: B023
            x = np.clip(x, -1.1, 1.1) * STEP((np.hypot(root[:, 2] - c[2], c[1] - root[:, 1]) / np.linalg.norm(root - c, axis=1) - .45) / .35)  # noqa: B023
            x = np.tile(smooth(np.repeat(x[:n, None], 3, 1), 12)[:, 0], 3)  # not at the corners, that lie beside the ball
            turned = np.stack([o[:, 0], np.cos(x) * o[:, 1] + np.sin(x) * o[:, 2], np.cos(x) * o[:, 2] - np.sin(x) * o[:, 1]], 1)  # noqa: B023
            return by + turned - o  # noqa: B023
        for k, D in go[s].items():
            d = gone(go[s][k[:-4]] / 2 + D) - gone(go[s][k[:-4]]) / 2 if k.endswith(".mid") else gone(D)
            if np.abs(d).max() > 2e-5:
                K.setdefault(k, {})[s] = d
        V.append(Y)
        first += len(Y)
    k = {n_: np.concatenate([d.get(s, np.zeros_like(V[i])) for i, s in enumerate("LR")]) for n_, d in K.items()}
    V, F = np.concatenate(V), np.concatenate(F)
    return Mesh(V, F, np.zeros((len(F), 4, 2)), {"head": np.ones(len(V))}, k, dict(rough=.6, color=list(linear(hexed(tint)))), {}, divide=0)


def before(m, P, T, balls, wide):
    """Lashes led out of the skin `P`, `T` where a heavy lid hangs over them, or only their points come through it, as flakes."""
    n = len(m.P) // 6  # three rows for each side, the first on the rim
    for i, s in enumerate("LR"):
        rows = [slice((3 * i + r) * n, (3 * i + r + 1) * n) for r in range(3)]
        out = m.P[rows[1]] - balls[s][0]
        out /= np.linalg.norm(out, axis=1, keepdims=True)
        need = np.zeros(n)
        for r in rows[1:]:
            t, by = W.nearest_of(P, T, m.P[r])
            a, b, c = (P[T[t, k]] for k in range(3))
            N = np.cross(b - a, c - a)
            N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
            at = (np.stack([a, b, c], 1) * by[..., None]).sum(1)
            need = np.maximum(need, (.0035 * wide - ((m.P[r] - at) * N).sum(1)) / np.maximum((N * out).sum(1), .4))
        need = np.clip(maximum_filter1d(need, 7), 0, .035 * wide)
        need = gaussian_filter1d(need, 4, mode="nearest") * np.minimum(np.arange(n)[::-1] / 12, 1)
        for r in rows[1:]:
            m.P[r] += need[:, None] * out


def teeth(m, size, drawn=False, tone="#ece5da"):
    """One even row above and below out of modelled teeth: their picture calmer, and a band along them that closes the dark gaps: behind their fronts,
    or for a drawn face before them, so that it shows as one row with a soft shade where a tooth ends. Returns the band; the upper ones hang a little
    higher, for a mouth that speaks shows less of them than one that grins."""
    im = m.pictures[m.look["picture"]].astype(float)[..., :3] / 255
    most, least = im.max(2), im.min(2)
    white = STEP(((most - least) / np.maximum(most, .02) - .42) / -.16)[..., None] * STEP((most - .16) / .12)[..., None]
    ivory, gum = hexed(tone), np.array([.66, .33, .33])
    teeth_ = ivory * np.clip(.80 + .26 * most[..., None], 0, 1.05)
    gums = gum * np.clip(im / np.maximum(np.median(im[white[..., 0] < .1], 0), .05), .5, 1.25)
    m.pictures = {**m.pictures, m.look["picture"]: (np.clip(white * teeth_ + (1 - white) * gums, 0, 1) * 255 + .5).astype(np.uint8)}
    look = S.looked_up(np.repeat(white, 3, 2) * 255, m.uv.mean(1))[:, 0] / 255
    crown = np.unique(m.F[look > .6])
    moves = np.linalg.norm(m.keys["jawOpen"], axis=1) > .3 * np.linalg.norm(m.keys["jawOpen"], axis=1).max() if "jawOpen" in m.keys else m.P[:, 2] < np.median(m.P[crown, 2])
    V, F, U, keys, n = [], [], [], {k: [] for k in m.keys}, 0
    for low in (False, True):
        q = crown[moves[crown] == low]
        X = m.P[q]
        mid = np.array([(X[:, 0].max() + X[:, 0].min()) / 2, X[:, 1].max()])
        a = np.arctan2(X[:, 0] - mid[0], mid[1] - X[:, 1])
        r = np.hypot(X[:, 0] - mid[0], X[:, 1] - mid[1])
        t = np.linspace(-1.05, 1.05, 61)
        near = np.abs(a[:, None] - t) < .075
        far = np.array([np.percentile(r[k], 88) if k.sum() > 3 else np.nan for k in near.T])
        tip, root = (np.array([np.percentile(X[k, 2], p) if k.sum() > 3 else np.nan for k in near.T]) for p in ((8, 92) if not low else (92, 8)))
        ok = np.isfinite(far)
        far, tip, root = (np.interp(t, t[ok], v[ok]) for v in (far, tip, root))
        for _ in range(3):
            far, tip, root = (np.convolve(np.r_[v[0], v, v[-1]], (.25, .5, .25), "valid") for v in (far, tip, root))
        rows = [np.stack([mid[0] + (far - d * size) * np.sin(t), mid[1] - (far - d * size) * np.cos(t), root + (tip - root) * h], 1) for h, d in (((-.25, .0010), (.35, -.0005), (.80, -.0004), (1.0, .0002), (1.02, .0022)) if drawn else ((-.12, .0012), (.35, .0007), (.86, .0010)))]
        Y, i = np.concatenate(rows), np.arange(len(t) - 1)
        for k in range(len(rows) - 1):
            U.append(np.stack([np.stack([(i + a) / 60, np.full(60, .3 + .4 * low)], 1) for a in (0, 1, 1, 0)], 1))
            F.append(n + np.stack([k * len(t) + i, k * len(t) + i + 1, (k + 1) * len(t) + i + 1, (k + 1) * len(t) + i], 1))
        j = q[cKDTree(X).query(Y)[1]]
        for k, D in m.keys.items():
            keys[k].append(D[j])
        V.append(Y)
        n += len(Y)
    V, F = np.concatenate(V), np.concatenate(F)
    # The gum below goes only as far down as the shut mouth needs, or it comes out through the chin of an open one.
    low = np.percentile(m.P[crown[moves[crown]], 2], 4)
    under = (moves & (m.P[:, 2] < low - .0025 * size))[m.F].all(1)
    m.F, m.uv = m.F[~under], m.uv[~under]
    up = np.array([0, 0, .0016 * size])
    m.P = m.P + np.where(moves[:, None], 0, up)
    V[:n // 2] += up
    # The shade between two teeth: narrow in front, for they stand turned away at the sides; the middle of the row is between two.
    x = (np.arange(1024) + .5) / 1024 * 2.1 - 1.05
    rows = []
    for ends in ((.27, .50, .72, .90), (.17, .35, .56, .76)):
        far = np.min([np.abs(np.abs(x) - e) for e in (0, *ends)], 0)
        rows.append(1 - .15 * np.exp(-(far / .016) ** 2) - .05 * np.exp(-(far / .05) ** 2))
    shade = np.repeat(np.stack([rows[0]] * 32 + [rows[1]] * 32), 1, 0)[..., None] if drawn else .84 * np.ones((64, 1024, 1))
    shade = shade * (1 - .84 * STEP(1.04 * (1 - np.cos(x))))[None, :, None]  # and darker to the back, as `paint.deepened` has the teeth behind it
    row = Mesh(V, F, np.concatenate(U), {"head": np.ones(len(V))}, {k: np.concatenate(v) for k, v in keys.items()}, dict(m.look, picture="color", rough=.35), {"color": ((shade * hexed(tone) + (1 - np.minimum(shade / .8, 1)) * np.array([.29, .08, .07])) * 255 + .5).astype(np.uint8)}, divide=0)
    return row


def combed(m, hair, wide, whole=None, log=print):
    """Generated hair made to bear a lamp: threads thinner than a hundredth of the face go back into the hair they come from, and the steps between its
    locks, black in every slanting light, are smoothed. `whole`: the mesh before anything was cut from it, which says what is thick."""
    whole = whole or m
    fill = bound.Inside(whole, wide / 105 * 300)
    d, _ = fill.tree.query(m.P)
    A, _ = bound._joined(m)
    thin = (d > 2.3 * fill.a) & (hair > .3)
    if thin.sum() > .12 * (hair > .3).sum():  # so much isn't stray: hair of a skin with holes, whose inside isn't known, or fine strands all over
        thin[:] = False
    if thin.any() and not thin.all():
        L = A.tocoo()
        L.data = np.linalg.norm(m.P[L.row] - m.P[L.col], axis=1) + 1e-9
        far, _, back = dijkstra(L.tocsr(), indices=np.nonzero(~thin)[0], min_only=True, return_predecessors=True)
        to = np.arange(len(m.P))
        for k in np.nonzero(thin & np.isfinite(far))[0]:
            q = k
            while thin[q]:
                q = back[q]
            to[k] = q
        T = to[m.F]
        lost = thin & ~np.isfinite(far)
        bad = lost[m.F].any(1) | (T[:, 0] == T[:, 1]) | (T[:, 1] == T[:, 2]) | (T[:, 0] == T[:, 2])
        used, F = np.unique(T[~bad], return_inverse=True)
        m = Mesh(m.P[used], F.reshape(-1, 4), m.uv[~bad], {k: v[used] for k, v in m.W.items()}, {k: v[used] for k, v in m.keys.items()}, m.look, m.pictures, m.divide)
        hair = hair[used]
    _, mean = bound._joined(m)
    edge = np.zeros(len(m.P), bool)
    T = S.triangles(m)[0]
    E, times = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1), axis=0, return_counts=True)
    edge[E[times == 1].ravel()] = True
    w = np.clip(hair * 1.4 - .2, 0, 1)
    for _ in range(3):
        w = np.minimum(w, mean @ w + .1)
    w = (w * ~edge)[:, None]
    P = m.P.copy()
    for _ in range(14):
        P += .55 * w * (mean @ P - P)
        P -= .57 * w * (mean @ P - P)
    log(f"hair combed: {int(thin.sum())} points of stray threads, moved {np.linalg.norm(P - m.P, axis=1)[hair > .5].mean() * 1000:.2f} mm in the mean")
    m.P = P
    return m
