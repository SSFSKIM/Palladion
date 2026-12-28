"""A generated mesh as points, triangles and normals in our space: z up, its front towards -y, 1 high, standing on 0."""
import json
import struct
from pathlib import Path

import numpy as np


KIND, WIDE = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}, {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def read(path):
    data = Path(path).read_bytes()
    size = struct.unpack("<I", data[12:16])[0]
    g, body = json.loads(data[20 : 20 + size]), data[28 + size :]

    def array(i):
        a = g["accessors"][i]
        v = g["bufferViews"][a["bufferView"]]
        out = np.frombuffer(body, KIND[a["componentType"]], a["count"] * WIDE[a["type"]], v.get("byteOffset", 0) + a.get("byteOffset", 0))
        return out.reshape(-1, WIDE[a["type"]])

    p = g["meshes"][0]["primitives"][0]
    return array(p["attributes"]["POSITION"]).astype(float), array(p["indices"]).reshape(-1, 3).astype(int), g, body


def exact(path, form, colour=(150, 125, 60), cells=120):
    """Writes the mesh of a body that a viewer knows by heart, which no maker guesses right: `form` "box 1 1 1 .05", its width, depth and height, and how round its edges are."""
    import io

    from PIL import Image
    kind, *size = form.split()
    if kind != "box":
        raise SystemExit(f"{form}: only a box so far; for any other write the .glb yourself and give it as mesh = ")
    *half, r = (float(v) for v in size)
    half = np.array(half)[[0, 2, 1]] / 2  # y is up in the file
    s = np.linspace(-1, 1, cells + 1)
    u, v = (x.ravel() for x in np.meshgrid(s, s))
    i = (np.arange(cells)[:, None] * (cells + 1) + np.arange(cells)).ravel()
    quad = np.concatenate([np.stack([i, i + 1, i + cells + 2], 1), np.stack([i, i + cells + 2, i + cells + 1], 1)])
    P, F, uv = [], [], []
    for k, (a, b, c) in enumerate(((0, 1, 2), (0, 1, 2), (1, 2, 0), (1, 2, 0), (2, 0, 1), (2, 0, 1))):  # over a and b, out along c
        q, way = np.zeros((len(u), 3)), 1 - 2 * (k % 2)
        q[:, a], q[:, b], q[:, c] = u * way * half[a], v * half[b], way * half[c]
        inner = np.clip(q, r - half, half - r)
        P.append(inner + r * (q - inner) / np.linalg.norm(q - inner, axis=1, keepdims=True))
        F.append(quad + k * len(u)), uv.append(np.stack([(k % 3 + .03 + .94 * (u + 1) / 2) / 3, (k // 3 + .03 + .94 * (1 - v) / 2) / 2], 1))
    turn = np.sqrt(.5) * np.array([[1, 0, 1], [0, np.sqrt(2), 0], [-1, 0, 1]])  # a corner to the front, as anybody photographs it
    P = [p @ turn.T for p in P]
    P, F, uv, png = np.concatenate(P).astype("<f4"), np.concatenate(F).astype("<u4"), np.concatenate(uv).astype("<f4"), io.BytesIO()
    Image.new("RGB", (64, 64), tuple(colour)).save(png, "PNG")
    parts = [P.tobytes(), F.tobytes(), uv.tobytes(), png.getvalue()]
    parts = [p + b"\0" * (-len(p) % 4) for p in parts]
    at = np.cumsum([0] + [len(p) for p in parts])
    g = dict(asset=dict(version="2.0"), buffers=[dict(byteLength=int(at[-1]))], bufferViews=[dict(buffer=0, byteOffset=int(o), byteLength=len(p)) for o, p in zip(at, parts)],
             accessors=[dict(bufferView=0, componentType=5126, count=len(P), type="VEC3", min=P.min(0).tolist(), max=P.max(0).tolist()), dict(bufferView=1, componentType=5125, count=F.size, type="SCALAR"),
                        dict(bufferView=2, componentType=5126, count=len(uv), type="VEC2")],
             images=[dict(bufferView=3, mimeType="image/png")], textures=[dict(source=0)], materials=[dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0)))],
             meshes=[dict(primitives=[dict(attributes=dict(POSITION=0, TEXCOORD_0=2), indices=1, material=0)])], nodes=[dict(mesh=0)], scenes=[dict(nodes=[0])], scene=0)
    head = json.dumps(g).encode()
    head += b" " * (-len(head) % 4)
    body = b"".join(parts)
    Path(path).write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(head) + len(body)) + struct.pack("<I4s", len(head), b"JSON") + head + struct.pack("<I4s", len(body), b"BIN\0") + body)


