"""The shapes: plain numpy. A shape is (points, normals, uvs, triangles); what uv means is said in look.slang."""
import numpy as np

R = 5.0            # from the giant's middle to its corners
N = 18             # capsomers along an edge of it
GATE = 9           # of these, how many the gate takes from its corner
PUFF = .15         # how far its facets bulge towards a ball


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def frame_of(d):
    """Two directions square to each of `d`."""
    d = np.atleast_2d(d)
    up = np.where(np.abs(d[:, 2:3]) < .9, [[0, 0, 1.]], [[1., 0, 0]])
    a = unit(np.cross(up, d))
    return a, np.cross(d, a)


def joined(shapes):
    first = np.cumsum([0] + [len(s[0]) for s in shapes])
    return (*(np.concatenate([s[k] for s in shapes]) for k in range(3)), np.concatenate([s[3] + f for s, f in zip(shapes, first)]))


def smooth_normals(V, F):
    n = np.zeros_like(V)
    fn = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    for k in range(3):
        np.add.at(n, F[:, k], fn)
    return unit(n)


def ring_faces(rings, sides, closed=True):
    i, j = np.meshgrid(np.arange(rings - 1), np.arange(sides if closed else sides - 1), indexing="ij")
    a, b = i * sides + j, i * sides + (j + 1) % sides
    return np.stack([a, b, b + sides, a, b + sides, a + sides], -1).reshape(-1, 3)


def stamped(shape, at, axis, size, twist=None, tint=None):
    """A shape about +z, once for each row; `tint(u, k)` makes the uvs of copy k's points."""
    V, n, U, F = shape
    a, b = frame_of(axis)
    if twist is not None:
        c, s = np.cos(twist)[:, None], np.sin(twist)[:, None]
        a, b = a * c + b * s, b * c - a * s
    M = np.stack([a, b, np.atleast_2d(axis)], -1)
    size = np.broadcast_to(np.asarray(size, float).reshape(-1, 1) if np.ndim(size) < 2 else size, (len(at), 3))
    P = np.einsum("nij,vj,nj->nvi", M, V, size) + at[:, None]
    Q = unit(np.einsum("nij,vj,nj->nvi", M, n, 1 / size))
    W = np.broadcast_to(U, (len(at), *U.shape)).copy()
    if tint is not None:
        W = tint(W, np.arange(len(at)))
    return P.reshape(-1, 3), Q.reshape(-1, 3), W.reshape(-1, 2), (F + (np.arange(len(at)) * len(V))[:, None, None]).reshape(-1, 3)


def lathe(profile, sides, v=None, phase=0.0):
    pr = np.array(profile, float)
    a = phase + np.arange(sides) * 2 * np.pi / sides
    V = np.concatenate([np.c_[r * np.cos(a), r * np.sin(a), np.full(sides, z)] for r, z in pr])
    U = np.concatenate([np.c_[np.zeros(sides), np.full(sides, t)] for t in (np.zeros(len(pr)) if v is None else v)])
    F = ring_faces(len(pr), sides)
    return V, smooth_normals(V, F), U, F


def tube(points, radius, sides=8, u=0.0, v=None):
    """A round tube along points, open or not at its ends by the radii given."""
    p = np.asarray(points, float)
    r = np.broadcast_to(radius, len(p))
    d = unit(np.gradient(p, axis=0))
    a = np.empty_like(p)
    a[0] = frame_of(d[0])[0][0]
    for i in range(1, len(p)):
        a[i] = unit(a[i - 1] - d[i] * (a[i - 1] @ d[i]))
    b = np.cross(d, a)
    t = np.arange(sides) * 2 * np.pi / sides
    out = a[:, None] * np.cos(t)[None, :, None] + b[:, None] * np.sin(t)[None, :, None]
    V = p[:, None] + out * r[:, None, None]
    n = unit(out - d[:, None] * (np.gradient(r) / np.maximum(np.linalg.norm(np.gradient(p, axis=0), axis=1), 1e-9))[:, None, None])
    U = np.stack([np.broadcast_to(np.asarray(u, float).reshape(-1, 1), (len(p), sides)),
                  np.broadcast_to(np.asarray(1.0 if v is None else v, float).reshape(-1, 1), (len(p), sides))], -1)
    return V.reshape(-1, 3), n.reshape(-1, 3), U.reshape(-1, 2), ring_faces(len(p), sides)


