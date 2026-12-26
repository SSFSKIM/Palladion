"""A person round a generated mesh: MakeHuman's face, with its lids, lips and 52 shapes, laid on the face of any mesh whose face a detector finds, and
the rest of that mesh, hair, ears, clothes, going with it. What a generator can't give (eyes that turn, lids that shut, a mouth that opens, joints)
comes from the body; what a body of numbers can't give (this very person, dressed) from the generator.

The face is found in a picture of the mesh from the front, on ours once for all; its 468 points pull ours over as a thin plate bends, then every
point goes to the nearest place of the mesh, skin alone. Nobody marks anything by hand."""
from __future__ import annotations

import functools
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix, diags, vstack
from scipy.sparse.linalg import splu
from scipy.sparse.csgraph import connected_components
from scipy.spatial import cKDTree

import body as B
import seen as S
from body import OURS
from people import Mesh, Person, hexed

OVAL = [10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127, 162, 21, 54, 103, 67, 109]
LIDS = {"R": [33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7], "L": [263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249]}
IRIS = {"R": range(468, 473), "L": range(473, 478)}
LIPS_MEET = [(95, 191), (88, 80), (178, 81), (87, 82), (14, 13), (317, 312), (402, 311), (318, 310), (324, 415)]
LIPS = [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185, 78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 415, 310, 311, 312, 13, 82, 81, 80, 191]
CHEEKS = [50, 280, 101, 330, 205, 425, 5, 195, 151, 9, 108, 337, 36, 266, 117, 346]
THEIRS = lambda P: np.stack([P[..., 0], P[..., 2], -P[..., 1]], -1) * 10  # noqa: E731  back to the body's file


@functools.lru_cache(None)
def skin_faces():
    return B.base()[2]["body"][..., 0]


@functools.lru_cache(None)
def skin_triangles():
    F = skin_faces()
    return np.concatenate([F[:, :3], F[:, [0, 2, 3]]])


@functools.lru_cache(None)
def shown_triangles():
    """Those of our skin that are seen from outside."""
    T = skin_triangles()
    return T[~_inside()[T].any(1)]


LID_ARCS = {"R": ([33, 246, 161, 160, 159, 158, 157, 173, 133], [33, 7, 163, 144, 145, 153, 154, 155, 133]),
            "L": ([263, 466, 388, 387, 386, 385, 384, 398, 362], [263, 249, 390, 373, 374, 380, 381, 382, 362])}
ARC = np.linspace(0, 1, 25)


def along(X, at=ARC):
    """Places along a line of points, by its length."""
    d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(X, axis=0), axis=1))]
    return np.stack([np.interp(at, d / d[-1], X[:, i]) for i in range(3)], 1)


@functools.lru_cache(None)
def our_rims():
    """The rim of each lid of ours as one sees it from in front: for each eye the upper and the lower arc, from the outer corner to the inner one, as
    `(corners, shares)`."""
    P, g, out = OURS(B.base()[0]), B.base()[2], {}
    T = skin_triangles()
    face = Mesh(P, skin_faces(), np.zeros((len(skin_faces()), 4, 2)), {}, {}, {})
    for s in "LR":
        c, r = B.balls(B.base()[0])[s]
        c, r = OURS(c), r * .1
        f = g[f"helper-{s.lower()}-eye"][..., 0]
        v = S.View([face, Mesh(P, f, np.zeros((len(f), 4, 2)), {}, {}, {})], c, 4 * r, size=700)
        ball = (v.tri >= 0) & (v.of[v.tri] == 1)
        ball = ball.reshape(v.size, v.size)
        ys, xs = np.nonzero(ball)
        side = 1 if s == "L" else -1
        columns = np.unique(xs)
        outer, inner = (columns.max(), columns.min()) if side > 0 else (columns.min(), columns.max())
        arcs = []
        for up in (True, False):
            line = []
            for x in np.arange(outer, inner - side, -side):
                y = ys[xs == x]
                if len(y):
                    line.append((x + .5, (y.min() - 1 if up else y.max() + 1) + .5))
            t, share, _ = v.lift(np.array(line))
            at = v.places(t, share)
            arcs.append(at)
        ends = [(arcs[0][k] + arcs[1][k]) / 2 for k in (0, -1)]
        out[s] = [nearest(P, T, along(np.concatenate([[ends[0]], a[1:-1], [ends[1]]]))) for a in arcs]
    return out


def our_landmarks():
    """Where the detector's points lie on our skin: `(corners, shares)`, found on several bodies and brought together on the plain one."""
    file = Path(S.MODELS) / "ours.npz"
    if file.exists():
        z = np.load(file)
        return z["corners"], z["shares"]
    plain, got = OURS(B.base()[0]), []
    for numbers, skin, brow in ((dict(age=25, gender=0), "young_caucasian_female", "eyebrow001"), (dict(age=30, gender=1), "young_caucasian_male", "eyebrow002"), (dict(age=45, gender=.5), "middleage_asian_female", "eyebrow004"),
                                (dict(age=12, gender=0), "young_caucasian_female", "eyebrow001"), (dict(age=30, gender=1, people={"african": 1}), "young_african_male", "eyebrow002")):
        p = Person("one", **numbers).skin(skin).eyes().wear(brow)
        m = p._body()
        eye = (p.eye_L[0] + p.eye_R[0]) / 2
        for turn in (0, -12, 12):
            v = S.View([m, *(q for k, q in p.meshes.items() if "cornea" not in k)], eye - (0, 0, .025), .30, turn=turn)
            xy = S.found(v.picture, "face")
            if xy is None:
                continue
            t, s, far = v.lift(xy[:, :2])
            # On the skin: the nearest place of it to what the pixel shows, a brow or a ball too.
            at = v.places(t, s)
            corners, shares = nearest(OURS(p.body.P), shown_triangles(), at)
            got.append((plain[corners] * shares[..., None]).sum(1))
    corners, shares = nearest(plain, shown_triangles(), np.median(got, 0))
    np.savez(file, corners=corners, shares=shares)
    return corners, shares