def normals_of(P, F):
    n = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    n = np.stack([np.bincount(F.ravel(), np.repeat(n[:, c], 3), len(P)) for c in range(3)], 1)
    long = np.linalg.norm(n, axis=1, keepdims=True)
    return np.where(long > 1e-20, n / np.maximum(long, 1e-20), (0, 0, 1.0))  # a point of no triangle, or of flat ones


def beside(F, many):
    """A matrix that takes the mean over each point's neighbours."""
    from scipy.sparse import coo_matrix, diags
    e = np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]])
    e = np.unique(np.sort(e, 1), axis=0)
    m = coo_matrix((np.ones(2 * len(e)), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (many,) * 2).tocsr()
    return diags(1 / np.asarray(m.sum(1)).ravel().clip(1)) @ m


def smoothed(P, F, times, out=.53):
    """Taubin's smoothing: the small relief goes, the size stays. `out` nearer .5 goes on to larger relief, and many times need it: what
    stays is stretched a little each time; 0 is plain smoothing, and draws a form in."""
    m = beside(F, len(P))
    for _ in range(times):
        P = P + .5 * (m @ P - P)
        P = P - out * (m @ P - P)
    return P


def calmed(P, F, much=2.5, small=.012, rounds=50):
    """A form without the small bumps that stand alone on a smooth skin: a mesh maker builds a photograph's specks as studs. Where all is rough round about it stays rough,
    and what stands out by more than `small` of its size is a stalk or a claw. `much`: how far above what is common a bump may rise; 0: every dent goes, for a polished stone.
    `rounds` of plain smoothing take away what is up to a dozen points wide."""
    m = beside(F, len(P))

    def spread(x, times):
        for _ in range(times):
            x = .5 * (x + m @ x)
        return x
    S = spread(P, rounds)
    n, small = normals_of(S, F), small * np.ptp(P, axis=0).max()
    d = ((P - S) * n).sum(1)  # only outwards: a point that slides along the skin tears its picture
    # Compared with what is round about, without its stalks and claws: smoothing draws every round form in a little, and that is no bump.
    even = lambda x, w: spread(x * w, 400) / spread(w, 400)  # noqa: E731
    plain = lambda d: np.clip(1.5 - 2 * np.abs(d) / small, .001, 1)  # noqa: E731
    d = d - even(d, plain(d - np.median(d)))
    stays = np.clip(np.abs(d) / small - 1, 0, 1)
    usual = even(np.sqrt(np.abs(d)), plain(d)) ** 2
    return P - n * (d * (1 - np.maximum(stays, np.minimum(1, much * usual / np.maximum(np.abs(d), 1e-12)))))[:, None]


def swept(P, F, most=.02, wide=.25):
    """The body of what is smooth and shines (an egg, a kohlrabi, a pebble) in one even sweep, without the shallow hollows that a mesh maker invents on it, from its shine and from nothing.
    `wide`: how broad a hollow may be, a share of its size; what stands off that sweep by more than `most` of its size, a stalk, a flap, a cut, is a form and stays."""
    from scipy.sparse import diags, identity
    from scipy.sparse.linalg import splu
    m, size = beside(F, len(P)), np.ptp(P, axis=0).max()
    e = np.linalg.norm(P[F[:, 0]] - P[F[:, 1]], axis=1)
    stiff = (wide * size / np.median(e[e > 0]) / 2) ** 4 / np.pi ** 2
    bend, w, Q = (lambda a: a.T @ a)(identity(len(P), format="csc") - m), np.ones(len(P)), P
    for _ in range(4):  # what stands off it doesn't bend it
        Q = splu((diags(w) + stiff * bend).tocsc()).solve(w[:, None] * P)
        off = np.linalg.norm(P - Q, axis=1) / size
        w = 1 / (1 + (off / (most / 4)) ** 2) ** 2 + 1e-4
    stays = off > most
    for _ in range(3):
        stays = (m @ stays.astype(float) > 0) | stays
    stays = stays.astype(float)
    for _ in range(12):  # and the seam is soft
        stays = .5 * (stays + m @ stays)
    stays = np.maximum(stays, np.clip(off / most * 2 - 1, 0, 1))
    return Q + (P - Q) * stays[:, None]


def opening(points, normals, at, out, broad):
    """The ball that a maker modelled between lids: how far from `at` the skin falls before the lids rise again, a median over 48 ways, and how deep it lies there under the ball's front (nan where most
    ways show no lid); then the front itself, and how far the skin lies behind it half of `broad` away. All along `out`."""
    from scipy.spatial import cKDTree
    side = np.cross((0, 0, 1.0), out)
    side /= np.linalg.norm(side)
    up, q = np.cross(out, side), points - at
    near = (np.linalg.norm(q, axis=1) < 1.3 * broad) & (normals @ out > -.2)
    flat, high = np.stack([q[near] @ side, q[near] @ up], 1), q[near] @ out
    far, turn = np.arange(0, .85, .05) * broad, np.arange(48) * np.pi / 24
    where = far[None, :, None] * np.stack([np.cos(turn), np.sin(turn)], 1)[:, None]
    d, k = cKDTree(flat).query(where, k=6)
    z = (high[k] / (d + .01 * broad)).sum(-1) / (1 / (d + .01 * broad)).sum(-1)
    front, falls = float(np.median(z[:, :3])), []
    for line in z:
        low = next((i for i in range(3, len(far) - 1) if line[i] < front - .04 * broad and line[i + 1] > line[i] - .005 * broad), None)  # the first place behind the front from which it rises, or stays
        falls.append((far[low], front - line[low]) if low else (np.nan, np.nan))
    falls = np.array(falls)
    lids = np.nanmedian(falls, 0) if np.isfinite(falls[:, 0]).mean() > .5 else (np.nan, np.nan)
    return *map(float, lids), front, front - float(np.median(z[:, np.searchsorted(far, .5 * broad)]))


def seated(points, normals, eyes):
    """Room for a thing's eyes, balls that take the places of its maker's own: as wide and as far forward as those, so that the lids which he modelled stay in front of them. `eyes`: for each `at`,
    `out` and `broad`. The form's points anew, and for each eye the ball's middle, its radius and how much of it the iris takes, as wide as the opening. One thing's eyes are alike. Where no lids can
    be told, a lump stands for the eye's whole ball, .28 of which stays before the skin; and where the skin is flat, for the eye is only painted on it, the ball lies in a hole
    a third of `broad` round its middle."""
    balls, eyes = [], [(np.array(e["at"]), np.array(e["out"]), e["broad"]) for e in eyes]
    if not eyes:
        return points, balls
    wide, deep, front, falls = np.array([opening(points, normals, *e) for e in eyes]).T
    broad = np.array([e[2] for e in eyes])
    lids, flat = bool((wide <= .5 * broad).all() and wide.max() < 1.5 * wide.min()), bool((falls < .2 * broad).all())
    r = np.clip((wide ** 2 + deep ** 2) / (2 * deep), 1.1 * wide, 1.7 * wide).mean() if lids else .45 * broad.mean() if flat else None
    wide = wide.mean() if lids else .33 * broad.mean()
    for k, (at, out, b) in enumerate(eyes):
        if r is None:
            near = np.clip(1.6 - np.linalg.norm(points - at, axis=1) / (.5 * b), 0, 1)
            points = points - near[:, None] * out * .75 * .56 * b
            balls.append((at - .62 * .56 * b * out, .56 * b, .9))
            continue
        middle, far = at + (front[k] + (0 if lids else .08 * b) - r) * out, points - at
        off, beside = points - middle, np.linalg.norm(far - (far @ out)[:, None] * out, axis=1) / wide
        d = np.linalg.norm(off, axis=1)
        under = (d > .5 * r) & (off @ out > 0) & ((beside < 1.1) & (d < (1.06 + .3 * np.clip(1.1 - beside, 0, 1)) * r) if lids else (beside < 1) & (d < 1.5 * r))  # a glint or a pupil modelled on it goes too
        points = np.where(under[:, None], middle + off * (.9 * r / np.maximum(d, 1e-9))[:, None], points)
        balls.append((middle, float(r), float(wide / r)))
    return points, balls


def openness(P, F, views=96, size=1024):
    """How much of the sky each triangle sees, 0 to 1: from how many of the sides that it faces it is drawn."""
    from onto import shown
    k = np.arange(views) + .5
    z, a = 1 - 2 * k / views, np.pi * (1 + 5 ** .5) * k
    ways = np.stack([np.sqrt(1 - z * z) * np.cos(a), np.sqrt(1 - z * z) * np.sin(a), z], 1)
    middle = (P[F].max((0, 1)) + P[F].min((0, 1))) / 2
    large = 2.02 * np.linalg.norm(P[F].reshape(-1, 3) - middle, axis=1).max()
    n = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-20)
    seen, faced = np.zeros(len(F)), np.zeros(len(F))
    for w in ways:
        right = np.cross(w, (0, 0, 1.0) if abs(w[2]) < .9 else (1.0, 0, 0))
        right /= np.linalg.norm(right)
        q = P - middle
        xy, far = np.stack([q @ right, q @ np.cross(right, w)], 1) / large * size + size / 2, -(q @ w)
        who = shown(xy, far - far.min() + 1, F, size)[0]
        there, facing = np.zeros(len(F), bool), n @ w > .15
        there[np.unique(who[who >= 0])] = True
        seen += there & facing
        faced += facing
    return seen / np.maximum(faced, 1)


