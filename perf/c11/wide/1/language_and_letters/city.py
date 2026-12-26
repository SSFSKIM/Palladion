"""The city: blocks of stone on a plan of whole units round the slab, a sign on the top of each. One mesh."""

import numpy as np

from signs import ACROSS, NAMES

SLAB = (6.0, 4.0)
DEEP = -1.6


def plan(rng, half=230, near=-14, far=210):
    """Rectangles (x0, y0, wide, deep) that fill the ground, the slab's place left free."""
    ox, oy = -3.0 - half, -2.0 + near
    taken = np.zeros((2 * half + 6, far - near), bool)
    hx, hy = half, -near
    taken[hx:hx + 6, hy:hy + 4] = True
    sizes = [(1, 1), (2, 2), (2, 1), (1, 2), (3, 2), (2, 3), (3, 3)]
    odds = np.array([.14, .42, .12, .10, .10, .06, .06])
    out = []
    for j in range(taken.shape[1]):
        for i in range(taken.shape[0]):
            if taken[i, j]:
                continue
            y = oy + j
            if abs(ox + i + .20 * max(y, 0)) > 11 + .98 * max(y + 13, 0):
                continue
            if y > 70 and rng.random() < .75 and i + 4 <= taken.shape[0] and j + 4 <= taken.shape[1] and not taken[i:i + 4, j:j + 4].any():
                taken[i:i + 4, j:j + 4] = True
                out.append((ox + i, y, 4, 4))
                continue
            fit = [k for k, (w, d) in enumerate(sizes) if i + w <= taken.shape[0] and j + d <= taken.shape[1] and not taken[i:i + w, j:j + d].any()]
            w, d = sizes[rng.choice(fit, p=odds[fit] / odds[fit].sum())]
            taken[i:i + w, j:j + d] = True
            out.append((ox + i, y, w, d))
    return out


def outline(x0, y0, x1, y1, r, k):
    """A rectangle's outline with round corners, counter-clockwise, and which way each point faces."""
    p, n = [], []
    for cx, cy, a in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for t in np.radians(np.linspace(a, a + 90, k + 1)):
            p.append((cx + r * np.cos(t), cy + r * np.sin(t)))
            n.append((np.cos(t), np.sin(t)))
    return np.array(p), np.array(n)


class Mason:
    def __init__(self):
        self.p, self.n, self.uv, self.f, self.count = [], [], [], [], 0

    def put(self, p, n, uv, f):
        p = np.asarray(p, float)
        self.p.append(p)
        self.n.append(np.broadcast_to(n, p.shape))
        self.uv.append(np.broadcast_to(uv, (len(p), 2)))
        self.f.append(np.asarray(f) + self.count)
        self.count += len(p)

    def block(self, x0, y0, x1, y1, top, edge, corner, k, sign=None, size=0.0, bottom=DEEP):
        ring, out = outline(x0, y0, x1, y1, corner, k)
        m = len(ring)
        inner = ring - edge * out
        a = np.arange(m)
        b = (a + 1) % m
        flat = np.column_stack([out, np.zeros(m)])
        # The round edge, in two steps, and the wall under it.
        c = np.sqrt(.5)
        rows = [(inner, top, 0.0, 1.0), (ring - edge * (1 - c) * out, top - edge * (1 - c), c, c), (ring, top - edge, 1.0, 0.0), (ring, bottom, 1.0, 0.0)]
        p = np.vstack([np.column_stack([q, np.full(m, z)]) for q, z, _, _ in rows])
        n = np.vstack([flat * s + np.array([0, 0, u]) for _, _, s, u in rows])
        f = np.vstack([np.vstack([np.column_stack([i * m + a, (i + 1) * m + a, (i + 1) * m + b]), np.column_stack([i * m + a, (i + 1) * m + b, i * m + b])]) for i in range(3)])
        self.put(p, n, (-1., -1.), f)
        up = (0., 0., 1.)
        if sign is None:
            mid = np.array([[(x0 + x1) / 2, (y0 + y1) / 2, top]])
            self.put(np.vstack([np.column_stack([inner, np.full(m, top)]), mid]), up, (-1., -1.), np.column_stack([a, b, np.full(m, m)]))
            return
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        q = np.array([(cx + s * size, cy + t * size) for s, t in ((1, -1), (1, 1), (-1, 1), (-1, -1))])
        r, col = divmod(sign, ACROSS)
        uv = (np.array([(1, 1), (1, 0), (0, 0), (0, 1)]) * .998 + .001 + (col, r)) / ACROSS
        self.put(np.column_stack([q, np.full(4, top)]), up, uv, [(0, 1, 2), (0, 2, 3)])
        w = k + 1  # points of the outline a corner has
        faces = []
        for s in range(4):  # from each corner of the square to its part of the outline, and across to the next
            for t in range(k):
                faces.append((s * w + t, s * w + t + 1, m + s))
            end, nxt = s * w + k, ((s + 1) % 4) * w
            faces += [(end, nxt, m + (s + 1) % 4), (end, m + (s + 1) % 4, m + s)]
        self.put(np.vstack([np.column_stack([inner, np.full(m, top)]), np.column_stack([q, np.full(4, top)])]), up, (-1., -1.), faces)

    def made(self):
        return np.vstack(self.p), np.vstack(self.f), np.vstack(self.n), np.vstack(self.uv)


