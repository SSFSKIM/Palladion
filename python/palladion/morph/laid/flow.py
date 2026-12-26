"""One steady flow over the plane, followed for half of the time from the one drawing and backwards from the other: so the way from the one to the
other never folds, and is undone by following it back."""

from __future__ import annotations

import functools

import numpy as np

#: How far a step goes at the most, against how far the flow goes before it is another one.
STRIDE = .3
#: A solution is found when what still has to be added to it is less than this, in squares: once added, far less is left.
CLOSE = 1e-3


def _between(at: np.ndarray, count: int) -> np.ndarray:
    """What each of so many numbers of a smooth (cubic) line counts at these places of it, a row for each place."""
    i = np.floor(at).astype(int)
    out = np.zeros((len(at), count))
    for k, w in enumerate(_four(at - i)):
        np.add.at(out, (np.arange(len(at)), np.clip(i + k - 1, 0, count - 1)), w)
    return out


def _four(u: np.ndarray) -> tuple:
    """What the four numbers round a place count there, that lies so far past the second of them."""
    return (1 - u) ** 3 / 6, (3 * u ** 3 - 6 * u ** 2 + 4) / 6, (-3 * u ** 3 + 3 * u ** 2 + 3 * u + 1) / 6, u ** 3 / 6


class Way:
    """How far every place goes in one flow in one time, told on so many squares of the side `cell` from `low` on and smooth between them. A steady flow's way
    is the way for half of the time gone twice: so it is followed for a small while only, and each time gone again."""

    def __init__(self, flow: Flow, time: float, low: float, cell: float, count: int):
        from scipy import ndimage

        self.low, self.cell, self.count = low, cell, count
        doubled = int(np.ceil(np.log2(flow._steps(time))))
        y, x = np.mgrid[:count, :count] * cell + low
        on = np.stack([x, y], -1).reshape(-1, 2)
        far = flow._step(on, time / 2 ** doubled) - on
        for more in range(doubled, -1, -1):
            self.d = np.stack([ndimage.spline_filter(d.reshape(count, count), order=3, mode="nearest") for d in far.T])
            if more:
                far = far + self(on + far)

    def __call__(self, places: np.ndarray) -> np.ndarray:
        from scipy import ndimage

        at = ((places - self.low) / self.cell).T[::-1]
        return np.stack([ndimage.map_coordinates(d, at, order=3, mode="nearest", prefilter=False) for d in self.d], 1)

    def on(self, x: np.ndarray, y: np.ndarray) -> np.ndarray:
        """At the crossings of these columns and rows: aside and up, each rows x columns."""
        return _between((y - self.low) / self.cell, self.count) @ self.d @ _between((x - self.low) / self.cell, self.count).T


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

    def _steps(self, time: float, stride: float = STRIDE) -> int:
        """How many steps to take, so that the way back is the way there: the more the flow changes from place to place."""
        steep = max(float(np.abs(np.diff(self.v, axis=d)).max()) for d in (1, 2)) / self.cell
        return 4 * int(min(max(1, np.ceil(abs(time) * steep / stride / 4)), 32))

    def _step(self, p: np.ndarray, h: float) -> np.ndarray:
        a = self(p)
        b = self(p + h / 2 * a)
        c = self(p + h / 2 * b)
        return p + h / 6 * (a + 2 * b + 2 * c + self(p + h * c))

    def go(self, places: np.ndarray, time: float, trail: bool = False, stride: float = STRIDE):
        """Where these are after this time; with `trail`, five places on the way, evenly in time. `stride`: longer steps, where a hundredth of a square is enough."""
        steps = self._steps(time, stride)
        p = np.array(places, float)
        on = [p]
        for k in range(steps):
            p = self._step(p, time / steps)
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

        n, column, value = len(trails[0]), [], []
        for places, much in zip(trails, weights):
            at = (places - self.low) / self.cell
            i = np.floor(at).astype(int)
            b = np.stack(_four(at - i), 1)
            x, y = (np.clip(i[:, d, None] + np.arange(-1, 3), 0, self.count - 1) for d in (0, 1))
            column.append((y[:, :, None] * self.count + x[:, None]).reshape(n, 16))
            value.append((b[:, :, None, 1] * b[:, None, :, 0]).reshape(n, 16) * much)
        many = 16 * len(trails)
        out = sparse.csr_matrix((np.concatenate(value, 1).ravel(), np.concatenate(column, 1).ravel(), np.arange(n + 1) * many), (n, self.count ** 2))
        out.sum_duplicates()
        return out

    def _stiff(self, bend: float, pull: float):
        """What it costs to bend, and to pull apart or turn."""
        bent, pulled, one = _costs(self.count)
        return bend * bent + pull * pulled + 1e-9 * one

    def fit(self, first: np.ndarray, second: np.ndarray, count: np.ndarray, bend: float, pull: float, often: int = 4) -> None:
        """Makes these places of the first and of the second meet halfway, as far as that is worth its bending. `count`: how much each pair counts, or how
        much each way, 2 x 2 for each."""
        from scipy import sparse

        E, solver, now = self._stiff(bend, pull), _Solver(2 if np.ndim(count) == 3 else 1), self.v.reshape(2, -1).T
        weights = np.array([.5, 1, 1, 1, .5]) / 8
        for _ in range(often):
            one, two = self.go(first, .5, trail=True), self.go(second, -.5, trail=True)
            A = self._shares([*one, *two], np.r_[weights, weights])
            want = A @ now + (two[-1] - one[-1])
            if np.ndim(count) == 3:
                part = lambda i, j: A.T.multiply(count[:, i, j]).tocsr() @ A  # noqa: E731
                xy = part(0, 1)
                N = sparse.bmat([[part(0, 0) + E, xy], [xy, part(1, 1) + E]]).tocsr()
                rhs = np.concatenate([A.T @ (count[:, i] * want).sum(1) for i in (0, 1)])
                now = solver.solve(N, rhs[:, None], now.T.reshape(-1, 1)).reshape(2, -1).T
            else:
                Aw = A.T.multiply(count).tocsr()
                now = solver.solve(Aw @ A + E, Aw @ want, now)
            self.v = now.T.reshape(2, self.count, self.count)

    def settle(self, near: np.ndarray, ease: float):
        """For what is left between the two in the end, near some places only: gives a way to add to the flow, places halfway, what is to be added there and
        how much each counts. All that is added is as stiff as `ease`."""
        from scipy import ndimage

        on = np.zeros((self.count, self.count), bool)
        x, y = np.clip(np.round((near - self.low) / self.cell).astype(int), 0, self.count - 1).T
        on[y, x] = True
        on = np.nonzero(ndimage.binary_dilation(on, iterations=6).ravel())[0]
        stiff, added, solver = self._stiff(ease, ease)[on][:, on], np.zeros((len(on), 2)), _Solver()

        def add(places: np.ndarray, more: np.ndarray, count: np.ndarray) -> None:
            nonlocal added
            A = self._shares([places], np.ones(1))[:, on]
            Aw = A.T.multiply(count).tocsr()
            to = solver.solve(Aw @ A + stiff, Aw @ (A @ added + more), added)
            self.v.reshape(2, -1)[:, on] += (to - added).T
            added = to

        return add


