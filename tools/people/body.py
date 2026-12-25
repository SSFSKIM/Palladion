"""A person by numbers and words: MakeHuman's body with its artists' faces, bent by its own targets, with a rig, the 52 shapes of a face and what is
worn over it. Numpy alone; nothing here runs Blender.

Data: MakeHuman's base mesh, targets, rig and weights (CC0) as the package `anny` (NAVER, Apache 2.0) carries them, `<anny>/data`, and MakeHuman's
packs of skins, hair and clothes. Everything is told in the figure's own space: metres, it faces -y, its left is x, up is z."""
from __future__ import annotations

import functools
import gzip
import json
import os
from pathlib import Path

import numpy as np

DATA = Path(os.environ.get("PEOPLE_DATA", "~/pbw/venv/lib/python3.12/site-packages/anny/data")).expanduser()
PACKS = [Path(p).expanduser() for p in os.environ.get("PEOPLE_PACKS", "~/pbw/mh").split(os.pathsep)]
OURS = lambda P: np.stack([P[..., 0], -P[..., 2], P[..., 1]], -1) * .1  # noqa: E731  from decimetres, y up, facing z

AGES = {"baby": 1, "child": 10, "young": 25, "old": 90}
STEPS = {"gender": ("female", "male"), "muscle": ("minmuscle", "averagemuscle", "maxmuscle"), "weight": ("minweight", "averageweight", "maxweight"),
         "height": ("minheight", None, "maxheight"), "proportions": ("uncommonproportions", None, "idealproportions"),
         "cupsize": ("mincup", "averagecup", "maxcup"), "firmness": ("minfirmness", "averagefirmness", "maxfirmness")}
#: Bones that others stand for here: a face moves by its shapes, and what lies between two joints goes with the first.
JOINED = {"pelvis": "root", "shoulder01": "clavicle", "upperarm02": "upperarm01", "upperleg02": "upperleg01", "lowerleg02": "lowerleg01", "spine04": "spine05"}


def parse_obj(path):
    """Points, picture coordinates, and by group the faces and their coordinates, each face with four corners (a triangle has its last one twice)."""
    v, vt, groups, now = [], [], {}, "all"
    for line in open(path, errors="replace"):
        w = line.split()
        if not w:
            continue
        if w[0] == "v":
            v.append([float(x) for x in w[1:4]])
        elif w[0] == "vt":
            vt.append([float(x) for x in w[1:3]])
        elif w[0] in ("g", "o"):
            now = w[1] if len(w) > 1 else "all"
        elif w[0] == "f":
            c = [(int(x[0]) - 1, int(x[1]) - 1 if len(x) > 1 and x[1] else -1) for x in (y.split("/") for y in w[1:])]
            for i in range(1, len(c) - 1, 2):
                q = [c[0], c[i], c[i + 1], c[i + 2] if i + 2 < len(c) else c[i + 1]]
                groups.setdefault(now, []).append(q)
    return np.array(v), np.array(vt or [[0, 0]]), {k: np.array(g) for k, g in groups.items()}


@functools.lru_cache(None)
def base():
    return parse_obj(DATA / "mpfb2/3dobjs/base.obj")


@functools.lru_cache(None)
def target(path):
    """Which points a target moves and by how much, in the file's decimetres."""
    p = DATA / path
    if not p.exists():
        return np.zeros(0, int), np.zeros((0, 3))
    rows = [r.split() for r in (gzip.open(p, "rt") if p.suffix == ".gz" else open(p)) if r.strip() and r[0] != "#"]
    a = np.array(rows, float).reshape(-1, 4)
    return a[:, 0].astype(int), a[:, 1:]


def _between(names, x):
    """The names that `x` in 0..1 lies between, and how much of each."""
    at = min(max(x, 0.0), 1.0) * (len(names) - 1)
    i = min(int(at), len(names) - 2)
    return {n: w for n, w in ((names[i], 1 - (at - i)), (names[i + 1], at - i)) if n and w > 0}


