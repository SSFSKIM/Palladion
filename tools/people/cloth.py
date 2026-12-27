"""What of a figure's one skin is which garment, by the author's words, and the body that is under it: for a cloth that falls by itself.

`<figure>/part` in the figure's file gives each face a number, the names are in the mesh's meta: "skin", "shoes", "clothes" (what lies close), "inside" (the
inner side of a sheet, which a generator makes as a second layer) and what hangs, by its word. `<name>.under.npz` is the body: `points`, `faces`, `bones`,
`weights`, never drawn. The card's `[cloth.<word>]` says of what it is."""
import re

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

import seen as S
import wrap as W
from people import Mesh

#: What hangs, and whether it does so from the shoulders behind ("back"), from the waist ("waist") or all round from the shoulders ("all").
HANGS = {**dict.fromkeys(("gown", "dress", "robe", "tunic", "toga", "coat", "overcoat", "nightgown", "nightshirt", "kimono", "smock", "habit"), "all"),
         **dict.fromkeys(("skirt", "kilt", "apron"), "waist"), **dict.fromkeys(("cloak", "cape", "mantle", "shawl"), "back")}
#: The stuffs that a cloth can be of, and the words for them.
STUFFS = {"silk": "silk satin taffeta", "chiffon": "chiffon gauze tulle lace muslin", "nylon": "nylon polyester", "cotton": "cotton calico scrubs flannel", "linen": "linen",
          "wool": "wool woollen woolen tweed velvet felt knitted fur tartan cashmere", "denim": "denim", "canvas": "canvas corduroy oilskin hessian", "leather": "leather suede"}


def said(wear):
    """The garments that hang, in the order of the author's words, and of what each is."""
    out = {}
    for part in re.split(r",|;| over | under | with | and ", wear.lower()):
        words = re.findall(r"[a-z]+", part)
        for i, w in enumerate(words):
            if w in HANGS and w not in out:
                of = [s for x in words[:i][::-1] + words[i:] for s, names in STUFFS.items() if x in names.split()]
                out[w] = of[0] if of else "cotton"
    return out


def _grown(ok, T, n, seeds):
    """The points that hang together with the seeds through points that are `ok`."""
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    E = E[ok[E].all(1)]
    _, of = connected_components(coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (n, n)), directed=False)
    return ok & np.isin(of, np.unique(of[seeds & ok]))