def sealed(P, F, uv, mouth=.05, hidden=.4):
    """A form without its trenches, bubbles and inner shells, closed over: skin that sees little of the sky and lies behind a mouth narrower than `mouth` of its size. A mesh maker cuts
    them round a photograph's specks. Not for a face, whose nostrils are such mouths. The corners, triangles and places in the picture anew; a lid has the colour of its rim."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    _, first, back = np.unique(np.round(P / np.ptp(P, axis=0).max() * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    pos, size = P[first], np.ptp(P[np.unique(F)], axis=0).max()
    keep = (lambda w: (w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 2] != w[:, 0]))(back[F])
    F = F[keep]
    W, dark = back[F], openness(P, F) < hidden

    def pieces(on):
        """The triangles' pieces, joined by the edges between two that are both `on`; and the edges with their two triangles."""
        e, f = np.sort(np.concatenate([W[:, [0, 1]], W[:, [1, 2]], W[:, [2, 0]]]), 1), np.tile(np.arange(len(W)), 3)
        order = np.lexsort(e.T[::-1])
        e, f = e[order], f[order]
        same = np.flatnonzero((e[1:] == e[:-1]).all(1))
        pair = np.stack([f[same], f[same + 1]], 1)
        k = pair[on[pair].all(1)]
        return connected_components(coo_matrix((np.ones(len(k)), k.T), (len(W),) * 2), directed=False)[1], pair, e[same]
    area = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)
    near = np.zeros(len(pos), bool)
    near[W[dark]] = True
    dark = near[W].any(1)  # one ring more, so that the mouth lies on the smooth skin
    which, pair, edge = pieces(dark)
    rim = dark[pair[:, 0]] != dark[pair[:, 1]]
    whose, at = np.where(dark[pair[rim, 0]], which[pair[rim, 0]], which[pair[rim, 1]]), pos[edge[rim]].mean(1)
    low = np.full((which.max() + 1, 3), np.inf)
    high = -low
    np.minimum.at(low, whose, at), np.maximum.at(high, whose, at)
    wide = np.where(np.isfinite(low[:, 0]), np.where(np.isfinite(low), high - low, 0).max(1), 0)
    stay = ~(dark & (wide[which] < mouth * size))
    F, W, area = F[stay], W[stay], area[stay]
    which = pieces(np.ones(len(W), bool))[0]
    stay = np.bincount(which, area)[which] > .01 * area.sum()
    F, W = F[stay], W[stay]
    # Every rim is closed by a fan.
    e = np.concatenate([np.stack([W[:, i], W[:, (i + 1) % 3], F[:, i]], 1) for i in range(3)])
    there = set(map(tuple, e[:, :2]))
    after = {}  # against the way of the triangles; two holes may meet in a point
    for a, b, q in e:
        if (b, a) not in there:
            after.setdefault(int(b), []).append((int(a), int(q)))
    P_, uv_, F_, n = [P], [uv], [F], len(P)
    while after:
        start = p = next(iter(after))
        loop, place = [], None
        while p in after:
            p_, q = after[p].pop()
            if not after[p]:
                del after[p]
            loop.append(p)
            place = uv[q] if place is None else place
            p = p_
            if p == start:
                break
        if p == start and len(loop) > 2:
            k = len(loop)
            P_.append(np.concatenate([pos[loop], pos[loop].mean(0, keepdims=True)])), uv_.append(np.repeat(place[None], k + 1, 0))
            i = np.arange(k)
            F_.append(n + np.stack([i, (i + 1) % k, np.full(k, k)], 1))
            n += k + 1
    return np.concatenate(P_), np.concatenate(F_), np.concatenate(uv_)