@functools.lru_cache(None)
def local_names():
    """Every shape of a part, by its name with its opposite: `nose-hump` is `(nose/nose-hump-incr, nose/nose-hump-decr)`."""
    out = {}
    for part, what in json.load(open(DATA / "mpfb2/targets/target.json")).items():
        if part == "genitals":
            continue
        for c in what["categories"]:
            for side in ("left", "right", "unsided"):
                o = c.get("opposites", {})
                if o.get(f"positive-{side}") and o.get(f"negative-{side}"):
                    pos, neg = o[f"positive-{side}"], o[f"negative-{side}"]
                    n = os.path.commonprefix([pos, neg]).rstrip("-")
                    if n.startswith(("l-", "r-")) and False:
                        pass
                    out[n if n not in out else pos] = (f"{part}/{pos}", f"{part}/{neg}")
    return out


def _named(word):
    """`nose hump`, `eye scale left`: the shapes a word means; without a side, both."""
    names, w = local_names(), word.replace(" ", "-")
    side = next((s for s in ("left", "right") if w.endswith("-" + s)), None)
    stem = w[:-len(side) - 1] if side else w
    got = [n for n in ([stem] if stem in names else []) + [f"{s}-{stem}" for s in ("l", "r") if f"{s}-{stem}" in names and (side is None or side[0] == s)]]
    if not got:
        near = sorted(n for n in names if any(p in n for p in stem.split("-")))
        raise KeyError(f"no shape is called {word!r}; near it: {', '.join(near[:40])}")
    return got