def nearest(P, T, Q, k=12):
    """The nearest places of a surface to points: the corners of the triangle there and their shares."""
    t, s = nearest_of(P, T, Q, k)
    return T[t], s


def nearest_of(P, T, Q, k=8):
    """The same as which triangle, and the shares of its corners."""
    mid = P[T].mean(1)
    _, near = cKDTree(mid).query(Q, k, workers=8)
    a, b, c = (P[T[near, i]] for i in range(3))
    s = _closest(Q[:, None], a, b, c)
    d = np.linalg.norm((np.stack([a, b, c], 2) * s[..., None]).sum(2) - Q[:, None], axis=2)
    j = d.argmin(1)
    r = np.arange(len(Q))
    return near[r, j], s[r, j]


def _closest(p, a, b, c):
    """The shares of the corners at the nearest place of a triangle to a point (Ericson)."""
    ab, ac, ap = b - a, c - a, p - a
    dot = lambda x, y: (x * y).sum(-1)  # noqa: E731
    d1, d2 = dot(ab, ap), dot(ac, ap)
    d3, d4 = dot(ab, p - b), dot(ac, p - b)
    d5, d6 = dot(ab, p - c), dot(ac, p - c)
    va, vb, vc = d3 * d6 - d5 * d4, d5 * d2 - d1 * d6, d1 * d4 - d3 * d2
    e = 1e-30
    n = np.maximum(va + vb + vc, e)
    out = np.stack([va / n, vb / n, vc / n], -1)
    put = lambda on, u, v, w: np.copyto(out, np.stack(np.broadcast_arrays(u, v, w), -1), where=on[..., None])  # noqa: E731
    w = (d4 - d3) / np.maximum((d4 - d3) + (d5 - d6), e)
    put((va <= 0) & (d4 - d3 >= 0) & (d5 - d6 >= 0), 0.0, 1 - w, w)
    w = d2 / np.where(np.abs(d2 - d6) < e, 1, d2 - d6)
    put((vb <= 0) & (d2 >= 0) & (d6 <= 0), 1 - w, 0.0, w)
    v = d1 / np.where(np.abs(d1 - d3) < e, 1, d1 - d3)
    put((vc <= 0) & (d1 >= 0) & (d3 <= 0), 1 - v, v, 0.0)
    put((d6 >= 0) & (d5 <= d6), 0.0, 0.0, 1.0)
    put((d3 >= 0) & (d4 <= d3), 0.0, 1.0, 0.0)
    put((d1 <= 0) & (d2 <= 0), 1.0, 0.0, 0.0)
    return out


def similar(A, Bp, w):
    """The size, turn and shift that take points A nearest to B."""
    w = w / w.sum()
    a, b = (A * w[:, None]).sum(0), (Bp * w[:, None]).sum(0)
    U, D, V = np.linalg.svd(((Bp - b) * w[:, None]).T @ (A - a))
    s = np.diag([1, 1, np.sign(np.linalg.det(U @ V))])
    R = U @ s @ V
    k = (D * np.diag(s)).sum() / ((A - a) ** 2 * w[:, None]).sum()
    return k, R, b - k * R @ a


