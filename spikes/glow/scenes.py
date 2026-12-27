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


# ---- (c) a screen that moves past a face
def head(p):
    q = p.copy()
    q[..., 1] = np.abs(q[..., 1])
    d = blend(ellipsoid(p, (-.012, 0, .12), (.098, .076, .1)), ellipsoid(p, (.012, 0, .05), (.075, .058, .085)), k=.05)
    d = blend(d, ellipsoid(p, (.045, 0, -.012), (.045, .04, .035)), k=.035)
    d = blend(d, ellipsoid(q, (.062, .04, .052), (.026, .022, .02)), k=.025)
    d = blend(d, capsule(q, (.082, .012, .108), (.068, .045, .106), .010, .009), blend(capsule(p, (.085, 0, .095), (.108, 0, .055), .009, .013), ellipsoid(q, (.09, .012, .046), (.014, .009, .009)), k=.012), k=.012)
    d = -blend(-d, ellipsoid(q, (.082, .032, .082), (.016, .02, .013)), k=.012)
    d = np.minimum(d, ellipsoid(q, (.066, .032, .082), (.0145, .0145, .0125)))
    d = blend(d, capsule(q, (.093, 0, .017), (.076, .024, .014), .0075, .004), capsule(q, (.09, 0, .004), (.075, .021, .008), .0085, .004), k=.005)
    return blend(d, np.maximum(ellipsoid(q, (-.01, .081, .075), (.022, .011, .034)), -ellipsoid(q, (-.004, .092, .077), (.012, .009, .02))), k=.006)


def bust():
    if "bust" not in _kept:
        def f(p):
            q = p.copy()
            q[..., 1] = np.abs(q[..., 1])  # the two sides alike; it looks along +x
            head = blend(ellipsoid(p, (-.012, 0, .12), (.098, .076, .1)), ellipsoid(p, (.012, 0, .05), (.075, .058, .085)), k=.05)
            jaw = ellipsoid(p, (.045, 0, -.012), (.045, .04, .035))
            nose = blend(capsule(p, (.085, 0, .095), (.112, 0, .05), .009, .014), ellipsoid(q, (.093, .012, .044), (.014, .009, .009)), k=.012)
            brow = capsule(q, (.082, .012, .108), (.068, .045, .106), .010, .009)
            cheek = ellipsoid(q, (.062, .04, .052), (.026, .022, .02))
            lips = blend(capsule(q, (.093, 0, .017), (.076, .024, .014), .0075, .004), capsule(q, (.09, 0, .004), (.075, .021, .008), .0085, .004), k=.004)
            ear = np.maximum(ellipsoid(q, (-.01, .081, .075), (.022, .011, .034)), -ellipsoid(q, (-.004, .092, .077), (.012, .009, .02)))
            neck = capsule(p, (-.025, 0, -.12), (-.02, 0, .03), .058, .054)
            chest = blend(ellipsoid(p, (-.03, 0, -.26), (.12, .2, .12)), ellipsoid(q, (-.03, .17, -.2), (.065, .075, .07)), k=.06)
            d = blend(head, jaw, neck, chest, k=.035)
            d = blend(d, cheek, k=.025)
            d = blend(d, brow, nose, k=.012)
            eye = ellipsoid(q, (.082, .032, .082), (.016, .02, .013))
            d = -blend(-d, eye, k=.012)
            d = np.minimum(d, ellipsoid(q, (.066, .032, .082), (.0145, .0145, .0125)))
            d = blend(d, lips, k=.006)
            return np.maximum(blend(d, ear, k=.006), -.3 - p[..., 2])
        _kept["bust"] = field(f, (-.17, -.27, -.31), (.14, .27, .24), .004)
    return _kept["bust"]