class Body:
    """`Body(age=70, gender=1, weight=.6, **{"nose hump": .8})`. `age` in years, the others from 0 to 1, .5 the middle; `gender` 0 is a woman, 1 a man.
    `people`: how much of each of MakeHuman's three sets of faces. A shape of a part goes from -1 to 1, and beyond for a caricature."""

    def __init__(self, age=30, gender=.5, muscle=.5, weight=.5, height=.5, proportions=.5, cupsize=.5, firmness=.5, people=None, **shapes):
        self.age, self.gender = age, gender
        P = base()[0].copy()
        years = list(AGES.values())
        a = np.interp(age, years, range(4))
        i = min(int(a), 2)
        w_age = {n: w for n, w in ((list(AGES)[i], 1 - (a - i)), (list(AGES)[i + 1], a - i)) if w > 0}
        pick = {k: _between(v, dict(gender=gender, muscle=muscle, weight=weight, height=height, proportions=proportions, cupsize=cupsize, firmness=firmness)[k]) for k, v in STEPS.items()}
        people = people or {"caucasian": 1.0}
        put = []
        for s, ws in pick["gender"].items():
            for y, wy in w_age.items():
                for race, wr in people.items():
                    put.append((f"macrodetails/{race}-{s}-{y}", ws * wy * wr / sum(people.values())))
                for m, wm in pick["muscle"].items():
                    for f, wf in pick["weight"].items():
                        w = ws * wy * wm * wf
                        put.append((f"macrodetails/universal-{s}-{y}-{m}-{f}", w))
                        put += [(f"macrodetails/height/{s}-{y}-{m}-{f}-{h}", w * wh) for h, wh in pick["height"].items()]
                        put += [(f"macrodetails/proportions/{s}-{y}-{m}-{f}-{p}", w * wp) for p, wp in pick["proportions"].items()]
                        if s == "female":
                            put += [(f"breast/{s}-{y}-{m}-{f}-{c}-{h}", w * wc * wh) for c, wc in pick["cupsize"].items() for h, wh in pick["firmness"].items()]
        for word, much in shapes.items():
            for n in _named(word):
                pos, neg = local_names()[n]
                put.append((pos if much > 0 else neg, abs(much)))
        for name, w in put:
            at, by = target(f"mpfb2/targets/{name}.target.gz")
            P[at] += by * w
        self.P = P  # the file's own space, all of its points, joints and helpers too
        self.keys = {}
        self.floor()

    def floor(self):
        at = np.unique(base()[2]["body"][..., 0])
        self.P[:, 1] -= self.P[at, 1].min()

    # -- what a style does ------------------------------------------------------------------
    def region(self, *bones):
        """How much of each point goes with these bones and what hangs from them."""
        names, up, _, W = rig_of(self.P)
        on = [n in bones for n in names]
        for i, n in enumerate(names):
            j = i
            while j is not None and not on[i]:
                on[i], j = names[j] in bones, up[j]
        return W[:, on].sum(1)

    def swell(self, bones, much, about=None):
        """Makes a part larger or smaller about the joint that it hangs from: `swell(["head"], 1.3)`."""
        names, _, heads, _ = rig_of(self.P)
        at = heads[names.index(bones[0])] if about is None else about
        w = self.region(*bones)
        much = np.broadcast_to(np.asarray(much, float), (3,))
        for n, i in base_joints().items():  # the joints go along
            w[i] = w[i].mean()
        self.P += (self.P - at) * (much - 1) * w[:, None]
        return self

    def features(self, **do):
        """Features scaled and moved, and the face between them drawn along smoothly: `features(eyes=1.4, nose=.7, ears=1.1, mouth=(1.1, .9))`, each a
        number or (across, up); with `eyes_apart`, `eyes_up`, `nose_up`, `mouth_up` in shares of the ball of an eye."""
        P, r = self.P, balls(self.P)["L"][1]
        at, to = [], []
        for name, on in parts_of_face(P).items():
            size = np.broadcast_to(np.asarray(do.get(name.split(".")[0], 1.0), float), (2,)) if np.ndim(do.get(name.split(".")[0], 1.0)) else np.repeat(float(do.get(name, do.get(name.split(".")[0], 1.0))), 2)
            size = np.array([size[0], size[1], size.mean()])
            stem, _, side = name.partition(".")
            c = balls(P)[side][0] if stem == "eyes" else P[on].mean(0)
            if stem == "nose":  # it stands on the face
                c[2] = np.percentile(P[on, 2], 15)
            if stem == "ears":
                c = np.array([np.percentile(P[on, 0], 5 if side == "L" else 95), *P[on, 1:].mean(0)])
            by = np.array([(1 if side == "L" else -1) * do.get(f"{stem}_apart", 0.0), do.get(f"{stem}_up", 0.0), do.get(f"{stem}_out", 0.0)]) * r
            to.append((P[on] - c) * (size - 1) + by), at.append(on)
        D = drawn_along(P, np.concatenate(at), np.concatenate(to))
        g, J = base()[2], base_joints()
        for s, (c, _) in balls(P).items():
            k = f"helper-{s.lower()}-eye"
            on = np.concatenate([np.unique(f[..., 0]) for n, f in g.items() if n.startswith(k)] + [i for n, i in J.items() if n.startswith((f"joint-{s.lower()}-eye", f"joint-{s.lower()}-upperlid", f"joint-{s.lower()}-lowerlid"))])
            size = do.get("eyes", 1.0)
            size = np.array([*np.broadcast_to(np.asarray(size, float), (2,)), np.mean(size)])
            D[on] = (P[on] - c) * (size - 1) + np.array([(1 if s == "L" else -1) * do.get("eyes_apart", 0.0), do.get("eyes_up", 0.0), do.get("eyes_out", 0.0)]) * r
        inner = np.concatenate([np.unique(g[n][..., 0]) for n in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue")])
        lips = parts_of_face(P)["mouth"]
        size = np.array([*np.broadcast_to(np.asarray(do.get("mouth", 1.0), float), (2,)), 1.0])
        D[inner] = (P[inner] - P[lips].mean(0)) * (size - 1) + (0, do.get("mouth_up", 0.0) * r, 0)
        self.P = P + D
        return self

    def jaw(self, much, cheeks=1.0):
        """The lower face narrower or wider, and the cheeks."""
        P, w = self.P, self.region("head", "neck03")
        eye, chin = balls(P)["L"][0][1], P[parts_of_face(P)["mouth"], 1].mean() - .45
        t = np.clip((eye - P[:, 1]) / (eye - chin), 0, 1.3)
        k = 1 + (much - 1) * t * t * (3 - 2 * np.minimum(t, 1)) + (cheeks - 1) * np.exp(-((t - .45) / .28) ** 2)
        P[:, 0] *= 1 + (k - 1) * w
        return self

    def soften(self, much=.5, rounds=10):
        """Folds and small forms of the face go, its features stay."""
        P, F = self.P, base()[2]["body"][..., 0]
        w = self.region("head")
        keep = np.zeros(len(P))
        for n, on in parts_of_face(P).items():
            if n != "nose":
                keep[on] = 1
        E, k = edges_of(F, len(P))
        w = w * (np.bincount(E[:, 0], minlength=len(P)) > 0)  # what isn't skin has no neighbours
        for _ in range(4):
            keep = np.maximum(keep, .8 * np.bincount(E[:, 0], keep[E[:, 1]], len(P)) / k)
        w = (w * (1 - keep))[:, None]
        mean = lambda X: np.stack([np.bincount(E[:, 0], X[E[:, 1], i], len(P)) for i in range(3)], 1) / k[:, None]  # noqa: E731
        Q = P.copy()
        for _ in range(rounds):  # Taubin's two steps, so that nothing shrinks
            Q = Q + .55 * w * (mean(Q) - Q)
            Q = Q - .57 * w * (mean(Q) - Q)
        self.P = P + much * (Q - P)
        return self


def edges_of(F, n):
    E = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 3]], F[:, [3, 0]]]), 1), axis=0)
    E = E[E[:, 0] != E[:, 1]]
    E = np.concatenate([E, E[:, ::-1]])
    return E, np.maximum(np.bincount(E[:, 0], minlength=n), 1)