class Face:
    """The face of a generated mesh: its landmarks in space, how sure each is, what of it is skin."""

    def __init__(self, mesh, middle=None, wide=None, log=print):
        self.mesh = m = mesh
        low, high = m.P.min(0), m.P.max(0)
        tall = high[2] - low[2]
        tries = [(middle, wide)] if middle is not None else [((0, 0, low[2] + tall * z), tall * w) for z, w in ((.5, 1.1), (.88, .34), (.84, .42), (.9, .26), (.8, .5), (.72, .6), (.6, .8))]
        best = None
        for mid, w in tries:
            for turn in (0, -10, 10):
                v = S.View([m], mid, w, turn=turn)
                if (xy := S.found(v.picture, "face")) is not None:
                    best = v.places(*v.lift(xy[:, :2])[:2])
                    break
            if best is not None:
                break
        if best is None:
            raise ValueError("no face is found from the front of this mesh")
        # Again, close, and from both sides a little: each point from where it is seen best.
        for _ in range(2):
            c, w = np.median(best[OVAL], 0), np.ptp(best[OVAL], axis=0)[[0, 2]].max()
            got = []
            for turn in (0, -14, 14):
                v = S.View([m], c, w * 1.7, turn=turn)
                xy = S.found(v.picture, "face")
                if xy is None:
                    continue
                t, s, far = v.lift(xy[:, :2])
                n = S.normals(v.P, v.T) @ v.R.T
                facing = np.clip(-(n[v.T[t]] * s[..., None]).sum(1)[:, 1], .02, 1) ** 2 / (1 + far)
                got.append((v.places(t, s), facing, xy))
            G, W = np.stack([g[0] for g in got]), np.stack([g[1] for g in got])
            best = (G * W[..., None]).sum(0) / W.sum(0)[:, None]
        self.at, self.sure = best, np.clip(W.max(0), .05, 1)
        spread = np.linalg.norm(G - best, axis=2).max(0) / w
        self.sure /= 1 + (spread / .02) ** 2
        self.wide = float(np.ptp(best[OVAL, 0]))
        self.picture = S.View([m], np.median(best[OVAL], 0), w * 1.7).picture
        log(f"the face is {self.wide * 100:.1f} cm wide, its landmarks agree to {np.median(spread) * 100:.1f} % of it from three sides")
        self.see_eyes(log)

    def see_eyes(self, log=print):
        """The generated eyes: what is open between the lids, by its colours round the place where the detector sees an eye (it knows people's eyes; a
        drawn one is taller), and the ball that what shows there lies on. Sets `.eyes`: `(middle, radius)`, and `.lids`: the two arcs of the rim."""
        import cv2

        self.eyes, self.lids = {}, {}
        apart = np.linalg.norm(self.at[LIDS["L"]].mean(0) - self.at[LIDS["R"]].mean(0))
        for s in ("L", "R", "L", "R"):  # twice: the second time both balls are of one size
            rim = self.at[LIDS[s]]
            mid, half = (rim.max(0) + rim.min(0)) / 2, np.ptp(rim[:, 0]) / 2
            both = np.mean([r for _, r in self.eyes.values()]) if len(self.eyes) == 2 else None
            v = S.View([self.mesh], mid, 4.4 * half, size=512, light=0)
            n = v.size
            y, x = np.mgrid[:n, :n]
            poly = v.pixels(rim)[:, :2]
            c0, u = poly.mean(0), half * v.k
            of = np.zeros((n, n), np.uint8)
            cv2.fillPoly(of, [cv2.convexHull(poly.astype(np.int32))], 1)
            # The white of an eye has no colour, skin has: what is white and hangs together with what the detector saw is eye too, and what lies between.
            lab = _lab(cv2.GaussianBlur(v.picture, (0, 0), 1.0).reshape(-1, 3) / 255.0).reshape(n, n, 3)
            far = np.hypot(x - c0[0], y - c0[1]) / u
            skin = np.median(lab[(far > 1.5) & (far < 1.8) & (y > c0[1])], 0)
            white = (np.hypot(lab[..., 1], lab[..., 2]) < .38 * np.hypot(*skin[1:])) & (lab[..., 0] > .8 * skin[0]) & (far < 1.7)
            white = cv2.morphologyEx(white.astype(np.uint8), cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * int(.035 * u) + 1,) * 2))
            _, parts = cv2.connectedComponents(np.maximum(white, cv2.erode(of, np.ones((3, 3), np.uint8), iterations=int(.05 * u))))
            got = (parts == parts[int(c0[1]), int(c0[0])]) & (parts > 0) | (of > 0)
            for i in range(1, parts.max() + 1):  # white on the other side of an iris that reaches the lid
                near = cv2.dilate(got.astype(np.uint8), np.ones((3, 3), np.uint8), iterations=int(.12 * u)) > 0
                got |= (parts == i) & (near & (parts == i)).any()
            share = got.sum() / max(of.sum(), 1)
            fill = np.zeros((n, n), np.uint8)
            cv2.fillPoly(fill, [cv2.convexHull(np.argwhere(got)[:, ::-1].astype(np.int32))], 1)
            fleshy = np.linalg.norm((lab - skin) / (1.6, 1, 1), axis=2) < 11
            if share > 5 or fleshy[fill > 0].mean() > .3:  # the whole cheek
                got = of > 0
            hull = cv2.convexHull(np.argwhere(got)[:, ::-1].astype(np.int32))[:, 0].astype(float)
            d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.r_[hull, hull[:1]], axis=0), axis=1))]
            ring = np.stack([np.interp(np.arange(96) / 96 * d[-1], d, np.r_[hull[:, i], hull[0, i]]) for i in (0, 1)], 1)
            for _ in range(5):
                ring = (np.roll(ring, 1, 0) + 2 * ring + np.roll(ring, -1, 0)) / 4
            # Its ball: as flat as what shows there, no flatter than two of them have room for.
            flat = ((ring - n / 2) / v.k * (1, -1))  # across and up from `mid`
            o, wide = (flat.max(0) + flat.min(0)) / 2, np.ptp(flat[:, 0]) / 2
            at = np.nonzero((cv2.erode(got.astype(np.uint8), np.ones((3, 3), np.uint8), iterations=int(.1 * u)) > 0).ravel() & (v.tri >= 0))[0]
            X = v.places(v.tri[at], v.share[at]) - mid
            best = None
            for r in np.linspace(1.07, 1.7 if share > 1.3 else 1.2, 22) * max(wide, 1.05 * np.ptp(flat[:, 1]) / 2) if both is None else [max(both, 1.04 * wide)]:
                if both is None and r > max(.49 * apart, 1.07 * wide):
                    break
                deep = X[:, 1] + np.sqrt(np.maximum(r * r - ((X[:, [0, 2]] - o) ** 2).sum(1), 0))
                off = np.median(np.abs(deep - np.median(deep)))
                if best is None or off < best[0] * .98:
                    best = off, r, np.median(deep)
            off, r, deep = best
            c = mid + (o[0], deep, o[1])
            depth = -np.sqrt(np.maximum((1.02 * r) ** 2 - ((flat - o) ** 2).sum(1), (.2 * r) ** 2))
            ring = np.stack([flat[:, 0] - o[0], depth, flat[:, 1] - o[1]], 1) + c
            slant = self.at[LIDS[s][0]] - self.at[LIDS[s][8]]
            along_u = (ring - c)[:, [0, 2]] @ slant[[0, 2]]
            i0, i1, bins = along_u.argmax(), along_u.argmin(), len(ring)
            walk = lambda i, j, step: ring[[(i + step * k) % bins for k in range(((j - i) * step) % bins + 1)]]  # noqa: E731
            one, two = walk(i0, i1, 1), walk(i0, i1, -1)
            upper, lower = (one, two) if one[:, 2].mean() > two[:, 2].mean() else (two, one)
            self.eyes[s], self.lids[s] = (c, r), (along(upper), along(lower))
            if both is not None and s == "L":
                self.eyes["R"] = self.eyes["R"][0], both  # so that the mean stays
            if both is not None:
                log(f"eye {s}: open {wide * 2000:.1f} wide and {np.ptp(flat[:, 1]) * 1000:.1f} high ({share:.2f} of what the detector saw), a ball of {r * 1000:.1f} mm, {off * 1000:.2f} off")

    def moved(self, k, R, t):
        """The face with its mesh elsewhere."""
        import copy

        f = copy.copy(self)
        f.mesh = copy.copy(self.mesh)
        go = lambda X: k * X @ R.T + t  # noqa: E731
        f.mesh.P, f.at, f.wide = go(self.mesh.P), go(self.at), k * self.wide
        f.eyes, f.lids = {s: (go(c), k * r) for s, (c, r) in self.eyes.items()}, {s: tuple(map(go, a)) for s, a in self.lids.items()}
        return f

    @functools.cached_property
    def colours(self):
        """A colour for each point of the mesh, sRGB from 0 to 1."""
        m = self.mesh
        T, uv = S.triangles(m)
        im = m.pictures[m.look["picture"]]
        out, k = np.zeros((len(m.P), 3)), np.zeros(len(m.P))
        c = S.looked_up(im, uv) / 255
        for i in range(3):
            for x in range(3):
                out[:, x] += np.bincount(T[:, i], c[:, i, x], len(m.P))
            k += np.bincount(T[:, i], minlength=len(m.P))
        return out / np.maximum(k, 1)[:, None]

    @functools.cached_property
    def skin(self):
        """How much of skin each point of the mesh is, by its colour beside that of the cheeks, the nose and the brow."""
        c = _lab(self.colours)
        _, i = cKDTree(self.mesh.P).query(self.at[CHEEKS], 12)
        like = c[i.ravel()]
        mid = np.median(like, 0)
        off = np.maximum(np.median(np.abs(like - mid), 0) * 1.48, (5, 3.5, 3.5))
        d = np.sqrt((((c - mid) / off / (2.6, 2.2, 2.2)) ** 2).sum(1))
        w = np.clip(1.9 - d, 0, 1)
        T, _ = S.triangles(self.mesh)
        E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
        E = np.concatenate([E, E[:, ::-1]])
        k = np.maximum(np.bincount(E[:, 0], minlength=len(w)), 1)
        for _ in range(4):
            w = .5 * w + .5 * np.bincount(E[:, 0], w[E[:, 1]], len(w)) / k
        return w