def slab():
    m = Mason()
    w, d = SLAB
    m.block(-w / 2 + .05, -d / 2 + .05, w / 2 - .05, d / 2 - .05, 0.0, .05, .07, 4)
    return m.made()


def city(seed=5):
    rng = np.random.default_rng(seed)
    m = Mason()
    last = [[] for _ in NAMES]

    def choose(cx, cy):
        """One of the signs that stand farthest from here so far."""
        far = np.array([min((abs(cx - a) + abs(cy - b) for a, b in at[-40:]), default=99) for at in last]) + rng.uniform(0, 3, len(NAMES))
        k = int(rng.choice(np.argsort(-far)[:8]))
        last[k].append((cx, cy))
        return k

    for x, y, w, d in plan(rng):
        cx, cy = x + w / 2, y + d / 2
        away = np.hypot(cx, cy)
        low, tall = -.45, .32 + .55 * np.clip((away - 8) / 30, 0, 1)
        top = -.10 + rng.uniform(low, 0) if away < 7 else -.25 + rng.uniform(low, tall)
        gap, near = .055, away < 24
        up = away > 30 and y > 14 and w <= 2 and rng.random() < .035 + .055 * min(away / 90, 1)
        if up:                                           # a stone that stands, with signs one under another
            top += w * (.35 + .95 * rng.integers(1, 2 + min(int(away / 22), 5)) * rng.uniform(.9, 1.1)) * (1.5 if w < 2 else 1)
            top = min(top, 3.6 + away / 26)
            z, half = top - .54 * w, .40 * w
            while z > .2:
                r, col = divmod(choose(cx + z, cy), ACROSS)
                uv = (np.array([(0, 1), (1, 1), (1, 0), (0, 0)]) * .998 + .001 + (col, r)) / ACROSS
                m.put([(cx + s * half, y + gap - .002, z + t * half) for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))], (0., -1., 0.), uv, [(0, 1, 2), (0, 2, 3)])
                z -= .92 * w
        m.block(x + gap, y + gap, x + w - gap, y + d - gap, top, .035 if near else .03, .05, 2 if near else 1, choose(cx, cy), .40 * min(w, d))
    m.put([(-900, 200, -.8), (900, 200, -.8), (900, 895, -.8), (-900, 895, -.8)], (0., 0., 1.), (-1., -1.), [(0, 1, 2), (0, 2, 3)])
    return m.made()


if __name__ == "__main__":
    p, f, n, uv = city()
    print(len(p), len(f))
