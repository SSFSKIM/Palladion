"""How the lids of an eye move: the skin next to the rim turns about the line from corner to corner, and where it comes before the open eye it lies on
the ball. So a shut lid's edge meets the other one all along, whatever the eye's form, without a fold, and the ball's clear front stays under it."""
import numpy as np
from scipy.ndimage import gaussian_filter1d

ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731


def bulge(x, look):
    """How far the clear front stands over the ball, in its size, `x` from the middle of its look (`people.eyeball`)."""
    k = np.clip(1 - x / (look * 1.35), 0, 1)
    return .10 * k * k * (3 - 2 * k)


class Lid:
    """`up, low`: the rims, from the outer corner to the inner one; `c, r`: the ball; `look`: how wide its iris is; `brow`: points of the brow's lower
    edge, over which nothing moves; `meet`: how far the lower lid comes to meet the upper one."""

    def __init__(self, up, low, c, r, look, brow, meet=.12):
        self.c, self.r, self.look = c, r, look
        a = (up[-1] + low[-1] - up[0] - low[0]) / 2
        self.a = a / np.linalg.norm(a)
        f = np.array([0, -1.0, 0])
        f = f - self.a * (self.a @ f)
        self.f = f / np.linalg.norm(f)
        u = np.array([0, 0, 1.0])
        u = u - self.a * (self.a @ u) - self.f * (self.f @ u)
        self.u = u / np.linalg.norm(u)
        self.ends = (0.0, 1.0)
        ends = [np.mean([self.polar(x[[k]])[0][0] for x in (up, low)]) for k in (0, -1)]
        self.ends = ends[0], ends[1] - ends[0]
        self.t = np.linspace(-.35, 1.35, 86)
        rims = []
        for line in (up, low):
            t, h, rho = self.polar(line)
            t = np.maximum.accumulate(t)
            rims.append((np.interp(self.t, t, h), np.interp(self.t, t, rho)))
        (self.hu, self.ru), (self.hl, self.rl) = rims
        inside = (self.t > 0) & (self.t < 1)
        gap = np.where(inside, np.maximum(self.hu - self.hl, 0), 0)
        self.hl = np.where(inside, self.hl, self.hu)
        self.hm = np.minimum(np.where(inside, gaussian_filter1d(self.hl + meet * gap, 1.2), self.hu), self.hu)
        t, h, rho = self.polar(brow)
        o = np.argsort(t)
        far = np.interp(self.t, t[o], self._from(t, h, rho, self.hu, self.ru)[o])
        self.high = gaussian_filter1d(np.clip(.8 * far, .25 * r, .8 * r), 3)  # how much of the skin over the rim goes along

    def polar(self, X):
        """How far along from corner to corner, 0 to 1, how high (an angle) and how far from the line between them."""
        v = X - self.c
        y, z = v @ self.f, v @ self.u
        return (v @ self.a - self.ends[0]) / self.ends[1], np.arctan2(z, y), np.hypot(y, z)

    def _from(self, t, h, rho, hr, rr):
        """How far places are from a rim, across."""
        hr, rr = np.interp(t, self.t, hr), np.interp(t, self.t, rr)
        return np.hypot(rho * np.cos(h) - rr * np.cos(hr), rho * np.sin(h) - rr * np.sin(hr))

    def moved(self, X, a, least, lining, lower=1.0):
        """Points of the skin as the lid is `a` shut (below 0: wider open). `least`: how far from the ball's middle each stays, in its size; `lining`:
        which are on a lid's inner side."""
        r = self.r
        t, h, rho = self.polar(X)
        at = lambda V: np.interp(t, self.t, V)  # noqa: E731
        hu, hl, hm = at(self.hu), at(self.hl), at(self.hm)
        low = h < (hu + hl) / 2
        x = np.clip((self._from(t, h, rho, self.hu, self.ru) / at(self.high) - .05) / .95, 0, 1)
        f = np.where(low, 1 - ease(self._from(t, h, rho, self.hl, self.rl) / (.8 * r)), 1 - .4 * x - .6 * ease(x))
        f = np.maximum(f, lining * (np.abs(np.where(low, hl - h, h - hu)) < .6))  # that goes with the edge that it hangs on
        f = f * ease((2.8 * r - np.linalg.norm(X - self.c, axis=1)) / (.5 * r))
        new = h - a * f * np.where(low, lower * (hl - hm), hu - hm)
        s = self.ends[0] + t * self.ends[1]
        # Over what was open it lies on the ball, and on its clear front wherever the eye looks.
        side = np.arccos(np.clip(-(rho * np.cos(new) * self.f[1] + s * self.a[1] + rho * np.sin(new) * self.u[1]) / np.hypot(rho, s), -1, 1))
        k = least + (bulge(np.maximum(side - .22, 0), self.look) + .006) * (least > .99) * (1 - lining) * ~low
        on = np.sqrt(np.maximum((k * r) ** 2 - s ** 2, 0))
        out = rho + (np.maximum(on, at(self.ru) + .006 * r) - rho) * ease((hu - new) / .35) * ease((h - new) / .12) * ~low * (1 - lining)
        k = np.minimum(k, np.hypot(rho, s) / r + 3 * np.abs(new - h))  # what hardly moves keeps as near as it was
        keep = np.sqrt(np.maximum((k * r) ** 2 - s ** 2, 0))
        out = out + np.maximum(keep - out, 0) * ease(np.abs(a) / .3) * ease(f / .12) * (np.cos(new) > 0)
        Y = self.c + s[:, None] * self.a + (out * np.cos(new))[:, None] * self.f + (out * np.sin(new))[:, None] * self.u
        return np.where((f > 1e-4)[:, None], Y, X)