def _lab(c):
    l = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    x = l @ np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]]).T / (.9505, 1, 1.089)
    f = np.where(x > .008856, np.cbrt(x), 7.787 * x + 16 / 116)
    return np.stack([116 * f[:, 1] - 16, 500 * (f[:, 0] - f[:, 1]), 200 * (f[:, 1] - f[:, 2])], 1)


@functools.lru_cache(None)
def _inside():
    """The points of our skin that are never seen: the mouth's bag, the sockets behind the balls, the nostrils' ends."""
    P = OURS(B.base()[0])
    g = B.base()[2]
    extra = []
    for k in ("helper-l-eye", "helper-r-eye"):
        F = g[k][..., 0]
        extra.append((P, np.concatenate([F[:, :3], F[:, [0, 2, 3]]])))
    return ~S.outside(P, skin_triangles(), extra)


@functools.lru_cache(None)
def _deep():
    """What is inside and not next to a rim or a landmark."""
    deep = _inside().copy()
    E, _ = B.edges_of(skin_faces(), len(deep))
    rims = np.zeros(len(deep), bool)
    rims[np.concatenate([our_landmarks()[0][:468].ravel(), *(c.ravel() for arcs in our_rims().values() for c, _ in arcs)])] = True
    rims[E[rims[E[:, 0]], 1]] = True
    deep &= ~rims
    alone = np.bincount(E[~deep[E[:, 0]] & ~deep[E[:, 1]], 0], minlength=len(deep)) == 0  # a point all of whose neighbours are deep is so too
    return deep | alone


@functools.lru_cache(None)
def _lips_meet():
    """The points of the upper lip that lie on one of the lower lip, in pairs, on to where the two become one, inside of the mouth too."""
    P = OURS(B.base()[0])
    c, s = our_landmarks()
    L = (P[c] * s[..., None]).sum(1)
    line = L[[78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308]]
    a, b = line[:-1], line[1:]
    q = np.unique(skin_faces())
    v = b - a
    t = np.clip(((P[q][:, None] - a) * v).sum(2) / (v * v).sum(1), 0, 1)
    q = q[np.linalg.norm(P[q][:, None] - (a + t[..., None] * v), axis=2).min(1) < .011]
    E, _ = B.edges_of(skin_faces(), len(P))
    A = coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (len(P),) * 2).tocsr()
    A = A[q][:, q]
    A4 = ((A + A @ A) + (A @ A) @ (A + A @ A)).tocoo()
    close = set(zip(A4.row, A4.col))
    N = S.normals(P, skin_triangles())
    pairs = []
    for i, js in enumerate(cKDTree(P[q]).query_ball_point(P[q], .0016)):
        js = [j for j in js if j != i and (i, j) not in close and N[q[i]] @ N[q[j]] < -.2]
        if js:
            j = min(js, key=lambda j: np.linalg.norm(P[q[i]] - P[q[j]]))
            pairs.append(sorted((q[i], q[j])))
    return np.unique(np.array(pairs), axis=0)


@functools.lru_cache(None)
def sockets():
    """What lies behind the lids: `(points of the first ring behind the rim, all points behind it)`. The ball fills the place, only the ring is kept."""
    P, inner = OURS(B.base()[0]), _inside()
    E, _ = B.edges_of(skin_faces(), len(P))
    all_ = np.zeros(len(P), bool)
    for c, r in B.balls(B.base()[0]).values():
        all_ |= inner & (np.linalg.norm(P - OURS(c), axis=1) < .19 * r)
    ring = np.zeros(len(P), bool)
    ring[E[~inner[E[:, 0]], 1]] = True
    return ring & all_, all_


@functools.lru_cache(None)
def lining():
    """The points on the inner side of our lids: near the ball, unseen, and joined to the socket by such, as the fold over a lid isn't."""
    P, out = OURS(B.base()[0]), np.zeros(len(B.base()[0]), bool)
    for c, r in B.balls(B.base()[0]).values():
        out |= np.linalg.norm(P - OURS(c), axis=1) < .1035 * r
    out[np.setdiff1d(np.arange(len(P)), skin_faces())] = False
    out[np.unique(shown_triangles())] = False
    E, _ = B.edges_of(skin_faces(), len(P))
    E = E[(out | sockets()[1])[E].all(1)]
    _, of = connected_components(coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (len(P),) * 2), directed=False)
    return out & np.isin(of, np.unique(of[sockets()[1]]))