class Screen:
    name, times, dt, exposure, wide = "screen", [.3, .8, 1.3, 1.9, 2.5, 3.1, 3.7], 1 / 24, 1.6, 34
    N, M, w, h = 64, 36, .6, .3375

    def place(self, t):
        y = -.75 + .4 * t
        turn = .55 * np.sin(t * .8 + .3)
        c, s = np.cos(turn), np.sin(turn)
        x, across, up = np.array([-c, -s, 0]), np.array([-s, c, 0]), np.array([0, 0, 1.0])  # it looks along x
        return np.array([.52, y, 1.32 + .03 * np.sin(t * 2)]), x, across, up

    def rest(self, t=0):
        b = Build()
        v, n, tr = bust()
        b.add(v + np.float64((0, 0, 1.3)), n, tr, (.62, .5, .42))
        b.quad((-3, -3, 0), (3, -3, 0), (3, 3, 0), (-3, 3, 0), (.3, .3, .32))
        b.quad((-1.1, -3, 0), (-1.1, 3, 0), (-1.1, 3, 3), (-1.1, -3, 3), (.45, .45, .44))
        b.box((-.25, -.3, 0), (.2, .3, .995), (.35, .28, .22))
        b.box((-.7, .75, 0), (-.45, 1.0, 1.5), (.5, .42, .3), turn=.3)
        at, x, u, z = self.place(t)
        e = np.array([[i, j, k] for i in (.012, .03) for j in (-1, 1) for k in (-1, 1)])
        p = np.array([at - x * i + u * j * (self.w / 2 + .01) + z * k * (self.h / 2 + .01) for i, j, k in e])
        for q in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
            b.quad(*(p[k] for k in q), (.05, .05, .05))
        return b.arrays()

    def frame(self, t):
        at, x, u, z = self.place(t)
        return np.array([at, x, u, z])

    def film(self, u, v, t):
        """Its picture, linear: a sunset with a dark figure, cut at 2.2 s to a blue room with a red lamp."""
        if t < 2.2:
            c = np.stack([.9 - .5 * v, .25 + .15 * v - .1 * np.abs(v - .4), .08 + .5 * v ** 2], -1) * (.6 + .5 * noise(np.stack([u * 5 - t * .8, v * 9, np.full_like(u, t * .3)], -1), 1))[..., None]
            c += np.exp(-(((u - .3 - .1 * t) * 1.78) ** 2 + (v - .45) ** 2) / .006)[..., None] * [6, 3.5, 1.2]
            c *= np.where((np.abs(u - .75 + .12 * t) < .06) & (v < .7), .02, 1)[..., None]
        else:
            c = np.stack([.05 + 0 * u, .16 + .2 * v, .55 + .3 * v], -1) * (.7 + .6 * noise(np.stack([u * 7 + t, v * 5, np.full_like(u, t)], -1), 2))[..., None]
            c += np.exp(-(((u - .2 - .2 * (t - 2.2)) * 1.78) ** 2 + (v - .3) ** 2) / .012)[..., None] * [5, .4, .15]
        return np.maximum(c, 0) * 4

    def body(self, t):
        at, x, u, z = self.place(t)
        a, b = np.linspace(-.5, .5, self.N + 1), np.linspace(-.5, .5, self.M + 1)
        g, h = np.meshgrid(a, b, indexing="ij")
        p = at + g[..., None] * u * self.w + h[..., None] * z * self.h
        v, n, tr = grid(p)
        q = v[tr]
        c = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
        if (c @ x).mean() < 0:
            q = q[:, ::-1]
        m = q.mean(1) - at
        return q.reshape(-1, 9).astype(np.float32), self.film(.5 - (m @ u) / self.w, .5 + (m @ z) / self.h, t).astype(np.float32)

    def look(self, t, W, H): return camera((.42, -1.75, 1.5), (.12, 0, 1.31), self.wide, W, H)


# ---- (d) a neon sign on a car that drives past walls and posts
def tube(p, r, sides=8):
    p = np.asarray(p, np.float64)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    a = np.cross(d, [.13, 1, .07])
    a /= np.linalg.norm(a, axis=1, keepdims=True)
    b = np.cross(d, a)
    k = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    g = p[:, None] + r * (np.cos(k)[None, :, None] * a[:, None] + np.sin(k)[None, :, None] * b[:, None])
    v, n, t = grid(g, (False, True))
    q = v[t]
    m = np.repeat(p[:, None], sides, 1).reshape(-1, 3)[t].mean(1)
    f = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
    s = np.sum(f * (q.mean(1) - m), 1) < 0
    q[s] = q[s][:, ::-1]
    return q


class Neon:
    name, times, dt, exposure, wide = "neon", [.15, .4, .65, .9, 1.15, 1.4, 1.65], 1 / 24, 1.0, 48

    def x(self, t): return -4.2 + 5.0 * t

    def frame(self, t): return np.array([[self.x(t), 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]])

    def rest(self, t=0):
        b = Build()
        b.quad((-9, -7, 0), (9, -7, 0), (9, 3, 0), (-9, 3, 0), (.2, .2, .21))
        b.quad((-9, 2.6, 0), (9, 2.6, 0), (9, 2.6, 5), (-9, 2.6, 5), (.48, .38, .32))
        for x in np.arange(-7.5, 8, 2.5):
            b.box((x, 2.3, 0), (x + .45, 2.6, 5), (.55, .5, .44))
        b.box((-9, 1.6, 0), (9, 2.6, .14), (.4, .4, .4))
        a = np.linspace(0, 2 * np.pi, 25)[:-1]
        for x in np.arange(-6.6, 7, 2.2):
            z = np.linspace(0, 3.4, 12)
            b.grid(np.stack([x + .045 * np.cos(a)[None] + 0 * z[:, None], 1.75 - .045 * np.sin(a)[None] + 0 * z[:, None], np.repeat(z[:, None], 24, 1)], -1), (.5, .5, .5), (False, True))
        X = self.x(t)
        red = (.45, .08, .06)
        b.box((X - 2.0, -.85, .28), (X + 2.0, .85, .8), red), b.box((X - 1.1, -.72, .8), (X + .75, .72, 1.32), (.08, .09, .1))
        for dx in (-1.25, 1.3):
            for y in (-.86, .72):
                th = np.linspace(0, 2 * np.pi, 33)[:-1]
                g = np.stack([np.stack([X + dx + r * np.cos(th), np.full(32, y + w), .31 + r * np.sin(th)], -1) for r, w in ((.01, 0), (.31, 0), (.31, .16), (.01, .16))])
                b.grid(g, (.06, .06, .06), (False, True))
        b.box((X - .75, -.02, 1.36), (X + .55, .02, 1.86), (.1, .1, .1))
        for dx in (-.6, .4):
            b.box((X + dx - .02, -.02, 1.3), (X + dx + .02, .02, 1.4), (.1, .1, .1))
        return b.arrays()

    def body(self, t):
        X = self.x(t)
        arc = lambda cx, cz, rx, rz, a, b, n=24: np.stack([cx + rx * np.cos(np.linspace(a, b, n)), np.zeros(n), cz + rz * np.sin(np.linspace(a, b, n))], 1)
        line = lambda *p: np.concatenate([np.linspace((x0, 0, z0), (x1, 0, z1), 10, endpoint=False) for (x0, z0), (x1, z1) in zip(p[:-1], p[1:])] + [np.array([[p[-1][0], 0, p[-1][1]]])])
        z = 1.61
        pink = [arc(-.52, z, .11, .15, 0, 2 * np.pi, 33), line((-.33, z - .15), (-.33, z + .15)), arc(-.33, z + .075, .12, .075, np.pi / 2, -np.pi / 2), line((-.05, z - .15), (-.05, z + .15), (.1, z + .15)), line((-.05, z), (.07, z)), line((-.05, z - .15), (.1, z - .15)), line((.2, z - .15), (.2, z + .15), (.38, z - .15), (.38, z + .15))]
        blue = [line((-.7, z - .21), (.5, z - .21)), line((-.7, z + .21), (.5, z + .21))]
        out, light = [], []
        for lines, c in ((pink, (150, 14, 40)), (blue, (8, 46, 150))):
            for p in lines:
                for y in (-.045, .045):
                    q = tube(p + [X, y, 0], .0075)
                    out.append(q.reshape(-1, 9)), light.append(np.tile(np.float32(c), (len(q), 1)))
        return np.concatenate(out).astype(np.float32), np.concatenate(light).astype(np.float32)

    def look(self, t, W, H): return camera((-1.2, -5.6, 1.75), (.35, .6, 1.2), self.wide, W, H)


