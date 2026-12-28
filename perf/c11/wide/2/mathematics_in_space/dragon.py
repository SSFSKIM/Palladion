"""The sheet that a strip leaves behind as it unfolds from a dragon curve on the floor to a straight line in the air."""
import numpy as np

FOLDS, R = 12, 2**-.5


class Dragon:
    """A strip `chord` long whose creases, the coarsest first, bend to `most` radians on the way down from `high` to the floor."""

    def __init__(self, chord=10, high=5.4, folds=FOLDS, over=1.7, most=np.radians(85), ratio=R, low=(.17, .5, .85)):
        self.chord, self.high, self.folds, self.over, self.most = chord, high, folds, over, most
        thick = ratio**np.arange(folds)
        thick[:len(low)] *= low                  # the last folds to open open nearly level, so that it has a back and no wall
        tops = np.r_[0, np.cumsum(thick)[:-1]]
        total = tops[-1] + over*thick[-1]
        self.tops, self.thick = high*tops/total, high*thick/total

    def bends(self, z):
        """Each level's crease angle where the strip is `z` high."""
        x = np.clip((self.high - z - self.tops)/(self.over*self.thick), 0, 1)
        bend = x*x*(3 - 2*x)
        bend[0] = np.sin(np.pi/2*x[0])          # the first crease opens at once, so the ridge is a ridge
        return self.most*bend

    def line(self, z, folds=None):
        """The strip at height `z`: its corners, 2**folds + 1 of them, x and y."""
        p = np.array([[-.5, 0.], [.5, 0.]])*self.chord
        for bend in self.bends(z)[:folds]:
            a, v = p[:-1], (p[1:] - p[:-1])/2
            side = np.where(np.arange(len(a)) % 2 == 0, 1., -1.)[:, None]*np.tan(bend/2)
            q = np.empty((2*len(p) - 1, 2))
            q[0::2], q[1::2] = p, a + v + side*np.c_[-v[:, 1], v[:, 0]]
            p = q
        return p

    def sheet(self, steps=26, across=256):
        """Corners, triangles, normals and (normal's x, normal's y, share of the strip) of the whole sheet. Each panel has its own
        corners, so that a fold is sharp; a wide one is cut into enough pieces that its twist stays smooth."""
        P, F, N, U, n = [], [], [], [], 0
        ends = [*self.tops[1:], self.high]
        for k, (top, end) in enumerate(zip(self.tops, ends)):
            m = max(5, steps - 2*k) if k < self.folds - 1 else 7
            zs = self.high - np.linspace(top, end, m + 1)
            rows = np.stack([np.c_[q := self.line(z, k + 1), np.full(len(q), z)] for z in zs])      # heights, corners, 3
            a, b = rows[:, :-1], rows[:, 1:]
            hop = 1e-4*self.thick[k]
            slope = np.stack([np.c_[(self.line(z + hop, k + 1) - self.line(z - hop, k + 1))/(2*hop), np.ones(2**(k + 1) + 1)] for z in np.clip(zs, hop, self.high - hop)])
            along = (b - a)/np.linalg.norm(b - a, axis=-1, keepdims=True)
            pieces = max(1, across >> (k + 1))
            w = np.linspace(0, 1, pieces + 1)[:, None]
            v = a[:, :, None]*(1 - w) + b[:, :, None]*w                                             # heights, panels, pieces, 3
            d = slope[:, :-1, None]*(1 - w) + slope[:, 1:, None]*w
            nn = np.cross(along[:, :, None], d)
            nn /= np.linalg.norm(nn, axis=-1, keepdims=True)
            c = v.shape[1]
            s = (np.arange(c)[:, None] + w[:, 0])/c
            i = n + np.arange(v.size//3).reshape(v.shape[:3])
            q = np.stack([i[:-1, :, :-1], i[:-1, :, 1:], i[1:, :, 1:], i[1:, :, :-1]], -1).reshape(-1, 4)
            P.append(v.reshape(-1, 3)); N.append(nn.reshape(-1, 3))
            U.append(np.c_[nn[..., :2].reshape(-1, 2), np.broadcast_to(s, v.shape[:3]).reshape(-1)])
            F.append(q[:, [0, 3, 2]]); F.append(q[:, [0, 2, 1]])
            n += len(P[-1])
        return np.concatenate(P), np.concatenate(F), np.concatenate(N), np.concatenate(U)


if __name__ == "__main__":
    d = Dragon()
    p, f, n, u = d.sheet()
    print(len(p), len(f), d.tops, d.thick, p.min(0), p.max(0))
    g = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
    print("winding agrees with normals:", (np.einsum("ij,ij->i", g, n[f[:, 0]]) > 0).mean())
