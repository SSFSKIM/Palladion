"""One steady flow over the plane, followed for half of the time from the one drawing and backwards from the other: so the way from the one to the
other never folds, and is undone by following it back."""

from __future__ import annotations

import numpy as np

#: How far a step goes at the most, against how far the flow goes before it is another one.
STRIDE = .3


class Flow:
    """How fast a place moves and where to, on squares of the side `cell` from `low` on, smooth between them (cubic). In time 1 it takes the first drawing's
    places to the second's."""

    def __init__(self, low: float, cell: float, count: int):
        self.low, self.cell, self.count = low, cell, count
        self.v = np.zeros((2, count, count))

    def __call__(self, places: np.ndarray) -> np.ndarray:
        from scipy import ndimage

        at = ((places - self.low) / self.cell).T[::-1]
        return np.stack([ndimage.map_coordinates(v, at, order=3, mode="nearest", prefilter=False) for v in self.v], 1)

    def _steps(self, time: float) -> int:
        """How many steps to take, so that the way back is the way there: the more the flow changes from place to place."""
        steep = max(float(np.abs(np.diff(self.v, axis=d)).max()) for d in (1, 2)) / self.cell
        return 4 * int(min(max(1, np.ceil(abs(time) * steep / STRIDE / 4)), 32))

    def go(self, places: np.ndarray, time: float, trail: bool = False):
        """Where these are after this time; with `trail`, five places on the way, evenly in time."""
        steps = self._steps(time)
        p, h = np.array(places, float), time / steps
        on = [p]
        for k in range(steps):
            a = self(p)
            b = self(p + h / 2 * a)
            c = self(p + h / 2 * b)
            p = p + h / 6 * (a + 2 * b + 2 * c + self(p + h * c))
            if (k + 1) % (steps // 4) == 0:
                on.append(p)
        return on if trail else p

    def finer(self, cell: float, count: int, low: float) -> Flow:
        """The same flow told on smaller squares."""
        from scipy import ndimage

        out = Flow(low, cell, count)
        y, x = np.mgrid[:count, :count] * cell + low
        values = self(np.stack([x, y], -1).reshape(-1, 2))
        out.v = np.stack([ndimage.spline_filter(v.reshape(count, count), order=3, mode="nearest") for v in values.T])
        return out

    # -- finding it --------------------------------------------------------------------------------

    def _shares(self, trails: list, weights: np.ndarray):
        """What each number of the flow adds to the mean over these places of each row, a sparse matrix. `trails`: places, as many in each."""
        from scipy import sparse

        n, row, column, value = len(trails[0]), [], [], []
        for places, much in zip(trails, weights):
            at = (places - self.low) / self.cell
            i = np.floor(at).astype(int)
            u = at - i
            b = np.stack([(1 - u) ** 3, 3 * u ** 3 - 6 * u ** 2 + 4, -3 * u ** 3 + 3 * u ** 2 + 3 * u + 1, u ** 3], 1) / 6
            x, y = (np.clip(i[:, d, None] + np.arange(-1, 3), 0, self.count - 1) for d in (0, 1))
            row.append(np.repeat(np.arange(n), 16))
            column.append((y[:, :, None] * self.count + x[:, None]).ravel())
            value.append((b[:, :, None, 1] * b[:, None, :, 0]).ravel() * much)
        return sparse.csr_matrix((np.concatenate(value), (np.concatenate(row), np.concatenate(column))), (n, self.count ** 2))

    def _stiff(self, bend: float, pull: float):
        """What it costs to bend, and to pull apart or turn."""
        from scipy import sparse

        n = self.count
        one = sparse.identity(n, format="csr")
        d1 = sparse.diags([-1.0, 1.0], [0, 1], (n - 1, n), format="csr")
        d2 = sparse.diags([1.0, -2.0, 1.0], [0, 1, 2], (n - 2, n), format="csr")
        square = lambda m: m.T @ m  # noqa: E731
        return (bend * (square(sparse.kron(one, d2)) + square(sparse.kron(d2, one)) + 2 * square(sparse.kron(d1, d1)))
                + pull * (square(sparse.kron(one, d1)) + square(sparse.kron(d1, one))) + 1e-9 * sparse.identity(n * n)).tocsr()

    def fit(self, first: np.ndarray, second: np.ndarray, count: np.ndarray, bend: float, pull: float, often: int = 4) -> None:
        """Makes these places of the first and of the second meet halfway, as far as that is worth its bending. `count`: how much each pair counts, or how
        much each way, 2 x 2 for each."""
        from scipy import sparse
        from scipy.sparse.linalg import splu

        E, n = self._stiff(bend, pull), self.count ** 2
        weights = np.array([.5, 1, 1, 1, .5]) / 8
        for _ in range(often):
            one, two = self.go(first, .5, trail=True), self.go(second, -.5, trail=True)
            A = self._shares(one + two, np.r_[weights, weights])
            want = A @ self.v.reshape(2, -1).T + (two[-1] - one[-1])
            if np.ndim(count) == 3:
                part = lambda i, j: A.T.multiply(count[:, i, j]).tocsr() @ A  # noqa: E731
                xy = part(0, 1)
                N = sparse.bmat([[part(0, 0) + E, xy], [xy, part(1, 1) + E]]).tocsc()
                rhs = np.concatenate([A.T @ (count[:, i] * want).sum(1) for i in (0, 1)])
                self.v = _solved(splu, N, rhs).reshape(2, self.count, self.count)
            else:
                Aw = A.T.multiply(count).tocsr()
                self.v = _solved(splu, (Aw @ A + E).tocsc(), Aw @ want).T.reshape(2, self.count, self.count)

    def settle(self, near: np.ndarray, ease: float):
        """For what is left between the two in the end, near some places only: gives a way to add to the flow, places halfway, what is to be added there and
        how much each counts. All that is added is as stiff as `ease`."""
        from scipy import ndimage
        from scipy.sparse.linalg import splu

        on = np.zeros((self.count, self.count), bool)
        x, y = np.clip(np.round((near - self.low) / self.cell).astype(int), 0, self.count - 1).T
        on[y, x] = True
        on = np.nonzero(ndimage.binary_dilation(on, iterations=6).ravel())[0]
        stiff, added = self._stiff(ease, ease)[on][:, on], np.zeros((len(on), 2))

        def add(places: np.ndarray, more: np.ndarray, count: np.ndarray) -> None:
            nonlocal added
            A = self._shares([places], np.ones(1))[:, on]
            Aw = A.T.multiply(count).tocsr()
            to = _solved(splu, (Aw @ A + stiff).tocsc(), Aw @ (A @ added + more))
            self.v.reshape(2, -1)[:, on] += (to - added).T
            added = to

        return add


def _solved(splu, N, rhs: np.ndarray) -> np.ndarray:
    return splu(N, permc_spec="MMD_AT_PLUS_A", diag_pivot_thresh=0.0, options={"SymmetricMode": True}).solve(rhs)