def ball(nu=10, nv=8, u=0.0, v=1.0):
    t = np.linspace(1e-3, np.pi - 1e-3, nv)
    V, n, U, F = lathe(np.c_[np.sin(t), -np.cos(t)], nu)
    return V, unit(V), np.broadcast_to([[u, v]], (len(V), 2)).copy(), F


# ---------------------------------------------------------------- the giant
def icosahedron(axis, spin):
    """Its twelve corners, the first along `axis`, and its twenty faces."""
    h, r = 1 / np.sqrt(5), 2 / np.sqrt(5)
    k = np.arange(5) * 2 * np.pi / 5
    c = np.concatenate([[[0, 0, 1.]], np.c_[r * np.cos(k), r * np.sin(k), np.full(5, h)],
                        np.c_[r * np.cos(k + np.pi / 5), r * np.sin(k + np.pi / 5), np.full(5, -h)], [[0, 0, -1.]]])
    f = [(0, 1 + i, 1 + (i + 1) % 5) for i in range(5)]
    for i in range(5):
        j = (i + 1) % 5
        f += [(1 + i, 6 + i, 1 + j), (1 + j, 6 + i, 6 + j)]
    f += [(11, 6 + (i + 1) % 5, 6 + i) for i in range(5)]
    axis = unit(np.asarray(axis, float))
    a, b = frame_of(axis)
    a, b = a[0], b[0]
    a, b = a * np.cos(spin) + b * np.sin(spin), b * np.cos(spin) - a * np.sin(spin)
    return R * c @ np.stack([a, b, axis]), np.array(f)


def puffed(p, lift=0.0):
    q = (1 - PUFF) * p + PUFF * .94 * R * unit(p)
    return q + lift * unit(p)


def corners(C, face):
    return C[face[0]], C[face[1]], C[face[2]]


def capsomer():
    prof = [(.50, -.10), (.515, .10), (.47, .22), (.36, .29), (.22, .27), (.13, .15), (.001, .11)]
    return lathe(prof, 6, [0, .35, .85, 1.0, .75, .25, .05])


def fibres(C, faces, count, rng):
    """Hair over all faces but the gate, bent, with a knob at its tip."""
    A = np.array([corners(C, f) for f in faces])                          # the first five hold the gate at their first corner
    which = rng.integers(0, 20, count * 2)
    b = rng.dirichlet((1, 1, 1), count * 2)
    gate = (which < 5) & (b[:, 0] > 1 - (GATE + 1.3) / N)
    which, b = which[~gate][:count], b[~gate][:count]
    p = np.einsum("nk,nki->ni", b, A[which])
    flat = unit(A.mean(1))[which]
    d = unit(.55 * unit(p) + .45 * flat + rng.normal(0, .10, p.shape))
    near = np.clip((1 - (GATE + 1.3) / N - b[:, 0]) * N / 3.2, 0, 1)      # shorter round the gate
    long = rng.uniform(.62, 1.02, len(p)) * np.where(which < 5, .35 + .65 * near, 1.0)
    # Neighbours lean alike, as a field in a current does.
    q = p * 1.1
    lean = np.c_[np.sin(q[:, 1] * 1.7 + q[:, 2]), np.sin(q[:, 2] * 1.5 - q[:, 0]), np.sin(q[:, 0] * 1.9 + q[:, 1])]
    lean = lean + rng.normal(0, .55, lean.shape) + [0, 0, -.35]
    lean -= d * (lean * d).sum(1, keepdims=True)
    return puffed(p, -.05), d, long, lean, rng.uniform(0, 1, len(p))


FINE = np.array([[0, 1.3], [.18, 1.05], [.38, .92], [.58, .80], [.78, .70], [.91, .66], [.925, 1.0], [.942, 1.6], [.965, 1.9], [.987, 1.45], [1.0, .05]]), 7
MEDIUM = np.array([[0, 1.3], [.38, .92], [.72, .74], [.915, .66], [.938, 1.55], [.965, 1.9], [.989, 1.35], [1.0, .05]]), 5
PLAIN = np.array([[0, 1.3], [.35, .95], [.72, .74], [.91, .68], [.95, 1.8], [1.0, .6]]), 3


