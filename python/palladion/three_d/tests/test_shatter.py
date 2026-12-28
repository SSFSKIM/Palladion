"""Pieces that a mesh is cut into: they are closed, fill what it filled, and leave its skin where it was."""

import numpy as np
import pytest

from palladion.three_d.shatter import Torn, _area, _closes, _eared, _ears, _volume, shatter, solids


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


SHAPES = {"box": box, "ring": lambda: turned([(1, 0), (1.3, 0), (1.3, .5), (1, .5)]),
          "cup": lambda: turned([(1e-3, 0), (.6, 0), (.8, 1.4), (.74, 1.4), (.55, .06), (1e-3, .06)])}


def joined(*parts):
    """Several meshes as one."""
    n = np.cumsum([0, *(len(p) for p, _ in parts)])
    return np.concatenate([p for p, _ in parts]), np.concatenate([f + k for (_, f), k in zip(parts, n)])


def scattered(p, many, seed=3):
    return np.random.default_rng(seed).uniform(p.min(0), p.max(0), (many, 3))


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
@pytest.mark.parametrize("rough", [0, .75, 1])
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
    F = _eared([list(range(4)), list(range(4, 16)), list(range(16, 28))], flat)
    t = flat[F]
    size = np.cross(np.append(t[:, 1] - t[:, 0], np.zeros((len(t), 1)), 1), np.append(t[:, 2] - t[:, 0], np.zeros((len(t), 1)), 1))[:, 2] / 2
    assert (size > 0).all() and size.sum() == pytest.approx(6 - 2 * 6 * .09 * np.sin(np.pi / 6), rel=1e-9)
    assert _ears([0, 1, 2, 3], flat) == [(3, 0, 1), (1, 2, 3)]


def test_a_small_part_of_a_large_thing_stays():
    p, f = box()
    whole = joined((p, f), (p * 1e-4 + 2, f))
    all_ = shatter(*whole, np.zeros((24, 3, 1)), scattered(p, 6), 0, .3, 0, solids(*whole)[2])
    small = [s for s in all_ if s.points.min() > 1.9]
    assert len(small) == 1 and _volume(small[0].points) == pytest.approx(1e-12)


def test_what_does_not_fill_the_thing_is_no_result(monkeypatch):
    from palladion.three_d import shatter as module
    apart = module._apart
    monkeypatch.setattr(module, "_apart", lambda T: apart(T)[1:])
    p, f = box()
    with pytest.raises(Torn, match="volume"):
        shatter(p, f, p[f], scattered(p, 6), 0, .3)


def test_each_part_goes_round_as_deep_as_it_lies():
    p, f = box()
    inner = lambda k: (p * (1 - 2 * k) + k, f)  # noqa: E731
    beside, back = (p + (3, 0, 0), f), lambda q: (q[0], q[1][:, ::-1])  # noqa: E731
    parts = [(p, f), back(inner(.1)), inner(.2), back(beside), inner(.3)]  # a box, its hollow, in that a ball that is turned right, one beside turned in; and a hollow told as a solid
    points, faces = joined(*parts)
    stays, turn, whose, sheet = solids(points, faces)
    assert turn.reshape(5, 12).tolist() == [[k] * 12 for k in (False, False, False, True, True)] and stays.all() and not sheet.any()
    whose = whose.reshape(5, 12)
    assert np.ptp(whose, 1).max() == 0 and whose[0, 0] == whose[1, 0] and whose[2, 0] == whose[4, 0] and len(set(whose[:, 0])) == 3
    out = faces.copy()
    out[turn] = out[turn, ::-1]
    full = 1 - .8**3 + .6**3 + 1 - .4**3
    assert _volume(points[out]) == pytest.approx(full)
    all_ = shatter(points, out, points[out], scattered(points, 12), .5, .3, 0, whose.reshape(-1))
    assert sum(_volume(s.points) for s in all_) == pytest.approx(full, rel=1e-3) and [k for k, s in enumerate(all_) if open_sides(s.points)] == []
    # In the box round a bent thing and not in the thing.
    L = turned([(1, 0), (1.3, 0), (1.3, .5), (1, .5)])
    L = L if _volume(L[0][L[1]]) > 0 else back(L)
    _, turn, whose, _ = solids(*joined(L, (p * .2, f)))
    assert not turn.any() and len(set(whose)) == 2


def test_what_two_solids_share_is_no_skin():
    p, f = box()
    q = p + (1, 0, 0)
    points = np.concatenate([p, q[4:]])  # the second begins with the first one's last four corners
    faces = np.concatenate([f, f + 4])
    stays, turn, whose, sheet = solids(points, faces)
    assert stays.sum() == 20 and not turn[stays].any() and len(set(whose[stays])) == 1 and not sheet.any()
    assert _volume(points[faces[stays]]) == pytest.approx(2)
    far = np.concatenate([p, np.zeros((99_984, 3)), p + 2])  # among so many points that their numbers' squares pass 32 bits
    assert solids(far, np.concatenate([f, f + 99_992]).astype(np.int32))[0].all()
    # A sheet with two sides beside a solid is told; one edge that two solids share leaves them two.
    assert solids(*joined((p, f), (p * 1. + 3, np.array([[0, 1, 2], [0, 2, 1]]))))[3].tolist() == [False] * 12 + [True] * 2
    r, g = joined((p, f), (p + (0, 1, 1), f))
    g[g == 8], g[g == 12] = 3, 7
    assert len(set(solids(r, g)[2])) == 2


