"""Pictures of a thing from known sides laid onto its mesh as one texture.

    layers = onto.Layers(points, faces, normals, uv, size)
    layers.add(camera, picture, cut)            one after the other; `camera` by `camera(...)` or `looking(...)`
    colours, sure = layers.texture(under)       by texel

Each texel takes its fine part from the one view that sees it best and its broad part from all that see it, so that nothing is doubled where
two views differ by a little and no seam shows where they differ in light.
"""
from __future__ import annotations

import numpy as np
from numba import njit


def camera(points, side, up, fov=14.0):
    """As `round.py` draws: the eye, its three ways and half the picture's width at a distance of 1."""
    low, high = points.min(0), points.max(0)
    mid = (low + high) / 2
    size = float(np.linalg.norm(points - mid, axis=1).max())
    far = size / np.sin(np.radians(fov / 2)) * 1.02
    az, el = np.radians(-90 + side), np.radians(up)
    back = np.array([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)])
    right = np.cross((0, 0, 1.0), back)
    right /= np.linalg.norm(right)
    return mid + back * far, right, np.cross(back, right), back, float(np.tan(np.radians(fov / 2)))


def looking(eye, to, half):
    """From a place towards another; `half`: half the picture's width at a distance of 1."""
    eye, back = np.asarray(eye, float), np.asarray(eye, float) - np.asarray(to, float)
    back /= np.linalg.norm(back)
    right = np.cross((0, 0, 1.0), back)
    right /= np.linalg.norm(right)
    return eye, right, np.cross(back, right), back, float(half)


def seen(p, eye, right, over, back, half):
    """Where points lie in the picture, 0 to 1 rightwards and downwards, and how far away."""
    d = p - eye
    z = -(d @ back)
    return np.stack([.5 + d @ right / z / half / 2, .5 - d @ over / z / half / 2, z], -1)


@njit(cache=True)
def depths(xy, z, faces, size):
    out = np.full((size, size), np.inf, np.float32)
    for f in range(len(faces)):
        a, b, c = faces[f]
        x0, y0, x1, y1, x2, y2 = xy[a, 0], xy[a, 1], xy[b, 0], xy[b, 1], xy[c, 0], xy[c, 1]
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-12:
            continue
        for j in range(max(0, int(np.floor(min(y0, y1, y2)))), min(size - 1, int(np.ceil(max(y0, y1, y2)))) + 1):
            for i in range(max(0, int(np.floor(min(x0, x1, x2)))), min(size - 1, int(np.ceil(max(x0, x1, x2)))) + 1):
                px, py = i + .5, j + .5
                u = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                v = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                w = 1 - u - v
                if u >= -1e-4 and v >= -1e-4 and w >= -1e-4:
                    d = u * z[a] + v * z[b] + w * z[c]
                    if d < out[j, i]:
                        out[j, i] = d
    return out


@njit(cache=True)
def texels(uv, faces, size):
    """Which triangle lies on each texel and where in it: number (-1 none), and two of its three shares."""
    who = np.full((size, size), -1, np.int32)
    at = np.zeros((size, size, 2), np.float32)
    for f in range(len(faces)):
        a, b, c = faces[f]
        x0, y0, x1, y1, x2, y2 = uv[a, 0] * size, uv[a, 1] * size, uv[b, 0] * size, uv[b, 1] * size, uv[c, 0] * size, uv[c, 1] * size
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-12:
            continue
        near = 1.0 / max(abs(area), 1e-6) ** .5 * .75  # half a texel beyond the edge, so that seams are closed
        for j in range(max(0, int(np.floor(min(y0, y1, y2) - 1))), min(size - 1, int(np.ceil(max(y0, y1, y2) + 1))) + 1):
            for i in range(max(0, int(np.floor(min(x0, x1, x2) - 1))), min(size - 1, int(np.ceil(max(x0, x1, x2) + 1))) + 1):
                px, py = i + .5, j + .5
                u = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                v = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                w = 1 - u - v
                if min(u, v, w) >= 0 or (who[j, i] < 0 and min(u, v, w) >= -near):
                    who[j, i] = f
                    at[j, i, 0], at[j, i, 1] = u, v
    return who, at


@njit(cache=True)
def shown(xy, z, faces, size):
    """Which triangle each pixel sees, and where in it."""
    who, near = np.full((size, size), -1, np.int32), np.full((size, size), np.inf, np.float32)
    at = np.zeros((size, size, 2), np.float32)
    for f in range(len(faces)):
        a, b, c = faces[f]
        x0, y0, x1, y1, x2, y2 = xy[a, 0], xy[a, 1], xy[b, 0], xy[b, 1], xy[c, 0], xy[c, 1]
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-12:
            continue
        for j in range(max(0, int(np.floor(min(y0, y1, y2)))), min(size - 1, int(np.ceil(max(y0, y1, y2)))) + 1):
            for i in range(max(0, int(np.floor(min(x0, x1, x2)))), min(size - 1, int(np.ceil(max(x0, x1, x2)))) + 1):
                px, py = i + .5, j + .5
                u = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                v = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                w = 1 - u - v
                if u >= -1e-6 and v >= -1e-6 and w >= -1e-6:
                    d = u * z[a] + v * z[b] + w * z[c]
                    if d < near[j, i]:
                        near[j, i], who[j, i] = d, f
                        at[j, i, 0], at[j, i, 1] = u, v
    return who, at


