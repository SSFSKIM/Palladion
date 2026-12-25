"""The scenes of the glow study: what rests, and the glowing body at a time. Metres, Z up."""
import numpy as np
from skimage.measure import marching_cubes


# ---- shapes
class Build:
    """Gathers meshes with smooth normals and one material each."""

    def __init__(self):
        self.v, self.n, self.t, self.m, self.count = [], [], [], [], 0

    def add(self, v, n, t, albedo, rough=1.0, metal=0.0):
        self.v.append(np.asarray(v, np.float32)), self.n.append(np.asarray(n, np.float32))
        self.t.append(np.asarray(t, np.uint32) + self.count)
        self.m.append(np.tile(np.float32([*albedo, rough, metal]), (len(t), 1)))
        self.count += len(v)

    def quad(self, a, b, c, d, albedo, **k):
        a, b, c, d = map(np.float64, (a, b, c, d))
        n = np.cross(b - a, d - a)
        self.add([a, b, c, d], [n / np.linalg.norm(n)] * 4, [[0, 1, 2], [0, 2, 3]], albedo, **k)

    def box(self, low, high, albedo, turn=0.0, about=None, **k):
        low, high = np.float64(low), np.float64(high)
        x = [low, high]
        about = (low + high) / 2 if about is None else np.float64(about)
        c, s = np.cos(turn), np.sin(turn)
        r = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
        for axis in range(3):
            for side in range(2):
                u, v = (axis + 1) % 3, (axis + 2) % 3
                p = []
                for i, j in ((0, 0), (1, 0), (1, 1), (0, 1)) if side else ((0, 0), (0, 1), (1, 1), (1, 0)):
                    q = np.zeros(3)
                    q[axis], q[u], q[v] = x[side][axis], x[i][u], x[j][v]
                    p.append((q - about) @ r.T + about)
                self.quad(*p, albedo, **k)

    def grid(self, p, albedo, closed=(False, False), **k):
        """A surface from points (rows, columns, 3), smooth."""
        v, n, t = grid(p, closed)
        self.add(v, n, t, albedo, **k)

    def arrays(self):
        return tuple(np.concatenate(x) for x in (self.v, self.n, self.t, self.m))


def grid(p, closed=(False, False)):
    a, b = p.shape[:2]
    i, j = np.meshgrid(np.arange(a if closed[0] else a - 1), np.arange(b if closed[1] else b - 1), indexing="ij")
    at = lambda i, j: ((i % a) * b + j % b).ravel()
    q = np.stack([at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)], 1)
    t = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]], 1).reshape(-1, 3)
    v = p.reshape(-1, 3)
    return v, normals(v, t), t


def normals(v, t):
    f = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
    n = np.zeros_like(v, dtype=np.float64)
    for k in range(3):
        np.add.at(n, t[:, k], f)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def field(f, low, high, step):
    """The surface f = 0 of a function that is below 0 inside; normals outwards."""
    axes = [np.arange(l, h + step, step) for l, h in zip(low, high)]
    g = np.stack(np.meshgrid(*axes, indexing="ij"), -1)
    d = f(g)
    v, t, _, _ = marching_cubes(d, 0.0, spacing=(step,) * 3)
    v = v + np.float64(low)
    n = normals(v, t)
    # outwards: where the function grows
    e = step * .5
    if np.mean(np.sum((f(v + n * e)[:, None] - f(v - n * e)[:, None]) * 1.0, 1)) < 0:
        t, n = t[:, ::-1], -n
    return v, n, t


def noise(p, seed=0):
    """Smooth noise of 3 or 4 coordinates, about -1 to 1."""
    p = np.asarray(p, np.float64)
    i = np.floor(p).astype(np.int64)
    f = p - i
    f = f * f * f * (f * (f * 6 - 15) + 10)
    out = 0.0
    d = p.shape[-1]
    for c in range(1 << d):
        w, h = 1.0, np.full(p.shape[:-1], seed * 7919 + 13, np.int64)
        for a in range(d):
            b = c >> a & 1
            w = w * (f[..., a] if b else 1 - f[..., a])
            h = (h ^ (i[..., a] + b) * (73856093, 19349663, 83492791, 49979687)[a]) * 1103515245 + 12345 & 0x7fffffff
        h = (h ^ h >> 13) * 1274126177 & 0x7fffffff
        out = out + w * ((h >> 7 & 0xffff) / 32767.5 - 1)
    return out


