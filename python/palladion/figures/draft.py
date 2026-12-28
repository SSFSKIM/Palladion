"""Pictures of posed meshes under plain light, worked out by the processor: a sheet of a figure's words, a strip of an act. No card, no
daemon and no scene, so the first picture is there in a second or two. It shows a pose; what a film looks like the engine shows."""
import struct
import zlib

import numpy as np


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-20)


class Eye:
    """Where a picture is taken from: `at` looks `to`, `wide` metres at that distance fill the picture's width."""

    def __init__(self, at, to, wide, up=(0, 0, 1)):
        self.at, self.to, self.wide = np.asarray(at, float), np.asarray(to, float), float(wide)
        z = unit(self.at - self.to)
        x = unit(np.cross(up, z))
        self.turn = np.stack([x, np.cross(z, x), z], 1)  # columns: right, up, towards the eye

    def seen(self, P, w, h):
        """Pixels across and down, and how far before the eye."""
        q = (P - self.at) @ self.turn
        d = -q[..., 2]
        k = np.linalg.norm(self.at - self.to) / self.wide * w / np.maximum(d, 1e-4)
        return np.stack([w / 2 + q[..., 0] * k, h / 2 - q[..., 1] * k, d], -1)


class Part:
    """A mesh as it is drawn: triangles over points, a colour for each of their corners or a picture over `uv`, how `rough` it is and how much
    it `shines`. `clear`: it lays its glints alone over what is behind it, as a cornea does. A picture's fourth number is how solid it is: with
    `alpha` "cut" it is there or not, with "mix" what is behind shows through. `tint` is over the picture's colour."""

    def __init__(self, tris, uv=None, picture=None, color=(.6, .6, .6), rough=.5, shines=.3, clear=False, alpha=None, tint=(1, 1, 1, 1)):
        self.tris, self.uv, self.picture, self.rough, self.shines, self.clear = np.asarray(tris), uv, picture, rough, shines, clear
        self.color, self.alpha, self.tint = np.asarray(color, float), alpha, np.asarray(tint, float)


def normals(P, tris):
    n = np.cross(P[tris[:, 1]] - P[tris[:, 0]], P[tris[:, 2]] - P[tris[:, 0]])
    return unit(np.stack([np.bincount(tris.ravel(), np.repeat(n[:, c], 3), len(P)) for c in range(3)], 1))


#: The plain light: where from as the eye sees it (right, up, toward it), its colour. The first throws the glints.
LIGHTS = (((-.55, .62, .62), (1.02, .97, .90)), ((.80, .15, .45), (.26, .30, .38)), ((.15, .75, -.70), (.38, .40, .46)))
AMBIENT = np.array([.20, .205, .225])


def linear(c):
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def encoded(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)


