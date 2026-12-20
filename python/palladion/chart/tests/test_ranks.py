"""Category labels must clear each other between ranks, not just at rest."""

from itertools import combinations, permutations

import numpy as np
import pytest


@pytest.mark.parametrize("finish", [("c", "d", "a", "b"), ("d", "a"), ("c", "b", "a"), (),
                                    ("a", "b", "c")])
def test_order_presence_and_surviving_identity(finish):
    from palladion.chart.ranks import route

    start = ("a", "b", "c")
    path = route(start, finish)
    for side, t in ((start, 0), (finish, -1)):
        for key in set(start) | set(finish):
            row, lane, alpha = path[key][t]
            assert alpha == float(key in side)
            if key in side:
                assert lane == 0 and row == side.index(key)
    for key in set(start) & set(finish):
        assert all(alpha == 1. for _, _, alpha in path[key])


def test_name_boxes_clear_through_every_five_category_permutation():
    from palladion.chart.ranks import route

    start = tuple("abcde")
    for end in permutations(start):
        path = route(start, end)
        keys = list(path)
        # One row high, one lane wide. A swap should use only the
        # second label lane, regardless of the number of crossings.
        knots = np.array([path[k] for k in keys])
        assert knots.shape[1] >= 2
        assert np.all((0 <= knots[:, :, 1]) & (knots[:, :, 1] <= 1))
        for a, b in combinations(knots, 2):
            # For each line segment one separating axis must hold
            # over the entire segment. Testing just the knots misses
            # labels that pass through each other between them.
            delta = a[:, :2] - b[:, :2]
            together = (np.maximum(a[:-1, 2], a[1:, 2]) * np.maximum(b[:-1, 2], b[1:, 2])) > 0
            apart = np.maximum(np.minimum(delta[:-1], delta[1:]), -np.maximum(delta[:-1], delta[1:]))
            assert np.all(apart.max(axis=1)[together] >= 1), end


def test_a_stable_rank_does_not_detour_when_other_categories_enter_and_leave():
    from palladion.chart.ranks import route

    path = route(("a", "b", "c", "d"), ("e", "b", "d", "c"))
    assert all(row == 1 and lane == 0 for row, lane, _ in path["b"])
