"""The sum behind an outline that is a constant matrix times a few values that change (package.fbs `LinearPath`).

`linear_sum` gives the engine's bits (`cpp/eval` linear_path.h), so what the SDK computes of such an outline at an
instant is what a frame draws. The rule, for each coordinate by itself: over the terms in order and each one's columns
in order, a column whose value's coordinate is 0 is left out; the first product that is not left out begins the sum;
+0 where all are. In binary64, every product and every addition rounded by itself."""

from __future__ import annotations

from typing import Sequence

import numpy as np


def linear_sum(terms: Sequence[tuple[np.ndarray, np.ndarray]], rows: int) -> np.ndarray:
    """The points, rows x 2: each term a (rows x columns) matrix of float64 or float32 and its values, columns x 2."""
    out = np.zeros((rows, 2))
    for c in range(2):
        begun = False
        for matrix, values in terms:
            for k in range(matrix.shape[1]):
                v = float(values[k][c])
                if v == 0:
                    continue
                with np.errstate(all="ignore"):
                    x = matrix[:, k].astype(np.float64) * v
                    out[:, c] = out[:, c] + x if begun else x
                begun = True
    return out


def outline_columns(points: np.ndarray) -> np.ndarray:
    """An outline (n x 2) as two columns, its x and its y: under the values (1, 0), (0, 1) it is itself, and under
    (a, b), (c, d) the outline through that map of the plane."""
    return np.asarray(points, dtype=np.float64).reshape(-1, 2)


#: The values of `outline_columns` that leave the outline as it is.
AT_REST = ((1.0, 0.0), (0.0, 1.0))


def moving(columns: np.ndarray, values: Sequence[tuple]) -> list[tuple]:
    """The term of `columns` (float32) times the `values`, x and y of each, without the columns that move nothing, or none: a sleeve
    goes by few of a body's joints, and every column is gone through at every frame."""
    columns = np.asarray(columns, dtype=np.float32)
    used = np.flatnonzero(columns.any(0)) if len(values) else ()
    return [(np.ascontiguousarray(columns[:, used]), [values[k] for k in used])] if len(used) else []