# ---- (e) a fire in a room: a density that shines and swallows a little
class Fire:
    name, times, dt, exposure, wide = "fire", [.2, .7, 1.2, 1.8, 2.4, 3.0, 3.7], 1 / 24, 1.0, 52

    def rest(self, t=0):
        b = Build()
        plaster = (.55, .5, .44)
        b.quad((-2.6, -2.2, 0), (2.6, -2.2, 0), (2.6, 2.4, 0), (-2.6, 2.4, 0), (.36, .27, .2))
        b.quad((-2.6, 2.4, 0), (2.6, 2.4, 0), (2.6, 2.4, 2.6), (-2.6, 2.4, 2.6), plaster)
        b.quad((-2.6, -2.2, 0), (-2.6, 2.4, 0), (-2.6, 2.4, 2.6), (-2.6, -2.2, 2.6), (.4, .48, .46))
        b.quad((2.6, 2.4, 0), (2.6, -2.2, 0), (2.6, -2.2, 2.6), (2.6, 2.4, 2.6), plaster)
        b.quad((-2.6, 2.4, 2.6), (2.6, 2.4, 2.6), (2.6, -2.2, 2.6), (-2.6, -2.2, 2.6), (.6, .58, .55))
        a = np.linspace(0, 2 * np.pi, 21)[:-1]
        for k in range(5):  # logs, laid together
            d = 2 * np.pi * k / 5 + .3
            p0, p1 = np.array([.36 * np.cos(d), .36 * np.sin(d), .05]), np.array([-.05 * np.cos(d), -.05 * np.sin(d), .2])
            way = (p1 - p0) / np.linalg.norm(p1 - p0)
            u = np.cross(way, [0, 0, 1]); u /= np.linalg.norm(u)
            v = np.cross(way, u)
            r = np.array([.004, .045, .045, .004])
            c = np.stack([p0, p0, p1, p1])
            b.grid(c[:, None] - r[:, None, None] * (np.cos(a)[None, :, None] * u - np.sin(a)[None, :, None] * v), (.16, .1, .07), (False, True))
        for k in range(11):  # stones about it
            d = 2 * np.pi * k / 11
            v, n, tr = stone()
            b.add(v * (1 + .2 * np.sin(k * 5)) + [.56 * np.cos(d), .56 * np.sin(d), .05], n, tr, (.4, .38, .36))
        wood = (.42, .27, .16)
        for cx, cy, turn in ((1.45, .55, .5), (-1.25, 1.0, 2.4)):  # chairs
            c, s = np.cos(turn), np.sin(turn)
            put = lambda l, h: b.box(np.add(l, (cx, cy, 0)), np.add(h, (cx, cy, 0)), wood, turn=turn, about=(cx, cy, 0))
            for x in (-.2, .17):
                for y in (-.2, .17):
                    put((x, y, 0), (x + .035, y + .035, .95 if x > 0 else .43))
            put((-.21, -.21, .43), (.21, .21, .465))
            for z in (.55, .7, .85):
                put((.175, -.2, z), (.2, .2, z + .07))
        stand(b, man(), (-1.75, -.35, 0), .15, (.5, .46, .42))
        b.box((1.7, 1.75, 0), (2.4, 2.25, 1.1), (.5, .44, .36))
        return b.arrays()

    def cells(self, t):
        """Cells of 2.5 cm: low corner, side, light a metre by channel, what is swallowed a metre."""
        h = .025
        n = (44, 44, 60)
        low = np.array([-.55, -.55, .04])
        g = np.stack(np.meshgrid(*[np.arange(k) for k in n], indexing="ij"), -1) * h + low + h / 2
        z = g[..., 2]
        u = np.stack([g[..., 0], g[..., 1], z * .55 - t * 1.5, np.full_like(z, t * .9)], -1)
        sway = .12 * z[..., None] * np.stack([noise(np.stack([z * 1.8 - t * 2.2, np.full_like(z, 3.5), np.full_like(z, t * .5)], -1), 11), noise(np.stack([z * 1.8 - t * 2.2, np.full_like(z, 9.5), np.full_like(z, t * .5)], -1), 12)], -1)
        r = np.linalg.norm(g[..., :2] - sway, axis=-1)
        n1, n2 = noise(u * [5, 5, 5, 1], 21), noise(u * [11, 11, 11, 1.6], 22)
        d = .33 * np.exp(-z / .9) + .05 - r + (.10 + .16 * z) * n1 + .07 * n2 - .14 * np.maximum(z - .75, 0)
        d = np.clip(d / .09, 0, 1) * np.clip((z - .05) / .1, 0, 1) * np.clip((1.45 - z) / .4, 0, 1)
        hot = np.clip(1.1 - z * .55 + .5 * n2, .2, 1.4)
        c = np.stack([hot, .36 * hot ** 1.9, .06 * hot ** 3], -1) * (95 * d ** 1.5 * hot)[..., None]
        return low.astype(np.float32), h, c.astype(np.float32), (1.6 * d).astype(np.float32)

    def look(self, t, W, H): return camera((.35, -3.6, 1.55), (-.02, .4, .85), self.wide, W, H)