def grow(root, d, long, lean, one, grade):
    """The shape of some fibres: a bent stem and a knob, round or nearly."""
    (s, r), sides = grade[0].T, grade[1]
    r = .0135 * r
    x = root[:, None] + d[:, None] * (long[:, None] * s)[..., None] + lean[:, None] * (.20 * long[:, None] * s ** 2)[..., None]
    along = unit(d[:, None] + lean[:, None] * (.40 * s)[None, :, None])
    a = unit(np.cross(along, lean[:, None] + 1e-3))
    e = np.cross(along, a)
    t = np.arange(sides) * 2 * np.pi / sides
    out = a[:, :, None] * np.cos(t)[None, None, :, None] + e[:, :, None] * np.sin(t)[None, None, :, None]
    V = x[:, :, None] + out * r[None, :, None, None]
    n = unit(out - along[:, :, None] * (np.gradient(r, s)[None, :] / long[:, None])[..., None, None])
    U = np.empty((*V.shape[:3], 2))
    U[..., 0], U[..., 1] = one[:, None, None], s[None, :, None]
    k = len(s) * sides
    return V.reshape(-1, 3), n.reshape(-1, 3), U.reshape(-1, 2), (ring_faces(len(s), sides) + (np.arange(len(root)) * k)[:, None, None]).reshape(-1, 3)


def nearest_view(root, eyes):
    """How near the camera comes to each fibre while it is in sight, from the places it stands at; far away for one that
    the giant always hides."""
    d, out = unit(root), np.full(len(root), 1e9)
    for eye in eyes:
        far = np.linalg.norm(eye)
        edge = np.arccos(min(4.75 / far, 1.0)) + np.arccos(4.75 / 6.1)     # past the horizon a tip still stands out
        seen = d @ (eye / far) > np.cos(edge)
        out[seen] = np.minimum(out[seen], np.linalg.norm(root - eye, axis=1)[seen])
    return out


def hair_patches(C, faces, count, rng, patches, eyes):
    """The hair in patches, each to sway by itself: the shape, and the point it stands on. The nearer the camera ever comes
    to a fibre, the rounder it is, and one that is never seen is left out."""
    all_ = fibres(C, faces, count, rng)
    near = nearest_view(all_[0], np.array(eyes))
    all_, near = [v[near < 1e8] for v in all_], near[near < 1e8]
    root = all_[0]
    seeds = unit(rng.normal(size=(patches, 3)))
    for _ in range(12):                                                    # spread evenly
        own = np.argmax(unit(root) @ seeds.T, 1)
        seeds = np.array([unit(root[own == i].mean(0)) if (own == i).any() else seeds[i] for i in range(patches)])
    own = np.argmax(unit(root) @ seeds.T, 1)
    out = []
    for i in range(patches):
        shapes = [grow(*(v[m] for v in all_), grade) for grade, m in (
            (FINE, (own == i) & (near < 4.6)), (MEDIUM, (own == i) & (near >= 4.6) & (near < 8.0)), (PLAIN, (own == i) & (near >= 8.0))) if m.any()]
        if shapes:
            out.append((joined(shapes), root[own == i].mean(0)))
    return out


def lattice_points(a, b, c, rows):
    """Rows of a hexagonal lattice on a face from its first corner: (row, place in the row) and the points."""
    ij = np.array([(i, j) for i in rows for j in range(i + 1)])
    i, j = ij[:, 0], ij[:, 1]
    return ij, a + np.outer((i - j) / N, b - a) + np.outer(j / N, c - a)


def _code(part, own, s):
    return np.stack([(part + .01 + .98 * own) / 8, s], -1)


def _sheet(a, b, c, m, lift, part, flip=False, s=0.0):
    """A triangle as a grid of m, bulged as the giant is and lifted."""
    ij = [(i, j) for i in range(m + 1) for j in range(i + 1)]
    at = {k: n for n, k in enumerate(ij)}
    i, j = np.array(ij).T
    V = puffed(a + np.outer((i - j) / m, b - a) + np.outer(j / m, c - a), lift)
    F = []
    for q in range(m):
        for w in range(q + 1):
            F.append((at[q, w], at[q + 1, w], at[q + 1, w + 1]))
            if w < q:
                F.append((at[q, w], at[q + 1, w + 1], at[q, w + 1]))
    F = np.array(F)
    if flip:
        F = F[:, ::-1]
    return V, smooth_normals(V, F), _code(np.full(len(V), part), np.full(len(V), .5), np.full(len(V), s)), F