@pytest.mark.parametrize("rough", [0, .75])
def test_two_that_reach_into_each_other_are_cut_each(rough):
    p, f = box()
    q = p * (.3, .3, 1.6) + (.35, .35, -.3)  # a post through a block
    points, faces = joined((p, f), (q, f))
    part = solids(points, faces)[2]
    all_ = shatter(points, faces, points[faces], scattered(points, 14), rough, .15, 0, part)
    assert sum(_volume(s.points) for s in all_) == pytest.approx(1 + .09 * 1.6, rel=1e-3) and [k for k, s in enumerate(all_) if open_sides(s.points)] == []


@pytest.mark.parametrize("thin", [.01, .0004])
def test_a_thin_pane_is_glued_all_along_its_cuts(thin):
    p, f = box()
    p = p * (1, 1, thin)
    all_ = shatter(p, f, p[f], scattered(p, 20), .75, .06)
    cut = sum(_area(s.points[s.of >= 0]).sum() for s in all_) / 2
    glue = sum(area for s in all_ for *_, area in s.beside)
    assert cut > 3 * thin and glue == pytest.approx(cut, rel=.02)


def test_two_lots_of_one_seed_are_glued_to_what_each_touches():
    p, f = box()
    p = p * (4, 1, 1)
    q = p.copy()
    q[:, 1] += 1.5
    points, faces = joined((p, f), (q, f))  # two rods side by side, cut across by one plane
    all_ = shatter(points, faces, points[faces], np.array([[1., 1.25, .5], [3, 1.25, .5]]), 0, .5)
    assert len(all_) == 4
    for k, s in enumerate(all_):
        for o, places, area in s.beside:
            assert abs(s.points[..., 1].mean() - all_[o].points[..., 1].mean()) < .1 and area == pytest.approx(1)
    assert sum(len(s.beside) for s in all_) == 2


def test_corners_are_cut_off_only_where_they_are_free():
    rng = np.random.default_rng(2)
    for _ in range(40):  # a star, any order of far and near
        a, n = np.sort(rng.uniform(0, 2 * np.pi, 40)), 40
        flat = np.stack([np.cos(a), np.sin(a)], 1) * rng.uniform(.05, 1, n)[:, None]
        F = np.array(_ears(range(n), flat))
        assert _closes(F, np.stack([np.arange(n), np.roll(np.arange(n), -1)], 1), flat)
    # Two that touch in a corner, and a line with corners on it.
    flat = np.array([[0, 0], [2, 0], [4, 0], [4, 3], [2, 1], [0, 3], [1, 0], [2, 0]], float)[[0, 6, 1, 2, 3, 4, 5]]
    assert _closes(np.array(_ears(range(7), flat)), np.stack([np.arange(7), np.roll(np.arange(7), -1)], 1), flat)
    eight = np.array([[0, 0], [2, 2], [2, 0], [0, 2.5]], float)
    F = _ears(range(4), eight)
    assert F is None or not _closes(np.array(F), np.array([[0, 1], [1, 2], [2, 3], [3, 0]]), eight)


def test_a_skin_that_goes_through_itself_is_told():
    t = 2 * np.pi * np.arange(60) / 60
    ring = lambda k: np.stack([np.sin(t), np.sin(2 * t) * .6, 0 * t + k], 1)  # noqa: E731 - a tube whose section is an eight
    k = np.arange(60)
    n = (k + 1) % 60
    faces = np.concatenate([np.stack([k, n, 60 + n], 1), np.stack([k, 60 + n, 60 + k], 1), np.stack([n, k, 0 * k + 120], 1), np.stack([60 + k, 60 + n, 0 * k + 121], 1)])
    points = np.concatenate([ring(0), ring(1), [[.5, .3, -.2], [.5, .3, 1.2]]])
    with pytest.raises(Torn):
        shatter(points, faces, points[faces], np.array([[0, 0, .2], [0, 0, .8]]), 0, 2.)


def test_rough_says_how_crooked_a_break_is():
    p, f = box()
    seeds = np.array([[.2, .5, .5], [.8, .5, .5]])
    off = [np.abs(shatter(p, f, p[f], seeds, rough, .2)[0].points[..., 0][shatter(p, f, p[f], seeds, rough, .2)[0].of >= 0] - .5).max() for rough in (0, .25, .5, .75, 1)]
    assert off[0] < 1e-9 and off[1] > .003
    assert np.allclose(np.diff(off[1:]), off[1], rtol=.5)


def test_what_comes_out_is_the_same_every_time():
    p, f = SHAPES["cup"]()
    f = f if _volume(p[f]) > 0 else f[:, ::-1]
    a, b = (shatter(p, f, p[f], scattered(p, 15), .75, .2) for _ in range(2))
    assert [s.points.tobytes() + repr(s.beside).encode() for s in a] == [s.points.tobytes() + repr(s.beside).encode() for s in b]