def stone():
    if "stone" not in _kept:
        _kept["stone"] = field(lambda p: ellipsoid(p, (0, 0, 0), (.085, .075, .06)) + .012 * noise(p * 22, 8), (-.11, -.11, -.09), (.11, .11, .09), .009)
    return _kept["stone"]


# ---- U1: the cracked ground (given by 3d-light after the form stood)
def ease(x): return np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1))


def walker(phase):
    """A man in stride."""
    a = .5 * np.sin(phase)
    hip, up, low = .93, .45, .43
    def leg(y, s, lift):
        t = s * a
        knee = np.array([up * np.sin(t), y, hip - up * np.cos(t)])
        k = t - lift
        foot = knee + [low * np.sin(k), 0, -low * np.cos(k)]
        return knee, foot
    l, m = leg(-.1, 1, .5 * max(np.cos(phase), 0)), leg(.1, -1, .5 * max(-np.cos(phase), 0))
    down = min(l[1][2], m[1][2]) - .05
    def f(p):
        p = p + [0, 0, down]
        d = [ellipsoid(p, (.02, 0, 1.68), (.085, .1, .125)), capsule(p, (0, 0, 1.45), (0.01, 0, 1.58), .055), capsule(p, (0, -.13, 1.36), (0, .13, 1.36), .085), capsule(p, (0, 0, 1.0), (0, 0, 1.32), .14, .15)]
        for y, s in ((-.21, -1), (.21, 1)):
            e = np.array([.28 * np.sin(s * a * .9), y * 1.15, 1.38 - .3 * np.cos(a * .9)])
            h = e + [.26 * np.sin(s * a * .9 + .35), 0, -.26 * np.cos(s * a * .9 + .35)]
            d += [capsule(p, (0, y, 1.38), e, .05, .04), capsule(p, e, h, .04, .032)]
        for y, (k, o) in ((-.09, l), (.09, m)):
            d += [capsule(p, (0, y, .95), k, .085, .06), capsule(p, k, o, .058, .042), capsule(p, o, o + [.15, 0, -.01], .045, .035)]
        return blend(*d, k=.05)
    return field(f, (-.6, -.42, -.05), (.7, .42, 1.95), .014)


