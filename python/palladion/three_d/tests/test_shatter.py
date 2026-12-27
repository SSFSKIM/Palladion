"""Pieces that a mesh is cut into: they are closed, fill what it filled, and leave its skin where it was."""

import numpy as np
import pytest

from palladion.three_d.shatter import _ears, _eared, _volume, shatter


def box(n=1):
    p = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
    f = np.array([[0, 1, 3], [0, 3, 2], [4, 6, 7], [4, 7, 5], [0, 4, 5], [0, 5, 1], [2, 3, 7], [2, 7, 6], [0, 2, 6], [0, 6, 4], [1, 5, 7], [1, 7, 3]])
    return p, f


def turned(outline, n=48):
    """A closed outline (r, z) turned about z."""
    r, z = np.array(outline, float).T
    m = len(r)
    a = 2 * np.pi * np.arange(n) / n
    p = np.stack([np.outer(np.cos(a), r), np.outer(np.sin(a), r), np.tile(z, (n, 1))], -1).reshape(-1, 3)
    f = []
    for i in range(n):
        for k in range(m):
            q = [i * m + k, i * m + (k + 1) % m, (i + 1) % n * m + (k + 1) % m, (i + 1) % n * m + k]
            f += [[q[0], q[3], q[2]], [q[0], q[2], q[1]]]
    return p, np.array(f)


def ball():
    from palladion.three_d.shatter import _finer  # noqa: F401
    p, f = turned([(np.sin(t) + 1e-3, -np.cos(t)) for t in np.linspace(0, np.pi, 20)])
    return p, f


SHAPES = {"box": box, "ring": lambda: turned([(1, 0), (1.3, 0), (1.3, .5), (1, .5)]),
          "cup": lambda: turned([(1e-3, 0), (.6, 0), (.8, 1.4), (.74, 1.4), (.55, .06), (1e-3, .06)])}


def open_sides(t):
    names = np.unique((t + 0.).reshape(-1, 3), axis=0, return_inverse=True)[1].reshape(-1, 3)
    sides = {}
    for f in names:
        for k in range(3):
            u, v = int(f[k]), int(f[(k + 1) % 3])
            if u != v:
                sides[min(u, v), max(u, v)] = sides.get((min(u, v), max(u, v)), 0) + (1 if u < v else -1)
    return sum(n != 0 for n in sides.values())


@pytest.mark.parametrize("name", SHAPES)
@pytest.mark.parametrize("rough", [0, .15])
@pytest.mark.parametrize("many", [2, 9, 40])
def test_the_pieces_are_closed_and_fill_it(name, rough, many):
    p, f = SHAPES[name]()
    whole = _volume(p[f])
    if whole < 0:
        f, whole = f[:, ::-1], -whole
    rng = np.random.default_rng(3)
    area = np.linalg.norm(np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]), axis=1)
    t = rng.choice(len(f), many, p=area / area.sum())
    seeds = np.einsum("nk,nkx->nx", rng.dirichlet((1, 1, 1), many), p[f[t]])
    all_ = shatter(p, f, p[f], seeds, rough, .2)
    assert len(all_) >= many * .8
    assert [k for k, s in enumerate(all_) if open_sides(s.points)] == []
    assert min(_volume(s.points) for s in all_) > 0
    assert sum(_volume(s.points) for s in all_) == pytest.approx(whole, rel=1e-3 if rough else 1e-9)
    skin = sum(np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1).sum() for s in all_ for q in [s.points[s.of < 0]])
    assert skin == pytest.approx(area.sum(), rel=1e-9)
    for s in all_:  # what goes with the skin is still that of the place
        assert np.abs(s.corners[s.of < 0] - s.points[s.of < 0]).max() < 1e-9
    # Whoever has a break has somebody beyond it, and all hang together.
    top = list(range(len(all_)))

    def find(v):
        while top[v] != v:
            v = top[v]
        return v

    for k, s in enumerate(all_):
        for o, at, area_ in s.beside:
            assert o > k and 1 <= len(at) <= 4 and area_ > 0
            top[find(k)] = find(o)
    assert len({find(k) for k in top}) == 1


def test_a_ring_with_two_holes_is_filled_by_its_corners_alone():
    a = np.linspace(0, 2 * np.pi, 12, endpoint=False)
    hole = lambda x: np.stack([x + .3 * np.cos(-a), .3 * np.sin(-a)], 1)  # noqa: E731
    flat = np.concatenate([[[-1, -1], [2, -1], [2, 1], [-1, 1]], hole(0), hole(1)])
    F = np.array(_eared([list(range(4)), list(range(4, 16)), list(range(16, 28))], flat)[0])
    t = flat[F]
    size = np.cross(np.append(t[:, 1] - t[:, 0], np.zeros((len(t), 1)), 1), np.append(t[:, 2] - t[:, 0], np.zeros((len(t), 1)), 1))[:, 2] / 2
    assert (size > 0).all() and size.sum() == pytest.approx(6 - 2 * 6 * .09 * np.sin(np.pi / 6), rel=1e-9)
    assert _ears([0, 1, 2, 3], flat) == [(3, 0, 1), (1, 2, 3)]
