"""A form filled into cells, and the skin about it (`solid.py`)."""

import numpy as np
import pytest

from palladion.three_d.even import edges_of
from palladion.three_d.solid import Cells, drawn, skin, swept, trimmed

CELLS = Cells(np.zeros(3), .01, (60, 60, 60))


def ball(r):
    at = np.stack(np.meshgrid(*[np.arange(60)] * 3, indexing="ij"), -1) - 29.5
    return (at**2).sum(-1) < r**2


def test_the_skin_is_shut_and_faces_out():
    P, F = skin(CELLS, ball(20))
    assert (edges_of(F, len(P))[2] == 2).all()
    volume = (P[F[:, 0]] * np.cross(P[F[:, 1]], P[F[:, 2]])).sum() / 6
    assert volume == pytest.approx(4 / 3 * np.pi * .2**3, rel=.03)
    assert np.abs(np.linalg.norm(P - .295, axis=1) - .2).max() < .008


def test_what_is_trimmed_ends_on_the_line():
    P, F = skin(CELLS, ball(20))
    Q, G = trimmed(P, F, P[:, 2], .3012)
    E, _, count = edges_of(G, len(Q))
    assert count.max() == 2 and np.allclose(Q[E[count == 1]][..., 2], .3012, atol=2e-4) and Q[:, 2].max() < .3015
    assert (count == 1).sum() == len(np.unique(E[count == 1]))  # one ring


def test_cells_that_a_line_and_a_way_go_through_hang_together():
    from scipy import ndimage

    line = np.array([[(.1, .1), (.4, .33)], [(.4, .33), (.42, .1)]])
    assert ndimage.label(drawn(CELLS, line), np.ones((3, 3)))[1] == 1
    way = swept(CELLS, np.array([(.1, .1, .1)]), np.array([(.5, .3, .2)]))
    assert ndimage.label(way, np.ones((3, 3, 3)))[1] == 1 and way[10, 10, 10] and way[50, 30, 20]