class Cracks:
    name, times, dt, exposure, wide = "cracks", [1.4, 2.9], 1 / 24, 1.0, 58

    def __init__(self):
        r = np.random.default_rng(3)
        g = np.stack(np.meshgrid(np.arange(8), np.arange(8), indexing="ij"), -1).reshape(-1, 2)
        self.seeds = (g + .5 + r.uniform(-.38, .38, g.shape)) * 1.75 - 7
        n = len(self.seeds)
        w = r.uniform(.02, .12, (n, n))
        self.w = np.minimum(w, w.T)
        self.tone = r.uniform(.8, 1.15, n)
        near = np.argsort(np.linalg.norm(self.seeds - [.2, .6], axis=1))
        self.tips = {near[0]: (np.array([.8, .6, 0]), 12), near[5]: (np.array([-.5, .85, 0]), 12)}

    def gone(self, p, t):
        """How far the gaps have opened at a place: from the corner x, y = -7 across."""
        return .01 / .07 + (1 - .01 / .07) * ease((t * 9.5 - (p[..., 0] + p[..., 1] + 14) / np.sqrt(2) / 1.6) / 6)

    def plate(self, i, t):
        """Its outline: the half planes to its neighbours, each drawn in by half a gap."""
        p = np.array([[-7, -7], [7, -7], [7, 7], [-7, 7.]])
        for j in range(len(self.seeds)):
            if j == i:
                continue
            m, d = (self.seeds[i] + self.seeds[j]) / 2, self.seeds[j] - self.seeds[i]
            if np.linalg.norm(d) > 5:
                continue
            d = d / np.linalg.norm(d)
            m = m - d * self.w[i, j] / 2 * self.gone(m, t)
            h = (p - m) @ d
            o = []
            for k in range(len(p)):
                a, b = p[k], p[(k + 1) % len(p)]
                if h[k] <= 0:
                    o.append(a)
                if h[k] * h[(k + 1) % len(p)] < 0:
                    o.append(a + (b - a) * h[k] / (h[k] - h[(k + 1) % len(p)]))
            p = np.array(o)
            if len(p) < 3:
                return None
        return p

    def rest(self, t=0):
        b = Build()
        for i in range(len(self.seeds)):
            p = self.plate(i, t)
            if p is None:
                continue
            q = np.concatenate([p, np.zeros((len(p), 1))], 1)
            deep = q - [0, 0, .5]
            if i in self.tips:
                axis, ang = self.tips[i]
                g = ease((t - .8) / 1.8)
                k, c = axis / np.linalg.norm(axis), np.append(self.seeds[i], 0)
                th = np.radians(ang) * g
                rot = lambda v: (v - c) * np.cos(th) + np.cross(k, v - c) * np.sin(th) + np.outer((v - c) @ k, k) * (1 - np.cos(th)) + c - [0, 0, .1 * g]
                q, deep = rot(q), rot(deep)
            col = np.array([.17, .16, .155]) * self.tone[i]
            for k in range(1, len(p) - 1):
                b.add(q[[0, k, k + 1]], [np.cross(q[k] - q[0], q[k + 1] - q[0]) / np.linalg.norm(np.cross(q[k] - q[0], q[k + 1] - q[0]))] * 3, [[0, 1, 2]], col)
            for k in range(len(p)):
                j = (k + 1) % len(p)
                if np.linalg.norm(q[k] - q[j]) > 1e-6:
                    b.quad(deep[k], deep[j], q[j], q[k], col)
        a = np.linspace(0, 2 * np.pi, 41)[:-1]
        for x, y, h, k in ((-2.3, 1.0, 1.7, 1), (.9, 2.6, 2.9, 2), (2.6, .6, 1.05, 3), (3.4, 3.6, 2.3, 4)):
            z = np.linspace(0, 1, 40)
            top = h + .12 * np.cos(a - k) + .06 * noise(np.stack([np.cos(a) * 3, np.sin(a) * 3, np.full_like(a, k * 3.3)], -1), k)
            rr = .2 * (1 - .035 * np.maximum(np.cos(a * 10), 0) ** 2)
            b.grid(np.stack([x + rr * np.cos(a) + 0 * z[:, None], y + rr * np.sin(a) + 0 * z[:, None], z[:, None] * top], -1), (.5, .47, .42), (False, True))
            c = np.array([x, y, h])
            ring = np.stack([x + rr * np.cos(a), y + rr * np.sin(a), top], -1)
            b.grid(np.stack([ring, .5 * ring + .5 * c, np.repeat(c[None], 40, 0) + 1e-4 * (ring - c)]), (.5, .47, .42), (False, True))
        b.box((-6.8, 5.6, 0), (6.8, 6.0, .85), (.4, .38, .35))
        x = -1.35 + .75 * t
        stand(b, walker(np.pi * x / .72), (x, -1.7 + .25 * t, 0), .32, (.5, .46, .42))
        return b.arrays()

    def body(self, t):
        h = .02
        x = np.arange(-7, 7, h) + h / 2
        g = np.stack(np.meshgrid(x, x, indexing="ij"), -1)
        # how far inside its plate a place is: over the nearest neighbours' lines
        from scipy.spatial import cKDTree
        d, k = cKDTree(self.seeds).query(g.reshape(-1, 2), k=5)
        i = k[:, 0]
        q = g.reshape(-1, 2)
        inside, wide = np.full(len(q), 1e9), np.zeros(len(q))
        for n in range(1, 5):
            j = k[:, n]
            m, v = (self.seeds[i] + self.seeds[j]) / 2, self.seeds[j] - self.seeds[i]
            v = v / np.linalg.norm(v, axis=1, keepdims=True)
            w = self.w[i, j] * self.gone(m, t)
            f = np.sum((m - q) * v, 1) - w / 2
            wide = np.where(f < inside, w, wide)
            inside = np.minimum(inside, f)
        tip = np.isin(i, list(self.tips))
        keep = (inside < .018) | (tip & (inside < .2))
        q, wide = q[keep], wide[keep]
        c = np.array([[-1, -1], [1, -1], [1, 1], [-1, -1], [1, 1], [-1, 1]]) * h / 2
        v = np.zeros((len(q), 6, 3))
        v[..., :2] = q[:, None] + c
        v[..., 2] = -.06 + .008 * noise(np.stack([v[..., 0] * 9, v[..., 1] * 9, np.full(v.shape[:2], t * .8)], -1), 4)
        hot = np.clip(.65 + .5 * noise(np.stack([q[:, 0] * 2.2, q[:, 1] * 2.2, np.full(len(q), t * .5)], -1), 6), .3, 1)
        s = ease((wide - .015) / .06)[:, None]
        e = 26 * hot[:, None] * (s * [1, .36, .07] + (1 - s) * np.array([.75, .075, .008]))
        return v.reshape(-1, 9).astype(np.float32), np.repeat(e, 2, 0).astype(np.float32)

    sky = .004

    def look(self, t, W, H): return camera((-2.6, -6.2, 1.1), (.15, 1.2, .55), self.wide, W, H)


