"""What stands inside: Eiffel's tower, the stairs that wind up in it, and the bars that hold the skin."""

import numpy as np

import statue as S

FLOORS = np.linspace(0, 25.6, 9)                    # the tower's levels
UP = np.array((0., 0, 1))
AXIS = np.array((.1, .25))                           # where its middle stands


def half(z):
    """Half the tower's width at a height."""
    return np.interp(z, [0, 25.6], [2.6, 1.95])


def corner(k, z):
    sx, sy = ((-1, -1), (1, -1), (1, 1), (-1, 1))[k % 4]
    return np.array((AXIS[0] + sx * half(z), AXIS[1] + sy * half(z), z))


_CUBE = np.array([[(0, -1, -1), (0, -1, 1), (0, 1, 1), (0, 1, -1)], [(1, -1, -1), (1, 1, -1), (1, 1, 1), (1, -1, 1)],
                  [(0, -1, -1), (1, -1, -1), (1, -1, 1), (0, -1, 1)], [(0, 1, -1), (0, 1, 1), (1, 1, 1), (1, 1, -1)],
                  [(0, -1, -1), (0, 1, -1), (1, 1, -1), (1, -1, -1)], [(0, -1, 1), (1, -1, 1), (1, 1, 1), (0, 1, 1)]], float)
_NORMAL = np.array([(-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -1), (0, 0, 1)], float)


def beams(rows, face=None):
    """Straight bars, each `(from, to, width, depth)`: one mesh of them all, flat. `face`: the way their width goes."""
    a = np.array([r[0] for r in rows], float)
    b = np.array([r[1] for r in rows], float)
    w = np.array([r[2] for r in rows], float)[:, None] / 2
    h = np.array([r[3] for r in rows], float)[:, None] / 2
    e = b - a
    long = np.linalg.norm(e, axis=1, keepdims=True)
    x = e / long
    ref = np.where(np.abs(x[:, 2:3]) > .95, (0., 1, 0), (0., 0, 1))
    y = np.cross(ref, x)
    if face is not None:
        y = np.tile(np.asarray(face, float), (len(x), 1))
    y /= np.linalg.norm(y, axis=1, keepdims=True)
    z = np.cross(x, y)
    c = _CUBE.reshape(-1, 3)
    p = a[:, None] + c[None, :, 0:1] * e[:, None] + c[None, :, 1:2] * (y * w)[:, None] + c[None, :, 2:3] * (z * h)[:, None]
    m = np.repeat(_NORMAL, 4, 0)
    n = m[None, :, 0:1] * x[:, None] + m[None, :, 1:2] * y[:, None] + m[None, :, 2:3] * z[:, None]
    q = np.arange(6) * 4
    f = np.vstack([np.stack([q, q + 1, q + 2], 1), np.stack([q, q + 2, q + 3], 1)])
    f = (f[None] + 24 * np.arange(len(rows))[:, None, None]).reshape(-1, 3)
    return p.reshape(-1, 3), f, n.reshape(-1, 3)


def strap(points, w, up=None, closed=False):
    """A square bar along a line of points, its corners shared: points, triangles, normals (round)."""
    p = np.asarray(points, float)
    e = np.roll(p, -1, 0) - np.roll(p, 1, 0) if closed else np.gradient(p, axis=0)
    e /= np.maximum(np.linalg.norm(e, axis=1, keepdims=True), 1e-9)
    ref = np.tile(UP if up is None else up, (len(p), 1))
    y = np.cross(ref, e)
    bad = np.linalg.norm(y, axis=1) < .2
    y[bad] = np.cross((0., 1, 0), e[bad])
    y /= np.linalg.norm(y, axis=1, keepdims=True)
    z = np.cross(e, y)
    sides = 4
    t = np.arange(sides) * 2 * np.pi / sides
    n = np.cos(t)[None, :, None] * y[:, None] + np.sin(t)[None, :, None] * z[:, None]
    q = (p[:, None] + w / 2 * n).reshape(-1, 3)
    rows = len(p) if closed else len(p) - 1
    i, j = np.meshgrid(np.arange(rows), np.arange(sides), indexing="ij")
    i2, j2 = (i + 1) % len(p), (j + 1) % sides
    a, b, c, d = i * sides + j, i2 * sides + j, i2 * sides + j2, i * sides + j2
    f = np.vstack([np.stack([a, c, b], -1).reshape(-1, 3), np.stack([a, d, c], -1).reshape(-1, 3)])
    return q, f, n.reshape(-1, 3)