def parts(m, lab, skin, joints, height, wear, log=print):
    """`(names, a number for each triangle, the garments that were found)`. `lab`: the colour of each point; `skin`: how bare it is."""
    T, words = S.triangles(m)[0], said(wear)
    P, N = m.P, S.normals(m.P, T)
    names, of = ["skin", "shoes", "clothes", "inside"], np.full(len(P), 2)
    of[skin > .5] = 0
    J = lambda n: (joints[n + ".L"] + joints[n + ".R"]) / 2  # noqa: E731
    hip, knee, foot, top = J("upperleg01"), J("lowerleg01"), J("foot"), J("upperarm01")
    feet = np.concatenate([joints[f"foot.{s}"] + x * (joints[f"toes.{s}"] - joints[f"foot.{s}"]) for s in "LR" for x in np.linspace(-.25, 1.4, 8)[:, None]]).reshape(-1, 3)
    of[(P[:, 2] < foot[2] + .02 * height) & (skin <= .5) & (cKDTree(feet[:, :2]).query(P[:, :2])[0] < .042 * height)] = 1
    found = {}
    middle = hip * .5 + top * .5
    out = P - np.array([0, 1, 0]) * middle[1]
    out = out - np.where(np.abs(P[:, 2:]) >= 0, [[0, 0, 1]], 0) * out[:, 2:]
    out[:, 0] -= middle[0]
    out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
    away = (N * out).sum(1)
    for w, stuff in words.items():
        if HANGS[w] != "back":
            continue
        at = np.array([middle[0], 0, top[2] - .08 * height])
        seeds = (np.abs(P[:, 0] - at[0]) < .05 * height) & (np.abs(P[:, 2] - at[2]) < .03 * height) & (N[:, 1] > .5) & (P[:, 1] > middle[1])
        if not seeds.any():
            continue
        seeds &= P[:, 1] > np.percentile(P[seeds, 1], 75)  # the outermost there: what is worn under it has a back too
        tone = np.median(lab[seeds], 0)
        ok = (np.linalg.norm((lab - tone) / (2.2, 1, 1), axis=1) < 17) & (of != 0)
        on = _grown(ok, T, len(P), seeds)
        low = P[on, 2].min()
        if on.sum() < 300 or low > at[2] - .06 * height:
            continue
        names.append(w)
        of[on] = np.where(away[on] < -.15, 3, len(names) - 1)
        found[w] = stuff
        log(f"the {w}, of {stuff}: {on.sum()} points, down to {low / height:.2f} of the height")
    cloak = of >= 4
    # A skirt spans the legs: in the middle between them there is cloth in front or behind, down to its hem.
    mid = (np.abs(P[:, 0] - (knee[0] + hip[0]) / 2) < .006 * height) & ~cloak & (of != 0) & (of != 3) & (P[:, 2] < hip[2] - .02 * height)
    hem = hip[2]
    for front in (True, False):
        z = np.sort(P[mid & ((P[:, 1] < knee[1]) == front), 2])[::-1]
        if len(z) < 5:
            continue
        gap = np.nonzero(np.diff(np.r_[hip[2] - .02 * height, z]) < -.03 * height)[0]
        hem = min(hem, z[gap[0] - 1] if len(gap) and gap[0] else hip[2] if len(gap) else z[-1])
    low = [w for w in words if HANGS[w] != "back"]
    if low and hem < hip[2] - .07 * height:
        w = low[0]
        names.append(w)
        n = len(names) - 1
        # Its hem runs round: beside the middle it is as low as the outermost surface goes.
        axis = (knee + hip) / 2
        r, a = np.hypot(P[:, 0] - axis[0], P[:, 1] - axis[1]), np.arctan2(P[:, 1] - axis[1], P[:, 0] - axis[0])
        arms = np.linalg.norm(P[:, None, :2] - np.array([joints[f"wrist.{s}"][:2] for s in "LR"])[None], axis=2).min(1) < .06 * height
        body = ~cloak & ~arms
        ia, iz = ((a + np.pi) / (2 * np.pi) * 60).astype(int) % 60, np.clip((P[:, 2] / (.01 * height)).astype(int), 0, 120)
        far = np.zeros((60, 121))
        np.maximum.at(far, (ia[body], iz[body]), r[body])
        far = np.maximum(far, np.maximum(np.roll(far, 1, 0), np.roll(far, -1, 0)))
        below = P[:, 2] < hip[2]
        out_ = N[:, 0] * np.cos(a) + N[:, 1] * np.sin(a)
        outer = (r > far[ia, iz] - .05 * height) & (out_ > -.15)
        waist = hip[2] + .10 * height
        on = body & (of == 2) & (P[:, 2] >= hem - .004 * height) & (~below | outer) & ((P[:, 2] < waist) | (HANGS[w] == "all"))
        of[on] = n
        of[body & (of == 2) & below & (P[:, 2] >= hem - .004 * height) & (out_ < -.15)] = 3
        found[w] = words[w]
        log(f"the {w}, of {words[w]}: {on.sum()} points, down to {hem / height:.2f} of the height")
    # A triangle is what most of its corners are; and the borders without crumbs.
    C = np.eye(len(names))[of]
    A = coo_matrix((np.ones(3 * len(T)), (T.ravel(), T[:, [1, 2, 0]].ravel())), (len(P),) * 2).tocsr()
    A = A + A.T
    for _ in range(5):
        C = A @ C + C * 2
        C /= np.maximum(C.sum(1, keepdims=True), 1e-9)
    return names, C[T].sum(1).argmax(1).astype(np.int32), found


def under(P, D, names, skin_of, deep=.004, log=print):
    """The body beneath: our points `P` (in the figure's pose) with their bones `D`, pushed so that it lies inside the figure, `skin_of` meshes, everywhere."""
    F = W.skin_faces()
    T = np.concatenate([F[:, :3], F[:, [0, 2, 3]]])
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])]
    used, T = np.unique(T, return_inverse=True)
    T, X = T.reshape(-1, 3), P[used].copy()
    A = coo_matrix((np.ones(3 * len(T)), (T.ravel(), T[:, [1, 2, 0]].ravel())), (len(X),) * 2).tocsr()
    A = ((A + A.T) > 0).astype(float)
    A = A.multiply(1 / np.maximum(np.asarray(A.sum(1)), 1)).tocsr()
    V = np.concatenate([m.P for m in skin_of])
    N = np.concatenate([S.normals(m.P, S.triangles(m)[0]) for m in skin_of])
    tree = cKDTree(V)
    for r in range(8):
        n = S.normals(X, T)
        d, i = tree.query(X, 8)
        same = np.einsum("nkj,nj->nk", N[i], n) > .2
        out = np.where(same, np.einsum("nkj,nkj->nk", X[:, None] - V[i], N[i]), -9.0)
        out = np.where(same.any(1), np.max(out, 1), -9.0)
        push = np.where(d[:, 0] < .06, np.clip(out + deep, 0, .03), 0)
        if r < 6:
            push = np.maximum(push, .5 * (A @ push))
        X = X - n * push[:, None]
        far = np.linalg.norm(X - P[used], axis=1, keepdims=True)
        X = P[used] + (X - P[used]) * np.minimum(1, .04 / np.maximum(far, 1e-9))
    E = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), 1)
    open_ = (np.unique(E, axis=0, return_counts=True)[1] != 2).sum()
    log(f"the body under it: {len(X)} points, {(push > .001).sum()} still not inside, {open_} open edges")
    return dict(points=X, faces=T.astype(np.int32), bones=np.array(names), weights=D[used].astype(np.float32))


