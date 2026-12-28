"""`curves`: the slopes at the samples by the words of common.fbs SamplesBetween.Curve, against a plain writing of them."""

import itertools
import math

import numpy as np
import pytest

from palladion import expr as X
from palladion.expr import curves

NAN = math.nan


def slope(e2, e1, s1, s2) -> float:
    """Of one sample by the steps round it, None where there is none."""
    if e1 is None or s1 is None:
        return e1 or s1 or 0.0
    left, right = abs(e1), abs(s1)
    if e2 is not None and (e2 < 0 < s1 or s1 < 0 < e2):
        left = max(left, abs(e2))
    if s2 is not None and (s2 < 0 < e1 or e1 < 0 < s2):
        right = max(right, abs(s2))
    most = 3 * min(left, right)
    return max(-most, min(most, (e1 + s1) / 2))


def slopes(row) -> list[float]:
    """Of a row between two ends that are held."""
    step = [None, None, *(b - a if math.isfinite(a) and math.isfinite(b) else None for a, b in itertools.pairwise(row)), None, None]
    return [slope(*step[i:i + 4]) if math.isfinite(v) else NAN for i, v in enumerate(row)]


def test_every_row_of_a_few_small_numbers_and_gaps():
    rows = np.array(list(itertools.product((0., 1, 3, NAN), repeat=6)))
    np.testing.assert_array_equal(curves.slopes(curves.with_none_past(rows, 1), 1), [slopes(r) for r in rows.tolist()])
    apart = np.r_[[NAN] * 2, [.5] * 5, [NAN] * 2]
    np.testing.assert_allclose(curves.slopes(curves.with_none_past(rows, 1), 1, apart), 2 * curves.slopes(curves.with_none_past(rows, 1), 1))


def test_a_gap_reaches_to_the_samples_round_it_on_every_side_alike():
    """A cell with a missing corner is missing; on its edges and corners it is what the samples there say."""
    v = np.add.outer(3. * np.arange(5), np.arange(6.))
    v[2, 3] = NAN
    made = curves.numbers(curves.with_none_past(curves.with_none_past(v, 0), 1), (1, 0))

    def read(x, y):
        i, j = int(x), int(y)
        at = [[m[min(j + (c >> 1), 4), min(i + (c & 1), 5)] for m in made] for c in range(4)]
        return float(curves.cell(at, [np.array(x - i), np.array(y - j)]))

    for x, y in itertools.product(np.arange(0, 5.25, .25), np.arange(0, 4.25, .25)):
        lost = 2 < x < 4 and 1 < y < 3
        assert read(x, y) == (pytest.approx(3 * y + x) if not lost else pytest.approx(NAN, nan_ok=True)), (x, y)


def test_a_table_goes_by_them():
    rng = np.random.default_rng(1)
    for n in (2, 3, 4, 9):
        v = rng.integers(0, 3, (n, 2)).astype(float)
        t, x = X.SampledTable(0, n - 1, v), np.linspace(0, n - 1, 8 * (n - 1) + 1)
        for c in range(2):
            m = slopes(v[:, c].tolist())
            i = np.minimum(x.astype(int), n - 2)
            f = x - i
            want = [curves.curve(v[k, c], v[k + 1, c], m[k], m[k + 1], g) for k, g in zip(i, f)]
            np.testing.assert_allclose(X.sampled_values(t, c, x), want, atol=1e-14)
            assert [float(X.sampled(t, float(a), c)) for a in x] == X.sampled_values(t, c, x).tolist()