def capsomers(at, normal, side, rng, part=0, height=1.0):
    pitch = np.linalg.norm(side)
    a, b = frame_of(normal)
    d = unit(side)
    twist = np.arctan2(b @ d, a @ d) + np.pi / 6
    own = rng.uniform(0, 1, len(at))
    size = np.array([1.13 * pitch, 1.13 * pitch, pitch * height])
    return stamped(capsomer(), at, normal, np.broadcast_to(size, (len(at), 3)), twist,
                   lambda U, k: _code(np.full(U.shape[:2], part), np.broadcast_to(own[:, None], U.shape[:2]), U[..., 1]))


def body(C, faces, rng):
    """All of the shell that stands still."""
    parts = []
    seen = set()
    for f, face in enumerate(faces):
        a, b, c = corners(C, face)
        ij, p = lattice_points(a, b, c, range(GATE if f < 5 else 0, N + 1))
        fresh = [k for k, q in enumerate(np.round(p, 3)) if tuple(q) not in seen and not seen.add(tuple(q))]
        p = p[fresh]
        flat = unit(a + b + c)
        parts.append(capsomers(puffed(p), unit(flat * .5 + .5 * unit(p)), (b - a) / N, rng))
        if f < 5:       # the face without the gate's part of it
            g = GATE / N
            b1, c1 = a + g * (b - a), a + g * (c - a)
            for q, r, s in ((b1, b, c), (b1, c, c1)):
                parts.append(_sheet(q, r, s, 10, -.03, 1))
        else:
            parts.append(_sheet(a, b, c, 10, -.03, 1))
    return joined(parts)


def lip(C, faces):
    """The rim of the opening and the walls that go down from it."""
    a = C[0]
    ring = np.array([a + GATE / N * (C[1 + i] - a) for i in range(5)])
    axis = unit(a)
    pts = []
    for i in range(5):
        for t in np.linspace(0, 1, 9)[:-1]:
            pts.append(ring[i] * (1 - t) + ring[(i + 1) % 5] * t)
    pts = np.array(pts)
    rows = [puffed(pts, -.02), puffed(pts, -.16) - .06 * unit(pts - axis * (pts @ axis)[:, None]), puffed(pts, -.35) + .10 * unit(pts - axis * (pts @ axis)[:, None])]
    for k in range(1, 7):
        x = unit(pts - axis * (pts @ axis)[:, None])
        rows.append(puffed(pts, -.35) + x * (.10 + .9 * np.sin(k / 6 * np.pi / 2)) - axis * (.5 * k))
    V = np.concatenate(rows)
    F = ring_faces(len(rows), len(pts))
    if np.einsum("ij,ij->i", np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]), axis * (V[F[:, 0]] @ axis)[:, None] - V[F[:, 0]]).mean() < 0:
        F = F[:, ::-1]
    return V, smooth_normals(V, F), _code(np.full(len(V), 4), np.full(len(V), .5), np.repeat(np.linspace(1, 0, len(rows)), len(pts))), F


def arm(e):
    """How wide half an arm of the star is, from the middle (0) to its end (1)."""
    e = np.clip(e, 0, 1)
    wide = .13 + .33 * (1 - e) ** 1.1
    return np.minimum(wide, .02 + 1.5 * (1.0 - e + .02) ** .5 * wide)