def sampled(picture, x, y):
    """Between texels; x, y from 0 to 1."""
    h, w = picture.shape[:2]
    x, y = np.clip(x * w - .5, 0, w - 1.001), np.clip(y * h - .5, 0, h - 1.001)
    i, j = x.astype(int), y.astype(int)
    a, b = (x - i)[:, None], (y - j)[:, None]
    p = picture.reshape(h, w, -1)
    return (p[j, i] * (1 - a) + p[j, i + 1] * a) * (1 - b) + (p[j + 1, i] * (1 - a) + p[j + 1, i + 1] * a) * b


class Layers:
    """Pictures of a thing from known sides laid onto its texture, one after the other. `uv` runs downwards, as glTF has it."""

    def __init__(self, points, faces, normals, uv, size=4096, broad=24):
        self.points, self.faces, self.size, self.broad = points, faces, size, broad
        who, at = texels(uv, faces, size)
        self.j, self.i = np.nonzero(who >= 0)
        f, share = faces[who[self.j, self.i]], at[self.j, self.i]
        w = np.stack([share[:, 0], share[:, 1], 1 - share.sum(1)], 1).astype(np.float32)
        self.p = np.einsum("ij,ijk->ik", w, points[f])
        n = np.einsum("ij,ijk->ik", w, normals[f])
        self.n = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        many = len(self.p)
        self.best, self.total = np.zeros(many), np.zeros(many)
        self.fine, self.low = np.zeros((many, 3), np.float32), np.zeros((many, 3), np.float32)
        self.scale = np.ptp(points, axis=0).max()

    def add(self, camera, picture, cut, inset=3, light=0.0, much=1.0, over=False):
        """Lays one picture. `cut`: where in it the thing is. `light`: how much darker it was drawn where the thing turns away, which is taken out
        again. `much`: how far it is trusted beside others, a number or a picture. `over`: it is finer than what lies there and takes its place, but for the broad
        colours. Returns the share seen by now."""
        from scipy import ndimage as I
        high = picture.shape[0]
        s = seen(self.points, *camera)
        z = depths(s[:, :2] * high, s[:, 2], self.faces, high)
        inner = I.distance_transform_edt(np.pad(cut & np.isfinite(z), 1, constant_values=not over))[1:-1, 1:-1]
        back = np.where(np.isfinite(z), z, 1e3)
        behind = back - I.minimum_filter(back, 7) > .03 * self.scale  # just beside a nearer edge, whose colours may have run over
        near = I.distance_transform_edt(inner <= inset, return_indices=True)[1]
        colours = picture.astype(np.float32)[near[0], near[1]]
        soft = np.stack([I.gaussian_filter(colours[..., k], self.broad * high / 1024) for k in range(3)], -1)
        q = seen(self.p, *camera)
        x, y = q[:, 0], q[:, 1]
        ix, iy = np.clip((x * high).astype(int), 0, high - 1), np.clip((y * high).astype(int), 0, high - 1)
        way = camera[0] - self.p
        way /= np.linalg.norm(way, axis=1, keepdims=True)
        face = (way * self.n).sum(1)
        weight = np.where((q[:, 2] < z[iy, ix] + .006 * self.scale) & (face > .15), np.clip((face - .15) / .85, 0, 1) ** 2, 0)
        weight *= much[iy, ix] if np.ndim(much) else much
        if over:  # the picture's own border is no outline of the thing
            weight *= np.clip(np.minimum(np.minimum(x, 1 - x), np.minimum(y, 1 - y)) / .06, 0, 1)
        weight = np.where((x > 0) & (x < 1) & (y > 0) & (y < 1), weight, 0)
        weight *= np.clip(inner[iy, ix] / 6, 0, 1) * np.where(behind[iy, ix], .2, 1)
        here = np.flatnonzero(weight > 1e-4)
        up = 1 / (1 - light + light * np.clip(self.n[here] @ camera[3], 0, 1))[:, None]
        take, broadly = sampled(colours, x[here], y[here]) * up, sampled(soft, x[here], y[here]) * up
        w = weight[here]
        if over:
            s = np.clip(w / .15, 0, 1)[:, None]
            self.fine[here] = self.fine[here] * (1 - s) + (take - broadly) * s
            self.best[here] = np.maximum(self.best[here], w)
            self.low[here] += .3 * (w ** .5)[:, None] * broadly
            self.total[here] += .3 * w ** .5
            return (self.best > .02).mean()
        self.low[here] += (w ** .5)[:, None] * broadly
        self.total[here] += w ** .5
        better = w > self.best[here]
        k = here[better]
        self.fine[k] = (take - broadly)[better]
        self.best[k] = w[better]
        return (self.best > .02).mean()

    def texture(self, under):
        """The colours by texel, over `under` where no view saw enough, and how surely each is known, 0 to 1."""
        share = np.clip(self.best / .12, 0, 1)[:, None]
        colour = self.low / np.maximum(self.total, 1e-9)[:, None] + self.fine
        out, sure = under.copy(), np.zeros((self.size, self.size), np.float32)
        out[self.j, self.i] = under[self.j, self.i] * (1 - share) + colour * share
        sure[self.j, self.i] = share[:, 0]
        return out, sure