def _pieces(S, tris, w, h):
    """The pixels that lie in each triangle: which triangle, which pixel, and the shares of its corners."""
    a, b, c = (S[tris[:, i]] for i in range(3))
    area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    low = np.floor(np.minimum(np.minimum(a, b), c)[:, :2] - .5).astype(np.int64)
    high = np.ceil(np.maximum(np.maximum(a, b), c)[:, :2] - .5).astype(np.int64)
    low, high = np.maximum(low, 0), np.minimum(high, (w - 1, h - 1))
    size = high - low + 1
    on = np.nonzero((np.abs(area) > 1e-9) & (size > 0).all(1) & (np.minimum(np.minimum(a, b), c)[:, 2] > .01))[0]
    long = size[on].max(1)
    out = []
    for lo, hi in zip((0, 2, 4, 7, 12, 24, 64, 256), (2, 4, 7, 12, 24, 64, 256, 1 << 30)):
        t = on[(long > lo) & (long <= hi)]
        for t in np.array_split(t, max(1, len(t) * min(hi, w) ** 2 // 4_000_000)):
            if not len(t):
                continue
            k = int(size[t].max())
            y, x = (g.ravel() for g in np.mgrid[:k, :k])
            px, py = low[t, 0, None] + x, low[t, 1, None] + y
            u, v = px + .5, py + .5
            s = [S[tris[t, i]] for i in range(3)]
            edge = lambda p, q: (q[:, 0, None] - p[:, 0, None]) * (v - p[:, 1, None]) - (q[:, 1, None] - p[:, 1, None]) * (u - p[:, 0, None])  # noqa: E731
            A = area[t, None]
            wa, wb = edge(s[1], s[2]) / A, edge(s[2], s[0]) / A
            wc = 1 - wa - wb
            i, j = np.nonzero((wa >= 0) & (wb >= 0) & (wc >= 0) & (px <= high[t, 0, None]) & (py <= high[t, 1, None]))
            out.append((t[i], (py * w + px)[i, j], np.stack([wa[i, j], wb[i, j], wc[i, j]], 1)))
    return [np.concatenate(q) for q in zip(*out)] if out else [np.zeros(0, int), np.zeros(0, int), np.zeros((0, 3))]


def _looked_up(picture, uv):
    h, w = picture.shape[:2]
    x, y = (uv[:, 0] - np.floor(uv[:, 0])) * w - .5, (uv[:, 1] - np.floor(uv[:, 1])) * h - .5
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    f, g = (x - i)[:, None], (y - j)[:, None]
    at = lambda j, i: picture[j % h, i % w].reshape(len(uv), picture.shape[2] if picture.ndim > 2 else 1)  # noqa: E731
    return (at(j, i) * (1 - f) + at(j, i + 1) * f) * (1 - g) + (at(j + 1, i) * (1 - f) + at(j + 1, i + 1) * f) * g


def _blurred(a, r):
    """Three boxes, one after the other, over both ways."""
    for axis in (0, 1):
        for _ in range(3):
            c = np.cumsum(np.concatenate([np.repeat(np.take(a, [0], axis), r + 1, axis), a, np.repeat(np.take(a, [-1], axis), r, axis)], axis), axis)
            n = a.shape[axis]
            a = (np.take(c, range(2 * r + 1, 2 * r + 1 + n), axis) - np.take(c, range(n), axis)) / (2 * r + 1)
    return a


def draw(parts, eye, w, h, ground=(.32, .33, .35), times=2):
    """A picture h x w x 3, 8 bits, of `[(Part, points), ...]`."""
    W, H = w * times, h * times
    depth, color = np.full(W * H, np.inf), np.empty((W * H, 3))
    color[:] = linear(np.asarray(ground, float))
    toward = [(unit(eye.turn @ np.array(d, float)), np.array(c)) for d, c in LIGHTS]
    for part, P in sorted(parts, key=lambda p: (p[0].clear, p[0].alpha == "mix")):
        P = np.asarray(P, float)
        S, N = eye.seen(P, W, H), normals(P, part.tris)
        t, at, share = _pieces(S, part.tris, W, H)
        # What stands foreshortened is mixed by its distance.
        z = 1 / (share / S[part.tris[t], 2]).sum(1)
        share = share / S[part.tris[t], 2] * z[:, None]
        near = z < depth[at]
        if part.alpha and part.picture is not None and part.picture.shape[-1] == 4:
            solid = _looked_up(part.picture, (part.uv[t] * share[..., None]).sum(1))[:, 3] / 255. * part.tint[3]
            near &= solid > (.5 if part.alpha == "cut" else .02)
        else:
            solid = np.full(len(t), part.tint[3])
        if not near.any():
            continue
        t, at, share, z, solid = t[near], at[near], share[near], z[near], solid[near]
        order = np.argsort(-z, kind="stable")  # the nearest is written last
        last = np.full(W * H, -1)
        last[at[order]] = order
        at = np.nonzero(last >= 0)[0]
        k = last[at]
        t, share, z, solid = t[k], share[k], z[k], solid[k, None]
        mixed = lambda a: (a[part.tris[t]] * share[..., None]).sum(1)  # noqa: E731
        n, p = unit(mixed(N)), mixed(P)
        out = unit(eye.at - p)
        n = np.where((n * out).sum(1, keepdims=True) < 0, -n, n)
        base = part.color if part.color.ndim == 1 else part.color[t]
        if part.picture is not None:
            base = linear(_looked_up(part.picture, (part.uv[t] * share[..., None]).sum(1))[:, :3] / 255.) * part.tint[:3]
        light, glint = np.repeat(AMBIENT[None] * 1.0, len(t), 0) * (.75 + .25 * n[:, 2:]), np.zeros(len(t))
        shine = 2 / max(part.rough, .05) ** 4 - 2
        for i, (d, c) in enumerate(toward):
            light = light + c * np.clip((n @ d + .25) / 1.25, 0, 1)[:, None]  # it runs a little round the form
            if i < 2:
                half = unit(d + out)
                glint = glint + c.mean() * (shine + 8) / 8 * np.clip((n * half).sum(1), 0, 1) ** shine * np.clip(n @ d, 0, 1)
        glint = glint * (.04 + .96 * (1 - np.clip((n * out).sum(1), 0, 1)) ** 5) * part.shines
        if part.clear:
            color[at] += np.minimum(glint, 3)[:, None]
        elif part.alpha == "mix":
            color[at] = color[at] * (1 - solid) + solid * (base * light) + glint[:, None]
        else:
            color[at], depth[at] = base * light + glint[:, None], z
    # What lies lower than what is about it is darker: lids over eyes, lips, the neck under the chin.
    D = depth.reshape(H, W)
    seen = np.isfinite(D)
    if seen.any():
        middle = np.median(D[seen])
        D = np.where(seen, D, middle + 1)
        scale = np.linalg.norm(eye.at - eye.to) / eye.wide * W / middle  # pixels a metre
        dark = np.zeros((H, W))
        for r in (.004, .014):
            k = max(1, round(r * scale))
            deep = D - _blurred(np.minimum(D, _blurred(D, k) + 3 * r), k)
            dark = dark + .5 * np.clip(deep / r, 0, 1) * np.clip(3 - deep / r, 0, 1)  # what stands far before it throws nothing
        color = color * np.where(seen, 1 - .55 * np.minimum(dark, 1), 1).reshape(-1, 1)
    picture = encoded(color / (1 + .12 * color)).reshape(h, times, w, times, 3).mean((1, 3))
    return (picture * 255 + .5).astype(np.uint8)


def write_png(path, picture):
    h, w = picture.shape[:2]
    rows = np.concatenate([np.zeros((h, 1), np.uint8), picture.reshape(h, -1)], 1).tobytes()
    piece = lambda kind, d: struct.pack(">I", len(d)) + kind + d + struct.pack(">I", zlib.crc32(kind + d))  # noqa: E731
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + piece(b"IDAT", zlib.compress(rows, 6)) + piece(b"IEND", b""))


def read_png(data):
    """A picture that `write_png` wrote."""
    w, h = struct.unpack(">II", data[16:24])
    at, body = 8, b""
    while at < len(data):
        n = struct.unpack(">I", data[at:at + 4])[0]
        body += data[at + 8:at + 8 + n] if data[at + 4:at + 8] == b"IDAT" else b""
        at += n + 12
    return np.frombuffer(zlib.decompressobj().decompress(body, h * (3 * w + 1)), np.uint8).reshape(h, -1)[:, 1:].reshape(h, w, 3)