def petal(C, faces, k, rng):
    """One of the gate's five leaves with half an arm of the star along each side; the line it turns about."""
    a, b, c = corners(C, faces[k])
    g = GATE / N
    b1, c1 = a + g * (b - a), a + g * (c - a)
    flat = unit(a + b + c)
    d = .024                                                               # the sheets stay inside the walls along the seam
    edge = d / np.sin(np.pi / 3) * unit(c1 - b1)
    inner = a + 2 * d * unit(unit(b - a) + unit(c - a)), b1 + edge, c1 - edge
    parts = [_sheet(*inner, 9, -.03, 1), _sheet(*inner, 9, -.15, 3, flip=True, s=.25)]
    ij, p = lattice_points(a, b, c, range(3, GATE))
    # Off the arms of the star: how far each stands from the two sides.
    side = [unit(b - a), unit(c - a)]
    away = np.min([np.linalg.norm((p - a) - np.outer((p - a) @ s, s), axis=1) for s in side], axis=0)
    p = p[away > .11 + arm(np.max([(p - a) @ s for s in side], axis=0) / (GATE / N * np.linalg.norm(b - a)))]
    parts.append(capsomers(puffed(p), unit(flat * .5 + .5 * unit(p)), (b - a) / N, rng))
    # Inside: smaller studs, turned the other way.
    _, q = lattice_points(a, b, c, range(2, GATE))
    away = np.min([np.linalg.norm((q - a) - np.outer((q - a) @ s, s), axis=1) for s in side], axis=0)
    q = q[away > .12]
    parts.append(capsomers(puffed(q, -.14), -unit(flat * .5 + .5 * unit(q)), (b - a) / N, rng, part=3, height=.55))
    # The arms.
    e, m = np.linspace(0, .945, 40), 9                                     # they end short of the ring of capsomers that stays
    for end, other, sign in ((b1, c1, 1), (c1, b1, -1)):
        along = unit(end - a)
        into = unit((other - a) - along * ((other - a) @ along))
        wide = arm(e / .945)
        wide = np.minimum(wide, .577 * e * g * np.linalg.norm(b - a) + .004)          # the two arms of a petal meet in its middle
        tall = (.08 + .17 * (1 - e) ** .8) * np.minimum(1.0, .35 + 4 * e) * np.sqrt(np.minimum(1.0, .12 + 9 * (1 - e / .945)))
        rows = []
        for t in np.linspace(0, 1, m):
            base = a + np.outer(e * g * np.linalg.norm(b - a), along) + np.outer(wide * t + .012, into)
            rows.append(puffed(base) + unit(base) * (tall * np.sqrt(max(1 - t ** 2, 0)) * (1 - .35 * np.exp(-(t / .12) ** 2)) - .02 * t)[:, None])
        lo = a + np.outer(e * g * np.linalg.norm(b - a), along) + .012 * into
        for part, rows_, s in ((2, rows, np.linspace(0, 1, m)), (5, [puffed(lo + .05 * into, -.156), puffed(lo, -.156), rows[0] * .5 + puffed(lo, -.156) * .5, rows[0]], np.zeros(4))):
            V = np.concatenate(rows_)
            F = ring_faces(len(rows_), len(e), closed=False)
            n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
            if (n @ (flat if part == 2 else -into)).mean() < 0:
                F = F[:, ::-1]
            parts.append((V, smooth_normals(V, F), _code(np.full(len(V), part), np.tile(1 - e * .999, len(rows_)), np.repeat(s, len(e))), F))
    foot = puffed(np.array([b1, c1]), -.12)
    return joined(parts), foot[0], unit(foot[1] - foot[0])


# ---------------------------------------------------------------- what it keeps
def core(rng, radius):
    B = ball(48, 32, 0.0, 0.0)
    parts = [(B[0] * radius, B[1], B[2], B[3])]
    for thread in range(6):
        d = unit(rng.normal(size=3))
        v = unit(rng.normal(size=3))
        pts, bend = [], 0.0
        for i in range(2600):                                          # wound upon it, always turning a little
            bend = .97 * bend + .068 * rng.normal()
            v = unit(v + bend * .35 * np.cross(d, v) - d * (v @ d))
            d = unit(d + .068 * v)
            pts.append(d * radius * (1.0 + .012 * thread + .02 * np.sin(i * .18 + thread) + .02 * np.sin(i * .046 + 1)))
        parts.append(tube(np.array(pts), .0095, 3, 0.0, (1.0, .9, .8, .7, .6, .5)[thread]))
    return joined(parts)


# ---------------------------------------------------------------- ordinary viruses; each about one unit across
DOME = [(1.02, -.5), (1.02, .15), (.88, .52), (.60, .74), (.32, .73), (.13, .62), (.001, .60)], [.12, .6, .92, 1, .85, .6, .5]