def join(parts):
    k = np.cumsum([0] + [len(p) for p, _, _ in parts])
    return np.vstack([p for p, _, _ in parts]), np.vstack([f + i for (_, f, _), i in zip(parts, k)]), np.vstack([n for _, _, n in parts])


def tower():
    rows = []
    for k in range(4):
        for z0, z1 in zip(FLOORS, FLOORS[1:]):
            a0, a1, b0, b1 = corner(k, z0), corner(k, z1), corner(k + 1, z0), corner(k + 1, z1)
            rows.append((a0, a1, .42, .42))
            rows.append((a1, b1, .24, .30))
            if k:                                      # her front is left open to look in
                rows += [(a0, b1, .12, .12), (b0, a1, .12, .12)]
        rows.append((corner(k, 0), corner(k + 1, 0), .4, .5))
    return beams(rows)


def radius(psi, z):
    """Where the robe's skin is from the middle of the body: points, for angles and heights of one shape."""
    psi, z = np.broadcast_arrays(np.asarray(psi, float), np.asarray(z, float))
    shape = psi.shape
    psi, z = psi.ravel(), z.ravel()
    a, b, cx, cy = (S.look(t, z).astype(float) for t in (S.WIDE, S.DEEP, S.ASIDE, S.BACK))
    ex, ey = a * np.sin(psi), -b * np.cos(psi)
    ts = np.linspace(1.75, .55, 72)
    p = np.stack([cx[:, None] + ts * ex[:, None], cy[:, None] + ts * ey[:, None], np.repeat(z[:, None], len(ts), 1)], -1)
    d = S.robe(p.reshape(-1, 3).astype(np.float32)).reshape(len(psi), -1).astype(float)
    k = np.argmax(d < 0, 1)
    k = np.where(k == 0, 1, k)
    i = np.arange(len(psi))
    d0, d1 = d[i, k - 1], d[i, k]
    t = ts[k - 1] + np.clip(d0 / np.maximum(d0 - d1, 1e-6), 0, 1) * (ts[k] - ts[k - 1])
    return t.reshape(shape), np.stack([cx, cy, z, ex, ey], -1).reshape(*shape, 5)


def smooth(t, axis, times, closed):
    for _ in range(times):
        if closed:
            t = .5 * t + .25 * (np.roll(t, 1, axis) + np.roll(t, -1, axis))
        else:
            m = np.moveaxis(t, axis, 0)
            e = np.concatenate([m[:1], m, m[-1:]])
            t = np.moveaxis(.5 * m + .25 * (e[:-2] + e[2:]), 0, axis)
    return t


def bars(rings, ribs, inside=.62, top=26.4):
    """The lattice that the skin hangs on: a ring at each height of `rings`, a rib at each angle of `ribs`."""
    out = []
    psi = np.linspace(-np.pi, np.pi, 121)[:-1]
    zs = np.linspace(.15, top, 100)
    P, Zg = np.meshgrid(psi, rings, indexing="ij")
    t, g = radius(P, Zg)
    t = smooth(t, 0, 1, True) - inside / np.hypot(g[..., 3], g[..., 4])
    ring = np.stack([g[..., 0] + t * g[..., 3], g[..., 1] + t * g[..., 4], g[..., 2]], -1)
    for j in range(len(rings)):
        out.append(strap(ring[:, j], .085, closed=True))
    P, Zg = np.meshgrid(ribs, zs, indexing="ij")
    t, g = radius(P, Zg)
    t = smooth(t, 1, 2, False) - inside / np.hypot(g[..., 3], g[..., 4])
    rib = np.stack([g[..., 0] + t * g[..., 3], g[..., 1] + t * g[..., 4], g[..., 2]], -1)
    for j in range(len(ribs)):
        if abs(ribs[j]) < np.radians(24):              # none before the tower
            continue
        out.append(strap(rib[j], .085, up=np.array((np.sin(ribs[j]), -np.cos(ribs[j]), 0.))))
    return join(out)