# ---- U2: the swarm (given by 3d-light after the form stood)
def ball():
    g = (1 + 5 ** .5) / 2
    v = np.array([[-1, g, 0], [1, g, 0], [-1, -g, 0], [1, -g, 0], [0, -1, g], [0, 1, g], [0, -1, -g], [0, 1, -g], [g, 0, -1], [g, 0, 1], [-g, 0, -1], [-g, 0, 1]])
    t = np.array([[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8], [3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1]])
    p = v[t] / np.linalg.norm(v[0])
    m = [(p[:, a] + p[:, b]) for a, b in ((0, 1), (1, 2), (2, 0))]
    m = [x / np.linalg.norm(x, axis=1, keepdims=True) for x in m]
    return np.concatenate([np.stack(x, 1) for x in ((p[:, 0], m[0], m[2]), (m[0], p[:, 1], m[1]), (m[2], m[1], p[:, 2]), (m[0], m[1], m[2]))])


def child():
    if "child" not in _kept:
        def f(p):
            q = p.copy()
            q[..., 1] = np.abs(q[..., 1])
            body = blend(capsule(p, (0, 0, .3), (.06, 0, .56), .1, .095), capsule(q, (0, .02, .29), (.27, .1, .075), .075, .055), capsule(q, (.27, .1, .06), (-.08, .1, .05), .048, .035), capsule(p, (.055, -.1, .585), (.055, .1, .585), .05), capsule(p, (.06, 0, .6), (.075, 0, .7), .036),
                         capsule(q, (.055, .125, .585), (.17, .165, .43), .036, .03), capsule(q, (.17, .165, .43), (.345, .075, .485), .03, .02), k=.04)
            c = p - [.42, 0, .535]
            rr = np.linalg.norm(c * [1, 1, 1.25], axis=-1)
            bowl = np.maximum(np.abs(rr - .085) - .008, c[..., 2] + .012)
            slit = np.maximum(bowl, .003 - q[..., 1])  # between the two hands
            return np.minimum(blend(body, slit, k=.012), head((p - [.085, 0, .72]) / .86) * .86)
        _kept["child"] = field(f, (-.16, -.26, 0), (.56, .26, .96), .0055)
    return _kept["child"]