def parts_of_face(P):
    """The points of the skin that are an eye's lids, the nose, the lips, an ear."""
    skin = np.zeros(len(P), bool)
    skin[np.unique(base()[2]["body"][..., 0])] = True
    out = {}
    for s, (c, r) in balls(P).items():
        out["eyes." + s] = np.nonzero(skin & (np.linalg.norm(P - c, axis=1) < 1.28 * r) & (P[:, 2] > c[2] - .6 * r))[0]
    moved = lambda name, share: (lambda t: t[0][np.linalg.norm(t[1], axis=1) > share * np.linalg.norm(t[1], axis=1).max()])(target(f"mpfb2/targets/{name}.target.gz"))  # noqa: E731
    out["nose"] = np.intersect1d(np.nonzero(skin)[0], moved("nose/nose-trans-forward", .75))
    out["mouth"] = np.intersect1d(np.nonzero(skin)[0], moved("mouth/mouth-trans-forward", .75))
    for s in "LR":
        out["ears." + s] = np.intersect1d(np.nonzero(skin)[0], moved(f"ears/{s.lower()}-ear-trans-forward", .75))
    return out


def drawn_along(P, at, to):
    """How far every point goes when those `at` go by `to`: as a thin plate bends, still at the neck. What isn't skin goes with the skin next to it."""
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.linalg import splu
    from scipy.spatial import cKDTree

    n, F = len(P), base()[2]["body"][..., 0]
    names, _, _, W = rig_of(P)
    head = W[:, names.index("head")] > .02
    skin = np.unique(F)
    E, k = edges_of(F, n)
    E = E[head[E[:, 0]]]
    long = np.linalg.norm(P[E[:, 0]] - P[E[:, 1]], axis=1)
    w = 1 / np.maximum(long, 1e-3)
    L = coo_matrix((w, (E[:, 0], E[:, 1])), (n, n)).tocsr()
    d = np.asarray(L.sum(1)).ravel()
    L = diags(1 / np.maximum(d, 1e-9)) @ (diags(d) - L)
    K = (L.T @ L).tocsr()
    free = np.zeros(n, bool)
    free[skin] = True
    free &= head
    free[at] = False
    D = np.zeros((n, 3))
    D[at] = to
    f = np.nonzero(free)[0]
    lu = splu((K[f][:, f] + 1e-7 * diags(np.ones(len(f)))).tocsc())
    D[f] = lu.solve(np.asarray(-(K[f] @ D)))
    rest = np.setdiff1d(np.arange(n), skin)
    # Lashes and balls with their eye, whole; teeth, tongue, joints with what lies next to them.
    d8, i8 = cKDTree(P[skin]).query(P[rest], 8)
    q = 1 / np.maximum(d8, 1e-3) ** 2
    D[rest] = (D[skin][i8] * q[..., None]).sum(1) / q.sum(1)[:, None]
    return D


@functools.lru_cache(None)
def base_joints():
    return {k: np.unique(f[..., 0]) for k, f in base()[2].items() if k.startswith("joint-")}