@functools.lru_cache(None)
def over_ball():
    """How far from the middle of its eye's ball each point of a lid keeps, in the ball's size: the outside of a lid lies over its edge, and that over
    its lining, which lies on the ball."""
    P = OURS(B.base()[0])
    N = S.normals(P, skin_triangles())
    out = np.full(len(P), 1.04)
    for c, r in B.balls(B.base()[0]).values():
        v = P - OURS(c)
        d = np.linalg.norm(v, axis=1)
        near = (d < .115 * r) & (np.bincount(skin_triangles().ravel(), minlength=len(P)) > 0)
        faces = np.einsum("ni,ni->n", v, N) / np.maximum(d, 1e-9)
        out = np.where(near, 1.002 + .038 * np.clip((faces + .1) / .8, 0, 1), out)
    out[sockets()[1]] = .975  # what goes on behind the rim ends in the ball
    return out


def behind_rims(X):
    """Values of points where each of the ring behind the lids has the mean of what it hangs on."""
    ring, _ = sockets()
    E, _ = B.edges_of(skin_faces(), len(X))
    E = E[ring[E[:, 0]] & ~_inside()[E[:, 1]]]
    X = X.copy()
    n = np.bincount(E[:, 0], minlength=len(X))
    for i in range(X.shape[1]):
        X[:, i] = np.where(ring, np.bincount(E[:, 0], X[E[:, 1], i], len(X)) / np.maximum(n, 1), X[:, i])
    return X


