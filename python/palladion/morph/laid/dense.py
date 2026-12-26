"""Products and factors of full matrices, made of pieces of one size. The library that multiplies them shares a large one out among as many threads as it is given,
and rounds its last digits by where it cuts: the same drawings would be laid otherwise on another number of processors. A piece is too small to be shared out, and
what is multiplied here is so small as a whole that sharing it out would cost more than it saves."""

from __future__ import annotations

import numpy as np

#: OpenBLAS shares out what takes more multiplications than this.
MOST = 2 ** 18
#: How many rows and columns a piece of a product has, and how many numbers each of its is the sum of.
PIECE, LONG = 32, 224


def product(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """`a @ b`, of matrices or of stacks of them."""
    n, many, m = a.shape[-2], a.shape[-1], b.shape[-1]
    out = np.zeros((*np.broadcast_shapes(a.shape[:-2], b.shape[:-2]), n, m), np.result_type(a, b))
    rows = max(PIECE, PIECE * LONG // max(1, min(many, LONG)))
    for i in range(0, n, rows):
        for j in range(0, m, PIECE):
            for k in range(0, many, LONG):
                out[..., i:i + rows, j:j + PIECE] += a[..., i:i + rows, k:k + LONG] @ b[..., k:k + LONG, j:j + PIECE]
    return out


def smoothed(field: np.ndarray, wide: float, reach: float = 4.0) -> np.ndarray:
    """A field, or a stack of them, smoothed over so many squares (a bell curve, `reach` times as far to each side and no farther), with nothing round it."""
    far = int(reach * wide + .5)
    bell = np.exp(-.5 * (np.arange(-far, far + 1) / wide) ** 2)
    across = PIECE + 2 * far
    weights = np.zeros((PIECE, across), field.dtype)  # what each of some rows takes from those round them: the same for all such
    for i in range(PIECE):
        weights[i, i:i + 2 * far + 1] = bell / bell.sum()
    columns = max(1, MOST // weights.size)
    for _ in range(2):  # down, and then aside
        n, m = field.shape[-2:]
        padded = np.zeros((*field.shape[:-2], n + 2 * far, m), field.dtype)
        padded[..., far:far + n, :] = field
        out = np.empty(field.shape, field.dtype)
        for i in range(0, n, PIECE):
            rows = min(PIECE, n - i)
            for j in range(0, m, columns):
                out[..., i:i + rows, j:j + columns] = weights[:rows, :rows + 2 * far] @ padded[..., i:i + rows + 2 * far, j:j + columns]
        field = out.swapaxes(-1, -2)
    return field


def band_factor(row: np.ndarray, column: np.ndarray, value: np.ndarray, n: int, kind: type) -> np.ndarray:
    """The factor L of a symmetric matrix L L^T of n x n, more than 0 and with numbers near its diagonal only, of which the lower half is given. It is told as
    `scipy.linalg.cho_solve_banded` takes an upper one: row by row, each up to its diagonal. Raises `LinAlgError` where the matrix isn't more than 0."""
    from scipy.linalg import get_lapack_funcs

    s, wide = PIECE, int((row - column).max()) + 1
    below, blocks = -(-(wide - 1) // s), -(-n // s)  # so many pieces lie under one on the diagonal
    long = min(LONG, s * below)
    # a row is kept from its diagonal back, with nothing before that as far as a product reaches past the band, and nothing after it as far as a piece does
    before = s * (below + 2) + long
    high = before + s
    rows = np.zeros((s * (blocks + below), high), kind)
    rows[row, before + column - row] = value
    rows[np.arange(n, s * blocks), before] = 1
    flat, step = rows.reshape(-1), rows.itemsize
    factor, inverse = get_lapack_funcs(("potrf", "trtri"), dtype=kind)

    def pieces(c: int, many: int, across: int) -> np.ndarray:
        """So many pieces one under another from row `at` on, of the columns from c on."""
        return np.lib.stride_tricks.as_strided(flat[at * (high - 1) + before + c:], (many, s, across), (s * (high - 1) * step, (high - 1) * step, step))

    for at in range(0, s * blocks, s):
        to = pieces(at, below + 1, s)
        for back in range(0, min(wide - 1, at), LONG):  # what the columns before it take away
            left = pieces(at - back - long, min(below, (wide - 2 - back) // s + 1), long)
            to[:len(left)] -= left @ left[0].T
        low, wrong = factor(to[0], lower=True)
        if wrong:
            raise np.linalg.LinAlgError("not more than 0")
        to[0] = low
        if below:
            to[1:] = to[1:] @ inverse(low, lower=True)[0].T
    return np.asfortranarray(rows[:n, before - wide + 1:before + 1].T)