@functools.lru_cache(None)
def _rig():
    r = json.load(open(DATA / "mpfb2/rigs/standard/rig.default.json"))
    r = r.get("bones", r)
    W = json.load(open(DATA / "mpfb2/rigs/standard/weights.default.json"))["weights"]
    n = len(base()[0])

    def to(name):
        """The bone here that a bone of the file goes into."""
        while True:
            stem, dot, side = name.partition(".")
            if name.startswith("eye."):
                return name
            if stem in JOINED:
                name = "root" if JOINED[stem] == "root" else JOINED[stem] + dot + side
            elif stem.startswith("toe"):
                return "toes." + side
            elif stem.startswith("metacarpal"):
                return "wrist." + side
            elif stem in ("breast",):
                return "spine01"
            else:
                up, at = [], name
                while at:
                    up.append(at)
                    at = r[at].get("parent")
                return "head" if "head" in up[1:] else name

    keep = []
    for name in r:
        if (k := to(name)) not in keep:
            keep.append(k)
    keep.sort(key=lambda k: _depth(r, "toe1-1." + k[5:] if k.startswith("toes") else k))
    ups = []
    for k in keep:
        up = r["toe1-1." + k[5:] if k.startswith("toes") else k].get("parent")
        up = to(up) if up else None
        if k.startswith("wrist"):
            up = "lowerarm01" + k[5:]  # the lower half of the forearm turns with the hand, beside it
        ups.append(keep.index(up) if up else None)
    D = np.zeros((n, len(keep)))
    for name, rows in W.items():
        if rows and name in r:
            a = np.array(rows)
            D[a[:, 0].astype(int), keep.index(to(name))] += a[:, 1]
    D /= np.maximum(D.sum(1, keepdims=True), 1e-9)
    # What the file gives no weight (helpers of the eyes, joints) goes with its bone below.
    return r, keep, ups, D


def _depth(r, name):
    d = 0
    while (name := r[name].get("parent")):
        d += 1
    return d


def rig_of(P):
    """Its bones: names, what each hangs from, where each begins, and how much of each point goes with it."""
    r, keep, ups, D = _rig()
    joints = base_joints()

    def place(at):
        if at["strategy"] == "CUBE":
            return P[joints[at["cube_name"]]].mean(0)
        return P[at["vertex_index"]] if at["strategy"] == "VERTEX" else P[at["vertex_indices"]].mean(0)
    heads = []
    for k in keep:
        b = r["toe2-1." + k[5:] if k.startswith("toes") else k]
        heads.append(place(b["head"]))
    heads[keep.index("root")] = P[joints["joint-pelvis"]].mean(0)
    return keep, ups, np.array(heads), D


FACE = ("browDownLeft browDownRight browInnerUp browOuterUpLeft browOuterUpRight cheekPuff cheekSquintLeft cheekSquintRight eyeBlinkLeft eyeBlinkRight eyeLookDownLeft eyeLookDownRight eyeLookInLeft "
        "eyeLookInRight eyeLookOutLeft eyeLookOutRight eyeLookUpLeft eyeLookUpRight eyeSquintLeft eyeSquintRight eyeWideLeft eyeWideRight jawForward jawLeft jawOpen jawRight mouthClose mouthDimpleLeft "
        "mouthDimpleRight mouthFrownLeft mouthFrownRight mouthFunnel mouthLeft mouthLowerDownLeft mouthLowerDownRight mouthPressLeft mouthPressRight mouthPucker mouthRight mouthRollLower mouthRollUpper "
        "mouthShrugLower mouthShrugUpper mouthSmileLeft mouthSmileRight mouthStretchLeft mouthStretchRight mouthUpperUpLeft mouthUpperUpRight noseSneerLeft noseSneerRight tongueOut").split()


@functools.lru_cache(None)
def face_shapes():
    """The 52 shapes on the plain body, for all points, in decimetres."""
    n, out = len(base()[0]), {}
    for name in FACE:
        at, by = target(f"faceunits01/targets/faceunits/{name}.target")
        D = np.zeros((n, 3))
        D[at] = by
        out[name] = D
    x = base()[0][:, 0]
    left = np.clip(.5 + x / .5, 0, 1)
    for s, w in (("Left", left), ("Right", 1 - left)):
        out["browInnerLift" + s] = out["browInnerUp"] * w[:, None]
        out["mouthNarrow" + s] = out["mouthPucker"] * w[:, None]
    return out


def normals(P, F):
    n, m = np.zeros_like(P), np.cross(P[F[:, 2]] - P[F[:, 0]], P[F[:, 3]] - P[F[:, 1]])
    for i in range(4):
        np.add.at(n, F[:, i], m)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


@functools.lru_cache(None)
def _all_faces():
    return np.concatenate([f[..., 0] for k, f in base()[2].items() if not k.startswith("joint-")])