class Swarm:
    name, times, dt, exposure, wide = "swarm", [1.0, 3.3], 1 / 24, 1.0, 42
    sky = .002

    def __init__(self):
        r = np.random.default_rng(11)
        n = self.n = 500
        self.p0 = r.uniform((-3, -1.5, .15), (3, 1.5, 3), (n, 3))
        self.v = r.uniform(.2, 1.5, n)
        self.size = r.uniform(.005, .015, n)
        self.per, self.ph = r.uniform(.5, 2, n), r.uniform(0, 2 * np.pi, n)
        self.turn = r.uniform(0, 100, n)
        self.green = r.uniform(0, 1, n)
        t = []
        while len(t) < 40:
            c = np.array([r.uniform(-3.6, 3.6), r.uniform(-1.9, 3.4)])
            if np.linalg.norm(c - [.25, -.25]) > .75 and all(np.linalg.norm(c - x[:2]) > .35 for x in t) and not (c[1] < -.4 and abs(c[0] - .2) < .9):
                t.append(np.append(c, r.uniform(.03, .125)))
        self.trunks = np.array(t)
        self.hands = np.concatenate([r.uniform((-.05, -.045, -.035), (.05, .045, .03), (15, 3)), r.uniform((-.17, -.05, .06), (-.1, .05, .2), (4, 3)), [[-.42 + .085 + .078, .044, -.535 + .72 + .05]]])
        self.flying = self.p0.copy()

    at = np.array([0, -.25, 0])  # the child's place

    def where(self, t):
        d = np.stack([self.v * t, .0 * self.v, .06 * self.v * t], 1)
        p = self.p0 + d
        w = lambda s: np.stack([noise(np.stack([self.turn + s, p[:, 1] * .8, t * .5 * np.ones(self.n)], -1), k) for k in (31, 32, 33)], 1)
        p = p + .35 * w(0) * [1, 1, .7]
        p[:, 0] = (p[:, 0] + 3) % 6 - 3
        p[:, 2] = .12 + (p[:, 2] - .12) % 2.95
        for x, y, r in self.trunks:  # round the trunks
            v = p[:, :2] - [x, y]
            l = np.linalg.norm(v, axis=1)
            near = l < r + .03
            p[near, :2] = [x, y] + v[near] / np.maximum(l[near, None], 1e-6) * (r + .03)
        # the last twenty come down into the hands
        k = len(self.hands)
        go = ease((t + .2) / 1.0 - np.linspace(0, .5, k))[:, None]
        h = self.at + [.42, 0, .535] + self.hands + .004 * np.sin(t * 3 + self.ph[-k:, None])
        p[-k:] = h * go + (h + (p[-k:] - h) * .4 + [0, 0, .5]) * (1 - go)
        fade = np.clip((3 - np.abs(p[:, 0])) / .3, .02, 1)
        return p, fade

    def rest(self):
        b = Build()
        x, y = np.linspace(-6, 6, 260), np.linspace(-5, 6, 240)
        g = np.stack(np.meshgrid(x, y, indexing="ij"), -1)
        q = np.concatenate([g, np.zeros(g.shape[:2] + (1,))], -1)
        z = .035 * noise(q * 1.7, 41) + .014 * noise(q * 7, 42) + .006 * noise(q * 17, 43)
        flat = np.exp(-((g[..., 0] - .1) ** 2 + (g[..., 1] + .25) ** 2) / .2)
        q[..., 2] = z * (1 - flat)
        b.grid(q, (.12, .2, .07), rough=.8)
        a = np.linspace(0, 2 * np.pi, 25)[:-1]
        for k, (cx, cy, r) in enumerate(self.trunks):
            zz = np.linspace(-.1, 4.5, 60)
            c = np.stack([cx + .05 * noise(np.stack([zz * .6, np.full(60, k + .5), np.full(60, .5)], -1), 51), cy + .05 * noise(np.stack([zz * .6, np.full(60, k + .5), np.full(60, 7.5)], -1), 52)], 1)
            rr = r * (1 - .06 * zz[:, None]) * (1 + .35 * np.exp(-np.maximum(zz[:, None], 0) * 6)) * (1 + .1 * noise(np.stack([np.repeat(np.cos(a)[None] * 3, 60, 0), np.repeat(np.sin(a)[None] * 3, 60, 0), np.repeat(zz[:, None] * 2, 24, 1) + k * 9], -1), 53))
            b.grid(np.stack([c[:, :1] + rr * np.cos(a), c[:, 1:] + rr * np.sin(a), np.repeat(zz[:, None], 24, 1)], -1), (.3, .25, .2), (False, True))
        v, n, t = child()
        b.add(v + self.at, n, t, (.62, .47, .38), rough=.55)
        return b.arrays()

    def body(self, t):
        p, fade = self.where(t)
        q = ball()
        k = self.turn[:, None] + t * 2
        ax = np.stack([np.cos(k[:, 0]), np.sin(k[:, 0]), np.zeros(self.n)], 1)
        s = self.size * fade
        v = q[None] * s[:, None, None, None]
        v = v + ax[:, None, None] * (v @ ax.T[:, :, None].transpose(1, 0, 2).reshape(self.n, 1, 3, 1)) * .5  # longer one way, which turns
        v = v + p[:, None, None]
        f = .6 + .4 * np.sin(2 * np.pi * t / self.per + self.ph)
        c = np.stack([.75 - .25 * self.green, .8 + 0 * self.green, .12 + .06 * self.green], 1) * (110 * f)[:, None]
        return v.reshape(-1, 9).astype(np.float32), np.repeat(c, len(q), 0).astype(np.float32)

    def look(self, t, W, H):
        a = np.radians(-68 - 25 * (t - .5) / 4)
        c = np.array([.25, -.1, .8])
        return camera(c + [4 * np.cos(a), 4 * np.sin(a), .35], c, self.wide, W, H)