def rests(P, most=35.0):
    """The turn that lets a thing lie as it would come to rest from where it stands: its middle sinks as low as it can by rolling. None beyond `most` degrees."""
    from scipy.spatial import ConvexHull
    hull = P[ConvexHull(P).vertices]
    middle, down, step = (hull.min(0) + hull.max(0)) / 2, np.array([0, 0, -1.0]), .05
    best = (np.inf, down)
    for _ in range(1500):
        far = hull @ down - middle @ down
        k = far.argmax()
        best = min(best, (far[k], down), key=lambda b: b[0])
        arm = hull[k] - middle
        down = down - step * (arm - arm @ down * down)
        down /= np.linalg.norm(down)
        step *= .996
    down = best[1]
    axis, c = np.cross(down, (0, 0, -1.0)), -down[2]
    if c > 1 - 1e-9 or np.degrees(np.arccos(np.clip(c, -1, 1))) > most:
        return np.eye(3)
    x = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + x + x @ x / (1 + c)


def thing(path, smooth=0):
    P, F, _, _ = read(path)
    P = np.stack([P[:, 0], -P[:, 2], P[:, 1]], 1)
    P = (P - [(P[:, 0].max() + P[:, 0].min()) / 2, (P[:, 1].max() + P[:, 1].min()) / 2, P[:, 2].min()]) / np.ptp(P[:, 2])
    _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    P, F = P[first], back.reshape(-1)[F]
    F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])]
    if smooth:
        P = smoothed(P, F, smooth)
    return P, F, normals_of(P, F)


