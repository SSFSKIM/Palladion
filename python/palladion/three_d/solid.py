"""What a mesh is on the outside, whatever it is made of within: its form filled into small cells, and a clean skin about those. A mesh that came out of a machine or a scan
has walls inside, scraps, seams and pieces that go through one another; of its cells it doesn't matter."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np


@dataclass
class Cells:
    """A box of cells, `size` metres each: the middle of the first is at `low`."""

    low: np.ndarray
    size: float
    shape: tuple[int, int, int]

    @classmethod
    def about(cls, points: np.ndarray, size: float, room: int = 4) -> Cells:
        low = points.min(0) - room * size
        return cls(low, size, tuple(int(n) for n in np.ceil((points.max(0) - low) / size).astype(int) + room + 1))

    def of(self, p: np.ndarray) -> np.ndarray:
        """The cells that places lie in, the nearest where they lie in none."""
        k = self.low.size - p.shape[-1]
        return np.clip(np.rint((p - self.low[: 3 - k]) / self.size).astype(np.int64), 0, np.array(self.shape[: 3 - k]) - 1)

    def heights(self) -> np.ndarray:
        return self.low[2] + self.size * np.arange(self.shape[2])


def drawn(cells: Cells, line: np.ndarray) -> np.ndarray:
    """The cells of one level that lines there go through, n x 2 x 2."""
    out = np.zeros(cells.shape[:2], bool)
    if len(line):
        way = line[:, 1] - line[:, 0]
        n = np.maximum(np.ceil(np.linalg.norm(way, axis=1) / (.5 * cells.size)).astype(int), 1) + 1
        whose = np.repeat(np.arange(len(line)), n)
        t = (np.arange(len(whose)) - np.repeat(np.cumsum(n) - n, n)) / (n[whose] - 1)
        i = cells.of(line[whose, 0] + t[:, None] * way[whose])
        out[i[:, 0], i[:, 1]] = True
    return out


def swept(cells: Cells, a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """The cells that the straight ways between places go through, one from each of `a` to that of `b`."""
    out = np.zeros(cells.shape, bool)
    way = b - a
    n = np.maximum(np.ceil(np.linalg.norm(way, axis=1) / (.7 * cells.size)).astype(int), 1) + 1
    for k in range(0, len(a), 20000):
        m = n[k : k + 20000]
        whose = np.repeat(np.arange(len(m)), m)
        t = (np.arange(len(whose)) - np.repeat(np.cumsum(m) - m, m)) / (m[whose] - 1)
        i = cells.of(a[k + whose] + t[:, None] * way[k + whose])
        out[i[:, 0], i[:, 1], i[:, 2]] = True
    return out


def ball(r: float) -> np.ndarray:
    n = int(np.floor(r))
    i = np.stack(np.meshgrid(*[np.arange(-n, n + 1)] * 3, indexing="ij"), -1)
    return (i**2).sum(-1) <= r * r + 1e-9


def opened(filled: np.ndarray, r: float) -> np.ndarray:
    """Without what is thinner than twice `r` cells."""
    from scipy import ndimage

    return ndimage.distance_transform_edt(~(ndimage.distance_transform_edt(filled) > r)) <= r


def skin(cells: Cells, filled: np.ndarray, soft: float = 1.0) -> tuple[np.ndarray, np.ndarray]:
    """The skin about what is filled: one point in each cell that it goes through, all its triangles facing out."""
    from scipy import ndimage

    f = ndimage.gaussian_filter(filled.astype(np.float32), soft) - .5
    f[f == 0] = -1e-6
    f[[0, -1]] = f[:, [0, -1]] = f[:, :, [0, -1]] = -.5
    up = f > 0
    total, many = np.zeros((*(n - 1 for n in f.shape), 3), np.float32), np.zeros([n - 1 for n in f.shape], np.int8)
    crossed = []
    for axis in range(3):
        u, v = [k for k in range(3) if k != axis]
        a = np.moveaxis(f, axis, 0)
        i = np.stack(np.nonzero((a[:-1] > 0) != (a[1:] > 0)), 1)
        x, y = a[tuple(i.T)], a[tuple((i + (1, 0, 0)).T)]
        order = [axis, *[k for k in range(3) if k != axis]]
        cell = np.empty_like(i)
        cell[:, order] = i  # the lower end of the edge
        at = cell.astype(np.float32)
        at[:, axis] += x / (x - y)
        crossed.append((axis, u, v, cell, x > 0))
        for du in (0, 1):
            for dv in (0, 1):
                c = cell.copy()
                c[:, u] -= du
                c[:, v] -= dv
                np.add.at(total, tuple(c.T), at)
                np.add.at(many, tuple(c.T), 1)
    there = many > 0
    number = np.cumsum(there.reshape(-1)).reshape(there.shape) - 1
    P = cells.low + cells.size * (total[there] / many[there][:, None])
    faces = []
    for axis, u, v, cell, out in crossed:
        def at(du, dv, cell=cell, u=u, v=v):
            c = cell.copy()
            c[:, u] -= du
            c[:, v] -= dv
            return number[tuple(c.T)]
        q = np.stack([at(0, 0), at(1, 0), at(1, 1), at(0, 1)], 1)
        turn = out ^ (axis == 1)  # the quad's own way is along the axis for x and z and against it for y
        q[~turn] = q[~turn][:, ::-1]
        faces += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
    return P.astype(float), np.concatenate(faces)


def neighbours(faces: np.ndarray, n: int):
    """How the points of a mesh hang together, as a matrix that gives the middle of each one's neighbours."""
    from scipy.sparse import csr_matrix

    a, b = np.concatenate([faces, np.roll(faces, -1, 1)]).reshape(-1), np.concatenate([np.roll(faces, -1, 1), faces]).reshape(-1)
    M = csr_matrix((np.ones(len(a)), (a, b)), (n, n))
    M.data[:] = 1
    return M.multiply(1 / np.maximum(np.asarray(M.sum(1)), 1)).tocsr()


def trimmed(P: np.ndarray, F: np.ndarray, off: np.ndarray, at: float) -> tuple[np.ndarray, np.ndarray]:
    """What of a mesh has less than `at` of a number that each of its points has, cut through the triangles that have both."""
    from .even import edges_of

    keep = off < at
    E, of, _ = edges_of(F, len(P))
    cut = keep[E[:, 0]] != keep[E[:, 1]]
    a, b = E[cut].T
    t = np.clip((at - off[a]) / np.where(off[b] == off[a], 1, off[b] - off[a]), .02, .98)
    new = np.full(len(E), -1)
    new[cut] = len(P) + np.arange(int(cut.sum()))
    Q = np.concatenate([P, P[a] + t[:, None] * (P[b] - P[a])])
    many = keep[F].sum(1)
    out = [F[many == 3]]
    for k, one in ((1, True), (2, False)):
        f = np.flatnonzero(many == k)
        j = (keep[F[f]] == one).argmax(1)
        x, y, z = (F[f, (j + i) % 3] for i in range(3))
        xy, zx = new[of[f, j]], new[of[f, (j + 2) % 3]]
        out += [np.stack([x, xy, zx], 1)] if one else [np.stack([xy, y, z], 1), np.stack([xy, z, zx], 1)]
    F = np.concatenate(out)
    used, F = np.unique(F, return_inverse=True)
    return Q[used], F.reshape(-1, 3)