@functools.lru_cache(None)
def _bag():
    """The inside of the mouth from three rings behind the lips on: it goes with the teeth."""
    P, inner = OURS(B.base()[0]), _inside()
    g = B.base()[2]
    E, _ = B.edges_of(skin_faces(), len(P))
    ring = np.where(inner, 99, 0)
    for r in range(1, 5):
        a = E[ring[E[:, 0]] == r - 1, 1]
        ring[a[ring[a] > r]] = r
    F = skin_faces()
    F = F[inner[F].all(1)]
    from scipy.sparse.csgraph import connected_components

    _, of = connected_components(coo_matrix((np.ones(3 * len(F)), (F[:, :3].ravel(), F[:, 1:].ravel())), (len(P),) * 2), directed=False)
    teeth = np.concatenate([np.unique(g[n][..., 0]) for n in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue")])
    q = np.unique(F)
    _, i = cKDTree(P[q]).query(P[teeth])
    return inner & (of == np.bincount(of[q[i]]).argmax()) & (ring >= 3)


def set_back(P, keys, log=print):
    """The mouth's inside moved back so far that no shape of a shut mouth brings it out through the lips or the cheeks."""
    P, g = P.copy(), B.base()[2]
    teeth = np.unique(np.concatenate([g[n][..., 0].ravel() for n in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue")]))
    bag = np.nonzero(_bag())[0]
    T, most = shown_triangles(), 0.0
    k = np.linalg.norm(np.ptp(P[teeth], axis=0)) / np.linalg.norm(np.ptp(OURS(B.base()[0])[teeth], axis=0))
    c, s = our_landmarks()
    lips = (P[c[LIPS]] * s[LIPS][..., None]).sum(1)
    low, high = lips.min(0), lips.max(0)
    whole = np.unique(np.concatenate([teeth, np.unique(g["helper-tongue"][..., 0]), bag]))
    T = T[~_inside()[T].any(1)]  # the skin that is seen, not the pouch round them
    for names in ((), ("mouthSmileLeft", "mouthSmileRight"), ("mouthFrownLeft", "mouthFrownRight"), ("mouthStretchLeft", "mouthStretchRight"), ("mouthRollLower", "mouthRollUpper"), ("mouthPressLeft", "mouthPressRight"), ("mouthShrugLower",), ("mouthSmileLeft", "mouthSmileRight", "jawOpen")):
        Q = P + sum(((.3 if n == "jawOpen" else 1) * OURS(keys[n]) for n in names), np.zeros_like(P))
        N = S.normals(Q, skin_triangles())
        X = Q[teeth]
        cc, ss = nearest(Q, T, X)
        n = (N[cc] * ss[..., None]).sum(1)
        out = np.einsum("ni,ni->n", X - (Q[cc] * ss[..., None]).sum(1), n) / np.maximum(-n[:, 1], .5)
        most = max(most, float(np.percentile(out[n[:, 1] < -.3], 99)) + .0012 * k)
    most = min(most, .006 * k)
    P[whole] += (0, most, 0)
    log(f"the teeth stand {most * 1000:.1f} mm further back than a man's")
    return P


def follow(keys, P):
    """The shapes of what lies in the mouth: the teeth, the tongue and the bag round them move as large as they are, whole; what lies between them and
    the lips hangs between both. Values in the body's file's space."""
    g, A, F = B.base()[2], B.base()[0], skin_faces()
    teeth = np.unique(g["helper-upper-teeth"][..., 0])
    size = np.linalg.norm(np.ptp(P[teeth], axis=0)) / np.linalg.norm(np.ptp(A[teeth], axis=0))
    whole = np.zeros(len(P), bool)
    whole[np.concatenate([np.unique(g[n][..., 0]) for n in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue")])] = True
    whole |= _bag()
    free = _inside() & ~_bag() & ~sockets()[1]
    names, _, _, W = B.rig_of(A)
    free &= W[:, names.index("head")] > .3
    E, _ = B.edges_of(F, len(P))
    w = 1 / np.maximum(np.linalg.norm(A[E[:, 0]] - A[E[:, 1]], axis=1), 1e-4)
    G = coo_matrix((w, (E[:, 0], E[:, 1])), (len(P),) * 2).tocsr()
    G = (diags(np.asarray(G.sum(1)).ravel() + 1e-9) - G).tocsr()
    q, at = np.nonzero(free)[0], np.nonzero(~free)[0]
    lu, side = splu(G[q][:, q].tocsc()), G[q][:, at]
    for n, D0 in B.face_shapes().items():
        if n.startswith(("mouth", "jaw", "cheek", "nose", "tongue")) and n in keys:
            D = keys[n].copy()
            D[whole] = size * D0[whole]
            off = D - size * D0
            D[q] = size * D0[q] + lu.solve(-np.asarray(side @ off[at]))
            Q = OURS(P + D)  # and stays under the skin, as far as a little push does it
            by = kept_inside(Q, size, 1) - Q
            far = np.linalg.norm(by, axis=1, keepdims=True)
            keys[n] = D + THEIRS(by * np.minimum(1, .003 * size / np.maximum(far, 1e-9)))
    return keys


@functools.lru_cache(None)
def _depths():
    """How far under the skin that is seen what lies inside starts, on the plain body."""
    P = OURS(B.base()[0])
    q = np.nonzero(_deep())[0]
    q = q[q < len(P)]
    T = shown_triangles()
    N = S.normals(P, skin_triangles())
    c, s = nearest(P, T, P[q])
    return q, -np.einsum("ni,ni->n", P[q] - (P[c] * s[..., None]).sum(1), (N[c] * s[..., None]).sum(1))


def kept_inside(P, k, rounds=3):
    """What lies inside the head kept under its skin, as deep as on the plain body or a little less."""
    q, deep = _depths()
    names, _, _, W = B.rig_of(B.base()[0])
    on = (W[q, names.index("head")] > .3) & (deep > 0)
    q, deep = q[on], deep[on]
    T = shown_triangles()
    P = P.copy()
    for _ in range(rounds):
        N = S.normals(P, skin_triangles())
        c, s = nearest(P, T, P[q])
        n = (N[c] * s[..., None]).sum(1)
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        d = -np.einsum("ni,ni->n", P[q] - (P[c] * s[..., None]).sum(1), n)
        P[q] -= n * np.maximum(np.minimum(.6 * k * deep, .004 * k) - d, 0)[:, None]
    return P


def laid_on(P, face, rounds=14, log=print):
    """Our points `P` (ours, metres) with the head laid on a face, and the size, turn and shift that first put the whole of `P` there."""
    corners, shares = our_landmarks()
    names, _, _, W = B.rig_of(B.base()[0])
    n = len(corners)
    lm = lambda X: (X[corners] * shares[..., None]).sum(1)  # noqa: E731
    sure = face.sure[:n].copy()
    sure[OVAL] *= .15
    k, R, t = similar(lm(P)[:468], face.at[:468], sure[:468])
    P = P @ R.T * k + t
    log(f"ours goes there {k:.3f} times as large")
    skin = np.unique(skin_faces())
    head = np.zeros(len(P), bool)
    head[skin] = (W[:, names.index("head")] + W[:, names.index("neck03")])[skin] > .02
    inner = head & _deep()  # the bag of the mouth, the sockets, the nostrils: they follow when the outside is done
    head &= ~inner
    at = np.nonzero(head)[0]
    to = np.full(len(P), -1)
    to[at] = np.arange(len(at))
    E, _ = B.edges_of(skin_faces(), len(P))
    E = E[head[E[:, 0]] & head[E[:, 1]]]
    w = 1 / np.maximum(np.linalg.norm(P[E[:, 0]] - P[E[:, 1]], axis=1), 1e-5)
    L = coo_matrix((w, (to[E[:, 0]], to[E[:, 1]])), (len(at),) * 2).tocsr()
    d = np.asarray(L.sum(1)).ravel()
    L = diags(1 / d) @ (diags(d) - L)
    K = (L.T @ L).tocsr()
    on = np.nonzero(head[corners].all(1) & (np.arange(n) < 468))[0]
    A = coo_matrix((shares[on].ravel(), (np.repeat(np.arange(len(on)), 3), to[corners[on]].ravel())), (len(on), len(at))).tocsr()
    theirs, sure = face.at[:n].copy(), sure
    for a, b in LIPS_MEET:  # a mouth that is shut there is shut here: both lips to one line
        if np.linalg.norm(theirs[a] - theirs[b]) < .035 * face.wide:
            theirs[[a, b]] = (theirs[a] + theirs[b]) / 2
            sure[[a, b]] = 1.0 if a in (95, 324) else 2.5
    goal, wl = theirs[on], sure[on]
    wl = np.where(np.isin(on, LIDS["L"] + LIDS["R"]), 0, wl)  # the lids go by their rims
    for s, arcs in face.lids.items():  # and where these are others than the detector took them for, what it saw next to them was set by the wrong ones
        rim, seen_ = np.concatenate(arcs), face.at[LIDS[s]]
        if np.ptp(rim[:, 2]) > 1.15 * np.ptp(seen_[:, 2]):
            mid, half = (rim.max(0) + rim.min(0)) / 2, np.ptp(rim, axis=0) / 2
            away = np.linalg.norm((goal - mid)[:, [0, 2]] / half[[0, 2]], axis=1)
            wl *= np.clip((away - 1.25) / .5, 0, 1)
    rows, more = [A], []
    for s, arcs in our_rims().items():
        for (cr, sh), theirs in zip(arcs, LID_ARCS[s]):
            rows.append(coo_matrix((sh.ravel(), (np.repeat(np.arange(len(cr)), 3), to[cr].ravel())), (len(cr), len(at))).tocsr())
            more.append(along(face.at[theirs]) if s not in face.lids else face.lids[s][0 if theirs is LID_ARCS[s][0] else 1])
    zip_ = _lips_meet()
    zip_ = zip_[(to[zip_] >= 0).all(1)]  # lips that touch go on touching, out to the corners
    rows.append(coo_matrix((np.r_[np.ones(len(zip_)), -np.ones(len(zip_))], (np.r_[np.arange(len(zip_)), np.arange(len(zip_))], np.r_[to[zip_[:, 0]], to[zip_[:, 1]]])), (len(zip_), len(at))).tocsr())
    more.append(P[zip_[:, 0]] - P[zip_[:, 1]])
    A, goal, wl = vstack(rows).tocsr(), np.concatenate([goal, *more]), np.r_[wl, np.full(sum(map(len, more[:-1])), 3.0), np.full(len(zip_), 6.0)]
    # What of the mesh ours may be drawn to: what is seen from outside, dense enough.
    m = face.mesh
    T, _ = S.triangles(m)
    out = S.outside(m.P, T, size=600)
    N = S.normals(m.P, T)
    near = np.linalg.norm(m.P - face.at[1], axis=1) < 1.6 * face.wide
    Q, NQ, skinny = m.P[out & near], N[out & near], face.skin[out & near]
    tree = cKDTree(Q)
    eyes = {}
    for s in "LR":
        rim = np.concatenate(face.lids[s]) if s in face.lids else face.at[LIDS[s]]
        eyes[s] = (rim.max(0) + rim.min(0)) / 2, np.ptp(rim[:, 0]) / 2, np.ptp(rim[:, 2]) / 2
    free = np.ones(len(at), bool)
    ears = np.isin(at, np.concatenate([v for q, v in B.parts_of_face(B.base()[0]).items() if q.startswith("ears")]))
    here = P[at].copy()
    X = here.copy()
    F = to[skin_triangles()[(head[skin_triangles()]).all(1)]]
    last = None
    for r in range(rounds):
        x = r / (rounds - 1)
        stiff, pull = 10 ** (1.2 - 3.0 * x), 0 if r < 2 else .02 + .5 * x
        c, v = X.copy(), np.zeros(len(at))
        if pull:
            NX = S.normals(X, F)
            dist, i = tree.query(X, 6)
            ok = np.einsum("nkj,nj->nk", NQ[i], NX) > .35
            j = np.where(ok, dist, np.inf).argmin(1)
            i = i[np.arange(len(i)), j]
            off = ((X - Q[i]) * NQ[i]).sum(1)
            c = X - NQ[i] * off[:, None]  # to the plane of the mesh there: it may slide along
            d = dist[np.arange(len(dist)), j]
            v = free * ok.any(1) * skinny[i] * np.exp(-(d / (face.wide * (.10 - .06 * x))) ** 2) * np.where(ears, .15, 1)
            for s, (mid, half, tall) in eyes.items():  # the balls are none of the skin's
                v *= np.clip((np.linalg.norm((X - mid) / (half, 1.4 * half, .5 * half + .5 * tall), axis=1) - .95) / .35, 0, 1)
        M = stiff * K + A.T @ diags(wl) @ A + pull * diags(v) + 1e-7 * diags(np.ones(len(at)))
        rhs = np.asarray(A.T @ (wl[:, None] * (goal - A @ here))) + pull * v[:, None] * (c - here)
        X = here + splu(M.tocsc()).solve(rhs)
    P0, P = P, P.copy()
    move = X - here
    P[at] = X
    fits = np.linalg.norm(A @ X - goal, axis=1)[:-len(zip_)][wl[:-len(zip_)] > .3] / face.wide
    log(f"landmarks lie {np.median(fits) * 100:.2f} % of the face's width from theirs, skin {np.median(np.abs(off[v > .5])) / face.wide * 100:.2f} %")
    # The inside goes as a skin of soap would between its rims: nowhere further than they do.
    lips = np.array(LIPS_MEET).ravel()
    a, b = (np.concatenate([(X[corners[lips]] * shares[lips][..., None]).sum(1), (X[corners[[78, 308]]] * shares[[78, 308]][..., None]).sum(1)]) for X in (P0, P))
    grow = np.linalg.norm(b[-2] - b[-1]) / np.linalg.norm(a[-2] - a[-1])
    bag = _bag()
    P[bag] = grow * (P0[bag] - a.mean(0)) * (.86, 1, 1) + b.mean(0)
    q = np.nonzero(inner & ~bag)[0]
    E, _ = B.edges_of(skin_faces(), len(P))
    E = E[inner[E[:, 0]] & (inner | head)[E[:, 1]]]
    w = 1 / np.maximum(np.linalg.norm(P0[E[:, 0]] - P0[E[:, 1]], axis=1), 1e-5)
    G = coo_matrix((w, (E[:, 0], E[:, 1])), (len(P),) * 2).tocsr()
    G = (diags(np.asarray(G.sum(1)).ravel() + 1e-9) - G).tocsr()
    fixed = np.r_[at, np.nonzero(bag)[0]]
    P[q] = P0[q] + splu(G[q][:, q].tocsc()).solve(-np.asarray(G[q][:, fixed] @ (P[fixed] - P0[fixed])))
    P = kept_inside(P, k)
    pairs = _lips_meet()
    for _ in range(12):  # inside of the lips too
        for i, j in ((0, 1), (1, 0)):
            u, l = pairs[:, i], pairs[:, j]
            lack = (P0[u] - P0[l]) - (P[u] - P[l])
            soft, hard = ~head[u], ~head[l]
            P[u] += lack * np.where(soft & hard, .5, np.where(soft, 1.0, 0.0))[:, None]
    rest = np.setdiff1d(np.arange(len(P)), skin)
    d8, i8 = cKDTree(here).query(P[rest], 8)
    q = 1 / np.maximum(d8, 1e-4) ** 2
    P[rest] += (move[i8] * q[..., None]).sum(1) / q.sum(1)[:, None] * np.exp(-(d8[:, 0] / (.35 * face.wide)) ** 2)[:, None]
    # Teeth and tongue go whole, as the lips they lie behind.
    g = B.base()[2]
    i = np.concatenate([np.unique(g[n][..., 0]) for n in ("helper-upper-teeth", "helper-lower-teeth", "helper-tongue")])
    P[i] = grow * (P0[i] - a.mean(0)) + b.mean(0)
    i = np.unique(g["helper-tongue"][..., 0])
    P[i, 0] = b[:, 0].mean() + .84 * (P[i, 0] - b[:, 0].mean())  # with room at its sides
    log(f"the teeth are {k * grow:.2f} times as large as a man's")
    return P, (k, R, t)


@functools.lru_cache(None)
def roots():
    """The point of a lid's edge that each point of the lashes stands on, by side."""
    A, g, out = OURS(B.base()[0]), B.base()[2], {}
    edge = np.nonzero((np.bincount(skin_triangles().ravel(), minlength=len(A)) > 0) & ~_inside())[0]
    for s in "LR":
        i = np.concatenate([np.unique(f[..., 0]) for k, f in g.items() if "lash" in k])
        i = i[(A[i, 0] > 0) == (s == "L")]
        rim = np.unique(np.concatenate([c for c, _ in our_rims()[s]]))
        rim = np.intersect1d(rim, edge)
        out[s] = i, rim[cKDTree(A[rim]).query(A[i], 3)[1]]
    return out


def size_of(P):
    """How large a head of ours is beside the plain one."""
    c, s = our_landmarks()
    a, b = ((X[c[CHEEKS]] * s[CHEEKS][..., None]).sum(1) for X in (OURS(B.base()[0]), P))
    return float(np.linalg.norm(b - b.mean(0)) / np.linalg.norm(a - a.mean(0)))


def balls_in(P, face, size=1.0, log=print):
    """Each eye's ball so far behind the rim of its lids that the rim lies outside of it all round, and the skin next to it clear of it too."""
    g, J = B.base()[2], B.base_joints()
    base0 = OURS(B.base()[0])
    P, out = P.copy(), {}
    rims = {s: np.concatenate([(P[c] * w[..., None]).sum(1) for c, w in arcs]) for s, arcs in our_rims().items()}
    apart = np.linalg.norm(rims["L"].mean(0) - rims["R"].mean(0))
    E, k = B.edges_of(skin_faces(), len(P))
    for s in "LR":
        rim, (c0, r0) = rims[s], B.balls(B.base()[0])[s]
        c0, r0 = OURS(c0), r0 * .1
        half, tall = np.ptp(rim[:, 0]) / 2, np.ptp(rim[:, 2]) / 2
        r = min(max(1.06 * half, 1.15 * tall) * size, .46 * apart)
        mid = (rim.max(0) + rim.min(0)) / 2
        q = np.minimum(((rim - mid)[:, [0, 2]] ** 2).sum(1), r ** 2)
        c = np.array([mid[0], np.percentile(rim[:, 1] + np.sqrt((1.03 * r) ** 2 - q), 90), mid[2]])
        if s in face.eyes:
            c, r = face.eyes[s]
            r = r * .995
        # A ball as flat as a drawn eye is may be so large that it comes out beside the lids: then a smaller one with the same front.
        front = c - (0, r, 0)
        X = P[np.setdiff1d(np.unique(skin_faces()), np.nonzero(_inside())[0])]
        e = np.hypot((X[:, 0] - mid[0]) / half, (X[:, 2] - mid[2]) / max(tall, .6 * half))
        X = X[(e > 1.25) & (e < 3) & (X[:, 1] < front[1] + 1.6 * r)]
        for r in np.linspace(r, max(min(r, 1.04 * half), .5 * r), 14):
            c = front + (0, r, 0)
            v = X[X[:, 1] < c[1] - .05 * r] - c
            if (np.linalg.norm(v, axis=1) > 1.03 * r).mean() > .985:
                break
        for n, f in g.items():
            if n.startswith(f"helper-{s.lower()}-eye"):
                i = np.unique(f[..., 0])
                P[i] = (base0[i] - c0) * r / r0 + c
        for n, i in J.items():
            if n.startswith((f"joint-{s.lower()}-eye", f"joint-{s.lower()}-upperlid", f"joint-{s.lower()}-lowerlid")):
                P[i] = (base0[i] - c0) * r / r0 + c
        # The skin round it stays outside of the ball: pushed there, its neighbours half as far.
        near = np.zeros(len(P), bool)
        near[np.unique(skin_faces())] = True
        near &= (np.linalg.norm(P - c, axis=1) < 1.8 * r) & (P[:, 1] < c[1] - .15 * r)
        for i in range(8):
            v = P - c
            d = np.linalg.norm(v, axis=1)
            by = np.where(near & ~_inside(), np.maximum(over_ball() * r - d, 0), 0)
            if i < 6:
                by = np.maximum(by, .6 * near * np.bincount(E[:, 0], by[E[:, 1]], len(P)) / k)
            P += v / np.maximum(d, 1e-9)[:, None] * by[:, None]
        v, d = P - c, np.linalg.norm(P - c, axis=1)
        lining = near & ~_inside() & (over_ball() < 1.012)
        P[lining] = (c + v / np.maximum(d, 1e-9)[:, None] * (over_ball() * r)[:, None])[lining]
        ring, _ = sockets()
        ring = ring & (np.linalg.norm(P - c, axis=1) < 2.5 * r) & ((P[:, 0] > 0) == (c[0] > 0))
        v = behind_rims(P) - c
        P[ring] = (c + v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9) * .975 * r)[ring]
        i, on = roots()[s]  # lashes on the edge that they grow from, short ones
        P[i] = P[on].mean(1) + (base0[i] - base0[on].mean(1)) * size_of(P) * .62
        out[s] = c, r, half, tall
        log(f"eye {s}: a ball of {r * 1000:.1f} mm behind lids {half * 2000:.1f} wide and {tall * 2000:.1f} high")
    return P, out


def spread(P, T, to, w0=None, rounds=0):
    """Smooths values over a mesh."""
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    E = np.concatenate([E, E[:, ::-1]])
    A = coo_matrix((np.ones(len(E)), (E[:, 0], E[:, 1])), (len(P),) * 2).tocsr()
    A = diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
    for _ in range(rounds):
        to = .5 * to + .5 * (A @ to)
    return to