def adeno(rng, fine=1):
    C, faces = icosahedron((0, 0, 1), 0.0)
    C = C / R
    pts, on = [], []
    n = 5
    seen = set()
    for f in faces:
        a, b, c = corners(C, f)
        for i in range(n + 1):
            for j in range(i + 1):
                p = a + (i - j) / n * (b - a) + j / n * (c - a)
                key = tuple(np.round(p, 4))
                if key not in seen:
                    seen.add(key)
                    pts.append(p)
                    on.append(unit(a + b + c) * .6 + unit(p) * .4)
    p, on = np.array(pts), unit(np.array(on))
    p = .88 * p + .12 * .92 * unit(p)
    corner = np.isclose(np.linalg.norm(np.array(pts), axis=1), 1.0)
    bead = lathe(DOME[0], 14, DOME[1]) if fine else lathe([(1.0, -.6), (1.02, .1), (.86, .55), (.55, .78), (.22, .72), (.001, .58)], 8, [.15, .5, .9, 1, .8, .55])
    tint = rng.uniform(-.06, .06, len(p))
    parts = [stamped(bead, p * .42, on, .052, rng.uniform(0, 6, len(p)),
                     lambda U, k: np.stack([np.broadcast_to(np.clip(np.where(corner, .5, .08) + tint, 0, 1)[:, None], U.shape[:2]), U[..., 1]], -1))]
    B = ball(20, 14, 0.0, .12)
    parts.append((B[0] * .375, *B[1:]))
    for c in C:
        d = unit(c)
        parts.append(tube(np.outer(np.linspace(.40, .60, 6), d), .011, 7 + 7 * fine, .75, .9))
        K = ball(10 + 14 * fine, 8 + 10 * fine, 1.0, 1.0)
        parts.append((K[0] * .034 + d * .615, *K[1:]))
    return joined(parts)


def corona(rng, fine=1):
    B = ball(48 + 44 * fine, 34 + 30 * fine, .06, .8)
    d = B[1]
    lump = sum(np.sin(d @ (unit(rng.normal(size=3)) * k) + rng.uniform(0, 6)) for k in (9, 11, 14, 17, 21, 27, 31)) / 5
    V = d * (.335 + .022 * lump)[:, None]
    U = np.c_[.02 + .10 * (lump + 1) / 2, np.clip(.55 + .6 * lump, .25, 1)]
    parts = [(V, smooth_normals(V, B[3]), U, B[3])]
    n = 58
    k = np.arange(n) + .5
    z = 1 - 2 * k / n
    f = k * np.pi * (3 - np.sqrt(5))
    s = np.c_[np.sqrt(1 - z * z) * np.cos(f), np.sqrt(1 - z * z) * np.sin(f), z]
    s = unit(s + rng.normal(0, .05, s.shape))
    a, b = frame_of(s)
    for i in range(n):
        lean = unit(s[i] + rng.normal(0, .10, 3))
        base, top = s[i] * .325, s[i] * .325 + lean * .115
        parts.append(tube(np.linspace(base, top, 5), np.array([.015, .011, .010, .013, .018]), 7 + 5 * fine, .55, np.linspace(.35, .9, 5)))
        t = rng.uniform(0, 6)
        K = ball(9 + 8 * fine, 7 + 6 * fine, .95, 1.0)
        for w in range(3):
            o = a[i] * np.cos(t + w * 2.094) + b[i] * np.sin(t + w * 2.094)
            parts.append((K[0] * [.024, .024, .024] + top + o * .021 + lean * .010, *K[1:]))
    return joined(parts)