def capsule(p, a, b, ra, rb=None):
    a, b, rb = np.float64(a), np.float64(b), ra if rb is None else rb
    h = np.clip(((p - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
    return np.linalg.norm(p - a - h[..., None] * (b - a), axis=-1) - (ra + (rb - ra) * h)


def ellipsoid(p, c, r):
    q = (p - np.float64(c)) / np.float64(r)
    k = np.linalg.norm(q, axis=-1)
    return (k - 1) * np.min(r)


def blend(*d, k=.03):
    o = d[0]
    for x in d[1:]:
        h = np.clip(.5 + .5 * (x - o) / k, 0, 1)
        o = x * (1 - h) + o * h - k * h * (1 - h)
    return o


_kept = {}


def man():
    if "man" not in _kept:
        def f(p):
            return blend(ellipsoid(p, (0, 0, 1.68), (.085, .1, .125)), capsule(p, (0, 0, 1.45), (0, 0, 1.58), .055), capsule(p, (0, -.13, 1.36), (0, .13, 1.36), .085), capsule(p, (0, 0, 1.0), (0, 0, 1.32), .14, .15),
                         capsule(p, (0, -.21, 1.38), (.04, -.27, 1.08), .05, .04), capsule(p, (.04, -.27, 1.08), (.14, -.24, .84), .04, .032), capsule(p, (0, .21, 1.38), (-.02, .29, 1.08), .05, .04), capsule(p, (-.02, .29, 1.08), (.1, .3, .84), .04, .032),
                         capsule(p, (0, -.09, .95), (.02, -.12, .5), .085, .06), capsule(p, (.02, -.12, .5), (0, -.13, .07), .058, .042), capsule(p, (0, .09, .95), (.0, .13, .5), .085, .06), capsule(p, (.0, .13, .5), (-.05, .15, .07), .058, .042),
                         capsule(p, (0, -.13, .05), (.16, -.15, .04), .045, .035), capsule(p, (-.05, .15, .05), (.11, .19, .04), .045, .035), k=.05)
        _kept["man"] = field(f, (-.25, -.42, -.02), (.3, .42, 1.85), .012)
    return _kept["man"]


def stand(b, mesh, at, turn, albedo, size=1.0, **k):
    v, n, t = mesh
    c, s = np.cos(turn), np.sin(turn)
    r = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
    b.add(v @ r.T * size + np.float64(at), n @ r.T, t, albedo, **k)


def corners(v, t):
    return np.asarray(v, np.float32)[t].reshape(-1, 9)


def camera(at, to, wide, W, H):
    at, to = np.float64(at), np.float64(to)
    a = (to - at) / np.linalg.norm(to - at)
    r = np.cross(a, [0, 0, 1])
    r /= np.linalg.norm(r)
    u = np.cross(r, a)
    k = np.tan(np.radians(wide) / 2)
    return np.float32([*at, *(r * k), *(u * k * H / W), *a])


HOT = np.array([1.0, .42, .11])  # molten bronze or iron, linear


# ---- (a) the hollow
class Hollow:
    name, times, dt, exposure, wide = "hollow", [.6, 1.3, 2.0, 2.8, 3.6, 4.4, 5.2], 1 / 24, 1.0, 36

    @staticmethod
    def core(z): return .52 * np.sqrt(np.maximum(1 - np.clip(z / 1.36, 0, 1) ** 2.6, 0)) + .06 * np.exp(-z / .15)

    @staticmethod
    def shell(z): return .60 * np.sqrt(np.maximum(1 - np.clip(z / 1.48, 0, 1) ** 2.6, 0)) + .09 * np.exp(-z / .15) + .012

    def rest(self):
        b = Build()
        clay, sand = (.42, .33, .26), (.5, .43, .35)
        a = np.linspace(0, np.pi, 160)
        z = np.concatenate([np.linspace(0, 1.2, 90), 1.2 + .28 * np.sin(np.linspace(0, np.pi / 2, 50))[1:]])
        zi, zo = z * 1.36 / 1.48, z
        ring = lambda r, z: np.stack([r[:, None] * np.cos(a), r[:, None] * np.sin(a), np.repeat(z[:, None], len(a), 1)], -1)
        rough = lambda p, k: p * (1 + k * noise(p * 14, 3)[..., None] * np.array([1, 1, 0]))
        b.grid(rough(ring(self.core(zi), zi), .006), clay)
        b.grid(rough(ring(self.shell(zo), zo), .004), sand)
        out = .86 * np.sqrt(np.maximum(1 - (z / 1.72) ** 4, 0))
        zt = z * 1.72 / 1.48
        out = .86 * np.sqrt(np.maximum(1 - (zt / 1.72) ** 5, 0))
        b.grid(ring(out, zt), (.45, .4, .34))
        # the cut's faces
        flat = lambda x0, x1, z0, z1: np.stack([np.stack([x0, np.zeros_like(z0), z0], -1), np.stack([x1, np.zeros_like(z1), z1], -1)])
        b.grid(flat(-self.core(zi), self.core(zi), zi, zi), (.38, .3, .24))
        for s in (-1, 1):
            b.grid(flat(s * self.shell(zo), s * out, zo, zt), (.47, .4, .33))
        b.quad((-5, -5, 0), (5, -5, 0), (5, 5, 0), (-5, 5, 0), (.36, .34, .32))
        b.quad((-5, 3, 0), (5, 3, 0), (5, 3, 4), (-5, 3, 4), (.4, .4, .42))
        b.box((-1.5, -.75, 0), (-1.15, -.4, .32), (.5, .5, .5), turn=.4)
        stand(b, man(), (1.35, -.55, 0), 2.6, (.55, .5, .46))
        return b.arrays()

    def body(self, t):
        level = .06 + 1.12 * (t / 5.4) ** .9
        A, S, Z = 220, 12, 30
        a, s, q = np.linspace(.002, np.pi - .002, A), np.linspace(0, 1, S), np.linspace(0, 1, Z)
        def top(a, s):
            p = np.stack(np.broadcast_arrays(a * 5, s * 1.3, np.full_like(a * s, t * 1.6)), -1)
            f = np.stack(np.broadcast_arrays(a * 19, s * 3, np.full_like(a * s, t * 3)), -1)
            return level + .05 * noise(p, 1) + .018 * noise(f, 2) + .012 * np.sin(a * 23 + t * 7) * (s - .5)
        def at(a, s, z):
            e = .0025 / np.maximum(self.shell(z) - self.core(z), .01) + .02
            k = e + (1 - 2 * e) * s
            r = self.core(z) * (1 - k) + self.shell(z) * k
            return np.stack([r * np.cos(a), r * np.sin(a) + .0005, np.broadcast_to(z, r.shape)], -1)
        parts = []
        g, h = np.meshgrid(a, s, indexing="ij")
        parts.append((at(g, h, top(g, h)), 1))
        for side, w in ((0., -1), (1., 1)):
            g, h = np.meshgrid(a, q, indexing="ij")
            z = np.maximum(top(g, np.full_like(g, side)), .01) * h
            parts.append((at(g, np.full_like(g, side), z), w))
        for end, w in ((a[0], 1), (a[-1], -1)):
            g, h = np.meshgrid(s, q, indexing="ij")
            parts.append((at(np.full_like(g, end), g, np.maximum(top(np.full_like(g, end), g), .01) * h), w))
        c, e = [], []
        for p, w in parts:
            v, n, tr = grid(p)
            c.append((v, tr, w))
        # outwards: the top looks up, the sides to the walls, the ends to the viewer
        want = [lambda m: np.array([0, 0, 1.0]), lambda m: -m * [1, 1, 0], lambda m: m * [1, 1, 0], lambda m: np.array([0, -1.0, 0]), lambda m: np.array([0, -1.0, 0])]
        out, light = [], []
        for (v, tr, w), way in zip(c, want):
            f = v[tr]
            n = np.cross(f[:, 1] - f[:, 0], f[:, 2] - f[:, 0])
            m = f.mean(1)
            flip = np.sum(n * way(m), 1) < 0
            f[flip] = f[flip][:, ::-1]
            out.append(f.reshape(-1, 9))
            deep = np.clip((level - m[:, 2]) / .3, 0, 1)
            hot = 26 * (.75 + .25 * deep + .3 * noise(m * 9 + [0, 0, t], 4))
            light.append(hot[:, None] * HOT)
        return np.concatenate(out).astype(np.float32), np.concatenate(light).astype(np.float32)

    def look(self, t, W, H): return camera((-.8, -4.5, 2.0), (.28, 0, .66), self.wide, W, H)


# ---- (b) the stream
class Stream:
    name, times, dt, exposure, wide = "stream", [.25, .9, 1.55, 2.3, 3.1, 4.0, 4.85], 1 / 24, 1.0, 50

    def rest(self):
        b = Build()
        b.quad((-6, -6, 0), (8, -6, 0), (8, 6, 0), (-6, 6, 0), (.34, .33, .32))
        b.quad((-6, 3.2, 0), (8, 3.2, 0), (8, 3.2, 5), (-6, 3.2, 5), (.42, .41, .4))
        b.quad((6, -6, 0), (6, 6, 0), (6, 6, 5), (6, -6, 5), (.4, .4, .42))
        iron = (.3, .29, .28)
        for l, h in (((-.55, -.38, 0), (.55, -.32, .26)), ((-.55, .32, 0), (.55, .38, .26)), ((-.6, -.38, 0), (-.54, .38, .26)), ((.54, -.38, 0), (.6, .38, .26)), ((-.55, -.35, 0), (.55, .35, .1))):
            b.box(l, h, iron)
        b.box((-.5, -.2, 1.62), (.16, .2, 1.9), iron)
        stand(b, man(), (1.5, -.1, 0), np.pi, (.55, .5, .46))
        stand(b, man(), (2.45, .25, 0), np.pi + .2, (.35, .42, .5))
        stand(b, man(), (3.7, -.05, 0), np.pi - .1, (.55, .55, .55), 1.02)
        stand(b, man(), (.7, 1.75, 0), -1.9, (.5, .36, .3))
        b.box((1.2, 1.3, 0), (1.75, 1.8, .55), (.45, .36, .26), turn=.5)
        return b.arrays()

    def drops(self, t):
        r = np.random.default_rng(5)
        n = 90
        life, begin, a, v, up, size = r.uniform(.35, .6, n), r.uniform(0, 1, n), r.uniform(0, 2 * np.pi, n), r.uniform(.2, .75, n), r.uniform(1.3, 2.6, n), r.uniform(.006, .017, n)
        u = (t / life + begin)
        k = np.floor(u)
        s = (u - k) * life
        a = a + k * 2.4
        z = .23 + up * s - 4.9 * s * s
        p = np.stack([.05 * np.cos(a) + v * s * np.cos(a), .05 * np.sin(a) + v * s * np.sin(a) * .5, z], 1)
        return p[z > .2], size[z > .2]

    def body(self, t):
        step = .0085
        low, high = (-.53, -.31, .12), (.53, .31, 1.7)
        def f(g):
            x, y, z = g[..., 0], g[..., 1], g[..., 2]
            fall = np.clip((1.6 - z) / 1.35, 0, 1)
            u = g * np.array([1, 1, .28])
            u = np.stack([u[..., 0], u[..., 1], u[..., 2] + (.9 + 1.2 * 0) * t * .9], -1)
            wob = .035 * fall * noise(np.stack([z * 2 + t * 5, np.full_like(z, 1.5), np.full_like(z, .5)], -1)[..., :3], 7)
            r = np.sqrt((x - wob) ** 2 / 1.5 + (y + wob * .6) ** 2)
            tear = np.clip((fall - .25) / .75, 0, 1)
            body = r - (.095 - .005 * fall) - .02 * noise(u * 9, 1) + tear * (.26 * noise(u * 13, 2) + .08 * noise(u * 29, 6) - .005)
            surface = z - (.2 + .012 * noise(np.stack([x * 7, y * 7, np.full_like(x, t * 3)], -1), 3) + .02 * np.exp(-((r - .16) / .05) ** 2) * (1 + .5 * np.sin(t * 17)))
            d = np.minimum(body, surface)
            return d
        axes = [np.arange(l, h, step) for l, h in zip(low, high)]
        g = np.stack(np.meshgrid(*axes, indexing="ij"), -1)
        d = f(g)
        d[0], d[-1], d[:, 0], d[:, -1], d[:, :, 0], d[:, :, -1] = (.004,) * 6
        for p, s in zip(*self.drops(t)):
            i = [int((c - l) / step) for c, l in zip(p, low)]
            w = 4
            sl = tuple(slice(max(j - w, 1), j + w + 1) for j in i)
            q = g[sl]
            if q.size:
                d[sl] = np.minimum(d[sl], np.linalg.norm(q - p, axis=-1) - s)
        d[0], d[-1], d[:, 0], d[:, -1], d[:, :, 0], d[:, :, -1] = (np.maximum(x, .002) for x in (d[0], d[-1], d[:, 0], d[:, -1], d[:, :, 0], d[:, :, -1]))
        v, tr, _, _ = marching_cubes(d.astype(np.float32), 0.0, spacing=(step,) * 3)
        v = v + np.float64(low)
        q = v[tr]
        n = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
        # outwards by the field's own slope
        m = q.mean(1)
        at = np.clip(((m - low) / step).astype(int), 1, np.array(d.shape) - 2)
        s = np.stack([d[at[:, 0] + 1, at[:, 1], at[:, 2]] - d[at[:, 0] - 1, at[:, 1], at[:, 2]], d[at[:, 0], at[:, 1] + 1, at[:, 2]] - d[at[:, 0], at[:, 1] - 1, at[:, 2]], d[at[:, 0], at[:, 1], at[:, 2] + 1] - d[at[:, 0], at[:, 1], at[:, 2] - 1]], 1)
        if np.mean(np.sum(n * s, 1) > 0) < .5:
            q = q[:, ::-1]
        hot = 62 * (1 + .35 * noise(np.stack([m[:, 0] * 12, m[:, 1] * 12, m[:, 2] * 5 + t * 5], -1), 5)) * np.where(m[:, 2] < .26, .75, 1)
        return q.reshape(-1, 9).astype(np.float32), (hot[:, None] * HOT).astype(np.float32)

    def look(self, t, W, H): return camera((1.2, -5.6, 1.75), (1.55, 0, .9), self.wide, W, H)


SCENES = {c.name: c for c in (Hollow, Stream)}