def arms():
    """From the tower to the bars, at each of its levels."""
    rows = []
    angles = np.radians(np.arange(8) * 45 + 22.5)
    for z in FLOORS[1:-1]:
        t, g = radius(angles, np.full(8, z))
        t = t - .5 / np.hypot(g[:, 3], g[:, 4])
        q = np.stack([g[:, 0] + t * g[:, 3], g[:, 1] + t * g[:, 4], g[:, 2]], -1)
        for a, e in zip(angles, q):
            way = np.array((np.sin(a), -np.cos(a)))
            k = int(np.argmax([way @ (corner(j, z)[:2] - AXIS) for j in range(4)]))
            c = corner(k, z)
            low = corner(k, z - 1.5)
            if np.linalg.norm(e - c) > .4:
                rows += [(c, e, .11, .16), (low, e, .09, .09)]
    return beams(rows)


# the stairs
TURN, RISE, TOP = 5.2, .2, 25.6                       # height of one turn, of a step, and of it all
INNER, OUTER = .16, 1.62


def stair_angle(z, which):
    return 2 * np.pi * z / TURN + np.pi * which


def ribbon(middle, r, angle, z, tall, thick):
    """A flat band that winds up at a distance `r` from an upright line."""
    c, s = np.cos(angle), np.sin(angle)
    at = lambda q, up: np.stack([middle[0] + q * c, middle[1] + q * s, z + up], -1)  # noqa: E731
    away, up = np.stack([c, s, 0 * c], -1), np.tile(UP, (len(c), 1))
    p, f, n = [], [], []
    for a, b, m in ((at(r, 0), at(r, tall), away), (at(r - thick, tall), at(r - thick, 0), -away), (at(r, tall), at(r - thick, tall), up), (at(r - thick, 0), at(r, 0), -up)):
        k, j = sum(map(len, p)), np.arange(len(c) - 1)
        q = 2 * j + k
        p.append(np.stack([a, b], 1).reshape(-1, 3))
        n.append(np.repeat(m, 2, 0))
        f += [np.stack([q, q + 2, q + 3], 1), np.stack([q, q + 3, q + 1], 1)]
    return np.vstack(p), np.vstack(f), np.vstack(n)


def stairs():
    treads, posts, rails, bands = [], [], [], []
    zs = np.arange(.2, TOP, RISE)
    wide = 2 * np.pi * RISE / TURN * .5
    for w in (0, 1):
        a = stair_angle(zs, w)
        pts = []
        for da, r in ((-wide * 1.1, INNER), (wide * 1.1, INNER), (wide * 1.1, OUTER), (-wide * 1.1, OUTER)):
            pts.append(np.stack([AXIS[0] + r * np.cos(a + da), AXIS[1] + r * np.sin(a + da), zs], -1))
        pts = np.stack(pts, 1)                         # n x 4 x 3
        top, low = pts, pts - (0, 0, .07)
        v, f, n = [], [], []
        for quad in ((top[:, 0], top[:, 1], top[:, 2], top[:, 3]), (low[:, 3], low[:, 2], low[:, 1], low[:, 0]),
                     (top[:, 3], top[:, 2], low[:, 2], low[:, 3]), (top[:, 1], top[:, 0], low[:, 0], low[:, 1]),
                     (top[:, 2], top[:, 1], low[:, 1], low[:, 2]), (top[:, 0], top[:, 3], low[:, 3], low[:, 0])):
            q = np.stack(quad, 1)
            m = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
            m /= np.linalg.norm(m, axis=1, keepdims=True)
            k = 4 * np.arange(len(q)) + sum(len(x) for x in v)
            v.append(q.reshape(-1, 3))
            n.append(np.repeat(m, 4, 0))
            f += [np.stack([k, k + 1, k + 2], 1), np.stack([k, k + 2, k + 3], 1)]
        treads.append((np.vstack(v), np.vstack(f), np.vstack(n)))
        fine = np.arange(.2, TOP, .1)
        b = stair_angle(fine, w)
        rails.append(strap(np.stack([AXIS[0] + OUTER * np.cos(b), AXIS[1] + OUTER * np.sin(b), fine + 1.0], -1), .06))
        bands.append(ribbon(AXIS, OUTER + .02, b, fine - .20, .20, .07))
        for z, t in zip(zs[::2], a[::2]):
            foot = np.array((AXIS[0] + OUTER * np.cos(t), AXIS[1] + OUTER * np.sin(t), z))
            posts.append((foot, foot + (0, 0, 1.0), .035, .035))
    treads.append(beams([((AXIS[0], AXIS[1], 0), (AXIS[0], AXIS[1], TOP + 1), .24, .24)]))
    return join(treads), join([*rails, beams(posts)]), join(bands)