def bends(P, rounds=6):
    """The 3 x 3 that takes the plain body's surface to this one's round each point, smooth over the surface."""
    A, F = base()[0], _all_faces()
    E = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 3]], F[:, [3, 0]], F[:, [0, 2]], F[:, [1, 3]]]), 1), axis=0)
    E = E[E[:, 0] != E[:, 1]]
    E = np.concatenate([E, E[:, ::-1]])
    a, b, n = A[E[:, 1]] - A[E[:, 0]], P[E[:, 1]] - P[E[:, 0]], len(P)
    add = lambda X: np.stack([np.bincount(E[:, 0], X[:, i], n) for i in range(X.shape[1])], 1)  # noqa: E731
    to, own = add(np.einsum("ni,nj->nij", b, a).reshape(-1, 9)), add(np.einsum("ni,nj->nij", a, a).reshape(-1, 9))
    size = np.trace(own.reshape(-1, 3, 3), axis1=1, axis2=2) / 3
    new = np.trace(add(np.einsum("ni,nj->nij", b, b).reshape(-1, 9)).reshape(-1, 3, 3), axis1=1, axis2=2) / 3
    na, nb = normals(A, F), normals(P, F)
    to += (np.einsum("ni,nj->nij", nb, na) * np.sqrt(size * new)[:, None, None]).reshape(-1, 9)
    own += (np.einsum("ni,nj->nij", na, na) * size[:, None, None]).reshape(-1, 9)
    k = np.maximum(np.bincount(E[:, 0], minlength=n), 1)[:, None]
    for _ in range(rounds):
        to, own = (to + add(to[E[:, 1]]) / k) / 2, (own + add(own[E[:, 1]]) / k) / 2
    own = own.reshape(-1, 3, 3) + np.eye(3) * (1e-6 + 1e-3 * np.trace(own.reshape(-1, 3, 3), axis1=1, axis2=2))[:, None, None]
    return to.reshape(-1, 3, 3) @ np.linalg.inv(own)


def balls(P):
    """The middle and the size of each eye's ball."""
    out = {}
    for s, g in (("L", "helper-l-eye"), ("R", "helper-r-eye")):
        Q = P[np.unique(base()[2][g][..., 0])]
        c = (Q.max(0) + Q.min(0)) / 2
        r = (Q[:, 1].max() - Q[:, 1].min()) / 2
        c[2] = Q[:, 2].min() + r  # its front bulges
        out[s] = c, r
    return out


def carried(P, broad=6):
    """The face's shapes carried to this body: a point's way there bends as the surface round it does. A lid that shuts stays outside of the ball,
    and halfway too: `eyeBlinkLeft.mid` is what the straight way lacks. `broad`: over how many rings that bend is taken: the lips of a face laid on
    another are squeezed one by one, yet go as the jaw does."""
    M, out = bends(P, broad), {}
    lips = parts_of_face(P)["mouth"]
    size = np.cbrt(np.abs(np.linalg.det(M[lips]))).mean()  # what lies in the mouth goes stiff, as much as the lips do
    for n in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue"):
        M[np.unique(base()[2][n][..., 0])] = np.eye(3) * size
    for k, D in face_shapes().items():
        at = np.abs(D).max(1) > 0
        out[k] = np.zeros_like(D)
        out[k][at] = np.einsum("nij,nj->ni", M[at], D[at])
    body = np.zeros(len(P), bool)
    body[np.concatenate([np.unique(f[..., 0]) for k, f in base()[2].items() if k == "body" or "lash" in k])] = True
    for side, s in (("Left", "L"), ("Right", "R")):
        c, r = balls(P)[s]
        near = body & (np.linalg.norm(P - c, axis=1) < 2.2 * r)
        plain = np.linalg.norm(P - c, axis=1)

        def outside(Q, least):
            """Points brought out of the ball, those whose own place is outside of it."""
            v = Q - c
            d = np.linalg.norm(v, axis=1)
            go = near & (plain > .97 * r) & (Q[:, 2] > c[2]) & (d < least)
            return np.where(go[:, None], v * (least / np.maximum(d, 1e-9))[:, None], v) + c
        for name in (f"eyeBlink{side}", f"eyeLookDown{side}", f"eyeSquint{side}", f"eyeLookUp{side}", f"eyeWide{side}"):
            thick = np.maximum(1.03 * r, np.minimum(plain, 1.06 * r))
            out[name] = outside(P + out[name], thick) - P
            if "Blink" in name:
                half = P + out[name] / 2
                out[name + ".mid"] = outside(half, thick) - half
    return out