# ---- things nearer to the light than the light is long: a face beside a candle, fingers round a lamp's coil
class Near:
    name, times, dt, exposure, wide = "near", [.5, 1.5], 1 / 24, 1.0, 26
    wick, coil = np.array([.135, -.105, 1.25]), np.array([.17, -.02, 1.08])

    def rest(self, t=0):
        b = Build()
        v, n, tr = bust()
        b.add(v + np.float64((0, 0, 1.3)), n, tr, (.62, .47, .38))
        b.quad((-.5, 1.2, 0), (-.5, -2, 0), (-.5, -2, 3), (-.5, 1.2, 3), (.45, .43, .4))
        if "hand" not in _kept:
            def f(p):
                d = ellipsoid(p, (-.005, .055, -.045), (.02, .02, .045))
                for k in range(4):
                    z = -.028 + .021 * k
                    a = np.radians([80, 20, -45, -95 + 8 * k])
                    q = np.stack([.036 * np.cos(a) * (1 + .1 * k), .04 * np.sin(a), np.full(4, z) + [0, .004, .003, 0]], 1)
                    d = blend(d, capsule(p, q[0], q[1], .0095, .009), capsule(p, q[1], q[2], .009, .008), capsule(p, q[2], q[3], .008, .0065), k=.004)
                return d
            _kept["hand"] = field(f, (-.07, -.07, -.11), (.08, .1, .07), .002)
        v, n, tr = _kept["hand"]
        b.add(v + self.coil + [0, 0, .006 * np.sin(t * 2.5)], n, tr, (.6, .44, .35))
        a = np.linspace(0, 2 * np.pi, 25)[:-1]
        for (x, y, z), r, lo, hi, c in ((self.wick, .012, -.2, -.004, (.75, .7, .6)), (self.wick, .0012, -.004, .008, (.05, .05, .05)), (self.coil, .009, -.045, .045, (.55, .52, .48)), (self.coil, .022, -.2, -.046, (.3, .3, .32))):
            q = np.linspace(lo, hi, 6)
            b.grid(np.stack([x + r * np.cos(a)[None] + 0 * q[:, None], y + r * np.sin(a)[None] + 0 * q[:, None], np.repeat(z + q[:, None], 24, 1)], -1), c, (False, True))
            b.grid(np.stack([np.stack([x + k * r * np.cos(a), y + k * r * np.sin(a), np.full(24, z + hi)], -1) for k in (1, .5, .01)]), c, (False, True))
        return b.arrays()

    def body(self, t):
        a = np.linspace(0, 2 * np.pi * 7, 169)
        q = tube(self.coil + np.stack([.017 * np.cos(a), .017 * np.sin(a), np.linspace(-.036, .036, 169)], 1), .0016)
        z, th = np.linspace(0, 1, 25), np.linspace(0, 2 * np.pi, 17)[:-1]
        r = .0075 * np.sin(np.pi * z ** .62) * (1 - .35 * z)
        lean = .012 * z[:, None] ** 1.6 * np.stack([noise(np.stack([z * 1.5 - t * 3, np.full(25, k), np.full(25, t)], -1), 5) for k in (.5, 7.5)], 1)
        g = np.stack([lean[:, :1] + r[:, None] * np.cos(th), lean[:, 1:] + r[:, None] * np.sin(th), np.repeat((z * .042 + .003)[:, None], 16, 1)], -1) + self.wick
        v, n, tr = grid(g, (False, True))
        f = v[tr]
        m = self.wick + [0, 0, .02]
        c = np.cross(f[:, 1] - f[:, 0], f[:, 2] - f[:, 0])
        s = np.sum(c * (f.mean(1) - m), 1) < 0
        f[s] = f[s][:, ::-1]
        h = np.clip((f.mean(1)[:, 2] - self.wick[2]) / .045, 0, 1)[:, None]
        e = 46 * np.array([1, .55, .16]) * (.25 + 1.1 * h)
        glow = 52 * (.9 + .1 * np.sin(t * 5)) * np.array([1, .3, .06])
        return np.concatenate([q, f]).reshape(-1, 9).astype(np.float32), np.concatenate([np.tile(glow, (len(q), 1)), e]).astype(np.float32)

    def look(self, t, W, H): return camera((.66, -.62, 1.22), (.1, -.04, 1.17), 40, W, H)


# ---- three neon tubes before a white wall, pink below and blue above, and a dark ball beside them
class Tubes:
    name, times, dt, exposure, wide = "tubes", [0.0], 1 / 24, 1.0, 30
    at, high, thick = np.array([[.7, 1.2, .55], [1.5, 1.2, .55], [2.3, 1.2, .55]]), 2.6, .07

    def rest(self):
        b = Build()
        b.box((-4.3, 1.5, -1), (4.7, 1.7, 4), (.88, .88, .86))
        b.box((-4.5, -4.2, -1.2), (4.5, 1.8, -1), (.68, .68, .66))
        a, h = np.linspace(0, 2 * np.pi, 97)[:-1], np.linspace(-np.pi / 2, np.pi / 2, 49)
        c = np.cos(h)[:, None]
        b.grid(np.array([-1.7, .45, -.2]) + .8 * np.stack([c * np.cos(a), c * np.sin(a), np.repeat(np.sin(h)[:, None], 96, 1)], -1), (.011, .008, .007), (False, True))
        return b.arrays()

    def body(self, t):
        z, a, out, light = np.linspace(-.5, .5, 81), np.linspace(0, 2 * np.pi, 49)[:-1], [], []
        ring = lambda r, h: np.stack([r * np.cos(a), r * np.sin(a), np.broadcast_to(h, a.shape)], -1)
        for at in self.at:
            side = np.stack([ring(self.thick, h * self.high) for h in z])
            for p, way in ((side, (1, 1, 0)), (np.stack([ring(1e-4, -self.high / 2), side[0]]), (0, 0, 1)), (np.stack([side[-1], ring(1e-4, self.high / 2)]), (0, 0, 1))):
                v, n, tr = grid(p, (False, True))
                f = v[tr]
                m = f.mean(1)
                back = np.sum(np.cross(f[:, 1] - f[:, 0], f[:, 2] - f[:, 0]) * m * way, 1) < 0
                f[back] = f[back][:, ::-1]
                s = np.clip((m[:, 2] / self.high + .35) / .7, 0, 1)[:, None]
                s = s * s * (3 - 2 * s)
                out.append(f + at), light.append(9 * ((1 - s) * [1, .028, .352] + s * [.021, .578, 1]))
        return np.concatenate(out).reshape(-1, 9).astype(np.float32), np.concatenate(light).astype(np.float32)

    def look(self, t, W, H):
        a, e, to = np.radians(-96), np.radians(12), np.array([.2, .6, .35])
        return camera(to + 8.2 * np.array([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)]), to, self.wide, W, H)


SCENES = {c.name: c for c in (Hollow, Stream, Screen, Neon, Fire, Cracks, Swarm, Near, Tubes)}