def one_piece(P, F, small=.03, off=.012):
    """The triangles without crumbs: pieces of under `small` of the skin that hang in the air, further than `off` of the thing's height from its largest piece."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import cKDTree
    _, back = np.unique(np.round(P / np.ptp(P, axis=0).max() * 1e5).astype(np.int64), axis=0, return_inverse=True)
    W = back.reshape(-1)[F]
    e = np.concatenate([W[:, [0, 1]], W[:, [1, 2]]])
    piece = connected_components(coo_matrix((np.ones(len(e)), e.T), (W.max() + 1,) * 2), directed=False)[1][W[:, 0]]
    area = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)
    much = np.bincount(piece, area)
    main = cKDTree(P[np.unique(F[piece == much.argmax()])])
    keep = np.ones(len(F), bool)
    for k in np.flatnonzero((much > 0) & (much < small * much.sum())):
        if main.query(P[np.unique(F[piece == k])])[0].min() > off * np.ptp(P, axis=0).max():
            keep &= piece != k
    return F[keep]


def eyes_of(P, F, much, luma=None, most=.075):
    """Where a thing's eyes lie, told by how far each corner is an eye's (0 to 1): for each its middle on the skin, the way out and how broad it is. `luma`: how bright each corner
    is; where the part that the words gave is broader than any eye, its dark middle is taken."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    _, first, back = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    one, W, high = P[first], back[F], np.ptp(P[np.unique(F)], axis=0).max()
    each = lambda x: np.bincount(back, x) / np.bincount(back)  # noqa: E731
    w, n = each(much), normals_of(one, W[(W[:, 0] != W[:, 1]) & (W[:, 1] != W[:, 2]) & (W[:, 2] != W[:, 0])])
    area = np.linalg.norm(np.cross(one[W[:, 1]] - one[W[:, 0]], one[W[:, 2]] - one[W[:, 0]]), axis=1) / 2
    own, out = np.bincount(W.ravel(), np.repeat(area / 3, 3), len(one)), []
    e = np.concatenate([W[:, [0, 1]], W[:, [1, 2]], W[:, [2, 0]]])

    def pieces(on):
        k = e[on[e].all(1)]
        which = connected_components(coo_matrix((np.ones(len(k)), k.T), (len(one),) * 2), directed=False)[1]
        skin = np.bincount(which[on], own[on], which.max() + 1)
        return [np.flatnonzero(on & (which == i)) for i in np.argsort(-skin)[:4] if skin[i] > .25 * skin.max() and (on & (which == i)).sum() > 4]
    joined = coo_matrix((np.ones(2 * len(e)), (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (len(one),) * 2).tocsr()

    def whole(at):
        """All of the ball that a piece of it lies on, as far as the form goes on as a ball: a map by words often ends at a painted glint."""
        first = at
        for _ in range(8):
            q, w_ = one[at], own[at]
            a = np.zeros((3 * len(at), 4))
            a[np.arange(3 * len(at)), np.tile(np.arange(3), len(at))], a[:, 3] = 1, n[at].ravel()
            s = np.repeat(np.sqrt(w_), 3)
            *c, r = np.linalg.lstsq(a * s[:, None], q.ravel() * s, rcond=None)[0]
            if not 0 < r < 2 * most * high:
                return first
            d = one - np.array(c)
            far = np.linalg.norm(d, axis=1)
            fits = (np.abs(far - r) < .25 * r) & ((d * n).sum(1) > .8 * far)  # fitted: of six settings the one that found a gecko's whole eye and left a rabbit's, a marmot's and another gecko's as they were
            fits[first] = True
            of = connected_components(joined[fits][:, fits], directed=False)[1]
            on = np.flatnonzero(fits)
            at = on[of == np.bincount(of[np.isin(on, first)]).argmax()]
        return at if own[first].sum() < own[at].sum() < 5 * own[first].sum() else first
    for at in pieces(w > .5):
        broad = 2 * np.sqrt(own[at].sum() / np.pi)
        if broad > most * high and luma is not None:
            dark, l = np.zeros(len(one), bool), each(luma)
            dark[at[l[at] < np.quantile(l[at], .02) + .25 * np.ptp(np.quantile(l[at], [.02, .98]))]] = True
            at = max(pieces(dark), key=lambda q: own[q].sum(), default=at)
            broad = 2 * np.sqrt(own[at].sum() / np.pi)
        at = whole(at)
        broad = 2 * np.sqrt(own[at].sum() / np.pi)
        if broad < 2 * most * high and all(np.linalg.norm(np.average(one[at], 0, own[at]) - e_["at"]) > broad + .5 * e_["broad"] for e_ in out):
            way = (n[at] * own[at][:, None]).sum(0)
            out.append(dict(at=np.average(one[at], 0, own[at]).round(5).tolist(), out=(way / np.linalg.norm(way)).round(4).tolist(), broad=round(float(broad), 5)))
    return out