def phage(rng, fine=1):
    """Its head up, its legs down; the middle of it at the origin."""
    C, faces = icosahedron((0, 0, 1), 0.0)
    C = C / R
    tall = .20                                                         # drawn out: a longer belt between the two caps
    C = C + np.where(C[:, 2:3] > 0, [[0, 0, tall]], [[0, 0, -tall]])
    parts, pts, on, seen = [], [], [], set()
    n, rows = 4, 7
    for f in faces:
        if {0, 11} & set(f):
            a, b, c = corners(C, f)
            m = unit(np.cross(b - a, c - a))
            for i in range(n + 1):
                for j in range(i + 1):
                    p = a + (i - j) / n * (b - a) + j / n * (c - a)
                    key = tuple(np.round(p, 4))
                    if key not in seen:
                        seen.add(key)
                        pts.append(p)
                        on.append(m * .6 + unit(p * [1, 1, .6]) * .4)
    for q in range(1, rows):                                           # each a ring of ten sides, set off by half a bead
        f, ring = q / rows, []
        for i in range(5):
            U, L, W = C[1 + i], C[6 + i], C[1 + (i + 1) % 5]
            ring += [U + f * (L - U), W + f * (L - W)]
        ring = np.array(ring)
        way = np.r_[0, np.cumsum(np.linalg.norm(np.roll(ring, -1, 0) - ring, axis=1))]
        for x in ((np.arange(5 * n) + .5 * (q % 2)) / (5 * n)) * way[-1]:
            k = min(np.searchsorted(way, x, "right") - 1, 9)
            p = ring[k] + (x - way[k]) / (way[k + 1] - way[k]) * (ring[(k + 1) % 10] - ring[k])
            pts.append(p)
            on.append(p * [1, 1, 0])
    p, on = np.array(pts), unit(np.array(on))
    bead = lathe(DOME[0], 16, DOME[1]) if fine else lathe([(1.0, -.7), (1.03, .1), (.86, .5), (.5, .68), (.2, .62), (.001, .5)], 8, [.15, .5, .9, 1, .8, .55])
    tint = rng.uniform(0, .10, len(p))
    parts.append(stamped(bead, p * .25 + [0, 0, .34], on, .0385, None,
                         lambda U, k: np.stack([np.broadcast_to(tint[:, None], U.shape[:2]), U[..., 1]], -1)))
    B = ball(18, 12, 0.0, .15)
    parts.append((B[0] * [.215, .215, .265] + [0, 0, .34], *B[1:]))
    top, low = .055, -.36
    parts.append(lathe([(.001, top + .03), (.05, top + .03), (.085, top + .012), (.085, top - .012), (.05, top - .03)][::-1], 20))
    parts[-1] = (parts[-1][0], parts[-1][1], np.c_[np.full(len(parts[-1][0]), .8), np.full(len(parts[-1][0]), .9)], parts[-1][3])
    prof, v = [], []
    rings = 13
    for i in range(rings):                                            # the sheath, ring by ring
        z = low + (top - .04 - low) * i / rings
        h = (top - .04 - low) / rings
        for q, r, s in ((0.0, .043, .3), (.2, .058, .85), (.5, .064, 1.0), (.8, .058, .85), (1.0, .043, .3)):
            prof.append((r, z + q * h))
            v.append(s)
    L = lathe(prof, 18 + 18 * fine, v)
    parts.append((L[0], L[1], np.c_[np.full(len(L[0]), .5), L[2][:, 1]], L[3]))
    plate = lathe([(.001, low - .045), (.09, low - .045), (.115, low - .015), (.10, low + .012), (.05, low + .02)], 6 + 6 * fine)
    parts.append((plate[0], plate[1], np.c_[np.full(len(plate[0]), .85), np.full(len(plate[0]), .95)], plate[3]))
    for i in range(6):
        t = i * np.pi / 3 + .26
        o = np.array([np.cos(t), np.sin(t), 0])
        knee = np.array([0, 0, low + .15]) + o * .30
        hip, foot = np.array([0, 0, low - .01]) + o * .095, np.array([0, 0, low - .20]) + o * .43
        s = np.linspace(0, 1, 9)[:, None]
        leg = np.concatenate([hip + (knee - hip) * s, knee + (foot - knee) * s[1:]])
        leg[7:10] = leg[7:10] * .5 + .25 * (leg[6:9] + leg[8:11])
        parts.append(tube(leg, np.r_[np.full(8, .0125), .017, np.full(8, .0115)], 7 + 5 * fine, .92, .95))
        K = ball(8 + 10 * fine, 6 + 8 * fine, 1.0, 1.0)
        parts.append((K[0] * .022 + foot, *K[1:]))
    V, m, U, F = joined(parts)
    return V + [0, 0, -.05], m, U, F