@functools.lru_cache(4)
def _costs(n: int) -> tuple:
    """What it costs n x n numbers of a flow to bend, what to be pulled apart or turned, and to be at all: sparse matrices."""
    from scipy import sparse

    one = sparse.identity(n, format="csr")
    d1 = sparse.diags([-1.0, 1.0], [0, 1], (n - 1, n), format="csr")
    d2 = sparse.diags([1.0, -2.0, 1.0], [0, 1, 2], (n - 2, n), format="csr")
    square = lambda m: (m.T @ m).tocsr()  # noqa: E731
    return (square(sparse.kron(one, d2)) + square(sparse.kron(d2, one)) + 2 * square(sparse.kron(d1, d1)),
            square(sparse.kron(one, d1)) + square(sparse.kron(d1, one)), sparse.identity(n * n, format="csr"))


class _Solver:
    """Solves one after the other what is nearly the same: symmetric matrices, more than 0. The factors of one, in half as many digits, serve the next ones
    too: what they leave is solved again (conjugate gradients) until nothing is left that counts, and a new one is factored where that takes long.
    `each`: how many numbers there are for each place, the first of all places before the second."""

    def __init__(self, each: int = 1):
        self.each, self.factors = each, None

    def solve(self, N, rhs: np.ndarray, x: np.ndarray) -> np.ndarray:
        """`x`: where to begin; it and `rhs` have a column for each that is asked for."""
        from scipy.sparse.linalg import spsolve

        if self.factors is not None and (found := self._corrected(N, rhs, x, 8)) is not None:
            return found
        for kind in (np.float32, float):
            if self._factor(N, kind) and (found := self._corrected(N, rhs, x, 40)) is not None:
                return found
        self.factors = None
        return spsolve(N.tocsc(), rhs).reshape(rhs.shape)

    def _factor(self, N, kind: type) -> bool:
        from scipy.linalg import LinAlgError, cholesky_banded
        from scipy.sparse.csgraph import reverse_cuthill_mckee

        n, many = N.shape[0] // self.each, self.each  # what belongs to one place stays beside each other
        one = reverse_cuthill_mckee(N[:n, :n].tocsr(), symmetric_mode=True)
        self.order = (one[:, None] + n * np.arange(many)).ravel()
        place = np.empty(len(self.order), int)
        place[self.order] = np.arange(len(place))
        N = N.tocoo()
        r, c = place[N.row], place[N.col]
        low = r >= c
        r, c = r[low], c[low]
        band = np.zeros((int((r - c).max()) + 1, len(place)), kind, order="F")
        band[r - c, c] = N.data[low]
        try:
            self.factors = cholesky_banded(band, overwrite_ab=True, lower=True, check_finite=False)
        except LinAlgError:
            self.factors = None
        return self.factors is not None

    def _by(self, r: np.ndarray) -> np.ndarray:
        from scipy.linalg import cho_solve_banded

        out = np.empty(r.shape)
        out[self.order] = cho_solve_banded((self.factors, True), r[self.order].astype(self.factors.dtype), overwrite_b=True, check_finite=False)
        return out

    def _corrected(self, N, rhs: np.ndarray, x: np.ndarray, often: int) -> np.ndarray | None:
        r = rhs - N @ x
        p = z = self._by(r)
        much = (r * z).sum(0)
        for _ in range(often):
            if np.abs(z).max() < CLOSE:
                return x + z
            Np = N @ p
            a = much / np.maximum((p * Np).sum(0), 1e-300)
            x, r = x + a * p, r - a * Np
            z = self._by(r)
            before, much = much, (r * z).sum(0)
            p = z + much / np.maximum(before, 1e-300) * p
        return None