def _inside(X, on, shown, by):
    """Those of the places `X` marked by `on` that lie by so much inside the meshes `shown`."""
    P, N = np.concatenate([m.P for m in shown]), np.concatenate([S.normals(m.P, S.triangles(m)[0]) for m in shown])
    i, out = np.nonzero(on)[0], on.copy()
    d, k = cKDTree(P).query(X[i], 6)
    out[i] = np.einsum("nkj,nkj->nk", X[i][:, None] - P[k], N[k]).max(1) < -by
    return out


def neck(under, face, shown, colour):
    """Our own neck out of the body `under` a figure, that shows where a turned or lifted head draws the generated one out of its collar; where it lies
    inside what is `shown` of the head."""
    X, T, W_ = under["points"], under["faces"], under["weights"]
    at = {n: i for i, n in enumerate(under["bones"])}
    up = W_[:, [at[n] for n in ("neck01", "neck02", "neck03")]].sum(1)
    chin = face.at[152]
    on = (up > .25) & (X[:, 2] < chin[2] - .04 * face.wide + .3 * np.maximum(X[:, 1] - chin[1] - .5 * face.wide, 0)) & (X[:, 1] > chin[1] + .12 * face.wide)
    used = np.nonzero(on)[0]
    if len(used) < 30:
        return None
    # What of it would stick out is drawn in towards its middle line.
    z, X = X[used, 2], X.copy()
    cuts = np.linspace(z.min(), z.max(), 9)
    middle = np.stack([np.interp(z, cuts, [X[used, j][np.argsort(np.abs(z - q))[:40]].mean() for q in cuts]) for j in (0, 1)] + [z], 1)
    share, ok = np.full(len(used), .45), np.zeros(len(used), bool)
    for f in (1.0, .92, .84, .76, .68, .6, .52, .45):
        Y = np.zeros_like(X)
        Y[used] = middle + (X[used] - middle) * (f, f, 1)
        now = _inside(Y, on, shown, .012 * face.wide)[used] & ~ok
        share[now], ok = f, ok | now
    near = cKDTree(X[used]).query(X[used], 12)[1]
    for _ in range(3):
        share = np.minimum(share, share[near].mean(1))
    X[used] = middle + (X[used] - middle) * np.c_[share, share, np.ones(len(used))]
    T = T[on[T].all(1)]
    if len(T) < 40:  # a large head sits on the shoulders
        return None
    return _own(dict(under, points=X), T, colour)


def scalp(under, face, shown, colour):
    """Our own scalp out of the body `under` a figure, of the hair's colour: what shows where generated hair has holes. Only where it lies inside what
    is `shown` of the head, and not at the ears."""
    X, wide = under["points"], face.wide
    ear, brow = face.at[[234, 454]].mean(0), face.at[10]
    on = (X[:, 1] > ear[1] + .24 * wide) & (X[:, 2] > ear[2] - .24 * wide) | (X[:, 2] > brow[2] + .12 * wide)
    for q in (234, 454):
        on &= np.linalg.norm(X - face.at[q] - (0, .1 * wide, 0), axis=1) > .24 * wide
    T = under["faces"][_inside(X, on, shown, .012 * wide)[under["faces"]].all(1)]
    return _own(under, T, colour, rough=.8) if len(T) > 40 else None


def _own(under, T, colour, rough=.55):
    X, W_, at = under["points"], under["weights"], {n: i for i, n in enumerate(under["bones"])}
    used, T = np.unique(T, return_inverse=True)
    T = T.reshape(-1, 3)
    grey = np.asarray(colour, float)
    lin = np.where(grey <= .04045, grey / 12.92, ((grey + .055) / 1.055) ** 2.4)
    return Mesh(X[used], np.c_[T, T[:, 2]], np.zeros((len(T), 4, 2)), {n: W_[used, i] for n, i in at.items() if W_[used, i].max() > 1e-3}, {}, dict(rough=rough, color=[float(x) for x in lin]), {"flesh": np.full((8, 8), 255, np.uint8)}, divide=0)


def told_again(old, faces, m):
    """The parts of a mesh's triangles, for the same surface in other triangles, `m`."""
    def seen(P, T):
        n = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
        return P[T].mean(1), n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    (A, NA), (B_, NB) = seen(*old), seen(m.P, S.triangles(m)[0])
    d, i = cKDTree(A).query(B_, 12)
    same = np.einsum("nkj,nj->nk", NA[i], NB) > .3  # a skirt's inner side lies a few millimetres from its outer one
    return faces[i[np.arange(len(i)), np.where(same.any(1), same.argmax(1), 0)]]
